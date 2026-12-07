#!/bin/bash
# The renderer's start with no game files (.github/workflows/linux-port.yml, docs/linux-port.md#ci):
# $GTASA_PORT_RENDER_CHECK makes the game's window with its GL ES 2.0 context, as the renderer does, prints GL's
# vendor, renderer and version, clears and shows one frame, and exits with 0 if that worked; with
# GTASA_RENDERER=vulkan in GTASA_START_ENV, the Vulkan backend's instance, device, swapchain and one cleared frame
# (#4718). On SDL's offscreen video
# driver (EGL, no X server or Wayland compositor), so on CI it runs on Mesa's llvmpipe. Run in a scratch HOME and folder
# with an empty environment, limited to 60 s, with the port's trace on.
#
# Then `gta_sa --diagnose` (#4745) in the same environment: its report is printed, and it must end in its summary with
# status 0 (it opens EGL, SDL's video drivers and the Vulkan loader on their own, so it is checked to finish anywhere).
#
# GTASA_START_ENV adds NAME=VALUE settings (__EGL_VENDOR_LIBRARY_FILENAMES for a Mesa outside the default folders, as
# nix's on a distribution that isn't NixOS; EGL_LOG_LEVEL=debug to see what EGL tries; VK_DRIVER_FILES for the Vulkan
# driver, lavapipe's in the nix shell).
#
# usage: render-check.sh EXECUTABLE
set -u
executable=$(realpath "$1")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
mkdir -p "$scratch/home" "$scratch/start"
(cd "$scratch/start" && timeout 60 env -i HOME="$scratch/home" PATH=/usr/bin:/bin SDL_VIDEODRIVER=offscreen \
   GTASA_PORT_RENDER_CHECK=1 GTASA_PORT_TRACE=1 ${GTASA_START_ENV:-} "$executable") > "$scratch/out" 2>&1
status=$?
cat "$scratch/out"
echo "--- render check: exit status $status"
if [ "$status" = 124 ]; then
  echo "::error::render check: still running after 60 s"
  exit 1
elif [ "$status" != 0 ]; then
  echo "::error::render check: exit status $status"
  exit 1
fi
# the GL renderer's name (glGetString), or the Vulkan device's (render_check_vulkan.cpp)
if [ -n "${GTASA_RENDER_EXPECT:-}" ] && ! grep -q "render check: \(GL\|Vulkan\) renderer: .*$GTASA_RENDER_EXPECT" "$scratch/out"; then
  echo "::error::render check: the renderer isn't $GTASA_RENDER_EXPECT"
  exit 1
fi
grep "render check: \(GL\|Vulkan\) renderer\|render check: \(GL\|Vulkan\) version" "$scratch/out" | sed 's/^/::notice::/'

(cd "$scratch/start" && timeout 60 env -i HOME="$scratch/home" PATH=/usr/bin:/bin SDL_VIDEODRIVER=offscreen \
   ${GTASA_START_ENV:-} "$executable" --diagnose) > "$scratch/diagnose" 2>&1
status=$?
cat "$scratch/diagnose"
echo "--- --diagnose: exit status $status"
if [ "$status" != 0 ] || ! grep -q "^== summary ==" "$scratch/diagnose"; then
  echo "::error::--diagnose: exit status $status, or no summary"
  exit 1
fi
exit 0
