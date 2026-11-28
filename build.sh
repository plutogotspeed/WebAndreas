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
  "$SRC/audio/AudioEngine.cpp" \
  "$SRC/third_party/stb_vorbis.c" \
  "$SRC/frontend/Font.cpp" \
  "$SRC/frontend/LoadingScreen.cpp" \
  "$SRC/frontend/MenuManager.cpp" \
  "$SRC/frontend/Sprite2d.cpp" \
  "$SRC/gfx/Surface.cpp" \
  "$SRC/rw/txd.cpp" \
  "$SRC/text/gxt.cpp" \
  -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter \
  -I "$SRC" \
  -sMODULARIZE=1 \
  -sEXPORT_ES6=1 \
  -sEXPORT_NAME=createSAEngine \
  -sALLOW_MEMORY_GROWTH=1 \
  -sENVIRONMENT=web,node \
  -sFILESYSTEM=0 \
  -sEXPORTED_FUNCTIONS='["_malloc","_free","_sa_texture_rgba","_sa_frontend_texture_rgba","_sa_frontend_texture_size","_sa_font_texture_rgba","_sa_font_texture_size","_sa_load_frontend2_txd","_sa_load_frontend_pc_txd","_sa_menu_mouse","_sa_menu_click","_sa_init","_sa_framebuffer","_sa_width","_sa_height","_sa_load_txd","_sa_texture_count","_sa_texture_name","_sa_texture_width","_sa_texture_height","_sa_loading_init","_sa_loading_frame","_sa_percent_loaded","_sa_loading_done","_sa_displayed_splash","_sa_displayed_texture","_sa_load_frontend_txd","_sa_load_fonts_txd","_sa_load_gxt","_sa_init_fonts","_sa_menu_init","_sa_menu_ready","_sa_menu_frame","_sa_menu_key","_sa_menu_screen","_sa_menu_item","_sa_menu_selected_text","_sa_menu_title_text","_sa_menu_value_text","_sa_gxt_get","_sa_audio_load_config","_sa_audio_track_count","_sa_audio_station_track_count","_sa_audio_station_track","_sa_audio_track_pack","_sa_audio_track_offset","_sa_audio_track_size","_sa_audio_pack_name","_sa_audio_open_track","_sa_audio_wanted_track","_sa_audio_sample_rate","_sa_audio_length_ms","_sa_audio_read","_sa_audio_set_volume","_sa_audio_set_bass","_sa_audio_station","_sa_audio_playing"]' \
  -sEXPORTED_RUNTIME_METHODS='["HEAPU8","UTF8ToString"]' \
  -o "$OUT/sa-engine.js"

echo "built: $OUT/sa-engine.js (+ .wasm)"
