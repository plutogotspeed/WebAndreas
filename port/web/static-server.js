#!/usr/bin/env node
'use strict';

// Local test server for the static chunked site.  A real host can serve the same
// folder, but it must send the two Cross-Origin-* headers and be reachable over
// HTTP(S).  This server serves this folder; it needs no manifest or game logic.

const http = require('http');
const fs = require('fs');
const path = require('path');

const root = __dirname;
const portArg = process.argv.indexOf('--port');
const port = portArg >= 0 ? Number(process.argv[portArg + 1]) : 8100;

const types = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'text/javascript; charset=utf-8',
    '.json': 'application/json; charset=utf-8',
    '.bin': 'application/octet-stream',
    '.txt': 'text/plain; charset=utf-8',
    '.wasm': 'application/wasm',
    '.ttf': 'font/ttf',
    '.otf': 'font/otf',
    '.woff': 'font/woff',
    '.woff2': 'font/woff2',
    '.png': 'image/png',
    '.ico': 'image/x-icon',
};

function send(response, status, text)
{
    response.writeHead(status, {'Content-Type': 'text/plain; charset=utf-8'});
    response.end(text);
}

const server = http.createServer((request, response) => {
    let pathname;
    try {
        pathname = decodeURIComponent(new URL(request.url, 'http://localhost').pathname);
    } catch (error) {
        return send(response, 400, 'bad URL');
    }
    if (pathname === '/')
        pathname = '/index.html';
    const file = path.resolve(root, '.' + pathname);
    if (file !== root && !file.startsWith(root + path.sep))
        return send(response, 403, 'forbidden');

    fs.stat(file, (error, stat) => {
        if (error || !stat.isFile())
            return send(response, 404, 'not found');
        const ext = path.extname(file).toLowerCase();
        const headers = {
            'Content-Type': types[ext] || 'application/octet-stream',
            'Content-Length': stat.size,
            'Cross-Origin-Opener-Policy': 'same-origin',
            'Cross-Origin-Embedder-Policy': 'require-corp',
            'Cross-Origin-Resource-Policy': 'same-origin',
        };
        if (pathname.startsWith('/chunks/') || pathname === '/gta_sa.js')
            headers['Cache-Control'] = 'public, max-age=31536000, immutable';
        else
            headers['Cache-Control'] = 'no-cache';
        response.writeHead(200, headers);
        if (request.method === 'HEAD')
            return response.end();
        fs.createReadStream(file).pipe(response);
    });
});

server.listen(port, '127.0.0.1', () => {
    console.log(`static: http://127.0.0.1:${port}/  (${root})`);
});
