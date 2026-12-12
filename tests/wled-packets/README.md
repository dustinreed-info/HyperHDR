# WLED packet buffer regression checks

Tests compile the actual v22 sender method with the real ColorRgb definition and a synchronous UDP recording model. The complete DriverNetWled class is separately compiled by the native webOS build. ProviderUdp::writeBytes copies the packet through Qt writeDatagram before returning.

Run `python3 tests/wled-packets/run.py --baseline`, then without `--baseline`, and with `--sanitize`. The baseline comes from the official v22.0.0.0 tag. Cases cover colored/black frames, protocol boundaries, indexed offsets through 65535 pixels, count-change behavior, write errors and 166-pixel/500-byte output. Warmed steady 166-pixel writes allocate 1000 packet buffers per 1000 frames originally and zero after this change. This allocator model is not a TV CPU benchmark or network-delivery/ESP-output measurement.

The wire behavior is preserved: DRGB header 02 ff through 490 pixels, then indexed DNRGB chunks of 489 pixels. The DDP sender stops on the first local write failure. A successful UDP write only indicates local acceptance.

Run `python3 tests/wled-packets/test_wled_timeout.py` with Qt Core development files to check both timeout modes, brightness overrides and state restoration. Run `node tests/wled-packets/dashboard.cjs` with `playwright-core` available and `CHROMIUM` pointing to a Chromium executable to exercise the dashboard with simulated replies.

After building both webOS components, run `bash tests/wled-packets/capture_compat.sh <HyperHDR-build> <PicCap-build>` to check the optional capture fields with the r2 and current FlatBuffers schemas. The test uses the host compilers from those builds.

## Picture quality

Run `bash tests/wled-packets/picture.sh --sanitize` with Qt Core development files and a C++20 compiler. The harness compiles the production RGBW mixer, color conversions, exponential interpolator and preview. For a reference run from the R5 sources, use `bash tests/wled-packets/picture.sh --r5`. The local transition changes one of 165 LEDs at 16 ms input and 8 ms output intervals with a 90 ms time constant. Times include the first 8 ms tick. The pulse lasts one input. The hue check sweeps the straight OKLab path between sRGB blue and green. The reconstruction check models the configured white point and intensity before physical dimming and dithering.

Run `node tests/wled-packets/preview.cjs` with the same Chromium setup as the dashboard test. The preview test uses synthetic colors and invalid image blobs. The default LED stream remains the mapped image. An administrator can request `rgbw: true` on `ledstream-start` to sample a successful local RGBW64 submission. The first reply can be empty. Samples older than 500 ms expire. The RGB triplets estimate combined output using the configured white die. Each entry in `white` is the corresponding drive level from 0 to 255. Physical brightness, current limiting, dithering and wall color are outside the preview.
