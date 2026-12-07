#!/usr/bin/env python3
"""The Windows builds' prebuilt libraries: downloads them from their publishers, checks each against its sha256 and
unpacks what the builds read into build/windows-libs/ (gitignored, like build/). The same on Windows, Linux and
macOS: only Python's standard library.

usage: windows_libs.py [--check]

tools/windows.py runs it, and so does a Visual Studio build of ide/vs2025 (its projects read build/windows-libs/):
run it once before opening the solution. --check only says whether build/windows-libs/ is complete.

- D3DX9 (Microsoft.DXSDK.D3DX, nuget.org, signed by Microsoft): the June 2010 DirectX SDK's D3DX headers, d3dx9.lib
  and D3DX9_43.dll for x86 and x64. RenderWare's D3D9 driver assembles its vertex shaders with D3DXAssembleShader.
- OpenAL Soft 1.25.2's Windows binaries (openal-soft.org, LGPL-2.1-or-later; the GitHub release's file): headers,
  import libraries and soft_oal.dll, which the game loads as OpenAL32.dll, for x86 and x64. The audio device is
  port/linux/audio/dsound_openal.cpp, DirectSound 8 and EAX 4.0 on OpenAL Soft and EFX.
- FFmpeg (LGPL, shared): the user tracks' decoders (port/linux/audio/usertracks_ffmpeg.cpp). x64: FFmpeg 8.1.4 from
  BtbN's FFmpeg-Builds; x86: FFmpeg 6.0 from sudo-nautilus/FFmpeg-Builds-Win32 (BtbN's scripts for 32-bit Windows,
  which BtbN doesn't publish: the last build, of 2023-05-29). Only avformat, avcodec, avutil and swresample.

Each archive's licence files go beside its libraries, for the releases to ship with the DLLs.
"""
import hashlib
import os
import shutil
import sys
import time
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "build", "windows-libs")
DOWNLOADS = os.path.join(OUT, "downloads")

# name: (url, sha256, {path in the archive (a folder ends with /): path under OUT/name})
LIBRARIES = {
    "d3dx": (
        "https://api.nuget.org/v3-flatcontainer/microsoft.dxsdk.d3dx/9.29.952.8/microsoft.dxsdk.d3dx.9.29.952.8.nupkg",
        "ead0906ae8a26c18a7525da7490127a2110f7c58f18293738283e30e97c6ea4b",
        {"build/native/include/": "include/",
         "build/native/release/lib/x86/d3dx9.lib": "lib/x86/d3dx9.lib",
         "build/native/release/lib/x64/d3dx9.lib": "lib/x64/d3dx9.lib",
         "build/native/release/bin/x86/D3DX9_43.dll": "bin/x86/D3DX9_43.dll",
         "build/native/release/bin/x64/D3DX9_43.dll": "bin/x64/D3DX9_43.dll",
         "LICENSE.txt": "LICENSE.txt", "NOTICE.md": "NOTICE.md"}),
    "openal-soft": (
        "https://openal-soft.org/openal-binaries/openal-soft-1.25.2-bin.zip",
        "67a0c4b800bd860c93c04f38caf8cbe4875f9c84700ac430efc451f70e265434",
        {"openal-soft-1.25.2-bin/include/AL/": "include/AL/",
         "openal-soft-1.25.2-bin/libs/Win32/OpenAL32.lib": "lib/x86/OpenAL32.lib",
         "openal-soft-1.25.2-bin/libs/Win64/OpenAL32.lib": "lib/x64/OpenAL32.lib",
         "openal-soft-1.25.2-bin/bin/Win32/soft_oal.dll": "bin/x86/OpenAL32.dll",
         "openal-soft-1.25.2-bin/bin/Win64/soft_oal.dll": "bin/x64/OpenAL32.dll",
         "openal-soft-1.25.2-bin/COPYING": "COPYING", "openal-soft-1.25.2-bin/LICENSE-pffft": "LICENSE-pffft",
         "openal-soft-1.25.2-bin/readme.txt": "readme.txt"}),
    "ffmpeg-x64": (
        "https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-12-02-15-56/"
        "ffmpeg-n8.1.4-win64-lgpl-shared-8.1.zip",
        "0bb240b7edbdc115c647ae84164180412c0efa47fadffd2ba4ab70119f7d8bbd",
        dict({f"ffmpeg-n8.1.4-win64-lgpl-shared-8.1/include/lib{name}/": f"include/lib{name}/"
              for name in ("avformat", "avcodec", "avutil", "swresample")},
             **{f"ffmpeg-n8.1.4-win64-lgpl-shared-8.1/lib/{name}.lib": f"lib/{name}.lib"
                for name in ("avformat", "avcodec", "avutil", "swresample")},
             **{f"ffmpeg-n8.1.4-win64-lgpl-shared-8.1/bin/{name}": f"bin/{name}"
                for name in ("avformat-62.dll", "avcodec-62.dll", "avutil-60.dll", "swresample-6.dll")},
             **{"ffmpeg-n8.1.4-win64-lgpl-shared-8.1/LICENSE.txt": "LICENSE.txt"})),
    "ffmpeg-x86": (
        "https://github.com/sudo-nautilus/FFmpeg-Builds-Win32/releases/download/latest/"
        "ffmpeg-n6.0-latest-win32-lgpl-shared-6.0.zip",
        "acb272b24862f938aebcca6c8e51b9739ea619e96cba5da89b831b1e64442552",
        dict({f"ffmpeg-n6.0-latest-win32-lgpl-shared-6.0/include/lib{name}/": f"include/lib{name}/"
              for name in ("avformat", "avcodec", "avutil", "swresample")},
             **{f"ffmpeg-n6.0-latest-win32-lgpl-shared-6.0/lib/{name}.lib": f"lib/{name}.lib"
                for name in ("avformat", "avcodec", "avutil", "swresample")},
             **{f"ffmpeg-n6.0-latest-win32-lgpl-shared-6.0/bin/{name}": f"bin/{name}"
                for name in ("avformat-60.dll", "avcodec-60.dll", "avutil-58.dll", "swresample-4.dll")},
             **{"ffmpeg-n6.0-latest-win32-lgpl-shared-6.0/LICENSE.txt": "LICENSE.txt"})),
}
TRIES = 5


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def download(url, wanted, path):
    if os.path.isfile(path) and sha256(path) == wanted:
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    part = path + ".part"
    for attempt in range(1, TRIES + 1):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "sa_modern-windows-libs"})
            with urllib.request.urlopen(request, timeout=120) as response, open(part, "wb") as f:
                shutil.copyfileobj(response, f)
            break
        except OSError as error:
            if attempt == TRIES:
                sys.exit(f"{url}: {error}")
            time.sleep(5 * attempt)
    found = sha256(part)
    if found != wanted:
        os.remove(part)
        sys.exit(f"{url}: its sha256 is {found}, not {wanted}")
    os.replace(part, path)


def stamp(name):
    return os.path.join(OUT, name, ".sha256")


def complete(name):
    path = stamp(name)
    return os.path.isfile(path) and open(path).read().strip() == LIBRARIES[name][1]


def unpack(name):
    url, wanted, members = LIBRARIES[name]
    archive = os.path.join(DOWNLOADS, url.rsplit("/", 1)[1])
    download(url, wanted, archive)
    target = os.path.join(OUT, name)
    shutil.rmtree(target, ignore_errors=True)
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        for source, dest in members.items():
            chosen = [n for n in names if n.startswith(source) and not n.endswith("/")] if source.endswith("/") \
                else [source]
            if not chosen or chosen[0] not in names:
                sys.exit(f"{os.path.basename(archive)} has no {source}")
            for member in chosen:
                out = os.path.join(target, *(dest + member[len(source):] if source.endswith("/") else dest).split("/"))
                os.makedirs(os.path.dirname(out), exist_ok=True)
                with z.open(member) as src, open(out, "wb") as f:
                    shutil.copyfileobj(src, f)
    with open(stamp(name), "w") as f:
        f.write(wanted + "\n")


def ensure(quiet=False):
    """Fetches and unpacks whatever isn't there yet. Gives OUT."""
    for name in LIBRARIES:
        if not complete(name):
            if not quiet:
                print(f"windows-libs: {name}")
            unpack(name)
    return OUT


def main():
    if "--check" in sys.argv[1:]:
        missing = [name for name in LIBRARIES if not complete(name)]
        print("build/windows-libs: " + ("complete" if not missing else "missing " + " ".join(missing)))
        return 1 if missing else 0
    ensure()
    print(f"build/windows-libs: {', '.join(LIBRARIES)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
