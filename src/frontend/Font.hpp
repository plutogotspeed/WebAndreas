// Port of CFont (source/game_sa/Font.cpp + FontSpecifiers.h).
//
// The font is not a hand-made bitmap font: glyphs come from MODELS/FONTS.TXD
// ("font2" for Gothic/Menu, "font1" for Subtitles/Pricedown) and the per-glyph
// advance widths come from DATA/FONTS.DAT, both read from the player's install.
//
// Atlas layout (CFont::PrintChar, 0x718A10): 16 glyph columns, each cell 32 px
// wide and 40 px tall, addressed as
//     u = (letter % 16) / 16            v = (letter / 16) / 12.8
// and drawn as a quad 32*Scale.x wide, 20*Scale.y tall.
#pragma once

#include "../gfx/Surface.hpp"
#include "../rw/txd.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace frontend {

enum class eFontStyle : uint8_t {
    FONT_GOTHIC,
    FONT_SUBTITLES,
    FONT_MENU,
    FONT_PRICEDOWN
};

enum class eFontTextureName : uint8_t {
    FONT2 = 0, // Gothic and Menu
    FONT1 = 1  // Subtitles and Pricedown
};

enum class eFontTextureStyle : uint8_t {
    SUBTITLES_AND_GOTHIC = 0,
    PRICEDOWN            = 1,
    MENU                 = 2
};

enum class eFontAlignment : int32_t {
    ALIGN_LEFT,
    ALIGN_CENTER,
    ALIGN_RIGHT
};

// tFontData - one entry per font, filled from DATA/FONTS.DAT.
struct tFontData {
    std::array<uint8_t, 208> PropValues{};
    uint8_t SpaceValue   = 0;
    uint8_t UnpropValue  = 0;

    // FIX_BUGS: the original reads past the array for '!' with FONT_PRICEDOWN.
    uint8_t GetPropValue(uint8_t idx) const {
        if (idx == 208) return SpaceValue;
        if (idx == 209) return UnpropValue;
        return PropValues[idx];
    }
};

class CFont {
public:
    // CFont::Initialise (0x5BA690) + CFont::LoadFontValues (0x7187C0).
    bool Load(const RwTexture* font2, const RwTexture* font1,
              const uint8_t* fontsDat, size_t fontsDatSize);

    bool IsLoaded() const { return m_Font[0] != nullptr; }

    // --- style setters (0x719380..0x719610) ---
    void SetScale(float w, float h);
    void SetScaleForCurrentLanguage(float w, float h) { SetScale(w, h); } // american.gxt only for now
    void SetColor(CRGBA color);
    void SetFontStyle(eFontStyle style);
    void SetDropColor(CRGBA color);
    void SetDropShadowPosition(uint8_t amount) { m_Details.DropAmount = amount; }
    void SetEdge(uint8_t amount) { m_Details.EdgeAmount = amount; }
    void SetProportional(bool on) { m_Details.Proportional = on; }
    void SetOrientation(eFontAlignment align);
    void SetWrapx(float x) { m_Details.WrapEnd = x; }
    void SetCentreSize(float w) { m_Details.CentreX = w; }
    void SetRightJustifyWrap(float w) { m_Details.RightJustifyWrap = w; }
    void SetJustify(bool on) { m_Details.Justify = on; }
    void SetBackground(bool on, bool outline) { m_Details.Background = on; m_Details.BackgroundOutline = outline; }
    void SetBackgroundColor(CRGBA color) { m_Details.BackgroundColor = color; }
    void SetAlphaFade(float fade) { m_Details.AlphaFade = fade; }
    void InitPerFrame();

    // --- drawing ---
    // CFont::PrintString(float,float,const GxtChar*) (0x71A700) with the
    // ProcessStringToDisplay wrapping path folded in.
    void PrintString(Surface& surface, float x, float y, const std::u16string& text);

    // CFont::GetStringWidth (0x71A0E0)
    float GetStringWidth(const std::u16string& text) const;
    // CFont::GetHeight (0x7196D0-ish)
    float GetHeight() const;
    int   GetNumberLines(float x, float y, const std::u16string& text) const;

    // CFont::GetCharacterSize (0x719750)
    float GetCharacterSize(uint8_t letterId) const;

private:
    void PrintChar(Surface& surface, float x, float y, uint8_t character) const;
    void DrawRawGlyph(Surface& surface, float x, float y, uint8_t letter, CRGBA color) const;
    void DrawLine(Surface& surface, float x, float y, const std::u16string& line) const;
    static uint8_t RemapCharacterWithoutGraphic(uint8_t letter);
    static uint8_t FindSubFontCharacter(uint8_t letterId, eFontTextureStyle style);

    struct Details {
        CRGBA             Color{ 255, 255, 255, 255 };
        float             ScaleX = 1.0f;
        float             ScaleY = 1.0f;
        bool              Justify = false;
        bool              Centre = false;
        bool              RightJustify = false;
        bool              Background = false;
        bool              BackgroundOutline = false;
        bool              Proportional = true;
        float             AlphaFade = 255.0f;
        CRGBA             BackgroundColor{ 128, 128, 128, 128 };
        float             WrapEnd = 640.0f;
        float             CentreX = 640.0f;
        float             RightJustifyWrap = 0.0f;
        eFontTextureName  FontTextureName = eFontTextureName::FONT2;
        eFontTextureStyle FontTextureStyle = eFontTextureStyle::SUBTITLES_AND_GOTHIC;
        uint8_t           DropAmount = 0;
        CRGBA             DropColor{ 0, 0, 0, 255 };
        uint8_t           EdgeAmount = 0;
    };

    const RwTexture* m_Font[2] = { nullptr, nullptr }; // FONT2, FONT1
    std::array<tFontData, 2> m_FontData{};
    Details m_Details{};
};

} // namespace frontend
