# libpng 1.0.12 (vendored)

RenderWare's rtpng links it into the exe (`Libraries/libpng and zlib`, 7cfe00-7eb5c0). It isn't decompiled or
counted: `tools/libsource.py` compiles these files with RenderWare's compiler (VC6 SP5 with the Processor Pack),
`config/libraries.csv`'s flags and zlib's headers from `../zlib-1.1.3`, and `config/libraries/libpng.csv` places
their sections. See `docs/third-party.md`.

- **Upstream:** <https://downloads.sourceforge.net/project/libpng/libpng10/older-releases/1.0.12/libpng-1.0.12.tar.gz>,
  sha256 `e2ba46d58e7a1a7034d01a27da8ac1d189ae3fb233dbf06f0cf00e4d5d33645f` (md5
  `3329b745968e41f6f9e55a4d04a4964c`, the one SourceForge publishes).
- **Our changes:** none; the files are byte for byte upstream's. RenderWare's change, its float to int conversion
  (`int32fromreal`) in 9 functions, is `../patches/libpng-1.0.12/`: `pngrwreal.h` and five diffs, which
  `tools/libsource.py` applies into the checked-in copy `../prepared/libpng-1.0.12/` that the builds compile. `png.c.patch` takes out `png_mmx_support`, which 1.0.12's png.c defines
  unless an assembler filter is built: RenderWare's png.obj hasn't it (its code ends with `png_access_version_number`
  at 7d34e0, and pngerror.obj's `png_error` follows at 7d34f0), though its `pngrutil.c` keeps the C filters.
- **Taken:** the 14 sources the exe has code of (`png pngerror pngget pngmem pngread pngrio pngrtran pngrutil pngset
  pngtrans pngwio pngwrite pngwtran pngwutil`), the headers they include (`png.h`, `pngconf.h`) and `LICENSE`.
- **Left out:** `pngpread.c` (progressive reading, built with `PNG_NO_PROGRESSIVE_READ`), the assembler filter code
  (`pnggccrd.c`, `pngvcrd.c`, `pngasmrd.h`), `pngtest.c`, `example.c`, `contrib/`, `projects/`, `scripts/` (the build
  scripts and makefiles), `configure`, the test images and the other documentation (`ANNOUNCE`, `CHANGES`, `INSTALL`,
  `KNOWNBUG`, `README`, `TODO`, `Y2KINFO`, `libpng.txt`, the man pages).
- **Licence:** the libpng licence (`LICENSE`, also in `png.h`).

`tools/vendor-thirdparty.py` re-creates this directory from the tarball and diffs it.
