// C ABI exposed to the web page. Everything the browser can do goes through
// here; the JS side only fetches bytes and presents the framebuffer.
#include "frontend/LoadingScreen.hpp"
#include "gfx/Surface.hpp"
#include "rw/txd.hpp"

#include <emscripten/emscripten.h>

#include <cstdlib>

namespace {
Surface        g_Surface;
TxdDictionary  g_Dictionary;
frontend::CLoadingScreen g_LoadingScreen;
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

} // extern "C"
