#!/usr/bin/env bash
#
# Build and run the native unit tests (lib_native/ on the host, googletest). CI's native-tests job and local runs
# use this same script. Works from any directory.
#
#   scripts/native-tests.sh
#
# Needs a host g++ and cmake 3.24 or later: $CMAKE, else cmake on PATH, else PlatformIO's copy (ctest from the same
# directory).
# Builds into build-native/ at the repo root (gitignored). The first run downloads googletest (test/CMakeLists.txt).

set -euo pipefail

if [ -n "${CMAKE:-}" ]; then
    cmake=$CMAKE
elif command -v cmake > /dev/null; then
    cmake=$(command -v cmake)
elif [ -x "$HOME/.platformio/packages/tool-cmake/bin/cmake" ]; then
    cmake=$HOME/.platformio/packages/tool-cmake/bin/cmake
else
    echo "native-tests: cmake 3.24+ not found; pip install cmake (or apt on Ubuntu 24.04+), or set CMAKE" >&2
    exit 2
fi
ctest=$(dirname "$cmake")/ctest
[ -x "$ctest" ] || ctest=ctest

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="$root/build-native"
mkdir -p "$build"

# Configure quietly; show its output only when it fails.
"$cmake" -S "$root/test" -B "$build" -DCMAKE_BUILD_TYPE=Debug > "$build/configure.log" 2>&1 || {
    cat "$build/configure.log" >&2
    exit 1
}
"$cmake" --build "$build" -j "$(nproc 2> /dev/null || echo 2)"
"$ctest" --test-dir "$build" --output-on-failure
