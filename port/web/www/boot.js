'use strict';

/*
 * The browser build's bootstrap, running in a Web Worker (docs/web-port.md, phases 2-3). The module's own "main
 * thread" is this worker's: only a worker's thread may block, which the synchronous HTTP file system (httpfs.js) and
 * the game's own frame loop need, and the GL context this worker makes is the one thread the renderer may draw on.
 *
 * The page creates it as `new Worker('boot.js?frames=3000')`, transfers its <canvas> to it, and prints what it posts
 * back. Options, all of them the page's: `frames` (how many frames to run; with none the game runs until the tab is
 * closed), `play=0` to stay in the
 * menu, `trace=1` to turn the port's tracing on (off by default: its 100-frame readback costs a GPU sync).
 *
 * Emscripten's pthread workers run this same script (this worker's URL): they import the module, which sets up its
 * own message handler, and this script must leave that handler alone — the runtime loads the wasm module and starts
 * threads through it. The runtime marks them by name: "em-pthread-<n>".
 *
 * The module is a classic script, so it shares this file's global scope: the bootstrap keeps its own names inside
 * the function below, and the module's globals (it has an isPthread of its own) can't clash with them.
 */

(function () {
    const isPthreadWorker = typeof self.name === 'string' && self.name.startsWith('em-pthread');

    const params = new URLSearchParams(self.location.search);
    // the page's build id: appended to the module and wasm URLs so a reload cannot silently reuse an older worker
    const build = params.get('build') || '0';
    // no frame budget by default: the page is the game, and it runs until the tab is closed. ?frames=<n> is for an
    // unattended run that has to end by itself.
    const frames = params.get('frames');
    const resolution = params.get('res') || '1280x720';  // sharp 16:9 default; 640x480/800x600 are the speed options, 1920x1080 sharper still
    const dataRoot = '/game';
    const userRoot = '/user';

    function post(message) { self.postMessage(message); }
    function say(text) { post({type: 'out', text: String(text)}); }

    // the folder's manifest, for the mount: a synchronous request, which is legal here and has to be, because the
    // mount happens in preRun and the game opens its files the moment main runs
    function fetchManifest()
    {
        const xhr = new XMLHttpRequest();
        xhr.open('GET', '/manifest', false);
        xhr.send();
        if (xhr.status !== 200)
            throw new Error('the manifest: HTTP ' + xhr.status);
        return JSON.parse(xhr.responseText);
    }

    // /user is restored from the page's IndexedDB copy before main starts. The game's loop never yields, so IDBFS's
    // asynchronous writes cannot complete during play; index.html stores what this worker reports changed
    // (window_webgl.cpp's gtasa_sync_user_files) and hands it back on the next start instead.
    function mountUserFS(Module, userFiles)
    {
        const FS = Module.FS;
        try {
            FS.mkdir('/user');
        } catch (error) {
            if (error.errno !== 20)  // EEXIST
                post({type: 'out', text: 'user folder: mkdir failed: ' + error});
        }
        const files = userFiles || {};
        Module.userFiles = {};
        for (const path of Object.keys(files)) {
            const full = '/user/' + path;
            const slash = full.lastIndexOf('/');
            try {
                if (slash > '/user'.length)
                    FS.mkdirTree(full.slice(0, slash));
                FS.writeFile(full, new Uint8Array(files[path]));
                const stat = FS.stat(full);
                Module.userFiles[path] = stat.size + ':' + (stat.mtime ? stat.mtime.getTime() : 0);
            } catch (error) {
                post({type: 'out', text: 'user folder: restore ' + path + ' failed: ' + error});
            }
        }
        const restored = Object.keys(files).length;
        if (restored)
            post({type: 'out', text: 'user folder: restored ' + restored + (restored === 1 ? ' file' : ' files')});
    }

    // the page's canvas is the display (port/linux/platform/window_webgl.cpp): the module makes its WebGL 2 context on it
    function start(canvas, audioRing, inputRing, framePixels, debugFlag, vsyncCounter, userFiles, mods, assetStatus, chunkCache)
    {
        self.webandreasAssetStatus = assetStatus;
        self.webandreasChunkCache = chunkCache;
        canvas.addEventListener('webglcontextlost', (event) => {
            event.preventDefault();
            post({type: 'contextlost'});
        });
        canvas.addEventListener('webglcontextrestored', () => post({type: 'contextrestored'}));
        self.onerror = (event) => post({type: 'error', text: event.message || String(event)});
        const began = Date.now();
        let mounted = null;

        const env = {};
        if (params.get('play') === '1')
            env.GTASA_PORT_PLAY = '1';
        if (frames)
            env.GTASA_HEADLESS_FRAMES = frames;
        if (params.get('trace') === '1')
            env.GTASA_PORT_TRACE = '1';

        createGTASA({
            // the port's environment, as the Linux build's command line and variables: --play is a test-only start into
            // the game; ?frames= is the headless run's budget; ?trace= turns the port's logging on.
            ENV: env,
            // the canvas the page transferred, which webgl_canvas.js registers with Emscripten's GL as "#canvas"
            offscreenCanvas: canvas,
            // the module's own files: the build query makes a stale gta_sa.wasm impossible after a reload
            locateFile: function (path) { return path + '?v=' + encodeURIComponent(build); },
            // the ring the audio worklet plays, which the game's mixer writes into, and whose header carries the
            // page's click: a browser's audio starts suspended until the page has had a gesture
            audioRing: audioRing,
            // the page's keyboard and mouse events (www/index.html), which the window layer polls each frame
            inputRing: inputRing,
            // the finished frame's RGBA, read back from the framebuffer and drawn by the page with putImageData
            framePixels: framePixels,
            // ?debug=1 / the page's "debug top" button: the worker also sends the raw framebuffer for comparison
            debugFlag: debugFlag,
            // the page's rAF counter, for pacing vsync'd swaps
            vsyncCounter: vsyncCounter,
            arguments: ['--data', dataRoot, '--user', userRoot]
                .concat(frames ? ['--frames', frames] : [])
                // the normal page shows the front end; --play is only for an unattended run that must start the game
                .concat(params.get('play') === '1' ? ['--play'] : [])
                .concat(params.get('skipcutscenes') === '1' ? ['--skipcutscenes'] : [])
                .concat(['--res', resolution])
                // tracing is opt-in: its 100-frame swap readback (glReadPixels) costs a GPU sync in play
                .concat(params.get('trace') === '1' ? ['--trace'] : []),
            preRun: [function (Module) {
                mountUserFS(Module, userFiles);
                mounted = mountHTTPFS(Module.FS, dataRoot, {url: '/game', manifest: fetchManifest(), mods: mods || {}});
                post({type: 'mount', files: mounted.files});
            }],
            print: say,
            printErr: say,
            onExit: (code) => post({type: 'exit', code, stats: mounted, seconds: (Date.now() - began) / 1000}),
            onAbort: (what) => post({type: 'abort', text: String(what)}),
        }).catch((error) => post({type: 'error', text: (error && error.stack) || String(error)}));
    }

    if (isPthreadWorker) {
        // one of the runtime's threads: the module has to be in before the runtime's first message, and it is the
        // module that takes over self.onmessage
        importScripts('gta_sa.js?v=' + encodeURIComponent(build));
    } else {
        // the page's worker: the module is imported when the canvas arrives, and the game starts from there
        self.onmessage = (event) => {
            if (event.data && event.data.canvas) {
                // the page sends one canvas; a second would import the module again, so only the first starts anything
                self.onmessage = null;
                importScripts('gta_sa.js?v=' + encodeURIComponent(build),
                              'httpfs.js?v=' + encodeURIComponent(build));
                start(event.data.canvas, event.data.audioRing, event.data.inputRing, event.data.framePixels,
                      event.data.debugFlag, event.data.vsyncCounter, event.data.savedUser, event.data.mods,
                      event.data.assetStatus, event.data.chunkCache);
            }
        };
    }
})();
