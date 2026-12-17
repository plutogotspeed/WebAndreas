#!/usr/bin/env node
'use strict';

/*
 * Turns a GTA: San Andreas 1.0 folder into a static, chunk-streaming web site.
 *
 *   node port/web/make-static.js <game folder> <site folder> [chunk bytes]
 *
 * The game's files are concatenated in path order into one archive and split
 * into fixed-size chunk files.  manifest.json maps each game path to
 * [path, archiveOffset, size].  The wasm is appended as the virtual file
 * __gta_sa.wasm__, so every static file is at most one chunk (plus the page
 * and its small scripts).  The site has no server-side code and no Range
 * requirement: any static host that sends COOP/COEP can serve it.
 */

const fs = require('fs');
const path = require('path');

const args = process.argv.slice(2);
if (args.length < 2) {
    console.error('usage: node port/web/make-static.js "<game folder>" "<site folder>" [chunk bytes]');
    process.exit(1);
}

const gameFolder = path.resolve(args[0]);
const siteFolder = path.resolve(args[1]);
const chunkSize = Math.max(64 * 1024, Number(args[2] || 1024 * 1024));
const here = __dirname;
const wwwFolder = path.join(here, 'www');
const buildFolder = path.resolve(here, '..', '..', 'build', 'web-browser');
const wasmPath = path.join(buildFolder, 'gta_sa.wasm');
const modulePath = path.join(buildFolder, 'gta_sa.js');

if (!fs.existsSync(path.join(gameFolder, 'data', 'gta.dat'))) {
    console.error(`not a GTA 1.0 folder (no data/gta.dat): ${gameFolder}`);
    process.exit(1);
}
if (!fs.existsSync(wasmPath) || !fs.existsSync(modulePath)) {
    console.error(`build not found: ${buildFolder}`);
    process.exit(1);
}

function walk(dir, rel, out)
{
    for (const entry of fs.readdirSync(dir, {withFileTypes: true})) {
        const r = rel ? rel + '/' + entry.name : entry.name;
        if (entry.isDirectory()) {
            if (entry.name === '.git' || entry.name === '__MACOSX')
                continue;
            walk(path.join(dir, entry.name), r, out);
        } else if (entry.isFile()) {
            if (entry.name === 'Thumbs.db' || entry.name === 'desktop.ini' || entry.name === '.DS_Store')
                continue;
            out.push(r);
        }
    }
}

const files = [];
walk(gameFolder, '', files);
files.sort((a, b) => a.toLowerCase().localeCompare(b.toLowerCase()));
console.log(`make-static: ${files.length} game files from ${gameFolder}`);

fs.rmSync(siteFolder, {recursive: true, force: true});
fs.mkdirSync(siteFolder, {recursive: true});
const chunksFolder = path.join(siteFolder, 'chunks');
fs.mkdirSync(chunksFolder, {recursive: true});

let chunk = Buffer.alloc(chunkSize);
let chunkUsed = 0;
let chunkIndex = 0;
let archiveOffset = 0;

function chunkName(index)
{
    return String(index).padStart(6, '0') + '.bin';
}

function flushChunk()
{
    if (chunkUsed === 0)
        return;
    fs.writeFileSync(path.join(chunksFolder, chunkName(chunkIndex)), chunk.subarray(0, chunkUsed));
    chunkIndex++;
    chunkUsed = 0;
    if (chunkIndex % 500 === 0)
        console.log(`make-static: ${chunkIndex} chunks, ${(archiveOffset / (1024 * 1024)).toFixed(0)} MB archived`);
}

function appendBytes(bytes)
{
    let offset = 0;
    while (offset < bytes.length) {
        const take = Math.min(chunkSize - chunkUsed, bytes.length - offset);
        bytes.copy(chunk, chunkUsed, offset, offset + take);
        chunkUsed += take;
        archiveOffset += take;
        offset += take;
        if (chunkUsed === chunkSize)
            flushChunk();
    }
}

function appendFile(full, relative)
{
    const stat = fs.statSync(full);
    const offset = archiveOffset;
    const fd = fs.openSync(full, 'r');
    const buffer = Buffer.allocUnsafe(4 * 1024 * 1024);
    try {
        for (;;) {
            const read = fs.readSync(fd, buffer, 0, buffer.length, null);
            if (read <= 0)
                break;
            appendBytes(buffer.subarray(0, read));
        }
    } finally {
        fs.closeSync(fd);
    }
    return [relative, offset, stat.size];
}

const manifest = [];
for (let i = 0; i < files.length; i++) {
    manifest.push(appendFile(path.join(gameFolder, files[i]), files[i]));
    if ((i + 1) % 2000 === 0)
        console.log(`make-static: ${i + 1}/${files.length} files, ${(archiveOffset / (1024 * 1024)).toFixed(0)} MB`);
}

// the wasm is the last entry: its bytes are read through the same chunk cache before the module starts
manifest.push(appendFile(wasmPath, '__gta_sa.wasm__'));
flushChunk();

const manifestPath = path.join(siteFolder, 'manifest.json');
fs.writeFileSync(manifestPath, JSON.stringify({chunkSize: chunkSize, files: manifest}));
console.log(`make-static: ${manifest.length} manifest entries, ${chunkIndex} chunks, ` +
            `${(archiveOffset / (1024 * 1024 * 1024)).toFixed(2)} GB`);

// ---- the page and its scripts ----

function copyFile(from, to)
{
    fs.mkdirSync(path.dirname(to), {recursive: true});
    fs.copyFileSync(from, to);
}

let index = fs.readFileSync(path.join(wwwFolder, 'index.html'), 'utf8');
index = index.replace("new Worker('boot.js?build='", "new Worker('boot-static.js?build='");
if (!index.includes("new Worker('boot-static.js?build='")) {
    console.error('make-static: could not redirect index.html to boot-static.js');
    process.exit(1);
}
index = index.replace('<!-- webandreas-static-loading -->', '<script src="loading.js"></script>');
if (!index.includes('<script src="loading.js"></script>')) {
    console.error('make-static: could not inject loading.js into index.html');
    process.exit(1);
}
const buildMatch = index.match(/const build = '([^']+)'/);
const baseBuild = buildMatch ? buildMatch[1] : 'unknown';
// Cache-bust every deployment: the chunk URLs carry this version. Reusing the same version across rebuilds made
// browsers/CDNs keep an old chunk (for example a short __gta_sa.wasm__ chunk) after its contents changed.
const build = `${baseBuild}-${Date.now().toString(36)}`;
index = index.replace(/const build = '[^']+'/, `const build = '${build}'`);
const chunkMB = chunkSize / (1024 * 1024);
const chunkLabel = chunkMB >= 1 ? `${chunkMB.toFixed(0)} MB` : `${Math.round(chunkSize / 1024)} KB`;
fs.writeFileSync(path.join(siteFolder, 'index.html'), index);
copyFile(path.join(wwwFolder, 'boot-static.js'), path.join(siteFolder, 'boot-static.js'));
copyFile(path.join(wwwFolder, 'chunkfs.js'), path.join(siteFolder, 'chunkfs.js'));
copyFile(path.join(wwwFolder, 'audio-worklet.js'), path.join(siteFolder, 'audio-worklet.js'));
copyFile(path.join(wwwFolder, 'webandreas.png'), path.join(siteFolder, 'webandreas.png'));
copyFile(path.join(wwwFolder, 'pricedown.ttf'), path.join(siteFolder, 'pricedown.ttf'));
copyFile(path.join(wwwFolder, 'pricedown-license.txt'), path.join(siteFolder, 'pricedown-license.txt'));
copyFile(path.join(wwwFolder, 'logo.webm'), path.join(siteFolder, 'logo.webm'));
copyFile(path.join(wwwFolder, 'gps.lua'), path.join(siteFolder, 'gps.lua'));
copyFile(path.join(wwwFolder, 'widescreen.lua'), path.join(siteFolder, 'widescreen.lua'));
copyFile(path.join(wwwFolder, 'memory_bridge.lua'), path.join(siteFolder, 'memory_bridge.lua'));
copyFile(path.join(wwwFolder, 'streamer.lua'), path.join(siteFolder, 'streamer.lua'));
copyFile(path.join(wwwFolder, 'vibrant_visuals.lua'), path.join(siteFolder, 'vibrant_visuals.lua'));
copyFile(path.join(wwwFolder, 'lua-api.html'), path.join(siteFolder, 'lua-api.html'));
copyFile(path.join(wwwFolder, 'lua-api.js'), path.join(siteFolder, 'lua-api.js'));
// Launcher background art is optional and intentionally not part of the source repository (it is game art). If the
// www/launcher/ folder exists, copy it into the site; the launcher falls back to its CSS skyline when it does not.
const launcherArt = path.join(wwwFolder, 'launcher');
if (fs.existsSync(launcherArt))
    fs.cpSync(launcherArt, path.join(siteFolder, 'launcher'), {recursive: true});
copyFile(modulePath, path.join(siteFolder, 'gta_sa.js'));
copyFile(path.join(here, 'static-server.js'), path.join(siteFolder, 'serve.js'));
copyFile(path.join(here, '..', '..', 'LICENSE'), path.join(siteFolder, 'LICENSE'));

const loading = fs.readFileSync(path.join(wwwFolder, 'loading.js'), 'utf8').replace(/__BUILD__/g, build);
fs.writeFileSync(path.join(siteFolder, 'loading.js'), loading);
const sw = fs.readFileSync(path.join(wwwFolder, 'sw.js'), 'utf8').replace(/__BUILD__/g, build);
fs.writeFileSync(path.join(siteFolder, 'sw.js'), sw);

fs.writeFileSync(path.join(siteFolder, 'VERSION.txt'),
    `webandreas - GTA: San Andreas static web build\nSite: webandreas\nBuild: ${build}\nChunks: ${chunkIndex} x ${chunkSize} bytes\n` +
    `Loader: engine and splash textures preloaded; game data streams and caches\n` +
    `Font: Pricedown by Ray Larabie (freeware)\n` +
    `Generated: ${new Date().toISOString()}\n`);

fs.writeFileSync(path.join(siteFolder, '_headers'), `/*
  Cross-Origin-Opener-Policy: same-origin
  Cross-Origin-Embedder-Policy: require-corp
  Cross-Origin-Resource-Policy: same-origin
/
  Cache-Control: no-cache
/index.html
  Cache-Control: no-cache
/manifest.json
  Cache-Control: no-cache
/sw.js
  Cache-Control: no-cache
/loading.js
  Cache-Control: no-cache
/boot-static.js
  Cache-Control: no-cache
/chunkfs.js
  Cache-Control: no-cache
/audio-worklet.js
  Cache-Control: no-cache
/pricedown.ttf
  Cache-Control: no-cache
/webandreas.png
  Cache-Control: no-cache
/chunks/*
  Cache-Control: public, max-age=31536000, immutable
  Content-Type: text/plain
/gta_sa.js
  Cache-Control: public, max-age=31536000, immutable
`);

fs.writeFileSync(path.join(siteFolder, 'README.txt'), `webandreas - GTA: San Andreas static web build (${build})
====================================================

This folder is a complete static web site.  It needs no Node server: the game
data is one archive split into ${chunkIndex} chunk files.  The loading screen
preloads the engine, the startup data files and the first 16 MB of the main
IMG archives; the rest streams on demand and a service worker caches every
chunk it fetches.  Later loads reuse that cache.  Add ?preload=all to download
the full ~${(chunkIndex * chunkSize / (1024 * 1024 * 1024)).toFixed(1)} GB first for offline play.

The loading screen uses Pricedown by Ray Larabie (freeware; see
pricedown-license.txt).

Host requirements
-----------------
The site must be served over HTTP(S) with these response headers:

  Cross-Origin-Opener-Policy: same-origin
  Cross-Origin-Embedder-Policy: require-corp

They enable SharedArrayBuffer, which the wasm threads, input and audio need.
Without them the page shows a "not cross-origin isolated" error.
The host also needs about 4.7 GB of storage and must allow about
${chunkIndex + 17} files.  Range requests are NOT needed.

Cloudflare Pages (recommended, free)
------------------------------------
The included _headers file sets the two headers, long caches for chunks, and a
text/plain Content-Type on chunks so Cloudflare Brotli-compresses the transfer.
The chunk layout is unchanged from the previous build, so existing cached
chunks are reused.  If you ever change the chunk size or archive layout,
purge the chunk cache before deploying.  The site has ${chunkIndex + 17}
files, all at most ${chunkLabel}, which fits Pages' 20,000-file and
25 MiB-per-file limits.  Deploy the folder with:

  npx wrangler pages deploy . --project-name webandreas

The dashboard's drag-and-drop upload is limited to 1,000 files, so use
Wrangler for this site.  Cloudflare must accept the ~4.7 GB deployment.

Netlify
-------
Drag this folder into Netlify, or run:

  npx netlify deploy --prod --dir .

The _headers file is read by Netlify too.  Netlify's free bandwidth is 100 GB
a month; one full game load can be several GB, so watch the quota.

Cloudflare R2 + a custom domain
-------------------------------
Upload this folder to an R2 bucket with rclone, attach a custom domain, and add
a Transform Rule for the two COOP/COEP headers (R2 does not read _headers).
R2's free tier has 10 GB of storage and free egress.

Nginx / Apache
--------------
Serve this folder and add the two headers, e.g. Nginx:

  add_header Cross-Origin-Opener-Policy same-origin always;
  add_header Cross-Origin-Embedder-Policy require-corp always;
  types { application/octet-stream bin; text/javascript js; application/json json; }

Do NOT open index.html as a file:// URL: browsers cannot send the headers and
cannot use SharedArrayBuffer there.

Local test
----------
  node serve.js
  open http://127.0.0.1:8100/

URL options
-----------
  /                     normal start: main menu
  /?play=1              skip the menu and start a new game
  /?skipcutscenes=1     skip cutscene playback
  /?ui=1                diagnostic page
  /?res=1280x720        render size (default 1280x720; 640x480/800x600 are faster)
  /?preload=core        default: engine + startup data, then stream the rest
  /?preload=all         download the full game data before starting (offline)
  /?touch=1             show the touch stick and buttons (on by default on a touch screen)
  /?touch=0             hide them on a touch screen

Controls
--------
  Main menu: mouse, or arrow keys and Enter.
  Gameplay: W A S D, mouse to look, mouse buttons, wheel to change weapons,
  Shift to sprint.  The mouse is captured automatically in gameplay; Esc
  releases it.  Sound starts with the first click or key press.
  Gamepad: left stick moves, right stick looks, A/B/X/Y = Enter/Escape/Space/C,
  LB/RB = sprint/horn, LT/RT = aim/fire, D-pad = menu arrows.
  Touch: the left stick moves; drag the canvas to look; the buttons are
  jump, action, sprint and fire.

Saves and capture
-----------------
  Saves, settings, Gallery photos and replay.rep are kept in the browser's
  IndexedDB under the site's origin.  They survive a reload or a restart of
  the game worker; clearing site data removes them.
  The buttons at the top left save a PNG screenshot or record a WebM replay;
  both use the presented canvas, not the game's internal Gallery (which also
  works through the camera and the Photo menu).

The game data is from a GTA: San Andreas 1.0 installation.  GTA: San Andreas is
copyrighted; host this only for people who own the game, and keep the URL
private/unlisted.  The port's source is GPLv3 (see LICENSE).
`);

fs.writeFileSync(path.join(siteFolder, 'Deploy to Cloudflare Pages.cmd'), `@echo off
setlocal
cd /d "%~dp0"

echo.
echo  webandreas - GTA: San Andreas static web build
echo  Deploy to Cloudflare Pages
echo  ---------------------------------
echo  This uploads the current static site (about 4.7 GB, ${chunkIndex + 17} files).
echo  Use a stable connection; the first deploy can take a while.
echo  A free Cloudflare account is enough.
echo.

call npx.cmd wrangler login
if errorlevel 1 goto failed

call npx.cmd wrangler pages deploy . --project-name webandreas --branch production
if errorlevel 1 goto failed

echo.
echo  Deployed. Open the URL Wrangler printed above
echo  (usually https://webandreas.pages.dev).
echo.
pause
exit /b 0

:failed
echo.
echo  Deploy failed. Read the message above.
echo  If the project name is taken, edit --project-name in this file.
echo.
pause
exit /b 1
`);

console.log(`make-static: done: ${siteFolder}`);
console.log(`make-static: ${chunkIndex} chunk files + page; open with: node serve.js (in the site folder)`);
