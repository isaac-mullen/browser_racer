#!/usr/bin/env bash
# Builds the game for the browser and the bare simulation for the leaderboard, which
# runs on Cloudflare as well as in Node and brings its own way of loading it.
# Usage: ./build.sh [sim|game]   (both by default)
set -euo pipefail
cd "$(dirname "$0")"

EMXX=third_party/emsdk/upstream/emscripten/em++
[ -x "$EMXX" ] || { echo "Compiler not found. Run ./setup.sh first."; exit 1; }
mkdir -p build

FLAGS=(-std=c++20 -O2 -Wall -Wextra -fno-exceptions -fno-rtti)
MODULE=(-sMODULARIZE -sEXPORT_ES6 -sALLOW_MEMORY_GROWTH)

# Compiled once and linked into both, so the browser and the server run exactly
# the same physics.
"$EMXX" "${FLAGS[@]}" -c src/sim.cpp -o build/sim.o

sim() {
  "$EMXX" "${FLAGS[@]}" src/sim_api.cpp build/sim.o "${MODULE[@]}" -sENVIRONMENT=web \
    -sEXPORTED_RUNTIME_METHODS=cwrap,HEAPU8 -o build/sim.mjs
}
game() {
  "$EMXX" "${FLAGS[@]}" -isystem third_party/raylib/include src/{game,feel,ghost,scene,world,land,rock,theme,car_model}.cpp build/sim.o \
    third_party/raylib/lib/libraylib.web.a "${MODULE[@]}" -sENVIRONMENT=web -sUSE_GLFW=3 --embed-file art \
    -sEXPORTED_RUNTIME_METHODS=cwrap,HEAPU8 -o web/game.js
}

case "${1:-both}" in
  sim) sim ;;
  game) game ;;
  both) sim & s=$!; game & g=$!; wait $s; wait $g ;;
  *) echo "Usage: ./build.sh [sim|game]"; exit 1 ;;
esac
