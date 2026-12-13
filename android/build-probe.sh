#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
bin=${ANDROID_NDK_ROOT:?Set ANDROID_NDK_ROOT}/toolchains/llvm/prebuilt/linux-x86_64/bin
for abi in ${ABIS:-armeabi-v7a arm64-v8a}; do
  case $abi in
    armeabi-v7a) triple=armv7a-linux-androideabi ;;
    arm64-v8a) triple=aarch64-linux-android ;;
    x86_64) triple=x86_64-linux-android ;;
    *) exit 2 ;;
  esac
  dir=build/native/common/$abi
  mkdir -p "$dir"
  "$bin/${triple}28-clang++" -std=c++17 -O3 -shared -fPIC -fno-exceptions -fno-rtti -nostdlib++ \
    -Wl,--no-undefined,-z,max-page-size=16384 native/Probe.cpp -o "$dir/libprobe.so"
done
