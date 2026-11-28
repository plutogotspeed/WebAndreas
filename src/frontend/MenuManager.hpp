// Port of CMenuManager (source/game_sa/MenuManager.cpp, Frontend/MenuManager_*.cpp).
//
// Screens, item tables, positions, alignment and actions come from
// Frontend/MenuManager_Internal.h (the retail screen table). All text is looked
// up in text/american.gxt via CTheText; glyphs come from models/fonts.txd +
// data/fonts.dat; artwork from models/fronten2.txd; the cursor from
// models/fronten_pc.txd.
#pragma once

#include "../gfx/Surface.hpp"
#include "../rw/txd.hpp"
#include "../text/gxt.hpp"
#include "Font.hpp"

#include <cstdint>
#include <string>

namespace frontend {

enum class eMenuAction : int32_t {
    MENU_ACTION_TEXT,        // static label (first row only)
    MENU_ACTION_MENU,        // opens another screen
    MENU_ACTION_BACK,        // returns to parent
    MENU_ACTION_PAUSE,       // leaves the menu
    MENU_ACTION_QUIT,        // exits the game
    MENU_ACTION_SKIP,
    MENU_ACTION_UNAVAILABLE, // needs an unported subsystem (saves, stats, audio)

    // options: booleans
    TOGGLE_SUBTITLES,
    TOGGLE_WIDESCREEN,
    TOGGLE_FRAMELIMITER,
    TOGGLE_RADIO_EQ,
    TOGGLE_RADIO_RETUNE,
    TOGGLE_LEGEND,
    TOGGLE_HUD,
    TOGGLE_MIPMAP,
    TOGGLE_PHOTOS,
    TOGGLE_MOUSE_INVERT_Y,
    TOGGLE_MOUSE_STEERING,
    TOGGLE_MOUSE_FLY,
    TOGGLE_JOY_INV_X,
    TOGGLE_JOY_INV_Y,
    TOGGLE_JOY_SWAP1,
    TOGGLE_JOY_INV_X2,
    TOGGLE_JOY_INV_Y2,
    TOGGLE_JOY_SWAP2,

    // options: sliders (16-step bars, CMenuManager::DisplaySlider)
    SLIDER_BRIGHTNESS,
    SLIDER_RADIO_VOL,
    SLIDER_SFX_VOL,
    SLIDER_DRAW_DIST,
    SLIDER_MOUSE_SENS,

    // options: enumerated values (left/right cycles)
    ENUM_RADAR_MODE,
    ENUM_FX_QUALITY,
    ENUM_LANGUAGE,
    ENUM_CONTROL_TYPE,
    ENUM_ANTIALIASING,
    ENUM_RESOLUTION,
    ENUM_RADIO_STATION
};

enum class eMenuEntryType : int32_t {
    TI_STRING,
    TI_ENTER,
    TI_OPTION,
    TI_MOUSEJOYPAD
};

enum class eMenuScreen : int32_t {
    SCREEN_INITIAL = -1,
    SCREEN_STATS = 0,
    SCREEN_START_GAME,
    SCREEN_BRIEF,
    SCREEN_AUDIO_SETTINGS,
    SCREEN_DISPLAY_SETTINGS,
    SCREEN_MAP,
    SCREEN_OPTIONS = 33,
    SCREEN_MAIN_MENU,
    SCREEN_QUIT_GAME_ASK,
    SCREEN_CONTROLLER_SETUP,
    SCREEN_DISPLAY_ADVANCED = 27,
    SCREEN_LANGUAGE = 28,
    SCREEN_MOUSE_SETTINGS = 39,
    SCREEN_JOYPAD_SETTINGS = 40,
    SCREEN_NONE = 100
};

struct CMenuItem {
    eMenuAction    action;
    const char*    name;     // GXT key
    eMenuEntryType type;
    eMenuScreen    target;
    float          x;
    float          y;
    eFontAlignment align;
};

struct CMenuScreen {
    const char* title;
    eMenuScreen parent;
    int         count;
    CMenuItem   items[9];
};

// CMenuManager's preference block (the values the option screens display).
struct CMenuPrefs {
    float   brightness   = 0.5f;   // m_PrefsBrightness / 384
    int32_t radioVolume  = 40;     // m_nRadioVolume / 64
    int32_t sfxVolume    = 48;     // m_nSfxVolume / 64
    float   drawDistance = 1.0f;   // m_fDrawDistance
    float   mouseSens    = 0.0025f; // CCamera::m_fMouseAccelHorzntl / 0.005
    int32_t radioStation = 1;      // eRadioID, RADIO_CLASSIC_HIP_HOP = Playback FM

    bool frameLimiter = true;
    bool widescreen   = false;
    bool subtitles    = false;
    bool radioEq      = false;
    bool radioRetune  = false;
    bool mapLegend    = false;
    bool hudOn        = true;
    bool mipMapping   = true;
    bool savePhotos   = false;
    bool mouseInvertY = true;
    bool mouseSteer   = false;
    bool mouseFly     = false;
    bool joyInvX = false, joyInvY = false, joySwap1 = false;
    bool joyInvX2 = false, joyInvY2 = false, joySwap2 = false;

    int32_t radarMode   = 0; // MAPS_AND_BLIPS / BLIPS_ONLY / OFF
    int32_t fxQuality   = 2; // LOW / MEDIUM / HIGH / VERY_HIGH
    int32_t language    = 0; // AMERICAN
    int32_t controlType = 0; // MOUSE_PLUS_KEYS / JOYPAD
    int32_t antialiasing = 0;
    int32_t resolution  = 0;
};

class CMenuManager {
public:
    // CMenuManager::LoadAllTextures hands the frontend1 sprite array to the menu;
    // index 0 is the selection arrow and 1..12 are the radio station logos.
    void Init(const text::GxtDictionary& gxt, CFont& font,
              const TxdDictionary* frontend1, const TxdDictionary* sprites,
              const TxdDictionary* pcSprites);

    void Draw(Surface& surface);

    // CMenuManager::DisplaySlider - 16-segment option bar, returns the last
    // active bar's x (the retail function's return value).
    int DisplaySlider(Surface& surface, float x, float y, float barHeight1,
                      float barHeight2, float length, float value, int barSpacing);

    // 0 up, 1 down, 2 enter, 3 back/ESC, 4 left, 5 right.
    // Returns 0 normally, 1 quit the game, 2 feature not ported.
    int HandleKey(int key);

    void SetMousePos(float x, float y);

    eMenuScreen CurrentScreen() const { return m_nCurrentScreen; }
    int         CurrentItem() const { return m_nCurrentScreenItem; }
    std::u16string SelectedText() const;
    std::u16string TitleText() const;
    std::u16string RightColumnText() const; // value text of the selected option

    const CMenuPrefs& Prefs() const { return m_Prefs; }

    // CMenuManager::PrintRadioStationList (0x5746F0)
    void PrintRadioStationList(Surface& surface);
    // CMenuManager::ScrollRadioStations (0x573A00)
    void ScrollRadioStations(int numStations);
    // CAERadioTrackManager::GetRadioStationName via its GXT key
    std::u16string RadioStationName() const;

private:
    void DrawFrontEnd(Surface& surface);
    void DrawBackground(Surface& surface);
    void DrawStandardMenus(Surface& surface);
    void SwitchToNewScreen(eMenuScreen screen);
    int  GetNumberOfMenuOptions() const;
    bool HasTextLabel() const;
    const CMenuScreen& Screen() const;

    // FrontEndFilenames[] index of the artwork this screen draws (13 = back2 ...
    // 19 = back8), and the rect GetBackgroundRect gives that sprite.
    int    BackgroundSpriteId() const;
    CRect  BackgroundRectFor(int spriteId) const;
    const RwTexture* BackgroundSprite() const;
    void DrawMouse(Surface& surface);
    bool ItemUnderMouse(const CMenuItem& item, const std::u16string& text, float x, float y) const;

    // Value text for the right column (DrawStandardMenus' rightColumnText).
    std::u16string ValueText(const CMenuItem& item) const;
    // Slider 0..1 for the slider actions, or -1 when the item is not a slider.
    float SliderValue(const CMenuItem& item) const;
    // Handles left/right on an option row.
    void AdjustOption(const CMenuItem& item, int direction);
    // GXT text for the description row (depends on m_bMainMenuSwitch).
    std::u16string DescriptionKey(const CMenuScreen& screen) const;

    const text::GxtDictionary* m_Gxt = nullptr;
    CFont*       m_Font = nullptr;
    const TxdDictionary* m_Frontend1 = nullptr; // fronten1.txd (arrow + radio logos)
    const RwTexture* m_Arrow = nullptr;
    const TxdDictionary* m_Sprites = nullptr;   // fronten2.txd
    const TxdDictionary* m_PcSprites = nullptr; // fronten_pc.txd

    eMenuScreen m_nCurrentScreen = eMenuScreen::SCREEN_INITIAL;
    int         m_nCurrentScreenItem = 0;
    bool        m_bMainMenuSwitch = true;
    bool        m_bMapLoaded = true;

    float m_fMouseX = 0.0f;
    float m_fMouseY = 0.0f;
    bool  m_bMouseVisible = false;

    CMenuPrefs m_Prefs{};

    CMenuScreen m_Screens[12]{};
    void BuildTables();
};

} // namespace frontend
