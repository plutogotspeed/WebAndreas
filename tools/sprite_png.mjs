// Dump a frontend sprite (from fronten1.txd) decoded by the port to a PNG.
//   node tools/sprite_png.mjs <fronten1.txd> <sprite name> <out.png>
import { readFileSync, writeFileSync } from 'node:fs';
import zlib from 'node:zlib';
import createSAEngine from '../engine/sa-engine.js';

const [file, name, out] = process.argv.slice(2);

function png(data, w, h) {
    const raw = Buffer.alloc((w * 4 + 1) * h);
    for (let y = 0; y < h; y++) {
        raw[y * (w * 4 + 1)] = 0;
        data.copy(raw, y * (w * 4 + 1) + 1, y * w * 4, (y + 1) * w * 4);
    }
    const table = new Int32Array(256);
    for (let n = 0; n < 256; n++) {
        let c = n;
        for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
        table[n] = c;
    }
    const chunk = (type, body) => {
        const len = Buffer.alloc(4); len.writeUInt32BE(body.length);
        const tb = Buffer.concat([Buffer.from(type, 'latin1'), body]);
        let crc = -1;
        for (const b of tb) crc = table[(crc ^ b) & 0xFF] ^ (crc >>> 8);
        const cb = Buffer.alloc(4); cb.writeInt32BE((crc ^ -1) | 0);
        return Buffer.concat([len, tb, cb]);
    };
    const ihdr = Buffer.alloc(13);
    ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4);
    ihdr[8] = 8; ihdr[9] = 6;
    return Buffer.concat([
        Buffer.from([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]),
        chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0)),
    ]);
}

const engine = await createSAEngine();
engine._sa_init(640, 480);

const bytes = readFileSync(file);
const ptr = engine._malloc(bytes.length);
engine.HEAPU8.set(bytes, ptr);
const count = engine._sa_load_frontend_txd(ptr, bytes.length);
engine._free(ptr);
console.log(`${file}: ${count} sprites`);

const namePtr = engine._malloc(name.length + 1);
engine.HEAPU8.set(new TextEncoder().encode(name), namePtr);
engine.HEAPU8[namePtr + name.length] = 0;
const sizePtrs = engine._malloc(8);
const ok = engine._sa_frontend_texture_size(namePtr, sizePtrs, sizePtrs + 4);
if (!ok) { console.log(`"${name}" not found in frontend dictionary`); process.exit(1); }
const view = new DataView(engine.HEAPU8.buffer);
const w = view.getInt32(sizePtrs, true), h = view.getInt32(sizePtrs + 4, true);
const rgbaPtr = engine._sa_frontend_texture_rgba(namePtr);
const data = Buffer.from(new Uint8Array(engine.HEAPU8.buffer, rgbaPtr, w * h * 4));
writeFileSync(out, png(data, w, h));
console.log(`wrote ${out} (${w}x${h})`);

// Most opaque/visible pixel, to sanity-check the sprite has content.
let visible = 0;
for (let i = 3; i < data.length; i += 4) if (data[i] > 16) visible++;
console.log(`pixels with alpha: ${(visible / (w * h) * 100).toFixed(1)}%`);
