/*
 * A read-only file system over HTTP for the browser build (docs/web-port.md, phase 2): the game's folder without
 * copying 12 GB into the page. Every read is a Range request for the 512 KB chunk it falls in, kept in a small LRU;
 * the names come from the server's walk of the folder (its manifest), and lookups are by lowercase, so the game's
 * names find them the way Windows' case-insensitive file system let them.
 *
 * Synchronous XMLHttpRequest is what makes this possible at all: the module runs in a Web Worker, whose "main thread"
 * may block, and that is the thread the runtime's file calls run on (pthreads proxy their calls to it). A page's main
 * thread cannot block, so it cannot host this â€” see port/web/www/boot.js and port/web/CMakeLists.txt's
 * GTASA_WEB_BROWSER.
 *
 *   mountHTTPFS(FS, '/game', {url: '/game', manifest: {files: [['models/gta3.img', 940064768], ...]}})
 *
 * The manifest's paths are the ones on disk, with forward slashes; the size is the file's.
 */
'use strict';

function mountHTTPFS(FS, mountpoint, options)
{
    var ENOENT = 44, EISDIR = 31, EINVAL = 28, EIO = 29, ENOTDIR = 54, EROFS = 69;
    // the guest's open flags, as Emscripten hands them to a stream: O_RDONLY is 0, so any of these means a write
    var O_WRONLY = 1, O_RDWR = 2, O_CREAT = 64, O_TRUNC = 512, O_APPEND = 1024;
    var CHUNK = 512 * 1024;  // what one Range request fetches: the CD stream reads 2 KB at a time, so this is 256 of them
    var CHUNKS = 16;         // chunks kept across files (8 MB)
    var PREFETCH_AHEAD = 8;  // chunks (~4 MB) kept warm ahead of a sequential read
    var PREFETCH_ACTIVE = 2;

    var base = options.url;
    var stats = {requests: 0, bytes: 0, cacheHits: 0, files: options.manifest.files.length};

    var chunks = new Map();
    var chunkOrder = [];
    var prefetching = new Set();

    function chunkUrl(data, index, end)
    {
        return base + '/' + data.lower.split('/').map(encodeURIComponent).join('/') +
               '?chunk=' + index;
    }

    function storeChunk(key, bytes)
    {
        chunks.set(key, bytes);
        chunkOrder.push(key);
        while (chunkOrder.length > CHUNKS)
            chunks.delete(chunkOrder.shift());
    }

    // Fill the memory cache ahead of the game's synchronous read.  A direct-folder response is a Range request, so this
    // is the only way to hide the round trip without changing the game's synchronous file API.
    function prefetchAhead(data, index)
    {
        for (var i = 1; i <= PREFETCH_AHEAD; i++) {
            var next = index + i;
            var start = next * CHUNK;
            if (start >= data.size)
                break;
            var key = data.lower + '#' + next;
            if (chunks.has(key) || prefetching.has(key))
                continue;
            if (prefetching.size >= PREFETCH_ACTIVE)
                break;
            prefetching.add(key);
            var end = Math.min(start + CHUNK, data.size) - 1;
            (function (index, start, end, key) {
                fetch(chunkUrl(data, index, end), {headers: {'Range': 'bytes=' + start + '-' + end}})
                    .then(function (response) {
                        if (!response.ok)
                            return null;
                        if (response.status === 200 && Number(response.headers.get('content-length') || 0) > CHUNK)
                            return null;
                        return response.arrayBuffer();
                    })
                    .then(function (buffer) {
                        if (buffer && !chunks.has(key))
                            storeChunk(key, new Uint8Array(buffer));
                    })
                    .catch(function () {})
                    .then(function () { prefetching.delete(key); });
            })(next, start, end, key);
        }
    }

    // ---- the tree the manifest describes, as the device's nodes' data ----

    function directory(name, lower)
    {
        return {name: name, lower: lower, dir: true, size: 0, children: new Map()};
    }

    function buildTree(entries)
    {
        var root = directory('', '');
        for (var index = 0; index < entries.length; index++) {
            var path = entries[index][0];
            var size = entries[index][1];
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
                    child.size = size;
                    child.children = null;
                }
                node = child;
            }
        }
        return root;
    }

    var root = buildTree(options.manifest.files);

    // Loose-file mods from the launcher: replace matching paths, add new loose files. IMG-internal replacements are
    // not possible here (the game reads IMG entries by offset).
    function applyMod(path, bytes)
    {
        var parts = path.split('/');
        var node = root;
        for (var i = 0; i < parts.length; i++) {
            var key = parts[i].toLowerCase();
            if (!key)
                continue;
            if (i === parts.length - 1) {
                if (node.children && node.children.get(key) && node.children.get(key).dir)
                    return;
                var file = node.children.get(key);
                if (!file) {
                    file = directory(parts[i], path.toLowerCase());
                    node.children.set(key, file);
                }
                file.dir = false;
                file.children = null;
                file.size = bytes.length;
                file.mod = bytes;
            } else {
                var dir = node.children.get(key);
                if (!dir) {
                    dir = directory(parts[i], path.toLowerCase());
                    node.children.set(key, dir);
                }
                if (!dir.children)
                    return;
                node = dir;
            }
        }
    }
    if (options.mods) {
        for (var modPath in options.mods) {
            if (Object.prototype.hasOwnProperty.call(options.mods, modPath))
                applyMod(modPath, options.mods[modPath]);
        }
    }

    // ---- the bytes ----

    function get(path, start, end)
    {
        var xhr = new XMLHttpRequest();
        var url = base + '/' + path.split('/').map(encodeURIComponent).join('/');
        try {
            xhr.open('GET', url, false);
            xhr.responseType = 'arraybuffer';
            xhr.setRequestHeader('Range', 'bytes=' + start + '-' + end);
            xhr.send();
        } catch (error) {
            throw new FS.ErrnoError(EIO);
        }
        stats.requests++;
        if (xhr.status === 206) {
            stats.bytes += xhr.response ? xhr.response.byteLength : 0;
            return new Uint8Array(xhr.response);
        }
        if (xhr.status === 200) {
            // no Range support: the whole file came. Fine for a small one; for the streamed ones it is not, and a
            // server that answers 200 to a Range request is a server this build cannot run on.
            if (xhr.response && xhr.response.byteLength <= CHUNK) {
                stats.bytes += xhr.response.byteLength;
                return new Uint8Array(xhr.response);
            }
            throw new FS.ErrnoError(EIO);
        }
        throw new FS.ErrnoError(xhr.status === 404 ? ENOENT : EIO);
    }

    function chunkAt(data, index)
    {
        prefetchAhead(data, index);
        var key = data.lower + '#' + index;
        var found = chunks.get(key);
        if (found) {
            stats.cacheHits++;
            return found;
        }
        var start = index * CHUNK;
        var bytes = get(data.lower, start, Math.min(start + CHUNK, data.size) - 1);
        storeChunk(key, bytes);
        return bytes;
    }

    function readAt(data, position, length)
    {
        var out = new Uint8Array(length);
        var done = 0;
        while (done < length) {
            var at = position + done;
            var index = Math.floor(at / CHUNK);
            var chunk = chunkAt(data, index);
            var offset = at - index * CHUNK;
            if (offset >= chunk.length)
                throw new FS.ErrnoError(EIO);
            var take = Math.min(length - done, chunk.length - offset);
            out.set(chunk.subarray(offset, offset + take), done);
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
            var bytes = data.mod ? data.mod.subarray(position, position + size) : readAt(data, position, size);
            buffer.set(bytes, offset);
            return size;
        },
        write: function ()
        {
            throw new FS.ErrnoError(EROFS);
        },
    };

    var HTTPFS = {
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
    FS.mount(HTTPFS, options, mountpoint);
    // window-layer memory pressure hook: drop the cold Range cache but keep recent chunks, and stop queued prefetches
    self.httpfsTrimCache = function (keep)
    {
        if (keep === undefined)
            keep = 8;
        keep = Math.max(0, Math.min(keep, CHUNKS));
        while (chunkOrder.length > keep)
            chunks.delete(chunkOrder.shift());
        prefetching.clear();
    };
    // The Lua streamer asks whether a path is already an in-memory launcher mod (a sync read is free) or needs the page
    // to fetch it into the HTTP cache first.
    self.webandreasHttpfsAssetInfo = function (path)
    {
        var parts = String(path).replace(/\\/g, '/').split('/');
        var node = root;
        for (var i = 0; i < parts.length; i++) {
            if (!parts[i])
                continue;
            if (!node.children)
                return null;
            node = node.children.get(parts[i].toLowerCase());
            if (!node)
                return null;
        }
        if (!node || node.dir)
            return null;
        return {mod: !!node.mod};
    };
    return stats;
}
