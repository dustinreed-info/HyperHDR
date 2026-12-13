# Living-room WS2805 playback replay

The living-room layout matched both Android profile backups. It contains 58 addresses on the three TV edges, 36 along the bottom and 25 and 27 on the lamps. Each bottom address controls three physical LEDs. This test uses recorded settings and generated commands. It does not measure the strip.

## Findings

* The offline tests checked 2,324 synthetic frames under each timing configuration. No RGB-only command activated a dedicated white output. All black commands that followed white or colored commands produced zero bytes at the addressed pixels. As a positive control, alternating full white and black on the left half produced a 230-code difference between odd and even group means, both with dedicated whites and with neutral RGB.
* The original Afterglow files and the onn copies each provided 390 SDR and 390 HDR10 input samples. The two ICE engines shared the same 819 output times per clip. Across these excerpts the largest difference between odd and even averages on the left half was 1.44 codes for combined warm and cool whites and 4.33 for the smallest of R, G and B. These measures cannot rule out individual outliers or flashing that affects both groups equally.
* The saved minimum backlight of 0.0039 returned RGBW64 values of 257, 257, 257, 0 on a synthetic black frame in both engines. This is roughly one RGB code in eight bits. With a zero floor the same frame returned zeros. No profile was changed. The dedicated white split at CCT 105 and zero blend is approximately 59% warm and 41% cool. The physical emitter order is unverified.
* The largest current estimate in these replays was 3,138 mA across all four outputs. It was calculated using the firmware model at brightness 230, including its 120 mA allowance. There is no electrical current or voltage measurement.
* At 25 ns per tick the default zero and one symbols both total 1,100 ns. The custom second bus totals 1,300 ns per symbol. The [Worldsemi WS2805 data sheet, page 3](https://datasheet.lcsc.com/datasheet/pdf/8335670ec7428bdd634e2fee6471545c.pdf?productCode=C5446697) specifies at least 1,250 ns. Each modeled reset prefix lasts 302.5 µs. The prior timing change did not prevent recurrence.

## Scope

The host compiles selected functions from the shared HyperHDR sender and WLED fork cde42e08. The RGBW64 payload decoder, brightness and CCT math, color mapping, RMT allocation, symbol generation and interrupt refill routines run in memory. It assumes complete single datagrams, no gamma correction on realtime input, an identity address map, successful allocations, timely interrupts and eight 64-word RMT blocks. Registers, networking and physical wires are simulated. The mock does not test interrupt contention, power integrity, voltage thresholds or the LEDs. No WLED firmware is included or installed.

The Afterglow replay uses the native advanced mapper at 640×360, the recorded color settings, exponential smoothing at 150 ms, a simulated 8 ms output clock, default ICE tuning and Enhanced near-black stabilization. The thirteen half-second windows start independently. Both ICE engines use the same dither phase per output time. The output clock is simulated and provides no throughput measurement. HDR10 is decoded to RGB code values. The display compositor, tone mapping and actual HDR brightness are outside the replay. [Full counts and hashes](ws2805-results.txt) identify each file.

## Reproduction

Use the dev18 HyperHDR source tree, the matching trusted personal WLED checkout, a C++20 compiler with ASan and UBSan, Qt Core development headers with moc, pkg-config, Python, PyAV, OpenCV and NumPy. From the HyperHDR root run the following commands. Supply the two original Afterglow files in the media directory.

```sh
python3 -B android/tests/ws2805_replay.py ../wled
python3 -B tests/wled-packets/ice_afterglow.py media /tmp/reference --frames
bash android/tests/ws2805_afterglow.sh android/tests/ws2805-layout.json /tmp/reference ../wled
```

To repeat on the onn files, make a separate input directory with the two onn files linked as Afterglow-4K60-SDR.mp4 and Afterglow-4K60-HDR10.mp4. Decode these to a separate folder and provide that frame folder as the optional fourth argument to the shell script.
