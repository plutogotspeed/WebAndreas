# gta-sa-web-port

A WebAssembly port of the *GTA: San Andreas* **loading screen** — the real state
machine (`CLoadingScreen`) and bar drawing (`CSprite2d::DrawBarChart`) ported from
the [gta-reversed](https://github.com/gta-reversed/gta-reversed) source tree and
compiled to WASM with Emscripten, rendering into a 640×480 software framebuffer.
The splash artwork is parsed straight out of **your own** `LOADSCS.txd` — no game
assets are included in this repository.

Progress: see [CHANGELOG.md](CHANGELOG.md).

Ported so far: the loading screen and the frontend main menu.
Copyright screen → 5–6 shuffled splash screens with the progress bar → fade to
black → **main menu** (Start Game / Options / Quit Game, with the quit
confirmation screen). Streaming, save slots and 3D are not ported yet.

## Requirements

- **Node.js 18+** (tested on 24.11.1) — only for the dev server.
- **A GTA: San Andreas 1.0 installation** with `models/txd/LOADSCS.txd` (the
  original PC release, not the Definitive Edition).
- Emscripten is **not** needed to run — a prebuilt `engine/sa-engine.wasm` is
  committed.

## Run it

```bash
cd web-port
./run.sh                 # or: node server.mjs
```

Then open **http://127.0.0.1:8080**. `run.sh` checks for Node and the compiled
WASM, warns if it cannot find the game, then starts the same server.

It starts **without the game installed** too — the page loads and reports the
missing `models/txd/LOADSCS.txd` instead of crashing, but there is no artwork to
show, so the loading screen will not play.

By default the server looks for game files in the **parent folder** of this repo,
so the expected layout is:

```
GTA San Andreas/          <- your installation
├── models/txd/LOADSCS.txd
├── gta_sa.exe
└── web-port/             <- this repo (index.html, engine/, server.mjs)
```

If the repo lives somewhere else, point the server at the install instead:

```bash
# Linux / macOS / Git Bash
SA_GAME_DIR="/path/to/GTA San Andreas" ./run.sh

# Windows cmd.exe / PowerShell
set SA_GAME_DIR=C:\Program Files\Rockstar Games\GTA San Andreas
node server.mjs
```

The server prints the folder it is reading from on startup — check that line
first if the page reports a missing TXD:

```
SA web port on http://127.0.0.1:8080  (game assets from C:\...\GTA San Andreas)
```

### Configuration

| Variable     | Default     | Meaning                                     |
| ------------ | ----------- | ------------------------------------------- |
| `SA_GAME_DIR`| parent folder | Path to the GTA:SA installation            |
| `SA_PORT`    | `8080`      | HTTP port                                   |
| `SA_HOST`    | `127.0.0.1` | Bind address (keep it loopback)             |

Do not use a generic `PORT` variable — this project deliberately ignores it.

### Controls

- **F1** — debug overlay (current splash texture / menu screen, item and text).
- **↑ / ↓** — move the menu selection, **Enter** — activate, **Esc** — back,
  **← / →** — change the focused option (sliders step, switches toggle, lists
  cycle).
- **Mouse** — moving shows the retail cursor and hovers the row under it; left
  click activates it.

Start Game needs the save-slot layer, so it reports that in the page instead of
pretending. The options screens (controller, mouse, joypad, audio, display,
display advanced, language) are live and keep their own copy of the settings.

## How it runs

`main.js` fetches the player's game files from `/game/...`, hands the bytes to
the WASM module, and presents the module's RGBA framebuffer once per frame with
`putImageData`. All of the actual work happens inside `engine/sa-engine.wasm`:
RenderWare chunk parsing, DXT1/3/5 decoding, splash ordering, screen-change
timing, bar geometry, GXT text hashing/lookup, font glyph metrics, menu layout
and input handling.

Files read from the installation:

| File | Used for |
| ---- | -------- |
| `models/txd/LOADSCS.txd` | loading screen splashes |
| `models/fronten1.txd` | frontend sprites: `arrow` highlight, `radio_*` station logos |
| `models/fronten2.txd` | menu background artwork (`back2`…`back8`), top-right 256×256 box |
| `models/fronten_pc.txd` | PC-only sprites (`mouse` cursor) |
| `models/fonts.txd` | font atlases `font2` (Gothic/Menu), `font1` (Subtitles) |
| `data/fonts.dat` | per-glyph proportional widths |
| `text/american.gxt` | every menu string |

## Rebuilding the WASM

Only needed if you change anything under `src/`.

```bash
# one-time: install Emscripten next to (or inside) the repo
git clone --depth 1 https://github.com/emscripten-core/emsdk.git ../.emsdk
cd ../.emsdk && python emsdk.py install latest && python emsdk.py activate latest
cd -

./build.sh        # writes engine/sa-engine.js + engine/sa-engine.wasm
```

`build.sh` finds emsdk at `./.emsdk` or `../.emsdk`; override with
`EMSDK_DIR=/path/to/emsdk ./build.sh`.

## Verifying without a browser

```bash
node tools/test_wasm.mjs
```

Runs the module headless for 3,200 frames and asserts the full sequence: TXD
textures parsed, bar reaching 100%, fade-out to black and shutdown. PNG snapshots
are written to `test-out/`.

`node tools/txd_probe.mjs <file.txd>` dumps a TXD's chunk structure and texture
table, useful when checking a file layout.

## Layout

```
index.html      entry point
run.sh          launcher: checks Node/WASM/game, starts server.mjs
main.js         fetch assets → WASM → present framebuffer
style.css       4:3 letterboxed canvas
engine/         built WASM module (committed)
src/            C++ sources
  engine_api.cpp            C ABI used by the page
  frontend/LoadingScreen.*  port of CLoadingScreen
  frontend/Sprite2d.*       port of CSprite2d::DrawBarChart
  frontend/Font.*           port of CFont (atlas glyphs + fonts.dat metrics)
  frontend/MenuManager.*    port of CMenuManager (all frontend screens, artwork,
                            radio station strip, sliders, mouse)
  text/gxt.*                port of CText/CKeyArray (GXT + JAMCRC key hash)
  gfx/Surface.*             software 2D blitter
  rw/txd.*                  TXD parser + DXT decoder
build.sh        rebuild engine/ from src/
server.mjs      dev server (app at /, game assets read-only at /game/)
tools/          headless test + TXD probe
```

## Not implemented yet

- `CStreaming` — the 140-chunk progress feed is paced by a timer, not by real
  asset loads, so the bar position is faithful but the timing is a stand-in.
- Save slots (`CPcSaveGame`), so **Start Game** and the load/delete screens are
  not available yet.
- GXT `~` colour tags (the menu strings do not use them).
- Language switching: only `american.gxt` is loaded, so the other four rows are
  listed but cannot swap the text tables yet.
- Control redefinition (`SCREEN_REDEFINE_CONTROLS` → `SCREEN_CONTROLS_DEFINITION`),
  which needs the control mapping tables.
- Audio itself: the station strip and its names are drawn from the textures and
  GXT keys, but nothing plays (no `CAudioEngine`).
- Loading audio (`AudioEngine::ServiceLoadingTune`) and the EAX/NVIDIA logo
  splashes.
- Streaming world, entities, physics and 3D renderer.

## Legal

This repository contains no Rockstar Games assets, only code. It reads the game
files from an installation you already own, at runtime. You need to own a copy of
GTA: San Andreas to use it.
