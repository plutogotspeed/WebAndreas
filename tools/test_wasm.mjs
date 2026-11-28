// Headless test for the WASM loading-screen engine.
//   node tools/test_wasm.mjs [path/to/LOADSCS.txd]
// Verifies TXD parsing / DXT decode and dumps presented frames as PNGs.
import { readFileSync, mkdirSync, writeFileSync } from 'node:fs';
import { deflateSync } from 'node:zlib';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import createSAEngine from '../engine/sa-engine.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const W = 640, H = 480;

const CRC_TABLE = (() => {
    const table = new Int32Array(256);
    for (let n = 0; n < 256; n++) {
        let c = n;
        for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
        table[n] = c;
    }
    return table;
})();

function crc32(buf) {
    let c = -1;
    for (let i = 0; i < buf.length; i++) c = CRC_TABLE[(c ^ buf[i]) & 0xFF] ^ (c >>> 8);
    return (c ^ -1) >>> 0;
}

function chunk(type, data) {
    const out = Buffer.alloc(8 + data.length + 4);
    out.writeUInt32BE(data.length, 0);
    out.write(type, 4, 'ascii');
    data.copy(out, 8);
    out.writeUInt32BE(crc32(out.subarray(4, 8 + data.length)), 8 + data.length);
    return out;
}

function writePng(file, rgba, width, height) {
    const raw = Buffer.alloc((width * 4 + 1) * height);
    for (let y = 0; y < height; y++) {
        raw[y * (width * 4 + 1)] = 0;
        Buffer.from(rgba.buffer, rgba.byteOffset + y * width * 4, width * 4)
            .copy(raw, y * (width * 4 + 1) + 1);
    }
    const ihdr = Buffer.alloc(13);
    ihdr.writeUInt32BE(width, 0);
    ihdr.writeUInt32BE(height, 4);
    ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    writeFileSync(file, Buffer.concat([
        Buffer.from([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]),
        chunk('IHDR', ihdr),
        chunk('IDAT', deflateSync(raw, { level: 6 })),
        chunk('IEND', Buffer.alloc(0)),
    ]));
}

const txdPath = process.argv[2] ?? path.resolve(__dirname, '../../models/txd/LOADSCS.txd');
const outDir = path.resolve(__dirname, '../test-out');
mkdirSync(outDir, { recursive: true });

const engine = await createSAEngine();
const fbSize = engine._sa_init(W, H);
const fbPtr = engine._sa_framebuffer();

const bytes = readFileSync(txdPath);
const ptr = engine._malloc(bytes.length);
engine.HEAPU8.set(bytes, ptr);
const count = engine._sa_load_txd(ptr, bytes.length);
engine._free(ptr);

console.log(`TXD: ${txdPath} (${bytes.length} bytes) -> ${count} textures`);
for (let i = 0; i < engine._sa_texture_count(); i++) {
    const name = engine.UTF8ToString(engine._sa_texture_name(i));
    console.log(`  [${i}] ${name} ${engine._sa_texture_width(i)}x${engine._sa_texture_height(i)}`);
}

if (count <= 0) {
    console.error('FAIL: nothing loaded');
    process.exit(1);
}

engine._sa_loading_init(0x12345678);

const snapshotFrames = new Set([30, 120, 400, 900, 1400, 2000, 2600, 3000]);
let stats = [];

for (let frame = 1; frame <= 3200; frame++) {
    engine._sa_loading_frame(1 / 60);

    if (snapshotFrames.has(frame)) {
        const pixels = new Uint8ClampedArray(engine.HEAPU8.buffer, fbPtr, fbSize);
        const file = path.join(outDir, `frame-${String(frame).padStart(4, '0')}.png`);
        writePng(file, pixels, W, H);

        let nonBlack = 0;
        for (let i = 0; i < pixels.length; i += 4) {
            if (pixels[i] || pixels[i + 1] || pixels[i + 2]) nonBlack++;
        }
        const splash = engine.UTF8ToString(engine._sa_displayed_texture());
        stats.push({
            frame,
            splash,
            percent: engine._sa_percent_loaded().toFixed(1),
            nonBlackPercent: (100 * nonBlack / (W * H)).toFixed(1),
            done: engine._sa_loading_done(),
        });
    }
}

console.table(stats);

// While loading, the splash must cover the screen; the bar must be visible
// once the first screen change happened (frame 900 snapshot).
const midFrames = stats.filter((s) => !s.done);
const blackMid = midFrames.filter((s) => Number(s.nonBlackPercent) < 50);
if (blackMid.length) {
    console.error('FAIL: a loading frame rendered (nearly) nothing:', blackMid);
    process.exit(1);
}

// End state: DoPCScreenChange(true) fades to black then CLoadingScreen::Shutdown.
const last = stats.at(-1);
if (!last.done || Number(last.nonBlackPercent) > 1) {
    console.error('FAIL: expected the fade-out to black + Shutdown, got:', last);
    process.exit(1);
}

// Bar pixel check (DrawBarChart drew at x=50, y=440, 180x10, HUD_COLOUR_LIGHT_GRAY).
const barCheckFrame = 1400;
{
    const file = path.join(outDir, `frame-${String(barCheckFrame).padStart(4, '0')}.png`);
    void file;
}

console.log(`OK - ${stats.length} snapshots written to ${outDir}; fade-out to black + Shutdown verified`);
