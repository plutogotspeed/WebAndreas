# The browser build

The PC game compiled to **wasm32** with **Emscripten**, drawn with RenderWare's GL ES 2 driver on a **WebGL 2** canvas,
with the game's own audio units mixed into the page's speakers. This is the how-to; [docs/web-port.md](../../docs/web-port.md)
is the design and the record of what was measured.

The repository contains **no game files**. You need your own installed copy of *GTA: San Andreas* 1.0 for PC; the page
reads it read-only from your disk through the server in this folder. The build is a development preview, not a
distributable game.

## What you need

- **The game**: an installed 1.0 copy (the folder that contains `data/gta.dat`, `models/gta3.img`, `audio/` and
  `movies/`), about 12 GB. The Steam/2.0/remastered releases are not this data set.
- **RenderWare 3.6's SDK headers** in `deps/rw36/RW36/Graphics/rwsdk/include/d3d9` (the repository ships no `deps/`).
  The web build needs only those headers, not the 2002 compilers; [the root README](../README.md#2-the-toolchain-in-deps-one-of-three-ways)
  step 2 has the prepared zip. If they are somewhere else, pass `-DGTASA_RW_INCLUDE=<that .../include/d3d9>` to CMake.
- **Git**, **Python 3.10+**, **Node.js 18+**, **CMake 3.20+**, **Ninja**, and the **Emscripten SDK**.
- About 10 GB of free disk for the build, and a browser with WebGL 2 (current Chrome, Edge or Firefox).
- Windows, Linux or macOS. The commands below are the same except for activating Emscripten (`emsdk_env.bat` on
  Windows, `source ./emsdk_env.sh` elsewhere).

## One-time setup

```sh
# an Emscripten SDK, if you do not have one
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install latest
./emsdk activate latest
source ./emsdk_env.sh          # Windows: emsdk_env.bat
cd ..

# CMake and Ninja, if they are not installed already
python -m pip install --user cmake ninja
```

Emscripten's `emcc`, `emcmake` and its own Node must be on `PATH` in every shell that builds the project.

## Build

From the repository's root:

```sh
emcmake cmake -S port/web -B build/web-browser -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGTASA_WEB_BROWSER=ON
cmake --build build/web-browser
```

The first build compiles every game unit and RenderWare and takes a while (tens of minutes on a laptop). It writes
`build/web-browser/gta_sa.js` and `gta_sa.wasm`. The build is pinned to `-O1`; do not raise it to `-O2` (Emscripten's
post-link pass fails on this module, see [docs/web-port.md](../../docs/web-port.md)).

## Run

```sh
node port/web/server.js "<the game's folder>" --port 8099 --build build/web-browser
```

Then open **<http://127.0.0.1:8099/>** in the browser. Do not open `port/web/www/index.html` from the file system: the
page needs the server's HTTP range support, its game-folder manifest and its cross-origin isolation headers.

Quotes matter when the game's path contains spaces:

```sh
node port/web/server.js "D:\Games\GTA San Andreas" --port 8099 --build build/web-browser
```

### What you should see

The San Andreas front end, with **Start Game / Options / Quit**. Start a new game and the opening cutscene plays.
Sound starts on the first click or key press because browsers only allow an `AudioContext` after a user gesture. Once
gameplay begins, the mouse is captured automatically (Pointer Lock); the browser may require the first click or key
press in gameplay to grant it. Press `Esc` to release the mouse.

### URL options

| URL | What it does |
|---|---|
| `/` | Normal start: front end, then the game you start |
| `/?play=1` | Skip the front end and start a new game immediately (unattended runs and tests) |
| `/?skipcutscenes=1` | Load the cutscenes but skip their playback |
| `/?ui=1` | Show the diagnostic page (state, frame rate, log, restart, sound/debug buttons) |
| `/?frames=3000` | Run at most 3000 frames, then exit (diagnostics; no budget by default) |
| `/?res=1280x720` | Render resolution: default 1280x720; 640x480 or 800x600 is faster, 1920x1080 sharper |
| `/?fast=1` | Skip the per-frame GPU sync before presenting: faster on some GPUs, may tear |

## Troubleshooting

- **`SharedArrayBuffer` is not defined / the worker never starts**: the page must be cross-origin isolated. Serve it
  with `port/web/server.js`, which sends `Cross-Origin-Opener-Policy: same-origin` and
  `Cross-Origin-Embedder-Policy: require-corp`; a static host must send both itself.
- **`build/web-browser has no gta_sa.wasm`**: the build did not finish, or `--build` points at the wrong folder.
- **`EADDRINUSE`**: another server is using the port; pass `--port 8100` (or any free port).
- **A 404 for a game file**: the folder given to `server.js` must be the game's own folder, the one containing
  `data/gta.dat`, not its parent or a subfolder.
- **No mouse capture**: click once inside the game window after gameplay starts. Browsers only grant Pointer Lock from
  a user gesture, and an embedded/iframe page can refuse it altogether; the game still accepts the mouse without it,
  but the cursor can leave the window.
- **No sound**: click once in the page. If the audio context cannot start, the game view shows a small `sound failed`
  retry in the top-right; the `?ui=1` page has its own sound button and the audio log.

## Hosting it

`port/web/server.js` is the reference host: it serves the page, the build, `/manifest` (the walk of the game folder) and
the game folder itself as HTTP Range requests. A static host has to provide the same three things and the two isolation
headers above; serving the folder as ordinary 200 responses is not enough. The server has no authentication, so keep it
on localhost or put it behind something that does.
