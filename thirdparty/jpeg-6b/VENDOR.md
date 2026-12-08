# IJG libjpeg 6b (vendored)

The game links it among its own objects (`Libraries/libjpeg`, 5c26b0-5d0240), compiled as C++. It isn't decompiled
or counted: `tools/libsource.py` compiles these files with the game's compiler (cl 13) and `config/libraries.csv`'s
flags, and `config/libraries/libjpeg.csv` places their sections. See `docs/third-party.md`.

- **Upstream:** <https://www.ijg.org/files/jpegsrc.v6b.tar.gz>,
  sha256 `75c3ec241e9996504fe02a9ed4d12f16b74ade713972f3db9e65ce95cd27e35d`.
- **Our changes:** none; the files are byte for byte upstream's. The configuration and the game's changes are
  `../patches/jpeg-6b/`, which `tools/libsource.py` applies into the checked-in copy `../prepared/jpeg-6b/` that the
  builds compile: `jconfig.h` (6b ships none; Android's,
  recovered from libGTASA.so), `jmorecfg.h.patch` (the configuration), `jerror.c.patch` (the game's one-message table)
  and `jmemnobs.c.patch` (the game's `CMemoryMgr::Malloc`/`Free`). gtasa-android's `thirdparty/jpeg-6b` is these
  files with the same changes applied.
- **Taken:** the 36 library sources the exe has code of, the 10 headers they include and `README` (the licence: its
  "LEGAL ISSUES" section).
- **Left out:** the sources that compile to no code with this configuration (`jcphuff.c`, `jdphuff.c`, `jdmerge.c`,
  `jquant1.c`, `jquant2.c`, `jfdctint.c`, `jfdctfst.c`, `jidctint.c`, `jidctfst.c`, `jidctred.c`), the other memory
  managers (`jmemansi.c`, `jmemname.c`, `jmemdos.c`, `jmemmac.c`, ...), the applications (`cjpeg`, `djpeg`,
  `jpegtran`, `rdjpgcom`, `wrjpgcom`, `rd*`/`wr*`, `cdjpeg*`), the build scripts and makefiles (`configure`,
  `makefile.*`, `jconfig.*`, `ckconfig.c`, `ltconfig`, ...), the test images (`testimg*`, `testorig.jpg`,
  `testprog.jpg`) and the other documentation (`*.doc`, `*.1`, `change.log`).
- **Licence:** the IJG licence (`README`, "LEGAL ISSUES").

`tools/vendor-thirdparty.py` re-creates this directory from the tarball and diffs it.
