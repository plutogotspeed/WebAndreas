# zlib 1.1.3 (vendored)

RenderWare's rtpng links it into the exe with libpng (`Libraries/libpng and zlib`, 7cfe00-7eb5c0). It isn't
decompiled or counted: `tools/libsource.py` compiles these files with RenderWare's compiler (VC6 SP5 with the
Processor Pack) and `config/libraries.csv`'s flags, and `config/libraries/zlib.csv` places their sections. See
`docs/third-party.md`.

- **Upstream:** <https://zlib.net/fossils/zlib-1.1.3.tar.gz>,
  sha256 `cae5847bc0e1cf113d3f70d037400da3e47c2e2b7b1c96b0b08447a5fbb906f4`.
- **Our changes:** none; the files are byte for byte upstream's (and the same as gtasa-android's
  `thirdparty/zlib-1.1.3`).
- **Taken:** the 11 sources the exe has code of (`adler32 crc32 deflate infblock infcodes inffast inflate inftrees
  infutil trees zutil`), the 11 headers they include, and `README` (the licence; it's also at the top of `zlib.h`).
- **Left out:** `compress.c`, `gzio.c` and `uncompr.c` (nothing of them is in the exe), the build scripts and
  makefiles (`configure`, `Makefile*`, `descrip.mms`, `Make_vms.com`), the platform directories (`amiga`, `msdos`,
  `nt`, `os2`), `contrib/`, the example programs (`example.c`, `minigzip.c`, `maketree.c`) and the other
  documentation (`ChangeLog`, `FAQ`, `INDEX`, `algorithm.txt`, `zlib.3`).
- **Licence:** the zlib licence (`README`, `zlib.h`).

`tools/vendor-thirdparty.py` re-creates this directory from the tarball and diffs it.
