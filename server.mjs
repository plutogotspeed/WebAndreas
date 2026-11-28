// Dev server for the SA web port.
//
// Serves this folder as the web app and exposes *your own* game assets read-only
// under /game/... so the port parses the genuine RenderWare files instead of
// shipping copies of them.
//
// The folder does not have to live inside the game installation:
//   node server.mjs                              # game = parent folder of this repo
//   SA_GAME_DIR=/path/to/GTA\ San\ Andreas node server.mjs
import { createServer } from 'node:http';
import { createReadStream, promises as fs } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
// The repo root *is* the web app: index.html sits next to this file.
const WEB_ROOT = __dirname;
// SA_GAME_DIR wins, so the repo can sit anywhere (e.g. cloned from GitHub).
const GAME_ROOT = path.resolve(process.env.SA_GAME_DIR || path.join(__dirname, '..'));

// Own env names: a generic PORT/HOST in the shell must not silently change the bind.
const PORT = Number(process.env.SA_PORT || 8080);
const HOST = process.env.SA_HOST || '127.0.0.1';

// Only these game files may be read by the browser, and never anything else
// from the installation directory.
const GAME_ASSET_PATHS = [
    /^models\/txd\/[\w.-]+\.txd$/i, // LOADSCS.txd, fronten1.txd
    /^models\/[\w.-]+\.txd$/i,      // fonts.txd
    /^text\/[\w.-]+\.gxt$/i,        // american.gxt
    /^data\/[\w.-]+\.dat$/i,        // fonts.dat
];

const MIME = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'text/javascript; charset=utf-8',
    '.mjs': 'text/javascript; charset=utf-8',
    '.css': 'text/css; charset=utf-8',
    '.wasm': 'application/wasm',
    '.txd': 'application/octet-stream',
    '.json': 'application/json',
};

function sendFile(res, filePath, { cache = false } = {}) {
    const type = MIME[path.extname(filePath).toLowerCase()] ?? 'application/octet-stream';
    return fs.stat(filePath).then((st) => {
        res.writeHead(200, {
            'Content-Type': type,
            'Content-Length': st.size,
            'Cache-Control': cache ? 'public, max-age=3600' : 'no-store',
        });
        createReadStream(filePath).pipe(res);
    }).catch(() => {
        res.writeHead(404, { 'Content-Type': 'text/plain' });
        res.end('not found');
    });
}

const server = createServer(async (req, res) => {
    const url = new URL(req.url ?? '/', `http://${req.headers.host ?? 'localhost'}`);
    const pathname = decodeURIComponent(url.pathname);

    if (pathname.startsWith('/game/')) {
        const rel = pathname.slice('/game/'.length);
        if (!GAME_ASSET_PATHS.some((re) => re.test(rel))) {
            res.writeHead(403).end('forbidden');
            return;
        }
        const target = path.join(GAME_ROOT, rel);
        // Guard against traversal after normalisation.
        if (!target.startsWith(GAME_ROOT + path.sep)) {
            res.writeHead(403).end('forbidden');
            return;
        }
        await sendFile(res, target, { cache: true });
        return;
    }

    const rel = pathname === '/' ? 'index.html' : pathname.replace(/^\/+/, '');
    // Never serve the build toolchain, dev artefacts or dotfiles.
    if (rel.split('/').some((part) => part.startsWith('.')) || /^(src|tools|test-out)\//.test(rel)) {
        res.writeHead(404).end('not found');
        return;
    }
    const target = path.join(WEB_ROOT, rel);
    if (!target.startsWith(WEB_ROOT + path.sep) && target !== WEB_ROOT) {
        res.writeHead(403).end('forbidden');
        return;
    }
    await sendFile(res, target);
});

server.listen(PORT, HOST, () => {
    console.log(`SA web port on http://${HOST}:${PORT}  (game assets from ${GAME_ROOT})`);
});
