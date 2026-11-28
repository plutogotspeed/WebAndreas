#include "Surface.hpp"

#include "../rw/txd.hpp"

#include <algorithm>
#include <cmath>

void Surface::Init(int width, int height) {
    m_Width = width;
    m_Height = height;
    m_Pixels.assign(size_t(width) * height * 4, 0);
}

void Surface::BlendPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (a == 0 || x < 0 || y < 0 || x >= m_Width || y >= m_Height) return;
    uint8_t* dst = &m_Pixels[(size_t(y) * m_Width + x) * 4];
    if (a == 255) {
        dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
        return;
    }
    const int ia = 255 - a;
    dst[0] = uint8_t((r * a + dst[0] * ia) / 255);
    dst[1] = uint8_t((g * a + dst[1] * ia) / 255);
    dst[2] = uint8_t((b * a + dst[2] * ia) / 255);
    dst[3] = uint8_t(std::min(255, int(dst[3]) + a));
}

void Surface::Clear(CRGBA colour) {
    for (size_t i = 0; i < m_Pixels.size(); i += 4) {
        m_Pixels[i + 0] = colour.r;
        m_Pixels[i + 1] = colour.g;
        m_Pixels[i + 2] = colour.b;
        m_Pixels[i + 3] = 255;
    }
}

void Surface::FillRect(const CRect& rect, CRGBA colour) {
    // CSprite2d::DrawRect rasterises the clipped rect; integer edges like RW.
    const int x0 = std::clamp(int(std::lround(rect.left)), 0, m_Width);
    const int y0 = std::clamp(int(std::lround(rect.top)), 0, m_Height);
    const int x1 = std::clamp(int(std::lround(rect.right)), 0, m_Width);
    const int y1 = std::clamp(int(std::lround(rect.bottom)), 0, m_Height);

    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            BlendPixel(x, y, colour.r, colour.g, colour.b, colour.a);
}

void Surface::DrawSprite(const RwTexture& tex, const CRect& rect, CRGBA tint) {
    DrawSpriteUV(tex, rect, 0.0f, 0.0f, 1.0f, 1.0f, tint);
}

// Sub-rect version: the UV rect is normalized, sampling is bilinear and clamped
// exactly like rwTEXTUREADDRESSCLAMP + rwFILTERLINEAR.
void Surface::DrawSpriteUV(const RwTexture& tex, const CRect& rect,
                           float u0n, float v0n, float u1n, float v1n, CRGBA tint,
                           bool colorise) {
    if (!tex.valid || tex.width == 0 || tex.height == 0) return;

    const int x0 = std::clamp(int(std::floor(rect.left)), 0, m_Width);
    const int y0 = std::clamp(int(std::floor(rect.top)), 0, m_Height);
    const int x1 = std::clamp(int(std::ceil(rect.right)), 0, m_Width);
    const int y1 = std::clamp(int(std::ceil(rect.bottom)), 0, m_Height);

    const float rectW = rect.right - rect.left;
    const float rectH = rect.bottom - rect.top;
    if (rectW <= 0.0f || rectH <= 0.0f) return;
    if (u1n < u0n || v1n < v0n) return;

    const int tw = int(tex.width);
    const int th = int(tex.height);

    for (int y = y0; y < y1; y++) {
        // RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, rwFILTERLINEAR)
        const float tv  = (float(y) + 0.5f - rect.top) / rectH;
        const float v   = (v0n + (v1n - v0n) * tv) * float(th) - 0.5f;
        int v0 = int(std::floor(v));
        const float fv = v - float(v0);
        int v1 = v0 + 1;
        v0 = std::clamp(v0, 0, th - 1); // rwTEXTUREADDRESSCLAMP
        v1 = std::clamp(v1, 0, th - 1);

        for (int x = x0; x < x1; x++) {
            const float tu = (float(x) + 0.5f - rect.left) / rectW;
            const float u  = (u0n + (u1n - u0n) * tu) * float(tw) - 0.5f;
            int u0 = int(std::floor(u));
            const float fu = u - float(u0);
            int u1 = u0 + 1;
            u0 = std::clamp(u0, 0, tw - 1);
            u1 = std::clamp(u1, 0, tw - 1);

            const uint8_t* p00 = &tex.rgba[(size_t(v0) * tw + u0) * 4];
            const uint8_t* p10 = &tex.rgba[(size_t(v0) * tw + u1) * 4];
            const uint8_t* p01 = &tex.rgba[(size_t(v1) * tw + u0) * 4];
            const uint8_t* p11 = &tex.rgba[(size_t(v1) * tw + u1) * 4];

            auto lerp4 = [&](int c) {
                const float top = p00[c] + (p10[c] - p00[c]) * fu;
                const float bot = p01[c] + (p11[c] - p01[c]) * fu;
                return top + (bot - top) * fv;
            };

            uint8_t r = uint8_t(std::clamp(lerp4(0), 0.0f, 255.0f));
            uint8_t g = uint8_t(std::clamp(lerp4(1), 0.0f, 255.0f));
            uint8_t b = uint8_t(std::clamp(lerp4(2), 0.0f, 255.0f));
            const float aF = lerp4(3) * (float(tint.a) / 255.0f);
            const uint8_t a = uint8_t(std::clamp(aF, 0.0f, 255.0f));

            if (colorise) {
                r = tint.r; g = tint.g; b = tint.b;
            }

            BlendPixel(x, y, r, g, b, a);
        }
    }
}
