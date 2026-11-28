// C ABI exposed to the web page. Everything the browser can do goes through
// here; the JS side only fetches bytes and presents the framebuffer.
#include "frontend/Font.hpp"
#include "frontend/LoadingScreen.hpp"
#include "frontend/MenuManager.hpp"
#include "gfx/Surface.hpp"
#include "rw/txd.hpp"
#include "text/gxt.hpp"

#include <emscripten/emscripten.h>

#include <cstdlib>
#include <string>
#include <vector>

namespace {

Surface                    g_Surface;
TxdDictionary              g_Dictionary;      // loading screens (LOADSCS.txd)
TxdDictionary              g_FrontendTxd;     // models/fronten1.txd (radio icons, arrow)
TxdDictionary              g_Frontend2Txd;    // models/fronten2.txd (back2..back8 menu artwork)
TxdDictionary              g_FrontendPcTxd;   // models/fronten_pc.txd (mouse, crosshair)
TxdDictionary              g_FontTxd;         // models/fonts.txd
text::GxtDictionary        g_Gxt;             // text/american.gxt
frontend::CFont            g_Font;
frontend::CLoadingScreen   g_LoadingScreen;
frontend::CMenuManager     g_Menu;
bool                       g_bMenuReady = false;

// GxtChar strings are UTF-16; the page wants UTF-8.
std::string ToUtf8(const std::u16string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); i++) {
        uint32_t cp = in[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < in.size()) {
            const uint32_t lo = in[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i++;
            }
        }
        if (cp < 0x80) {
            out.push_back(char(cp));
        } else if (cp < 0x800) {
            out.push_back(char(0xC0 | (cp >> 6)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(char(0xE0 | (cp >> 12)));
            out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(char(0xF0 | (cp >> 18)));
            out.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::string g_Scratch;

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE int sa_init(int width, int height) {
    g_Surface.Init(width, height);
    return width * height * 4;
}

EMSCRIPTEN_KEEPALIVE uint8_t* sa_framebuffer() {
    return g_Surface.Pixels();
}

EMSCRIPTEN_KEEPALIVE int sa_width()  { return g_Surface.Width(); }
EMSCRIPTEN_KEEPALIVE int sa_height() { return g_Surface.Height(); }

// ---------------------------------------------------------------------------
// Loading screen
// ---------------------------------------------------------------------------

// Loads a RenderWare texture dictionary (e.g. models/txd/LOADSCS.txd).
EMSCRIPTEN_KEEPALIVE int sa_load_txd(const uint8_t* data, int size) {
    return g_Dictionary.Load(data, size_t(size));
}

EMSCRIPTEN_KEEPALIVE int sa_texture_count() {
    return int(g_Dictionary.Textures().size());
}

EMSCRIPTEN_KEEPALIVE const char* sa_texture_name(int index) {
    const auto& textures = g_Dictionary.Textures();
    if (index < 0 || index >= int(textures.size())) return "";
    return textures[size_t(index)].name.c_str();
}

EMSCRIPTEN_KEEPALIVE int sa_texture_width(int index) {
    const auto& t = g_Dictionary.Textures();
    if (index < 0 || index >= int(t.size())) return 0;
    return int(t[size_t(index)].width);
}

EMSCRIPTEN_KEEPALIVE int sa_texture_height(int index) {
    const auto& t = g_Dictionary.Textures();
    if (index < 0 || index >= int(t.size())) return 0;
    return int(t[size_t(index)].height);
}

// Decoded RGBA of a loaded texture - used by tools/ to inspect assets.
EMSCRIPTEN_KEEPALIVE const uint8_t* sa_texture_rgba(int index) {
    const auto& t = g_Dictionary.Textures();
    if (index < 0 || index >= int(t.size())) return nullptr;
    return t[size_t(index)].rgba.data();
}

// Same for the frontend dictionary (fronten1.txd sprites).
EMSCRIPTEN_KEEPALIVE const uint8_t* sa_frontend_texture_rgba(const char* name) {
    const auto* t = g_FrontendTxd.Find(name);
    return t ? t->rgba.data() : nullptr;
}

EMSCRIPTEN_KEEPALIVE const uint8_t* sa_font_texture_rgba(const char* name) {
    const auto* t = g_FontTxd.Find(name);
    return t ? t->rgba.data() : nullptr;
}

EMSCRIPTEN_KEEPALIVE int sa_font_texture_size(const char* name, int* w, int* h) {
    const auto* t = g_FontTxd.Find(name);
    if (!t) return 0;
    if (w) *w = int(t->width);
    if (h) *h = int(t->height);
    return 1;
}

EMSCRIPTEN_KEEPALIVE int sa_frontend_texture_size(const char* name, int* w, int* h) {
    const auto* t = g_FrontendTxd.Find(name);
    if (!t) return 0;
    if (w) *w = int(t->width);
    if (h) *h = int(t->height);
    return 1;
}

// CLoadingScreen::Init + DoPCTitleFadeIn
EMSCRIPTEN_KEEPALIVE void sa_loading_init(unsigned int seed) {
    g_LoadingScreen.Init(g_Surface, g_Dictionary, seed);
}

// One presented frame. dt is in seconds.
EMSCRIPTEN_KEEPALIVE void sa_loading_frame(float dt) {
    g_LoadingScreen.Update(dt);
    g_LoadingScreen.Render();
}

EMSCRIPTEN_KEEPALIVE float sa_percent_loaded() { return g_LoadingScreen.PercentLoaded(); }
EMSCRIPTEN_KEEPALIVE int sa_loading_done()     { return g_LoadingScreen.IsDone() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int sa_displayed_splash() { return g_LoadingScreen.DisplayedSplash(); }
EMSCRIPTEN_KEEPALIVE const char* sa_displayed_texture() { return g_LoadingScreen.DisplayedTextureName(); }

// ---------------------------------------------------------------------------
// Frontend (menu) assets
// ---------------------------------------------------------------------------

// CMenuManager::LoadAllTextures - frontend sprites ("arrow") come from fronten1.txd
EMSCRIPTEN_KEEPALIVE int sa_load_frontend_txd(const uint8_t* data, int size) {
    return g_FrontendTxd.Load(data, size_t(size));
}

// CFont::Initialise - models/fonts.txd holds "font2" (Gothic/Menu) and "font1".
EMSCRIPTEN_KEEPALIVE int sa_load_fonts_txd(const uint8_t* data, int size) {
    return g_FontTxd.Load(data, size_t(size));
}

// Second frontend dictionary - the menu background artwork (fronten2.txd).
EMSCRIPTEN_KEEPALIVE int sa_load_frontend2_txd(const uint8_t* data, int size) {
    return g_Frontend2Txd.Load(data, size_t(size));
}

// PC-only sprites (fronten_pc.txd): mouse cursor, crosshair.
EMSCRIPTEN_KEEPALIVE int sa_load_frontend_pc_txd(const uint8_t* data, int size) {
    return g_FrontendPcTxd.Load(data, size_t(size));
}

// CText::Load - the GXT for the selected language.
EMSCRIPTEN_KEEPALIVE int sa_load_gxt(const uint8_t* data, int size) {
    return g_Gxt.Load(data, size_t(size)) ? g_Gxt.KeyCount() : 0;
}

// CFont::LoadFontValues - DATA/FONTS.DAT
EMSCRIPTEN_KEEPALIVE int sa_init_fonts(const uint8_t* fontsDat, int size) {
    const auto loaded = g_Font.Load(g_FontTxd.Find("font2"), g_FontTxd.Find("font1"),
                                    fontsDat, size_t(size));
    return loaded ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int sa_menu_init() {
    if (!g_Font.IsLoaded() || !g_Gxt.Loaded()) {
        return 0;
    }
    g_Menu.Init(g_Gxt, g_Font, &g_FrontendTxd, &g_Frontend2Txd, &g_FrontendPcTxd);
    g_bMenuReady = true;
    return 1;
}

EMSCRIPTEN_KEEPALIVE int sa_menu_ready() { return g_bMenuReady ? 1 : 0; }

EMSCRIPTEN_KEEPALIVE void sa_menu_frame() {
    if (!g_bMenuReady) return;
    g_Menu.Draw(g_Surface);
}

// 0 = up, 1 = down, 2 = enter, 3 = back/ESC, 4 = left, 5 = right.
// Returns 0 normally, 1 when the game should quit, 2 for an unported screen.
EMSCRIPTEN_KEEPALIVE int sa_menu_key(int key) {
    if (!g_bMenuReady) return 0;
    return g_Menu.HandleKey(key);
}

// Mouse position in 640x480 screen space (CMenuManager::m_nMousePosX/Y).
EMSCRIPTEN_KEEPALIVE void sa_menu_mouse(float x, float y) {
    if (!g_bMenuReady) return;
    g_Menu.SetMousePos(x, y);
}

// Left click: activate the hovered row, like the pad's "frontend accept".
EMSCRIPTEN_KEEPALIVE int sa_menu_click() {
    if (!g_bMenuReady) return 0;
    return g_Menu.HandleKey(2);
}

EMSCRIPTEN_KEEPALIVE int sa_menu_screen() { return int(g_Menu.CurrentScreen()); }
EMSCRIPTEN_KEEPALIVE int sa_menu_item()   { return g_Menu.CurrentItem(); }

EMSCRIPTEN_KEEPALIVE const char* sa_menu_selected_text() {
    if (!g_bMenuReady) return "";
    g_Scratch = ToUtf8(g_Menu.SelectedText());
    return g_Scratch.c_str();
}

EMSCRIPTEN_KEEPALIVE const char* sa_menu_title_text() {
    if (!g_bMenuReady) return "";
    g_Scratch = ToUtf8(g_Menu.TitleText());
    return g_Scratch.c_str();
}

// Right-hand column value of the selected option row (ON/OFF, HIGH, ...).
EMSCRIPTEN_KEEPALIVE const char* sa_menu_value_text() {
    if (!g_bMenuReady) return "";
    g_Scratch = ToUtf8(g_Menu.RightColumnText());
    return g_Scratch.c_str();
}

EMSCRIPTEN_KEEPALIVE const char* sa_gxt_get(const char* key) {
    g_Scratch = ToUtf8(g_Gxt.Get(key));
    return g_Scratch.c_str();
}

} // extern "C"
