#!/usr/bin/env bash
# Exercises the detours with synthetic memory and no game or Android dependencies.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/hooks-test/pl
export TMPDIR="$PWD/build/hooks-test"
cat >build/hooks-test/pl/Logger.hpp <<'HEADER'
#pragma once
namespace pl::log {
class Logger {
public:
  template<class... A> void warn(A&&...) {}
  template<class... A> void info(A&&...) {}
};
}
HEADER
flags=()
if grep -q 'Compile-only interface' src/hud_core.hpp; then flags+=(-DHUDKIT_TEST_CORE); fi
"${CXX:-c++}" -std=c++20 -Ibuild/hooks-test -Isrc -Ivendor/preloader-android/include \
  -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Wl,--gc-sections -O1 \
  "${flags[@]}" tests/game_hooks_test.cpp -o build/hooks-test/game_test
build/hooks-test/game_test
