#!/usr/bin/env bash
# Build the production color pipeline with the host Qt development headers.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
args=(-std=c++20 -O2 -fPIC -no-pie -Wall -Wextra -Iexternal/linalg
      -ffunction-sections -fdata-sections -Wl,--gc-sections
      -include optional -include iostream -include array -include algorithm -include iomanip)
if [[ ${1:-} == --sanitize ]]; then
    args+=(-fsanitize=address,undefined -fno-omit-frame-pointer)
    shift
fi
src=.
preview=(sources/base/LedString.cpp)
if [[ ${1:-} == --r5 ]]; then
    git archive fork-bundle-20261212-r5 include sources/infinite-color-engine sources/led-drivers/InfiniteColorEngineRgbw.cpp | tar x -C "$work"
    src=$work
    preview=()
    args+=(-DR5_BASELINE)
fi
qt=Qt5Core
if pkg-config --exists Qt6Core; then qt=Qt6Core; fi
g++ "${args[@]}" -I"$src/include" tests/wled-packets/picture.cpp "${preview[@]}" \
    "$src"/sources/infinite-color-engine/{InfiniteExponentialInterpolator,ColorSpace}.cpp \
    "$src"/sources/led-drivers/InfiniteColorEngineRgbw.cpp $(pkg-config --cflags --libs "$qt") -o "$work/test"
"$work/test"
