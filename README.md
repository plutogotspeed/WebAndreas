# WebAndreas

- Skip hastle and play here - https://webandreas.pages.dev
- WebAndreas Modding Docs (Custom LUA Mod Engine) - https://pluto-10.gitbook.io/webandreas-lua-api

## Introduction
A web port of the original **Grand Theft Auto: San Andreas**, built from the decompiled PC source and compiled to WebAssembly.

This repository contains **source code and tooling only**. It does **not** contain the game's assets, the compiled `.wasm`, the generated chunk archive, or any prebuilt site. You must supply your own legally owned copy of *GTA: San Andreas* and build the port yourself.

> **You must own a legitimate copy of Grand Theft Auto: San Andreas.** No game files are distributed here. The build reads the files from the folder you provide, or from a packet/chunk archive that you generate locally.

## What is this for?

WebAndreas is an attempt at porting *San Andreas* to the web using AI-assisted development and WebAssembly through a translation layer. The game's decompiled source is compiled with Emscripten; the original RenderWare rendering path is translated to WebGL 2; the front end, story, audio, input, and save system run in a Web Worker.

The goal is a browser version that behaves like the PC game rather than a remake: the original code, original data, original missions, original rendering flow.

## Status

| Feature | Status |
| :--- | :---: |
| Loading Screen | Yes |
| Main Menu | Yes |
| RenderWare 3D Game Rendering | Yes |
| Shaders | Yes |
| World Streaming | Yes |
| Story & Missions | Yes — full playable |
| Cutscenes | Yes |
| Audio | Yes |
| Input & Controls | Yes |
| Save / Load | Yes |
| Player & NPC Shadows | Yes |

## Documentation

The Lua API reference is available in two forms:

- **In the build:** the **LUA API DOCS** button in the MODS panel opens `/lua-api.html`, a searchable page generated from the runtime's function catalogue.
- **GitBook:** the published docs site is **https://pluto-10.gitbook.io/webandreas-lua-api/**.
- **GitBook source:** `docs/gitbook/` (`README.md`, `SUMMARY.md`, one page per category) and `.gitbook.yaml` point GitBook at it; the same catalogue is regenerated with `node port/web/make-gitbook-docs.js docs/gitbook`.

The catalogue covers every function registered by the runtime, including the MoonLoader-compatible core, pools/entities, vehicles, camera, weather, blips, files, ImGui/render helpers and the `runOpcode` SCM bridge. Port extensions are marked **PORT**.

## How it works

WebAndreas is split into four layers:

1. **`src/` — the decompiled game**
   The original *San Andreas* game code, RenderWare, and the game's third-party libraries. It is compiled unchanged for the web target.

2. **`port/linux/` — the POSIX platform layer**
   The Linux port's platform code supplies file access, timing, threads, input, audio, and the renderer glue. The web build reuses this layer with browser-specific implementations.

3. **`port/web/` — the Emscripten/web layer**
   - `window_webgl.cpp` creates the WebGL 2 context, presents frames, and runs the browser window/input loop.
   - `www/` contains the page, the worker boot scripts, the chunk file system, the service worker, and the Web Audio mixer.
   - `server.js` serves a local game folder directly for development.
   - `make-static.js` turns a game folder plus the wasm build into a chunked static site.
   - `static-server.js` serves that generated site locally.

4. **`port/linux/renderer/` — RWMBR**
   RenderWare's mobile/ES renderer, adapted to run on WebGL 2: render targets, shaders, texture formats, client arrays, skinning, shadows, and the frame queue.

At runtime:

- The page starts a **Web Worker** containing the wasm module and WebGL 2 context.
- Game files are read through a **service worker** and **chunk file system** (`chunkfs.js`), so the 4+ GB of assets are streamed and cached instead of loaded at once.
- Finished frames are transferred to the page as `ImageBitmap`s.
- Input is written into a `SharedArrayBuffer` ring that the game polls each frame.
- Audio is mixed by the game into another shared ring and played by an `AudioWorklet`.

## Launcher and mods

The page opens on a San Andreas-style launcher before the game boots:

- **Aspect ratio:** 16:9, 16:10, 4:3, 21:9 or Fill. The choice sets the canvas's pixel size; the game fills the screen in that shape without loading at a smaller size.
- **Resolution:** 480p, 720p (recommended default), 1080p, 1440p or 4K. It is combined with the aspect ratio and capped at 3840×2160.
- **Assets:** stream (default), download the complete archive to OPFS once, or use the original files from a local `server.js` source server.
- **Mods:** add loose files, folders, or zip archives, or import `.lua` MoonLoader mods directly into `moonloader/`. Matching paths are served from a mod overlay instead of the game archive, and new loose files are added to the virtual file system. Mods persist in IndexedDB. The built-in GPS is a MODS toggle, on by default. CLEO scripts are not supported; ASI/CLEO/DLL plugins are native x86 code and cannot run in the wasm build.

MoonLoader `.lua` scripts placed under `moonloader/` are loaded by an experimental port-layer Lua 5.1 runtime. Its first stage supports `wait`/coroutines, `print`, script metadata, keyboard state, game/local clocks and time of day, player coordinates/heading/health/money, `printStringNow`/`printHelpString`, model streaming, basic vehicle creation/coordinates, and `memory.*` reads/writes. Object handles are virtual addresses in a reserved range, so `memory.getfloat(playerPed + 0x540)` and similar original-offset reads work; 585 original PC global addresses from gta-reversed are mapped to the matching public statics in this decompilation. Its ImGui layer is Dear ImGui with `imgui_impl_opengl3` drawing into the game's WebGL 2 frame: scripts register `imgui.OnDraw(function() ... end)` (or the mimgui-style `imgui.OnDrawFrame`) and use `imgui.Begin`, `Text`, `Button`, `Checkbox`, `SliderFloat`, `Separator`, `SameLine`, `SetNextWindowPos`, `SetNextWindowSize`, `BeginChild`, `Columns`, `InputText`, `ImVec2`, `ImBool`, `ImFloat` and `ImBuffer`. The compatibility layer registers 250+ functions: the core, input/time/player/ped/vehicle getters and setters, ped/vehicle/object pool enumeration, camera, weather, wanted level, blips, file I/O, custom audio streams and native frontend sounds, synchronous HTTP and WebSocket helpers, vector/distance/heading/world-to-screen helpers, `lua_thread.create` child coroutines, `onScriptTerminate`/`onExitScript` events, custom TTF fonts and 2D text, the ImGui widgets, and `runOpcode(opcode, args, resultTypes)` — a bridge into the game's SCM VM for commands without a named wrapper. The full searchable catalogue is served at `/lua-api.html` (the **LUA API DOCS** button in MODS), and every function is listed with its signature and an example. It also provides `thisScript`, `require('bit')`, `require('memory')`, `addEventHandler('onWindowMessage')`, the common `renderDrawLine`/`renderDrawBox`/`renderDrawPolygon`/`renderFontDrawText` calls, and the authentic MoonLoader path-node functions `getClosestCarNode`, `getClosestCharNode`, `getClosestCarNodeWithHeading`, `getNthClosestCarNode` and `getNthClosestCarNodeWithHeading`. Their real PC addresses are `0x44F460` (`FindNodeClosestToCoors`), `0x44F8C0` (`FindNthNodeClosestToCoors`), `0x4515D0` (`DoPathSearch`) and `0x452760` (`ComputeRoute`). `loadPathNodes` and `findPath` are port extensions over those real functions: `loadPathNodes` loads all 64 map path regions, and `findPath` runs the game's own `DoPathSearch` for local routes and an A* over the full loaded node graph when the target is too far for the game's region-limited search (with an ignore-road-blocks pass for mission closures). The authentic map-waypoint functions `getTargetBlipCoordinates`, `setTargetBlipCoordinates`, `placeWaypoint` and `removeWaypoint` are supported. The port helpers `getRadarRect` (the radar or frontend-map rectangle in framebuffer pixels) and `worldToRadarScreen` (the game's own `CRadar` projection) expose the map transform, and `setMapRoute`/`clearMapRoute` hand a world-space route to the port, which draws it inside the game's own radar and frontend-map passes (clipped to the radar/map, under the radar border and map blips) rather than in the ImGui overlay. The route is trimmed from the start as the player advances. Textures, custom fonts and MoonLoader's immediate-mode `renderBegin` path are still stubs. The built-in GPS (a MODS toggle, on by default) sets its target from the map waypoint and draws the road route on the minimap and the full map; F6 toggles the route, and the same script is served as `/gps.lua` for use as a normal MoonLoader mod. A `/widescreen.lua` sample uses native CLEO `0A8C` write_memory on the real PC addresses `0xBA6793` (the menu's widescreen preference) and `0xB6F065` (the camera's wide-screen flag), with port opcode `0x7F01` as a fallback on older builds; port opcode `0x7F02` toggles the port-only HUD aspect fix, which makes the HUD, radar, bars and HUD text scale by screen height instead of stretching by width. The Widescreen Fix is off by default and is enabled from the MODS page's WIDESCREEN MOD toggle (off by default; the same built-in sample is served at `/widescreen.lua` and enables the HUD fix only on wide canvases). Front-end menus still use the game's vanilla width scaling for now.

Classic PC memory access now goes through a unified mapper (`port/linux/platform/MemoryMapper.h/.cpp`, C++20) instead of dereferencing x86 addresses. It supports `RAW_PTR`, `GET_SET`, `POOL_RESOLVER` and `OFFSET_REMAP` routes, typed `Read<T>`/`Write<T>`, sized reads/writes for CLEO's real `0A8C`/`0A8D`, and a deduplicated miss report (`dumpMapperMisses`/`getMapperMisses`). Starter entries cover player money and max health, gravity (through a wrapped `CPhysical::ApplyGravity`), timer/game speed, current/next weather, time of day, interior area, the wanted pointer/level, camera FOV/aspect and weather interpolation; `setShaderUniform` only writes a renderer-facing `ShaderUniformState` that `window_webgl.cpp` reads per frame. The same mapper backs `readMemory`/`writeMemory`, `memory.*`, entity handles and the `0x00BF`, `0x00C0`, `0x01B6`, `0x0337`, `0x00AA` and `0x02E0` companion handlers. `memory_bridge.lua` gives scripts a namespaced wrapper. `streamer.lua` adds non-blocking asset streaming: `streamer.addDff(path, modelId, {onLoaded=..., onFailed=...})`, `addTxd`, `addTxdForModel`, `addIfp`, and `requestModel(modelId)`. It asks the page to prefetch the asset's chunks into the cache while the game runs (shared status via a `SharedArrayBuffer`), polls without blocking, and loads at most one custom asset per frame; base-game model requests are polled with `hasModelLoaded` instead of calling `loadAllModelsNow`. Static streaming also fills a 32 × 1 MB `SharedArrayBuffer` chunk cache from the page so the worker reads prefetched chunks directly instead of making a synchronous XHR per chunk; pointer-lock mouse look is ignored while unlocked and the per-frame mouse delta is capped so a streaming hitch cannot snap the camera. The MODS page's **VIBRANT VISUALS** toggle (off by default) mounts a built-in `vibrant_visuals.lua` preset that drives the Lua `setShaderUniform` API: saturation, vibrance, contrast, bloom, gamma, temperature, vignette and hue are read by the renderer per frame as a post-process colour grade.

Custom **audio** (MP3/WAV/OGG URLs or data URIs), **TTF fonts**, and **UI rendering** are supported. Custom **DFF/TXD/IFP** assets can be loaded at runtime without replacing base files: `loadDff(path, modelId)` replaces an existing clump model slot, `loadTxd`/`loadTxdForModel` load texture dictionaries, and `loadIfp`/`playIfpAnimation` load and play animation files. `createObject` and the object getters/setters are available. Caveats: a DFF replaces a model slot (no new model IDs are created), and collision/handling remain those of the slot; custom IFP files are added to the animation manager and must be loaded before playing. It is not full MoonLoader: `moonloader.asi`, SAMPFUNCS/SA-MP, D3D9/Dxut interfaces, arbitrary unmapped exe addresses and native plugins cannot run; a function outside the supported subset stops that script with a Lua error in the page log.

The launcher cross-fades through San Andreas screenshots supplied locally in `port/web/www/launcher/`; those images are deliberately not committed to the source repository (they are game art). Without them the launcher falls back to its CSS skyline.

The old screenshot, replay and build-name overlays are gone. The launcher is the only page chrome; the game view is clean.

## Streaming and performance

The game reads files synchronously, so the web layer hides network latency instead of changing the game's file API:

- **Packet mode** keeps a 32-chunk prefetch window (64 for radio), three prefetches in flight from the page, and a 32 MB chunk cache in `chunkfs.js` (24 MB on low-memory devices).
- **Direct folder mode** keeps eight 512 KB Range chunks ahead, two requests in flight, and an 8 MB cache in `httpfs.js`.
- The wasm build pre-spawns 8 pthread workers instead of 16 (16 MB of stacks instead of 32 MB), the 8 MB debug readback ring is only allocated under `?debug=1`, and the idle texture pool is 2 MB (0.5 MB on low-memory devices).
- While the splash and menus are up, the loader fills the persistent service-worker cache ahead of the game. It caches `data/`, `text/`, models, world IMGs, and animations first (~1.4 GB, ~0.6 GB on the wire) six chunks at a time, then drops to two low-priority chunks during play so the game's own reads win. The cache survives visits, so streaming is invisible after the first fill. `?warm=all` also fills the audio; `?warm=0` disables the filler.
- Chunks are served as Brotli-compressed text (the manifest and contents are unchanged). A stalled random read waits for roughly half the old bytes for world data, and the service worker strips the encoding header before caching so cache hits stay decoded correctly.
- The worker keeps at most one presented frame in flight, acknowledged by the page, and closes each bitmap after transfer. A throttled or background tab therefore stops taking frames instead of accumulating ImageBitmaps; long sessions stay flat.
- The audio ring is 65,536 frames (~1.36 s), with a 24,576-frame mixer target (~510 ms) and 4,096-frame mix slices. That absorbs frame-time spikes while a streamed chunk is fetched.
- The original logo movie is not played. The game goes straight into its real EAX, NVIDIA, title, and loading splashes.

## Mouse capture

In gameplay the game requests **Pointer Lock**. Click the game view once after it starts; the cursor hides and mouse movement becomes relative, so the camera can be moved freely. Press `Esc` to release the pointer, then click the canvas again to re-capture it. Menus release the pointer so the normal cursor works.

## Requirements

### To run a prebuilt copy
- Node.js 18 or newer
- A modern browser with WebGL 2 and `SharedArrayBuffer` support
- The original PC *GTA: San Andreas* files (a 1.0 installation is expected)

### To build from source
- Emscripten SDK (emsdk)
- CMake 3.20+
- Ninja
- Python 3
- Node.js 18+
- A legally owned *GTA: San Andreas* PC installation

## Quick start

### 1. Get the game files

Copy your *GTA: San Andreas* installation into a folder named `game/` in the project root:

```text
webandreas/
  game/
    data/
    models/
    text/
    audio/
    ...
```

Or keep the install where it is and pass its path to the server.

Do **not** commit this folder. It is ignored by `.gitignore`.

### 2. Build the WebAssembly module

Linux/macOS:

```bash
source /path/to/emsdk/emsdk_env.sh
emcmake cmake -S port/web -B build/web-browser -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DGTASA_WEB_BROWSER=ON
cmake --build build/web-browser
```

Windows (PowerShell or `cmd`):

```bat
C:\path\to\emsdk\emsdk_env.bat
emcmake cmake -S port/web -B build\web-browser -G Ninja ^
  -DCMAKE_BUILD_TYPE=RelWithDebInfo ^
  -DGTASA_WEB_BROWSER=ON
cmake --build build\web-browser
```

The output is `build/web-browser/gta_sa.js` and `build/web-browser/gta_sa.wasm`.

### 3. Run it

With `game/` in the project root:

```bash
node server.mjs
```

Or point at an existing installation:

```bash
node server.mjs --game "C:\Program Files (x86)\Rockstar Games\GTA San Andreas"
```

Open **http://localhost:8080**.

The server sets the two headers the browser requires for `SharedArrayBuffer`:

```text
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

Without those headers the game cannot create its worker/audio rings.

## Two ways to serve the game

### Direct folder mode (recommended for development)

```bash
node server.mjs --game "D:\Games\GTA San Andreas" --port 8080
```

The Node server walks the game folder, exposes a manifest, and serves the files as HTTP Range requests. Nothing is copied or packed; the build reads the original files directly.

### Packet/static mode (recommended for hosting)

The static build concatenates the game folder into ordered chunks and generates a small manifest. It can be hosted by any static host that sends COOP/COEP.

```bash
node tools/pack-game.mjs --game "D:\Games\GTA San Andreas" --out build/webandreas
node build/webandreas/static-server.js --port 8100
```

Open **http://localhost:8100**.

The generated `build/webandreas/` folder contains the game data and must **not** be committed to Git. See [docs/PACKAGING.md](docs/PACKAGING.md) for the chunk format and hosting notes.

### Eliminating streaming stutter (OPFS)

On supported browsers, the page can install the complete archive into the Origin Private File System once:

```text
http://localhost:8100/?opfs=1
```

The first visit downloads the full ~4.7 GB, shows progress, and writes it to a local OPFS file. Later visits detect the installed archive automatically, open a synchronous OPFS handle in the game worker, and read packets directly from local storage. There is no service-worker/network path during gameplay, so packet streaming cannot stall the game.

Use `?install=1` as an alias. The install is opt-in because of its size; without it the game keeps using the current streaming mode.

## Repository layout

```text
src/                 decompiled game, RenderWare, third-party game libraries
port/linux/          POSIX platform layer, renderer, audio, input, stubs
port/web/            Emscripten build, page, worker boot, chunk FS, service worker
thirdparty/          game's bundled third-party source libraries
tools/               source-tree helper scripts
docs/                build, run, packing, and architecture documentation
server.mjs           local direct-folder server launcher
tools/pack-game.mjs  generate a chunked static site from your game folder
```

## Documentation

- [Building](docs/BUILDING.md) — Emscripten setup, build options, troubleshooting
- [Running](docs/RUNNING.md) — direct folder mode, ports, headers, controls
- [Packaging](docs/PACKAGING.md) — chunk format, static hosting, what must stay out of Git
- [Streaming & performance](docs/PERFORMANCE.md) — read-ahead, cache sizing, audio buffering
- [Architecture](docs/ARCHITECTURE.md) — worker, chunk FS, renderer, audio, input, save system

## No binaries in this repository

The repository intentionally excludes:

- `build/` and all compiled `.wasm`/generated JavaScript
- `deps/` SDKs
- game files (`*.img`, `*.txd`, `*.dff`, `*.ipl`, `*.ide`, `*.dat`, audio, video, saves)
- generated chunk archives and `manifest.json`
- local caches, logs, and save files

`.gitignore` enforces this. If you fork or mirror the project, keep the same rule: distribute source, not the game or its compiled assets.

## Credits

- [Almamu/gtasa-android-matching](https://github.com/Almamu/gtasa-android-matching) — decompiled source and RenderWare matching work this port builds on.

*Grand Theft Auto: San Andreas* and all related assets are property of Rockstar Games. This project is a technical port and is not affiliated with or endorsed by Rockstar Games.
