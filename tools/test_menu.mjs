// Headless check of the ported frontend: GXT text, CFont metrics, menu state.
//
//   node tools/test_menu.mjs [gameDir]
//
// Writes PNGs to test-out/ so the layout can be inspected without a browser.
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import createSAEngine from '../engine/sa-engine.js';

const gameDir = process.argv[2] ?? path.resolve(import.meta.dirname, '..', '..');
const W = 640, H = 480;

function png(data, w, h) {
    const raw = Buffer.alloc((w * 4 + 1) * h);
    for (let y = 0; y < h; y++) {
        raw[y * (w * 4 + 1)] = 0;
        data.copy(raw, y * (w * 4 + 1) + 1, y * w * 4, (y + 1) * w * 4);
    }
    const chunk = (type, body) => {
        const len = Buffer.alloc(4); len.writeUInt32BE(body.length);
        const tb = Buffer.concat([Buffer.from(type, 'latin1'), body]);
        const crcTable = png.crcTable ??= (() => {
            const t = new Int32Array(256);
            for (let n = 0; n < 256; n++) {
                let c = n;
                for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
                t[n] = c;
            }
            return t;
        })();
        let crc = -1;
        for (const b of tb) crc = crcTable[(crc ^ b) & 0xFF] ^ (crc >>> 8);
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
const fbSize = engine._sa_init(W, H);
const fbPtr = engine._sa_framebuffer();

function load(rel, fn) {
    const bytes = readFileSync(path.join(gameDir, rel));
    const ptr = engine._malloc(bytes.length);
    engine.HEAPU8.set(bytes, ptr);
    const out = engine[fn](ptr, bytes.length);
    engine._free(ptr);
    return out;
}

const loadscs = load('models/txd/LOADSCS.txd', '_sa_load_txd');
const fronten1 = load('models/fronten1.txd', '_sa_load_frontend_txd');
const fronten2 = load('models/fronten2.txd', '_sa_load_frontend2_txd');
const frontenPc = load('models/fronten_pc.txd', '_sa_load_frontend_pc_txd');
const fonts = load('models/fonts.txd', '_sa_load_fonts_txd');
const keys = load('text/american.gxt', '_sa_load_gxt');
const fontsDat = load('data/fonts.dat', '_sa_init_fonts');
const menuOk = engine._sa_menu_init();

console.log(`LOADSCS.txd ${loadscs} textures, fronten1.txd ${fronten1} sprites, ` +
    `fronten2.txd ${fronten2} artwork, fronten_pc.txd ${frontenPc} sprites, ` +
    `fonts.txd ${fonts} atlases, GXT ${keys} keys, fonts.dat ${fontsDat ? 'ok' : 'FAILED'}`);

const gxt = (k) => {
    const bytes = new TextEncoder().encode(k);
    const ptr = engine._malloc(bytes.length + 1);
    engine.HEAPU8.set(bytes, ptr);
    engine.HEAPU8[ptr + bytes.length] = 0;
    const out = engine.UTF8ToString(engine._sa_gxt_get(ptr));
    engine._free(ptr);
    return out;
};
const checks = [
    ['FEM_MM', 'Main Menu'], ['FEP_STG', 'Start Game'], ['FEP_OPT', 'Options'],
    ['FEP_QUI', 'Quit Game'], ['FET_QG', 'Quit Game'], ['FEM_YES', 'Yes'], ['FEM_NO', 'No'],
];
let gxtOk = true;
for (const [key, want] of checks) {
    const got = gxt(key);
    if (got !== want) { console.log(`  GXT ${key}: expected "${want}", got "${got}"`); gxtOk = false; }
}
console.log(`menu init: ${menuOk ? 'ok' : 'FAILED'}, GXT lookups: ${gxtOk ? 'ok' : 'mismatch'}`);

mkdirSync(path.join(import.meta.dirname, '..', 'test-out'), { recursive: true });
const outDir = path.join(import.meta.dirname, '..', 'test-out');

// Artwork rect per sprite, exactly as CMenuManager::GetBackgroundRect gives it:
// back8 is the right half at 200px tall, back5 is centred (audio), the rest sit
// in the top-right 256x256 box.
const ARTWORK_RECT = { back8: [320, 0, 640, 200], back5: [192, 0, 448, 256] };
const DEFAULT_ARTWORK_RECT = [384, 0, 640, 256];

function snapshot(name, artworkName = 'back3') {
    engine._sa_menu_frame();
    const data = Buffer.from(new Uint8Array(engine.HEAPU8.buffer, fbPtr, fbSize));
    writeFileSync(path.join(outDir, name), png(data, W, H));
    let nonBlack = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] || data[i + 1] || data[i + 2]) nonBlack++;

    const [x0, y0, x1, y1] = ARTWORK_RECT[artworkName] ?? DEFAULT_ARTWORK_RECT;
    let artPixels = 0;
    for (let y = y0; y < y1; y++) {
        for (let x = x0; x < x1; x++) {
            const i = (y * W + x) * 4;
            if (data[i] || data[i + 1] || data[i + 2]) artPixels++;
        }
    }
    return { pct: (nonBlack / (W * H) * 100).toFixed(2),
             art: (artPixels / ((x1 - x0) * (y1 - y0)) * 100).toFixed(1) };
}

const state = () => `${engine._sa_menu_screen()}/${engine._sa_menu_item()} ` +
    `"${engine.UTF8ToString(engine._sa_menu_selected_text())}"`;

console.log(`start: ${state()}`);
const mainPixels = snapshot('menu-main.png', 'back8');
console.log(`menu-main.png  non-black ${mainPixels.pct}%  artwork box ${mainPixels.art}% filled`);

engine._sa_menu_key(1);
console.log(`after Down: ${state()}`);
engine._sa_menu_key(2);              // Options
console.log(`after Enter: ${state()}  title "${engine.UTF8ToString(engine._sa_menu_title_text())}"`);
snapshot('menu-options.png');

engine._sa_menu_key(3);              // back to main
console.log(`after Back: ${state()}`);
engine._sa_menu_key(1);
engine._sa_menu_key(1);
console.log(`main menu, Quit Game selected: ${state()}`);
engine._sa_menu_key(2);              // -> quit ask
console.log(`quit ask entry: ${state()}`);
engine._sa_menu_frame();
engine._sa_menu_frame();
console.log(`quit ask: ${state()}  title "${engine.UTF8ToString(engine._sa_menu_title_text())}"`);
const quitPixels = snapshot('menu-quit.png');
console.log(`menu-quit.png  non-black ${quitPixels.pct}%  artwork box ${quitPixels.art}% filled`);

// --- every remaining screen: reach it, render it, dump the right column ---
const value = () => engine.UTF8ToString(engine._sa_menu_value_text());
const numLines = (data, x0, x1, y0, y1) => {
    let lines = 0, inLine = false;
    for (let y = y0; y < y1; y++) {
        let ink = false;
        for (let x = x0; x < x1; x++) {
            const i = (y * W + x) * 4;
            if (data[i] || data[i + 1] || data[i + 2]) { ink = true; break; }
        }
        if (ink && !inLine) lines++;
        inLine = ink;
    }
    return lines;
};
engine._sa_menu_frame();
const quitShot = Buffer.from(new Uint8Array(engine.HEAPU8.buffer, fbPtr, fbSize));
console.log(`quit description lines: ${numLines(quitShot, 55, 600, 90, 170)}`);

const visited = [];
function enter(screenId, name, keys) {
    for (const k of keys) engine._sa_menu_key(k);
    engine._sa_menu_frame();
    const got = engine._sa_menu_screen();
    visited.push({ name, ok: got === screenId });
    snapshot(`menu-${name}.png`);
    console.log(`${name.padEnd(12)} screen ${got} (want ${screenId})  title "${engine.UTF8ToString(engine._sa_menu_title_text())}"  value "${value()}"`);
}

function select(i) {
    for (let guard = 0; guard < 16 && engine._sa_menu_item() !== i; guard++) {
        engine._sa_menu_key(engine._sa_menu_item() < i ? 1 : 0);
    }
    return engine._sa_menu_item() === i;
}
function open(i) { if (!select(i)) console.log(`  could not select row ${i}`); engine._sa_menu_key(2); }

engine._sa_menu_key(3);                 // quit ask -> main menu
open(0);                                // Start Game
enter(1, 'start-game', []);
engine._sa_menu_key(3);                 // back to main
open(1);                                // Options
enter(33, 'options-root', []);
open(0);
enter(36, 'controller', []);
open(2);                                // Controller/Mouse row
enter(39, 'mouse', []);
engine._sa_menu_key(3);                 // -> controller
engine._sa_menu_key(3);                 // -> options
open(1);
enter(3, 'audio', []);
select(2);                              // bass boost
engine._sa_menu_key(5);                 // left/right flips it
console.log(`audio bass after Right: "${value()}"`);
select(0);                              // music volume
engine._sa_menu_key(5);                 // slider step
snapshot('menu-audio-slider.png');
select(5);                              // radio station
console.log(`radio station: "${value()}"`);
engine._sa_menu_key(5);
const stationB = value();
engine._sa_menu_key(5);
console.log(`radio station after two Rights: "${stationB}" -> "${value()}"`);
snapshot('menu-audio-station.png', 'back5');
engine._sa_menu_key(3);                 // -> options
open(2);
enter(4, 'display', []);
select(2);                              // radar mode
engine._sa_menu_key(5);
console.log(`display radar after Right: "${value()}"`);
open(6);                                // Display Advanced
enter(27, 'display-adv', []);
select(2);
engine._sa_menu_key(5);
console.log(`advanced widescreen after Right: "${value()}"`);
engine._sa_menu_key(3);                 // -> display
engine._sa_menu_key(3);                 // -> options
open(3);
enter(28, 'language', []);

const screensOk = visited.every(v => v.ok);

// The artwork is a dark image (roughly half its pixels are near-black hill), so
// assert that a substantial part of the box is filled rather than all of it.
let ok = menuOk && gxtOk && screensOk && Number(mainPixels.pct) > 8 && Number(quitPixels.pct) > 8 &&
    Number(mainPixels.art) > 30 && Number(quitPixels.art) > 30;
if (ok) {
    console.log('OK - frontend renders, GXT strings match, navigation works');
} else {
    console.log('FAIL');
    process.exitCode = 1;
}
