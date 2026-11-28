#!/usr/bin/env bash
# Builds the WASM engine from ./src into ./engine.
#
#   ./build.sh              # one-time: bootstrap emsdk first
#
# emsdk lives at ../.emsdk (outside the repo if you clone this folder alone):
#   git clone --depth 1 https://github.com/emscripten-core/emsdk.git ../.emsdk
#   cd ../.emsdk && python emsdk.py install latest && python emsdk.py activate latest
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC="$ROOT/src"
OUT="$ROOT/engine"
if [[ -z "${EMSDK_DIR:-}" ]]; then
  if [[ -f "$ROOT/.emsdk/emsdk_env.sh" ]]; then
    EMSDK_DIR="$ROOT/.emsdk"   # local checkout (gitignored)
  else
    EMSDK_DIR="$ROOT/../.emsdk" # sibling of the repo
  fi
fi

if [[ ! -f "$EMSDK_DIR/emsdk_env.sh" ]]; then
  echo "emsdk not found at $EMSDK_DIR (set EMSDK_DIR to override)" >&2
  exit 1
fi

# shellcheck disable=SC1091
source "$EMSDK_DIR/emsdk_env.sh" >/dev/null 2>&1

mkdir -p "$OUT"

em++ \
  "$SRC/engine_api.cpp" \
  "$SRC/frontend/LoadingScreen.cpp" \
  "$SRC/frontend/Sprite2d.cpp" \
  "$SRC/gfx/Surface.cpp" \
  "$SRC/rw/txd.cpp" \
  -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter \
  -I "$SRC" \
  -sMODULARIZE=1 \
  -sEXPORT_ES6=1 \
  -sEXPORT_NAME=createSAEngine \
  -sALLOW_MEMORY_GROWTH=1 \
  -sENVIRONMENT=web,node \
  -sFILESYSTEM=0 \
  -sEXPORTED_FUNCTIONS='["_malloc","_free","_sa_init","_sa_framebuffer","_sa_width","_sa_height","_sa_load_txd","_sa_texture_count","_sa_texture_name","_sa_texture_width","_sa_texture_height","_sa_loading_init","_sa_loading_frame","_sa_percent_loaded","_sa_loading_done","_sa_displayed_splash","_sa_displayed_texture"]' \
  -sEXPORTED_RUNTIME_METHODS='["HEAPU8","UTF8ToString"]' \
  -o "$OUT/sa-engine.js"

echo "built: $OUT/sa-engine.js (+ .wasm)"
