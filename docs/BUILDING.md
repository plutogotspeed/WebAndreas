# Building WebAndreas

## What you are building

The web build compiles `src/` with Emscripten into:

- `build/web-browser/gta_sa.js` — the Emscripten module factory
- `build/web-browser/gta_sa.wasm` — the game

The page and worker scripts live in `port/web/www/`; they are copied into the final site by `port/web/make-static.js`.

## Requirements

| Tool | Version | Notes |
| :--- | :--- | :--- |
| Emscripten SDK | 4.x/5.x/6.x with a current `emcc` | Use the SDK's `emsdk_env` script |
| CMake | 3.20 or newer | `emcmake` comes from Emscripten |
| Ninja | Any recent version | The build is configured with `-G Ninja` |
| Python | 3.8+ | Runs the third-party source preparation script |
| Node.js | 18+ | Runs the local server and the packer |
| Git | Any recent version | Only needed to clone the repository |

The repository ships `thirdparty/`, which is source code. It does **not** ship the Emscripten SDK, a compiler, or any prebuilt libraries.

## 1. Install Emscripten

Linux/macOS:

```bash
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install latest
./emsdk activate latest
source ./emsdk_env.sh
```

Windows:

```bat
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
emsdk install latest
emsdk activate latest
emsdk_env.bat
```

Confirm:

```bash
emcc --version
emcmake --version
```

## 2. Configure and build

From the repository root:

```bash
emcmake cmake -S port/web -B build/web-browser -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DGTASA_WEB_BROWSER=ON
cmake --build build/web-browser
```

Windows:

```bat
emcmake cmake -S port/web -B build\web-browser -G Ninja ^
  -DCMAKE_BUILD_TYPE=RelWithDebInfo ^
  -DGTASA_WEB_BROWSER=ON
cmake --build build\web-browser
```

The first configure runs `port/linux/tools/thirdparty.py`, which prepares the game's bundled JPEG, PNG, zlib, and audio libraries. That is expected.

To speed up the build on a machine with many cores:

```bash
cmake --build build/web-browser --parallel 8
```

### Build options

`GTASA_WEB_BROWSER=ON` is the browser target. It produces the Web Worker module and WebGL 2 renderer.

The web build intentionally stays at `-O1`. The existing CMake comments document two failures with `-O2` in this tree:

- Emscripten's binaryen pass crashes on the 34 MB module.
- The 2004 game code exposes undefined behavior when compiled at `-O2`.

Do not change that optimization level unless you are prepared to debug those issues.

## 3. Verify the build

```bash
ls build/web-browser/gta_sa.js build/web-browser/gta_sa.wasm
```

Both files must exist. The wasm is roughly 35–40 MB.

## 4. Build the static site (optional)

If you want a self-contained folder for static hosting:

```bash
node tools/pack-game.mjs --game "D:\Games\GTA San Andreas" --out build/webandreas
```

This copies `port/web/www` plus the wasm and the game's chunk archive into `build/webandreas/`.

See [PACKAGING.md](PACKAGING.md).

## Troubleshooting

### `No rwcore.h in GTASA_RW_INCLUDE`

`port/web/CMakeLists.txt` expects `src/RenderWare/include/rwcore.h`. Make sure you cloned the full repository and did not exclude `src/`.

### `tools/thirdparty.py failed`

The third-party preparation needs Python 3 and write access to the build folder. Delete `build/web-browser` and configure again.

### `emcmake: command not found`

Run the emsdk environment script in the same shell before configuring.

### The page never leaves the loading screen

- Check the browser console for `SharedArrayBuffer` or COOP/COEP errors.
- Serve through `node server.mjs` or another server that sends:
  - `Cross-Origin-Opener-Policy: same-origin`
  - `Cross-Origin-Embedder-Policy: require-corp`
- Confirm `build/web-browser/gta_sa.wasm` exists.

### The game boots but cannot find data files

The game folder must contain a PC *GTA: San Andreas* installation. At minimum, the loader expects `data/gta.dat`; the game streams the rest of `data/`, `models/`, `text/`, and `audio/` as needed.

## Clean build

```bash
rm -rf build/web-browser
emcmake cmake -S port/web -B build/web-browser -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DGTASA_WEB_BROWSER=ON
cmake --build build/web-browser
```
