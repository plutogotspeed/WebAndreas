# Streaming and performance

The game's file API is synchronous. The web layer cannot make it asynchronous without rewriting the game, so it hides latency with read-ahead, caches, and audio buffering.

## Packet mode (`chunkfs.js`)

The packet site stores the game folder in 1 MB chunks (configurable). `chunkfs.js`:

- keeps 64 chunks in memory (64 MB; 48 MB on low-memory devices)
- prefetches 32 chunks ahead of the current read
- runs up to 4 prefetches concurrently
- gives radio/audio reads a 64-chunk look-ahead
- requests prefetched chunks through the service worker with the `x-webandreas-prefetch` header
- lets the service worker cache the response, so the game's next synchronous read is a cache hit

The service worker only caches, deduplicates in-flight downloads, and serves the immutable chunk files. It does not schedule game reads.

## Direct folder mode (`httpfs.js`)

The direct server answers HTTP Range requests. `httpfs.js`:

- uses 512 KB chunks
- caches 32 chunks (16 MB)
- fetches up to 8 chunks ahead, 2 at a time
- keeps prefetched chunks in a JS map so the next synchronous read does not touch the network

This mode needs a server with Range support. Packet mode does not.

## OPFS mode

`?opfs=1` (or `?install=1`) downloads the entire chunk archive into one OPFS file. The game worker opens a `FileSystemSyncAccessHandle` and reads that file synchronously; no network, service worker or chunk cache is involved. The first install is large, but later launches are local and have no streaming stalls. Without OPFS, the read-ahead settings above are the fallback.

## Background warmup

After the worker starts, `loading.js` warms the service-worker cache with:

- everything under `data/` and `text/`
- models smaller than 32 MB
- the first 16 MB of `gta3.img`, `player.img`, and `gta_int.img`

It starts 3.5 seconds after boot, downloads two chunks at a time with a 40 ms gap, pauses while the game is in play, and stops if the page is hidden. `?warm=0` disables it. The blocking preload only covers the wasm and the splash/loading TXDs, so the splash sequence still appears immediately.

## Audio buffering

The page creates a 65,536-frame shared ring (~1.36 s at 48 kHz). The game's mixer targets 24,576 frames (~510 ms) and mixes in 4,096-frame slices. A slow frame or a chunk fetch therefore does not immediately empty the ring and cause radio/effects stutter.

The AudioWorklet only consumes the ring; it never blocks.

## Presentation

The page presents finished `ImageBitmap`s on its own `requestAnimationFrame` loop. The worker's vsync'd swaps wait on a shared rAF counter, which paces the splash sequence without dropping its short fades.

## Tuning

| Knob | Where | Default |
| :--- | :--- | :--- |
| Packet cache chunks | `chunkfs.js` `CHUNKS` | 64 (48 low-memory) |
| Packet prefetch ahead | `chunkfs.js` `PREFETCH_AHEAD` | 32 |
| Packet prefetch concurrency | `chunkfs.js` `PREFETCH_ACTIVE` | 4 |
| Direct cache chunks | `httpfs.js` `CHUNKS` | 32 |
| Direct prefetch ahead | `httpfs.js` `PREFETCH_AHEAD` | 8 |
| Direct prefetch concurrency | `httpfs.js` `PREFETCH_ACTIVE` | 2 |
| Audio ring | `index.html` `ringFrames` | 65536 |
| Mixer target | `dsound_webaudio.cpp` `kTargetFrames` | 24576 |

Increase the audio ring/target if the target machine has long streaming stalls. Decrease the chunk caches on memory-constrained devices.
