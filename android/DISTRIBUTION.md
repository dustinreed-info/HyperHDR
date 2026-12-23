# Ambilight for Android TV: source and notices

The [R19 release](https://github.com/dustinreed-info/HyperHDR/releases/tag/fork-bundle-20261222-r19) contains the application, SHA256SUMS, a source archive with Git submodules and a notices archive. GitHub's automatic source downloads omit submodule contents. Use **Ambilight-R19-source.zip** or clone the tag recursively. The matching Qt Base source has not changed and stays with the [dev32 release](https://github.com/dustinreed-info/HyperHDR/releases/tag/android-tv-dev32).

## Components

* HyperHDR uses the [MIT license](../LICENSE). See [third-party notices](../3RD_PARTY_LICENSES) and the licenses in the individual source directories. Keep those notices with copies.
* The full APK uses **Qt Base 6.8.3** under the GNU Lesser General Public License version 3. It contains shared Qt Core and Network libraries and code from Qt6Android.jar and Qt6AndroidNetwork.jar. The [corresponding Qt source](https://github.com/dustinreed-info/HyperHDR/releases/download/android-tv-dev32/qtbase-everywhere-src-6.8.3.tar.xz) is the unmodified [Qt archive](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/). The notices include the LGPL and GPL version 3 texts in the Qt/LICENSES directory. See [Qt's open source licensing information](https://www.qt.io/development/open-source-lgpl-obligations).
* Android NDK 27.2.12479018 supplies the shared C++ runtime. The NDK notices accompany this release.
* [libjpeg-turbo 3.1.1](https://github.com/libjpeg-turbo/libjpeg-turbo/tree/7723f50f3f66b9da74376e6d8badb6162464212c) is linked statically. This software is based in part on the work of the Independent JPEG Group. See LICENSE.md and README.ijg in the libjpeg-turbo directory of the notices.
* [ZXing Core 3.5.3](https://github.com/zxing/zxing/tree/zxing-3.5.3) encodes the local web address for the QR code. Its Apache License version 2.0 is in the ZXing directory of the notices.

## Rebuilding with replacement Qt libraries

You may modify and replace Qt and reverse engineer the application to debug those modifications. The APK does not require a particular developer's signing key to run on a clean installation.

1. Follow the [build instructions](README.md#build-on-linux-x86-64). To change Qt, build the replacement Qt Base libraries and Android jars for your target architectures. Keep a compatible host Qt and install the replacement Android kits in the corresponding directories under `QT_ROOT`.
2. From `android/`, run `gradle clean`, then `./build-native.sh` and `gradle assembleEngineDebug` with the selected ABIs. Use `ABIS="armeabi-v7a arm64-v8a x86_64"` for all three kits. The [staging script](stage-native.sh) copies the shared libraries and jars from those kits before Gradle packages the application.
3. Install your locally signed APK on a clean test device following the [installation guide](README.md#install-and-try). Android requires a compatible signing certificate for an in-place update. Export your existing configuration before removing any installation. Uninstalling erases local app data.

The published APK uses a development certificate and is debuggable. Keep it on a trusted network. No private signing key or live controller configuration is required to rebuild the software.
