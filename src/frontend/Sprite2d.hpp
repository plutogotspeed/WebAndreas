// Port of the bits of CSprite2d the loading screen needs.
#pragma once

#include "../gfx/Surface.hpp"

namespace frontend {

class CSprite2d {
public:
    static void DrawRect(Surface& surface, const CRect& rect, CRGBA colour);

    // 1:1 port of CSprite2d::DrawBarChart (0x728640).
    static void DrawBarChart(Surface& surface, float x, float y, uint16_t width, uint8_t height,
                             float progress, int8_t progressAdd, uint8_t drawPercentage,
                             uint8_t drawBlackBorder, CRGBA colour, CRGBA addColor);
};

} // namespace frontend
