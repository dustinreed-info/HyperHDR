# Ambilight R20

One set of matching versions for the whole chain: player, lights app, TV engine, capture and LED controllers. The sources are the `ambilight/main` branch of five repositories, all tagged `fork-bundle-20261223-r20`. [manifest.json](manifest.json) lists the exact commits and checksums.

| Part | Version | File | For |
| --- | --- | --- | --- |
| [HyperHDR](https://github.com/dustinreed-info/HyperHDR/tree/fork-bundle-20261223-r20) | R20 | `hyperhdr` | LG webOS, ARMv7 |
| [Capture service](https://github.com/dustinreed-info/hyperion-webos/tree/fork-bundle-20261223-r20) | R20 | `hyperion-webos`, `libvtcapture_backend.so`, `libhalgal_backend.so` | LG webOS, ARMv7 |
| [PicCap page](https://github.com/dustinreed-info/piccap/tree/fork-bundle-20261223-r20) | 0.5.4 | `PicCap-frontend-r20.zip` | LG webOS |
| [WLED](https://github.com/dustinreed-info/WLED/tree/fork-bundle-20261223-r20) | build 2612231 | `WLED_17.0.0-devV5_*` | classic 4 MB ESP32, NodeMCU ESP8266 |
| [Ambilight for Android TV](https://github.com/dustinreed-info/HyperHDR/tree/fork-bundle-20261223-r20/android) | 18.0-dev43 | `Ambilight-R20-Android-dev43.apk` | Android TV 9 or later |
| [Jellyfin for Android TV](https://github.com/dustinreed-info/jellyfin-androidtv/tree/fork-bundle-20261223-r20) | 0.20.3-tv.13 | `Jellyfin-R20-AndroidTV-0.20.3-tv.13.apk` | Android TV and Fire TV 7 or later |

The two Android apps are separate downloads. The zip holds everything else.

## What is new in R20

All five forks include the latest changes from the original projects, and the code that connects them was reviewed. Color settings are untouched.

**HyperHDR**

* 33 changes from the original project, among them more LED drivers. The webOS file is built without the new USB drivers.
* Connections that have ended are released at once.
* A phone or browser that sleeps with the live preview open no longer fills the memory of the TV.
* A new color table saved under the same name is loaded without a restart.
* Changing the smoothing settings while the lights run is safe.

**Capture service**

* Starts the video capture again if it keeps failing. Before, the lights could stay frozen until a restart.
* A message that was only half sent ends the connection, so the next picture is not misread.

**PicCap page**

* Version 0.5.4 with its fix for socket paths.
* Keeps capture options it does not know and does not save before the settings are loaded.

**WLED**

* No short bright flash when a film ends. Changing LED settings during a film is safe. [All changes](WLED.md)

**Ambilight for Android TV**

* The HyperHDR changes above. The app itself works as before.

**Jellyfin for Android TV**

* New translations from the original project, no other change.

Older changes: [R19.1](https://github.com/dustinreed-info/HyperHDR/releases/tag/fork-bundle-20261222-r19.1)

## Install

Check the files first with `sha256sum -c SHA256SUMS`. Back up settings before each step and keep the old files.

1. **LG TV:** put the new `hyperhdr`, `hyperion-webos` and `libvtcapture_backend.so` beside the installed ones and keep a copy of the old files. Stop PicCap, then HyperHDR. Swap the files, start HyperHDR, then PicCap. The files under `frontend/` in the PicCap zip replace those of the installed PicCap app.
2. **WLED:** see [WLED.md](WLED.md).
3. **Android TV:** `adb install -r Ambilight-R20-Android-dev43.apk`, then the Jellyfin app the same way. Install the Ambilight app on both the player and a paired BRAVIA.

The Jellyfin app installs as *Jellyfin Debug* next to the regular app. Android only updates an app signed with the same key. If the update is refused, the installed one has another key and has to be removed first, which also removes its login.

The color table for the LG C1 has not changed and stays with [R18](https://github.com/dustinreed-info/HyperHDR/releases/tag/fork-bundle-20261217-r18).

## Checks and limits

* HyperHDR: 15 test programs for color, delivery and timing, and 32 tests for the Twinkly tree. Android app: 63 engine and 27 probe tests. Jellyfin: 177. WLED: 19. PicCap page: 17. Capture service: 5 host suites plus frame transport and transparency.
* WLED 2612231 runs on eight ESP32 controllers with unchanged settings. The ESP8266 file has not been tried on hardware.
* Ambilight dev43 and Jellyfin tv.13 are installed on an onn 4K and start there. They have not been tried on a BRAVIA or a Fire TV Stick yet, where the previous versions run.
* HyperHDR, capture service and PicCap page run on an LG C1: picture back on the strip within seconds, settings unchanged, 64 MB of memory. Long-term use and other LG models have not been tested. Keep the old files at hand.
* The Ambilight app uses a development certificate and can be debugged. Keep it on a trusted network.

## Go back

Install the files you kept, or the ones from [R19.1](https://github.com/dustinreed-info/HyperHDR/releases/tag/fork-bundle-20261222-r19.1). Android does not install an older app over a newer one.
