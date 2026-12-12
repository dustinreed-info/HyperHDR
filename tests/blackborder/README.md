# Blackbar detector regression tests

Build and run with the Qt Core development package, without TV hardware:

```sh
cmake -S tests/blackborder -B build/blackborder-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build/blackborder-tests
ctest --test-dir build/blackborder-tests --output-on-failure
```

The tests use HyperHDR's actual detector and image classes. Synthetic frames
reproduce [issue #821](https://github.com/awawa-dev/HyperHDR/issues/821), including
wide two-line captions that cross Letterbox mode's fixed bottom scan positions.
They also cover configurable top/bottom samples, invalid or empty selections,
asymmetric bars, aspect-ratio changes, threshold boundaries, completely black
frames, bright picture content, and small or empty images.

In **Image processing → Blackbar detector**, enable detection and select
**Subtitles**. The bottom scans default to 10% and 90% of the image width; select
different positions if your captions overlap those samples. The mode detects top, bottom and side bars independently. It tests
selected columns relative to the active picture after finding the side bars. Subtitles inside the active picture are still included in
LED color sampling. Existing modes and their default selection are unchanged.

These fixtures validate the algorithm, not real-world capture performance or
subtitle coverage across different players. TV playback remains a manual check.

## Web UI

Existing Letterbox mode:

![Letterbox settings](screenshots/letterbox.png)

Subtitles mode with custom top scan positions:

![Subtitles settings](screenshots/subtitles.png)

## Fade and aspect transitions

Subtitle mode checks a sparse interior grid when an existing crop becomes unmeasurable. After a dark frame it holds new inward crops for 750 ms and discards pre-fade evidence. An edge can still reopen during the hold. If one bar shrinks while another grows, expansion happens first and the new crop requires the normal acquisition delay. A simulated monotonic clock tests the hold boundary, repeated fades, reset, and transitions between pillarbox and letterbox.

## Verifying the crop in Subtitles mode

In **Live Preview → Sampling map**, the teal outline follows the **Applied** crop. The **Detected** row shows the original scan before confirmation and the blur margin. Both use capture pixels in top, bottom, left, right order. A pending count tracks supporting frames for a candidate. An uncertain reading means the scanner could not locate all four edges. With a valid lock the lights continue to use it during a fade. Whole-frame averaging bypasses this mapping.

For pictures at least 16 pixels across and high, the scanner checks a candidate at 17 positions along each affected edge. A transition needs contrast and coverage across the edge. A new, isolated bar needs more support than a pair. Measurements below three pixels are treated as edge noise and a two-pixel tolerance protects an established boundary. The configured blur margin is applied separately and clamped to leave a valid image. Thin real bars and very dark edges can therefore remain uncropped. Small, aligned overlays and sustained black rectangles can still resemble real bars.

A clear initial picture can initialize immediately. Subsequent inward moves require the configured number of supporting frames. The inconsistency budget covers the whole candidate streak. A valid new estimate can replace a lock along the same axis. At the tested setting of 15 frames, three consecutive full-picture scans with broad support reopen the picture. Other expansions use four frames or 15 for an isolated change against a locked opposite bar. A shorter configured count still takes precedence.

## Replaying identical input

Run from the repository root after building the tests above. The synthetic run uses Python 3 and no TV. The optional clips require FFmpeg and local copies of Afterglow. Only the small numeric trace goes to a temporary file.

```sh
testbin=build/blackborder-tests/BlackBorderTest
python3 tests/blackborder/replay.py "$testbin" --check
python3 tests/blackborder/replay.py "$testbin" --video /path/to/Afterglow-4K60-SDR.mp4 --check
python3 tests/blackborder/replay.py "$testbin" --video /path/to/Afterglow-4K60-HDR10.mp4 --check
```

The synthetic sequence has 600 frames. A thin column, shadows over sparse probes, a dark ramp, and a persistent logo should leave the map stable. The four expected changes are acquisition and release of 4:3 and letterbox, at zero-based frames 344, 482, 524 and 572. Both 64-second Afterglow excerpts start at 102 seconds and should stay fullscreen. The reductions omit TV tone mapping and the display LUT.

For another source, pipe 640×360 RGB24 into the executable with `--trace`. It emits the frame index, four detected depths and four applied depths. Each frame advances the test clock by 1/60 second. Unknown edges are encoded as -1. A partial final frame fails the run.

For a baseline, these commands use the R11 detector and transition sources with the same R12 trace harness in a temporary directory. Run the R11 binary in trace mode only because the R12 assertions include intentional timing changes.

```sh
base=$(mktemp -d)
git archive fork-bundle-20261212-r11 include sources/image sources/blackborder tests/blackborder | tar -x -C "$base"
cp tests/blackborder/main.cpp "$base/tests/blackborder/"
cmake -S "$base/tests/blackborder" -B "$base/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$base/build"
python3 tests/blackborder/replay.py "$base/build/BlackBorderTest"
```
