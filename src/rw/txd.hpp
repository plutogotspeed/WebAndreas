// RenderWare TXD (texture dictionary) reader - part of the SA web port.
// Mirrors what CTxdStore/CTextureDictionary did on the original platform:
// platforms 8/9 (D3D8/D3D9) TextureNative structs, DXT1/3/5 and raw formats.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct RwTexture {
    std::string name;          // e.g. "loadsc3", "title_pc_US"
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba; // decoded RGBA8, width * height * 4
    bool valid = false;
};

class TxdDictionary {
public:
    // Returns the number of textures added (0 on hard failure).
    int Load(const uint8_t* data, size_t size);

    const RwTexture* Find(const char* name) const; // case-insensitive, like RW's texture lookup
    const std::vector<RwTexture>& Textures() const { return m_Textures; }

private:
    std::vector<RwTexture> m_Textures;
};
