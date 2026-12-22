#!/usr/bin/env bash
# A slow instance must skip old pictures instead of storing them.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
args=(-std=c++20 -O2 -fPIC -no-pie -ffunction-sections -fdata-sections -Wl,--gc-sections
      -include optional -include iostream -include array -include algorithm -include iomanip -Iinclude -Iexternal/linalg)
if [[ ${1:-} == --sanitize ]]; then args+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
qt=Qt5Core
if pkg-config --exists Qt6Core; then qt=Qt6Core; fi
g++ "${args[@]}" tests/wled-packets/backlog.cpp $(pkg-config --cflags --libs "$qt") -o "$work/test"
"$work/test"
