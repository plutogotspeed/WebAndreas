// SA web port - frontend bootstrap.
//
// Two stages, both of which run inside the WASM module:
//   1. loading screen  (CLoadingScreen, from models/txd/LOADSCS.txd)
//   2. main menu       (CMenuManager + CFont + CTheText, from fronten1.txd,
//                       fonts.txd, fonts.dat and text/american.gxt)
//
// This file only fetches the player's own files and presents the 640x480 RGBA
// framebuffer once per frame.
import createSAEngine from './engine/sa-engine.js';

const SCREEN_WIDTH = 640;
const SCREEN_HEIGHT = 480;

const canvas = document.getElementById('screen');
const ctx = canvas.getContext('2d', { alpha: false, desynchronized: true });
const overlay = document.getElementById('overlay');
const overlayLine1 = document.getElementById('overlay-line-1');
const overlayLine2 = document.getElementById('overlay-line-2');
const errorBox = document.getElementById('boot-error');

let debugOverlay = false;
let mode = 'loading'; // 'loading' | 'menu'

function fail(message) {
    errorBox.hidden = false;
    errorBox.textContent = message;
    console.error(message);
}

function note(text) {
    let el = document.getElementById('done-note');
    if (!el) {
        el = document.createElement('div');
        el.id = 'done-note';
        document.getElementById('stage').appendChild(el);
    }
    el.hidden = false;
    el.textContent = text;
}

async function fetchGame(path) {
    const response = await fetch(`/game/${path}`);
    if (!response.ok) {
        throw new Error(`Could not read ${path} (HTTP ${response.status}). ` +
            `Run the dev server with SA_GAME_DIR set to your GTA: San Andreas folder.`);
    }
    return new Uint8Array(await response.arrayBuffer());
}

function passBytes(engine, bytes, fnName) {
    const ptr = engine._malloc(bytes.length);
    engine.HEAPU8.set(bytes, ptr);
    const result = engine[fnName](ptr, bytes.length);
    engine._free(ptr);
    return result;
}

async function boot() {
    const engine = await createSAEngine();
    const fbSize = engine._sa_init(SCREEN_WIDTH, SCREEN_HEIGHT);
    const fbPtr = engine._sa_framebuffer();

    const imageData = ctx.createImageData(SCREEN_WIDTH, SCREEN_HEIGHT);

    // ---- stage 1: loading screen -----------------------------------------
    const txdBytes = await fetchGame('models/txd/LOADSCS.txd');
    const loaded = passBytes(engine, txdBytes, '_sa_load_txd');
    if (loaded <= 0) {
        throw new Error('LOADSCS.txd produced no textures.');
    }
    console.log(`[port] models/txd/LOADSCS.txd: ${loaded} textures`);

    engine._sa_loading_init((Date.now() ^ (Math.random() * 0xffffffff)) >>> 0);

    let menuAssetsLoading = null;
    async function loadMenuAssets() {
        // CMenuManager::LoadAllTextures + CFont::Initialise + CText::Load
        const [fronten1, fronten2, frontenPc, fonts, gxt, fontsDat] = await Promise.all([
            fetchGame('models/fronten1.txd'),
            fetchGame('models/fronten2.txd'),
            fetchGame('models/fronten_pc.txd'),
            fetchGame('models/fonts.txd'),
            fetchGame('text/american.gxt'),
            fetchGame('data/fonts.dat'),
        ]);

        const sprites = passBytes(engine, fronten1, '_sa_load_frontend_txd');
        const artwork = passBytes(engine, fronten2, '_sa_load_frontend2_txd');
        const pcSprites = passBytes(engine, frontenPc, '_sa_load_frontend_pc_txd');
        const atlases = passBytes(engine, fonts, '_sa_load_fonts_txd');
        const keys = passBytes(engine, gxt, '_sa_load_gxt');
        const fontsOk = passBytes(engine, fontsDat, '_sa_init_fonts');
        console.log(`[port] frontend sprites: ${sprites}, menu artwork: ${artwork}, ` +
            `pc sprites: ${pcSprites}, font atlases: ${atlases}, ` +
            `gxt keys: ${keys}, fonts.dat: ${fontsOk ? 'ok' : 'failed'}`);

        if (!engine._sa_menu_init()) {
            throw new Error('Menu initialisation failed (font or GXT missing).');
        }
    }

    // ---- frame loop ------------------------------------------------------
    let last = performance.now();

    function frame(now) {
        const dt = Math.min((now - last) / 1000, 1 / 20); // clamp like a frame limiter would
        last = now;

        if (mode === 'loading') {
            engine._sa_loading_frame(dt);

            if (engine._sa_loading_done()) {
                if (!menuAssetsLoading) {
                    // The menu is not loaded yet; keep the black frame while the
                    // remaining frontend files come in (as the game's loose
                    // frontend load does).
                    menuAssetsLoading = loadMenuAssets()
                        .then(() => { mode = 'menu'; })
                        .catch((error) => fail(`Frontend failed to start:\n${error?.stack ?? error}`));
                }
            }
        } else {
            engine._sa_menu_frame();
        }

        const pixels = new Uint8ClampedArray(engine.HEAPU8.buffer, fbPtr, fbSize);
        imageData.data.set(pixels);
        ctx.putImageData(imageData, 0, 0);

        if (debugOverlay) {
            if (mode === 'loading') {
                overlayLine1.textContent = `loading: splash ${engine._sa_displayed_splash()}  ` +
                    `"${engine.UTF8ToString(engine._sa_displayed_texture())}"`;
                overlayLine2.textContent = `bar ${engine._sa_percent_loaded().toFixed(1)}%   ` +
                    `done ${engine._sa_loading_done() ? 'yes' : 'no'}`;
            } else {
                overlayLine1.textContent = `menu: screen ${engine._sa_menu_screen()}  ` +
                    `item ${engine._sa_menu_item()}  ` +
                    `"${engine.UTF8ToString(engine._sa_menu_selected_text())}"`;
                overlayLine2.textContent = `title "${engine.UTF8ToString(engine._sa_menu_title_text())}"`;
            }
        }

        requestAnimationFrame(frame);
    }

    // Pointer -> 640x480 screen space. CMenuManager keeps the cursor position
    // and shows the mouse sprite from fronten_pc.txd once it has moved.
    function toScreen(event) {
        const rect = canvas.getBoundingClientRect();
        return {
            x: (event.clientX - rect.left) / rect.width * SCREEN_WIDTH,
            y: (event.clientY - rect.top) / rect.height * SCREEN_HEIGHT,
        };
    }

    canvas.addEventListener('pointermove', (event) => {
        if (mode !== 'menu') return;
        const p = toScreen(event);
        engine._sa_menu_mouse(p.x, p.y);
    });

    canvas.addEventListener('pointerdown', (event) => {
        if (mode !== 'menu' || event.button !== 0) return;
        const p = toScreen(event);
        engine._sa_menu_mouse(p.x, p.y);
        const result = engine._sa_menu_click();
        if (result === 1) {
            note('Quit Game selected — the retail build calls RsEventHandler(rsQUITAPP) here.');
        } else if (result === 2) {
            note('That screen needs the save-game/world layer, which is not ported yet.');
        }
    });

    window.addEventListener('keydown', (event) => {
        if (event.key === 'F1') {
            debugOverlay = !debugOverlay;
            overlay.hidden = !debugOverlay;
            event.preventDefault();
            return;
        }
        if (mode !== 'menu') return;

        let key = -1;
        switch (event.key) {
        case 'ArrowUp':   key = 0; break;
        case 'ArrowDown': key = 1; break;
        case 'Enter':     key = 2; break;
        case 'Escape':    key = 3; break;
        case 'ArrowLeft': key = 4; break;
        case 'ArrowRight': key = 5; break;
        default: return;
        }
        event.preventDefault();

        const result = engine._sa_menu_key(key);
        if (result === 1) {
            note('Quit Game selected — the retail build calls RsEventHandler(rsQUITAPP) here.');
        } else if (result === 2) {
            note('That screen needs the save-game/world layer, which is not ported yet.');
        }
    });

    // Small read-only hook so the state can be inspected from the console
    // (and from tools/): window.__saPort().
    window.__saPort = () => ({
        mode,
        screen: engine._sa_menu_screen(),
        item: engine._sa_menu_item(),
        selected: engine.UTF8ToString(engine._sa_menu_selected_text()),
        title: engine.UTF8ToString(engine._sa_menu_title_text()),
        value: engine.UTF8ToString(engine._sa_menu_value_text()),
    });

    requestAnimationFrame(frame);
}

boot().catch((error) => fail(`SA web port failed to start:\n${error?.stack ?? error}`));
