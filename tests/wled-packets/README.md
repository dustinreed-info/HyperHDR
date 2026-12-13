# WLED packet buffer regression checks

Tests compile the actual v22 sender method with the real ColorRgb definition and a synchronous UDP recording model. The complete DriverNetWled class is separately compiled by the native webOS build. ProviderUdp::writeBytes copies the packet through Qt writeDatagram before returning.

Run `python3 tests/wled-packets/run.py --baseline`, then without `--baseline`, and with `--sanitize`. The baseline comes from the official v22.0.0.0 tag. Cases cover colored/black frames, protocol boundaries, indexed offsets through 65535 pixels, count-change behavior, write errors and 166-pixel/500-byte output. Warmed steady 166-pixel writes allocate 1000 packet buffers per 1000 frames originally and zero after this change. This allocator model is not a TV CPU benchmark or network-delivery/ESP-output measurement.

The wire behavior is preserved: DRGB header 02 ff through 490 pixels, then indexed DNRGB chunks of 489 pixels. The DDP sender stops on the first local write failure. A successful UDP write only indicates local acceptance.

Run `python3 tests/wled-packets/test_wled_timeout.py` with Qt Core development files to check both timeout modes, brightness overrides and state restoration. Run `node tests/wled-packets/dashboard.cjs` with `playwright-core` available and `CHROMIUM` pointing to a Chromium executable to exercise the dashboard with simulated replies.

After building both webOS components, run `bash tests/wled-packets/capture_compat.sh <HyperHDR-build> <PicCap-build>` to check the optional capture fields with the r2 and current FlatBuffers schemas. The test uses the host compilers from those builds.

## Frame delivery and strip output

Expand **Ambilight diagnostics** and enable **Measure frame delivery and strip output**. This replaces the normal status request with one detailed request per second while the dashboard is visible. WLED build 2612132 provides post-limiter channel means on ESP32 for SK6812 and WS2805. Older receivers can report delivery counts without strip output. The requested URL always uses the configured controller.

The dashboard counts frames handed off to a bus separately from repeated LED refreshes. A replacement means a newer update arrived before a queued frame was shown. The p95 is the upper edge of the histogram bin that covers 95% of those handoffs since the previous controller sample. This interval ends at submission, before the strip latches. Channel means are one sampled frame, so small dither changes are expected. Neither a channel average nor an estimated wire time measures emitted light.

Run `bash tests/wled-packets/strip.sh` and `python3 tests/wled-packets/test_controller_poll.py` with Qt Core and Network development files. The latter uses in-memory replies. Run `node tests/wled-packets/dashboard.cjs` with Playwright and `CHROMIUM` set to a browser executable to check resets, compatibility and numeric exports.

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

## ICE A/B on WLED RGBW64

Enable WLED, DDP, 16-bit transport and ICE RGBW. Open **Live Preview → ICE A/B** on the selected instance with an administrator login. Refresh the page after installing both TV binaries. Comparison uses the same post-smoothing RGB input for the two engines. Click a zone or enter a zero-based LED index. Select side by side, a center split or the absolute channel difference at 4×. Choose RGB or White to inspect the allocation. The combined view can look identical even if the two white drives differ.

**Try Standard** and **Try Enhanced** use the draft for 30 seconds on the lights. Trial expiry is enforced by the output thread, so closing the browser still restores the saved engine. **Restore saved** ends a trial and discards edits immediately. **Save and apply** writes the selected engine, routing choice and both calibrations for every mode. **Undo last save** swaps the saved bank with its predecessor. Read-only installations allow trials. No restart or controller update is needed.

The first opening copies the configured mixer, intensity, white coefficients and near-black option to the profile bank. Settings are stored only after a save. Profiles live in the HyperHDR data directory in `ice-profiles-<instance>.json` and travel separately from database backups. Back up the file before moving or deleting instances. Device controls supply defaults. Saved profiles take precedence over the device mixer. Reset pair copies current device values into the selected draft. To restore inheritance for all modes, stop HyperHDR and move the instance file to a backup location.

Select **Use** to choose automatic routing or one forced profile. **Edit** chooses the draft being edited. In Auto, Game takes priority over SDR, HDR10, Dolby Vision and HLG. Base covers unknown and untagged sources. A supported PicCap build reports the range with capture samples. Profile changes affect the final RGBW mixer. The system LUT and pre-mixer color adjustments remain independent. HLG retains the existing HDR LUT. Game mode retains PicCap's existing smoothing request. For a fair comparison, keep scene smoothing, screen mode and brightness fixed.

### How to interpret the controls

- Standard runs the [upstream implementation](https://github.com/awawa-dev/HyperHDR/blob/9f0efe65889ec8e0dade87cf9f9ba6565414fb6a/sources/led-drivers/InfiniteColorEngineRgbw.cpp) and expands each byte by 257 for RGBW64. It follows the [ICE white controls](https://wiki.hyperhdr.eu/ICE-RGBW). Any zero coefficient disables W. Threshold 1 bypasses the ramp. Values below 1 use a linear ramp. Error feedback is active during eligible motion. Unchanged input reuses the last output.
- Enhanced retains the fork's emitter model and smooth ramp. A zero coefficient removes one extraction constraint. All zeros disable W. The supported intensity is 0.5 to 5 and each coefficient is 0 to 1. Model the installed die using observations or measurements. Avoid assuming that all strips sharing an SK6812 label have the same spectrum or efficiency. Start at your existing white calibration.
- **RGB reserve** reduces the W transfer in tinted scenes by the chosen amount times squared relative chroma. The remaining signal stays in RGB. Neutral or fully saturated input and threshold bypass are unaffected for a neutral emitter. A value of zero retains R9 behavior.
- **Full precision** delegates quantization to the receiver. **Round first step** is the existing near-black option. **Steady first step** uses separate on and off boundaries of 154 and 103 in 16-bit codes. These options apply only when all four channels are below 257. Hysteresis can suppress very faint details and retain a previous step in the transition band. Check shadows both close to the wall and from your seat.
- The paired view uses the same device white point and intensity for both reconstructions. Estimated Y and white share use weighted RGB drive (0.2126 R, 0.7152 G, 0.0722 B) before display clipping. These are electrical proxies. Spectral output, controller dithering, current limits, optics and paint can all change perceived brightness.
- **Export readings** contains a rolling window of at most 100 paired snapshots, pre-controller RGBW drive in 16-bit units, transition totals and calibration. The four cumulative arrays contain absolute W steps and rounded dark transitions for A then B. Only successful local submissions advance measurements. Dark transitions count a change of any rounded channel when both pixels are below two steps. Noise, movement and real fades can all change that count. The per-LED graph is sampled. A session break or calibration change resets the comparison window. Paired monitoring is capped at 1,024 LEDs for bounded memory.
- **Export profiles** includes only the profile bank. Import accepts a version 1 bank up to 16 KiB. Files open as drafts. Select **Copy pair** to duplicate both engines from one profile to another before changing a control.

### Reproducing the comparisons

With the project Qt development files and Git history available, fetch the two pinned reference commits if the clone is shallow. The test builds upstream and R9 into separate host translation units. The Afterglow probe requires PyAV, NumPy and OpenCV. It uses 30 consecutive frames at each of 13 timestamps and 165 synthetic edge zones. Use the same two original files as the resolution tests. HDR input is compared as decoded codes before the TV LUT. Seek discontinuities contribute to temporal statistics.

```sh
python3 tests/wled-packets/ice_afterglow.py DIRECTORY /tmp/ice-traces
bash tests/wled-packets/ice_compare.sh /tmp/ice-traces/SDR.rgbf /tmp/ice-traces/HDR10.rgbf
bash tests/wled-packets/ice_compare.sh --sanitize
node tests/wled-packets/ice_studio.cjs
```

The host timing rows use 0 upstream, 1 R9, 2 Standard, 3 Enhanced and 4 both. Ignore timings under sanitizers. The accuracy rows use 0 upstream/Standard, 1 R9/default Enhanced, 2 Enhanced with reserve 0.5 and Steady first step, and 3 Enhanced with reserve 1 and Round first step. The neutral ramp tracks reconstructed red plus the white contribution before receiver processing. The tests check historical output at the reference neutral 0.20 / 1.8 settings. The threshold 1 correction intentionally changes behavior relative to R9.

Use the same warm-up, capture path and scene for live trials. Measure the closed case and run the R9 preview probe separately from A/B. Compare RGBW64 TX, receiver packet deltas, fresh presentation histograms and visible response independently. For the orbit clip, compare each engine's brightest zone and the extent of the trail. Also test a neutral ramp and near-black hold because highly saturated motion can leave W inactive.

### Evaluating the mixer changes

See [the review of #1668](https://github.com/awawa-dev/HyperHDR/pull/1668), the [ICE guide](https://wiki.hyperhdr.eu/ICE-RGBW) and the [emitter tests](https://www.hyperhdr.eu/2026/08/homelab-part-ii-new-12v-sk6812-rgbw.html). The comparisons here concern mixer outputs before the receiver. Both engines share the same smoothing and input calibration.

1. **White point.** For a nonnegative input x and coefficients p in [0,1], Standard uses m = min(xᵢpᵢ). Before rounding, pᵢm ≤ xᵢ. Reducing any coefficient can only maintain or decrease m and the amount passed through the gate. Any zero makes m zero. A reciprocal with an epsilon in place of zero can request full white from a near-black neutral. R9 already guarded the all-zero case. Enhanced interprets nonzero coefficients as the RGB components supplied per unit of white. Lower values can start W earlier, so keep that interpretation separate. Both engines now treat threshold 1 as a bypass. R9 previously disabled W there.
2. **Rounding and saturation.** A nearest-step W decision deviates by at most half a W step from the unclipped target. In bypass at intensity 1.8, neutral input 1 rounds to W = 1, with a nominal contribution of 1.8. Flooring would delay the transition and bias it downward. A 0.20 threshold blocks that example. Even a zero threshold retains a ramp, though W can activate at darker levels than under the 0.20 setting. A separate limit occurs at intensity 0.5 on full neutral in bypass. Standard subtracts the requested 510 white codes before clipping W to 255, leaving RGB zero. Enhanced caps W before subtraction and retains approximately half of full RGB in that case.
3. **Temporal behavior.** Standard includes the previous RGB residual during same-direction motion. That can cross a W rounding boundary on either side. It compensates in RGB on the same tick and holds the last output on unchanged input. Enhanced hands higher precision values to the receiver, which has its own timing and quantization. A die whose output differs from the modeled RGB equivalent can make either transition visible. The gate, RGB reserve and optional shadow hysteresis target different effects. Compare the first two on tinted highlights, the last one on a dark fade. Check for lost detail.
4. **Carry.** The reference stress sweep found a maximum absolute RGB carry of 2.27889 drive units. Each sample stayed within max(0.5, intensity / 2). We found no growing error in this sweep. A fixed ±1.5 clamp would alter legitimate high-intensity samples. Standard therefore keeps the original feedback. This finite grid includes all UI threshold and intensity steps, all zero masks and selected fractional white points. It cannot establish bounds on every possible time sequence.

The model assumes linear, simultaneous RGB and W contributions. LED spectral response, power limiting, low-level PWM, receiver presentation cadence and wall color all affect the observed result. A smaller reconstruction error alone cannot select the better engine. Measure the same patch from the same position, with fixed exposure and white balance, before making a physical claim.

For a read-only motion report, install websocket-client and run the probe against the selected instance on a trusted network. Start playback at 132 s using the same input and player mode for each run.

```sh
python3 tests/wled-packets/preview_bench.py ws://HOST:8090/ --instance 1 --seconds 32 --ice --min-peak 60
```

The probe samples distinct paired snapshots at about 10 Hz. It counts samples with at least one Standard channel at or above the chosen drive, and reports the number with zero W, peak and summed W in 8-bit equivalents. Compare sums within a run or normalize by sample and LED counts. Peaks use the first maximum across all channels, with wraparound at the strip ends. A tie, a changed white allocation or a flat field can shift this index. Restrict this metric to moving highlights. Use the panel's full-tick variation counters for flicker investigation.

## R11 LED area assignment

Use **Live Preview → Sampling map** with the LED overlay enabled. The live selector changes the running instance, including the lights. Selecting the previous mode restores it. Closing the preview stops streaming and leaves the live selection active. Restarting HyperHDR reloads the saved assignment. To keep a choice, save **LED area assignment** in the color configuration. The original rectangular layout, wiring order and ICE profiles remain separate.

**Edge focus** keeps configured sampling bounds and calculates neighboring centers along each edge. In overlapping areas the weight tapers toward the next LED. Near a corner shared by two edges, the mapper fades across the diagonal. It identifies the edge before scaling to the detected picture. Cropping therefore moves the sample positions with the picture without reclassifying a side as a top edge. With sparse sampling, the outer two lines of each focused box retain every pixel. Their weights account for the greater sampling density. Inside, a fixed permutation covers every row and column of a four-pixel tile. The index and weight tables are built on geometry changes.

The shaded 4×4 map shows summed spatial weights relative to the strongest cell in each selected zone. Chroma weighting and subtitle treatment depend on image content and are excluded. Hover selection uses the cell under the pointer. The grid is a coarse guide to overlapping areas. It cannot show optical diffusion or the final wall color. Grouped and interior boxes retain Advanced averaging. Narrow areas under four pixels in either dimension fall back to the existing sampling grid. For non-perimeter layouts, unusual corner geometry or very sparse strips, compare with Advanced before saving. A focused highlight can look brighter and thin, moving textures can become more visible.

### Reproduce the picture checks

Use the two original 4K60 Afterglow files. The frame export needs about 515 MiB of scratch space. Run with Qt Core, a C++20 compiler, PyAV, NumPy and OpenCV.

```sh
python3 tests/wled-packets/ice_afterglow.py DIRECTORY /tmp/edge --frames
bash tests/wled-packets/sampling.sh --csv /tmp/sweep.csv /tmp/edge/SDR.rgb /tmp/edge/HDR10.rgb
bash tests/wled-packets/sampling.sh --sanitize /tmp/edge/SDR.rgb /tmp/edge/HDR10.rgb
node tests/wled-packets/preview.cjs
```

The fixture uses 53 top, 32 right, 49 bottom and 31 left zones. The synthetic spot is 7×9 pixels on black. Target share divides the intended zone's linear red by the total across the layout for 47 centered patches. The motion test shifts the spot one pixel per frame through 512 positions and compares its known center with the red-weighted centroid. CSV mode 0 is Advanced and 1 is Edge focus. Only positive responses are written. The video rows summarize per-LED channel maxima and the brightest channel per frame. Each trace covers 390 frames before the panel LUT, ICE and smoothing. Compare timing without sanitizers. Check subtitle rejection, corner continuity, full-field color and the near-black ramp separately on the wall.

### DDP timing

On a trusted LAN, install websocket-client and run the following with the WLED controller's IPv4 address. The script prompts locally for HyperHDR access, then reads two receiver histogram snapshots over HTTP. Use one instance and the matching controller with an uninterrupted RGBW64 stream. This probe leaves video streaming off.

```sh
python3 tests/wled-packets/preview_bench.py ws://HOST:8090/ --instance 1 --pacing WLED_IP --seconds 60
```

Compare the counts within 2 ms, above 16 ms and above 50 ms at each stage. The first stage records successfully submitted frames. Receiver callback counts datagrams. Compare these directly only for one datagram per frame, up to 180 RGBW64 LEDs. Host and device windows have separate endpoints. A histogram cannot pair a particular submission with an arrival. Receiver timing statistics can lag by a cache interval. The fresh presentation count excludes dither repeats and packets replaced before show. The Overview and its export also show the sender's short and long intervals per second. IPv4 TOS 160 corresponds to the requested CS5 marking. This is socket readback. Confirming network treatment requires additional evidence.

### Live and Smooth timing

The browser defaults to **Live**, which keeps the newest available frame. Select **Smooth +150 ms** to absorb short delivery gaps. The viewer holds up to 24 JPEG samples within 4 MiB and decodes at most three frames ahead. These are browser limits. No smoothing delay is added to the physical LED path. A slow browser or a stall longer than the buffer can still skip frames. The timing choice is saved in that browser. Set it to Live for the lowest preview latency.

Run `node tests/wled-packets/preview-buffer.cjs` for deterministic burst, overflow, invalid input and restart cases. The existing `preview.cjs` Chromium test exercises the default path.

For a standalone viewer, use `python3 resources/scripts/portable_preview.py Viewer.html --target "TV" 192.168.1.20 1` with the intended LAN address and active instance number. Repeat the target option for more devices. This generated file defaults to Smooth, has no persistence, and contains the private addresses. Open it locally in a browser with createImageBitmap support. Allow local network access if prompted and check the displayed destination before signing in. Use a trusted LAN because WebSocket traffic on port 8090 is unencrypted. The viewer reads the layout after login and subscribes to a session-specific preview. It cannot start capture, change outputs or renew Android consent. Closing the page ends the connection.

The `?preview=1` link opens the viewer after login. Confirm the selected instance, especially on systems with more than one output. Hover over the frame counters to check the instance, address count, skips and repeats. Buffer changes count video plane rotations. Input counts deliveries and can include still pictures. Smooth reuses the displayed JPEG on metadata-only repeats and keeps the LEDs on their own clock. Closing the stream or changing the generation clears the reference.

### Optional WLED handoff

Keep the existing settings for the legacy power behavior. With DDP and WLED realtime timeout enabled, the additional stream-only option leaves power, brightness, presets and restoration to WLED. HyperHDR checks that realtime reception is enabled with a finite timeout before streaming. During shutdown it sends neither a final black frame nor a saved state. Check the reported `handoffMs` on the output in the ambilight response. This duration excludes any transition performed by the controller. The option defaults to off. A saved off state in the regular timeout mode uses a one-time immediate transition on restore.

## R15 delivery and picture experiments

In Live Preview, open **Timing** and enable **Link WLED**. The viewer polls the selected controller through HyperHDR about once per second while painting. It subtracts the controller sample age from the server clock and links that reading to the closest preview input within 150 ms. Timing exports include the measured offset. A sample covers many pushes. It cannot associate an individual LED presentation with a specific picture or measure optical latency. A reboot, counter reset or stale sample breaks the comparison. The receiver's age excludes the HTTP request transit time.

The dashboard separates updates superseded within 2 ms from all replacements. A PUSH during a delayed repeat counts a scheduling opportunity. The count alone cannot say whether that frame would otherwise have missed the bus.

**Adaptive RGBW** in ICE comparison is an optional Enhanced profile setting. Try it with Full precision. Small dark changes and the white output have a 24 ms smoothing time scale. White damping fades out between one and eight 8-bit input codes of change. A fully extinguished channel stays off. Bright tints use more RGB while preserving the estimated combined signal. Existing profiles work without this key. Before returning to firmware that requires exactly five Enhanced fields, restore a saved pre-R15 profile bank.

**Limit queued RGBW64 updates** in WLED device settings is optional. On Linux and Android it checks the UDP socket queue during periodic output at 100 Hz or faster, up to 180 RGBW64 addresses. A nonempty queue can defer a refresh until 24 ms after the last submission. At the first clear tick, the latest colors are used. Multi-packet frames, manual writes, shutdown, and unsupported sockets use normal delivery. Sender counts measure successful submissions, excluding deferred ticks. Queue bytes include socket overhead. They cannot establish network delay.

## R16 preview and output recovery

**Adaptive** is an optional Live Preview mode. It starts with an 80 ms reserve and adjusts between 6 and 120 ms using excess arrival time relative to the lowest observed transit offset. The estimate decays by 20 ms per second on clean links. The viewer changes its delay gradually, drops overdue frames together with their overlays and resets its estimate when the stream changes. The footer shows the current reserve. Timing exports include its value at receipt in `bufferMs`. Live, Paced and Smooth keep their previous behavior.

When experimental WLED queue limiting is enabled, an input transition into or out of black, a quarter-scale channel change at any address, or a change of at least one sixteenth at one eighth of the addresses bypasses the queue delay. The reference is the last successfully submitted input. `priorityWrites` counts bypass attempts. Actual bus timing depends on the network and receiver. Pacing remains off by default.

Identification uses a separate frame, including on static input. The test runs red, green and blue for 1.5 seconds each. The latest input returns when the test ends or is canceled. Output shutdown sends black through separate storage as well.

Run the following from the repository root.

```sh
python3 tests/wled-packets/test_output_override.py
python3 tests/wled-packets/test_wled_pacing.py
node tests/wled-packets/preview-buffer.cjs
node tests/wled-packets/preview.cjs
```

The Python tests compile the actual device methods with a deterministic clock, an instrumented output and a simulated UDP queue. The first Node test covers network bursts and recovery. The second needs Chromium and Playwright.

## R17 congestion and preview timing

With RGBW64 DDP at 100 Hz or faster, the Linux sender counts stretches of at least 50 ms when every sampled socket queue reading is positive. A clear reading, unsupported query or more than 20 ms between readings breaks the stretch. Live Preview shows these counts under Timing → Link WLED and exports the difference as `queueRuns50`. Each observation measures queued socket memory. It cannot locate a radio fault or establish packet expiry. The counter works with queue limiting off.

Adaptive now settles at 6 ms on a clean connection and reserves up to 120 ms on a variable one. It allows 24 ms of catch-up for a late image, which can avoid losing a draw when three frames arrive together. Live and fixed buffers retain their behavior.
