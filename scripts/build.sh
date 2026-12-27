#!/usr/bin/env bash
# Builds build/libHudKit.so (arm64) and release/HudKit-v0.1.0-26.70-arm64.levipack.
# Requires Android NDK r28c: set NDK=/path/to/android-ndk-r28c.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${NDK:?Set NDK to your Android NDK r28c directory}"

EXTRA_CMAKE=()
# Optional: a folder with already fetched CMake dependencies (a previous build/_deps), for offline builds.
DEPS_CACHE="${HUDKIT_DEPS_CACHE:-}"
if [[ -d "$DEPS_CACHE/fmt-src" && -d "$DEPS_CACHE/nlohmann_json-src" ]]; then
  DEPS_ABS="$(cd "$DEPS_CACHE" && pwd)"
  EXTRA_CMAKE+=(
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON
    -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON="$DEPS_ABS/nlohmann_json-src"
    -DFETCHCONTENT_SOURCE_DIR_BOOST_PFR="$DEPS_ABS/boost_pfr-src"
    -DFETCHCONTENT_SOURCE_DIR_MAGIC_ENUM="$DEPS_ABS/magic_enum-src"
    -DFETCHCONTENT_SOURCE_DIR_FMT="$DEPS_ABS/fmt-src"
    -DFETCHCONTENT_SOURCE_DIR_LUNASVG="$DEPS_ABS/lunasvg-src"
  )
fi

cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-28 \
  -DCMAKE_BUILD_TYPE=Release \
  "${EXTRA_CMAKE[@]}" \
  "$@"
cmake --build build --target HudKit
python3 scripts/package.py build/libHudKit.so manifest.json art/icon.png release/HudKit-v0.1.0-26.70-arm64.levipack
