// RenderWare TXD reader + DXT decoder.
//
// Chunk layout handled here (all little-endian):
//   chunk = { uint32 type; uint32 size; uint32 libraryId; uint8 data[size] }
//   0x16 TextureDictionary -> 0x15 TextureNative -> 0x01 struct (native texture)
//
// The native texture struct (D3D8/D3D9 platform):
//   +0  uint32 platformId        (8 = D3D8, 9 = D3D9)
//   +4  uint32 filterAddressing
//   +8  char   name[32]
//   +40 char   maskName[32]
//   +72 uint32 rasterFormat
//   +76 uint32 d3dFormat         (fourcc for compressed formats)
//   +80 uint16 width
//   +82 uint16 height
//   +84 uint8  depth
//   +85 uint8  numLevels
//   +86 uint8  rasterType
//   +87 uint8  compression
//   +88 uint32 mipSize[numLevels]
//   ..  mip data (level 0 first)
#include "txd.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace {

constexpr uint32_t CHUNK_STRUCT          = 0x01;
constexpr uint32_t CHUNK_TEXTURE_NATIVE  = 0x15;
constexpr uint32_t CHUNK_TEXTURE_DICT    = 0x16;

constexpr uint32_t FMT_DXT1 = 0x31545844; // 'DXT1'
constexpr uint32_t FMT_DXT3 = 0x33545844; // 'DXT3'
constexpr uint32_t FMT_DXT5 = 0x35545844; // 'DXT5'

// D3DFORMAT values used by RenderWare for uncompressed rasters.
constexpr uint32_t D3DFMT_R5G6B5   = 23;
constexpr uint32_t D3DFMT_X1R5G5B5 = 24;
constexpr uint32_t D3DFMT_A1R5G5B5 = 25;
constexpr uint32_t D3DFMT_A8R8G8B8 = 21;
constexpr uint32_t D3DFMT_X8R8G8B8 = 22;

struct Reader {
    const uint8_t* d = nullptr;
    size_t         n = 0;
    size_t         p = 0;

    bool InBounds(size_t k) const { return p + k <= n; }
    uint32_t U32() { if (!InBounds(4)) return 0; uint32_t v; memcpy(&v, d + p, 4); p += 4; return v; }
    uint16_t U16() { if (!InBounds(2)) return 0; uint16_t v; memcpy(&v, d + p, 2); p += 2; return v; }
    uint8_t  U8()  { if (!InBounds(1)) return 0; return d[p++]; }
};

void Expand565(uint16_t c, uint8_t out[4], bool opaque) {
    const uint8_t r = uint8_t(((c >> 11) & 0x1F) * 255 / 31);
    const uint8_t g = uint8_t(((c >> 5)  & 0x3F) * 255 / 63);
    const uint8_t b = uint8_t(( c        & 0x1F) * 255 / 31);
    out[0] = r; out[1] = g; out[2] = b; out[3] = opaque ? 255 : 0;
}

// Standard DXT 4x4 block colour decode. 'forceFourColour' = DXT3/5 (always 4-colour).
void DecodeColourBlock(const uint8_t* src, uint8_t dst[16][4], bool forceFourColour) {
    uint16_t c0, c1;
    memcpy(&c0, src + 0, 2);
    memcpy(&c1, src + 2, 2);
    const uint32_t bits = uint32_t(src[4]) | uint32_t(src[5]) << 8 | uint32_t(src[6]) << 16 | uint32_t(src[7]) << 24;

    uint8_t pal[4][4];
    Expand565(c0, pal[0], true);
    Expand565(c1, pal[1], true);
    const bool fourColour = forceFourColour || c0 > c1;

    if (fourColour) {
        for (int i = 0; i < 3; i++) {
            pal[2][i] = uint8_t((2 * pal[0][i] + pal[1][i]) / 3);
            pal[3][i] = uint8_t((pal[0][i] + 2 * pal[1][i]) / 3);
        }
        pal[2][3] = pal[3][3] = 255;
    } else {
        for (int i = 0; i < 3; i++)
            pal[2][i] = uint8_t((pal[0][i] + pal[1][i]) / 2);
        pal[2][3] = 255;
        pal[3][0] = pal[3][1] = pal[3][2] = pal[3][3] = 0; // transparent black
    }

    for (int i = 0; i < 16; i++)
        memcpy(dst[i], pal[(bits >> (2 * i)) & 3], 4);
}

void DecodeDXT1(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& out) {
    uint8_t block[16][4];
    for (uint32_t by = 0; by < h; by += 4) {
        for (uint32_t bx = 0; bx < w; bx += 4) {
            DecodeColourBlock(src, block, false);
            src += 8;
            for (uint32_t y = 0; y < 4 && by + y < h; y++) {
                for (uint32_t x = 0; x < 4 && bx + x < w; x++) {
                    const uint8_t* px = block[y * 4 + x];
                    uint8_t* dst = &out[((by + y) * w + (bx + x)) * 4];
                    dst[0] = px[0]; dst[1] = px[1]; dst[2] = px[2]; dst[3] = px[3];
                }
            }
        }
    }
}

void DecodeDXT3(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& out) {
    uint8_t block[16][4];
    for (uint32_t by = 0; by < h; by += 4) {
        for (uint32_t bx = 0; bx < w; bx += 4) {
            const uint8_t* alpha = src;
            DecodeColourBlock(src + 8, block, true);
            src += 16;
            for (uint32_t y = 0; y < 4 && by + y < h; y++) {
                for (uint32_t x = 0; x < 4 && bx + x < w; x++) {
                    const int idx = y * 4 + x;
                    const uint8_t a4 = (alpha[idx / 2] >> ((idx & 1) * 4)) & 0x0F;
                    uint8_t* dst = &out[((by + y) * w + (bx + x)) * 4];
                    dst[0] = block[idx][0]; dst[1] = block[idx][1]; dst[2] = block[idx][2];
                    dst[3] = uint8_t(a4 * 17);
                }
            }
        }
    }
}

void DecodeDXT5(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& out) {
    uint8_t block[16][4];
    uint8_t alphas[8];
    for (uint32_t by = 0; by < h; by += 4) {
        for (uint32_t bx = 0; bx < w; bx += 4) {
            const uint8_t* alphaBlock = src;
            alphas[0] = alphaBlock[0];
            alphas[1] = alphaBlock[1];
            if (alphas[0] > alphas[1]) {
                for (int i = 1; i < 7; i++)
                    alphas[i + 1] = uint8_t(((7 - i) * alphas[0] + i * alphas[1]) / 7);
            } else {
                for (int i = 1; i < 5; i++)
                    alphas[i + 1] = uint8_t(((5 - i) * alphas[0] + i * alphas[1]) / 5);
                alphas[6] = 0;
                alphas[7] = 255;
            }
            // 48 bits of 3-bit indices
            uint64_t idx = 0;
            for (int i = 0; i < 6; i++) idx |= uint64_t(alphaBlock[2 + i]) << (8 * i);

            DecodeColourBlock(src + 8, block, true);
            src += 16;
            for (uint32_t y = 0; y < 4 && by + y < h; y++) {
                for (uint32_t x = 0; x < 4 && bx + x < w; x++) {
                    const int b = y * 4 + x;
                    uint8_t* dst = &out[((by + y) * w + (bx + x)) * 4];
                    dst[0] = block[b][0]; dst[1] = block[b][1]; dst[2] = block[b][2];
                    dst[3] = alphas[(idx >> (3 * b)) & 7];
                }
            }
        }
    }
}

void DecodeRaw32(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& out, bool hasAlpha) {
    for (uint32_t i = 0; i < w * h; i++) {
        const uint8_t b = src[i * 4 + 0], g = src[i * 4 + 1], r = src[i * 4 + 2], a = src[i * 4 + 3];
        out[i * 4 + 0] = r;
        out[i * 4 + 1] = g;
        out[i * 4 + 2] = b;
        out[i * 4 + 3] = hasAlpha ? a : 255;
    }
}

void DecodeRaw16(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& out, uint32_t fmt) {
    uint8_t px[4];
    for (uint32_t i = 0; i < w * h; i++) {
        uint16_t v;
        memcpy(&v, src + i * 2, 2);
        if (fmt == D3DFMT_R5G6B5) {
            Expand565(v, px, true);
        } else { // X1R5G5B5 / A1R5G5B5
            px[0] = uint8_t(((v >> 10) & 0x1F) * 255 / 31);
            px[1] = uint8_t(((v >> 5)  & 0x1F) * 255 / 31);
            px[2] = uint8_t(( v        & 0x1F) * 255 / 31);
            px[3] = (fmt == D3DFMT_A1R5G5B5 && !(v & 0x8000)) ? 0 : 255;
        }
        out[i * 4 + 0] = px[0];
        out[i * 4 + 1] = px[1];
        out[i * 4 + 2] = px[2];
        out[i * 4 + 3] = px[3];
    }
}

// Parses one TextureNative chunk body.
bool ParseTextureNative(const uint8_t* data, size_t size, RwTexture& tex) {
    Reader outer{data, size, 0};

    // TextureNative's payload is itself chunked; find the struct chunk.
    const uint8_t* native = nullptr;
    size_t nativeSize = 0;
    while (outer.InBounds(12)) {
        const uint32_t type = outer.U32();
        const uint32_t csz  = outer.U32();
        outer.p += 4; // library id
        if (type == CHUNK_STRUCT) {
            native = data + outer.p; // chunk payload (the native texture struct)
            nativeSize = csz;
            break;
        }
        outer.p += csz;
    }
    if (!native || nativeSize < 92) {
        return false;
    }

    Reader r{native, nativeSize, 0};
    r.p = 8;
    char name[33] = {};
    memcpy(name, native + 8, 32);
    name[32] = 0;
    tex.name = name;

    r.p = 72;
    const uint32_t rasterFormat = r.U32();
    const uint32_t d3dFormat    = r.U32();
    tex.width  = r.U16();
    tex.height = r.U16();
    r.p = 85;
    const uint32_t numLevels = r.U8();
    r.p = 88;

    if (!tex.width || !tex.height || !numLevels) return false;
    if (uint64_t(tex.width) * tex.height > 4096ull * 4096ull) return false;

    // Mip size table, then the pixel data of level 0.
    std::vector<uint32_t> mipSizes(numLevels, 0);
    for (uint32_t i = 0; i < numLevels; i++) mipSizes[i] = r.U32();
    if (mipSizes[0] == 0) return false;
    if (r.p + mipSizes[0] > nativeSize) return false;
    const uint8_t* pixels = native + r.p;

    tex.rgba.assign(size_t(tex.width) * tex.height * 4, 0);

    if (d3dFormat == FMT_DXT1)      DecodeDXT1(pixels, tex.width, tex.height, tex.rgba);
    else if (d3dFormat == FMT_DXT3) DecodeDXT3(pixels, tex.width, tex.height, tex.rgba);
    else if (d3dFormat == FMT_DXT5) DecodeDXT5(pixels, tex.width, tex.height, tex.rgba);
    else if (d3dFormat == D3DFMT_A8R8G8B8) DecodeRaw32(pixels, tex.width, tex.height, tex.rgba, true);
    else if (d3dFormat == D3DFMT_X8R8G8B8) DecodeRaw32(pixels, tex.width, tex.height, tex.rgba, false);
    else if (d3dFormat == D3DFMT_R5G6B5 || d3dFormat == D3DFMT_X1R5G5B5 || d3dFormat == D3DFMT_A1R5G5B5)
        DecodeRaw16(pixels, tex.width, tex.height, tex.rgba, d3dFormat);
    else {
        // Paletted / platform-specific raster we don't support yet: keep it in the
        // dictionary (so texture lookup still resolves) but leave it black.
        printf("[txd] unsupported format d3d=0x%08x raster=0x%08x for '%s' (%ux%u)\n",
               d3dFormat, rasterFormat, tex.name.c_str(), tex.width, tex.height);
        tex.valid = false;
        return true;
    }

    tex.valid = true;
    return true;
}

} // namespace

int TxdDictionary::Load(const uint8_t* data, size_t size) {
    if (!data || size < 12) return 0;

    Reader r{data, size, 0};
    const uint32_t type = r.U32();
    const uint32_t dictSize = r.U32();
    r.p = 12;
    if (type != CHUNK_TEXTURE_DICT) {
        printf("[txd] not a texture dictionary (type 0x%x)\n", type);
        return 0;
    }

    const size_t end = 12 + dictSize;
    int added = 0;

    while (r.p + 12 <= end) {
        const uint32_t ctype = r.U32();
        const uint32_t csize = r.U32();
        r.p += 4;                 // library id
        const size_t body = r.p;  // chunk payload

        if (ctype == CHUNK_TEXTURE_NATIVE) {
            RwTexture tex;
            if (ParseTextureNative(data + body, csize, tex)) {
                // Later entries with the same name win, same as RW's dict insertion.
                bool replaced = false;
                for (auto& existing : m_Textures) {
                    if (existing.name == tex.name) { existing = std::move(tex); replaced = true; break; }
                }
                if (!replaced) m_Textures.push_back(std::move(tex));
                added++;
            }
        }
        r.p = body + csize;
    }
    return added;
}

const RwTexture* TxdDictionary::Find(const char* name) const {
    if (!name) return nullptr;
    for (const auto& tex : m_Textures) {
        if (tex.name.size() != strlen(name)) continue;
        size_t i = 0;
        for (; i < tex.name.size(); i++) {
            const char a = char(tolower((unsigned char)tex.name[i]));
            const char b = char(tolower((unsigned char)name[i]));
            if (a != b) break;
        }
        if (i == tex.name.size()) return &tex;
    }
    return nullptr;
}
