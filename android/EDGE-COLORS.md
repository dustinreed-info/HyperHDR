# HDMI edge colors for HyperHDR TV dev25

**Status** · A working Android receiver and a bench prototype for a separate ESP32-S3. Only synthetic sources and isolated receivers have been tested. The living-room onn remains on dev24. Its Netflix video layer stayed black during Android sharing. Installing dev25 alone cannot supply that picture.

## What supplies the colors

An external HDMI lighting device must already produce scene-dependent colors for the playing source. One possible arrangement is shown below. The box must independently support the video format, display and service. Verify color output with that exact combination before relying on it. No current retail box has been verified for this installation.

```text
onn HDMI out ──► compatible lighting box ──► Sony HDMI 2
                      │
                lighting colors only
                      │
        DreamScreen UDP or DRGB sender
                      │
                      ▼
       HyperHDR TV on the onn ──► WLED RGBW64
                      └─────────► optional Twinkly tree
```

A device with a documented, compatible GRB strip output could use the experimental [ESP32-S3 relay](tools/edge-relay). The relay alone has no way to determine the screen colors. It has no HDMI input. Neither the relay nor the receiver reads Netflix data, negotiates HDCP, requires a camera or changes the Sony, onn or WLED firmware. Only the video passing through the external lighting source is covered. Internal Sony apps and other HDMI inputs do not pass through it.

## Configuration

1. Verify the source first. Do not buy a discontinued DreamScreen on the strength of this test. Picture passthrough, Dolby Vision, HDR10, HLG, audio, CEC, gaming modes and actual lighting output all need separate checks. A vendor app that controls a box does not necessarily expose its colors.
2. Back up the existing player profile and APK. Use the [installation and rollback guide](README.md). Keep the Sony paired as the input monitor. Install on the **player** only for this mode. Use a file-output profile for the first check, with foreground and background effects disabled. A boot effect can temporarily take priority. Leave the faulty bottom hardware isolated.
3. On a trusted LAN, reserve an address for the lighting sender and player. In HyperHDR TV on the player turn **Automatic startup** on. Select **HDMI edge colors** and choose the protocol. Enter the **sender's** private IPv4 address. For DreamScreen, also enter the device group. Use **Enable**. No sender is configured by default. The listener is unavailable on Sony builds identified by manufacturer. An unpaired non-Sony player checks its own display only.
4. With a DRGB source, send the specified RGB packets to the **player's** IPv4 address. On DreamScreen, verify the box is already producing sector data. The app answers subscription requests automatically. No source selection, power, brightness or discovery commands are sent.
5. Open the player’s regular authenticated Live Preview from the dashboard URL. The meter labels the estimate. The dashboard counts accepted colors, submissions, rejected packets and subscription replies. Check left and right with known unprotected color bars. Compare the actual light positions separately. A moving grid in the preview alone cannot verify a physical LED or protected movie.
6. Edge input needs no Android screen-sharing permission. An existing approved session can provide fallback. When valid packets arrive, the controller suspends normal continuous projection processing. After a gap of 750 ms, checked at most every 125 ms in the receive loop, the engine clears the old priority and can reattach the existing display. Android can revoke that display. With sharing off and no sender the player waits for new colors. The paired player also requires a valid HDMI 2 grant and an awake, unlocked local display. The input cannot tell whether a sender repeatedly transmits stale colors. Ensure the sender stops when its source is unavailable.
7. To roll back this setting, choose **HDMI edge colors → Off**. This removes the sender file, stops listening and leaves the controller profile intact. Use **Start Android sharing** if needed. The sender address and group live in the app’s private no-backup directory, separately from WLED configuration and Sony pairing. Disabling Android sharing alone does not turn off this separate input.

## Protocols

The explicit sender filter and packet checks guard against accidental input. Both UDP formats lack authentication and encryption. Keep them on a trusted network. Do not expose or forward their ports to the internet. The sender address must be a literal IPv4 address in 10/8, 172.16/12 or 192.168/16. The app rejects .0 and .255 endings. It drops accepted frames spaced under 12 ms apart and never queues video to disk.

**DreamScreen** uses the [published Wi-Fi protocol, revision 4, pages 1–2 and 9](https://community.ezlo.com/uploads/default/original/3X/f/c/fc0bccb95282ad1bc7c4a4236740a840641a6de4.pdf#page=9). The receiver expects UDP 8888 at both ends, an exact group, length and CRC-8. An incoming 0x010C read request can trigger a single unicast subscription reply with payload 01 at most once a second. This implementation accepts a zero-length request or a single 00 or 01 byte with the write bit clear. This flag and payload interpretation and broadcast delivery need physical verification. Command 0x0316 carries 36 bytes of RGB, one triple per numbered sector.

```text
 7    6    5    4    3
 8                   2
 9   10   11   12    1
```

**DRGB** uses a fixed subset of [WLED UDP realtime](https://kno.wled.ge/interfaces/udp-realtime/). Send a single datagram to UDP 21324. The first bytes are 02 01, followed by exactly 12 RGB triples in the order above, starting at sector 1, or 96 RGB triples clockwise from the bottom left as seen by the viewer. Corner indices are 0, 17, 48 and 65, with no duplicate corners. A zero timeout releases the source, for example 02 00. All other timeout values use the local 750 ms freshness limit. A valid all-black frame is a real lighting command. DRGB is input only on the player. The existing WLED controller continues receiving normal DDP.

The receiver interpolates the twelve sectors around a 96-sample perimeter or takes the complete perimeter directly. It blends opposing edges into a reusable 32 × 18 RGB grid and preserves the supplied boundary colors. The center is an estimate. It cannot recover interior action, source video, HDR metadata, bars or subtitles. Check that processing settings are appropriate for already mapped RGB before applying an HDR LUT. The LED layout, floor lamps, RGBW calculation, Twinkly mapping and brightness remain in the existing HyperHDR pipeline.

## Optional ESP32-S3 relay

This is a separate bench project. Do not flash the relay onto an existing light controller. Use only a documented, electrically compatible 3.3 V logic-level test source. Never connect strip power or HDMI signals to the input. No physical connector, voltage, pinout or compatible commercial device has been verified. No hardware changes are needed to run the software tests.

The input expects an 800 kHz 24-bit GRB light stream, MSB first, in one continuous rectangle. The [Worldsemi timing table](https://www.world-semi.com/web/userfiles/productfile/WS2812B_V5WDatasheet_V6.1_EN.pdf#page=3) and [Espressif RMT receiver](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/peripherals/rmt.html) inform the implementation. Other protocols including the living-room WS2805 output are outside this input format.

From `android/tools/edge-relay`, copy `include/edge_example.h` to the ignored `include/edge_local.h` for a private bench build. Set the test network and player address locally. Keep the local header, build directory and configured binaries private. Set the receive pin and layout to the documented source. The four layout fields specify the horizontal and vertical distances between corner indices, the zero-based bottom-left pixel, and whether increasing indices travel counterclockwise. The total count must be twice the sum of the two distances, up to 320. For example a 96-pixel clockwise source uses `{31, 17, 0, false}`. Blank settings leave the relay idle.

```sh
pio run -e relay-s3
g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=undefined,address -Iinclude test/decoder.cpp -o /tmp/test-edge-decoder
/tmp/test-edge-decoder
```

The firmware validates each RMT frame and sends 96 RGB samples via unicast DRGB. Short frames and ambiguous timings are discarded. The rate limit is one packet per 16 ms. A dropped frame is preferable to replaying the last command after a missing source. Wi-Fi delivery, DMA reception, actual electrical timings and long-duration behavior require bench testing.

## Reproduce the emulator tests

Use the [isolated output fixture instructions](../tests/twinkly/README.md). Build a disposable player with `android/tests/sony-simulator-build.py --player --indicator`. On a fresh, unpaired Android SDK emulator initialize the player with file output and stop projection. Run the loopback receiver with `--restore` on the emulator before each run. Run the following on the emulator host, replacing the serial as needed. The host needs Python, websocket-client and free loopback ports 80, 7777, 8888 and 18887.

```sh
python3 -B tests/twinkly/android_edges.py --serial emulator-5582
python3 -B tests/twinkly/android_edges.py --serial emulator-5582 --dream
```

For paired tests use the synthetic Sony API, the simulator APK and `pair-hdmi.py --background --emulator emulator-5582`. Leave both outputs on file. On the player select DRGB from 10.0.2.2. With sharing off run `route-verify.py --edges --serial emulator-5582 --mode MODEFILE` from the Android tests directory. Then approve sharing on the disposable player and use `--edge-fallback` instead of `--edges`. See the [recorded observations](tests/indicator-dev25.txt). These checks never require a physical television.
