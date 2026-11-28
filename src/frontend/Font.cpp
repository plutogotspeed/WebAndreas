#include "Font.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace frontend {

namespace {

// A glyph cell in the atlas: 16 columns; the vertical pitch is 1/12.8, which is
// what PrintChar's `vBase / 12.8f` encodes (cells are 40 px tall in a 512 px map).
constexpr float kGlyphCellV = 0.078125f; // 1/12.8
constexpr float kUVInsetV0 = 0.0021f;
constexpr float kUVInsetV1 = 0.076025f;
constexpr float kUVInsetU  = 0.0615f;

} // namespace

// CFont::LoadFontValues (0x7187C0) - DATA/FONTS.DAT
bool CFont::Load(const RwTexture* font2, const RwTexture* font1,
                 const uint8_t* fontsDat, size_t fontsDatSize) {
    if (!font2 || !font1 || !fontsDat || !fontsDatSize) {
        printf("[font] missing font atlas or fonts.dat\n");
        return false;
    }
    m_Font[0] = font2;
    m_Font[1] = font1;

    std::string text(reinterpret_cast<const char*>(fontsDat), fontsDatSize);

    enum class Section { NONE, PROP, UNPROP, SPACE, FONT_ID };
    Section section = Section::NONE;
    int  fontId = -1;
    int  propLines = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;

        // strip CR and comments ('#' starts a trailing remark in fonts.dat)
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();

        if (line.empty()) continue;

        if (line == "[FONT_ID]")       { section = Section::FONT_ID; propLines = 0; continue; }
        if (line == "[PROP]")          { section = Section::PROP;    propLines = 0; continue; }
        if (line == "[UNPROP]")        { section = Section::UNPROP;  continue; }
        if (line == "[REPLACEMENT_SPACE_CHAR]") { section = Section::SPACE; continue; }
        if (line.front() == '[') { section = Section::NONE; continue; }

        // A numeric line: either a [PROP] row of 8 values, or the single value
        // for [UNPROP] / [REPLACEMENT_SPACE_CHAR] that follows its tag.
        int values[8] = {};
        int n = 0;
        const char* p = line.c_str();
        while (n < 8) {
            char* end = nullptr;
            const long v = std::strtol(p, &end, 10);
            if (end == p) break;
            values[n++] = int(v);
            p = end;
        }
        if (n == 0) continue;

        if (section == Section::FONT_ID && n == 1) {
            fontId = values[0];
            propLines = 0;
            if (fontId < 0 || fontId > 1) fontId = -1;
        } else if (fontId >= 0 && section == Section::PROP && n == 8 && propLines < 26) {
            for (int i = 0; i < 8; i++) {
                m_FontData[size_t(fontId)].PropValues[size_t(propLines) * 8 + size_t(i)] = uint8_t(values[i]);
            }
            propLines++;
        } else if (fontId >= 0 && n == 1 && section == Section::UNPROP) {
            m_FontData[size_t(fontId)].UnpropValue = uint8_t(values[0]);
        } else if (fontId >= 0 && n == 1 && section == Section::SPACE) {
            m_FontData[size_t(fontId)].SpaceValue = uint8_t(values[0]);
        }
    }

    return true;
}

void CFont::InitPerFrame() {
    m_Details.EdgeAmount = 0;
    m_Details.DropAmount = 0;
}

void CFont::SetScale(float w, float h) {
    m_Details.ScaleX = w;
    m_Details.ScaleY = h;
}

// 0x719430
void CFont::SetColor(CRGBA color) {
    m_Details.Color = color;
    if (m_Details.AlphaFade < 255.0f) {
        m_Details.Color.a = uint8_t(float(color.a) * m_Details.AlphaFade / 255.0f);
    }
}

// 0x719490
void CFont::SetFontStyle(eFontStyle style) {
    switch (style) {
    case eFontStyle::FONT_GOTHIC:
    case eFontStyle::FONT_MENU:
        m_Details.FontTextureName  = eFontTextureName::FONT2;
        m_Details.FontTextureStyle = (style == eFontStyle::FONT_MENU)
            ? eFontTextureStyle::MENU : eFontTextureStyle::SUBTITLES_AND_GOTHIC;
        break;
    case eFontStyle::FONT_SUBTITLES:
    case eFontStyle::FONT_PRICEDOWN:
        m_Details.FontTextureName  = eFontTextureName::FONT1;
        m_Details.FontTextureStyle = (style == eFontStyle::FONT_PRICEDOWN)
            ? eFontTextureStyle::PRICEDOWN : eFontTextureStyle::SUBTITLES_AND_GOTHIC;
        break;
    }
}

// 0x719510
void CFont::SetDropColor(CRGBA color) {
    m_Details.DropColor = color;
    if (m_Details.AlphaFade < 255.0f) {
        m_Details.DropColor.a = uint8_t(float(color.a) * m_Details.AlphaFade / 255.0f);
    }
}

// 0x719610
void CFont::SetOrientation(eFontAlignment align) {
    m_Details.Centre      = align == eFontAlignment::ALIGN_CENTER;
    m_Details.RightJustify = align == eFontAlignment::ALIGN_RIGHT;
}

// 0x719650
uint8_t CFont::RemapCharacterWithoutGraphic(uint8_t letter) {
    if (letter == 145) return 64;
    if (letter > 155) return 0;
    return letter;
}

// 0x7192C0
uint8_t CFont::FindSubFontCharacter(uint8_t letterId, eFontTextureStyle style) {
    if (style == eFontTextureStyle::PRICEDOWN) {
        switch (letterId) {
        case 1:  return 208;
        case 4:  return 93;
        case 7:  return 206;
        case 8:
        case 9:  return uint8_t(letterId + 86);
        case 14: return 207;
        case 26: return 154;
        default: break;
        }
    }

    if (letterId == 6) return 10;
    if (letterId >= 16 && letterId <= 25) return uint8_t(letterId + 128);
    if (letterId == 31) return 91;
    if (letterId >= 33 && letterId <= 58) return uint8_t(letterId + 122);
    if (letterId == 62) return 32;
    if (letterId >= 65 && letterId <= 90) return uint8_t(letterId + 90);
    if (letterId >= 96 && letterId <= 118) return uint8_t(letterId + 85);
    if (letterId >= 119 && letterId <= 140) return uint8_t(letterId + 62);
    if (letterId >= 141 && letterId <= 142) return 204;
    if (letterId == 143) return 205;
    return letterId;
}

// 0x719750
float CFont::GetCharacterSize(uint8_t letterId) const {
    uint8_t propValueIdx = letterId;
    if (letterId == '?') {
        letterId = 0;
        propValueIdx = 0;
    }
    if (m_Details.FontTextureStyle != eFontTextureStyle::SUBTITLES_AND_GOTHIC) {
        propValueIdx = FindSubFontCharacter(letterId, m_Details.FontTextureStyle);
    } else {
        propValueIdx = RemapCharacterWithoutGraphic(propValueIdx);
    }

    const auto& data = m_FontData[size_t(m_Details.FontTextureName)];
    const float value = m_Details.Proportional
        ? float(data.GetPropValue(propValueIdx))
        : float(data.UnpropValue);
    return (value + float(m_Details.EdgeAmount)) * m_Details.ScaleX;
}

// 0x7196D0-ish: y * 32 / 2 + y + y with y = Scale.y
float CFont::GetHeight() const {
    return m_Details.ScaleY * 16.0f + m_Details.ScaleY * 2.0f;
}

// 0x71A0E0
float CFont::GetStringWidth(const std::u16string& text) const {
    float width = 0.0f;
    for (char16_t c : text) {
        if (!c) break;
        if (c == u'\n') break; // first line only, like CFont::GetStringWidth
        if (c == u'~') break; // colour tags are not part of the menu strings we print
        width += GetCharacterSize(uint8_t(uint8_t(c) - 0x20));
    }
    return width;
}

// 0x718A10 + the atlas addressing from CFont::PrintChar
void CFont::DrawRawGlyph(Surface& surface, float x, float y, uint8_t letter, CRGBA color) const {
    if (!m_Font[0]) return;
    // PrintChar's `zeroed` case: index 0 (space) contributes advance only.
    if (!letter) return;
    if (x < 0.0f || x > 640.0f || y < 0.0f || y > 480.0f) return;

    const RwTexture& atlas = *m_Font[size_t(m_Details.FontTextureName)];

    const float u1    = float(letter % 16) / 16.0f;
    const float vBase = float(letter / 16);
    const float v19   = vBase / 12.8f;

    float v0, v1;
    float glyphHeight;
    if (letter < 0xC0) {
        v0 = v19 + kUVInsetV0;
        v1 = v19 + kUVInsetV1;
        glyphHeight = 20.0f * m_Details.ScaleY;
    } else {
        v0 = v19 + kUVInsetV0;
        v1 = v19 + kGlyphCellV - 0.016f;
        glyphHeight = 16.0f * m_Details.ScaleY;
    }

    const float u0 = u1;
    const float u2 = u1 + kUVInsetU;
    const CRect rect{ x, y, x + 32.0f * m_Details.ScaleX, y + glyphHeight };

    // RenderWare draws glyphs with the vertex colour and the atlas as a mask.
    surface.DrawSpriteUV(atlas, rect, u0, v0, u2, v1, color, /*colorise=*/true);
}

// CFont::PrintChar (0x718A10)
void CFont::PrintChar(Surface& surface, float x, float y, uint8_t character) const {
    uint8_t letter = character;
    if (!letter || letter == '?') {
        letter = 0;
    }
    if (m_Details.FontTextureStyle == eFontTextureStyle::PRICEDOWN && letter == 0xD0) {
        letter = 0;
    }
    DrawRawGlyph(surface, x, y, letter, m_Details.Color);
}

void CFont::DrawLine(Surface& surface, float x, float y, const std::u16string& line) const {
    float cursor = x;
    for (char16_t c : line) {
        if (!c) continue;

        uint8_t letter = uint8_t(uint8_t(c) - 0x20);
        uint8_t charId = letter;
        if (m_Details.FontTextureStyle != eFontTextureStyle::SUBTITLES_AND_GOTHIC) {
            charId = FindSubFontCharacter(letter, m_Details.FontTextureStyle);
            letter = charId;
        } else {
            letter = RemapCharacterWithoutGraphic(letter);
        }

        // The menu uses SetEdge(2): the original draws the glyph 8 times in the
        // drop colour around the centre before the coloured pass (0x719B40).
        if (m_Details.EdgeAmount) {
            const float d = float(m_Details.EdgeAmount);
            const CRGBA edge = m_Details.DropColor;
            DrawRawGlyph(surface, cursor + d, y - d, letter, edge);
            DrawRawGlyph(surface, cursor - d, y - d, letter, edge);
            DrawRawGlyph(surface, cursor + d, y + d, letter, edge);
            DrawRawGlyph(surface, cursor - d, y + d, letter, edge);
            DrawRawGlyph(surface, cursor + d, y,     letter, edge);
            DrawRawGlyph(surface, cursor - d, y,     letter, edge);
            DrawRawGlyph(surface, cursor,     y + d, letter, edge);
            DrawRawGlyph(surface, cursor,     y - d, letter, edge);
        }
        if (m_Details.DropAmount) {
            const float d = float(m_Details.DropAmount);
            DrawRawGlyph(surface, cursor + d, y + d, letter, m_Details.DropColor);
        }

        DrawRawGlyph(surface, cursor, y, letter, m_Details.Color);

        cursor += (float(m_FontData[size_t(m_Details.FontTextureName)].GetPropValue(charId))
                   + float(m_Details.EdgeAmount)) * m_Details.ScaleX;
    }
}

// CFont::ProcessStringToDisplay (0x71A600) - word wrap + alignment, then
// CFont::PrintString (0x71A700).
void CFont::PrintString(Surface& surface, float x, float y, const std::u16string& text) {
    if (text.empty() || text[0] == u'*') return;

    const float lineHeight = m_Details.ScaleY * 18.0f;

    // Split into words, greedily fill lines up to WrapEnd (left aligned text) or
    // the centre/right-justify width for the other orientations.
    std::vector<std::u16string> lines;

    // Some GXT strings carry explicit hard breaks ('\n'); ProcessStringToDisplay
    // treats those as line ends, so split on them before word wrapping.
    std::vector<std::u16string> paragraphs;
    {
        size_t start = 0;
        while (true) {
            const size_t br = text.find(u'\n', start);
            paragraphs.push_back(text.substr(start, br == std::u16string::npos ? std::u16string::npos : br - start));
            if (br == std::u16string::npos) break;
            start = br + 1;
        }
    }

    for (const auto& paragraph : paragraphs) {
    std::u16string current;
    size_t i = 0;
    while (i < paragraph.size()) {
        size_t space = paragraph.find(u' ', i);
        if (space == std::u16string::npos) space = paragraph.size();
        std::u16string word = paragraph.substr(i, space - i);
        i = space + 1;

        if (!word.empty() && word.back() == u'\r') word.pop_back();
        if (word.empty()) continue;

        const std::u16string candidate = current.empty() ? word : current + u" " + word;
        const float width = GetStringWidth(candidate);
        // Right-justified text wraps against RightJustifyWrap only when one was set;
        // otherwise it is a single line anchored at x (menu value columns).
        const float limit = m_Details.Centre
            ? m_Details.CentreX
            : (m_Details.RightJustify && m_Details.RightJustifyWrap > 0.0f
                   ? x - m_Details.RightJustifyWrap
                   : m_Details.WrapEnd);

        if (!current.empty() && width + (m_Details.Centre ? 0.0f : x) > limit) {
            lines.push_back(current);
            current = word;
        } else {
            current = candidate;
        }
    }
    if (!current.empty()) lines.push_back(current);
    } // paragraphs

    float lineY = y;
    for (const auto& line : lines) {
        float drawX = x;
        if (m_Details.Centre) {
            drawX = x - GetStringWidth(line) / 2.0f;
        } else if (m_Details.RightJustify) {
            drawX = x - GetStringWidth(line);
        }
        DrawLine(surface, drawX, lineY, line);
        lineY += lineHeight;
    }
}

int CFont::GetNumberLines(float x, float y, const std::u16string& text) const {
    if (text.empty()) return 0;
    // Mirrors the greedy wrap above; the menu only needs it for the ask screens.
    int lines = 1;
    std::u16string current;
    size_t i = 0;
    while (i < text.size()) {
        size_t space = text.find(u' ', i);
        if (space == std::u16string::npos) space = text.size();
        const std::u16string word = text.substr(i, space - i);
        i = space + 1;
        if (word.empty()) continue;
        const std::u16string candidate = current.empty() ? word : current + u" " + word;
        if (!current.empty() && GetStringWidth(candidate) + x > m_Details.WrapEnd) {
            lines++;
            current = word;
        } else {
            current = candidate;
        }
    }
    return lines;
}

} // namespace frontend
