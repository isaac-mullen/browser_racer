#!/usr/bin/env bash
# Fetches the pinned compiler (emsdk), raylib and butler, which uploads to itch.io, into
# third_party/. Safe to re-run.
set -euo pipefail
cd "$(dirname "$0")"

EMSDK_VERSION=7.0.5
RAYLIB_VERSION=6.2
RAYLIB_SHA256=5f77e0cc3f92de2c932e8b69c0b5adfe6d4afde1d313ee075133a5a3ca92e76c
BUTLER_VERSION=15.32.0
BUTLER_SHA256=2335971394ef6596f95ded0833e85ee28755e13761716ef4c91d6b11f69162f5

mkdir -p third_party

if [ ! -f third_party/emsdk/upstream/emscripten/em++ ]; then
  echo "== emsdk $EMSDK_VERSION (a large download)"
  if [ ! -d third_party/emsdk/.git ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$EMSDK_VERSION" \
      https://github.com/emscripten-core/emsdk.git third_party/emsdk
  fi
  third_party/emsdk/emsdk install "$EMSDK_VERSION"
  third_party/emsdk/emsdk activate "$EMSDK_VERSION" >/dev/null
fi

if [ ! -f third_party/raylib/lib/libraylib.a ] && [ ! -f third_party/raylib/lib/libraylib.web.a ]; then
  echo "== raylib $RAYLIB_VERSION"
  zip="third_party/raylib-$RAYLIB_VERSION.zip"
  curl -fsSL -o "$zip" \
    "https://github.com/raysan5/raylib/releases/download/$RAYLIB_VERSION/raylib-${RAYLIB_VERSION}_webassembly.zip"
  echo "$RAYLIB_SHA256  $zip" | sha256sum -c --quiet
  # python3 stands in for unzip, which is often not installed.
  rm -rf third_party/raylib third_party/raylib.tmp
  python3 -I -m zipfile -e "$zip" third_party/raylib.tmp
  mv third_party/raylib.tmp/raylib-* third_party/raylib
  rm -rf third_party/raylib.tmp "$zip"
fi

if [ ! -x third_party/butler/butler ]; then
  echo "== butler $BUTLER_VERSION"
  zip="third_party/butler-$BUTLER_VERSION.zip"
  curl -fsSL -o "$zip" "https://broth.itch.zone/butler/linux-amd64/$BUTLER_VERSION/archive/default"
  echo "$BUTLER_SHA256  $zip" | sha256sum -c --quiet
  python3 -I -m zipfile -e "$zip" third_party/butler
  chmod +x third_party/butler/butler
  rm "$zip"
fi

echo "Setup done. Next: ./build.sh"
