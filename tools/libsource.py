"""The game's third-party libraries, libjpeg 6b and RenderWare's libpng 1.0.12 and zlib 1.1.3, each from its upstream
release's files, committed byte for byte under thirdparty/<folder>/ (docs/third-party.md; tools/vendor-thirdparty.py
checks them against the release), with the game's patches.

usage: libsource.py [--check]

thirdparty/patches/<folder>/ has what's ours or the game's: headers that go next to the library's files (jconfig.h,
which the library leaves to its configure) and diffs (*.patch), the game's changes and its configuration, so that
thirdparty/<folder>/ stays upstream's. A library that has them is compiled from its prepared copy,
thirdparty/prepared/<folder>/ (#4817): upstream's .c and .h files with ours added and the diffs applied (prepared()),
checked in, so that every build compiles the same files with no tool run first. Run as a script, this writes the
copies (with a README.txt each) and removes what's left of them; --check writes nothing and exits 1 if any isn't what
it would write. A library with no patches (zlib) is compiled from its folder of thirdparty/ as it is.

The Windows exes (ide/vs2025's projects, the same files) and the Linux and macOS port (port/linux/tools/thirdparty.py) compile the files
files() gives; SOURCES are the ones compiled, INCLUDES the other libraries' folders a library reads headers from.
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATCHES = os.path.join(ROOT, "thirdparty", "patches")
PREPARED = os.path.join(ROOT, "thirdparty", "prepared")
README = "README.txt"
# each library's folder of thirdparty/
FOLDERS = {"libjpeg": "jpeg-6b", "libpng": "libpng-1.0.12", "zlib": "zlib-1.1.3"}
# the files compiled: libjpeg's but its other memory managers and its programs, libpng's png*.c, every one of zlib's
SOURCES = {"libjpeg": re.compile(r"^j(?!mem(ansi|dos|mac|name)\.c$|pegtran\.c$).*\.c$"),
           "libpng": re.compile(r"^png.*\.c$"),
           "zlib": re.compile(r"^(?!example\.c$|minigzip\.c$).*\.c$")}
INCLUDES = {"libpng": [os.path.join(ROOT, "thirdparty", "zlib-1.1.3")]}
# what's read of the folder: the sources and their headers, nothing else
TAKEN = (".c", ".h")
HUNK = re.compile(r"^@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@")


def source_folder(library):
    """A library's folder of thirdparty/, or a clear stop where it isn't there."""
    path = os.path.join(ROOT, "thirdparty", FOLDERS[library])
    if not os.path.isdir(path):
        sys.exit(f"thirdparty/{FOLDERS[library]} isn't there: {library}'s code is compiled from it")
    return path


def patched(library):
    """Whether the library has files of ours or diffs (thirdparty/patches/<folder>/)."""
    return os.path.isdir(os.path.join(PATCHES, FOLDERS[library]))


def compiled_folder(library):
    """The folder a library's files are compiled from: its prepared copy if it has patches, else its own."""
    if not patched(library):
        return source_folder(library)
    path = os.path.join(PREPARED, FOLDERS[library])
    if not os.path.isdir(path):
        sys.exit(f"{os.path.relpath(path, ROOT)} isn't there: run tools/libsource.py to write it")
    return path


def files(library):
    """{name: bytes}: the library's .c and .h files as they're compiled, its compiled_folder's."""
    return read_folder(compiled_folder(library))


def sources(library):
    """The names of the library's files that are compiled."""
    return sorted(name for name in files(library) if SOURCES[library].match(name))


def read_folder(path):
    """The folder's .c and .h files, by name."""
    found = {}
    for name in sorted(os.listdir(path)):
        if name.endswith(TAKEN) and os.path.isfile(os.path.join(path, name)):
            with open(os.path.join(path, name), "rb") as f:
                found[name] = f.read()
    return found


def apply_patch(files, patch, name):
    """A unified diff applied to files, in place: each hunk's old lines have to be in the file exactly once."""
    lines = patch.decode().splitlines(keepends=True)
    target = None
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("+++ "):
            target = line[4:].strip().split("\t")[0].split("/", 1)[-1]
            if target not in files:
                sys.exit(f"{name} changes {target}, which the library doesn't have")
        elif line.startswith("@@"):
            counts = HUNK.match(line)
            if not counts or target is None:
                sys.exit(f"{name}: a hunk header that can't be read: {line.strip()}")
            left, right = (int(counts[k]) if counts[k] is not None else 1 for k in (1, 2))
            old, new = [], []
            i += 1
            while left or right:
                if i >= len(lines):
                    sys.exit(f"{name} ends inside a hunk")
                kind, body = lines[i][:1], lines[i][1:] if lines[i][:1] != "\n" else "\n"
                if kind in (" ", "\n"):
                    old.append(body)
                    new.append(body)
                    left, right = left - 1, right - 1
                elif kind == "-":
                    old.append(body)
                    left -= 1
                elif kind == "+":
                    new.append(body)
                    right -= 1
                elif kind != "\\":
                    sys.exit(f"{name}: a hunk line that can't be read: {lines[i].strip()}")
                i += 1
            text = files[target].decode("latin-1")
            old, new = "".join(old), "".join(new)
            # the library's files have CRLF or LF as they come
            newline = "\r\n" if "\r\n" in text else "\n"
            old, new = old.replace("\n", newline), new.replace("\n", newline)
            if text.count(old) != 1:
                sys.exit(f"{name}: a hunk for {target} isn't in it exactly once")
            files[target] = text.replace(old, new).encode("latin-1")
            continue
        i += 1


def prepared(library):
    """The library's files as they're compiled: upstream's, with ours added and the diffs applied."""
    found = read_folder(source_folder(library))
    own = os.path.join(PATCHES, FOLDERS[library])
    for path in sorted(glob.glob(os.path.join(own, "*.h"))):
        with open(path, "rb") as f:
            found[os.path.basename(path)] = f.read()
    for path in sorted(glob.glob(os.path.join(own, "*.patch"))):
        with open(path, "rb") as f:
            apply_patch(found, f.read(), os.path.relpath(path, ROOT))
    return found


def readme(folder):
    """A prepared copy's README.txt."""
    return (f"{folder} as the game's builds compile it:\r\n"
            f"thirdparty/{folder} with thirdparty/patches/{folder} applied, written by tools/libsource.py\r\n"
            "(prepared()). Don't edit these files: change the patches and run tools/libsource.py.\r\n").encode()


def copies():
    """{path from the root, with /: bytes}: every patched library's prepared copy, thirdparty/prepared/<folder>/."""
    written = {}
    for library, folder in FOLDERS.items():
        if patched(library):
            for name, data in prepared(library).items():
                written[f"thirdparty/prepared/{folder}/{name}"] = data
            written[f"thirdparty/prepared/{folder}/{README}"] = readme(folder)
    return written


def write_copies(check):
    """Writes the prepared copies (check: only compares them), removing files of thirdparty/prepared/ that aren't
    written any more. Gives the stale ones' paths."""
    stale = []
    expected = set()
    for name, data in copies().items():
        path = os.path.join(ROOT, *name.split("/"))
        expected.add(os.path.normcase(os.path.normpath(path)))
        if os.path.exists(path):
            with open(path, "rb") as f:
                if f.read() == data:
                    continue
        stale.append(name)
        if not check:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)
    for folder, _, names in os.walk(PREPARED):
        for name in names:
            path = os.path.join(folder, name)
            if os.path.normcase(os.path.normpath(path)) not in expected:
                stale.append(os.path.relpath(path, ROOT).replace(os.sep, "/") + " (not written any more)")
                if not check:
                    os.remove(path)
    return stale


def main():
    check = "--check" in sys.argv[1:]
    stale = write_copies(check)
    if check:
        for name in stale:
            print(f"{name} isn't what tools/libsource.py writes: run it again")
        sys.exit(1 if stale else 0)
    print(f"wrote {len(stale)} files" if stale else "thirdparty/prepared/ is up to date")


if __name__ == "__main__":
    main()
