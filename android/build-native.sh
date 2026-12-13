#!/usr/bin/env bash
# Build the regular HyperHDR targets with a JNI entry point, using the same git submodules.
set -euo pipefail
cd "$(dirname "$0")"
: "${ANDROID_NDK_ROOT:?Set ANDROID_NDK_ROOT}" "${QT_ROOT:?Set QT_ROOT to the Qt 6.8.3 directory}"
export CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-6}
work=${NATIVE_BUILD:-$PWD/build}
mkdir -p "$work"
work=$(realpath "$work")
export NATIVE_BUILD="$work"
jpeg=7723f50f3f66b9da74376e6d8badb6162464212c
if [[ ! -d $work/jpeg/.git ]]; then
  git clone --depth 1 --branch 3.1.1 https://github.com/libjpeg-turbo/libjpeg-turbo.git "$work/jpeg"
fi
[[ $(git -C "$work/jpeg" rev-parse HEAD) == "$jpeg" ]] || { echo "Unexpected libjpeg-turbo revision"; exit 1; }
cmake -G Ninja -S ../external/flatbuffers -B "$work/host" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DFLATBUFFERS_BUILD_TESTS=OFF -DFLATBUFFERS_BUILD_FLATLIB=OFF -DFLATBUFFERS_BUILD_FLATHASH=OFF
cmake --build "$work/host" --target flatc
for abi in ${ABIS:-armeabi-v7a arm64-v8a}; do
  case $abi in
    arm64-v8a) qt=arm64_v8a; simd=ON ;;
    armeabi-v7a) qt=armv7; simd=ON ;;
    x86_64) qt=x86_64; simd=OFF ;;
    *) echo "Unknown ABI"; exit 2 ;;
  esac
  options=(-G Ninja -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake"
    -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-28 -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON)
  cmake -S "$work/jpeg" -B "$work/turbo-$abi" "${options[@]}" -DENABLE_SHARED=OFF -DWITH_SIMD="$simd"
  cmake --build "$work/turbo-$abi" --target turbojpeg-static
  cmake -S .. -B "$work/build-$abi" "${options[@]}" \
    "-DCMAKE_CXX_FLAGS=-ffile-prefix-map=$(realpath ..)=." \
    -DANDROID_STL=c++_shared -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON \
    -DQT_HOST_PATH="$QT_ROOT/gcc_64" -DQt6_DIR="$QT_ROOT/android_$qt/lib/cmake/Qt6" \
    -DCMAKE_FIND_ROOT_PATH="$QT_ROOT/android_$qt" \
    -DFLATBUFFERS_FLATC_EXECUTABLE="$work/host/flatc" -DFLATBUFFERS_BUILD_FLATC=OFF \
    -DTurboJPEG_INCLUDE_DIR="$work/jpeg/src" -DTurboJPEG_LIBRARY_RELEASE="$work/turbo-$abi/libturbojpeg.a" \
    -DUSE_CCACHE_CACHING=OFF -DUSE_PRECOMPILED_HEADERS=OFF -DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=TRUE \
    -DCMAKE_AUTOGEN_PARALLEL=3 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
  cmake --build "$work/build-$abi" --target hyperhdr
done
./build-probe.sh
./stage-native.sh
