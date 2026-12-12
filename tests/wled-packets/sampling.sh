#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
args=(-std=c++20 -O2 -fPIC -no-pie -Iexternal/linalg -Iinclude -ffunction-sections
      -fdata-sections -Wl,--gc-sections -include optional -include iostream
      -include array -include algorithm -include iomanip)
if [[ ${1:-} == --sanitize ]]; then
    args+=(-fsanitize=address,undefined -fno-omit-frame-pointer)
    shift
fi
qt=Qt5Core
if pkg-config --exists Qt6Core; then qt=Qt6Core; fi
g++ "${args[@]}" tests/wled-packets/{sampling,edge_focus}.cpp sources/image/{ColorRgb,Image,ImageData,MemoryBuffer,VideoMemoryManager}.cpp sources/json-utils/jsonschema/QJsonSchemaChecker.cpp $(pkg-config --cflags --libs "$qt") -o "$work/test"
"$work/test" "$@"
