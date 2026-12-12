#!/usr/bin/env bash
# Build the three implementations from pinned sources in separate translation units.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
args=(-std=c++20 -O2 -fPIC -no-pie -ffunction-sections -fdata-sections -Wl,--gc-sections
      -include optional -include iostream -include array -include algorithm -include iomanip
      -I"$work" -Iinclude -Iexternal/linalg)
if [[ ${1:-} == --sanitize ]]; then
    args+=(-fsanitize=address,undefined -fno-omit-frame-pointer)
    shift
fi
mkdir "$work/led-drivers"
extract() {
    for suffix in h cpp; do
        dir=include
        if [[ $suffix == cpp ]]; then dir=sources; fi
        git show "$1:$dir/led-drivers/InfiniteColorEngineRgbw.$suffix" |
            sed "s/InfiniteColorEngineRgbw/$2/g" > "$work/led-drivers/$2.$suffix"
    done
}
extract 9f0efe65889ec8e0dade87cf9f9ba6565414fb6a Upstream
# Inspect carry without changing the pinned upstream arithmetic.
sed -i 's/^private:/public:/' "$work/led-drivers/Upstream.h"
extract 588907ff849ac952b847bfb57f96295f09265ac2 R9
qt=Qt5Core
if pkg-config --exists Qt6Core; then qt=Qt6Core; fi
g++ "${args[@]}" tests/wled-packets/ice_compare.cpp "$work"/led-drivers/*.cpp sources/base/LedString.cpp \
    sources/led-drivers/{InfiniteColorEngineRgbw,StandardIce,IceStudio}.cpp $(pkg-config --cflags --libs "$qt") -o "$work/test"
"$work/test" "$@"
