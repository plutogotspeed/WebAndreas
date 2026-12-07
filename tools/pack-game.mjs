#!/usr/bin/env node
/*
 * Build a chunked, static WebAndreas site from a local GTA: San Andreas folder.
 *
 *   node tools/pack-game.mjs --game "D:\Games\GTA San Andreas" --out build/webandreas
 *
 * The output contains the game data and the wasm build. It is gitignored and must not be committed.
 */
import { spawn } from 'node:child_process';
import { existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const args = process.argv.slice(2);

let gameFolder = process.env.GAME_DIR || null;
let outFolder = path.join(root, 'build', 'webandreas');
let chunkSize = '1048576';

for (let i = 0; i < args.length; i++) {
    const arg = args[i];
    if (arg === '--game' && i + 1 < args.length) gameFolder = path.resolve(args[++i]);
    else if (arg === '--out' && i + 1 < args.length) outFolder = path.resolve(args[++i]);
    else if (arg === '--chunk' && i + 1 < args.length) chunkSize = args[++i];
    else if (!arg.startsWith('--') && !gameFolder) gameFolder = path.resolve(arg);
    else {
        console.error(`pack-game: unexpected argument: ${arg}`);
        process.exit(2);
    }
}

if (!gameFolder) {
    const local = path.join(root, 'game');
    if (existsSync(local)) gameFolder = local;
}
if (!gameFolder) {
    console.error('pack-game: no game folder. Pass --game or place the files in ./game.');
    process.exit(2);
}
if (!existsSync(path.join(gameFolder, 'data', 'gta.dat'))) {
    console.error(`pack-game: ${gameFolder} does not look like a GTA: San Andreas 1.0 folder (data/gta.dat missing).`);
    process.exit(2);
}
const build = path.join(root, 'build', 'web-browser');
if (!existsSync(path.join(build, 'gta_sa.wasm')) || !existsSync(path.join(build, 'gta_sa.js'))) {
    console.error(`pack-game: no browser build in ${build}. See docs/BUILDING.md.`);
    process.exit(2);
}

console.log(`pack-game: packing ${gameFolder}`);
console.log(`pack-game: output ${outFolder}`);
const child = spawn(process.execPath,
    [path.join(root, 'port', 'web', 'make-static.js'), gameFolder, outFolder, chunkSize],
    {stdio: 'inherit', cwd: root});
child.on('exit', (code) => process.exit(code ?? 1));
