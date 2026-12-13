#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
qt=Qt5Core
if pkg-config --exists Qt6Core; then qt=Qt6Core; fi
"${CXX:-g++}" -std=c++17 -Wall -Wextra -O2 -fPIC -Iinclude tests/wled-packets/strip.cpp $(pkg-config --cflags --libs "$qt") -o "$work/strip"
"$work/strip"
