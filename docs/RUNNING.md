# Running WebAndreas

There are two supported ways to run the port:

1. **Direct folder mode** — the server reads the original game files in place. Best for development.
2. **Packet/static mode** — a chunked site is generated from the game folder and served by a tiny static server. Best for hosting.

Neither mode copies game data into this repository.

## Direct folder mode

### Put the game files somewhere

Use an original PC *GTA: San Andreas* installation. The folder should contain:

```text
data/
models/
text/
audio/
...
```

For local convenience:

```text
webandreas/
  game/
    data/
    models/
    text/
    audio/
```

`game/` is gitignored.

### Start the server

With `game/` at the repository root:

```bash
node server.mjs
```

Or pass an existing installation:

```bash
node server.mjs --game "C:\Program Files (x86)\Rockstar Games\GTA San Andreas"
```

Options:

```text
--game <folder>   game folder (default: ./game)
--port <n>        HTTP port (default: 8080)
--build <folder>  wasm build (default: ./build/web-browser)
--requests        log every HTTP request
```

Open <http://localhost:8080>.

The local runner starts `port/web/server.js`, which:

- walks the game folder and builds an in-memory manifest
- serves `port/web/www` as the page
- serves `build/web-browser/gta_sa.js` and `gta_sa.wasm`
- serves game files with HTTP Range support
- sends `Cross-Origin-Opener-Policy: same-origin` and
  `Cross-Origin-Embedder-Policy: require-corp`

Those two headers are required. Without them the page is not cross-origin isolated, `SharedArrayBuffer` is unavailable, and the worker/audio rings cannot start.

### Custom server / nginx / CDN

A custom host must provide:

1. `COOP: same-origin` and `COEP: require-corp` on the page and worker files.
2. Range requests for the game folder (or the chunk files).
3. A `/manifest` response listing the game file names and sizes, exactly as `port/web/server.js` does. See `port/web/server.js` for the JSON shape.

If you cannot provide Range requests, use packet mode instead.

## Packet/static mode

Build the wasm first, then:

```bash
node tools/pack-game.mjs --game "D:\Games\GTA San Andreas" --out build/webandreas
```

The output folder contains:

- the page and worker scripts
- `gta_sa.js` / `gta_sa.wasm`
- `manifest.json`
- `chunks/NNNNNN.bin`
- `static-server.js`

Serve it locally:

```bash
node build/webandreas/static-server.js --port 8100
```

Or:

```bash
node server.mjs --static build/webandreas --port 8100
```

Open <http://localhost:8100>.

Any static host works if it sends COOP/COEP. The generated folder is gitignored; do not publish it from this repository.

## Page launcher

On first load the page shows the San Andreas-style WebAndreas launcher before the game starts:

- **PLAY** starts the session.
- **ASPECT RATIO** cycles 16:9, 16:10, 4:3, 21:9 and Fill. The chosen shape becomes the game canvas's pixel size; the view fills the screen in that shape.
- **RESOLUTION** cycles 480p, 720p (recommended), 1080p, 1440p and 4K. The exact size is shown below the menu and capped at 3840×2160.
- **ASSETS** selects how game data arrives:
  - **Stream** (default in packet mode): the normal chunk streaming and cache.
  - **Download**: installs the complete archive into OPFS before starting (the same as `?opfs=1`), then reads it locally.
  - **Source**: on the hosted build, opens the source-server address panel; on the direct-folder page it uses the files served by `server.js`.
- **MODS** opens the mod manager. It accepts loose files, folders, and zip archives, has a dedicated `.lua` import that places scripts in `moonloader/`, and links the searchable **LUA API DOCS** page. Matching game paths are served from the mod overlay instead of the archive; new loose files are added to the virtual file system. Mods persist in IndexedDB. The built-in GPS is a toggle here, on by default. CLEO scripts are not supported; ASI/CLEO/DLL plugins are native x86 code and cannot run in the browser.

Put MoonLoader scripts in `moonloader/` inside a mod zip/folder (`.lua`). The port has an experimental Lua 5.1 runtime with a MoonLoader-compatible core: `wait`/coroutines, `print`, script metadata, keyboard state, clocks and time of day, player coordinates/heading/health/money, `printStringNow`/`printHelpString`, model streaming, basic vehicle creation/coordinates, and `memory.*` reads/writes. Object handles are virtual addresses in a reserved range, so original struct offsets work (`memory.getfloat(playerPed + 0x540)`); 585 original PC global addresses from gta-reversed are mapped to the matching public statics in this decompilation. Its ImGui layer uses Dear ImGui with `imgui_impl_opengl3` on the game's WebGL 2 frame: register `imgui.OnDraw(function() ... end)` (or `imgui.OnDrawFrame`) and draw with `imgui.Begin`, `Text`, `Button`, `Checkbox`, `SliderFloat`, `Separator`, `SameLine`, `SetNextWindowPos`, `SetNextWindowSize`, `BeginChild`, `Columns`, `InputText`, `ImVec2`, `ImBool`, `ImFloat` and `ImBuffer`. The compatibility layer registers 250+ functions: the core, input/time/player/ped/vehicle getters and setters, ped/vehicle/object pool enumeration, camera, weather, wanted level, blips, file I/O, custom audio streams and native frontend sounds, synchronous HTTP and WebSocket helpers, vector/distance/heading/world-to-screen helpers, `lua_thread.create` child coroutines, `onScriptTerminate`/`onExitScript` events, custom TTF fonts and 2D text, the ImGui widgets, and `runOpcode(opcode, args, resultTypes)` — a bridge into the game's SCM VM for commands without a named wrapper. The full searchable catalogue is served at `/lua-api.html` and every function is listed with its signature and example. It also provides `thisScript`, `require('bit')`, `require('memory')`, `addEventHandler('onWindowMessage')`, the common `renderDrawLine`/`renderDrawBox`/`renderDrawPolygon`/`renderFontDrawText` calls, and the authentic MoonLoader path-node functions `getClosestCarNode`, `getClosestCharNode`, `getClosestCarNodeWithHeading`, `getNthClosestCarNode` and `getNthClosestCarNodeWithHeading`. Their real PC addresses are `0x44F460` (`FindNodeClosestToCoors`), `0x44F8C0` (`FindNthNodeClosestToCoors`), `0x4515D0` (`DoPathSearch`) and `0x452760` (`ComputeRoute`). `loadPathNodes` and `findPath` are port extensions over those real functions: `loadPathNodes` loads all 64 map path regions, and `findPath` uses `DoPathSearch` for local routes and a whole-graph A* when the target is too far for the game's region-limited search, retrying with switched-off road nodes included. The authentic map-waypoint functions `getTargetBlipCoordinates`, `setTargetBlipCoordinates`, `placeWaypoint` and `removeWaypoint` work, and `getRadarRect`/`worldToRadarScreen` expose the game's radar rectangle and `CRadar` projection. `setMapRoute`/`clearMapRoute` give a world-space route to the port, which draws it inside `CRadar::DrawMap` and the frontend map's blip pass, so it is clipped like map content and sits under the radar border/blips; the sample trims the part already driven as the player moves. Custom TTF fonts are supported; immediate-mode render/texture-upload commands remain stubs. Custom DFF/TXD/IFP assets can be loaded at runtime with `loadDff(path, modelId)`, `loadTxd`/`loadTxdForModel` and `loadIfp`/`playIfpAnimation`; a DFF replaces an existing clump model slot (collision/handling stay those of the slot) and `createObject` creates objects. The `/widescreen.lua` sample uses native CLEO `0A8C` write_memory on `0xBA6793` (the menu's widescreen preference) and `0xB6F065` (the camera's wide-screen flag), with port opcode `0x7F01` as a fallback, plus port opcode `0x7F02` for the height-based HUD/radar/bars/HUD-text scaling; the Widescreen Fix is off by default and is enabled from the MODS page's WIDESCREEN MOD toggle (the built-in `/widescreen.lua` sample), with port opcode `0x7F02` for the height-based HUD/radar/bars/HUD-text scaling; the HUD fix can also be toggled from Lua, while front-end menus still use the vanilla width scaling. Draw callbacks must not call `wait()`. The built-in GPS (a MODS toggle, on by default) sets its target from the map waypoint and draws the route on the minimap and full map; F6 toggles the route, and the same script is served as `/gps.lua` for use as a normal MoonLoader mod. It does not run `moonloader.asi`, SAMPFUNCS/SA-MP, D3D9/Dxut code, arbitrary unmapped exe addresses or native plugins; a missing function stops that script with a Lua error in the page log. Classic PC memory is translated by the port's unified `MemoryMapper` (`RAW_PTR`, `GET_SET`, `POOL_RESOLVER`, `OFFSET_REMAP`), which backs `readMemory`/`writeMemory`, `0A8C`/`0A8D`, entity handles and the `0x00BF`/`0x00C0`/`0x01B6`/`0x0337`/`0x00AA`/`0x02E0` companions; unmapped accesses are deduplicated and reported by `dumpMapperMisses()`/`getMapperMisses()`. `memory_bridge.lua` exposes a namespaced wrapper, and `setShaderUniform` updates a renderer-facing `ShaderUniformState` read per frame. `streamer.lua` adds non-blocking asset streaming: it has the page prefetch an asset's chunks while the game runs, polls the shared status with `streamerPrefetch`/`streamerStatus`, and loads one queued DFF/TXD/IFP per frame; `streamer.requestModel` polls `hasModelLoaded` instead of calling the blocking `loadAllModelsNow`. The **VIBRANT VISUALS** MODS toggle (off by default) mounts a built-in `vibrant_visuals.lua` preset that uses `setShaderUniform` to drive the renderer's post-process colour grade (saturation, vibrance, contrast, bloom, gamma, temperature, vignette, hue).

Files inside an IMG archive cannot be replaced by the overlay because the game reads IMG entries by offset; repack the IMG for those. ASI and ModLoader plugins are Windows binaries and cannot execute inside the wasm port.

The launcher's background photographs are optional local art: put them in `port/web/www/launcher/` (the generated site copies that folder) and they cross-fade behind the menu. They are not part of the source repository.

`?launch=0`, `?play=1` and `?ui=1` bypass the launcher for tests and the diagnostic page.

## Controls

- Keyboard and mouse follow the PC game's default bindings.
- Click the game view once to focus it and start audio.
- While playing, the game requests Pointer Lock and hides the cursor so mouse look is relative and unrestricted. Press `Esc` to release it, then click the canvas to lock it again.
- Menus release the pointer so the cursor can select items.
- Gamepads are supported through the browser Gamepad API.
- Touch controls appear automatically on touch devices; `?touch=1` and `?touch=0` force them on or off.

## URL options

| Option | Effect |
| :--- | :--- |
| `?play=1` | Start directly into the game, bypassing the launcher and the main menu |
| `?launch=0` | Bypass the launcher and start normally |
| `?ui=1` | Show the diagnostic page instead of the launcher |
| `?skipcutscenes=1` | Skip the introduction |
| `?res=1280x720` | Set the render size (forced over saved desktop video modes on web) |
| `?trace=1` | Enable port tracing (costs GPU readbacks) |
| `?present=0` | Skip presenting frames, for measuring render cost |
| `?fast=1` | Trade the per-frame GPU sync for throughput |
| `?touch=1` / `?touch=0` | Force touch controls on/off |
| `?debug=1` | Show the debug diagnostic view |
| `?preload=all` | Preload the entire packet archive into Cache Storage before starting |
| `?warm=0` | Disable the background stream-ahead cache fill (packet mode) |
| `?warm=all` | Also cache the 3.3 GB audio archive ahead of play |
| `?opfs=1`, `?install=1` | Install the complete archive into OPFS for synchronous local reads |
| `?trimtest=1` | Run the memory-reclaim pass every 15 swaps, for testing |

## Common problems

### `server: no game folder`

The repository has no assets. Put your game files in `game/` or pass `--game`.

### `server: no browser build`

Run the Emscripten build first: [BUILDING.md](BUILDING.md).

### The page loads but the game never starts

- Check the browser console.
- Confirm the page is served over HTTP(S), not `file://`.
- Confirm COOP/COEP are present.
- Confirm the game folder has `data/gta.dat`.

### Mouse look does not work

Click the game canvas once. Browsers only grant Pointer Lock from a user gesture. If you pressed `Esc`, click again.
