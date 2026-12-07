# Vulkan-Headers 1.4.357 (vendored)

The Windows exes' Vulkan renderer (`tools/windows.py`, `tools/windowsrender.py`: RWMBR's rq/vulkan
backend on a `VK_KHR_win32_surface`, #4724) compiles against these headers, and `tools/windowsrender.py` writes
`vk_win32.cpp` from `vulkan_core.h` and `vulkan_win32.h`. On Windows only LunarG's Vulkan SDK has them otherwise:
with these committed, a machine without the SDK builds the Vulkan renderer from a SPIR-V table made elsewhere
(`GTASA_VULKAN_SPIRV_TABLE`, `tools/vkspirv.py`), as the SDK's other part is glslc. They're `windowsrender.py`'s
default; `GTASA_RENDER_INCLUDE` still overrides them. Nothing of them is in the matching builds, and the Linux port
takes its system's (the same version, nixpkgs' `vulkan-headers` 1.4.357) instead. See `docs/third-party.md`.

- **Upstream:** <https://github.com/KhronosGroup/Vulkan-Headers>, tag `v1.4.357`, commit
  `e3b1eec08173d6b825cd3ac88c885a63b621504a`; each file is
  `https://raw.githubusercontent.com/KhronosGroup/Vulkan-Headers/<commit>/<path>`.
- **Our changes:** none; the files are byte for byte upstream's, licence headers included (and the same as nixpkgs'
  vulkan-headers 1.4.357's).
- **Taken:** `include/vulkan/vulkan.h` (what `RQVK.h`, `window_win32.cpp`, `render_check_vulkan.cpp` and
  `diagnostics.cpp` include) and what it includes on Windows with `VK_USE_PLATFORM_WIN32_KHR`: `vk_platform.h`,
  `vulkan_core.h` and `vulkan_win32.h`; the 12 `include/vk_video/` headers `vulkan_core.h` includes (all of that
  folder: the 11 codecs' and `vulkan_video_codecs_common.h`, which they include); and the licence: `LICENSE.md` and `LICENSES/Apache-2.0.txt`, `LICENSES/MIT.txt`.
- **Left out:** the other platforms' headers (`vulkan_xlib.h`, `vulkan_wayland.h`, ...), the C++ bindings
  (`vulkan.hpp`, ...), the registry and the build files.
- **Licence:** `SPDX-License-Identifier: Apache-2.0 OR MIT` in each header (`LICENSE.md`).

sha256:

```
95ad366d23fadf701d355bc45fb8b82ae2d700239471d35d41286ac3b08ff903  LICENSE.md
cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30  LICENSES/Apache-2.0.txt
1ca3502222d967f3be5751c55f6b7ee735b5383909c3b501495f54b216dbf227  LICENSES/MIT.txt
c75c1d324b97d247aef0008024bc7f3adb98c741ab7f66c882ec38fdacc7ee33  vk_video/vulkan_video_codec_av1std.h
7e3a1ce177c12546d410f3179ce1b81f2da7a8eba4f525b29cd563ab4099c0e5  vk_video/vulkan_video_codec_av1std_decode.h
8d166b4543260a38347860443b1a59c7a5e86cdb0d0facaf4c704f667de030e3  vk_video/vulkan_video_codec_av1std_encode.h
fded484cef9f90fbbd089e0647268f36e5f4292179fbc5428a2c9e8d7709bbe9  vk_video/vulkan_video_codec_h264std.h
37b970c3d80536ad1ac074cfe19b58ee03c3075378e02179e1dc5e4351266821  vk_video/vulkan_video_codec_h264std_decode.h
227e092b53c4e7ca1a948ed021704511c1ed16040cd6188ff6703e5ae66db64d  vk_video/vulkan_video_codec_h264std_encode.h
0b81f8986ada015ef2e127449eff9d9634899bb59a0a9277a4054e9ec4416c12  vk_video/vulkan_video_codec_h265std.h
879a0dd370a1b1ad184638906c52bdfe7d80d639fbc5a5baa8b02d7c5b60b147  vk_video/vulkan_video_codec_h265std_decode.h
abb3e72af22e4e0a3dbe5dff7be1b275949388809fb3987830341e8f495ea1c7  vk_video/vulkan_video_codec_h265std_encode.h
0a47125865376a3fe7014b69ff6db9d04e30ebf8c4d15664f1d894649ad5c09d  vk_video/vulkan_video_codec_vp9std.h
1ceb1a8d0e3370e508cf688a6e57dc314cd82186b60f3cef420ea4b1b483865d  vk_video/vulkan_video_codec_vp9std_decode.h
d2e7caa396c521d03d491a269572b1d31b925b5127d22fda14199951ebae89f8  vk_video/vulkan_video_codecs_common.h
a2cd9085c66776845d2524c3b0e73ccf4827ba046aa6f676c4b8ddbed47d6552  vulkan/vk_platform.h
096f50152d0b298d8df84a561a37d8190c8a60af34dff0e2cc8328b24491a640  vulkan/vulkan.h
a7ac0d7e35e77f642c175af5d36729cfdae2d626d2aaa9145c030a42bd44edc6  vulkan/vulkan_core.h
72f0b6de71287d3b04d12235e4f2fef8f343126f85be4963c516d31d5bb4c099  vulkan/vulkan_win32.h
```
