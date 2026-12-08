#!/usr/bin/env node
/*
 * WebAndreas local launcher.
 *
 *   node server.mjs
 *   node server.mjs --game "C:\Games\GTA San Andreas" --port 8080
 *   node server.mjs --static build/webandreas --port 8100
 *
 * Direct mode serves the game folder as-is (Range requests + a manifest). Static mode serves a chunked site produced by
 * tools/pack-game.mjs. Nothing is copied or uploaded by this script.
 */
import { spawn } from 'node:child_process';
import { existsSync, statSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);

let gameFolder = process.env.GAME_DIR || null;
let port = '8080';
let buildFolder = path.join(root, 'build', 'web-browser');
let staticFolder = null;
let requests = false;
let help = false;

for (let i = 0; i < args.length; i++) {
    const arg = args[i];
    if (arg === '--game' && i + 1 < args.length) gameFolder = path.resolve(args[++i]);
    else if (arg === '--port' && i + 1 < args.length) port = args[++i];
    else if (arg === '--build' && i + 1 < args.length) buildFolder = path.resolve(args[++i]);
    else if (arg === '--static' && i + 1 < args.length) staticFolder = path.resolve(args[++i]);
    else if (arg === '--requests') requests = true;
    else if (arg === '--help' || arg === '-h') help = true;
    else if (!arg.startsWith('--') && !gameFolder) gameFolder = path.resolve(arg);
    else {
        console.error(`server: unexpected argument: ${arg}`);
        help = true;
    }
}

function usage() {
    console.log(`WebAndreas launcher

Usage:
  node server.mjs [--game <folder>] [--port 8080]
  node server.mjs --static <site folder> [--port 8100]

Direct mode:
  --game <folder>   Original GTA: San Andreas folder. Defaults to ./game.
  --build <folder>  WebAssembly build. Defaults to ./build/web-browser.
  --port <n>        HTTP port. Defaults to 8080.
  --requests        Log each HTTP request.

Static mode:
  --static <folder> A chunked site made by tools/pack-game.mjs. The folder must contain static-server.js.

The browser needs COOP/COEP; both bundled servers send them.`);
}

if (help) {
    usage();
    process.exit(help ? 2 : 0);
}

if (staticFolder) {
    const server = path.join(staticFolder, 'static-server.js');
    if (!existsSync(server)) {
        console.error(`server: ${server} not found. Build the packet site with:`);
        console.error('  node tools/pack-game.mjs --game "<game folder>" --out build/webandreas');
        process.exit(2);
    }
    const child = spawn(process.execPath, [server, '--port', port], {stdio: 'inherit', cwd: staticFolder});
    child.on('exit', (code) => process.exit(code ?? 1));
} else {
    if (!gameFolder) {
        const local = path.join(root, 'game');
        if (existsSync(local) && statSync(local).isDirectory()) gameFolder = local;
    }
    if (!gameFolder || !existsSync(gameFolder) || !statSync(gameFolder).isDirectory()) {
        console.error('server: no game folder. Put the original GTA: San Andreas files in ./game, or pass --game.');
        console.error('        The repository does not include game assets.');
        usage();
        process.exit(2);
    }

    const wasm = path.join(buildFolder, 'gta_sa.wasm');
    const module = path.join(buildFolder, 'gta_sa.js');
    if (!existsSync(wasm) || !existsSync(module)) {
        console.error(`server: no browser build in ${buildFolder}`);
        console.error('        Build it first: docs/BUILDING.md');
        process.exit(2);
    }

    const serverArgs = [
        path.join(root, 'port', 'web', 'server.js'),
        gameFolder,
        '--port', port,
        '--build', buildFolder,
    ];
    if (requests) serverArgs.push('--requests');
    const child = spawn(process.execPath, serverArgs, {stdio: 'inherit'});
    child.on('exit', (code) => process.exit(code ?? 1));
}
