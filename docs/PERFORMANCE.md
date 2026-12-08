# Streaming and performance

The game's file API is synchronous. The web layer cannot make it asynchronous without rewriting the game, so it hides latency with read-ahead, caches, and audio buffering.

## Packet mode (`chunkfs.js`)

The packet site stores the game folder in 1 MB chunks (configurable). `chunkfs.js`:

- keeps 64 chunks in memory (64 MB; 48 MB on low-memory devices)
- prefetches 32 chunks ahead of the current read (64 for radio/audio)
- runs up to 3 prefetches concurrently from the page, whose event loop stays live
- requests prefetched chunks through the service worker with the `x-webandreas-prefetch` header
- lets the service worker cache the response, so the game's next synchronous read is a cache hit

The game worker never returns to its JavaScript event loop, so its own `fetch` callbacks can starve. Reads therefore post a small prefetch request to the page, and the page keeps fetching while the worker is blocked in a synchronous read.

The service worker only caches, deduplicates in-flight downloads, and serves the immutable chunk files. It does not schedule game reads.

## Compressed transfer

The chunk files are binary, but `_headers` serves them as `Content-Type: text/plain` so Cloudflare Pages Brotli-compresses them on the wire. The chunk contents and the manifest do not change.

Typical Brotli transfer sizes:

| Data | Size |
| :--- | :--- |
| `gta3.img` | ~46% |
| `player.img` | ~29% |
| `anim/cuts.img` | ~64% |
| `data/script` | ~30% |
| audio streams | ~92% (little gain) |

These are Cloudflare's on-the-fly ratios; a max-quality precompressed copy would be smaller. A random 1 MB miss in `gta3.img` now transfers about 0.48 MB, so the synchronous wait is roughly halved, and the 1.4 GB visual fill drops to about 0.65 GB. The service worker strips `Content-Encoding` and `Content-Length` before caching or returning a response: the Fetch API hands it the decoded body but keeps the encoding header, and a later Cache Storage hit could otherwise be decoded twice. The browser still decompresses the transfer normally.

Hosts that ignore `_headers` still work; they just serve the chunks uncompressed.

## Direct folder mode (`httpfs.js`)

The direct server answers HTTP Range requests. `httpfs.js`:

- uses 512 KB chunks
- caches 16 chunks (8 MB)
- fetches up to 8 chunks ahead, 2 at a time
- keeps prefetched chunks in a JS map so the next synchronous read does not touch the network

This mode needs a server with Range support. Packet mode does not.

## OPFS mode

`?opfs=1` (or `?install=1`) downloads the entire chunk archive into one OPFS file. The game worker opens a `FileSystemSyncAccessHandle` and reads that file synchronously; no network, service worker or chunk cache is involved. The first install is large, but later launches are local and have no streaming stalls. Without OPFS, the read-ahead settings above are the fallback.

## Memory reclamation

Every port-owned cache is bounded, so nothing grows forever: packet and direct-mode caches evict old chunks on each insert, the GPU texture pool deletes unused entries when it reaches its cap, and the immediate-mode vertex arrays only grow to the current frame's needs.

The browser build also keeps its baseline small:

- 8 pre-spawned pthread workers instead of 16. Each worker stack is 2 MB, so this saves 16 MB of wasm heap before any game data loads (Emscripten still spawns another worker on demand).
- The packet cache is 32 chunks (32 MB; 24 MB on low-memory devices) and the direct cache is 16 chunks (8 MB). The persistent service-worker cache holds the complete fetched set, so RAM only needs the hot working set.
- The 8 MB raw-framebuffer ring for `?debug=1` is only allocated when debug mode is requested; normal play keeps 4 bytes.
- The idle texture pool is 2 MB (0.5 MB on low-memory devices).

These reduce the baseline and the wasm high-water mark; once a level is loaded, the game's live assets are still the dominant cost.

Above 600 MB of wasm heap, the window layer also runs a reclaim pass every 2 seconds. It:

- drops the cold part of the packet cache, keeping the most recent 16 chunks so the current stream is not re-fetched
- frees the camera readback buffer
- clears the immediate-mode vertex arrays and closes the Im2D scratch buffer; both reallocate on demand
- deletes unused GPU textures from the pool

Live game assets, meshes, textures in use, and compiled shaders are not touched. There is no routine worker restart; the only restart is an emergency guard at 1.8 GB, just below the 2 GB wasm ceiling, or an actual OOM/abort error. `?trimtest=1` runs the reclaim pass every 15 swaps so the path can be tested.

## Stream-ahead cache fill

Streaming is hidden by outrunning it. After the worker starts, `loading.js` fills the persistent service-worker chunk cache in priority order:

1. `data/`, `text/`, and small model files
2. `models/gta3.img`, `gta_int.img`, and `player.img` (the random reads that show as pop-in and frame hitches)
3. animations and cutscene assets
4. radio streams, only with `?warm=all`
5. sound effects, only with `?warm=all`

It starts one second after boot, while the splash screens are still up, and uses six concurrent fetches. During play it drops to two low-priority fetches so the game's synchronous reads take the link. Chunks already in Cache Storage are skipped, the storage is marked persistent, and the fill resumes when the page becomes visible.

The default mode fills the visual tiers (~1.4 GB). `?warm=all` adds the 3.3 GB audio archive; `?warm=0` disables the filler. It is skipped for `?opfs=1`, `?preload=all`, and Save-Data connections. The blocking preload only covers the wasm and splash/loading TXDs, so the splash sequence still appears immediately.

## Audio buffering

The page creates a 65,536-frame shared ring (~1.36 s at 48 kHz). The game's mixer targets 24,576 frames (~510 ms) and mixes in 4,096-frame slices. A slow frame or a chunk fetch therefore does not immediately empty the ring and cause radio/effects stutter.

The AudioWorklet only consumes the ring; it never blocks.

## Presentation

The page presents finished `ImageBitmap`s on its own `requestAnimationFrame` loop. The worker's vsync'd swaps wait on a shared rAF counter, which paces the splash sequence without dropping its short fades.

The worker keeps **one presented frame in flight**. The page acknowledges each frame after drawing it, and the worker will not call `transferToImageBitmap()` again until that acknowledgement arrives. Before this, a throttled or background page received a 60 Hz stream of bitmaps that it had to create and drop; the browser process could grow by gigabytes over a long session even though the game's own heap stayed flat. The page also closes each bitmap explicitly after transferring it to the canvas. With the acknowledgement, a hidden tab simply stops taking frames and long-session memory stays bounded.

## Tuning

| Knob | Where | Default |
| :--- | :--- | :--- |
| Packet cache chunks | `chunkfs.js` `CHUNKS` | 64 (48 low-memory) |
| Stream-ahead fill | `loading.js` `warmCache` | visual, 6 idle / 2 in play |
| Stream-ahead depth | `?warm=all` | adds 3.3 GB of audio |
| Packet prefetch ahead | `chunkfs.js` `chunkAt` | 32 (64 audio) |
| Packet prefetch concurrency | `index.html` `pumpPrefetch` | 3 |
| Direct cache chunks | `httpfs.js` `CHUNKS` | 32 |
| Direct prefetch ahead | `httpfs.js` `PREFETCH_AHEAD` | 8 |
| Direct prefetch concurrency | `httpfs.js` `PREFETCH_ACTIVE` | 2 |
| Audio ring | `index.html` `ringFrames` | 65536 |
| Mixer target | `dsound_webaudio.cpp` `kTargetFrames` | 24576 |

Increase the audio ring/target if the target machine has long streaming stalls. Decrease the chunk caches on memory-constrained devices.
