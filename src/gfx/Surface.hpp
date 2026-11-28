// Software 2D blitter for the loading screen frontend.
// The original drew sprites through RenderWare's 2D pipeline; here we rasterise
// the same draws (alpha-blended rects, bilinear-filtered sprite, clamped UVs)
// directly into an RGBA8 framebuffer that the canvas displays.
#pragma once

#include <cstdint>
#include <vector>

struct CRGBA {
    uint8_t r = 0, g = 0, b = 0, a = 255;

    constexpr CRGBA() = default;
    constexpr CRGBA(uint8_t r_, uint8_t g_, uint8_t b_, uint8_t a_ = 255) : r(r_), g(g_), b(b_), a(a_) {}
};

struct CRect {
    float left = 0, top = 0, right = 0, bottom = 0;

    CRect() = default;
    CRect(float l, float t, float r_, float b) : left(l), top(t), right(r_), bottom(b) {}
};

struct RwTexture; // rw/txd.hpp

class Surface {
public:
    void Init(int width, int height);

    int Width() const { return m_Width; }
    int Height() const { return m_Height; }
    uint8_t* Pixels() { return m_Pixels.data(); }
    const uint8_t* Pixels() const { return m_Pixels.data(); }

    void Clear(CRGBA colour);
    void FillRect(const CRect& rect, CRGBA colour);

    // Draws the whole texture into `rect`, bilinear filtered, UVs clamped.
    // `tint.a` scales the texture alpha (vertex alpha from CSprite2d::Draw).
    void DrawSprite(const RwTexture& tex, const CRect& rect, CRGBA tint);

    // Draws the normalized sub-rect [u0,v0]-[u1,v1] of `tex` into `rect`.
    // Used by CFont::PrintChar, which addresses single glyph cells of the atlas.
    // With `colorise` the texture only contributes alpha and the vertex colour
    // becomes the glyph colour - that is how RenderWare draws font glyphs
    // (texture "font2" + mask "font2m", colour from the vertex).
    void DrawSpriteUV(const RwTexture& tex, const CRect& rect,
                      float u0, float v0, float u1, float v1, CRGBA tint,
                      bool colorise = false);

private:
    void BlendPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

    int m_Width = 0;
    int m_Height = 0;
    std::vector<uint8_t> m_Pixels;
};
