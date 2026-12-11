# The web port's build (wasm32, Emscripten): a separate effort from the matching build, the IDE solutions and the
# Linux port (docs/web-port.md). src/ is shared with the matching build, which compiles it with cl 13 and VC6 and
# holds both exes to their sha256, so nothing here changes what that build sees: this file alone is the web port's
# switch, and the Win32/DirectX stand-in headers of port/linux/include/ are only on this build's search path.
#
# Phase 1 (docs/web-port.md#phases): the tree under Emscripten's clang, with the null renderer, the null audio device,
# no movies and the headless window, linked into gta_sa.wasm and run under node. The platform layer is the Linux
# port's, file for file, and takes PLATFORM_LINUX exactly as the Linux build does: it is a POSIX platform layer, and
# wasm has no platform code of its own yet (no SDL2 window, no GL context: phases 2 and 3).
#   emcmake cmake -S port/web -B build/web -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
#   cmake --build build/web
#   node port/web/tools/run-node.js "<the game's folder>" --frames 3000
# The artifact is a factory (-sMODULARIZE), not a program: run with node, it needs the runner, which passes the game's
# folder and arguments. Started directly it would load, call main with no arguments and report success.
cmake_minimum_required(VERSION 3.20)
project(gtasa-web C CXX)

# The link stays -O1 (see target_link_options below: at -O2 emscripten runs binaryen's post-link pass, and binaryen 134
# as emsdk 7.0.2 ships it crashes on this 34 MB module). The objects are also built at -O1: the earlier -O2 objects
# exposed undefined behavior in this 2004 code (access violations under load), and -O1's code is what most of this
# module's speed is anyway.
add_compile_options(-O1)

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
get_filename_component(LINUX_PORT ${ROOT}/port/linux ABSOLUTE)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Which runtime this build is (docs/web-port.md#phases): node on the host's own file system (phase 1), or the browser
# (phases 2-3), where the module is a Web Worker, the game's folder is served over HTTP, and the renderer draws on the
# page's canvas through WebGL 2.
option(GTASA_WEB_NODERAWFS "Read the game's folder from node's own file system (node only, phase 1)" ON)
option(GTASA_WEB_BROWSER "The browser build (phases 2-3): the module in a Web Worker, the game's folder over HTTP, WebGL 2 on the page's canvas" OFF)

if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "port/web is Emscripten's: configure it with emcmake (docs/web-port.md#phases)")
endif()

# RenderWare 3.6's public headers: sa_modern carries them in src/RenderWare/include (docs/renderware-headers.md)
set(GTASA_RW_INCLUDE "${ROOT}/src/RenderWare/include" CACHE PATH "RenderWare 3.6 public headers")
if(NOT EXISTS "${GTASA_RW_INCLUDE}/rwcore.h")
  message(FATAL_ERROR "No rwcore.h in GTASA_RW_INCLUDE (${GTASA_RW_INCLUDE})")
endif()

include(${LINUX_PORT}/platform-units.cmake)

# The audio device (phase 4, docs/web-port.md#audio): in the browser, PC's DirectSound units (AEAudioHardwarePC,
# AEAudioChannel, AEStaticChannel_PC, AEStreamingChannel, AESmoothFadeThread) are compiled as they are on the Linux
# port's subset (audio/dsound_openal.cpp), which under GTA_PORT_WEB feeds Emscripten's OpenAL in chunks; the node
# build has no device and keeps the null one (stubs/audio_null.cpp, nothing sounds)
set(AUDIO_SOURCE ${LINUX_PORT}/stubs/audio_null.cpp)
# The browser also decodes its streamed Vorbis tracks: the tree has no libvorbis for wasm, so port/web/thirdparty/
# vorbis_stb.c puts the vorbisfile subset PC calls on stb_vorbis. The node build keeps the Linux port's null stub.
set(VORBIS_SOURCE ${LINUX_PORT}/stubs/vorbis_null.c)
if(GTASA_WEB_BROWSER)
  list(REMOVE_ITEM GTASA_PLATFORM_UNITS ${GTASA_AUDIO_DEVICE_UNITS})
  set(AUDIO_SOURCE ${LINUX_PORT}/audio/dsound_webaudio.cpp)
  set(VORBIS_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/vorbis_stb.c)
endif()

file(GLOB_RECURSE GAME_SOURCES RELATIVE ${ROOT} CONFIGURE_DEPENDS ${ROOT}/src/Game/*.cpp ${ROOT}/src/Game/*.c)
file(GLOB_RECURSE RW_SOURCES RELATIVE ${ROOT} CONFIGURE_DEPENDS ${ROOT}/src/RenderWare/*.c)
foreach(list GAME_SOURCES RW_SOURCES)
  set(kept)
  foreach(source ${${list}})
    list(FIND GTASA_PLATFORM_UNITS ${source} index)
    if(index EQUAL -1)
      list(APPEND kept ${ROOT}/${source})
    endif()
  endforeach()
  set(${list} ${kept})
endforeach()

# the web port's own stand-ins first (vorbis/vorbisfile.h: its sources are in neither deps/ nor thirdparty/), then the
# Linux port's Win32/DirectX ones
set(WEB_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(PORT_INCLUDE ${LINUX_PORT}/include)
add_library(gtasa_web_flags INTERFACE)
target_include_directories(gtasa_web_flags SYSTEM INTERFACE ${WEB_INCLUDE})
# PLATFORM_LINUX: the POSIX platform layer's code in src/ takes it (the DirectX GUID guards). GTA_PORT: the
# portable, architecture-dependent forms #4421 puts under it, and the three teardown fixes wasm needs
# (docs/web-port.md#running-it-found-three-bugs-in-renderwares-teardown).
target_compile_definitions(gtasa_web_flags INTERFACE PLATFORM_LINUX GTA_PORT GTA_PORT_TEARDOWN NONMATCHING NOASM)
target_compile_options(gtasa_web_flags INTERFACE
  -fno-strict-aliasing
  # the stand-ins go ahead of the system's, and the compat header ahead of everything (quoted: a checkout may sit in a
  # folder with spaces, and SHELL: splits on them)
  "SHELL:-isystem \"${PORT_INCLUDE}\"" "SHELL:-include \"${PORT_INCLUDE}/gtasa_linux_compat.h\""
  # cl 13's C++ is C++98's
  $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++98 -fno-exceptions -fno-rtti>
  $<$<COMPILE_LANGUAGE:C>:-std=gnu99>
  # MSVC takes narrowing in braces (skeleton.cpp's key tables, clouds.cpp's RwRGBA, garages.cpp's case -2)
  $<$<COMPILE_LANGUAGE:CXX>:-Wno-narrowing>
  # cl 13 parses a template's body at its instantiation (TaskSeekEntity.h); cl returns what's in eax from a function
  # that ends without a return (AEVorbisDecoder.cpp's vorbisCloseCB): both are clang flags the Linux port needs too
  $<$<COMPILE_LANGUAGE:CXX>:-fdelayed-template-parsing -fno-strict-return>
  # printf of a string variable is the game's text (PedAttractor.cpp, PedIntelligence.cpp)
  -Wno-format-security -pthread)
target_include_directories(gtasa_web_flags INTERFACE ${ROOT}/src)
target_include_directories(gtasa_web_flags SYSTEM INTERFACE ${GTASA_RW_INCLUDE})

# cl looks for a quoted include in the folders of every file open: here it's the source's own folder
function(gtasa_quote_folders)
  foreach(source ${ARGN})
    get_filename_component(folder ${source} DIRECTORY)
    set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS -iquote "${folder}")
  endforeach()
endfunction()
gtasa_quote_folders(${GAME_SOURCES} ${RW_SOURCES})

# the game's C++ is char-unsigned (build.py's /J) and gets the precompiled header's text forced in, as cl's /FI
set(GAME_CXX_OPTIONS -funsigned-char -include "${ROOT}/src/Game/precompiled.h"
    -include "${CMAKE_CURRENT_SOURCE_DIR}/hud_aspect_fix.h")
foreach(source ${GAME_SOURCES})
  if(source MATCHES "/src/Game/")
    if(source MATCHES "\\.cpp$")
      set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS ${GAME_CXX_OPTIONS})
    else()
      set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS -funsigned-char)
    endif()
  endif()
endforeach()

add_library(gtasa_game OBJECT ${GAME_SOURCES})
target_link_libraries(gtasa_game PRIVATE gtasa_web_flags)
add_library(gtasa_renderware OBJECT ${RW_SOURCES})
target_link_libraries(gtasa_renderware PRIVATE gtasa_web_flags)


# The game's third-party libraries from thirdparty/, with the game's patches as tools/libsource.py applies them: the
# Linux port's tools/thirdparty.py writes them out (it is only Python, and the patches are the matching build's)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(THIRDPARTY_OUT ${CMAKE_CURRENT_BINARY_DIR}/thirdparty)
execute_process(COMMAND ${Python3_EXECUTABLE} ${LINUX_PORT}/tools/thirdparty.py ${THIRDPARTY_OUT}
                RESULT_VARIABLE thirdparty_result)
if(NOT thirdparty_result EQUAL 0)
  message(FATAL_ERROR "tools/thirdparty.py failed (${thirdparty_result})")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${LINUX_PORT}/tools/thirdparty.py
             ${LINUX_PORT}/thirdparty/pngrwreal.h)
file(GLOB JPEG_SOURCES ${THIRDPARTY_OUT}/jpeg-6b/j*.c)
list(FILTER JPEG_SOURCES EXCLUDE REGEX "/(jmemansi|jmemdos|jmemmac|jmemname)\\.c$")
file(GLOB ZLIB_SOURCES ${THIRDPARTY_OUT}/zlib-1.1.3/*.c)
file(GLOB PNG_SOURCES ${THIRDPARTY_OUT}/libpng-1.0.12/png*.c)
set_source_files_properties(${JPEG_SOURCES} PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-funsigned-char")
add_library(gtasa_thirdparty OBJECT ${JPEG_SOURCES} ${ZLIB_SOURCES} ${PNG_SOURCES})
target_link_libraries(gtasa_thirdparty PRIVATE gtasa_web_flags)
target_include_directories(gtasa_thirdparty PRIVATE ${THIRDPARTY_OUT}/zlib-1.1.3)
target_compile_definitions(gtasa_thirdparty PRIVATE PNG_USER_MEM_SUPPORTED PNG_NO_STDIO PNG_NO_PROGRESSIVE_READ
                           PNG_NO_WRITE_tIME)
target_compile_options(gtasa_thirdparty PRIVATE -w)

# Lua 5.1 for the MoonLoader-compatible runtime (port/linux/platform/web_moonloader.cpp): MoonLoader scripts are Lua,
# and their game-facing API can be rebuilt on this decompilation; only the Windows moonloader.asi shell cannot run.
file(GLOB LUA_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/lua/*.c)
add_library(gtasa_lua OBJECT ${LUA_SOURCES})
target_include_directories(gtasa_lua PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/lua)
target_compile_options(gtasa_lua PRIVATE -w -std=gnu99 -pthread)

# Dear ImGui and its OpenGL3 renderer, drawing into the game's WebGL 2 context before the canvas commit. The Lua
# MoonLoader layer will provide the widgets; this object library is the renderer and frame plumbing.
set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/imgui)
add_library(gtasa_imgui OBJECT
  ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
  ${LINUX_PORT}/platform/web_imgui.cpp ${LINUX_PORT}/platform/web_imgui_lua.cpp)
target_include_directories(gtasa_imgui PRIVATE ${IMGUI_DIR} ${IMGUI_DIR}/backends
                           ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/lua ${LINUX_PORT}/platform)
target_compile_definitions(gtasa_imgui PRIVATE IMGUI_IMPL_OPENGL_ES2)
target_compile_options(gtasa_imgui PRIVATE -w -std=gnu++11 -pthread)

# The renderer (phase 3, docs/web-port.md#it-renders-2026-12-05-phase-3): the Linux port's renderer/ — Android's RWMBR GL ES 2 driver
# (driver/mbr, rq, rq/es2, gl2toes2), its world and Im3D pipelines (world/pipe/p2/mbr, src/pipe/p2/mbr), its skin2 and
# matfx pipelines (plugin/skin2/mbr, plugin/matfx/mbr) and PC's custom building/car pipelines (renderer/pipes/) — on
# PC's RenderWare 3.6 core, linked into the module and drawing through Emscripten's WebGL 2 on the page's canvas
# (platform/window_webgl.cpp: the GL context, the swap, the video mode). The node build has no display, so it keeps
# the null device.
set(WINDOW_SOURCE ${LINUX_PORT}/platform/window_null.cpp)
set(RENDER_SOURCE ${LINUX_PORT}/stubs/render_null.cpp)
set(RENDERER_OBJECTS)
if(GTASA_WEB_BROWSER)
  # the browser's own switch: RenderQueue runs on the module's thread, which owns the GL context (rq/RenderQueue.cpp)
  target_compile_definitions(gtasa_web_flags INTERFACE GTA_PORT_WEB)
  set(RENDERER_DIR ${LINUX_PORT}/renderer)
  set(RQ_DIR ${RENDERER_DIR}/RWMBR/SDK/rq)
  file(GLOB RQ_GLES2_SOURCES ${RQ_DIR}/es2/*.cpp)
  list(REMOVE_ITEM RQ_GLES2_SOURCES ${RQ_DIR}/es2/RQES2ShaderBuilder.cpp)
  list(APPEND RQ_GLES2_SOURCES ${RENDERER_DIR}/glue/rwmbr_gl.cpp)
  file(GLOB RENDERER_SOURCES ${RENDERER_DIR}/RWMBR/SDK/driver/mbr/*.cpp ${RQ_DIR}/*.cpp
       ${RQ_DIR}/es2/RQES2ShaderBuilder.cpp ${RENDERER_DIR}/RWMBR/SDK/gl2toes2/*.cpp
       ${RENDERER_DIR}/RWMBR/SDK/world/pipe/p2/mbr/*.cpp ${RENDERER_DIR}/RWMBR/SDK/src/pipe/p2/mbr/*.cpp
       ${RENDERER_DIR}/RWMBR/SDK/plugin/skin2/mbr/*.cpp ${RENDERER_DIR}/RWMBR/SDK/plugin/matfx/mbr/*.cpp
       ${RENDERER_DIR}/glue/*.cpp)
  list(REMOVE_ITEM RENDERER_SOURCES ${RQ_DIR}/RQBackendTable.cpp ${RQ_DIR}/RQBackend.cpp ${RQ_GLES2_SOURCES})
  add_library(gtasa_renderer OBJECT ${RENDERER_SOURCES})
  target_link_libraries(gtasa_renderer PRIVATE gtasa_web_flags)
  target_include_directories(gtasa_renderer PRIVATE ${RENDERER_DIR} ${ROOT}/src/Game ${ROOT}/src/RenderWare
                             ${CMAKE_CURRENT_BINARY_DIR}/rq)
  # RWMBR's C++ is newer than the game's (C++11: sizeof of a member) and warns a lot on PC's headers; as source
  # options they come after gtasa_web_flags' -std=gnu++98
  set_source_files_properties(${RENDERER_SOURCES} PROPERTIES COMPILE_OPTIONS "-std=gnu++11;-w")
  set_property(SOURCE ${RENDERER_DIR}/RWMBR/SDK/gl2toes2/ImplShaderCache.cpp APPEND PROPERTY COMPILE_OPTIONS
               ${GAME_CXX_OPTIONS})

  # One backend, GL ES 2 (rq/es2) + its glue, compiled as a set like the Linux port's single Metal backend: no symbol
  # renaming, the dispatcher is built with RQ_SINGLE_BACKEND, and rq_backends.h names the one linked.
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/rq)
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/rq/rq_backends.h
       "// written by port/web/CMakeLists.txt: the render queue backends linked in (rq/RQBackend.h)\n#define GTASA_RQ_BACKENDS RQ_BACKEND(\"gles2\", )\n")
  add_library(gtasa_rq_dispatch OBJECT ${RQ_DIR}/RQBackend.cpp)
  target_link_libraries(gtasa_rq_dispatch PRIVATE gtasa_web_flags)
  target_include_directories(gtasa_rq_dispatch PRIVATE ${RENDERER_DIR} ${CMAKE_CURRENT_BINARY_DIR}/rq)
  target_compile_definitions(gtasa_rq_dispatch PRIVATE RQ_SINGLE_BACKEND)
  set_source_files_properties(${RQ_DIR}/RQBackend.cpp PROPERTIES COMPILE_OPTIONS "-std=gnu++11;-w")
  add_library(gtasa_rq_gles2 OBJECT ${RQ_GLES2_SOURCES} ${RQ_DIR}/RQBackendTable.cpp)
  target_link_libraries(gtasa_rq_gles2 PRIVATE gtasa_web_flags)
  target_include_directories(gtasa_rq_gles2 PRIVATE ${RENDERER_DIR} ${ROOT}/src/Game ${ROOT}/src/RenderWare
                             ${CMAKE_CURRENT_BINARY_DIR}/rq)
  target_compile_definitions(gtasa_rq_gles2 PRIVATE "RQ_BACKEND_DESCRIPTION=\"GL ES 2 (rq/es2)\""
                             RQ_BACKEND_VULKAN_WINDOW=0)
  set_source_files_properties(${RQ_GLES2_SOURCES} ${RQ_DIR}/RQBackendTable.cpp PROPERTIES COMPILE_OPTIONS
                              "-std=gnu++11;-w")

  # PC's custom pipelines (src/Game/Pipes/MBR's car, building and day/night building pipelines) on RWMBR's
  # (renderer/pipes/, through renderer/glue/custompipes.h): game code, with the game's flags
  set(WINDOW_SOURCE ${LINUX_PORT}/platform/window_webgl.cpp)
  set(RENDER_SOURCE ${LINUX_PORT}/stubs/render_null.cpp ${RENDERER_DIR}/pipes/CustomBuildingDNPipeline.cpp
      ${RENDERER_DIR}/pipes/CustomBuildingPipeline.cpp ${RENDERER_DIR}/pipes/CustomCarEnvMapPipeline.cpp)
  set_property(SOURCE ${LINUX_PORT}/stubs/render_null.cpp APPEND PROPERTY COMPILE_DEFINITIONS GTASA_PORT_GLES2)
  set(RENDERER_OBJECTS $<TARGET_OBJECTS:gtasa_renderer> $<TARGET_OBJECTS:gtasa_rq_dispatch>
      $<TARGET_OBJECTS:gtasa_rq_gles2>)
  message(STATUS "Web port: renderer WebGL 2 (RWMBR, single GL ES 2 backend)")
else()
  message(STATUS "Web port: renderer null")
endif()

# The platform layer: the Linux port's platform/ (the Win32 subset, osw.cpp's state machine, the CD stream, the
# aliases), its null audio device, null movies and null user tracks, the renderer's device code, and the window
# (docs/web-port.md#phases, phases 4-5 replace the null audio and movies).
set(PLATFORM_GAME_SOURCES ${LINUX_PORT}/platform/osw_linux.cpp ${LINUX_PORT}/platform/cdstream_linux.cpp
    ${LINUX_PORT}/platform/aliases.cpp
    ${LINUX_PORT}/platform/web_moonloader.cpp ${LINUX_PORT}/platform/web_moonloader_addresses.cpp
    ${LINUX_PORT}/platform/MemoryMapper.cpp ${LINUX_PORT}/platform/OpcodeBridge.cpp
    ${WINDOW_SOURCE}
    ${LINUX_PORT}/platform/window_frames.cpp ${RENDER_SOURCE}
    ${LINUX_PORT}/stubs/usertracks_null.cpp)
set(PLATFORM_SOURCES ${LINUX_PORT}/platform/win32.cpp ${LINUX_PORT}/platform/crt.c ${LINUX_PORT}/platform/paths.cpp
    ${LINUX_PORT}/platform/settings.cpp ${LINUX_PORT}/platform/dinput_port.cpp ${LINUX_PORT}/platform/hang_watchdog.cpp
    ${LINUX_PORT}/platform/web_stubs.cpp ${AUDIO_SOURCE}
    ${LINUX_PORT}/stubs/movie_null.cpp ${VORBIS_SOURCE})
add_library(gtasa_platform OBJECT ${PLATFORM_SOURCES} ${PLATFORM_GAME_SOURCES})
target_link_libraries(gtasa_platform PRIVATE gtasa_web_flags)
target_include_directories(gtasa_platform PRIVATE ${ROOT}/src/Game ${ROOT}/src/RenderWare
                           ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/lua)
foreach(source ${PLATFORM_GAME_SOURCES})
  set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS ${GAME_CXX_OPTIONS})
endforeach()
# The unified mapper and opcode bridge use C++20 containers/lambdas; the rest of the platform layer stays C++98.
set_property(SOURCE ${LINUX_PORT}/platform/MemoryMapper.cpp ${LINUX_PORT}/platform/OpcodeBridge.cpp
             APPEND PROPERTY COMPILE_OPTIONS "-std=gnu++20")
# The generated address table trips many private/incomplete names at once while it is being curated.
set_source_files_properties(${LINUX_PORT}/platform/web_moonloader_addresses.cpp PROPERTIES COMPILE_OPTIONS "-ferror-limit=200")
add_executable(gta_sa $<TARGET_OBJECTS:gtasa_game> $<TARGET_OBJECTS:gtasa_renderware>
               $<TARGET_OBJECTS:gtasa_thirdparty> $<TARGET_OBJECTS:gtasa_lua>
               $<TARGET_OBJECTS:gtasa_imgui> $<TARGET_OBJECTS:gtasa_platform> ${RENDERER_OBJECTS})
set_target_properties(gta_sa PROPERTIES LINKER_LANGUAGE CXX SUFFIX ".js")
target_link_libraries(gta_sa PRIVATE gtasa_web_flags)

# Phase 1's runtime: node, on the host's own files, with no GPU yet. The game is 32-bit in its data model, so 2 GB
# is the ceiling; the heaps it keeps came to 50 MB with a level loaded.
target_link_options(gta_sa PRIVATE
  -O1
  # binaryen 134's wasm-emscripten-finalize crashes on this module's DWARF once the Lua runtime is linked in; the
  # deployed build has no use for it, and a debug user can raise this again for a one-off link.
  -g0
  # The game creates the CD-stream reader, the audio fade/stream threads and the hang watchdog (6 in all, plus the
  # user-radio writer when it is used). 16 pre-spawned workers cost 32 MB of wasm heap in 2 MB stacks before any game
  # data loads; 8 leaves two spare workers. Emscripten still spawns another worker on demand if a ninth is ever needed.
  -pthread -sPTHREAD_POOL_SIZE=8
  -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=2147483648
  # the game's own stacks: the main thread's frames, and each thread's
  -sSTACK_SIZE=8388608 -sDEFAULT_PTHREAD_STACK_SIZE=2097152
  -sFORCE_FILESYSTEM=1 -sEXIT_RUNTIME=1 -sABORTING_MALLOC=1
  # a wasm build is a port: keep the assertions on until it runs the front end
  -sASSERTIONS=2 -sSTACK_OVERFLOW_CHECK=2
  # Not for the runner (a -sMODULARIZE build calls main itself), but load-bearing on this module: with no runtime
  # methods exported its post-link pass dies on "Module::getTable: 0 does not exist" (binaryen 134, emcc 7.0.2) and
  # the link fails. A hello-world links without it, so it is this module's shape, not the option's default.
  -sEXPORTED_RUNTIME_METHODS=FS,callMain
  # binaryen's wasm-opt crashes on this module (access violation in the 34 MB -O2 pass, 2026-12-05): off until it
  # doesn't, which costs run time in a debug build and nothing else. (--profiling-funcs is not the way round it: it
  # asks for a wasm-opt pass of its own, and -g's debug info already names the functions in a trap's stack.)
  --no-wasm-opt
  # a factory, so the game's folder and arguments come from the runner (port/web/tools/run-node.js) or a page
  # (docs/web-port.md, phase 2)
  -sMODULARIZE=1 -sEXPORT_NAME=createGTASA)

# Where the game's files come from, and which environment the module runs in.
#
# node: the host's own file system (NODERAWFS: `--data <a real folder>`, and pread/offset reads land as node's).
#
# the browser (phase 2): the module runs in a Web Worker, not the page. That is what makes its file system possible at
# all: a worker's thread may block, so the runtime's synchronous reads may be synchronous HTTP Range requests
# (www/httpfs.js), while the page's main thread may not. There is nothing of the page in the module: the page creates
# the worker with the module's script, and www/boot.js mounts the game's folder before main runs.
if(GTASA_WEB_BROWSER)
  target_link_options(gta_sa PRIVATE -sENVIRONMENT=worker
    # a WebGL 2 context on the page's canvas (platform/window_webgl.cpp): -sOFFSCREENCANVAS_SUPPORT is what gives an
    # OffscreenCanvas a frame of its own to commit (emscripten_webgl_commit_frame), and WebGL 2 is GL ES 3.0, which
    # RWMBR's driver and its gl2toes2 layer run on
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sOFFSCREENCANVAS_SUPPORT=1
    # the page's canvas, registered with Emscripten's GL (platform/webgl_canvas.js, window_webgl.cpp)
    "SHELL:--js-library \"${CMAKE_CURRENT_SOURCE_DIR}/platform/webgl_canvas.js\""
    # --trace's draw counts: window_webgl.cpp wraps these three and counts them (__wrap_gl*)
    "-Wl,--wrap=glDrawElements" "-Wl,--wrap=glDrawArrays" "-Wl,--wrap=glClear"
    # web_moonloader.cpp draws a script route inside the game's radar and frontend-map passes (__wrap_CRadar_*)
    "-Wl,--wrap=_ZN6CRadar7DrawMapEv" "-Wl,--wrap=_ZN6CRadar9DrawBlipsEv"
    # MemoryMapper's gravity override wraps CPhysical::ApplyGravity; the default path calls the original.
    "-Wl,--wrap=_ZN9CPhysical12ApplyGravityEv")
elseif(GTASA_WEB_NODERAWFS)
  target_link_options(gta_sa PRIVATE -sNODERAWFS=1 -sENVIRONMENT=node
    "-Wl,--wrap=_ZN6CRadar7DrawMapEv" "-Wl,--wrap=_ZN6CRadar9DrawBlipsEv"
    "-Wl,--wrap=_ZN9CPhysical12ApplyGravityEv")
else()
  target_link_options(gta_sa PRIVATE -sENVIRONMENT=node,web
    "-Wl,--wrap=_ZN6CRadar7DrawMapEv" "-Wl,--wrap=_ZN6CRadar9DrawBlipsEv"
    "-Wl,--wrap=_ZN9CPhysical12ApplyGravityEv")
endif()
