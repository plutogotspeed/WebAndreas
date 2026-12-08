# Khronos GL ES 2 and EGL headers (vendored)

The Windows exes' OpenGL renderer (`tools/windows.py`, `tools/windowsrender.py`: RWMBR's GL ES 2
render queue on WGL, #4713) compiles against these headers, and `tools/windowsrender.py` writes `gl_win32.cpp` from
`GLES2/gl2.h`. Neither LLVM's Windows installer nor the Vulkan SDK has them, so they're committed here and are
`windowsrender.py`'s default; `GTASA_RENDER_INCLUDE` still overrides them. Nothing of them is in the matching builds,
and the Linux port takes its system's (libglvnd's) instead. See `docs/third-party.md`.

- **Upstream:** the Khronos registries, each pinned to a commit:
  - OpenGL-Registry <https://github.com/KhronosGroup/OpenGL-Registry>, commit
    `6af574a14089ccfee87efe230ebcdd8742859813` (2026-10-06): `api/GLES2/gl2.h`, `gl2platform.h`, `gl2ext.h`.
  - EGL-Registry <https://github.com/KhronosGroup/EGL-Registry>, commit
    `aa39a34729e6d20b0b982e279c351976a5c91075` (2026-11-23): `api/EGL/egl.h`, `eglplatform.h`, `api/KHR/khrplatform.h`.

  Each file is `https://raw.githubusercontent.com/KhronosGroup/<registry>/<commit>/api/<folder>/<file>`.
- **Our changes:** none; the files are byte for byte upstream's, licence headers included.
- **Taken:** the headers `port/linux/renderer` includes for the GL ES 2 backend (`RQES2.h`: `GLES2/gl2.h`,
  `GLES2/gl2ext.h`, `EGL/egl.h`; `glue/rwmbr_gl.cpp`: `GLES2/gl2.h`) and the ones they include (`GLES2/gl2platform.h`,
  `EGL/eglplatform.h`, `KHR/khrplatform.h`). No GLES3 header is included anywhere.
- **Licence:** per file, in its header: `gl2.h` and `gl2ext.h` are `SPDX-License-Identifier: MIT`; `gl2platform.h`,
  `egl.h` and `eglplatform.h` are `Apache-2.0`; `khrplatform.h` has Khronos' MIT-style licence written out. The
  registries ship no licence text files, so `LICENSES/` has the two licences' texts as Vulkan-Headers has them
  (commit `e3b1eec08173d6b825cd3ac88c885a63b621504a`, `LICENSES/Apache-2.0.txt` and `MIT.txt`).

sha256:

```
a7c24c828bf2e1a4dfe6511b4f4812b948a285eb54787074015896976d4da076  EGL/egl.h
25b5391655effcf363a38fa00c3154f356a3eab3d35dc067847875513cf1e441  EGL/eglplatform.h
ba5e8e1755642efeb2d0f34b4cfe261cdbf6471e7763a40c7de10dff4c3c4921  GLES2/gl2.h
9afc725e9dda7c8b476e7337e75b22fa660ed462c169e203ec28c10e62f91f4c  GLES2/gl2ext.h
f5da0747540a50be5f44aad264aae45bdf157a192c40f17487dd9a2f99c71b6c  GLES2/gl2platform.h
7b1e01aaa7ad8f6fc34b5c7bdf79ebf5189bb09e2c4d2e79fc5d350623d11e83  KHR/khrplatform.h
cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30  LICENSES/Apache-2.0.txt
1ca3502222d967f3be5751c55f6b7ee735b5383909c3b501495f54b216dbf227  LICENSES/MIT.txt
```
