#!/usr/bin/env bash
# Builds and runs the host-side unit tests for HudKit's pure logic (no NDK or phone needed).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/host-tests
"${CXX:-c++}" -std=c++20 -O1 -g -Wall -Wextra -Werror -D_GLIBCXX_ASSERTIONS -Isrc \
  tests/hud_test.cpp -o build/host-tests/hud_test
build/host-tests/hud_test
bash tests/check_game_hooks.sh
"${CXX:-c++}" -std=c++20 -O1 -g -Wall -Wextra -Werror -D_GLIBCXX_ASSERTIONS -Isrc \
  tests/mod_support_test.cpp -o build/host-tests/mod_support_test
build/host-tests/mod_support_test
