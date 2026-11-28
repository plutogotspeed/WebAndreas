// SA web port - frontend bootstrap.
//
// The port itself (loading screen state machine, splash selection, TXD parsing,
// DXT decode, bar drawing) runs inside the WASM module. This file only:
//   1. fetches the player's own models/txd/LOADSCS.txd,
//   2. hands the bytes to the module,
//   3. presents the module's 640x480 RGBA framebuffer once per frame.
import createSAEngine from './engine/sa-engine.js';

const SCREEN_WIDTH = 640;
const SCREEN_HEIGHT = 480;
const SPLASH_TXD_PATH = 'models/txd/LOADSCS.txd';

const canvas = document.getElementById('screen');
const ctx = canvas.getContext('2d', { alpha: false, desynchronized: true });
const overlay = document.getElementById('overlay');
const overlayLine1 = document.getElementById('overlay-line-1');
const overlayLine2 = document.getElementById('overlay-line-2');
const errorBox = document.getElementById('boot-error');

let debugOverlay = false;

function fail(message) {
    errorBox.hidden = false;
    errorBox.textContent = message;
    console.error(message);
}

async function boot() {
    const engine = await createSAEngine();
    const fbSize = engine._sa_init(SCREEN_WIDTH, SCREEN_HEIGHT);
    const fbPtr = engine._sa_framebuffer();

    const imageData = ctx.createImageData(SCREEN_WIDTH, SCREEN_HEIGHT);

    // Load the genuine dictionary the game uses for the frontend splashes
    // (CTxdStore::AddTxdSlot("loadsc0") -> "loadscs.txd").
    const response = await fetch(`/game/${SPLASH_TXD_PATH}`);
    if (!response.ok) {
        throw new Error(`Could not read ${SPLASH_TXD_PATH} (HTTP ${response.status}). ` +
            `Start the server from the game installation folder.`);
    }
    const txdBytes = new Uint8Array(await response.arrayBuffer());

    const txdPtr = engine._malloc(txdBytes.length);
    engine.HEAPU8.set(txdBytes, txdPtr);
    const loaded = engine._sa_load_txd(txdPtr, txdBytes.length);
    engine._free(txdPtr);

    if (loaded <= 0) {
        throw new Error(`TXD parse produced no textures (${SPLASH_TXD_PATH}).`);
    }

    const textureNames = [];
    for (let i = 0; i < engine._sa_texture_count(); i++) {
        const namePtr = engine._sa_texture_name(i);
        textureNames.push(`${engine.UTF8ToString(namePtr)} ${engine._sa_texture_width(i)}x${engine._sa_texture_height(i)}`);
    }
    console.log(`[port] ${SPLASH_TXD_PATH}: ${loaded} textures`, textureNames);

    engine._sa_loading_init((Date.now() ^ (Math.random() * 0xffffffff)) >>> 0);

    window.addEventListener('keydown', (event) => {
        if (event.key === 'F1') {
            debugOverlay = !debugOverlay;
            overlay.hidden = !debugOverlay;
            event.preventDefault();
        }
    });

    const doneNote = document.createElement('div');
    doneNote.id = 'done-note';
    doneNote.hidden = true;
    doneNote.textContent = 'Loading screen complete — the world stage is not ported yet (F1 shows loader state)';
    document.getElementById('stage').appendChild(doneNote);

    let last = performance.now();

    function frame(now) {
        const dt = Math.min((now - last) / 1000, 1 / 20); // clamp like a frame limiter would
        last = now;

        engine._sa_loading_frame(dt);

        // Present the framebuffer (RGBA8, 640x480).
        const pixels = new Uint8ClampedArray(engine.HEAPU8.buffer, fbPtr, fbSize);
        imageData.data.set(pixels);
        ctx.putImageData(imageData, 0, 0);

        if (engine._sa_loading_done()) {
            doneNote.hidden = false;
        }

        if (debugOverlay) {
            overlayLine1.textContent = `splash ${engine._sa_displayed_splash()}  ` +
                `"${engine.UTF8ToString(engine._sa_displayed_texture())}"`;
            overlayLine2.textContent = `bar ${engine._sa_percent_loaded().toFixed(1)}%   ` +
                `done ${engine._sa_loading_done() ? 'yes' : 'no'}   textures ${loaded}`;
        }

        requestAnimationFrame(frame);
    }

    requestAnimationFrame(frame);
}

boot().catch((error) => fail(`SA web port failed to start:\n${error?.stack ?? error}`));
