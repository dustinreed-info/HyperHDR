#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
: "${QT_ROOT:?Set QT_ROOT}" "${ANDROID_NDK_ROOT:?Set ANDROID_NDK_ROOT}"
sysroot="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/sysroot"
dest=build/native
mkdir -p "$dest/jar"
for abi in ${ABIS:-armeabi-v7a arm64-v8a}; do
  case $abi in
    arm64-v8a) qt=arm64_v8a; triple=aarch64-linux-android ;;
    armeabi-v7a) qt=armv7; triple=arm-linux-androideabi ;;
    x86_64) qt=x86_64; triple=x86_64-linux-android ;;
    *) exit 2 ;;
  esac
  q="$QT_ROOT/android_$qt"
  dir="$dest/engine/$abi"
  mkdir -p "$dir"
  cp "$q/jar/Qt6Android.jar" "$q/jar/Qt6AndroidNetwork.jar" "$dest/jar/"
  cp "$q/lib/libQt6Core_$abi.so" "$q/lib/libQt6Network_$abi.so" "$sysroot/usr/lib/$triple/libc++_shared.so" \
     "${NATIVE_BUILD:-build}/build-$abi/lib/libhyperhdr.so" "$dir/"
  "$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-unneeded "$dir/libhyperhdr.so"
done
