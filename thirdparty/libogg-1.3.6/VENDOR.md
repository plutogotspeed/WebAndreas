# libogg 1.3.6 (vendored)

The IDE projects' Normal configuration (`ide/README.md`, #4835) links Ogg Vorbis as static libraries of the solution,
`libogg` and `libvorbis`, for Win32 and x64: the game's own Ogg Vorbis (the 1.0.1 win32 SDK's `vorbisfile.lib`, in
`deps/`) is a 32-bit import library of `vorbisFile.dll`. Nothing of it is in the matching builds, and the Linux port
takes its system's libogg instead. See `docs/third-party.md`.

- **Upstream:** <https://downloads.xiph.org/releases/ogg/libogg-1.3.6.tar.gz> (Xiph's release of 16 June 2025, also
  <https://github.com/xiph/ogg/releases/tag/v1.3.6>), sha256
  `83e6704730683d004d20e21b8f7f55dcb3383cdf84c0daedf30bde175f774638`, as Xiph's `SHA256SUMS` and GitHub's release
  digest give it.
- **Our changes:** none; the files are byte for byte upstream's.
- **Taken:** the library's two sources (`src/bitwise.c`, `src/framing.c`), the headers they include (`src/crctable.h`,
  `include/ogg/ogg.h`, `include/ogg/os_types.h`) and `COPYING` (the licence). With Visual C++ `os_types.h` defines the
  types itself, so the `config_types.h` that `configure` writes isn't needed.
- **Left out:** the build systems (`configure`, `Makefile*`, `CMakeLists.txt`, `win32/`, `macosx/`), `config.h.in`,
  `include/ogg/config_types.h.in`, the documentation and the tests.
- **Licence:** BSD-3-Clause (`COPYING`).

`tools/vendor-thirdparty.py` re-creates this directory from the tarball and diffs it.
