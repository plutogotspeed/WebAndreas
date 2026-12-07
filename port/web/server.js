#!/usr/bin/env node
/*
 * The browser build's server (docs/web-port.md, phase 2):
 *
 *   node port/web/server.js "<the game's folder>" [--port 8080] [--build build/web-browser]
 *
 * It serves the page (port/web/www), the module (the build folder's gta_sa.js and gta_sa.wasm), the folder's manifest
 * (what www/httpfs.js mounts), and the folder's files themselves as Range requests — the build reads the game's data
 * straight from here, so nothing of the 12 GB is copied anywhere.
 *
 * It sends COOP and COEP on everything, which is not optional: without them the page is not cross-origin isolated, the
 * page has no SharedArrayBuffer, and the build's pthreads cannot start.
 *
 * A server of one's own (nginx, a CDN) has to do the same three things: those two headers, Range on the data folder,
 * and a /manifest of its names and sizes.
 */
'use strict';

const http = require('http');
const fs = require('fs');
const path = require('path');

let gameFolder = null;
let port = 8080;
let buildFolder = path.join(__dirname, '..', '..', 'build', 'web-browser');
let logRequests = false;   // --requests: print each request, to see what the page and its workers fetch

const args = process.argv.slice(2);
function usage(message)
{
    if (message)
        console.error('server: ' + message);
    console.error('usage: node port/web/server.js "<the game\'s folder>" [--port <n>] [--build <folder>] [--requests]');
    process.exit(2);
}
for (let i = 0; i < args.length; i++) {
    if (args[i] === '--port' && i + 1 < args.length)
        port = Number(args[++i]);
    else if (args[i] === '--build' && i + 1 < args.length)
        buildFolder = path.resolve(args[++i]);
    else if (args[i] === '--requests')
        logRequests = true;
    else if (gameFolder === null && !args[i].startsWith('--'))
        gameFolder = path.resolve(args[i]);
    else
        usage('unexpected argument: ' + args[i]);
}
if (!gameFolder)
    usage('no game folder given');
if (!fs.existsSync(gameFolder) || !fs.statSync(gameFolder).isDirectory())
    usage(`${gameFolder} isn't a folder`);
if (!fs.existsSync(path.join(buildFolder, 'gta_sa.wasm')))
    usage(`${buildFolder} has no gta_sa.wasm: build the browser variant first (see docs/web-port.md)`);

// ---- the folder's manifest: every file's path (as on disk) and size, and the lowercase index /game serves by ----

const files = [];
const byPath = new Map();
let bytes = 0;

function walk(folder, prefix)
{
    for (const entry of fs.readdirSync(folder, { withFileTypes: true })) {
        const real = path.join(folder, entry.name);
        const relative = prefix ? prefix + '/' + entry.name : entry.name;
        if (entry.isDirectory())
            walk(real, relative);
        else if (entry.isFile()) {
            const size = fs.statSync(real).size;
            files.push([relative, size]);
            byPath.set(relative.toLowerCase(), { real, size });
            bytes += size;
        }
    }
}

console.log(`server: walking ${gameFolder}`);
walk(gameFolder, '');
console.log(`server: ${files.length} files, ${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`);
const manifest = JSON.stringify({ files });

const types = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.wasm': 'application/wasm' };

const isolation = {
    'Cross-Origin-Opener-Policy': 'same-origin',
    'Cross-Origin-Embedder-Policy': 'require-corp',
    'Cache-Control': 'no-store',
};

let ranges = 0;

// A read stream whose client goes away (the browser cancels a range, reloads, or closes a worker) has to be
// destroyed with the response: otherwise its file handle stays open until the stream is reached again, and a long
// session ran the server out of handles (EMFILE after ~112k ranges).
function pipeFile(file, options, response)
{
    const stream = fs.createReadStream(file, options);
    const destroy = () => stream.destroy();
    response.on('close', destroy);
    stream.on('close', () => response.removeListener('close', destroy));
    stream.on('error', () => {
        if (!response.headersSent)
            fail(response, 500, 'read failed');
        else
            response.destroy();
    });
    stream.pipe(response);
}

function sendFile(request, response, file, size)
{
    const range = request.headers.range;
    if (range) {
        const match = /^bytes=(\d*)-(\d*)$/.exec(range.trim());
        if (!match)
            return fail(response, 400, 'bad Range: ' + range);
        let start = match[1] === '' ? null : Number(match[1]);
        let end = match[2] === '' ? null : Number(match[2]);
        if (start === null) {              // a suffix: the last n bytes
            start = Math.max(0, size - (end === null ? 0 : end));
            end = size - 1;
        } else if (end === null) {
            end = size - 1;
        }
        if (start >= size || start > end)
            return fail(response, 416, 'out of range');
        end = Math.min(end, size - 1);
        ranges++;
        if (ranges % 2000 === 0)
            console.log(`server: ${ranges} ranges served`);
        response.writeHead(206, Object.assign({
            'Content-Type': 'application/octet-stream',
            'Content-Range': `bytes ${start}-${end}/${size}`,
            'Content-Length': end - start + 1,
            'Accept-Ranges': 'bytes',
        }, isolation));
        pipeFile(file, { start, end }, response);
        return;
    }
    response.writeHead(200, Object.assign({
        'Content-Type': types[path.extname(file).toLowerCase()] || 'application/octet-stream',
        'Content-Length': size,
        'Accept-Ranges': 'bytes',
    }, isolation));
    pipeFile(file, {}, response);
}

function fail(response, code, message)
{
    response.writeHead(code, Object.assign({ 'Content-Type': 'text/plain' }, isolation));
    response.end(message);
}

http.createServer((request, response) => {
    if (logRequests)
        console.log(`server: ${request.method} ${request.url}`);
    let pathname;
    try {
        pathname = decodeURIComponent(new URL(request.url, 'http://127.0.0.1').pathname);
    } catch (error) {
        return fail(response, 400, 'bad path');
    }

    if (pathname === '/manifest') {
        response.writeHead(200, Object.assign({ 'Content-Type': 'application/json' }, isolation));
        return response.end(manifest);
    }

    // A plain "/" is the one URL a WebView will keep serving from its cache. Redirect it to a unique URL so every
    // navigation gets the current index.html (and therefore the current build's boot.js/wasm query). Keep the rest of
    // the query: ?play, ?ui, ?skipcutscenes and ?frames are the page's options.
    const url = new URL(request.url, 'http://localhost');
    if (pathname === '/' && !url.searchParams.has('v')) {
        url.searchParams.set('v', Date.now());
        response.writeHead(302, Object.assign({ Location: url.pathname + url.search }, isolation));
        return response.end();
    }



    if (pathname === '/gta_sa.js' || pathname === '/gta_sa.wasm') {
        const file = path.join(buildFolder, pathname.slice(1));
        if (!fs.existsSync(file))
            return fail(response, 404, 'not built: ' + pathname);
        return sendFile(request, response, file, fs.statSync(file).size);
    }

    // the page's own files, whatever they are called: anything of www/ (its root is index.html), nothing outside it
    const wwwFolder = path.join(__dirname, 'www') + path.sep;
    const pageFile = path.join(__dirname, 'www', pathname === '/' ? 'index.html' : pathname.slice(1));
    if (pageFile.startsWith(wwwFolder) && fs.existsSync(pageFile) && fs.statSync(pageFile).isFile()) {
        return sendFile(request, response, pageFile, fs.statSync(pageFile).size);
    }

    if (pathname.startsWith('/game/')) {
        const wanted = byPath.get(pathname.slice('/game/'.length).toLowerCase());
        if (!wanted)
            return fail(response, 404, 'no such file in the game folder: ' + pathname);
        return sendFile(request, response, wanted.real, wanted.size);
    }

    fail(response, 404, 'no route for ' + pathname);
}).listen(port, '127.0.0.1', () => {
    console.log(`server: http://127.0.0.1:${port}/  (${buildFolder})`);
});
