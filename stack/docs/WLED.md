# WLED 2612212

For SK6812 RGBW and WS2805 strips. [Source](https://github.com/dustinreed-info/WLED/tree/fork-bundle-20261222-r19.1)

1. Confirm the board: classic ESP32 with 4 MB, or NodeMCU ESP8266. The files do not fit an ESP32-S2, S3 or C3.
2. Save settings and presets under Config > Security & Updates.
3. Upload `WLED_17.0.0-devV5_ESP32.bin` or `WLED_17.0.0-devV5_ESP8266.bin.gz` on the update page.
4. Open `/json/info` and check that `vid` is `2612212`. All settings stay as they were.

## What changed since 2612171

* Fixes from the original project: update handling, uploads and settings refuse requests from other sites, a crash after Wi-Fi drops, buffer overflows in JSON and infrared code, incomplete replies from `/json/fxdata`.
* **Opening a controller by a name from your own registered domain** can now be refused by the new protection. Use its address or its `.local` name, or build with `WLED_LOCAL_DOMAIN`.
* **Realtime white** under Settings > Sync fixes the white tone of live pictures from 0 (warm) to 255 (cold). At -1 it follows the main segment, as before.
