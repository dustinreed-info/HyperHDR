#!/usr/bin/env bash
# Build the host pipeline. No daemon, output devices or network sockets are required.
set -euo pipefail
profile=()
if [[ ${1:-} == --room ]]; then profile=(--room); shift; fi
layout=$(realpath "$1")
frames=("$(realpath "$2")")
if [[ -n ${4:-} ]]; then frames+=("$(realpath "$4")"); fi
wled=$(realpath "$3")
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
args=(-std=c++20 -O2 -fPIC -no-pie -Iexternal/linalg -Iinclude -ffunction-sections
      -fdata-sections -Wl,--gc-sections -include optional -include iostream
      -include array -include algorithm -include iomanip)
qt=Qt5Core
moc=moc
if pkg-config --exists Qt6Core; then
  qt=Qt6Core
  moc="$(pkg-config --variable=libexecdir Qt6Core)/moc"
fi
"$moc" -Iinclude include/infinite-color-engine/InfiniteProcessing.h -o "$work/meta.cpp"
g++ "${args[@]}" android/tests/ws2805_afterglow.cpp "$work/meta.cpp" sources/base/LedString.cpp sources/utils/InternalClock.cpp \
    sources/led-drivers/{InfiniteColorEngineRgbw,StandardIce}.cpp \
    sources/infinite-color-engine/{InfiniteExponentialInterpolator,ColorSpace}.cpp \
    sources/image/{ColorRgb,Image,ImageData,MemoryBuffer,VideoMemoryManager}.cpp \
    $(pkg-config --cflags --libs "$qt") -o "$work/afterglow"
for folder in "${frames[@]}"; do
  for mode in SDR HDR10; do
    echo "$mode"
    "$work/afterglow" "$layout" "$folder/$mode.rgb" "$work/$mode.bin" "${profile[@]}"
  done
  python3 -B android/tests/ws2805_replay.py "$wled" --afterglow "$work" "${profile[@]}"
done
