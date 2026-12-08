#!/usr/bin/env python3
"""The game's third-party libraries (libjpeg 6b, zlib 1.1.3, libpng 1.0.12) as the Linux port compiles them: each
folder of thirdparty/ with the game's patches and headers applied, the files the Windows exe compiles too
(tools/libsource.py's files(): the checked-in copies of thirdparty/prepared/ for libjpeg and libpng), written out to
OUT/<folder>/. libpng's pngrwreal.h (MSVC inline asm) is the port's own
(port/linux/thirdparty/pngrwreal.h). CMakeLists.txt runs it at configure time.

usage: thirdparty.py OUT
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import libsource  # noqa: E402

LIBRARIES = {"jpeg-6b": "libjpeg", "zlib-1.1.3": "zlib", "libpng-1.0.12": "libpng"}
PORT_FILES = {"libpng-1.0.12": ["pngrwreal.h"]}


def main():
    out = sys.argv[1]
    for folder, library in LIBRARIES.items():
        files = libsource.files(library)
        for name in PORT_FILES.get(folder, []):
            with open(os.path.join(HERE, "..", "thirdparty", name), "rb") as f:
                files[name] = f.read()
        target = os.path.join(out, folder)
        os.makedirs(target, exist_ok=True)
        for name, data in files.items():
            path = os.path.join(target, name)
            old = None
            if os.path.exists(path):
                with open(path, "rb") as f:
                    old = f.read()
            if old != data:  # unchanged files keep their time, so nothing rebuilds
                with open(path, "wb") as f:
                    f.write(data)


if __name__ == "__main__":
    main()
