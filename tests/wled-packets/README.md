# WLED packet buffer regression checks

Tests compile the actual v22 sender method with the real ColorRgb definition and a synchronous UDP recording model. The complete DriverNetWled class is separately compiled by the native webOS build. ProviderUdp::writeBytes copies the packet through Qt writeDatagram before returning.

Run `python3 tests/wled-packets/run.py --baseline`, then without `--baseline`, and with `--sanitize`. The baseline comes from the official v22.0.0.0 tag. Cases cover colored/black frames, protocol boundaries, indexed offsets through 65535 pixels, count-change behavior, write errors and 166-pixel/500-byte output. Warmed steady 166-pixel writes allocate 1000 packet buffers per 1000 frames originally and zero after this change. This allocator model is not a TV CPU benchmark or network-delivery/ESP-output measurement.

The wire behavior is preserved: DRGB header 02 ff through 490 pixels, then indexed DNRGB chunks of 489 pixels. The DDP sender stops on the first local write failure. A successful UDP write only indicates local acceptance.

Run `python3 tests/wled-packets/test_wled_timeout.py` with Qt Core development files to check both timeout modes, brightness overrides and state restoration. Run `node tests/wled-packets/dashboard.cjs` with `playwright-core` available and `CHROMIUM` pointing to a Chromium executable to exercise the dashboard with simulated replies.

After building both webOS components, run `bash tests/wled-packets/capture_compat.sh <HyperHDR-build> <PicCap-build>` to check the optional capture fields with the r2 and current FlatBuffers schemas. The test uses the host compilers from those builds.

## Picture quality

Run `bash tests/wled-packets/picture.sh --sanitize` with Qt Core development files and a C++20 compiler. The harness compiles the production RGBW mixer, color conversions, exponential interpolator and preview. For a reference run from the R5 sources, use `bash tests/wled-packets/picture.sh --r5`. The local transition changes one of 165 LEDs at 16 ms input and 8 ms output intervals with a 90 ms time constant. Times include the first 8 ms tick. The pulse lasts one input. The hue check sweeps the straight OKLab path between sRGB blue and green. The reconstruction check models the configured white point and intensity before physical dimming and dithering.

Run `node tests/wled-packets/preview.cjs` with the same Chromium setup as the dashboard test. The preview test uses synthetic colors and invalid image blobs. The default LED stream remains the mapped image. An administrator can request `rgbw: true` on `ledstream-start` to sample a successful local RGBW64 submission. The first reply can be empty. Samples older than 500 ms expire. The RGB triplets estimate combined output using the configured white die. Each entry in `white` is the corresponding drive level from 0 to 255. Physical brightness, current limiting, dithering and wall color are outside the preview.

## Inspecting the picture

Run `bash tests/wled-packets/sampling.sh --sanitize` for the production sampling map and layout correction tests. Select **Sampling map** with LEDs enabled in Live preview. The teal outline follows the applied crop. White boxes enclose retained positions after sparse sampling and edge trimming. Point or tap to inspect the JPEG color and the nearest overlapping mapped LED. Gold outlines show regions sharing a group. Counts are local to each box before grouping and per-frame subtitle filtering. The combined preview pairs the map and mapped colors with the image. Older clients using separate subscriptions should compare a still frame.

An authenticated administrator can request `sampling: true` on `ledstream-start`. The result includes the capture dimensions, applied borders in top, bottom, left, right order and one box per LED. Each box contains x, y, width, height, count and group. Empty regions are null. Unicolor reports a single whole-frame region. A missing or stale source gives an empty map. RGBW output takes precedence if both flags are requested.

If the same administrator also subscribes to live video, the mapped and RGBW streams include a compact `crop` with the capture width, height and applied borders while a fresh map exists. The live preview fits the entire image into the dialog, then draws the colored LED outlines and numbers along the active picture. Sampling map continues to show the actual sample boxes in full-frame coordinates. With video off the LED layout fills the panel.

For a visual check, play a 4∶3 picture with black side bars. Switch between Mapped input, ICE output and White only. Both rows of side LEDs should line up with the inner edges of the bars. Resize the dialog and switch back to a full-width source. Check that the overlay expands when the applied crop clears and the picture keeps its aspect ratio.

## Optional HDR color test

Run `python3 tests/wled-packets/test_hdr_orange.py` with NumPy. For an HDR YUV capture where an orange reference appears red, try `python3 resources/scripts/hdr_orange.py original.3d candidate.3d --strength 0.10` on a copy of the uncompressed three-section HDR table. The script refuses an existing output file. Zero preserves every value. Test with a distinct filename before choosing an override. Compare the preview against the same still on the display, including neutral colors, reds and faces. Use the original LUT to revert. This adjustment is specific to the display and signal path. It leaves the RGB and ordinary YUV sections untouched.

## Warm LED calibration

Use this when the captured video looks right but the LEDs shift orange toward yellow or yellow toward green. The orange and yellow green-reduction settings apply after gamma and saturation, before minimum backlight and smoothing. Both default to zero. A value of 0.20 removes 20% of the green above the common RGB floor at the selected color anchor. Intermediate hues blend the two settings.

Run `bash tests/wled-packets/picture.sh --sanitize` for the RGB ramps and white-channel floor checks. For an on-device comparison use a still with broad pink, red, orange, yellow and cyan patches reaching the edges. Compare the middle of each patch in ICE output with the mapped input at the same LED. A temporary `adjustment` on the current instance accepts `orangeGreenReduction` and `yellowGreenReduction` in the range 0 to 0.50. Check the physical wall, then check a neutral ramp before saving. Both controls can be set back to zero independently of the HDR capture table.

The **Brighter** button lifts midtones in live video and Mapped input by default. Its state is stored in the browser. Toggle it off to view the original colors. Compare a preview RGB reading and a downloaded screenshot before and after toggling. Both should keep the original values. ICE output and White only should keep the same LED colors in either mode.

For an amber comparison, keep orange and yellow reductions fixed. Try a temporary `amberGreenBoost` of 0.06 on a broad amber patch between orange and gold. Its default is zero and the maximum is 0.10. The strongest adjustment adds 6% of the green above the common RGB floor when the green to red ratio above that floor is 1∶2. Check the neighboring orange and yellow patches and a neutral ramp before saving.

## Stabilizing dark edges on 8-bit strips

In Light sources, select WLED, DDP, 16-bit output and ICE RGBW. Enable **Reduce near-black flicker on 8-bit strips (RGBW64)** to try it. The option is off by default. If all four mixed channels are below 257 in 16-bit units, each rounds to 0 or 257 at the midpoint. At or above one full step on any channel the entire pixel retains its original values. The ICE preview uses the same submission buffer. Check black edges from your seat and up close, then watch a slow shadow gradient. Very faint colors can disappear or shift hue. Dithering and power limiting still run on the receiver.

## Comparing the Afterglow chart

Use the six warm stripes from red through yellow across the top and in reverse along the bottom. Hold the chart full screen on the same source, in the same display mode, through both measurements. With Python 3 and websocket-client installed, run these commands on a trusted local network. Replace the URL and instance with your own. Enter the administrator password at the prompt.

```sh
python3 resources/scripts/afterglow.py --live ws://tv.local:8090/ --instance 1 > before.json
python3 resources/scripts/afterglow.py --live ws://tv.local:8090/ --instance 1 --before before.json > after.json
```

Each five-second run uses the active sampling boxes to find the middle of each stripe. The tool checks the mirrored colors, skips the first half second of the stable run and reports median mapped RGB and estimated ICE RGB plus the white drive. The green ratio error is 255 times mapped green divided by mapped red, minus the reference green code. It describes the warm ramp only. Display tone mapping and wall reflection affect the visible result. The two preview streams are asynchronous.

Use `--trace file.ndjson` for a saved trace. Each line contains a JSON array with elapsed seconds, mode (`sampling` or `rgbw`), flat RGB bytes, white bytes or null, applied crop or null, and optionally the sampling boxes when they change. Supply the boxes on the first sampling row. Only uncropped, mirrored references with at least five paired samples after warm-up qualify.

### Experimental HDR recovery

For compatible PicCap NV12 input, an administrator can request `warmChart: true` on `current-state / ambilight`. When the mirrored ramp matches, the live report includes six YUV samples taken before tone mapping. Use the same HDR10 playback path and the actual LUT used to produce the report. An offline LED trace alone cannot supply those measurements.

```sh
python3 resources/scripts/hdr_orange.py current.3d trial.3d --strength 0 --afterglow before.json
```

This writes a new uncompressed file. A strength of zero skips the separate orange lift. The optional recovery uses the measured red, vermilion and orange chroma angles to set a green floor near clipped vermilion. It rejects indistinguishable anchors and a mismatched source table. The HDR RGB and plain YUV tables remain byte-identical. Keep the previous LUT, compare the result with the chart and real scenes, and check saturated reds and skin tones before retaining any override. No profile is installed by the script.

Run `python3 tests/wled-packets/test_afterglow.py` and `python3 tests/wled-packets/test_hdr_orange.py` for the offline checks.

## Measuring Live Preview

Select Auto, 30, 60, 120 or 144 FPS. These are ceilings. Auto allows up to 144 with video enabled. Encoding pressure and a backed-up socket can temporarily reduce the ceiling to 60, 30 or 15. After five seconds without pressure the ceiling can rise a step. Closing the dialog or hiding the tab stops streaming.

With video on, **Capture** reports PicCap video buffer changes where available. A changed address alone cannot establish distinct picture content. **Input** counts frame deliveries when that signal is unavailable. **JPEG** counts newly encoded images sent. **Video** counts image draws. **Render** counts browser preview paints, including overlay updates on a reused image. **LED TX** counts LED device submissions, including smoothing ticks. Hover over the rates for repeats, processing time and the age of the ICE sample. Receiver presentations and optical refresh require separate measurements.

Administrators can supply `fps` (0 for Auto), `generation` and `overlay` (none, input, sampling, output or white) on `ledcolors / imagestream-start`. The combined stream replaces a standalone LED subscription. Each `ledcolors-preview-update` result precedes its binary JPEG. A repeat references the last JPEG in that generation and sends metadata alone. Discard stale generations. The mapped colors and crop belong to that input. ICE and White use the latest available RGBW64 submission, which can precede the image. Omit `fps` for the legacy binary stream.

Run these probes separately on a trusted network with Python and websocket-client installed. Enter the administrator password at the prompt. Close other previews and keep the same source and scene for each trial. The first command can run against R8. The second requires R9.

```sh
python3 tests/wled-packets/preview_bench.py ws://tv.local:8090/ --instance 1 --legacy --seconds 60
python3 tests/wled-packets/preview_bench.py ws://tv.local:8090/ --instance 1 --fps 120 --seconds 60
```

The probe discards the first two seconds. It compares consecutive JPEG hashes in memory. Camera noise and small changes can produce new hashes. Server age runs from the processed input snapshot to dispatch. Network and browser latency are outside that interval. Use the live meter separately for browser rates.

To exercise the ceilings and recovery without a TV, run the following from the repository root.

```sh
c++ -std=c++17 -Iinclude tests/wled-packets/pacer.cpp -o /tmp/preview-pacer
/tmp/preview-pacer
```

The [border tests](../blackborder/README.md) cover 4:3, letterbox, subtitles and fades at 384×216, 512×288, 640×360 and 768×432. For spatial comparisons, install PyAV, NumPy and OpenCV, then run `python3 tests/wled-packets/afterglow_quality.py DIRECTORY` with Afterglow-4K60-SDR.mp4 and Afterglow-4K60-HDR10.mp4 in DIRECTORY. The 30 frames per file use identical timestamps at all sizes. Preview error compares grayscale JPEG luma codes with a direct 1280×720 reduction. Zone and near-black errors use RGB area means. Peaks and motion measure maximum luma loss and the fraction of matching brightest zones over the 12 orbit samples. This model omits the TV scaler, tone mapping, custom LED layout and physical room.
