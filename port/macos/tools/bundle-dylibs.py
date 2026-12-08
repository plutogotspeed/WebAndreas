#!/usr/bin/env python3
"""Makes the macOS port's .app self-contained (docs/macos-port.md#the-app): every library its executable loads from
outside the system (Homebrew's SDL2, OpenAL Soft, FFmpeg, libvorbis/libogg and what they load in turn) is copied into
Contents/Frameworks, and each load command that names one is pointed at @rpath/<name>, with the executable's rpath
@executable_path/../Frameworks. Then each copied library and the .app are signed ad hoc (codesign -s -): arm64 macOS
runs no unsigned code, and install_name_tool breaks the signature a library had.

The system's libraries (/usr/lib, /System) stay as they are. --extra adds a library no load command names (one a
library opens with dlopen: sdl2-compat's SDL3), also linked under its unversioned name. --sign-only signs the .app
as it is, copying nothing.

usage: bundle-dylibs.py APP [--extra DYLIB]... [--sign-only]
Needs macOS's otool, install_name_tool and codesign.
"""
import argparse
import os
import shutil
import subprocess
import sys

SYSTEM = ("/usr/lib/", "/System/")


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def load_commands(binary):
    """(the binary's own id or None, the libraries it loads, its rpaths)"""
    ident = None
    libraries, rpaths = [], []
    lines = run("otool", "-l", binary).splitlines()
    for i, line in enumerate(lines):
        line = line.strip()
        if line in ("cmd LC_LOAD_DYLIB", "cmd LC_LOAD_WEAK_DYLIB", "cmd LC_REEXPORT_DYLIB", "cmd LC_ID_DYLIB",
                    "cmd LC_RPATH"):
            for follow in lines[i + 1:i + 4]:
                follow = follow.strip()
                if follow.startswith("name ") or follow.startswith("path "):
                    value = follow.split(" ", 1)[1].rsplit(" (offset", 1)[0]
                    if line == "cmd LC_ID_DYLIB":
                        ident = value
                    elif line == "cmd LC_RPATH":
                        rpaths.append(value)
                    else:
                        libraries.append(value)
                    break
    return ident, libraries, rpaths


def resolve(name, binary, rpaths, executable):
    """A load command's path as a file, or None"""
    if name.startswith("@rpath/"):
        for rpath in rpaths:
            path = resolve(rpath + name[len("@rpath"):], binary, [], executable)
            if path:
                return path
        return None
    if name.startswith("@loader_path/"):
        name = os.path.join(os.path.dirname(binary), name[len("@loader_path/"):])
    elif name.startswith("@executable_path/"):
        name = os.path.join(os.path.dirname(executable), name[len("@executable_path/"):])
    return os.path.realpath(name) if os.path.exists(name) else None


def sign(path):
    run("codesign", "--force", "--sign", "-", "--timestamp=none", path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("app")
    parser.add_argument("--extra", action="append", default=[])
    parser.add_argument("--sign-only", action="store_true")
    args = parser.parse_args()

    app = os.path.abspath(args.app)
    with open(os.path.join(app, "Contents", "Info.plist"), "rb") as f:
        plist = f.read().decode()
    executable_name = plist.split("<key>CFBundleExecutable</key>", 1)[1].split("<string>", 1)[1].split("<", 1)[0]
    executable = os.path.join(app, "Contents", "MacOS", executable_name)
    frameworks = os.path.join(app, "Contents", "Frameworks")

    if args.sign_only:
        sign(app)
        return

    os.makedirs(frameworks, exist_ok=True)
    copied = {}  # a source file's real path -> its name in Frameworks
    queue = [(executable, None)]
    for extra in args.extra:
        queue.append((None, os.path.realpath(extra)))
    while queue:
        binary, source = queue.pop()
        if binary is None:  # an --extra library: copied, then looked into like the others
            name = os.path.basename(source)
            if source in copied:
                continue
            target = os.path.join(frameworks, name)
            shutil.copyfile(source, target)
            os.chmod(target, 0o755)
            copied[source] = name
            run("install_name_tool", "-id", "@rpath/" + name, target)
            queue.append((target, None))
            continue
        _, libraries, rpaths = load_commands(binary)
        for library in libraries:
            if library.startswith(SYSTEM):
                continue
            path = resolve(library, binary, rpaths, executable)
            if path is None:
                if library.startswith("@rpath/") and os.path.exists(os.path.join(frameworks, library[7:])):
                    continue  # already pointed at Frameworks
                sys.exit(f"bundle-dylibs: {binary} loads {library}, which isn't found")
            if path.startswith(frameworks + os.sep):
                continue
            # the name it loads it by: an install name's file name (libSDL2-2.0.0.dylib), not the real file's
            name = os.path.basename(library)
            if path not in copied:
                target = os.path.join(frameworks, name)
                shutil.copyfile(path, target)
                os.chmod(target, 0o755)
                copied[path] = name
                run("install_name_tool", "-id", "@rpath/" + name, target)
                queue.append((target, None))
            run("install_name_tool", "-change", library, "@rpath/" + copied[path], binary)
        if binary != executable:
            # each library finds the others next to itself
            if "@loader_path" not in rpaths:
                run("install_name_tool", "-add_rpath", "@loader_path", binary)
    _, _, rpaths = load_commands(executable)
    if "@executable_path/../Frameworks" not in rpaths:
        run("install_name_tool", "-add_rpath", "@executable_path/../Frameworks", executable)

    # an --extra library is also linked under its unversioned name (libSDL3.0.dylib as libSDL3.dylib): dlopen looks
    # for that one (sdl2-compat asks for libSDL3.dylib next to itself)
    for extra in args.extra:
        name = copied[os.path.realpath(extra)]
        plain = name.split(".")[0] + ".dylib"
        link = os.path.join(frameworks, plain)
        if plain != name and not os.path.lexists(link):
            os.symlink(name, link)

    for name in sorted(set(copied.values())):
        sign(os.path.join(frameworks, name))
    sign(app)
    print(f"bundle-dylibs: {len(copied)} libraries in {os.path.relpath(frameworks, os.path.dirname(app))}: "
          + ", ".join(sorted(set(copied.values()))))


if __name__ == "__main__":
    main()
