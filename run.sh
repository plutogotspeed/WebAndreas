#!/usr/bin/env bash
# Start the GTA:SA web port dev server.
#
#   ./run.sh                                  # game folder = parent of this repo
#   SA_GAME_DIR="/path/to/GTA San Andreas" ./run.sh
#   SA_PORT=9000 ./run.sh
#
# Works without the game installed: the page loads and reports the missing
# models/txd/LOADSCS.txd instead of crashing.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAME_DIR="${SA_GAME_DIR:-$(dirname "$ROOT")}"
PORT="${SA_PORT:-8080}"

command -v node >/dev/null 2>&1 || { echo "node not found — install Node.js 18+ first" >&2; exit 1; }

if [[ ! -f "$ROOT/engine/sa-engine.wasm" ]]; then
  echo "engine/sa-engine.wasm is missing — run ./build.sh once (needs Emscripten)" >&2
  exit 1
fi

if [[ -f "$GAME_DIR/models/txd/LOADSCS.txd" ]]; then
  echo "game found: $GAME_DIR"
else
  echo "warning: no models/txd/LOADSCS.txd in $GAME_DIR" >&2
  echo "         the page will load but stop at the asset fetch." >&2
  echo "         set SA_GAME_DIR to your GTA: San Andreas folder to fix it." >&2
fi

echo "starting: http://127.0.0.1:$PORT  (Ctrl+C to stop)"
exec node "$ROOT/server.mjs"
