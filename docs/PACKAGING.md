# Packaging game files

WebAndreas never commits or redistributes game data. Packet/static mode turns a folder you own into a chunked archive that a browser can stream.

## Why chunks?

The PC installation is several gigabytes. A browser should not download it all before showing the first splash. `port/web/make-static.js` concatenates the game files in path order, splits the archive into fixed-size chunks, and writes a manifest mapping each game path to an offset and size. The service worker and `chunkfs.js` fetch chunks on demand and cache them.

## Generate a packet site

Requirements:

- a completed web build in `build/web-browser/` ([BUILDING.md](BUILDING.md))
- an original *GTA: San Andreas* PC folder

From the repository root:

```bash
node tools/pack-game.mjs --game "D:\Games\GTA San Andreas" --out build/webandreas
```

Options:

```text
--game <folder>   game folder (or GAME_DIR, or ./game)
--out <folder>    output site (default: build/webandreas)
--chunk <bytes>   chunk size (default: 1048576; minimum: 65536)
```

The packer checks for `data/gta.dat` and `build/web-browser/gta_sa.wasm` before writing anything.

## Output layout

```text
build/webandreas/
  index.html
  boot.js
  boot-static.js
  loading.js
  chunkfs.js
  httpfs.js
  sw.js
  audio-worklet.js
  gta_sa.js
  gta_sa.wasm
  manifest.json
  chunks/000000.bin
  chunks/000001.bin
  ...
  static-server.js
```

`manifest.json` contains:

```json
{
  "chunkSize": 1048576,
  "files": [
    ["data/gta.dat", 0, 12345],
    ["models/gta3.img", 12345, 123456789]
  ]
}
```

The wasm is stored as the virtual entry `__gta_sa.wasm__` so no single file exceeds one chunk.

## Serve the packet site

```bash
node build/webandreas/static-server.js --port 8100
```

or:

```bash
node server.mjs --static build/webandreas --port 8100
```

The static server sends the required COOP/COEP headers.

## OPFS installation

For local, stutter-free reads after the first download:

```text
http://localhost:8100/?opfs=1
```

The page downloads every chunk once into the Origin Private File System. The game worker then opens a `FileSystemSyncAccessHandle` and reads the archive synchronously from local storage. Later visits reuse the archive automatically. The install is opt-in because it is about the size of the game folder.

If OPFS is unavailable or the install fails, the page falls back to chunk streaming.

## Hosting

Any static host can serve the folder if it sends:

```text
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

and serves `.wasm` as `application/wasm`.

No Range support is needed in packet mode: the page reads fixed chunk files.

The generated `_headers` also marks `/chunks/*` as `Content-Type: text/plain` with a long cache. Cloudflare Pages (and similar hosts) then Brotli/gzip the transfer; the chunk bytes and manifest are unchanged. A host that ignores `_headers` still works, just without compression.

## What must never be committed

Do not commit any of the following to Git:

- `build/`
- `game/`
- `*.wasm`
- `gta_sa.js`
- `manifest.json`
- `chunks/`
- the generated `webandreas/` site
- any `*.img`, `*.txd`, `*.dff`, `*.ipl`, `*.ide`, `*.dat`, audio, video, or save file
- `deps/`

The repository's `.gitignore` already covers these. If you create a release, publish only:

- source archives
- build instructions
- checksums or links

Do **not** attach the packed archive or the game files to a GitHub release.

## Updating the packet archive

When the game build changes, regenerate the site:

```bash
node tools/pack-game.mjs --game "<game folder>" --out build/webandreas
```

When only the wasm changes, the packer still rebuilds the manifest and chunks because the wasm is part of the archive. The browser's service worker version includes the build timestamp, so a new deployment is cached separately.
