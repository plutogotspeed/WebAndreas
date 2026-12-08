/*
 * A read-only file system over a static, chunked archive for the browser build.
 *
 * The game's whole 4.66 GB folder is stored once, in path-sorted order, as one
 * archive split into fixed-size chunks (1 MB by default).  manifest.json maps
 * each game path to [path, archiveOffset, size].  A read fetches only the
 * archive chunks it touches; the chunks are immutable static files, so a CDN
 * (or the browser cache) keeps them.  This needs no Range requests and no
 * dynamic server route, which is what makes a plain static host possible.
 *
 * Synchronous XMLHttpRequest is what makes this possible at all: the module
 * runs in a Web Worker, whose "main thread" may block, and that is the thread
 * the runtime's file calls run on (pthreads proxy their calls to it).
 *
 *   mountChunkFS(FS, '/game', {url: 'chunks', manifest: ...})
 *   chunkfsReadFile(manifest, 'chunks', '__gta_sa.wasm__', build)
 */
'use strict';

function chunkfsFetch(manifest, base, chunkIndex, version)
{
    var xhr = new XMLHttpRequest();
    var name = ('000000' + chunkIndex).slice(-6) + '.bin';
    var url = base + '/' + name;
    if (version)
        url += '?v=' + encodeURIComponent(version);
    try {
        xhr.open('GET', url, false);
        xhr.responseType = 'arraybuffer';
        xhr.send();
    } catch (error) {
        throw new Error('chunkfs: cannot fetch ' + url + ': ' + error);
    }
    if ((xhr.status !== 200 && xhr.status !== 206) || !xhr.response)
        throw new Error('chunkfs: ' + url + ': HTTP ' + xhr.status);
    return new Uint8Array(xhr.response);
}

function chunkfsFind(manifest, path)
{
    var wanted = path.toLowerCase();
    for (var i = 0; i < manifest.files.length; i++) {
        if (manifest.files[i][0].toLowerCase() === wanted)
            return manifest.files[i];
    }
    return null;
}

function chunkfsReadArchive(handle, offset, size)
{
    var out = new Uint8Array(size);
    var read = handle.read(out, {at: offset});
    if (read !== size)
        throw new Error('chunkfs: OPFS archive short read at ' + offset + ' (' + read + '/' + size + ')');
    return out;
}

/*
 * Reads a whole file out of the archive without an Emscripten FS.  The boot
 * uses this for the wasm, which has to be in hand before createGTASA runs.
 */
function chunkfsReadFile(manifest, base, path, version, opfsHandle)
{
    var entry = chunkfsFind(manifest, path);
    if (!entry)
        throw new Error('chunkfs: no such file in the manifest: ' + path);
    if (opfsHandle)
        return chunkfsReadArchive(opfsHandle, entry[1], entry[2]);
    var offset = entry[1];
    var size = entry[2];
    var chunkSize = manifest.chunkSize;
    var out = new Uint8Array(size);
    var done = 0;
    while (done < size) {
        var at = offset + done;
        var index = Math.floor(at / chunkSize);
        var chunk = chunkfsFetch(manifest, base, index, version);
        var within = at - index * chunkSize;
        if (within >= chunk.length)
            throw new Error('chunkfs: short chunk ' + index + ' for ' + path);
        var take = Math.min(size - done, chunk.length - within);
        out.set(chunk.subarray(within, within + take), done);
        done += take;
    }
    return out;
}

function mountChunkFS(FS, mountpoint, options)
{
    var ENOENT = 44, EISDIR = 31, EINVAL = 28, EIO = 29, ENOTDIR = 54, EROFS = 69;
    // the guest's open flags, as Emscripten hands them to a stream: O_RDONLY is 0, so any of these means a write
    var O_WRONLY = 1, O_RDWR = 2, O_CREAT = 64, O_TRUNC = 512, O_APPEND = 1024;
    var CHUNK = options.manifest.chunkSize;
    var CHUNKS = 64;  // chunks kept across files (64 MB at 1 MB chunks)
    // bounded on memory-constrained devices; 48 MB still covers the startup and radio windows
    if (typeof navigator !== 'undefined' && navigator.deviceMemory && navigator.deviceMemory <= 4)
        CHUNKS = 48;

    var base = options.url;
    var opfs = options.opfsHandle || null;
    var opfsScratch = opfs ? new Uint8Array(options.manifest.chunkSize) : null;
    var opfsChunkIndex = -1;
    var opfsChunkLength = 0;
    var stats = {requests: 0, bytes: 0, cacheHits: 0, files: options.manifest.files.length};

    var chunks = new Map();
    var chunkOrder = [];

    var maxEnd = 0;
    for (var entryIndex = 0; entryIndex < options.manifest.files.length; entryIndex++) {
        var entry = options.manifest.files[entryIndex];
        var end = entry[1] + entry[2];
        if (end > maxEnd)
            maxEnd = end;
    }
    var lastChunk = Math.ceil(maxEnd / CHUNK) - 1;

    // ---- the tree the manifest describes, as the device's nodes' data ----

    function directory(name, lower)
    {
        return {name: name, lower: lower, dir: true, size: 0, offset: 0, children: new Map()};
    }

    function buildTree(entries)
    {
        var root = directory('', '');
        for (var index = 0; index < entries.length; index++) {
            var path = entries[index][0];
            var offset = entries[index][1];
            var size = entries[index][2];
            var parts = path.split('/');
            var node = root, lower = '';
            for (var i = 0; i < parts.length; i++) {
                lower = (lower ? lower + '/' : '') + parts[i].toLowerCase();
                var key = parts[i].toLowerCase();
                var child = node.children.get(key);
                if (!child) {
                    child = directory(parts[i], lower);
                    node.children.set(key, child);
                }
                if (i === parts.length - 1) {
                    child.dir = false;
                    child.offset = offset;
                    child.size = size;
                    child.children = null;
                }
                node = child;
            }
        }
        return root;
    }

    var root = buildTree(options.manifest.files);

    // ---- the bytes ----

    // Keep a small window ahead of the current read in the service worker's cache.  This runs
    // asynchronously, so it never blocks the game; when the game reaches the next chunk, its
    // synchronous read is already a cache hit.  Unlike the old service-worker prefetcher this
    // has no per-read messages, no queue of competing game requests, and it never cancels an
    // in-flight download, so it does not waste bandwidth or fight the game for the connection.
    var PREFETCH_AHEAD = 32;
    var PREFETCH_ACTIVE = 4;
    var prefetchQueue = [];
    var prefetchQueued = new Set();
    var prefetching = new Set();
    var prefetched = new Set();
    var prefetchActive = 0;

    function pumpPrefetch()
    {
        while (prefetchActive < PREFETCH_ACTIVE && prefetchQueue.length) {
            var next = prefetchQueue.shift();
            prefetchQueued.delete(next);
            if (chunks.has(next) || prefetching.has(next))
                continue;
            prefetching.add(next);
            prefetchActive++;
            (function (index) {
                var name = ('000000' + index).slice(-6) + '.bin';
                var url = base + '/' + name;
                fetch(url, {headers: {'x-webandreas-prefetch': '1'}})
                    .then(function (response) {
                        return response.ok ? response.arrayBuffer() : null;
                    })
                    .then(function (buffer) {
                        if (buffer)
                            prefetched.add(index);
                    })
                    .catch(function () {})
                    .then(function () {
                        prefetching.delete(index);
                        prefetchActive--;
                        pumpPrefetch();
                    });
            })(next);
        }
    }

    function prefetchAhead(index, filePath)
    {
        // radio tracks are consumed continuously: keep more of the track ahead of the read than a model/texture file
        var ahead = filePath && filePath.indexOf('audio/') === 0 ? 64 : PREFETCH_AHEAD;
        var high = Math.min(index + ahead, lastChunk);
        if (prefetchQueue.length) {
            var kept = [];
            for (var i = 0; i < prefetchQueue.length; i++) {
                var queued = prefetchQueue[i];
                if (queued > index && queued <= high)
                    kept.push(queued);
                else
                    prefetchQueued.delete(queued);
            }
            prefetchQueue = kept;
        }
        for (var n = index + 1; n <= high; n++) {
            if (!prefetchQueued.has(n) && !prefetching.has(n) && !prefetched.has(n) && !chunks.has(n)) {
                prefetchQueue.push(n);
                prefetchQueued.add(n);
            }
        }
        pumpPrefetch();
    }

    function chunkAt(index, filePath)
    {
        if (opfs) {
            if (opfsChunkIndex !== index) {
                var read = opfs.read(opfsScratch, {at: index * CHUNK});
                if (read <= 0)
                    throw new Error('chunkfs: OPFS archive has no chunk ' + index);
                opfsChunkIndex = index;
                opfsChunkLength = read;
            }
            stats.cacheHits++;
            return opfsChunkLength === CHUNK ? opfsScratch : opfsScratch.subarray(0, opfsChunkLength);
        }
        // The game worker never returns to its event loop, so promise callbacks here can starve. The page owns the
        // read-ahead scheduler instead; it can fetch while this worker is blocked in the synchronous read.
        var ahead = filePath && filePath.indexOf('audio/') === 0 ? 64 : 32;
        try {
            self.postMessage({type: 'prefetch', start: index + 1, count: ahead});
        } catch (error) {}
        var found = chunks.get(index);
        if (found) {
            stats.cacheHits++;
            return found;
        }
        var bytes = chunkfsFetch(options.manifest, base, index);
        stats.requests++;
        stats.bytes += bytes.length;
        chunks.set(index, bytes);
        chunkOrder.push(index);
        while (chunkOrder.length > CHUNKS)
            chunks.delete(chunkOrder.shift());
        return bytes;
    }

    function readAt(data, position, length)
    {
        var out = new Uint8Array(length);
        var done = 0;
        while (done < length) {
            var at = data.offset + position + done;
            var index = Math.floor(at / CHUNK);
            var chunk = chunkAt(index, data.lower);
            var within = at - index * CHUNK;
            if (within >= chunk.length)
                throw new FS.ErrnoError(EIO);
            var take = Math.min(length - done, chunk.length - within);
            out.set(chunk.subarray(within, within + take), done);
            done += take;
        }
        return out;
    }

    // ---- the device ----

    function fileMode(data)
    {
        return (data.dir ? 0o040555 : 0o100444);
    }

    // one node per entry, kept: a file's inode number has to be the same on every stat of it
    var nodes = new Map();

    function createNode(parent, name, data)
    {
        var known = nodes.get(data);
        if (known)
            return known;
        var node = FS.createNode(parent, name, fileMode(data), 1);
        node.node_ops = node_ops;
        node.stream_ops = stream_ops;
        node.data = data;
        nodes.set(data, node);
        return node;
    }

    var node_ops = {
        getattr: function (node)
        {
            // Emscripten's writeStat calls getTime on the three times: they are Dates, not seconds
            var now = new Date();
            return {
                dev: 1, ino: node.id, mode: node.mode, nlink: 1, uid: 0, gid: 0, rdev: 1,
                size: node.data.size, atime: now, mtime: now, ctime: now,
                blksize: 4096, blocks: Math.ceil(node.data.size / 512),
            };
        },
        setattr: function (node, attr)
        {
            // read-only: the timestamps a lookup might set are the only thing this mount could take, and it takes none
            if (attr.size !== undefined || attr.mode !== undefined)
                throw new FS.ErrnoError(EROFS);
            return node_ops.getattr(node);
        },
        lookup: function (parent, name)
        {
            if (name === '.' || name === '')
                return parent;
            if (name === '..')
                return parent.parent || parent;
            var children = parent.data.children;
            if (!children)
                throw new FS.ErrnoError(ENOTDIR);
            var child = children.get(name.toLowerCase());
            if (!child)
                throw new FS.ErrnoError(ENOENT);
            return createNode(parent, child.name, child);
        },
        mknod: function ()
        {
            throw new FS.ErrnoError(EROFS);
        },
        readdir: function (node)
        {
            var names = ['.', '..'];
            if (node.data.children)
                node.data.children.forEach(function (child) { names.push(child.name); });
            return names;
        },
        symlink: function ()
        {
            throw new FS.ErrnoError(EROFS);
        },
        rename: function ()
        {
            throw new FS.ErrnoError(EROFS);
        },
        unlink: function ()
        {
            throw new FS.ErrnoError(EROFS);
        },
        rmdir: function ()
        {
            throw new FS.ErrnoError(EROFS);
        },
    };

    var stream_ops = {
        open: function (stream)
        {
            // a write is refused where it starts: fopen(path, "wb") fails here, with EROFS, not at its first write
            if (stream.flags & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND))
                throw new FS.ErrnoError(EROFS);
            if (FS.isDir(stream.node.mode))
                throw new FS.ErrnoError(EISDIR);
            stream.seekable = true;
        },
        close: function () {},
        llseek: function (stream, offset, whence)
        {
            var position = offset;
            if (whence === 1)
                position += stream.position;
            else if (whence === 2)
                position += stream.node.data.size;
            if (position < 0)
                throw new FS.ErrnoError(EINVAL);
            return position;
        },
        read: function (stream, buffer, offset, length, position)
        {
            var data = stream.node.data;
            if (position >= data.size || length === 0)
                return 0;
            var size = Math.min(length, data.size - position);
            var bytes = readAt(data, position, size);
            buffer.set(bytes, offset);
            return size;
        },
        write: function ()
        {
            throw new FS.ErrnoError(EROFS);
        },
    };

    var CHUNKFS = {
        mount: function (mount)
        {
            return createNode(null, '/', root);
        },
    };

    // the mount point itself: an empty folder in the memory file system, that the mount then covers
    try {
        FS.mkdirTree(mountpoint);
    } catch (error) {
        if (error.errno !== 20)  // EEXIST: it is there already
            throw error;
    }
    FS.mount(CHUNKFS, options, mountpoint);
    // called by the window layer under memory pressure: release the in-memory packet cache and prefetch queues
    self.chunkfsTrimCache = function ()
    {
        chunks.clear();
        chunkOrder.length = 0;
        prefetchQueue.length = 0;
        prefetchQueued.clear();
        prefetched.clear();
    };
    return stats;
}
