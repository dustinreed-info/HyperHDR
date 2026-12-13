# HyperHDR Android TV with a Twinkly tree

This development build adds a second network output to a WLED instance. The tree is disabled by default. Only the active instance that processes captured pictures should enable it. A separate worker sends the tree colors. The WLED driver, physical LED count, RGBW64 pipeline and controller brightness remain independent.

The [HDMI edge input](../../android/EDGE-COLORS.md) also uses the existing tree mapper. It estimates the center from the perimeter. It can start lighting without projection when deliberately enabled and supplied with fresh colors. Stop the sender and turn the receiver off before changing test outputs.

## Setup

1. Use this guide with dev26. Back up the working APK, pairing and configuration first. Android requires new screen sharing consent after an update. If a strip is flashing, leave it disconnected pending inspection. Updating an app with saved live outputs can bring them back on the next approved session.
2. On a paired installation only the HDMI player needs the updated app. A single Twinkly controller must have one sender. Keep the TV as the paired input monitor.
3. On that player's HyperHDR web page, open LED Hardware and keep the existing WLED configuration. Check **Mirror the picture on a Twinkly tree**. Enter the tree's private LAN IPv4 address and the MAC shown by the Twinkly device information. The MAC can differ from the router's list. A DHCP reservation avoids changes of address. The tree must be standalone, with firmware supporting the consumer v3 realtime protocol. Keep other Twinkly clients closed during the test. A Twinkly login can invalidate a previous app session.
4. Start with **Cinematic**, 20% tree brightness, 14 FPS and 0 degrees. Save. The tree brightness setting limits the maximum RGB drive. Leave the WLED host, brightness and layout unchanged. The controller's existing brightness setting also affects the tree. The tree's number of lights is read automatically. Do not add those lights to the WLED layout.
5. Expand **Ambilight diagnostics** on the Dashboard. The Twinkly row shows mode, map status, configured limit, submitted frames per second and error count. Send statistics cannot measure displayed light. Use **Swap left and right colors on the tree** for a reversed picture. This works for either a 2D or 3D map. The angle setting changes the viewpoint on a 3D tree. Leave the angle at zero when testing the mirror switch.
6. Enable **Turn off the tree when the picture stops** if you want the tree to go dark on standby. Otherwise the worker tries to restore the previous mode. It does not set up adaptive lighting.
7. To stop, clear the tree output checkbox, save and check the resulting mode in the Twinkly app. If necessary, manually select the previous movie. For rollback follow the [Android guide](../../android/README.md) with the previous APK and a matching backup. Avoid uninstalling as it removes app data and pairing. Reapprove capture when Android requests it.

## Live Preview

Sign in to HyperHDR on the player and open Live Preview. The URL path is `/?preview=1`. The Tree button toggles the panel. Use `/?preview=1&tree=0` to open with the panel hidden. The live panel shows the last fully submitted frame on the projected map. A grid represents an unmapped string. Color gain is for display only. A stale, disabled or disconnected sender clears the dots. These are output commands. There is no optical feedback.

**Preview without sending any output.** To create a replacement device object from a private RGB tree layout export, run `python3 -B tests/twinkly/preview_profile.py layout.json --angle 0 > preview-device.json` in the source root. In a separate backed-up HyperHDR configuration replace only the device object with that output, preserving the LED array. This profile uses the file sink at /dev/null, embeds two normalized coordinates per bulb and requires no tree connection. The panel labels the results Calculated. A live WLED configuration can be restored from the original backup when ready. Keep layout and configuration files private.

## Effects

Cinematic blends horizontal color bands and smooths changes over time. Spatial projects the picture onto the mapped tree from the chosen angle. Festive adds staggered highlights that fade out with a black picture. A 16 by 9 grid samples the active image after cropping. This samples the picture before the WLED-specific ICE calibration. Only colors leave the tree worker. The tree receives no JPEG or video. The sample grid is overwritten in place. The tree output never queues a backlog of captured pictures.

A missing layout prevents streaming. A temporary network failure during setup allows a later retry. A valid response without usable 2D or 3D coordinates falls back to a single scene color. The 3D view assumes the Y axis increases upward. The nearest 1% of coordinate extremes at each end are clipped. The simulated preview uses generated coordinates and enhanced display glow. It contains no actual picture, network target or device information.

## Operation and limits

A valid picture starts a controller identity check, firmware check, challenge login, verification, standalone check, layout read and temporary realtime mode. Only use a trusted private network. The consumer local protocol uses cleartext HTTP and UDP. MAC matching protects against accidentally addressing the wrong controller. It cannot prevent hostile impersonation. No cloud account or permanent tree token is stored. Only one tree is supported per WLED instance. Live output allows a previously off tree to light up during a session. It declines an already active realtime session.

On a priority change, a disabled output, or 1.5 seconds without fresh pictures, it attempts to leave realtime mode and restore the saved mode. It checks for an intervening user selection. Stopping the app abruptly or losing network connectivity may prevent restoration. Re-select the original effect in the Twinkly app if needed. Check the Dashboard before re-enabling. Twinkly firmware, movie resume position, grouped controllers and long-term stability remain unverified beyond the tests below. A lost Android sharing grant requires fresh approval.

## Validation on December 12, 2026

A desktop runner used the new C++ output with live preview samples from the existing Android player. The actual PGT750STP controller reported 540 RGB LEDs, firmware 2.9.1, 14.91 FPS and a 3D layout containing 540 points. Reported sync was none. One authorized 20-second Cinematic test used 20% drive, limited to 14 FPS. It submitted 264 full frames, two UDP datagrams per frame. The source supplied 40 samples with one distinct picture. The initial restore check signaled an error. A separate read found Movie mode and both original movie identifiers without sending another mode change. The cause of that transient check failure was not isolated.

Two subsequent desktop demonstrations ended with an empty mode read and an unverified restore. On the physical HDMI player dev19 submitted 35 frames, then reported HTTP 401. One restart submitted 207 more and encountered another 401. The previous Movie identifiers were checked after recovery. Neither the origin of the invalidation nor reliable physical playback was established.

Dev20 checks controller identity and standalone status on renewal. It performs a fresh challenge after a 401 and reads the mode again before continuing. A second rejection stops the attempt. No mode write is retried. The worker uses bounded retries for missing mode reads. A separate desktop run checked the real tree's status for 74 seconds using the updated session code. The original Movie identifiers matched in all 36 samples including three session renewals. This test issued no mode writes or UDP packets. Live restoration on hardware remains unverified.

Dev21 pauses submissions when a mode poll fails during streaming and can recover from two consecutive expired responses after a delay. [Android results](../../android/RESULTS.md#dev21-tree-recovery-and-standby) include 27 host checks and the emulator runs. The app preview shows commands submitted by its own worker.

## Reproduce

Use the dev26 source archive or apply the full Android patch to personal R12 at 92523f46. Follow android/README.md for the NDK, Qt 6.8.3 and Gradle setup. The normal native build automatically includes the added C++ files. Use all three ABIs when building an APK for the same targets.

```sh
cd android
ABIS='armeabi-v7a arm64-v8a x86_64' ./build-native.sh
gradle :testEngineDebugUnitTest :assembleEngineDebug :lintEngineDebug
```

Run the host checks from the source root on a machine with Qt 6 Core and Network, a C++17 compiler and Python 3.9 or later. The test binary only accepts loopback and uses ports 17776 and 17777. The build flag is absent from the APK.

```sh
c++ -fPIC -std=c++17 -O2 -DTWINKLY_LOOPBACK_TEST -Iinclude tests/twinkly/runner.cpp sources/base/TwinklyTree.cpp $(pkg-config --cflags --libs Qt6Core Qt6Network) -pthread -o /tmp/tree-loopback
python3 -B tests/twinkly/loopback.py /tmp/tree-loopback -v
c++ -fPIC -std=c++17 -O2 -Iinclude tests/twinkly/render.cpp $(pkg-config --cflags --libs Qt6Core Qt6Network) -pthread -o /tmp/tree-render
/tmp/tree-render > /tmp/tree-frames
python3 -c 'from pathlib import Path as P; P("/tmp/Tree.html").write_text(P("tests/twinkly/demo.html.in").read_text().replace("@FRAMES@", P("/tmp/tree-frames").read_text()))'
```

The desktop test renderer includes the implementation directly for access to the private renderer. GCC may warn about subobject linkage for that single translation unit. The normal engine compiles it separately.

## Android dual output check

To check dev26 WLED handoff, add `--indicator` when building the unpaired player fixture, start `receiver --handoff` in place of `--restore` and add `--indicator --stream-only` to the Python command below. The receiver uses a 146-address profile with a simulated 2,500 ms timeout. It counts all non-GET requests as writes and requires zero writes and two resumptions after gaps longer than the timeout. The test deliberately enables both brightness override and state restoration to check precedence. Use `python3 -B tests/wled-packets/test_wled_timeout.py` to check the timeout parser and legacy power requests.

Run the [player build helper](../../android/tests/sony-simulator-build.py) with `--player`. Use the separate unpaired emulator fixture, Android 13 at 1280 × 720, with a single file-output LED, a running dashboard and no current sharing session. Follow the Android guide to start its loopback receiver with `--restore`. On the emulator host run `python3 -B tests/twinkly/android_dual.py --serial emulator-5582` and approve sharing on that emulator. The fixture uses the host loopback ports 80 and 7777 through the Android emulator alias. Use a host that permits local binding to both. It checks an injected HTTP 401 followed by HTTP 503, mirrored preview, standby with off selected, wake, disable, and a no-output calculation before restoring the original configuration. Check that the DDP receiver also reports two balanced starts and stops with no malformed packets or sequence gaps. For a running, configured emulator, the browser check in android/tests/live-preview.cjs accepts `--tree` and the private test password on stdin.

For the additional indicator and grid tests, add `--indicator` to **both** the disposable player build and the emulator check. Ensure the player alone owns port 8090. The test injects the synthetic sharing badge and a changing 32 × 18 grid directly into the player fixture. It checks state 22, state 23, loss of grids and return to the visible picture in one session. Expect four pairs of start and stop requests with this option. No hardware color detector is involved.

## References

Twinkly documents [camera-based mapping](https://help.twinkly.com/hc/en-gb/articles/18277831859741-how-do-i-map-my-twinkly-device) and [public API availability](https://help.twinkly.com/hc/en-gb/articles/18277836443037-is-an-open-official-api-available). This experimental integration uses the community [REST API](https://xled-docs.readthedocs.io/en/latest/rest_api.html) and [realtime protocol](https://xled-docs.readthedocs.io/en/latest/protocol_details.html) documentation. The [xled_plus controller](https://github.com/Anders-Holst/xled_plus/blob/master/xled_plus/highcontrol.py) was consulted for firmware version selection and coordinate conventions. No third-party Twinkly code or dependency was added.
