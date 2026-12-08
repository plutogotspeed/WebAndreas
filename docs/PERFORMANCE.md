# Streaming and performance

The game's file API is synchronous. The web layer cannot make it asynchronous without rewriting the game, so it hides latency with read-ahead, caches, and audio buffering.

## Packet mode (`chunkfs.js`)

The packet site stores the game folder in 1 MB chunks (configurable). `chunkfs.js`:

- keeps 256 chunks in memory (256 MB)
- prefetches 32 chunks ahead of the current read
- runs up to 4 prefetches concurrently
- requests prefetched chunks through the service worker with the `x-webandreas-prefetch` header
- lets the service worker cache the response, so the game's next synchronous read is a cache hit

The service worker only caches, deduplicates in-flight downloads, and serves the immutable chunk files. It does not schedule game reads.

## Direct folder mode (`httpfs.js`)

The direct server answers HTTP Range requests. `httpfs.js`:

- uses 512 KB chunks
- caches 128 chunks (64 MB)
- fetches up to 8 chunks ahead, 2 at a time
- keeps prefetched chunks in a JS map so the next synchronous read does not touch the network

This mode needs a server with Range support. Packet mode does not.

## Background warmup

After the worker starts, `loading.js` warms the service-worker cache with:

- everything under `data/` and `text/`
- models smaller than 32 MB
- the first 16 MB of `gta3.img`, `player.img`, and `gta_int.img`

It starts 2.5 seconds after boot, downloads one chunk at a time with a 40 ms gap, and stops if the page is hidden. `?warm=0` disables it. The blocking preload only covers the wasm and the splash/loading TXDs, so the splash sequence still appears immediately.

## Audio buffering

The page creates a 32,768-frame shared ring (~680 ms at 48 kHz). The game's mixer targets 16,384 frames (~340 ms) and mixes in 4,096-frame slices. A slow frame or a chunk fetch therefore does not immediately empty the ring and cause radio/effects stutter.

The AudioWorklet only consumes the ring; it never blocks.

## Presentation

The page presents finished `ImageBitmap`s on its own `requestAnimationFrame` loop. The worker's vsync'd swaps wait on a shared rAF counter, which paces the splash sequence without dropping its short fades.

## Tuning

| Knob | Where | Default |
| :--- | :--- | :--- |
| Packet cache chunks | `chunkfs.js` `CHUNKS` | 256 |
| Packet prefetch ahead | `chunkfs.js` `PREFETCH_AHEAD` | 32 |
| Packet prefetch concurrency | `chunkfs.js` `PREFETCH_ACTIVE` | 4 |
| Direct cache chunks | `httpfs.js` `CHUNKS` | 128 |
| Direct prefetch ahead | `httpfs.js` `PREFETCH_AHEAD` | 8 |
| Direct prefetch concurrency | `httpfs.js` `PREFETCH_ACTIVE` | 2 |
| Audio ring | `index.html` `ringFrames` | 32768 |
| Mixer target | `dsound_webaudio.cpp` `kTargetFrames` | 16384 |

Increase the audio ring/target if the target machine has long streaming stalls. Decrease the chunk caches on memory-constrained devices.
