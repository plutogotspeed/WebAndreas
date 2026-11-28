#include "Sprite2d.hpp"

#include <algorithm>

namespace frontend {

// SCREEN_STRETCH_X / SCREEN_STRETCH_Y are identity at the native 640x480
// (4:3) resolution, which is what the port renders into.
static constexpr float SCREEN_STRETCH_X(float v) { return v; }
static constexpr float SCREEN_SCALE_Y(float v) { return v; }

void CSprite2d::DrawRect(Surface& surface, const CRect& rect, CRGBA colour) {
    surface.FillRect(rect, colour);
}

// 1:1 port of CSprite2d::DrawBarChart, minus the (unused here) percentage text.
void CSprite2d::DrawBarChart(Surface& surface, float x, float y, uint16_t width, uint8_t height,
                             float progress, int8_t progressAdd, uint8_t drawPercentage,
                             uint8_t drawBlackBorder, CRGBA colour, CRGBA addColor) {
    progress = std::clamp(progress, 0.0f, 100.0f);

    const float endX = x + float(width);
    const float unclampedCurrX = x + float(width) * progress / 100.0f;
    const float currX = std::min(unclampedCurrX, endX);
    const float fheight = float(height);

    // Progress rect
    DrawRect(surface, { x, y, currX, y + fheight }, colour);
    // Background (from currX to endX)
    DrawRect(surface, { currX, y, endX, y + fheight },
             { uint8_t(colour.r / 2.0f), uint8_t(colour.g / 2.0f), uint8_t(colour.b / 2.0f), colour.a });

    if (progressAdd) {
        addColor.a = colour.a;
        DrawRect(surface, {
            std::max<float>(x - 1.0f, currX - float(progressAdd) < 0 ? 127.0f : float(progressAdd)),
            y,
            currX,
            y + fheight
        }, addColor);
    }

    if (drawBlackBorder) {
        const float w = SCREEN_STRETCH_X(2.0f), h = SCREEN_SCALE_Y(2.0f);
        const CRect rects[] = {
            { x,           y,                endX,       y + h           }, // Top
            { x,           y + fheight - h,  endX,       y + fheight     }, // Bottom
            { x,           y,                x + w,      y + fheight     }, // Left
            { endX - w,    y,                endX,       y + fheight     }  // Right
        };

        const auto black = CRGBA{ 0, 0, 0, colour.a };
        for (const CRect& rect : rects) {
            DrawRect(surface, rect, black);
        }
    }

    (void)drawPercentage; // unused in vanilla (PRINT_LOADMSG only)
}

} // namespace frontend
