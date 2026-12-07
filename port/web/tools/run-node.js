#!/usr/bin/env node
/*
 * The web port's node runner (docs/web-port.md, phase 1): gta_sa.wasm started on the game's folder as it sits on the
 * host. The build reads it directly (CMakeLists.txt's GTASA_WEB_NODERAWFS: Emscripten's NODERAWFS), so the folder is
 * an ordinary path and its IMG archives are read by offset exactly as the port means them to be. The browser needs the
 * same thing from OPFS or fetch ranges; this is the cheapest way to run the build before there is a page.
 *
 *   node port/web/tools/run-node.js <the game's folder> [--frames <n>] [-- <the game's arguments>]
 *
 * <the game's folder> is an installed 1.0 copy: the one with models/gta3.img and data/gta.dat. The game only reads it.
 * The user folder is the port's own on the host — $GTASA_USER_DIR, else $XDG_DATA_HOME/gtasa-pc, else
 * ~/.local/share/gtasa-pc (port/linux/platform/paths.cpp) — so a run's saves and settings stay there, as the Linux
 * port's do; the browser's will be IDBFS (phase 2).
 */
'use strict';

const path = require('path');
const fs = require('fs');

const here = __dirname;
// GTASA_WEB_MODULE: another build's module (build/web-asan for a sanitizer build), out of the box it's build/web
const modulePath = process.env.GTASA_WEB_MODULE || path.join(here, '..', '..', '..', 'build', 'web', 'gta_sa.js');

function usage(message)
{
    if (message)
        console.error('run-node: ' + message);
    console.error("usage: node port/web/tools/run-node.js <the game's folder> [--frames <n>] [-- <the game's arguments>]");
    process.exit(2);
}

const argv = process.argv.slice(2);
let hostFolder = null;
let frames = null;
let rest = [];
for (let i = 0; i < argv.length; i++)
{
    const arg = argv[i];
    if (arg === '--frames' && i + 1 < argv.length)
        frames = argv[++i];
    else if (arg === '--')
    {
        rest = argv.slice(i + 1);
        break;
    }
    else if (hostFolder === null && !arg.startsWith('--'))
        hostFolder = arg;
    else
        rest.push(arg);
}
if (!hostFolder)
    usage('no folder given');
// the folder itself is the port's to check, and its message says what's missing (paths.cpp's PortSelectDataDirectory)
if (!fs.existsSync(modulePath))
    usage(`${modulePath} isn't built: emcmake cmake -S port/web -B build/web -G Ninja, then cmake --build build/web`);

if (frames !== null)
    process.env.GTASA_HEADLESS_FRAMES = String(frames);

const createGTASA = require(modulePath);

console.error(`run-node: ${path.resolve(hostFolder)} is the data folder`);
createGTASA({
    arguments: ['--data', path.resolve(hostFolder)].concat(rest),
    print: (text) => console.log(text),
    printErr: (text) => console.error(text),
    onExit: (code) => process.exit(code),
}).catch((error) =>
{
    // a wasm trap is a JS RuntimeError, and -g's debug info names the wasm function in its stack
    console.error('run-node: ' + (error && error.message ? error.message : error));
    if (error && error.stack)
        console.error(error.stack);
    process.exit(1);
});
