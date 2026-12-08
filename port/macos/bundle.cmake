# The macOS port's .app (docs/macos-port.md#the-app), included by port/linux/CMakeLists.txt on Apple: gta_sa becomes
# gtasa-pc.app/Contents/MacOS/gtasa-pc, with Info.plist (Info.plist.in) and the icon (tools/make-icon.py, made at build
# time: no image is kept in the tree). After each link, tools/bundle-dylibs.py copies the Homebrew libraries the
# executable needs into Contents/Frameworks and points it at them, so a player installs nothing; then everything is
# signed ad hoc, as arm64 macOS runs no unsigned code.
set(GTASA_MACOS_DIR ${ROOT}/port/macos)
set(GTASA_MACOS_BUNDLE_LIBS ON CACHE BOOL "Copy the Homebrew libraries into the .app (tools/bundle-dylibs.py)")
set(GTASA_MACOS_BUNDLE_ID "io.github.almamu.gtasa-pc" CACHE STRING "The .app's CFBundleIdentifier")

# the oldest macOS it runs on: the deployment target, else the build machine's (Homebrew's bottles are built for it)
if(CMAKE_OSX_DEPLOYMENT_TARGET)
  set(GTASA_MACOS_MINIMUM ${CMAKE_OSX_DEPLOYMENT_TARGET})
else()
  execute_process(COMMAND sw_vers -productVersion OUTPUT_VARIABLE GTASA_MACOS_MINIMUM OUTPUT_STRIP_TRAILING_WHITESPACE)
  string(REGEX REPLACE "^([0-9]+).*" "\\1.0" GTASA_MACOS_MINIMUM "${GTASA_MACOS_MINIMUM}")
endif()

set(GTASA_MACOS_ICON ${CMAKE_CURRENT_BINARY_DIR}/gtasa-pc.icns)
add_custom_command(OUTPUT ${GTASA_MACOS_ICON}
                   COMMAND ${Python3_EXECUTABLE} ${GTASA_MACOS_DIR}/tools/make-icon.py ${GTASA_MACOS_ICON}
                   DEPENDS ${GTASA_MACOS_DIR}/tools/make-icon.py
                   COMMENT "The .app's icon")
target_sources(gta_sa PRIVATE ${GTASA_MACOS_ICON})
set_source_files_properties(${GTASA_MACOS_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

set_target_properties(gta_sa PROPERTIES
  MACOSX_BUNDLE TRUE
  OUTPUT_NAME gtasa-pc
  MACOSX_BUNDLE_INFO_PLIST ${GTASA_MACOS_DIR}/Info.plist.in
  MACOSX_BUNDLE_BUNDLE_NAME gtasa-pc
  MACOSX_BUNDLE_GUI_IDENTIFIER ${GTASA_MACOS_BUNDLE_ID}
  MACOSX_BUNDLE_ICON_FILE gtasa-pc.icns
  MACOSX_BUNDLE_SHORT_VERSION_STRING 1.0
  MACOSX_BUNDLE_BUNDLE_VERSION 1.0)
set(GTASA_MACOS_APP ${CMAKE_CURRENT_BINARY_DIR}/gtasa-pc.app)
set(bundle_args)
if(GTASA_MACOS_BUNDLE_LIBS)
  # sdl2-compat (Homebrew's sdl2 since 2025) loads SDL3 with dlopen, which no load command shows: it goes in too
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(SDL3 QUIET sdl3)
  endif()
  if(SDL3_FOUND)
    list(APPEND bundle_args --extra ${SDL3_LIBDIR}/libSDL3.0.dylib)
  endif()
else()
  list(APPEND bundle_args --sign-only)
endif()
add_custom_command(TARGET gta_sa POST_BUILD
  COMMAND ${Python3_EXECUTABLE} ${GTASA_MACOS_DIR}/tools/bundle-dylibs.py ${GTASA_MACOS_APP} ${bundle_args}
  COMMENT "gtasa-pc.app: its libraries and signature"
  VERBATIM)
message(STATUS "macOS port: ${GTASA_MACOS_APP} (${GTASA_APPLE_ARCH}, macOS ${GTASA_MACOS_MINIMUM} or later)")
