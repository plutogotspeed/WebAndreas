#!/usr/bin/env python3
"""The universal (arm64 + x86_64) gtasa-pc.app from two single-architecture builds (docs/macos-port.md#universal):
Homebrew's libraries are the build machine's architecture only, so each architecture is built on its own machine
(macos-15 for arm64, macos-15-intel for x86_64) and the two .apps are put together here. Every Mach-O file of the
arm64 .app (the executable, Contents/Frameworks' libraries) is joined with the x86_64 .app's file of the same path by
lipo. A library only one of them has (the runners' Homebrew bottles can be of different versions: FFmpeg's OpenSSL 4
on arm64 and 3 on x86_64, 2026-12-04) is copied as it is: its architecture's slice of the executable names it, the
other's names its own. The executable itself must be in both. The rest (Info.plist, the icon) is the arm64 .app's.
The result is signed ad hoc again.

usage: make-universal.py ARM64.app X86_64.app OUT.app
Needs macOS's lipo, file and codesign.
"""
import os
import shutil
import subprocess
import sys


def is_macho(path):
    with open(path, "rb") as f:
        magic = f.read(4)
    return magic in (b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe", b"\xca\xfe\xba\xbe")


def macho_files(app):
    found = set()
    for folder, _, names in os.walk(app):
        for name in names:
            path = os.path.join(folder, name)
            if not os.path.islink(path) and is_macho(path):
                found.add(os.path.relpath(path, app))
    return found


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    arm64, x86_64, out = (os.path.abspath(p) for p in sys.argv[1:])
    arm64_files, x86_64_files = macho_files(arm64), macho_files(x86_64)
    unpaired = arm64_files ^ x86_64_files
    outside = sorted(path for path in unpaired if not path.startswith("Contents/Frameworks/"))
    if outside:
        sys.exit("make-universal: only one .app has " + ", ".join(outside))
    if unpaired:
        print("make-universal: one architecture's only (its own versions of a library): "
              + ", ".join(sorted(unpaired)))
    if os.path.exists(out):
        shutil.rmtree(out)
    shutil.copytree(arm64, out, symlinks=True)
    for relative in sorted(arm64_files & x86_64_files):
        subprocess.run(["lipo", "-create", os.path.join(arm64, relative), os.path.join(x86_64, relative),
                        "-output", os.path.join(out, relative)], check=True)
    for relative in sorted(x86_64_files - arm64_files):
        shutil.copy2(os.path.join(x86_64, relative), os.path.join(out, relative))
    for relative in sorted(arm64_files | x86_64_files):
        if "/Frameworks/" in relative:
            subprocess.run(["codesign", "--force", "--sign", "-", "--timestamp=none", os.path.join(out, relative)],
                           check=True)
    subprocess.run(["codesign", "--force", "--sign", "-", "--timestamp=none", out], check=True)
    print(f"make-universal: {out}, {len(arm64_files & x86_64_files)} Mach-O files arm64 + x86_64, "
          f"{len(unpaired)} of one")


if __name__ == "__main__":
    main()
