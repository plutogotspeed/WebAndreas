#include "MenuManager.hpp"

#include "Sprite2d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace frontend {

namespace {

// MenuManager.h colour constants
constexpr CRGBA MENU_BG{ 0, 0, 0, 255 };
constexpr CRGBA MENU_SHADOW{ 0, 0, 0, 200 };
constexpr CRGBA MENU_TEXT_NORMAL{ 74, 90, 107, 255 };
constexpr CRGBA MENU_TEXT_SELECTED{ 172, 203, 241, 255 };
constexpr CRGBA MENU_TEXT_WHITE{ 255, 255, 255, 255 };
constexpr CRGBA HUD_COLOUR_BLACK{ 0, 0, 0, 255 };
constexpr CRGBA HUD_COLOUR_LIGHT_BLUE{ 172, 203, 241, 255 };

constexpr float SCREEN_WIDTH  = 640.0f;
constexpr float SCREEN_HEIGHT = 480.0f;

// MenuManager_Draw.cpp: DEFAULT_CONTENT_X/Y and the 30 px row pitch
constexpr float DEFAULT_CONTENT_X = 640.0f / 2.0f;
constexpr float DEFAULT_CONTENT_Y = 480.0f / 4.0f + 10.0f;
constexpr int   LINE_HEIGHT       = 30;

// Columns used by the right-hand value text and the option sliders.
constexpr float VALUE_COLUMN_X  = SCREEN_WIDTH - 40.0f; // SCREEN_STRETCH_FROM_RIGHT(40)
constexpr float SLIDER_COLUMN_X = 500.0f;               // StretchX(500)

const char* kResolutions[] = { "640 x 480 x 16", "800 x 600 x 32", "1024 x 768 x 32", "1280 x 720 x 32" };
constexpr int kResolutionCount = 4;

} // namespace

// The screens this port implements, transcribed from
// Frontend/MenuManager_Internal.h. Order matches the indices in Screen().
void CMenuManager::BuildTables() {
    static bool ready = false;
    if (ready) return;
    ready = true;

    // [0] SCREEN_STATS
    m_Screens[0] = { "FEP_STA", eMenuScreen::SCREEN_MAIN_MENU, 9, {
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_PLA", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 57, 120, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_MON", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_WEA", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_CRI", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_GAN", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_ACH", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_MIS", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_MSC", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_STATS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_MAIN_MENU, 320, 380, eFontAlignment::ALIGN_CENTER },
    } };

    // [1] SCREEN_START_GAME
    m_Screens[1] = { "FEH_LOA", eMenuScreen::SCREEN_MAIN_MENU, 4, {
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_NGA", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_START_GAME, 80, 150, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_LOA", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_START_GAME, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FES_DEL", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_START_GAME, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_MAIN_MENU, 490, 380, eFontAlignment::ALIGN_LEFT },
    } };

    // [2] SCREEN_AUDIO_SETTINGS
    m_Screens[2] = { "FEH_AUD", eMenuScreen::SCREEN_OPTIONS, 8, {
        { eMenuAction::SLIDER_RADIO_VOL, "FEA_MUS", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_AUDIO_SETTINGS, 57, 100, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::SLIDER_SFX_VOL,   "FEA_SFX", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_AUDIO_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_RADIO_EQ,  "FEA_BAS", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_AUDIO_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_RADIO_RETUNE, "FEA_ART", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_AUDIO_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FEA_TIT", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_AUDIO_SETTINGS, 320, 225, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::ENUM_RADIO_STATION, "FEA_RSS", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_AUDIO_SETTINGS, 57, 260, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FET_DEF", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_AUDIO_SETTINGS, 320, 367, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_OPTIONS, 0, 0, eFontAlignment::ALIGN_CENTER },
    } };

    // [3] SCREEN_DISPLAY_SETTINGS
    m_Screens[3] = { "FEH_DIS", eMenuScreen::SCREEN_OPTIONS, 9, {
        { eMenuAction::SLIDER_BRIGHTNESS, "FED_BRI", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 57, 127, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_LEGEND,   "MAP_LEG", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::ENUM_RADAR_MODE, "FED_RDR", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_HUD,      "FED_HUD", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_SUBTITLES, "FED_SUB", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_PHOTOS,   "FED_GLS", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_MENU, "FED_ADV", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 320, 320, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FET_DEF", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 320, 365, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_OPTIONS, 0, 0, eFontAlignment::ALIGN_CENTER },
    } };

    // [4] SCREEN_DISPLAY_ADVANCED
    m_Screens[4] = { "FEH_DIS", eMenuScreen::SCREEN_DISPLAY_SETTINGS, 8, {
        { eMenuAction::SLIDER_DRAW_DIST,   "FEM_LOD", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 57, 127, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_FRAMELIMITER, "FEM_FRM", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_WIDESCREEN,  "FED_WIS", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::ENUM_FX_QUALITY,    "FED_FXQ", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_MIPMAP,      "FED_MIP", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::ENUM_ANTIALIASING,  "FED_AAS", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::ENUM_RESOLUTION,    "FED_RES", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_DISPLAY_ADVANCED, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_BACK,   "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 320, 360, eFontAlignment::ALIGN_CENTER },
    } };

    // [5] SCREEN_LANGUAGE
    m_Screens[5] = { "FEH_LAN", eMenuScreen::SCREEN_OPTIONS, 3, {
        { eMenuAction::ENUM_LANGUAGE, "FEL_ENG", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_LANGUAGE, 320, 132, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::ENUM_LANGUAGE, "FEL_SPA", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_LANGUAGE, 0, 0, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 490, 380, eFontAlignment::ALIGN_LEFT },
    } };

    // [6] SCREEN_OPTIONS
    m_Screens[6] = { "FET_OPT", eMenuScreen::SCREEN_MAIN_MENU, 5, {
        { eMenuAction::MENU_ACTION_MENU, "FEO_CON", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_CONTROLLER_SETUP, 210, 152, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_MENU, "FEO_AUD", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_AUDIO_SETTINGS, 0, 0, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_MENU, "FEO_DIS", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_DISPLAY_SETTINGS, 0, 0, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_MENU, "FEH_LAN", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_LANGUAGE, 0, 0, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_MAIN_MENU, 490, 380, eFontAlignment::ALIGN_LEFT },
    } };

    // [7] SCREEN_MAIN_MENU
    m_Screens[7] = { "FEM_MM", eMenuScreen::SCREEN_NONE, 3, {
        { eMenuAction::MENU_ACTION_MENU, "FEP_STG", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_START_GAME, 320, 170, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_MENU, "FEP_OPT", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_OPTIONS, 0, 0, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_MENU, "FEP_QUI", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_QUIT_GAME_ASK, 0, 0, eFontAlignment::ALIGN_CENTER },
    } };

    // [8] SCREEN_QUIT_GAME_ASK
    m_Screens[8] = { "FET_QG", eMenuScreen::SCREEN_MAIN_MENU, 3, {
        { eMenuAction::MENU_ACTION_TEXT, "FEQ_SRE", eMenuEntryType::TI_STRING, eMenuScreen::SCREEN_MAIN_MENU, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_BACK, "FEM_NO", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_MAIN_MENU, 320, 215, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_QUIT, "FEM_YES", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_MAIN_MENU, 320, 240, eFontAlignment::ALIGN_CENTER },
    } };

    // [9] SCREEN_CONTROLLER_SETUP
    m_Screens[9] = { "FET_CTL", eMenuScreen::SCREEN_OPTIONS, 5, {
        { eMenuAction::ENUM_CONTROL_TYPE, "FEC_CFG", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_CONTROLLER_SETUP, 57, 150, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FEC_RED", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_CONTROLLER_SETUP, 320, 195, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_MENU, "FEC_CFG", eMenuEntryType::TI_MOUSEJOYPAD, eMenuScreen::SCREEN_MOUSE_SETTINGS, 0, 0, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_UNAVAILABLE, "FET_DEF", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_CONTROLLER_SETUP, 320, 275, eFontAlignment::ALIGN_CENTER },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_OPTIONS, 0, 0, eFontAlignment::ALIGN_CENTER },
    } };

    // [10] SCREEN_MOUSE_SETTINGS
    m_Screens[10] = { "FEC_MOU", eMenuScreen::SCREEN_CONTROLLER_SETUP, 5, {
        { eMenuAction::SLIDER_MOUSE_SENS, "FEC_MSH", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_MOUSE_SETTINGS, 40, 130, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_MOUSE_INVERT_Y, "FEC_IVV", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_MOUSE_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_MOUSE_STEERING, "FET_MST", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_MOUSE_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_MOUSE_FLY,      "FET_MFL", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_MOUSE_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_CONTROLLER_SETUP, 320, 290, eFontAlignment::ALIGN_CENTER },
    } };

    // [11] SCREEN_JOYPAD_SETTINGS
    m_Screens[11] = { "FEJ_TIT", eMenuScreen::SCREEN_CONTROLLER_SETUP, 7, {
        { eMenuAction::TOGGLE_JOY_INV_X, "FEJ_INX", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_JOYPAD_SETTINGS, 40, 130, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_JOY_INV_Y, "FEJ_INY", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_JOYPAD_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_JOY_SWAP1, "FEJ_INA", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_JOYPAD_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_JOY_INV_X2, "FEJ_RNX", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_JOYPAD_SETTINGS, 40, 245, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_JOY_INV_Y2, "FEJ_RNY", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_JOYPAD_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::TOGGLE_JOY_SWAP2, "FEJ_RNA", eMenuEntryType::TI_OPTION, eMenuScreen::SCREEN_JOYPAD_SETTINGS, 0, 0, eFontAlignment::ALIGN_LEFT },
        { eMenuAction::MENU_ACTION_BACK, "FEDS_TB", eMenuEntryType::TI_ENTER, eMenuScreen::SCREEN_CONTROLLER_SETUP, 320, 370, eFontAlignment::ALIGN_CENTER },
    } };

    // DrawStandardMenus resolves the 0,0 positions (take the previous row's
    // position, one LINE_HEIGHT down) on the first draw; do it once here.
    for (auto& screen : m_Screens) {
        for (int i = 0; i < screen.count; i++) {
            auto& item = screen.items[i];
            if (item.x != 0.0f || item.y != 0.0f) continue;
            item.x = screen.items[i - 1].x;
            item.y = screen.items[i - 1].y + float(LINE_HEIGHT);
        }
    }
}

const CMenuScreen& CMenuManager::Screen() const {
    switch (m_nCurrentScreen) {
    case eMenuScreen::SCREEN_STATS:              return m_Screens[0];
    case eMenuScreen::SCREEN_START_GAME:         return m_Screens[1];
    case eMenuScreen::SCREEN_AUDIO_SETTINGS:     return m_Screens[2];
    case eMenuScreen::SCREEN_DISPLAY_SETTINGS:   return m_Screens[3];
    case eMenuScreen::SCREEN_DISPLAY_ADVANCED:   return m_Screens[4];
    case eMenuScreen::SCREEN_LANGUAGE:           return m_Screens[5];
    case eMenuScreen::SCREEN_OPTIONS:            return m_Screens[6];
    case eMenuScreen::SCREEN_MAIN_MENU:          return m_Screens[7];
    case eMenuScreen::SCREEN_QUIT_GAME_ASK:      return m_Screens[8];
    case eMenuScreen::SCREEN_CONTROLLER_SETUP:   return m_Screens[9];
    case eMenuScreen::SCREEN_MOUSE_SETTINGS:     return m_Screens[10];
    case eMenuScreen::SCREEN_JOYPAD_SETTINGS:    return m_Screens[11];
    default:                                     return m_Screens[7];
    }
}

void CMenuManager::Init(const text::GxtDictionary& gxt, CFont& font,
                        const TxdDictionary* frontend1, const TxdDictionary* sprites,
                        const TxdDictionary* pcSprites) {
    m_Gxt  = &gxt;
    m_Font = &font;
    m_Frontend1 = frontend1;
    m_Arrow = frontend1 ? frontend1->Find("arrow") : nullptr;
    m_Sprites = sprites;
    m_PcSprites = pcSprites;

    BuildTables();

    // CMenuManager::Initialise: m_nCurrentScreen = SCREEN_INITIAL, and
    // DrawFrontEnd then resolves INITIAL to MAIN_MENU while m_bMainMenuSwitch.
    m_nCurrentScreen = eMenuScreen::SCREEN_MAIN_MENU;
    m_nCurrentScreenItem = 0;
}

// CMenuManager::DrawFrontEnd (0x57C290)
void CMenuManager::DrawFrontEnd(Surface& surface) {
    m_Font->SetAlphaFade(255.0f);
    m_Font->InitPerFrame();
    DrawBackground(surface);
}

// CMenuManager::DrawBackground's GetSpriteId (0x57B750) - returns the
// FrontEndFilenames[] index of the sprite this screen draws.
int CMenuManager::BackgroundSpriteId() const {
    switch (m_nCurrentScreen) {
    case eMenuScreen::SCREEN_STATS:
    case eMenuScreen::SCREEN_LANGUAGE:
    case eMenuScreen::SCREEN_QUIT_GAME_ASK:      return 15; // FRONTEND_SPRITE_BACK4
    case eMenuScreen::SCREEN_START_GAME:
    case eMenuScreen::SCREEN_OPTIONS:            return 14; // FRONTEND_SPRITE_BACK3
    case eMenuScreen::SCREEN_AUDIO_SETTINGS:     return 16; // FRONTEND_SPRITE_BACK5
    case eMenuScreen::SCREEN_DISPLAY_SETTINGS:
    case eMenuScreen::SCREEN_DISPLAY_ADVANCED:   return 18; // FRONTEND_SPRITE_BACK7
    case eMenuScreen::SCREEN_CONTROLLER_SETUP:
    case eMenuScreen::SCREEN_MOUSE_SETTINGS:     return 17; // FRONTEND_SPRITE_BACK6
    default:                                     return 19; // FRONTEND_SPRITE_BACK8
    }
}

const RwTexture* CMenuManager::BackgroundSprite() const {
    if (!m_Sprites) return nullptr;
    static const char* kBackNames[] = {
        "back2", "back3", "back4", "back5", "back6", "back7", "back8",
    };
    const int id = BackgroundSpriteId();
    if (id < 13 || id > 19) return nullptr;
    return m_Sprites->Find(kBackNames[id - 13]);
}

// CMenuManager::DrawBackground's GetBackgroundRect (0x57B750). The reversed
// case labels are eMenuScreen names, but the switch operand is m_BackgroundSprite
// and those constants' *values* are the sprite indices above (13..19), so the
// placements by sprite are:
//   13 back2, 14 back3, 15 back4, 17 back6, 18 back7 -> right-hand 256px box
//   16 back5 (audio setup)                          -> centred 256px box
//   19 back8 (main menu)                            -> right half, 200px tall
CRect CMenuManager::BackgroundRectFor(int spriteId) const {
    switch (spriteId) {
    case 13: // back2
    case 14: // back3
    case 15: // back4
    case 17: // back6
    case 18: // back7
        return { SCREEN_WIDTH - 256.0f, 0.0f, SCREEN_WIDTH, 256.0f };
    case 16: // back5
        return { SCREEN_WIDTH / 2.0f - 128.0f, 0.0f, SCREEN_WIDTH / 2.0f + 128.0f, 256.0f };
    case 19: // back8
        return { SCREEN_WIDTH / 2.0f, 0.0f, SCREEN_WIDTH, 200.0f };
    default:
        return {};
    }
}

// CMenuManager::DrawBackground (0x57B750) - MENU_BG fill, the screen's artwork
// in the top-right 256x256 box, then the title and items (DrawStandardMenus).
void CMenuManager::DrawBackground(Surface& surface) {
    const CRect screenRect{ -5.0f, -5.0f, SCREEN_WIDTH + 5.0f, SCREEN_HEIGHT + 5.0f };
    CSprite2d::DrawRect(surface, screenRect, MENU_BG);

    if (const auto* art = BackgroundSprite()) {
        surface.DrawSprite(*art, BackgroundRectFor(BackgroundSpriteId()), CRGBA{ 255, 255, 255, 255 });
    }

    DrawStandardMenus(surface);
    DrawMouse(surface);
}

// CMenuManager::DisplaySlider (0x57A...): 16 bars, active ones in the selected
// text colour, each with a 2px offset shadow.
int CMenuManager::DisplaySlider(Surface& surface, float x, float y, float barHeight1,
                                float barHeight2, float length, float value, int barSpacing) {
    constexpr int   NUM_BARS               = 16;
    constexpr float BAR_WIDTH_FACTOR       = 1.0f / NUM_BARS;
    constexpr float VALUE_THRESHOLD_OFFSET = BAR_WIDTH_FACTOR / 2.0f;

    const float maxBarHeight = std::max(barHeight1, barHeight2);
    int lastActiveBarX = 0;

    for (int i = 0; i < NUM_BARS; i++) {
        const float barIndex     = float(i);
        const float currentBarX  = x + barIndex * length * BAR_WIDTH_FACTOR;
        const float barFreeSpace = (barHeight1 * (NUM_BARS - barIndex) + barHeight2 * barIndex) * BAR_WIDTH_FACTOR;

        const CRGBA barColor = barIndex * BAR_WIDTH_FACTOR + VALUE_THRESHOLD_OFFSET < value
            ? MENU_TEXT_SELECTED
            : MENU_TEXT_NORMAL;
        if (barColor.r == MENU_TEXT_SELECTED.r) lastActiveBarX = int(currentBarX);

        const CRect barRect{ currentBarX, y + maxBarHeight - barFreeSpace,
                             currentBarX + float(barSpacing), y + maxBarHeight };

        CSprite2d::DrawRect(surface, CRect{ barRect.left + 2.0f, barRect.bottom + 2.0f,
                                            barRect.right + 2.0f, barRect.top + 2.0f }, MENU_SHADOW);
        CSprite2d::DrawRect(surface, barRect, barColor);
    }
    return lastActiveBarX;
}

// CAERadioTrackManager::GetRadioStationNameKey (0x4E8380): RADIO_OFF -> FEA_NON,
// RADIO_USER_TRACKS -> FEA_MP3, every other station -> FEA_R{id-1}.
std::u16string CMenuManager::RadioStationName() const {
    const int id = m_Prefs.radioStation;
    if (id == 13) return m_Gxt->Get("FEA_NON");       // RADIO_OFF
    if (id == 12) return m_Gxt->Get("FEA_MP3");       // RADIO_USER_TRACKS
    if (id <= 0) return {};                           // RADIO_EMERGENCY_AA has no name
    char key[8];
    std::snprintf(key, sizeof key, "FEA_R%d", id - 1);
    return m_Gxt->Get(key);
}

// CMenuManager::ScrollRadioStations (0x573A00)
void CMenuManager::ScrollRadioStations(int numStations) {
    if (m_Prefs.radioStation <= 0) return; // RADIO_EMERGENCY_AA is never selectable
    int station = m_Prefs.radioStation + numStations;
    if (station <= 0) station = 13;  // RADIO_OFF
    if (station >= 14) station = 1;  // RADIO_CLASSIC_HIP_HOP
    m_Prefs.radioStation = station;
}

// CMenuManager::PrintRadioStationList (0x5746F0) - the station logo strip on the
// audio screen: every logo dimmed, the selected one large and white.
void CMenuManager::PrintRadioStationList(Surface& surface) {
    if (!m_Frontend1) return;

    // FrontEndFilenames[] order == eRadioID order (fronten1.txd sprite names).
    static const char* kRadioSprites[] = {
        "arrow",
        "radio_playback", "radio_krose", "radio_KDST", "radio_bounce", "radio_SFUR",
        "radio_RLS", "radio_RADIOX", "radio_csr", "radio_kjah", "radio_mastersounds",
        "radio_wctr", "radio_TPLAYER",
    };
    constexpr int kRadioSpriteCount = int(sizeof(kRadioSprites) / sizeof(kRadioSprites[0]));

    // draw all, except current
    for (int i = 1; i < kRadioSpriteCount; i++) {
        if (m_Prefs.radioStation == i) continue;
        const auto* logo = m_Frontend1->Find(kRadioSprites[i]);
        if (!logo) continue;
        const float x = float(47 * (i - 1) + 44);
        surface.DrawSprite(*logo, CRect{ x, 300.0f, x + 35.0f, 335.0f },
                           CRGBA{ MENU_TEXT_WHITE.r, MENU_TEXT_WHITE.g, MENU_TEXT_WHITE.b, 30 });
    }

    // highlight current radio station
    if (m_Prefs.radioStation > 0 && m_Prefs.radioStation < kRadioSpriteCount) {
        const auto* logo = m_Frontend1->Find(kRadioSprites[m_Prefs.radioStation]);
        if (logo) {
            const float x = float(47 * m_Prefs.radioStation - 15);
            surface.DrawSprite(*logo, CRect{ x, 290.0f, x + 60.0f, 350.0f }, MENU_TEXT_WHITE);
        }
    }
}

// DrawStandardMenus' right column: the current value of an option row.
std::u16string CMenuManager::ValueText(const CMenuItem& item) const {
    // The language screen lists the languages themselves; there is no value column
    auto onOff = [this](bool v) { return m_Gxt->Get(v ? "FEM_ON" : "FEM_OFF"); };
    if (m_nCurrentScreen == eMenuScreen::SCREEN_LANGUAGE) return {};

    switch (item.action) {
    case eMenuAction::TOGGLE_SUBTITLES:      return onOff(m_Prefs.subtitles);
    case eMenuAction::TOGGLE_WIDESCREEN:     return onOff(m_Prefs.widescreen);
    case eMenuAction::TOGGLE_FRAMELIMITER:   return onOff(m_Prefs.frameLimiter);
    case eMenuAction::TOGGLE_RADIO_EQ:       return onOff(m_Prefs.radioEq);
    case eMenuAction::TOGGLE_RADIO_RETUNE:   return onOff(m_Prefs.radioRetune);
    case eMenuAction::TOGGLE_LEGEND:         return onOff(m_Prefs.mapLegend);
    case eMenuAction::TOGGLE_HUD:            return onOff(m_Prefs.hudOn);
    case eMenuAction::TOGGLE_MIPMAP:         return onOff(m_Prefs.mipMapping);
    case eMenuAction::TOGGLE_PHOTOS:         return onOff(m_Prefs.savePhotos);
    case eMenuAction::TOGGLE_MOUSE_INVERT_Y: return onOff(m_Prefs.mouseInvertY);
    case eMenuAction::TOGGLE_MOUSE_STEERING: return onOff(m_Prefs.mouseSteer);
    case eMenuAction::TOGGLE_MOUSE_FLY:      return onOff(m_Prefs.mouseFly);
    case eMenuAction::TOGGLE_JOY_INV_X:      return onOff(m_Prefs.joyInvX);
    case eMenuAction::TOGGLE_JOY_INV_Y:      return onOff(m_Prefs.joyInvY);
    case eMenuAction::TOGGLE_JOY_SWAP1:      return onOff(m_Prefs.joySwap1);
    case eMenuAction::TOGGLE_JOY_INV_X2:     return onOff(m_Prefs.joyInvX2);
    case eMenuAction::TOGGLE_JOY_INV_Y2:     return onOff(m_Prefs.joyInvY2);
    case eMenuAction::TOGGLE_JOY_SWAP2:      return onOff(m_Prefs.joySwap2);
    case eMenuAction::ENUM_RADAR_MODE: {
        // eRadarMode order: MAPS_AND_BLIPS, BLIPS_ONLY, OFF
        static const char* kModes[] = { "FED_RDM", "FED_RDB", "FEM_OFF" };
        return m_Gxt->Get(kModes[m_Prefs.radarMode]);
    }
    case eMenuAction::ENUM_FX_QUALITY: {
        static const char* kQual[] = { "FED_FXL", "FED_FXM", "FED_FXH", "FED_FXV" };
        return m_Gxt->Get(kQual[m_Prefs.fxQuality]);
    }
    case eMenuAction::ENUM_LANGUAGE: {
        static const char* kLangs[] = { "FEL_ENG", "FEL_FRE", "FEL_GER", "FEL_ITA", "FEL_SPA" };
        return m_Gxt->Get(kLangs[m_Prefs.language]);
    }
    case eMenuAction::ENUM_CONTROL_TYPE:
        return m_Gxt->Get(m_Prefs.controlType == 0 ? "FET_SCN" : "FET_CCN");
    case eMenuAction::ENUM_ANTIALIASING: {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%d", m_Prefs.antialiasing);
        return m_Gxt->Get(m_Prefs.antialiasing == 0 ? "FEM_OFF" : buf);
    }
    case eMenuAction::ENUM_RESOLUTION: {
        std::string s = kResolutions[m_Prefs.resolution];
        return std::u16string(s.begin(), s.end());
    }
    case eMenuAction::ENUM_RADIO_STATION:  return RadioStationName();
    default:
        return {};
    }
}

// Slider 0..1 for the slider rows, -1 otherwise.
float CMenuManager::SliderValue(const CMenuItem& item) const {
    switch (item.action) {
    case eMenuAction::SLIDER_BRIGHTNESS:  return m_Prefs.brightness;
    case eMenuAction::SLIDER_RADIO_VOL:   return float(m_Prefs.radioVolume) / 64.0f;
    case eMenuAction::SLIDER_SFX_VOL:     return float(m_Prefs.sfxVolume) / 64.0f;
    case eMenuAction::SLIDER_DRAW_DIST:   return (m_Prefs.drawDistance - 0.925f) / 0.875f;
    case eMenuAction::SLIDER_MOUSE_SENS:  return m_Prefs.mouseSens / 0.005f;
    default:                              return -1.0f;
    }
}

// CMenuManager::ProcessUserInput's left/right handling for option rows.
void CMenuManager::AdjustOption(const CMenuItem& item, int direction) {
    const float step = float(direction);
    auto cycle = [direction](int& v, int count) {
        v = (v + (direction > 0 ? 1 : count - 1)) % count;
    };
    auto toggle = [direction](bool& v) { v = !v; };

    switch (item.action) {
    case eMenuAction::SLIDER_BRIGHTNESS:
        m_Prefs.brightness = std::clamp(m_Prefs.brightness + step / 16.0f, 0.0f, 1.0f); break;
    case eMenuAction::SLIDER_RADIO_VOL:
        m_Prefs.radioVolume = std::clamp(m_Prefs.radioVolume + direction, 0, 64); break;
    case eMenuAction::SLIDER_SFX_VOL:
        m_Prefs.sfxVolume = std::clamp(m_Prefs.sfxVolume + direction, 0, 64); break;
    case eMenuAction::SLIDER_DRAW_DIST:
        m_Prefs.drawDistance = std::clamp(m_Prefs.drawDistance + step * 0.055f, 0.925f, 1.8f); break;
    case eMenuAction::SLIDER_MOUSE_SENS:
        m_Prefs.mouseSens = std::clamp(m_Prefs.mouseSens + step * 0.0003125f, 0.0f, 0.005f); break;

    case eMenuAction::TOGGLE_SUBTITLES:      toggle(m_Prefs.subtitles); break;
    case eMenuAction::TOGGLE_WIDESCREEN:     toggle(m_Prefs.widescreen); break;
    case eMenuAction::TOGGLE_FRAMELIMITER:   toggle(m_Prefs.frameLimiter); break;
    case eMenuAction::TOGGLE_RADIO_EQ:       toggle(m_Prefs.radioEq); break;
    case eMenuAction::TOGGLE_RADIO_RETUNE:   toggle(m_Prefs.radioRetune); break;
    case eMenuAction::TOGGLE_LEGEND:         toggle(m_Prefs.mapLegend); break;
    case eMenuAction::TOGGLE_HUD:            toggle(m_Prefs.hudOn); break;
    case eMenuAction::TOGGLE_MIPMAP:         toggle(m_Prefs.mipMapping); break;
    case eMenuAction::TOGGLE_PHOTOS:         toggle(m_Prefs.savePhotos); break;
    case eMenuAction::TOGGLE_MOUSE_INVERT_Y: toggle(m_Prefs.mouseInvertY); break;
    case eMenuAction::TOGGLE_MOUSE_STEERING: toggle(m_Prefs.mouseSteer); break;
    case eMenuAction::TOGGLE_MOUSE_FLY:      toggle(m_Prefs.mouseFly); break;
    case eMenuAction::TOGGLE_JOY_INV_X:      toggle(m_Prefs.joyInvX); break;
    case eMenuAction::TOGGLE_JOY_INV_Y:      toggle(m_Prefs.joyInvY); break;
    case eMenuAction::TOGGLE_JOY_SWAP1:      toggle(m_Prefs.joySwap1); break;
    case eMenuAction::TOGGLE_JOY_INV_X2:     toggle(m_Prefs.joyInvX2); break;
    case eMenuAction::TOGGLE_JOY_INV_Y2:     toggle(m_Prefs.joyInvY2); break;
    case eMenuAction::TOGGLE_JOY_SWAP2:      toggle(m_Prefs.joySwap2); break;

    case eMenuAction::ENUM_RADAR_MODE:     cycle(m_Prefs.radarMode, 3); break;
    case eMenuAction::ENUM_FX_QUALITY:     cycle(m_Prefs.fxQuality, 4); break;
    case eMenuAction::ENUM_CONTROL_TYPE:   cycle(m_Prefs.controlType, 2); break;
    case eMenuAction::ENUM_ANTIALIASING:   cycle(m_Prefs.antialiasing, 4); break;
    case eMenuAction::ENUM_RESOLUTION:     cycle(m_Prefs.resolution, kResolutionCount); break;
    case eMenuAction::ENUM_LANGUAGE:       cycle(m_Prefs.language, 5); break;
    case eMenuAction::ENUM_RADIO_STATION:  ScrollRadioStations(direction); break;
    default: break;
    }
}

// DrawStandardMenus (0x5794A0)
void CMenuManager::DrawStandardMenus(Surface& surface) {
    const auto& screen = Screen();

    // 0x5794A0: the radio logo strip belongs to the audio screen's title pass.
    if (m_nCurrentScreen == eMenuScreen::SCREEN_AUDIO_SETTINGS) {
        PrintRadioStationList(surface);
    }

    // Title: FONT_GOTHIC, 1.3 x 2.1, edge 1, light blue on black, at (40, 28)
    if (screen.title && *screen.title) {
        m_Font->SetOrientation(eFontAlignment::ALIGN_LEFT);
        m_Font->SetFontStyle(eFontStyle::FONT_GOTHIC);
        m_Font->SetScale(1.3f, 2.1f);
        m_Font->SetEdge(1);
        m_Font->SetProportional(true);
        m_Font->SetWrapx(SCREEN_WIDTH - 10.0f);
        m_Font->SetColor(HUD_COLOUR_LIGHT_BLUE);
        m_Font->SetDropColor(HUD_COLOUR_BLACK);
        m_Font->PrintString(surface, 40.0f, 28.0f, m_Gxt->Get(screen.title));
    }

    // Text item (the quit confirmation question): FONT_SUBTITLES, 0.49 x 1.2
    if (screen.count && screen.items[0].action == eMenuAction::MENU_ACTION_TEXT) {
        m_Font->SetWrapx(SCREEN_WIDTH - 40.0f);
        m_Font->SetFontStyle(eFontStyle::FONT_SUBTITLES);
        m_Font->SetScale(0.49f, 1.2f);
        m_Font->SetOrientation(eFontAlignment::ALIGN_LEFT);
        m_Font->SetEdge(2);
        m_Font->SetProportional(true);
        m_Font->SetDropColor(MENU_BG);
        m_Font->SetColor(MENU_TEXT_NORMAL);
        m_Font->PrintString(surface, 60.0f, 97.0f, DescriptionKey(screen));
        m_Font->SetWrapx(SCREEN_WIDTH - 10.0f);
    }

    for (int i = 0; i < screen.count; i++) {
        const auto& item = screen.items[i];
        if (item.action == eMenuAction::MENU_ACTION_TEXT) continue;

        m_Font->SetFontStyle(eFontStyle::FONT_MENU);
        m_Font->SetScale(0.7f, 1.0f);
        m_Font->SetEdge(2);
        m_Font->SetProportional(true);
        m_Font->SetDropColor(HUD_COLOUR_BLACK);
        m_Font->SetColor(i == m_nCurrentScreenItem ? MENU_TEXT_SELECTED : MENU_TEXT_NORMAL);
        m_Font->SetOrientation(item.align);

        m_Font->PrintString(surface, item.x, item.y, m_Gxt->Get(item.name));

        // Right column: the option's current value (SCREEN_STRETCH_FROM_RIGHT(40))
        if (const auto value = ValueText(item); !value.empty()) {
            // The value is a single line right-justified at the column, never wrapped
            // ("640 x 480 x 16" must not break across rows).
            m_Font->SetEdge(1);
            m_Font->SetOrientation(eFontAlignment::ALIGN_RIGHT);
            m_Font->SetWrapx(SCREEN_WIDTH * 4.0f);
            m_Font->PrintString(surface, VALUE_COLUMN_X, item.y, value);
            m_Font->SetWrapx(SCREEN_WIDTH - 10.0f);
            m_Font->SetEdge(2);
        }

        // Slider rows: 16 bars under/right of the label
        if (const float value = SliderValue(item); value >= 0.0f) {
            DisplaySlider(surface, SLIDER_COLUMN_X, item.y - 5.0f, 4.0f, 20.0f, 100.0f, value, 3);
        }

        // 0x57A50C - arrow highlight next to the selected item
        if (i == m_nCurrentScreenItem && m_Arrow) {
            float xOffset;
            switch (item.align) {
            case eFontAlignment::ALIGN_LEFT:   xOffset = item.x - 40.0f; break;
            case eFontAlignment::ALIGN_RIGHT:  xOffset = item.x + 40.0f; break;
            default:                           xOffset = item.x - 40.0f - m_Font->GetStringWidth(m_Gxt->Get(item.name)) * 0.5f; break;
            }
            const CRect arrowRect{ xOffset, item.y - 5.0f, xOffset + 32.0f, item.y + 47.0f };
            surface.DrawSprite(*m_Arrow, arrowRect, CRGBA{ 255, 255, 255, 255 });
        }
    }
}

// The confirmation text key. In the original GetText(cond, key) picks the
// pause-menu variant when m_bMainMenuSwitch is set; this port has no pause menu,
// so the screen's own key (FEQ_SRE) is the one retail shows from the main menu.
std::u16string CMenuManager::DescriptionKey(const CMenuScreen& screen) const {
    return m_Gxt->Get(screen.items[0].name);
}

void CMenuManager::Draw(Surface& surface) {
    if (m_nCurrentScreenItem == 0 && Screen().items[0].action == eMenuAction::MENU_ACTION_TEXT) {
        m_nCurrentScreenItem = 1;
    }

    surface.Clear(CRGBA{ 0, 0, 0, 255 });
    DrawFrontEnd(surface);
}

bool CMenuManager::HasTextLabel() const {
    return Screen().items[0].action == eMenuAction::MENU_ACTION_TEXT;
}

// CInputState: menus with more than one option respond to up/down.
int CMenuManager::GetNumberOfMenuOptions() const {
    return Screen().count;
}

// CMenuManager::ProcessUserInput (0x57B480), reduced to the screens ported here.
int CMenuManager::HandleKey(int key) {
    const auto& screen = Screen();
    if (screen.count <= 0) return 0;

    switch (key) {
    case 0: { // up
        if (GetNumberOfMenuOptions() <= 1) break;
        if (m_nCurrentScreenItem <= (HasTextLabel() ? 1 : 0)) {
            m_nCurrentScreenItem = screen.count - 1;
        } else {
            m_nCurrentScreenItem--;
        }
        break;
    }
    case 1: { // down
        if (GetNumberOfMenuOptions() <= 1) break;
        m_nCurrentScreenItem++;
        if (m_nCurrentScreenItem >= screen.count) {
            m_nCurrentScreenItem = HasTextLabel() ? 1 : 0;
        }
        break;
    }
    case 2: { // enter
        const auto& item = screen.items[m_nCurrentScreenItem];
        switch (item.action) {
        case eMenuAction::MENU_ACTION_MENU:
            SwitchToNewScreen(item.target);
            break;
        case eMenuAction::MENU_ACTION_BACK:
        case eMenuAction::MENU_ACTION_PAUSE:
            SwitchToNewScreen(screen.parent);
            break;
        case eMenuAction::MENU_ACTION_QUIT:
            return 1; // RsEventHandler(rsQUITAPP)
        case eMenuAction::MENU_ACTION_UNAVAILABLE:
            return 2; // needs save slots / the world / audio
        case eMenuAction::ENUM_LANGUAGE:
            // Language switching needs the other gxt tables; keep the row live.
            m_Prefs.language = (m_nCurrentScreenItem == 1) ? 4 : 0;
            break;
        default:
            break;
        }
        break;
    }
    case 3: { // back / ESC -> SwitchToNewScreen(SCREEN_GO_BACK)
        if (screen.parent == eMenuScreen::SCREEN_NONE) break; // main menu has no parent
        SwitchToNewScreen(screen.parent);
        break;
    }
    case 4:   // left
    case 5:   // right
        AdjustOption(screen.items[m_nCurrentScreenItem], key == 5 ? 1 : -1);
        break;
    default:
        break;
    }
    return 0;
}

// CMenuManager::SwitchToNewScreen
void CMenuManager::SwitchToNewScreen(eMenuScreen target) {
    if (target == eMenuScreen::SCREEN_INITIAL || target == eMenuScreen::SCREEN_NONE) {
        // Back to the main menu; the original resolves INITIAL the same way.
        m_nCurrentScreen = eMenuScreen::SCREEN_MAIN_MENU;
    } else {
        m_nCurrentScreen = target;
    }
    m_nCurrentScreenItem = 0;
    if (Screen().count && Screen().items[0].action == eMenuAction::MENU_ACTION_TEXT) {
        m_nCurrentScreenItem = 1;
    }
}

void CMenuManager::SetMousePos(float x, float y) {
    m_fMouseX = x;
    m_fMouseY = y;
    m_bMouseVisible = true;
}

// Hit box of a menu row. The original walks the drawn rows with the same
// vertical pitch (30px) in CMenuManager's mouse handling.
bool CMenuManager::ItemUnderMouse(const CMenuItem& item, const std::u16string& text,
                                  float x, float y) const {
    if (y < item.y - 8.0f || y > item.y + 24.0f) return false;

    const float width = m_Font->GetStringWidth(text);
    float left, right;
    switch (item.align) {
    case eFontAlignment::ALIGN_LEFT:  left = item.x - 10.0f;          right = item.x + width + 10.0f; break;
    case eFontAlignment::ALIGN_RIGHT: left = item.x - width - 10.0f;  right = item.x + 10.0f;         break;
    default:                          left = item.x - width / 2 - 10.0f; right = item.x + width / 2 + 10.0f; break;
    }
    return x >= left && x <= right;
}

// CMenuManager::DrawBackground's cursor drawing: mouse sprite from
// fronten_pc.txd, shadow first, 18x18 at the pointer.
void CMenuManager::DrawMouse(Surface& surface) {
    if (!m_bMouseVisible || !m_PcSprites) return;
    const auto* mouse = m_PcSprites->Find("mouse");
    if (!mouse) return;

    // Hovering a row selects it (the original sets m_nCurrentScreenItem from the
    // hovered row and flags m_DisplayTheMouse).
    const auto& screen = Screen();
    for (int i = 0; i < screen.count; i++) {
        const auto& item = screen.items[i];
        if (item.action == eMenuAction::MENU_ACTION_TEXT) continue;
        if (ItemUnderMouse(item, m_Gxt->Get(item.name), m_fMouseX, m_fMouseY)) {
            m_nCurrentScreenItem = i;
            break;
        }
    }

    surface.DrawSprite(*mouse, CRect{ m_fMouseX + 6.0f, m_fMouseY + 3.0f,
                                      m_fMouseX + 24.0f, m_fMouseY + 21.0f },
                       CRGBA{ 100, 100, 100, 50 });
    surface.DrawSprite(*mouse, CRect{ m_fMouseX, m_fMouseY,
                                      m_fMouseX + 18.0f, m_fMouseY + 18.0f },
                       CRGBA{ 255, 255, 255, 255 });
}

std::u16string CMenuManager::SelectedText() const {
    const auto& screen = Screen();
    if (m_nCurrentScreenItem < 0 || m_nCurrentScreenItem >= screen.count) return {};
    return m_Gxt ? m_Gxt->Get(screen.items[m_nCurrentScreenItem].name) : std::u16string{};
}

std::u16string CMenuManager::TitleText() const {
    const auto& screen = Screen();
    return (m_Gxt && screen.title) ? m_Gxt->Get(screen.title) : std::u16string{};
}

std::u16string CMenuManager::RightColumnText() const {
    const auto& screen = Screen();
    if (m_nCurrentScreenItem < 0 || m_nCurrentScreenItem >= screen.count) return {};
    return ValueText(screen.items[m_nCurrentScreenItem]);
}

} // namespace frontend
