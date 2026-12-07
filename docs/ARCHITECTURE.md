# Architecture

WebAndreas keeps the original game in charge. The port replaces the operating system and graphics API beneath it; it does not rewrite missions, physics, or game logic.

## Layers

### `src/` — decompiled game

The decompiled PC source plus RenderWare and the game's third-party libraries. It is shared with the native builds and is not modified for the web.

### `port/linux/` — POSIX platform

The Linux port's platform layer supplies:

- game start-up and shutdown
- file system access
- timers and frame timing
- DirectInput-style keyboard/mouse events
- audio device glue
- window and renderer entry points
- the RWMBR renderer (RenderWare's ES driver), compiled for WebGL 2

### `port/web/` — browser layer

| File | Role |
| :--- | :--- |
| `window_webgl.cpp` | WebGL 2 context, canvas presentation, pointer lock, input ring, save sync |
| `window_frames.cpp` | frame budget/headless options |
| `dsound_webaudio.cpp` | game audio into the shared Web Audio ring |
| `www/index.html` | visible page, canvas, input, audio, frame presentation |
| `www/boot.js` | development worker bootstrap (HTTP files) |
| `www/boot-static.js` | packet-mode worker bootstrap |
| `www/chunkfs.js` | fixed-size chunk archive file system |
| `www/httpfs.js` | direct-folder file system |
| `www/sw.js` | service worker caching chunks |
| `www/loading.js` | splash/loading overlay and preload policy |
| `server.js` | direct-folder development server |
| `make-static.js` | packet/static site generator |
| `static-server.js` | generated-site server |

## Runtime flow

1. The page loads `index.html`, `loading.js`, and the worker boot script.
2. The loader downloads the wasm and the splash textures. It does **not** wait for the full 4 GB archive.
3. The page creates a Web Worker and transfers an `OffscreenCanvas`.
4. The worker mounts either:
   - the direct folder (`httpfs.js` + `/game` + `/manifest`), or
   - the chunk archive (`chunkfs.js` + `manifest.json` + `chunks/`).
5. Emscripten starts the game. `src/` runs unchanged.
6. RWMBR draws through WebGL 2. `window_webgl.cpp` presents finished frames as `ImageBitmap`s.
7. `index.html` draws the latest bitmap on the visible canvas and hides the loader on the first frame.
8. Keyboard/mouse input is written into a `SharedArrayBuffer` ring; the game polls it each frame.
9. Audio is mixed into another shared ring and played by an `AudioWorklet`.
10. Saves and settings are copied to the page's IndexedDB so they survive a reload.

## Splash screens

The real game's `GS_START_UP` and `GS_INIT_ONCE` states render the EAX, NVIDIA, title, and loading screens. The web layer:

- does not play the Rockstar logo movie
- blocks preload only on the wasm and splash textures
- paces vsync'd swaps against the page's `requestAnimationFrame` counter
- force-presents frames during the splash sequence so short fades are not dropped

## Renderer notes

RWMBR is RenderWare's mobile GL ES renderer. The web build runs it on WebGL 2 with:

- client-array uploads into scratch VBOs
- a single-threaded render queue on the worker
- renderable sized render-target formats
- WebGL capability probing for S3TC and anisotropic filtering
- the original shadow-camera path, including the invert pass

## Threading

The web build keeps the render queue on the module's worker thread. There are no pthreads driving GL: a second thread cannot make the page's WebGL context current. Audio runs on the Web Audio thread; the page runs presentation and input.

## Save data

The game writes to its `/user` files in the Emscripten file system. The window layer mirrors changes to the page with `postMessage`; `index.html` stores them in IndexedDB and restores them before the next worker starts.

## No assets in the repository

The architecture assumes game data is supplied by the user. The source tree, build system, and server never contain the game's files, only the code that reads them.
