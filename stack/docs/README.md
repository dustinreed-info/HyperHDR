# Ambilight R19.1

One set of matching versions for the whole chain: player, lights app, TV engine, capture and LED controllers. The sources are the `ambilight/main` branch of five repositories, all tagged `fork-bundle-20261222-r19.1`. [manifest.json](manifest.json) lists the exact commits and checksums.

| Part | Version | File | For |
| --- | --- | --- | --- |
| [HyperHDR](https://github.com/dustinreed-info/HyperHDR/tree/fork-bundle-20261222-r19.1) | R19 | `hyperhdr` | LG webOS, ARMv7 |
| [Capture service](https://github.com/dustinreed-info/hyperion-webos/tree/fork-bundle-20261222-r19.1) | R19 | `hyperion-webos`, `libvtcapture_backend.so`, `libhalgal_backend.so` | LG webOS, ARMv7 |
| [PicCap page](https://github.com/dustinreed-info/piccap/tree/fork-bundle-20261222-r19.1) | 0.5.3 | `PicCap-frontend-r17.zip` | LG webOS |
| [WLED](https://github.com/dustinreed-info/WLED/tree/fork-bundle-20261222-r19.1) | build 2612212 | `WLED_17.0.0-devV5_*` | classic 4 MB ESP32, NodeMCU ESP8266 |
| [Ambilight for Android TV](https://github.com/dustinreed-info/HyperHDR/tree/fork-bundle-20261222-r19.1/android) | 18.0-dev42 | `Ambilight-R19-Android-dev42.apk` | Android TV 9 or later |
| [Jellyfin for Android TV](https://github.com/dustinreed-info/jellyfin-androidtv/tree/fork-bundle-20261222-r19.1) | 0.20.3-tv.12 | `Jellyfin-R19.1-AndroidTV-0.20.3-tv.12.apk` | Android TV and Fire TV 7 or later |

The two Android apps are separate downloads. The zip holds everything else.

## What is new in R19.1

Only the Jellyfin app changed. If you have R19, this is the only file to update.

* An episode without a picture of its own shows artwork of its series in Continue watching, Next up and other lists, and on its detail page. Before, it showed a TV symbol or nothing.
* New launcher picture for debug builds: a TV with light around it.

## What is new since R18

**HyperHDR**

* One source for webOS and Android.
* An instance that falls behind skips old pictures. Before, several open previews could fill the memory and block the web page.
* New option to match mixed colors to the white LEDs, off by default. Dark gray no longer turns blue.
* The web page returns to the instance used last. JSON client sockets are freed on disconnect.

**Capture service**

* Fixes from the original project: capture restarts when its rate does not fit the video, video restarts are synchronized, and a server that closes the connection no longer causes a busy loop.
* `libhalgal_backend.so` and the PicCap page are the same files as in R18.

**WLED**

* Security and stability fixes from the original project, including checks against requests from other sites.
* New setting for the white tone of live pictures under Settings > Sync. The default keeps the previous behavior.

**Ambilight for Android TV**

* Takes film colors straight from a player on the same device, without screen sharing. The onn needs this for HDR and Dolby Vision.
* The lights stay on for up to 10 seconds when the TV answers late on a crowded Wi-Fi.
* The film gets its lights back after the app restarts.

**Jellyfin for Android TV**, new in this bundle

* Sends film colors to the Ambilight app. HDR films light the lamps as brightly as ordinary ones.
* Subtitle and playback fixes on top of the current original version.
* Debug builds have their own picture in the launcher, so they are easy to tell from the regular app.

## Install

Check the files first with `sha256sum -c SHA256SUMS`. Back up settings before each step and keep the old files.

1. **LG TV:** put the new `hyperhdr`, `hyperion-webos` and `libvtcapture_backend.so` beside the installed ones and keep a copy of the old files. Stop PicCap, then HyperHDR. Swap the files, start HyperHDR, then PicCap.
2. **WLED:** see [WLED.md](WLED.md).
3. **Android TV:** `adb install -r Ambilight-R19-Android-dev42.apk`, then the Jellyfin app the same way. Install the Ambilight app on both the player and a paired BRAVIA.

The Jellyfin app installs as *Jellyfin Debug* next to the regular app. Android only updates an app signed with the same key. If the update is refused, the installed one has another key and has to be removed first, which also removes its login.

The color table for the LG C1 has not changed and stays with [R18](https://github.com/dustinreed-info/HyperHDR/releases/tag/fork-bundle-20261217-r18).

## Checks and limits

* HyperHDR: 15 test programs for color, delivery and timing, and 32 tests for the Twinkly tree. Android app: 63 engine and 27 probe tests. Jellyfin: 177. WLED: 19. Capture service: 5 host suites plus overlay transparency and frame transport.
* WLED 2612212 runs on eight ESP32 controllers. The ESP8266 file has not been tried on hardware.
* Ambilight dev42 runs on an onn 4K and a BRAVIA, Jellyfin tv.12 on an onn 4K and a Fire TV Stick.
* The `hyperhdr` file for webOS runs on an LG C1: picture back on the strip within seconds, settings unchanged, steady memory at about 70 MB. Long-term use and other LG models have not been tested. Keep the old file at hand.
* The Ambilight app uses a development certificate and can be debugged. Keep it on a trusted network.

## Go back

Install the files you kept, or the ones from [R18](https://github.com/dustinreed-info/HyperHDR/releases/tag/fork-bundle-20261217-r18). Android does not install an older app over a newer one.
