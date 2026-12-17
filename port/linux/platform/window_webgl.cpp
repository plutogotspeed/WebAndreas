// The browser's window layer (platform.h): no window, one canvas, and a WebGL 2 context on it (docs/web-port.md,
// phase 3). The page owns where the canvas sits and how big it looks; it transfers the canvas to this module's worker
// (www/boot.js does, and the page's own element goes blank), because the worker is where the module's "main thread" is
// and the one thread that may own an Emscripten GL context. A context never crosses threads, which is why RWMBR's
// render queue runs on this thread in this build rather than on its own (rq/RenderQueue.cpp, GTA_PORT_WEB).
//
// The canvas is the display: the game's video mode is the canvas's size (a mode change resizes it, and the page's CSS
// scales it to whatever space it has), and the back buffer is the canvas's own framebuffer (glue/rwmbr_os.cpp draws
// to it directly here, where the desktop port renders into a framebuffer and blits it to the window). The frame is
// presented as an ImageBitmap (below), not by emscripten_webgl_commit_frame, which this Emscripten's version makes a
// no-op: the browser removed OffscreenCanvas.commit, and an implicit swap needs the worker's JavaScript to yield.
//
// Emscripten's context lookup knows only the canvases it transferred itself (GL.offscreenCanvases): the page's canvas
// is put there by webgl_canvas.js' gtasa_register_canvas, which reads it from Module['offscreenCanvas'] (boot.js).
//
// The frame's way to the page: Emscripten 7's emscripten_webgl_commit_frame is a no-op, because browsers removed
// OffscreenCanvas.commit and made the swap implicit — and an implicit swap needs this worker to return to its event
// loop, which the game's frame loop never does. So each finished frame is taken as an ImageBitmap and posted to the
// page, which presents it on the visible canvas (www/index.html's drawFrame).
#include "platform.h"
#include "MemoryMapper.h"

#include <emscripten.h>
#include <emscripten/html5.h>

#include <GLES2/gl2.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The web layer's frame budget (platform/window_frames.cpp) and the port's --trace switch (the Linux port's has its
// own trace plumbing; the web window only uses it for its start-up and swap log lines).
bool PortWindowFrameLimitReached();
void PortWindowFrameDrawn();
bool PortTraceOn() { const char *trace = getenv("GTASA_PORT_TRACE"); return trace && *trace; }

#include "skeleton/skeleton.h"
#include "../renderer/RWMBR/SDK/rq/RQRenderTarget.h"

// gl2toes2's clear path: it also updates the render queue's cached clear colour/depth/stencil, which a raw glClear
// below would desynchronise.
// RQSetClearCache was the old browser layer's clear; the current renderer owns its own clear state. Kept out here.


// webgl_canvas.js: the page's transferred canvas, as the one "#canvas" names
extern "C" void gtasa_register_canvas(void);
// what the renderer asked the device to draw since the last swap: --trace's answer to "is it drawing?"
namespace {
long draws, arrays, clears;
}

extern "C" {
extern void __real_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices);
extern void __real_glDrawArrays(GLenum mode, GLint first, GLsizei count);
extern void __real_glClear(GLbitfield mask);

void __wrap_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    draws++;
    __real_glDrawElements(mode, count, type, indices);
}

void __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    arrays++;
    __real_glDrawArrays(mode, first, count);
    if (PortTraceOn()) {
        // the 2D path's draws are the ones that leave GL_INVALID_OPERATION (docs/web-port.md, phase 3's open item):
        // naming the call is the whole of the diagnosis so far
        static int wrong;
        GLint error = glGetError();
        if (error && wrong++ < 6)
            fprintf(stderr, "window: glDrawArrays(mode %d, first %d, count %d) left GL error %d\n", (int)mode,
                    (int)first, (int)count, (int)error);
    }
}

void __wrap_glClear(GLbitfield mask)
{
    clears++;
    __real_glClear(mask);
}
}

namespace {

EMSCRIPTEN_WEBGL_CONTEXT_HANDLE glContext;
bool measured;
int canvasWidth = 640, canvasHeight = 480;

// The modes PC's device lists (the SDL2 window's list, and the desktop's own sizes): the game picks its settings' one
// (800x600x32 on a fresh user folder), so whatever it asks for has to be there. A mode change is the canvas's size:
// its pixels are the back buffer's (glue/rwmbr_os.cpp draws straight into the canvas), and the page's CSS scales it.
const int standardSizes[][2] = {
#if defined(GTA_PORT_WEB)
    {480, 360},
#endif
    {640, 480},   {800, 600},   {1024, 768},  {1152, 864},  {1280, 720},  {1280, 768},  {1280, 800},
    {1280, 960},  {1280, 1024}, {1360, 768},  {1366, 768},  {1440, 900},  {1600, 900},  {1600, 1200},
    {1680, 1050}, {1920, 1080}, {1920, 1200}, {2560, 1440}, {2560, 1600}, {3840, 2160},
};

// the canvas's size in pixels: the page's, or the one a video mode change set
void MeasureCanvas()
{
    gtasa_register_canvas();
    int width, height;
    if (emscripten_get_canvas_element_size("#canvas", &width, &height) == EMSCRIPTEN_RESULT_SUCCESS && width > 0 &&
        height > 0) {
        canvasWidth = width;
        canvasHeight = height;
    }
    measured = true;
}

void SizeCanvas()
{
    if (!measured)
        MeasureCanvas();
}

// defined with the readback path below; PortWindowShutdown releases it
extern unsigned char *framePixels;
extern int framePixelsWidth, framePixelsHeight;

}  // namespace

bool PortWindowInitialise() { return true; }

void PortWindowShutdown()
{
    free(framePixels);
    framePixels = NULL;
    framePixelsWidth = framePixelsHeight = 0;

    if (!glContext)
        return;
    emscripten_webgl_make_context_current(0);
    emscripten_webgl_destroy_context(glContext);
    glContext = 0;
}

// PC's modes, by width then height as a D3D9 adapter lists them; the first is the canvas's own size, so a run that
// takes the list's first mode keeps the page's resolution
int PortWindowGetVideoModes(PortVideoMode *modes, int maxModes)
{
    SizeCanvas();
    if (maxModes <= 0)
        return 0;
    int count = 0;
    modes[count].width = canvasWidth;
    modes[count].height = canvasHeight;
    modes[count].depth = 32;
    modes[count].fullScreen = true;
    modes[count].refreshRate = 60;
    count++;
    for (unsigned i = 0; i < sizeof(standardSizes) / sizeof(standardSizes[0]) && count < maxModes; i++) {
        if (standardSizes[i][0] == canvasWidth && standardSizes[i][1] == canvasHeight)
            continue;
        modes[count].width = standardSizes[i][0];
        modes[count].height = standardSizes[i][1];
        modes[count].depth = 32;
        modes[count].fullScreen = true;
        modes[count].refreshRate = 60;
        count++;
    }
    if (PortTraceOn())
        fprintf(stderr, "window: %d video modes, the canvas's first (%dx%d)\n", count, canvasWidth, canvasHeight);
    return count;
}

// the game's mode change (RwD3D9ChangeVideoMode): the canvas's pixels are the display now, so it is the canvas's size
void PortWindowSetVideoMode(const PortVideoMode &mode)
{
    if (mode.width <= 0 || mode.height <= 0)
        return;
    if (PortTraceOn())
        fprintf(stderr, "window: video mode %dx%d\n", mode.width, mode.height);
    if (!measured || mode.width != canvasWidth || mode.height != canvasHeight) {
        gtasa_register_canvas();
        emscripten_set_canvas_element_size("#canvas", mode.width, mode.height);
        MeasureCanvas();
    }
}

void *PortWindowCreate(const char *title, int width, int height, bool)
{
    static int window;
    (void)title;
    (void)width;
    (void)height;
    if (PortTraceOn())
        fprintf(stderr, "window: the page's canvas\n");
    // the canvas has a size before the module asks for one: the page's own (index.html gives it 960x540)
    SizeCanvas();
    return &window;
}

void PortWindowShow() {}
void PortWindowDestroy() {}
void PortWindowSetTitle(const char *) {}

// no input yet: the frame budget of an unattended run is all that ends it (window_frames.cpp), as for the SDL2 layer
// The page's input ring (www/index.html): a header (write, read, capacity, mouse dx, dy, wheel, buttons, shift)
// and 32-byte records. The page writes; this thread reads from its frame loop, so no worker message is involved.
EM_JS(int, gtasa_input_pop, (int *type, int *down, int *x, int *y, intptr_t key), {
    const ring = Module['inputRing'];
    if (!ring) {
        setValue(type, 0, 'i32');
        return 0;
    }
    const words = new Int32Array(ring);
    const bytes = new Uint8Array(ring);
    const capacity = Atomics.load(words, 2);
    const write = Atomics.load(words, 0);
    const read = Atomics.load(words, 1);
    if (capacity <= 0 || read === write)
        return 0;
    const slot = read % capacity;
    const record = 8 + slot * 8;
    setValue(type, words[record], 'i32');
    setValue(down, words[record + 1], 'i32');
    setValue(x, words[record + 2], 'i32');
    setValue(y, words[record + 3], 'i32');
    const at = 32 + slot * 32 + 16;
    for (let i = 0; i < 16; i++)
        setValue(key + i, bytes[at + i], 'i8');
    setValue(key + 16, 0, 'i8');
    Atomics.store(words, 1, read + 1);
    return 1;
});

EM_JS(void, gtasa_mouse_state, (int *dx, int *dy, int *wheel, int *buttons, int *shift), {
    const ring = Module['inputRing'];
    if (!ring) {
        setValue(dx, 0, 'i32');
        setValue(dy, 0, 'i32');
        setValue(wheel, 0, 'i32');
        setValue(buttons, 0, 'i32');
        setValue(shift, 0, 'i32');
        return;
    }
    const words = new Int32Array(ring);
    let mdx = Atomics.exchange(words, 3, 0);
    let mdy = Atomics.exchange(words, 4, 0);
    let mwheel = Atomics.exchange(words, 5, 0);
    // A streaming stall / long frame lets pointer events pile up; applying the whole pile in one frame snaps the
    // camera. Cap the per-frame delta (and wheel) so a hitch cannot spin or glitch the view.
    const maxMouse = 100;
    if (mdx > maxMouse) mdx = maxMouse;
    else if (mdx < -maxMouse) mdx = -maxMouse;
    if (mdy > maxMouse) mdy = maxMouse;
    else if (mdy < -maxMouse) mdy = -maxMouse;
    if (mwheel > 4) mwheel = 4;
    else if (mwheel < -4) mwheel = -4;
    setValue(dx, mdx, 'i32');
    setValue(dy, mdy, 'i32');
    setValue(wheel, mwheel, 'i32');
    setValue(buttons, Atomics.load(words, 6), 'i32');
    setValue(shift, Atomics.load(words, 7), 'i32');
});

EM_JS(int, gtasa_input_shift, (), {
    const ring = Module['inputRing'];
    return ring ? Atomics.load(new Int32Array(ring), 7) : 0;
});

EM_JS(void, gtasa_pointer_lock, (int lock), {
    postMessage({type: 'pointerlock', lock: lock !== 0});
});

EM_JS(void, gtasa_cursor_visible, (int show), {
    postMessage({type: 'cursor', show: show !== 0});
});

// Per-frame key state for the MoonLoader-compatible Lua runtime. The game receives translated RsKeyCodes; a Lua script
// asks in Windows virtual-key numbers, which the runtime maps back before reading this.
static bool PortKeyState[2048];
static int PortMouseX;
static int PortMouseY;

extern "C" bool PortMoonLoaderKeyState(int code)
{
    return code >= 0 && code < 2048 && PortKeyState[code];
}

extern "C" int PortImGuiMouseX() { return PortMouseX; }
extern "C" int PortImGuiMouseY() { return PortMouseY; }
extern "C" int PortWindowCanvasWidth() { return canvasWidth; }
extern "C" int PortWindowCanvasHeight() { return canvasHeight; }

// the DOM's KeyboardEvent.code names, as the game's RsKeyCodes (skeleton.h)
static int TranslateWebKey(const char *key)
{
    if (key && key[0] && !key[1]) {
        char c = key[0];
        if (c >= 'a' && c <= 'z')
            return c - 'a' + 'A';
        return (unsigned char)c;
    }
    if (!key)
        return rsNULL;
    if (!strncmp(key, "Key", 3) && key[3] >= 'A' && key[3] <= 'Z' && !key[4])
        return key[3];
    if (!strncmp(key, "Digit", 5) && key[5] >= '0' && key[5] <= '9' && !key[6])
        return key[5];
    if (!strcmp(key, "Escape")) return rsESC;
    if (!strcmp(key, "F1")) return rsF1;
    if (!strcmp(key, "F2")) return rsF2;
    if (!strcmp(key, "F3")) return rsF3;
    if (!strcmp(key, "F4")) return rsF4;
    if (!strcmp(key, "F5")) return rsF5;
    if (!strcmp(key, "F6")) return rsF6;
    if (!strcmp(key, "F7")) return rsF7;
    if (!strcmp(key, "F8")) return rsF8;
    if (!strcmp(key, "F9")) return rsF9;
    if (!strcmp(key, "F10")) return rsF10;
    if (!strcmp(key, "F11")) return rsF11;
    if (!strcmp(key, "F12")) return rsF12;
    if (!strcmp(key, "ArrowUp")) return rsUP;
    if (!strcmp(key, "ArrowDown")) return rsDOWN;
    if (!strcmp(key, "ArrowLeft")) return rsLEFT;
    if (!strcmp(key, "ArrowRight")) return rsRIGHT;
    if (!strcmp(key, "Insert")) return rsINS;
    if (!strcmp(key, "Delete")) return rsDEL;
    if (!strcmp(key, "Home")) return rsHOME;
    if (!strcmp(key, "End")) return rsEND;
    if (!strcmp(key, "PageUp")) return rsPGUP;
    if (!strcmp(key, "PageDown")) return rsPGDN;
    if (!strcmp(key, "Backspace")) return rsBACKSP;
    if (!strcmp(key, "Tab")) return rsTAB;
    if (!strcmp(key, "Enter")) return rsENTER;
    if (!strcmp(key, "ControlLeft")) return rsLCTRL;
    if (!strcmp(key, "ControlRight")) return rsRCTRL;
    if (!strcmp(key, "AltLeft")) return rsLALT;
    if (!strcmp(key, "AltRight")) return rsRALT;
    if (!strcmp(key, "Space")) return ' ';
    if (!strcmp(key, "Minus")) return '-';
    if (!strcmp(key, "Equal")) return '=';
    if (!strcmp(key, "BracketLeft")) return '[';
    if (!strcmp(key, "BracketRight")) return ']';
    if (!strcmp(key, "Backslash")) return '\\';
    if (!strcmp(key, "Semicolon")) return ';';
    if (!strcmp(key, "Quote")) return '\'';
    if (!strcmp(key, "Comma")) return ',';
    if (!strcmp(key, "Period")) return '.';
    if (!strcmp(key, "Slash")) return '/';
    if (!strcmp(key, "Backquote")) return '`';
    if (!strcmp(key, "NumpadEnter")) return rsNUMPAD_ENTER;
    if (!strcmp(key, "NumpadAdd")) return rsNUMPAD_PLUS_SIGN;
    if (!strcmp(key, "NumpadSubtract")) return rsNUMPAD_MINUS;
    if (!strcmp(key, "NumpadMultiply")) return rsNUMPAD_STAR;
    if (!strcmp(key, "NumpadDivide")) return rsNUMPAD_FRW_SLASH;
    return rsNULL;
}

extern "C" void PortMoonLoaderWindowKey(const char *key, int down);

bool PortWindowPollEvent(PortEvent *event)
{
    if (PortWindowFrameLimitReached()) {
        event->type = PORT_EVENT_QUIT;
        return true;
    }
    int type = 0, down = 0, x = 0, y = 0;
    char key[17];
    while (gtasa_input_pop(&type, &down, &x, &y, (intptr_t)key)) {
        switch (type) {
        case 1: {  // a key
            PortMoonLoaderWindowKey(key, down != 0);
            const int code = TranslateWebKey(key);
            if (code >= 0 && code < 2048)
                PortKeyState[code] = down != 0;
            event->type = PORT_EVENT_KEY;
            event->down = down != 0;
            event->key = code;
            return true;
        }
        case 3:  // the absolute mouse position, for the menus and the ImGui overlay
            PortMouseX = x;
            PortMouseY = y;
            event->type = PORT_EVENT_MOUSE_MOVE;
            event->x = x;
            event->y = y;
            return true;
        case 4:  // focus
            event->type = PORT_EVENT_FOCUS;
            event->down = down != 0;
            return true;
        default:
            break;
        }
    }
    return false;
}

void PortWindowWarpMouse(int, int) {}

static bool relativeForDevice = false;
static bool relativeForPlay = false;
static bool pointerLockRequested = false;

static void UpdatePointerLock()
{
    const bool want = relativeForDevice || relativeForPlay;
    if (want == pointerLockRequested)
        return;
    pointerLockRequested = want;
    gtasa_pointer_lock(want ? 1 : 0);
    // Pointer Lock hides the cursor itself; this also keeps it out of the way if the browser refuses the lock.
    gtasa_cursor_visible(want ? 0 : 1);
}

void PortWindowShowCursor(bool show) { gtasa_cursor_visible(show ? 1 : 0); }

void PortWindowGetMouseState(PortMouseState *state)
{
    int dx = 0, dy = 0, wheel = 0, buttons = 0, shift = 0;
    gtasa_mouse_state(&dx, &dy, &wheel, &buttons, &shift);
    state->dx = dx;
    state->dy = dy;
    state->wheel = wheel;
    for (int i = 0; i < 8; i++)
        state->buttons[i] = 0;
    // DOM: 0 left, 1 middle, 2 right; DirectInput's order: 0 left, 1 right, 2 middle
    if (buttons & 1)
        state->buttons[0] = 0x80;
    if (buttons & 4)
        state->buttons[1] = 0x80;
    if (buttons & 2)
        state->buttons[2] = 0x80;
}

bool PortWindowIsShiftDown(bool right) { return (gtasa_input_shift() & (right ? 2 : 1)) != 0; }
void PortWindowSetRelativeMouse(bool relative)
{
    relativeForDevice = relative;
    UpdatePointerLock();
}

void PortWindowHoldMouse(bool hold)
{
    relativeForPlay = hold;
    UpdatePointerLock();
}

int PortPadEnumerate() { return 0; }
bool PortPadGetInfo(int, PortPadInfo *) { return false; }
bool PortPadGetState(int, PortPadState *) { return false; }

// the sound's clock (audio/dsound_webaudio.cpp): the mixer fills the page's ring once a frame, keeping it about
// 170 ms ahead, whatever the game's own channels are polling for. DirectSound's mixing was asynchronous too
 extern "C" void GtasaWebAudioPump(void);

// Clean renderer-facing uniforms: the mapper state is read here (per frame) and posted to the page. No script or opcode
// ever touches the GL context directly.
EM_JS(void, gtasa_post_shader_uniforms, (float brightness, float saturation, float contrast, float hue, float vignette, float temperature), {
    postMessage({type: 'shaderUniforms', brightness, saturation, contrast, hue, vignette, temperature});
});

// The finished frame as the page's to show: an ImageBitmap, transferred to the page's main thread (www/index.html's
// drawFrame). Emscripten's own commit is a no-op in this version (see the top of the file).
EM_JS(void, gtasa_present_frame, (int force), {
    const canvas = Module['offscreenCanvas'];
    if (!canvas || !canvas.transferToImageBitmap)
        return;
    // present up to the page's refresh rate: the game runs around 50 fps in gameplay, and the old 30 Hz cap threw
    // away every other frame; the ImageBitmap copy is cheap next to the render. A vsync'd swap has already waited for
    // the page's paint, so it presents every frame (the startup splashes depend on that).
    const now = performance.now();
    if (!force && now - (Module['lastPresent'] || 0) < 1000.0 / 60.0)
        return;
    Module['lastPresent'] = now;
    // One frame in flight: the page acknowledges each presented frame. If it is throttled or hidden, do not keep
    // taking new ImageBitmaps (the long-session memory growth came from a 60 Hz bitmap stream with no consumer).
    const ack = Module['frameAck'];
    if (ack) {
        if (Module['framesPosted'] === undefined)
            Module['framesPosted'] = 0;
        if (Module['framesPosted'] - Atomics.load(ack, 0) >= 1)
            return;
    }
    let bitmap;
    try {
        bitmap = canvas.transferToImageBitmap();
    } catch (error) {
        return;
    }
    postMessage({type: 'frame', bitmap: bitmap}, [bitmap]);
    if (ack)
        Module['framesPosted']++;
});

// A vsync'd swap waits for the page's next animation frame. presentFrame() (www/index.html) increments the shared
// counter once per rAF; the timeout keeps a hidden/throttled tab from wedging the worker forever.
EM_JS(void, gtasa_wait_vsync, (), {
    const counter = Module['vsyncCounter'];
    if (!counter)
        return;
    const before = Atomics.load(counter, 0);
    try {
        Atomics.wait(counter, 0, before, 20);
    } catch (error) {
        // old browsers/contexts without blocking Atomics: present unpaced rather than abort
    }
});

// ?present=0: skip handing the frame to the page, for measuring what the presentation costs (the canvas keeps its
// last image; the game's frame counter still advances)
EM_JS(bool, gtasa_present_disabled, (), {
    return typeof location !== 'undefined' && location.search.indexOf('present=0') >= 0;
});

// A direct framebuffer readback for the page. The ImageBitmap path snapshots the canvas through the compositor, which
// can leave a strip of an older frame at the top; this copies the GL frame itself into the page's SharedArrayBuffer,
// flipped to top-down, and the page draws it with putImageData. ?present=0 still skips it.
EM_JS(int, gtasa_has_frame_pixels, (), {
    const ring = Module['framePixels'];
    const flag = Module['debugFlag'];
    if (!ring || !flag)
        return 0;
    return Atomics.load(new Int32Array(flag), 0) ? 1 : 0;
});

EM_JS(void, gtasa_post_frame_pixels, (int width, int height, intptr_t source), {
    const ring = Module['framePixels'];
    if (!ring || ring.byteLength < width * height * 4)
        return;
    const out = new Uint8Array(ring, 0, width * height * 4);
    const src = HEAPU8.subarray(source, source + width * height * 4);
    for (let y = 0; y < height; y++)
        out.set(src.subarray((height - 1 - y) * width * 4, (height - y) * width * 4), y * width * 4);
    postMessage({type: 'pixels', width: width, height: height});
});

namespace {
unsigned char *framePixels;
int framePixelsWidth, framePixelsHeight;
int cameraReadback;
}

// The Gallery photo path (CPostEffects) enables this only while it is compressing the camera raster; normal locks
// stay black, so ordinary play does not pay for a framebuffer readback.
extern "C" void PortWebSetCameraReadback(int enable) { cameraReadback = enable; }
extern "C" int PortWebCameraReadbackEnabled() { return cameraReadback; }

// the frame name of the WebGL context: the renderer has finished drawing into the canvas
static void ClearCanvasForNextFrame()
{
    // transferToImageBitmap() gives the canvas a fresh drawing buffer whose contents are undefined, and the game's
    // camera clear covers only its own viewport (a reduced/widescreen camera raster is a subrect). Clear the whole
    // buffer so those rows can never show the previous frame, or uninitialized pixels, as a band.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glStencilMask(0xFF);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClearDepthf(1.0f);
    glClearStencil(0);
    // Color for uncovered rows, and depth/stencil too: the game's own camera clear can be a subrect, and a stale
    // stencil outside it makes the stencil-shadow passes leak or flicker.
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    // this clear bypassed the render queue's clear cache; without this the next target clear can skip glClearColor and
    // leave the shadow camera clearing black instead of white
    RQInvalidateClearStateCache();
}

static void ClearCanvasThroughQueue()
{
    // unused: the clear through RQRenderTarget stalls the first splash on the web build; kept for reference
    ClearCanvasForNextFrame();
}

// ?fast=1: drop the per-frame GPU sync before the bitmap transfer. It is faster on some GPUs but can show a torn
// frame at the top; the default keeps the safe sync.
EM_JS(bool, gtasa_fast_present, (), {
    return typeof location !== 'undefined' && location.search.indexOf('fast=1') >= 0;
});

// the wasm heap's size, reported to the page every few hundred swaps; a growing one is a leak long before it aborts
// live renderer objects, for the memory diagnostics (defined here, updated by the renderer)
unsigned int PortLiveTextures;
unsigned int PortPooledTextures;
unsigned int PortLiveVertexBuffers;
unsigned int PortLiveIndexBuffers;
unsigned int PortLivePrograms;
double PortTextureBytes;
double PortVertexBufferBytes;
double PortIndexBufferBytes;
extern int ES2CachedPixelShaderCount();
extern int ES2CachedVertexShaderCount();

EM_JS(void, gtasa_report_heap, (int textures, int pooled, int vertexBuffers, int indexBuffers, int programs,
                                int pixelShaders, int vertexShaders, double textureBytes, double vertexBytes,
                                double indexBytes), {
    postMessage({type: 'heap', bytes: HEAPU8.length, textures: textures, pooled: pooled,
                 vertexBuffers: vertexBuffers, indexBuffers: indexBuffers, programs: programs,
                 pixelShaders: pixelShaders, vertexShaders: vertexShaders, textureBytes: textureBytes,
                 vertexBytes: vertexBytes, indexBytes: indexBytes});
});

// ?shadowdebug=1: draw the real-time shadow camera textures at the top left, for checking their masks
EM_JS(bool, gtasa_shadow_debug, (), {
    return typeof location !== 'undefined' && location.search.indexOf('shadowdebug=1') >= 0;
});
extern "C" bool PortShadowDebug() { return gtasa_shadow_debug(); }

EM_JS(int, gtasa_heap_bytes, (), {
    return HEAPU8.length;
});

// ?trimtest=1: run the pressure reclaim pass every 15 swaps regardless of the heap, so the path can be exercised
EM_JS(bool, gtasa_trim_test, (), {
    return typeof location !== 'undefined' && location.search.indexOf('trimtest=1') >= 0;
});

EM_JS(void, gtasa_trim_js_caches, (), {
    if (typeof self.chunkfsTrimCache === 'function')
        self.chunkfsTrimCache();
    if (typeof self.httpfsTrimCache === 'function')
        self.httpfsTrimCache();
});

extern void ES2TrimTexturePool();
extern void emu_ShutdownImm();
extern void _rwOpenGLIm2DClose();
extern void PortMoonLoaderUpdate();
extern "C" void PortMoonLoaderWindowKey(const char *key, int down);
extern "C" void PortImGuiFrame(int width, int height);

// Called from PortWindowSwap under memory pressure. These are the port's disposable caches/scratch buffers; active
// textures, meshes and game resources are untouched.
void PortRendererTrimCaches()
{
    if (framePixels)
    {
        free(framePixels);
        framePixels = NULL;
        framePixelsWidth = framePixelsHeight = 0;
    }
    gtasa_trim_js_caches();
    ES2TrimTexturePool();
    emu_ShutdownImm();
    _rwOpenGLIm2DClose();
}

// ?nostencil=1: fall back to the texture shadows, to tell a stencil-shadow artifact from a texture-shadow one
EM_JS(bool, gtasa_no_stencil, (), {
    return typeof location !== 'undefined' && location.search.indexOf('nostencil=1') >= 0;
});
extern "C" bool PortNoStencilShadows() { return gtasa_no_stencil(); }

// The user folder's way to the page (www/index.html): the game's main loop never returns to this worker's event loop,
// so IDBFS's asynchronous writes cannot finish during play. This walks /user, compares sizes and times with the last
// walk, and transfers each changed file to the page, which stores it in IndexedDB; the page's boot script writes the
// files back into a fresh /user before main starts. A file is read only after it changed.
EM_JS(void, gtasa_sync_user_files, (), {
    const FS = Module['FS'];
    if (!FS)
        return;
    const cache = Module['userFiles'] || (Module['userFiles'] = {});
    const present = {};
    const limit = 32 * 1024 * 1024;
    function walk(folder, prefix) {
        let names;
        try {
            names = FS.readdir(folder);
        } catch (error) {
            return;
        }
        for (const name of names) {
            if (name === '.' || name === '..')
                continue;
            const full = folder + '/' + name;
            const path = prefix ? prefix + '/' + name : name;
            let stat;
            try {
                stat = FS.stat(full);
            } catch (error) {
                continue;
            }
            if (FS.isDir(stat.mode)) {
                walk(full, path);
                continue;
            }
            const key = stat.size + ':' + (stat.mtime ? stat.mtime.getTime() : 0);
            present[path] = key;
            if (cache[path] === key)
                continue;
            cache[path] = key;
            if (stat.size > limit)
                continue;
            let bytes;
            try {
                bytes = FS.readFile(full);
            } catch (error) {
                continue;
            }
            const copy = new Uint8Array(bytes.length);
            copy.set(bytes);
            postMessage({type: 'userfile', path: path, data: copy.buffer}, [copy.buffer]);
        }
    }
    walk("/user", "");
    for (const path of Object.keys(cache)) {
        if (!(path in present)) {
            delete cache[path];
            postMessage({type: 'userdelete', path: path});
        }
    }
});

void PortWindowSwap(bool vsync)
{
    GtasaWebAudioPump();
    PortWindowFrameDrawn();
    if (!glContext)
        return;

    // The only route from a script/opcode to a visual effect: the mapper state is read by the renderer here. The
    // page applies it as a canvas filter; no Lua or opcode touches a GL/WebGPU call.
    {
        WaShaderUniformState *uniforms = WaMapperShaderUniforms();
        static float lastBrightness = -1.0f, lastSaturation = -1.0f, lastContrast = -1.0f;
        static float lastHue = -999.0f, lastVignette = -1.0f, lastTemperature = -999.0f;
        const float brightness = 1.0f + uniforms->bloomIntensity * 0.25f;
        const float saturation = uniforms->saturation * (1.0f + uniforms->vibrance * 0.55f);
        const float contrast = uniforms->contrast * (1.0f + (uniforms->gamma - 1.0f) * 0.5f);
        const float hue = uniforms->hueShift;
        const float vignette = uniforms->vignette;
        const float temperature = uniforms->temperature;
        if (brightness != lastBrightness || saturation != lastSaturation || contrast != lastContrast ||
            hue != lastHue || vignette != lastVignette || temperature != lastTemperature) {
            lastBrightness = brightness;
            lastSaturation = saturation;
            lastContrast = contrast;
            lastHue = hue;
            lastVignette = vignette;
            lastTemperature = temperature;
            gtasa_post_shader_uniforms(brightness, saturation, contrast, hue, vignette, temperature);
        }
    }

    static int swaps;
    if (PortTraceOn() && swaps % 100 == 0) {
        // the first frames and every 100 frames' worth: what the renderer asked the device for since the last line,
        // and what the canvas holds (the centre pixel and one near the top left)
        if (swaps > 0) {
            GLint viewport[4] = {0, 0, 0, 0}, framebuffer = -1;
            glGetIntegerv(GL_VIEWPORT, viewport);
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
            GLint error = glGetError();
            unsigned char pixel[4] = {0, 0, 0, 0}, corner[4] = {0, 0, 0, 0};
            glReadPixels(canvasWidth / 2, canvasHeight / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            glReadPixels(1, canvasHeight - 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, corner);
            fprintf(stderr,
                    "window: swap %d, viewport %dx%d at %d,%d, framebuffer %d, GL error %d, centre %d,%d,%d,%d, top "
                    "%d,%d,%d,%d, %ld draws, %ld arrays, %ld clears\n",
                    swaps, (int)viewport[2], (int)viewport[3], (int)viewport[0], (int)viewport[1],
                    (int)framebuffer, (int)error, pixel[0], pixel[1], pixel[2], pixel[3], corner[0], corner[1],
                    corner[2], corner[3], draws, arrays, clears);
        }
        draws = arrays = clears = 0;
    }
    PortImGuiFrame(canvasWidth, canvasHeight);
    int result = emscripten_webgl_commit_frame();
    if (!gtasa_present_disabled()) {
        // transferToImageBitmap() snapshots the canvas, not the GL command stream: without a sync the page can get
        // the frame that was on the canvas while this one is still being drawn, which is the torn strip at the top.
        // ?fast=1 trades that sync for throughput.
        if (gtasa_fast_present())
            glFlush();
        else
            glFinish();
        if (gtasa_has_frame_pixels()) {
            int bytes = canvasWidth * canvasHeight * 4;
            if (!framePixels || framePixelsWidth != canvasWidth || framePixelsHeight != canvasHeight) {
                free(framePixels);
                framePixels = (unsigned char *)malloc((size_t)bytes);
                framePixelsWidth = canvasWidth;
                framePixelsHeight = canvasHeight;
            }
            if (framePixels) {
                // If the framebuffer is smaller than the canvas (a reduced camera target), glReadPixels does not fill
                // the rows above it. The buffer is malloc'd memory: those rows held old wasm-heap bytes (gate, palm,
                // water textures, then TV static) and the page drew them as a strip. Black them first.
                memset(framePixels, 0, (size_t)bytes);
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glReadPixels(0, 0, canvasWidth, canvasHeight, GL_RGBA, GL_UNSIGNED_BYTE, framePixels);
                gtasa_post_frame_pixels(canvasWidth, canvasHeight, (intptr_t)framePixels);
            }
            // With a pixel ring the page also gets the canvas bitmap: ?debug=1 shows both side by side, which says
            // whether a top band is in the GL frame (readback) or introduced by the canvas present (bitmap).
            gtasa_present_frame(vsync ? 1 : 0);
        } else {
            gtasa_present_frame(vsync ? 1 : 0);
        }
        ClearCanvasForNextFrame();
    }
    if (vsync)
    {
        // Pace only if this frame finished inside the refresh interval. A slow frame must not be delayed again to the
        // following rAF: that turns a 50 fps game into a stuttering 30 fps one.
        const double now = emscripten_get_now();
        static double lastVsync = 0.0;
        if (lastVsync == 0.0 || now - lastVsync < 1000.0 / 60.0)
            gtasa_wait_vsync();
        lastVsync = emscripten_get_now();
    }
    if (PortTraceOn() && swaps < 3)
        fprintf(stderr, "window: commit %d, then GL error %d\n", result, (int)glGetError());
    // saves and settings are small and written rarely: a stat walk twice a second costs nothing next to the frame,
    // and it means a save made just before a reload has already reached the page's IndexedDB
    if (swaps % 30 == 0)
        gtasa_sync_user_files();
    // Reclaim port-owned caches instead of restarting the whole worker. The game's live assets and renderer resources
    // are not touched; only idle texture-pool entries, cold packet-cache chunks and CPU scratch buffers are dropped.
    static unsigned int lastTrim;
    static const bool trimTest = gtasa_trim_test();
    const bool trimDue = trimTest
        ? swaps - lastTrim >= 15
        : gtasa_heap_bytes() > 600 * 1024 * 1024 && swaps - lastTrim >= 120;
    if (trimDue)
    {
        lastTrim = swaps;
        PortRendererTrimCaches();
    }
    if (swaps % 15 == 0)
        gtasa_report_heap(PortLiveTextures, PortPooledTextures, PortLiveVertexBuffers, PortLiveIndexBuffers,
                          PortLivePrograms, ES2CachedPixelShaderCount(), ES2CachedVertexShaderCount(),
                          PortTextureBytes, PortVertexBufferBytes, PortIndexBufferBytes);
    PortMoonLoaderUpdate();
    swaps++;
}

static bool webHasS3TC;
extern "C" bool PortWebHasS3TC() { return webHasS3TC; }

bool PortWindowCreateGLContext()
{
    if (glContext)
        return true;    gtasa_register_canvas();
    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    // WebGL 2 is GL ES 3.0: RWMBR's ES 2 driver draws the same on it, and its gt2toes2 layer needs the newer one
    attributes.majorVersion = 2;
    attributes.minorVersion = 0;
    // the game's back buffer has no alpha, and its stencil shadows need the stencil
    attributes.alpha = 0;
    attributes.depth = 1;
    attributes.stencil = 1;
    attributes.antialias = 0;
    // prefer the discrete GPU on a laptop; no effect where there is one GPU
    attributes.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
    // a frame is shown by PortWindowSwap, not when this worker's JavaScript next yields
    attributes.explicitSwapControl = 1;
    if (PortTraceOn())
        fprintf(stderr, "window: creating the WebGL 2 context\n");
    glContext = emscripten_webgl_create_context("#canvas", &attributes);
    if (glContext <= 0) {
        fprintf(stderr, "window: no WebGL 2 context on the page's canvas (%d)\n", (int)glContext);
        glContext = 0;
        return false;
    }
    emscripten_webgl_make_context_current(glContext);
    if (emscripten_webgl_make_context_current(glContext) != EMSCRIPTEN_RESULT_SUCCESS) {
        fprintf(stderr, "window: the WebGL 2 context cannot be made current\n");
        return false;
    }
    // WebGL2's extension names are WEBGL_..., not GL_EXT_...; the renderer's capability probe must see these. The
    // S3TC one is the important one: without it every DXT texture is decompressed to RGBA (4x the GPU memory and a
    // per-texture CPU conversion), which is what runs the browser process out of memory.
    webHasS3TC = false;
    char *supported = emscripten_webgl_get_supported_extensions();
    if (supported) {
        webHasS3TC = strstr(supported, "WEBGL_compressed_texture_s3tc") != NULL;
        free(supported);
    }
    if (emscripten_webgl_enable_extension(glContext, "WEBGL_compressed_texture_s3tc"))
        webHasS3TC = true;
    emscripten_webgl_enable_extension(glContext, "WEBGL_compressed_texture_s3tc_srgb");
    emscripten_webgl_enable_extension(glContext, "EXT_texture_filter_anisotropic");
    fprintf(stderr, "window: WebGL2, S3TC %s\n", webHasS3TC ? "yes" : "no");
    MeasureCanvas();
    ClearCanvasForNextFrame();
    if (PortTraceOn())
        fprintf(stderr, "window: WebGL 2, %s, %dx%d, renderer %s\n", (const char *)glGetString(GL_VERSION), canvasWidth,
                canvasHeight, (const char *)glGetString(GL_RENDERER));
    return true;
}

void PortWindowGLMakeCurrent(bool current) { emscripten_webgl_make_context_current(current ? glContext : 0); }

void PortWindowGetDrawableSize(int *width, int *height)
{
    SizeCanvas();
    *width = canvasWidth;
    *height = canvasHeight;
}

void *PortWindowGLGetProcAddress(const char *name) { return (void *)emscripten_webgl_get_proc_address(name); }

void PortWindowMessageBox(bool error, const char *title, const char *text)
{
    fprintf(stderr, "%s: %s: %s\n", error ? "error" : "warning", title ? title : "", text ? text : "");
}

// a display, and a GL context on it: the GL ES 2 renderer, not the null device
bool PortWindowIsHeadless() { return false; }
