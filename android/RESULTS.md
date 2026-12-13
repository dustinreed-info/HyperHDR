# Ambilight R12 Android • XR-75X90K test report

**13 December 2026 · Development build · All-input release criterion failed**

The Sony ran HyperHDR locally. Its Android menus and a moving test pattern were available to screen sharing. The HDMI movie from an onn box and both clips in Sony’s built-in player stopped producing fresh frames. The viewer confirmed visible playback. The Android prerelease cannot replace the C1 for all inputs. The public dev26 build uses relative source paths in native diagnostics. The physical results below refer to the earlier local build of the same version.

The [dev18 shutdown tests](#dev18-shutdown-tests) cover the host and emulator only. The [recorded counters](tests/sony-counters.txt) contain timing and counts only. The sessions used successive development builds. The initial development APKs were installed and verified by SHA256. The automation update below covers the native engine package. The authenticated local HDMI result and source-side player measurements appear in the dev8 section below. The dev9 paired test used an emulator. Dev11 completed a physical HDMI 2 switch test using the player as the capture device. The [dev16 field check](#dev16-on-the-physical-pair) covers installation, new consent and stationary input.

## Dev26 WLED handoff and YouTube

**Installed dev26 on the physical onn.** Android reported active projection and the paired Sony remained on dev16. The signed APK matched its SHA256. The route hashes matched the backup and all 146 addresses remained enabled. In a controlled pause on the launcher, WLED first reported live off at 3.463 seconds from test start. Its power, brightness, preset and segments matched the active session. The existing static pattern was selected. At 4.000 seconds after test start, following re-enable, WLED was live again and Twinkly reported Streaming. The samples bracket the transitions. This check did not switch TV inputs, end Android sharing or test protected playback. No adaptive lighting service was installed. See the [WS2805 report](tests/ws2805-dev26.md) for settings, modeled results and scope.

**Physical living room, Sony dev16 and onn dev24.** After backups the two profiles had all 146 logical addresses enabled. The only net configuration change was removal of the mask at zero-based addresses 58–93 on the onn. Both HyperHDR and WLED Peek returned 25 distinct bottom samples, with nonzero color observed at all 36 addresses. The controller received 239 more DDP packets during the check. This confirms command delivery only. The intermittent physical flashing has no verified fix. The 5 A setting, firmware, LG and Tree Star were unchanged.

With YouTube playing on the onn, Android reported an active non-secure video decoder and sharing. In seven seconds the 640 × 360 preview produced one JPEG and 209 repeats. All 206 pixels above code 32 were inside the sharing indicator area. The center peak was 16. The controller was live with about one packet per second and the bottom commands did not change. After playback stopped, YouTube's UI produced a visibly different signal. This does not establish the composition path or the exact uncompressed RGB values. A separate tree timeout required a restart of just the tree output after its earlier Movie mode was confirmed.

**Synthetic Android 13 emulator.** The updated APK's libraries ran in an isolated player fixture. With the synthetic gray field and badge it tried EGL once, returned to ImageReader and kept both outputs idle. A valid grid and then the normal image resumed output. The receiver accepted 784 RGBW64 packets with no errors or sequence gaps, four configuration reads, zero state writes and two resumptions following more than 2.5 seconds of silence. The tree fixture accepted 120 complete frames. The legacy black-background run received 712 RGBW64 packets, four paired power and restore commands, and 114 complete tree frames. An earlier legacy check failed while waiting for the badge state. The repeat test now waits for both priority release and state 22 before measuring a quiet interval. The initial failure did not isolate a cause.

Paired simulator tests on the first dev26 build exercised input change, missing input information, reconnect, standby and wake, loss of the TV process, and recovery. Four seven-second menu checks each returned 33 samples at priority 150. These tests preceded the gray-field change. The final dual-output check used an unpaired test package with the measured indicator enabled. [Filtered logs](tests/indicator-dev26.txt) distinguish the runs.

**Host tests.** Run `python3 -B android/tests/wled_shutdown.py /path/to/WLED` against fork cde42e08. Its realtime and transition code ran in a host fixture with simulated time. All 16 handoffs reached the expected brightness, including an off base state, a midstream brightness change, interrupted fades and clock rollover. With 2,500 ms timeout and 700 ms transitions, the off case left realtime by 3,201 ms after the final packet. A powered base left realtime by 2,901 ms and then faded in. Physical timings, optical response and any home automation integration remain unmeasured.

The native packer preserved 390 SDR and 390 HDR10 decoded Afterglow frames and passed the updated badge tests at five resolutions and two strides. The engine and probe ran 61 and 26 unit tests respectively, including common tests. Lint returned zero errors and 10 engine and eight probe warnings. See the [dual output instructions](../tests/twinkly/README.md#android-dual-output-check) to reproduce the synthetic runs.

## Dev25 external lighting receiver

Synthetic input only, Android 13 x86_64 emulator, isolated player package, Android screen sharing off. The controller used the normal native engine, an emulator loopback WLED receiver with 146 addresses and a host loopback Twinkly simulator. The receiver's 20-second collection includes shutdown and restart. The tree check counts complete two-packet frames drained before the restart. These are different observation windows. No physical lights, HDMI source, Netflix video, audio or electrical measurements were involved.

| Simulated input | Main burst packets sent | JPEGs in preview sample | Valid RGBW64 packets at receiver | Complete tree frames checked | Time to idle |
|---|---:|---:|---:|---:|---:|
| DRGB 12 and 96 | 82 | 46 | 271 | 40 | 782 ms |
| DreamScreen 12 | 82 | 47 | 282 | 40 | 781 ms |

The simulator received the expected DreamScreen subscription reply. The first preview trial included the default 80 × 45 startup effect at priority 0. The recorded repeat runs disabled the effects in the disposable profile and required every preview update to report the new input at 32 × 18. Both runs returned to idle on sender loss, resumed on new packets and stopped again. The DDP receiver reported no malformed packets or sequence gaps. All rates are test observations and do not establish sustained capture or physical LED refresh rates.

With separate paired emulator packages, the player accepted the continuous DRGB stream only on the simulated HDMI 2 route. Other inputs, unavailable input data and standby released the priority. Return and wake recovered it with projection off. A second run with approved emulator sharing switched from projection to edge input and back in the same session. The earlier projection and player-zone regression also passed. [Filtered logs](tests/indicator-dev25.txt) include these transitions.

The separate ESP32-S3 relay compiled with blank defaults and with synthetic build settings. A host C++ test covered all 96 edge positions, a reversed 160-pixel source, 2,304 truncations and 2,304 timing faults. The emulator sender was Python. It did not use an ESP32, physical DMA or real light data. No retail sender, new Android installation on either physical device, actual picture accuracy, Netflix compatibility, HDR passthrough or latency has been validated for this mode.

## Device verification

| Property | Observation on the actual unit |
|---|---|
| SKU and Android model | XR-75X90K via ro.boot.product.hardware.sku, BRAVIA 4K VH21 |
| OS and firmware identifier | Android 12, API 31. BRAVIA_VH21_M_UC-user 12 STT2.230505.001.S100 681601 release-keys. Patch 2025-11-01. No retail PKG number inferred |
| Platform | ro.hardware and ro.board.platform both mt5895. ro.soc.model MT5835, manufacturer Mediatek. These are distinct system properties |
| CPU | Four ARMv8 processors, part 0xd09, NEON, CPU0 maximum reported 1.8 GHz. App ABIs armeabi-v7a and armeabi only. Use 32-bit ARM |
| RAM and storage | MemTotal 2,997,848 KiB, MemAvailable 1,081,792 KiB at one reading, about 2.6 GiB free on /data |
| Graphics | ARM Mali-G52, OpenGL ES 3.2. Physical 3840×2160, Android override 1920×1080. One OS mode at 60.000004 Hz. Display HDR type IDs 1, 2, 3. No HDR modes observed on the virtual display |
| Capture routes | User-approved MediaProjection available. CAPTURE_TV_INPUT classified signature or privileged by the device. The advertised local Sony screenshot method returned error 15 on HDMI 2. External camera support listed, zero cameras connected |

[Sony’s exact model specifications](https://www.sony.com/electronics/support/televisions-projectors-lcd-tvs-android-/xr-75x90k/specifications) describe Cognitive Processor XR, 4K120 input capability and HDR10, HLG and Dolby Vision. Android’s app ABI and projection refresh must be measured separately. No 120 Hz capture result was obtained.

## Netflix on the paired onn 4K Pro

The living-room player ran Android 14 (API 34), build URO3.260203.035.A1.15640252, with dev21 and the XR-75X90K on HDMI 2. The Netflix app was foregrounded, its media session reported playing and the OS reported an active HyperHDR projection. In 14 seconds Live Preview delivered one 640 × 360 JPEG and 26 repeat notifications. All 200 pixels with any channel above 32 fell within the sharing indicator rectangle. The center was black. A second check again found only the indicator. WLED was receiving RGBW64 and the Twinkly worker submitted black. These observations concern the exposed picture. They do not distinguish an omitted hardware layer from a protected surface. No Netflix images were saved.

The Sony public guide listed 24 system, 6 video and 16 AV content methods. No ambient color output was identified. The earlier authorized Sony HDMI image request returned error 15. The [XR-75X90K support page](https://www.sony.com/electronics/support/televisions-projectors-lcd-tvs-android-/xr-75x90k) links North American update 6.8246. The [release notes for package 00355755](https://www.sony.ca/en/electronics/support/oled-tvs-android-a80k_a83k_a84k-series/xr-55a80k/software/00355755) do not advertise scene colors.

Android [added READ_COLOR_ZONES in API 36](https://developer.android.com/sdk/api_diff/36/changes/android.Manifest.permission). The [ambient backlight metadata](https://developer.android.com/reference/android/media/quality/AmbientBacklightMetadata#getZoneColors()) can represent a grid of aggregated colors. The player did not list this permission and the Android 12 Sony predates that API. A future test requires a platform implementing the service and a demonstration of changing video zones during authorized playback. A version number alone cannot establish support. Neither device was flashed. No Netflix scene sync was achieved.

A separate check correlated the active Android media resource owner with the foreground Netflix process. At both ends the player reported a secure Dolby Vision video decoder, playing at normal speed with HyperHDR sharing active. Playback advanced 15,320 ms during the check. The preview delivered one distinct JPEG and 22 repeat notifications. All 200 lit pixels again fell in the sharing badge area, with a peak of zero in the center. The sampled tree output also had peak zero. This establishes that a secure decoder was in use while the application lacked picture data. It does not establish whether HDCP was active, or predict other titles or apps. See [Android protected graphics buffers](https://source.android.com/docs/core/graphics/arch-bq-gralloc) and the [player diagnostic](tests/player_signal.py). No title or picture was retained.

### Netflix pause and resume on the physical pair

On 12 December 2026 the living-room onn remained on dev24 with a secure Dolby Vision decoder and an approved projection. Sony dev16 reported the selected HDMI 2 route. The Netflix playback clock advanced by 10,398 ms during a read-only baseline. A separate check briefly paused and resumed Netflix. The player reported playing again at the end, with sharing still active.

| Local time on onn | Sampled | Identical | Indicator only | Capture errors | Player grids | Projection submissions |
|---|---:|---:|---:|---:|---:|---:|
| 23:59:47.830 | 2929 | 2521 | 2300 | 0 | 173 | 296 |
| 23:59:57.887 | 3097 | 2689 | 2468 | 0 | 173 | 296 |

All 168 new samples matched the previous buffer and the [indicator-only check](native/Rgba.h). This is a count of buffer samples, not 168 distinct movie frames. In the separate 27 status polls spanning pause and resume the player stayed at state 22 and priority 255. DDP and tree submissions held at 585 and 340. WLED reported zero additional DDP packets. No movie frames or titles were retained. This check did not change firmware or lighting settings.

Neither device listed the Android Media Quality service or the color-zone permission. Sony's public videoScreen guide advertised getSceneSetting. Its [documented response](https://pro-bravia.sony.net/remote-display-control/rest-api/reference/) describes a selected preset and candidates. The request returned no usable value. Neither the official setting nor the room-light sensor established any source of scene RGB data on the XR-75X90K.

## Dev24 on Android 14

The living-room onn 4K Pro reported board and device jarvis2, SoC AMLS905X5M, 32-bit ARM app ABIs, Android 14, build URO3.260203.035.A1.15640252, security patch 2026-06-01 and locked verified boot. Both automatic and manual device checks returned up to date. The [jarvis2 OTA index](https://otachecker.com/device/onn/jarvis2) also listed this build. The player had no advertised Android TV Media Quality HAL in its vendor manifests. No compatible Android 16 image was verified. No firmware was flashed.

The player received dev23 and then dev24. Before each replacement we backed up the installed package and configuration separately and recorded pairing hashes. The installed dev24 APK matched its SHA256, retained the route and saved configuration, and had an active sharing session. The Sony on HDMI 2 stayed on dev16. The lower strip's 36 addresses remained disabled.

The built-in player sent 173 grids for the brief Afterglow 1080p check. Of these 139 were changed, 2 were dark or isolated, none were rejected by the grid parser and 169 were submitted to the native engine. From 1.21 to 5.93 seconds the mapped count advanced by 137, WLED received 252 additional RGBW64 packets, and the tree worker submitted 62 more frames. These are short counter differences from [the recorded observations](tests/indicator-dev24.txt). No physical LED behavior, optical accuracy or tree reception was measured. Netflix resumed playback through the secure Dolby Vision decoder. The total grid count stayed at 173, the sharing icon remained, and state 22 with priority 255 correctly released both outputs. Netflix picture sync remains unavailable.

The signed APK also ran on an API 34 x86_64 emulator with a 960 × 540, 30 fps SDR transcode of Afterglow and file output. The separate API 33 emulator used a test fixture, synthetic grids and loopback receivers. That run accepted 834 RGBW64 packets without sequence gaps and 132 tree frames without malformed packets. The injected data does not ship in the normal APK. Gradle passed 51 engine and 24 probe test executions including common tests in both. Android lint reported zero errors, nine engine and eight probe warnings.

## Dev23 video zone trial

The dev21 installation and pairing were left unchanged. At the latest check the living-room controller was active, with the lower 36 addresses still disabled. Hardware flashing remains unresolved. The player reports API 34 and the TV reports API 31. Neither listed READ_COLOR_ZONES. The optional interface is unavailable on these builds.

* The Android 13 emulator used a disposable application, generated colors, a loopback WLED receiver and a simulated 540-light tree. With only a badge, input priority expired to 255 and both outputs went idle. A changing grid restored priority 150 with status 23. Removing the grid produced the badge-only status again. Visible frames, standby and wake completed in the same sharing session. The final check received 645 valid RGBW64 packets without sequence gaps, 106 valid tree frames and four balanced starts and stops. [Raw counts](tests/indicator-dev23.txt) include idle periods and preview-only checks. These are software observations. An earlier run reached a second emulator instance on port 8090 and another timed out contacting the simulated tree. A retry and the final build passed.
* The C++ adapter preserved all 390 decoded Afterglow SDR frames and all 390 HDR10 trace frames byte for byte. The Java model averaged 20 × 20 blocks into 32 × 18 grids. All 449,280 modeled RGB values matched after packing. In trace order 312 and 316 grids qualified for submission. The model tests packing and selection. It does not measure display color, brightness, HDR tone mapping or the vendor's averaging algorithm.
* Gradle passed 47 engine and 20 probe unit test executions including common tests in both flavors. Lint reported zero errors with nine engine and eight probe warnings. No Android 16 hardware callback or real Netflix scene colors were observed. No release qualification is implied.

## MediaProjection matrix

| Source or check | Observed result |
|---|---|
| Android home, menus and animated pattern | Pixels and visible changes reached the app. The pattern is the timing reference below |
| onn box → HDMI on Sony, movie playing | Input transition visible, followed by a dark frame. With the Sony TV input in front, samples stayed at 203 and mappings at 196 from 20:07:39.968 to 20:08:20.129. Zero new buffers in 40.161 s. No previews or DDP sent in that session |
| Afterglow SDR in Sony Media Player | AVC playback. Sample count stayed at 2,471 for 30.133 s |
| Afterglow HDR10 in Sony Media Player | HEVC playback. Sample count stayed at 2,511 for 15.086 s after 40 identical dark samples. Returning to menus restored delivery |
| Afterglow SDR in experimental TextureView | Motion and spatial correspondence visible. 76 preview JPEGs in 5.67 s during one section. Smooth 60 fps playback was not established |
| Afterglow HDR10 in experimental TextureView | 598 samples with 3 identical, 598 mapped in 10.035 s. Images were very dark. HDR accuracy failed to qualify |
| YouTube | Sony internal playback unverified. The paired onn exposed its UI and a repeated gray background during confirmed playback. See the dev26 observations. |
| Plex, Jellyfin, Kodi | No installations identified during the test |
| Other streaming apps, consoles, other HDMI modes, HLG, Dolby Vision | Untested. No DRM or HDCP circumvention attempted |
| Standby, wake, power cycling, prolonged operation, network drop and recovery | One short paired standby and wake succeeded on dev16. Cold boot, extended sleep and network outage recovery on the physical pair remain open |
| Shield, Google TV Streamer, Fire TV, other Sony TVs | Untested. The separate onn measurements below apply to one specific unit |

The HDMI observation establishes failure for that playback path in this trial. It does not identify HDCP, DRM or an unmapped overlay as the cause. The unprotected local files show why a missing layer cannot be diagnosed from a dark reading alone. [Architecture and supported alternatives](ARCHITECTURE.md) explain the Sony-only diagnostic.

## Five-size probe sweep

A moving white stripe, asymmetric color regions, pink, amber, orange, yellow, neutral steps and near-black bars were drawn on the TV. Each size ran for about 15 s, fixed 60 ceiling, RGBA ImageReader. The saved source label was Menus. The first window included opening the pattern. Do not treat it as a steady-state ceiling. All windows recorded zero dark samples and zero conversion errors.

| Size | Read/s | Changed/s | Sampled | Identical | Skipped | Pack mean / max ms | Probe CPU, one core |
|---|---:|---:|---:|---:|---:|---:|---:|
| 256×144 | 52.05 | 51.65 | 782 | 5 | 1 | 0.76 / 36.32 | 29.4% |
| 384×216 | 59.95 | 59.95 | 902 | 0 | 0 | 0.81 / 2.28 | 29.2% |
| 512×288 | 59.94 | 59.94 | 901 | 0 | 0 | 0.99 / 2.80 | 31.0% |
| 640×360 | 59.96 | 59.96 | 901 | 0 | 0 | 1.27 / 3.01 | 32.7% |
| 768×432 | 59.93 | 59.93 | 901 | 0 | 0 | 1.61 / 3.97 | 34.7% |

CPU includes pattern drawing. The probe did no LED mapping or output. Read/s includes skipped reads. Changed/s counts exact RGB differences between retained samples and includes the first frame. It cannot measure hidden compositor drops, unique movie timestamps or panel presentation rate. Conversion time omits upstream and downstream latency.

## Native daemon and loopback

* At 640×360 the 15.084 s steady pattern window contained 902 new packed images, 0 repeats, 1 skipped read, 902 mappings and 1,885 local DDP submissions. That is 59.80 mappings/s and 124.97 submissions/s. No preview subscription ran in that window. The peak sample cost across startup and this window was 67.01 ms. No capture interpolation was used.
* A separate receiver on the same Sony counted 2,501 valid 1,330-byte RGBW64 DDP packets over 20.001 s, 124.99 packets/s using intervals. Zero malformed packets or sequence gaps, 1,518 payload changes relative to the preceding payload starting at zero, and all 2,501 contained nonzero W. Each packet was one 165-LED frame. The smoothing clock produced intermediate output. No hardware strip, physical white contribution, Wi-Fi packet delivery or LED refresh rate was measured.
* The native embedded web page responded and an authenticated browser protocol client received 152 JPEGs in 5.01 s for a 30 fps request in a separate interval. This measures delivery to the test client. The display rate on a phone was not measured.
* Samples of runtime process PSS were roughly 23–31 MiB. A short run cannot rule out leaks or long-term thermal throttling. The pre-test configuration matched after restoration. These measurements precede the separate living-room layout and automatic startup checks.

## Video comparisons and regression tests

Both excerpts were stream copies of the supplied Afterglow files, approximately 42 s at 3840×2160 and 60 fps. The SDR file used BT.709 AVC and the HDR10 file used 10-bit BT.2020 PQ HEVC. During texture playback, the probe played the clips and the separate engine captured them. The same player is included in the combined build, but combined playback and capture still need retesting.

For the texture experiment, each preview JPEG was reduced to 32×18 and compared independently against a 10 fps offline decode of the clip. The median best Pearson correlation was 0.979 for the SDR window and 0.728 and 0.742 in two HDR windows. Mean 8-bit preview levels in the HDR windows were 0.62 and 1.45. Best-match selection is optimistic. The reference conversion did not model HDR tone mapping. These results cannot establish synchronization, color error, HDR fidelity or latency.

On the host, address and undefined-behavior sanitizers checked padding, shortened final rows, bounds, duplicates and dark thresholds. Replaying 390 decoded SDR and 390 decoded HDR-derived RGB frames through the adapter preserved every input RGB byte. Desktop Edge Focus mean LED maximum / mean frame peak were 0.408377 / 0.677930 and 0.136509 / 0.240097. These are calculated values. The R12 crop replay applied four expected synthetic changes across 600 frames and no crop changes across 3,840 frames per Afterglow file. Subtitle CTest passed. Other host checks included 2,326 packet cases, 321,048 Standard engine comparisons, 5 ICE cases and 11 picture-processing cases.

An Android 13 x86-64 emulator exercised ImageReader, EGL orientation, preview, shutdown and local backup/rollback. Final Java unit tests passed for both variants, including interrupted swap recovery and simulated Sony responses. The initial build’s lint reported zero errors and seven warnings per variant concerning orientation, API-level backup declarations, storage reporting and UI localization.

## Automatic startup update · 12.0-dev2

**XR-75X90K.** The earlier force-stopped package remained stopped after an in-place upgrade. During staging, a temporary debug manifest allowed only a system management caller with the DUMP permission to start the controller over authorized ADB. That build was replaced. The installed development APK has a private controller service. Its SHA256 matched the packaged APK. After replacement Android started the controller without starting a projection. The authenticated API showed 146 WLED addresses, input priority 255 and capture state 0. All 26 settings records matched the private pre-update backup by value. The snapshot database matched byte for byte. The active database’s file hash changed during normal operation. A runtime sample showed 22,933 KiB PSS. No Sony reboot, standby or sharing approval was performed for this update.

The existing controller uses 12 V WS2805 groups of three physical LEDs per address as reported by the owner. The working map treats the first 58 as 15 up the left, 28 across the top and 15 down the right. A separate 36-address strip runs left to right with four addresses assumed beyond each side. The right 25 and left 27 rise bottom to top. The direction was observed. The three-sided split and lower strip overhang remain estimates. The controller reported realtime off, sync sending disabled and the same effect before and after this deployment. No physical color accuracy or latency measurement was made.

**Browser.** A LAN request reached the Sony HTTP server. An anonymous status request over the ADB forward was denied. Chromium at 1280×800 and 390×844 through the forward opened Live Preview after authentication, fit it in the viewport and displayed the correct idle message. These tests did not measure phone rendering speed or movie visibility.

**Android 13 x86-64 emulator.** A cold reboot and an app update started the controller without sharing. Declining consent returned to the dashboard. One authorized session entered priority 150, released it to 255 for sleep and returned to 150 on wake with the same controller process. A second test with the local RGBW64 receiver recorded zero submissions while idle, 65 on entering standby, 65 after the hold and 69 after wake. All 69 packets were valid, 63 payloads changed and 50 included white. There were no sequence gaps. This deliberately paused test measures recovery. The 125 Hz reference above is a separate sustained test. Stopping sharing left the authenticated server running. Disabling automatic startup kept it off across replacement. Enabling it again and simulating a controller crash produced a new idle controller process without a grant.

Both Gradle flavors built. Ten engine and five probe tests passed, including eligibility for wake and the initial-dark, fade, stale and recovery transitions. Lint reported zero errors, eight engine warnings and seven probe warnings. The host replay again preserved 390 decoded RGB frames from each Afterglow trace with address and undefined-behavior sanitizers enabled.

## Sony HDMI 2 follow-up · 12.0-dev2

The owner observed the lights responding on the Sony and stopping after switching to the onn box. During that report the Android TV input activity was in front, the routing path was 0x2000 (HDMI 2) and MediaProjection was still assigned to HyperHDR TV. Both Android services were running. The fixed 640×360 RGBA reader reported one additional dark sample between 21:36:07.123 and 21:36:12.139 on the device clock.

From 21:36:12.139 through 21:38:22.548, all 27 [counter samples](tests/sony-counters.txt) stayed at 12,228 acquired, 12,212 mapped and 2,547 DDP submissions. No new frames arrived in 130.409 s. Extending the observation through 21:39:57.825 gives 225.686 s with just one additional sample, an identical dark picture, and zero additional mappings or DDP submissions. The API showed stale capture, priority 255 and zero DDP send errors. WLED reported realtime inactive. This is the expected timeout when Android stops providing images. The evidence does not distinguish an excluded hardware video plane from content protection. Counts do not establish physical LED color, frame delivery or input latency. No display images were collected during this check.

Android’s TV Input Framework offers a separate path to inspect. While HDMI 2 was active, both hardware entries for that port (2 and 9) listed only type 1 streams. HDMI 1 and 3 also listed type 1, while 4 listed no streams at the time. Only port 2 had an active playback test. The [Android 12 stream definitions](https://github.com/aosp-mirror/platform_frameworks_base/blob/android-12.0.0_r1/media/java/android/media/tv/TvStreamConfig.java#L32-L33) identify type 1 as independent video. The [Android 12 TV input capture routine](https://github.com/aosp-mirror/platform_frameworks_base/blob/android-12.0.0_r1/services/core/java/com/android/server/tv/TvInputHardwareManager.java#L1008-L1020) requires type 2, a buffer producer. No such stream was advertised in this snapshot. This is independent of the observed MediaProjection stall. It does not rule out a separate, authorized Sony interface.

To repeat the read-only inspection from the Android directory, run `adb -s SERIAL shell dumpsys tv_input | python3 tests/hdmi-streams.py`. Output varies by firmware. Missing or unrecognized entries are inconclusive.

## Sony IP control metadata · XR-75X90K

The TV’s public `getSupportedApiInfo` response marked `getScreenshot` 1.0 as **private**. Its public `getInterfaceInformation` response reported 5.7.0. [Sony’s professional display reference](https://pro-bravia.sony.net/remote-display-control/rest-api/reference/) gives generation 5.7.0 as one minimum for a localhost HDMI JPEG request. A matching version on this consumer TV leaves feature support, firmware requirements, authorization, frame rate and picture quality unverified. [Sony IP control authorization](https://pro-bravia.sony.net/remote-display-control/rest-api/guide/) is separate from signing in to HyperHDR and approving Android screen sharing.

Run `python3 tests/sony-api-info.py TV_IPV4` from the Android directory on a computer on the same trusted LAN. It requests only public metadata, filters out device identifiers and makes no screen capture requests. The check on this set returned `Interface 5.7.0 | getScreenshot 1.0 access level private | HDMI capture untested`. The last field refers specifically to the Sony API. Android MediaProjection was tested separately above.

## Actual Sony HDMI 2 and actual onn 4K Pro · dev8

**Sony.** After authorized local IP control setup, the TV recognized the selected player. Its external-input listing included the CEC player on physical port 2, logical address b. The parser accepts that complete form with an empty source field. The active HDMI-CEC routing path was 0x2000. The app used the saved key only in requests to 127.0.0.1. Two successive builds reached the HDMI video request and both received error 15. The [Sony error table](https://pro-bravia.sony.net/remote-display-control/rest-api/reference/) calls this Unsupported Operation. It did not return a JPEG. This result does not identify protection, prove anything about other ports or justify trying to bypass the refusal. Dev8 shows state 13 on the dashboard and Live Preview, confirmed in 390 and 1280 pixel browsers. It stopped requesting pictures for that session. The saved profile retained all 26 settings and its recovery snapshot.

**Player.** ADB on the connected living-room device reported onn 4K Pro Streaming Device, product jarvis2, Android 14 API 34, June 2026 patch, AMLS905X5M, Mali-G310 and OpenGL ES 3.2. The app ABIs were armeabi-v7a and armeabi. MemTotal was 2,998,840 KiB and MemAvailable was 1,172,468 KiB in one sample. The second onn was excluded. The offline build had no Internet permission. The engine and probe were installed separately, and the full engine APK hashes matched on both the Sony and the player. The full player installation started with its own database. Only LED output, layout, smoothing and disabled startup/background effects were applied. The Sony remained idle. No changes were made to the C1 or WLED firmware.

The following [counter excerpts](tests/onn-counters.txt) are deltas over selected 640×360 RGBA windows. Identical means byte-identical retained RGB, which can also mean genuinely unchanged content. Skipped samples are separately paced reads. No dark or conversion-error counts increased inside these windows. No synthetic capture frames were generated.

| Player test | Seconds | Sampled | Identical | Skipped | Changed/s |
|---|---:|---:|---:|---:|---:|
| Offline moving pattern | 15.125 | 906 | 0 | 0 | 59.90 |
| Offline SDR 1080p AVC transcode | 20.104 | 1,073 | 395 | 0 | 33.72 |
| Offline 4K SDR AVC remux, no video decoder observed | 20.083 | 19 | 19 | 0 | 0 |
| Offline 4K HDR10 HEVC remux, no video decoder observed | 20.081 | 20 | 20 | 0 | 0 |
| Offline 4K SDR HEVC transcode | 25.113 | 1,365 | 330 | 6 | 41.21 |
| Engine 4K SDR HEVC transcode, prior to layout refresh | 25.373 | 1,329 | 339 | 11 | 39.02 |
| Engine after leaving test clip | 45.520 | 1,364 | 0 | 0 | 29.96 |
| Engine after live layout refresh | 176.504 | 4,799 | 251 | 12 | 25.77 |

The original SDR clip failed to start in the test player with MediaPlayer error (1, -22). The remuxed 4K AVC and HDR10 files showed an active audio decoder only during checks. They are inconclusive picture tests. The player reported a 4K30 AVC performance point and 4K60 HEVC performance point. The 4K SDR HEVC transcode showed c2.amlogic.hevc.decoder and 36 dropped out of 1,611 decoder frames at one offline reading. The engine run showed 7 out of 786 at one reading. These are cumulative player samples. They do not measure a causal effect of HyperHDR.

With the engine, 149 preview JPEGs in 5 s were compared against the SDR reference. Median best spatial correlation was 0.972. Reference matching is optimistic. During one moving interval the app reported 58.4 processed/s, 29.7 preview JPEG/s and 124.8 DDP sends/s. The initial 146-address output had a serious layout issue despite these rates. Outside the test fixture only aggregate counters and LED data were examined. A runtime PSS sample on the player was 32,009 KiB. Neither physical LED response nor glass-to-light delay was measured.

**One-zone failure and recovery.** The owner saw flicker at the lower left. The running process changed only the first address. All remaining mapped RGB values were zero in a five-second sample. The running profile had been changed from a one-LED file output before the first frame. Reapplying the identical geometry during active capture using an interim name and then restoring the original settings refreshed the map. A complete web configuration readback matched the pre-refresh backup. Two subsequent checks showed changes across 146 mapped and 146 ICE addresses. The living-room WLED reported RGBW64 with fallback off. Across 84 [WLED Peek](https://kno.wled.ge/interfaces/websocket/) updates in four seconds all 58 + 36 + 25 + 27 addresses changed. Receiver counters advanced by 217 packets and 217 pushes, with zero additional drops or discards. The client folds white into RGB, so this does not measure a physical white emitter. A separate approximately 28 s app sample recorded 700 processed frames, 3,250 submissions and no output errors. The 125 Hz setting does not force constant transmission on unchanged scenes.

A second four-second receiver check recorded 447 RGBW64 packets, zero drops or discards and changes on all 146 addresses across 83 WLED updates. The [zone coverage helper](tests/zone-coverage.py) reported all 58, 36, 25 and 27 positions changing in both mapped input and ICE output, using 151 and 152 updates respectively. Fresh 390 px and 1280 px browser sessions reached both the live image and LED streams with the output overlay selected. The second approved player session remained active beyond 15 minutes. This is a short functional check. Physical colors and longer stability still need observation.

A short earlier sharing grant ended after a dashboard interaction about 0.2 s after approval. A second user-approved session stayed active. Dev9 guards the changing Start/Stop action for 650 ms immediately after a successful grant. Device confirmation of that guard is pending.

## Regression results · dev9

The shared mapper now retains layout changes before its first image. On an isolated Android 13 x86-64 emulator the same synthetic test failed with 1/165 active zones before the fix, then passed with 165/165 mapped and 165/165 ICE zones. Both 320×180 and 1920×1080 JPEG fixtures passed five preview swatch checks each. The final intermittent test recorded 359 valid loopback RGBW64 packets, 334 changed payloads, 329 with white, zero malformed and zero sequence gaps. It covered CEC route recognition, dark images, refusal, abandoning and restoring HDMI 2, sleep, wake, service failure, recovery and error 15. The receiver ran for 16.524 s including deliberate pauses.

The separate paired-app test ran two isolated packages on the same emulator using a simulated input service. Mutual TLS succeeded, the player entered priority 150 on simulated HDMI 2, released to 255 on another input or service outage and automatically returned. Eleven seconds of delayed 2.3 s input replies held the route. Sleep released both priorities and wake restored the existing player session. The fixture recorded zero picture requests while paired. This does not establish real TV route fidelity, LAN handoff timing, physical standby behavior or universal app compatibility.

Three native ABIs compiled. The engine passed 21 unit tests and the offline probe passed 5. Android lint reported zero errors with eight engine and seven probe warnings. The development artifacts are debug signed. The installed dev8 session and emulator dev9 trial have different evidence. Neither is a validated all-input release.

## Living-room white and geometry checks · installed dev8

The living-room receiver was on full-strip DDP RGBW64. The four outputs were WS2805 with lengths 58, 36, 25 and 27, no skip, no reversal and zero realtime offset. Neither address 0 (TV lower left) nor 58 (start of the separate strip) had a constant command in a ten-second moving sample. Across 302 ICE updates the white preview ranged from 0 to 75 at address 0 and 0 to 83 at address 58, on a scale of 0 to 255. Across 214 WLED Peek updates those addresses showed 90 and 72 distinct combined RGB values respectively. All 146 changed. During the sample, receiver counters advanced by 1,300 packets and 1,300 pushes, zero drops or discards and three lock misses. Sampling includes setup time. This is no physical measurement of the white dies. A separate four-second sample had only 13 addresses changing by more than three levels. Repeat with moving content before diagnosing a static zone.

The controller reported main segment CCT 105, blend 0 and RGB-derived CCT off. On the personal WLED tree at `cde42e08`, see `wled00/FX_fcn.cpp` in `WS2812FX::show` and `wled00/bus_manager.cpp` in `Bus::autoWhiteCalcQ8` and `Bus::calculateCCTQ8`. The expected white drive at that setting is 150/255 warm and 105/255 cool before final quantization. Equal proportions of drive do not imply equal luminous output. WLED Peek combines white with RGB. The observed first white light could still be a local physical issue. A three-emitter group shares one address.

The original map uses just 28 sampling areas across the 36 lower groups. Five groups at each end repeat the same corner. [Sony lists the width as 1,675 mm](https://www.sony.com/electronics/support/televisions-projectors-lcd-tvs-android-/k-75xr70/articles/00286218). Using [a 60 LEDs/m strip with three emitters per group](https://www.btf-lighting.com/en-intl/products/ws2805-rgbcct-addressable-led-strip) as a working assumption gives 1,800 mm total and 62.5 mm beyond each side if centered. The proposed map clips the partial edge groups and repeats one outside group per side for 34 distinct samples. The actual density and offset still need confirmation. Both configuration exports had the same geometry. The offline transformation changed only the 36 lower addresses.

## Regression results · dev10

The engine passed 24 unit tests, the probe passed five and the bottom strip tool passed three offline tests. Android lint reported zero errors, eight engine warnings and seven probe warnings. Native libraries were linked for ARMv7, ARM64 and x86-64. The isolated HDMI fixture passed 165 mapped and 165 ICE zones and two sets of five preview swatches. Its loopback receiver recorded 369 valid RGBW64 packets, 342 changes, 339 packets with white, zero malformed packets and zero sequence gaps during 16.487 seconds including deliberate pauses.

Two emulator packages with file outputs exercised the new handoff wait and switching back to HDMI 2. The player released its priority on another input, a simulated Sony service outage and sleep. It resumed after each recovery. It held the route through eleven seconds of slow replies. Stopping the TV fixture process separately broke the actual local TLS connection. The player released priority within the three-second test limit and automatically regained priority after the TV fixture restarted. The simulated Sony picture request count stayed constant while paired. The emulator test now identifies each web port by its package UID because another controller starting at boot changed the port assignments. These tests do not verify physical HDMI routing or the timing of the last packet from each sender on Wi-Fi.

## Physical paired switching · dev11

**Tested on the XR-75X90K and living-room onn 4K Pro.** The launcher and playback app run on the player. HyperHDR on the Sony checks its local input selection. Both debug APK hashes matched the build. Both private profiles were backed up, checked with SQLite and compared before and after replacement. The background helper completed the mutually authenticated check with HDMI 2 selected and no projection on either device. WLED was idle. The player then obtained its own Android sharing session. The TV did not need a sharing session to confirm the route.

* In the playback app, a moving interval ran at about 30 processed frames/s. Over a separate ten-second LED sample all 146 addresses changed in 302 ICE updates and 199 WLED Peek updates. The two first addresses showed white ranges of 0–115 and 0–120. The receiver counted 1,288 packets and pushes with no drops or discards and 11 lock misses. The controller kept its fixed white mix and original configuration.
* Opening HyperHDR on the Sony temporarily made the route unavailable. The TV reported state 17, which is an unavailable input check rather than a positive identification of a different HDMI port. The player paused, WLED left realtime, and the packet count stopped. After returning to HDMI 2 the player received a frame automatically, but the media app itself was paused. A separate Play command restored playback. HyperHDR does not press Play automatically.
* The second test used a continuously changing pattern on the player. [Hardware counters](tests/paired-switch.csv) show WLED held at 246,140 packets while the Sony dashboard was foreground. The Sony returned to its TV input at about 17:25:52. The player regained priority 150 at 17:25:55 and WLED was back in realtime at 17:25:56. The TV controller stayed at priority 255 with zero local sends. One-second timestamps are rounded down and the three devices are polled sequentially. No second approval was needed for either return.
* The [player log](tests/paired-pattern.txt) records 899 sampled frames in about 15.1 seconds at 640×360 after the second return. One sampled frame repeated and one incoming frame was skipped. The player counted 59.49 changed frames/s and zero capture interpolations. Between the first and last log lines, 602 frames were mapped, 599 JPEG previews encoded and 1,258 DDP frames submitted over 10.062 s (about 59.8, 59.5 and 125.0 per second). One allocation sample showed a 10 MiB native heap. CPU averaged 84.2% of one core during the pattern run with preview. These counts do not measure the LEDs' physical refresh, color, latency or HDR quality.
* The paired session stayed authorized while the movie was paused. After 1.5 seconds with no new frames, the engine releases stale output. Android can end the projection when locked, stopped or rebooted. Switching between the Sony dashboard and HDMI 2 in one authorized session does not establish automatic startup of a new projection, physical standby behavior or capture of other HDMI sources.

The development APK also passed 24 engine tests and five probe tests. The isolated emulator refused re-pairing with an existing link and with sharing active. During development the static launcher previously remained at state 3 after reselecting HDMI 2. With surface reattachment, the same two switch cycles both returned to state 1 and priority 150. The moving-pattern test passed input loss, delayed checks, sleep, wake and restarting the TV process.

After disconnecting both ADB sessions, 50 LAN checks over 110 seconds showed TV state 14 and player state 3 on the paused media screen. WLED held its receiver count. This is an idle stability sample only.

## Receiver timing during playback · physical dev11

With both ADB connections disconnected, the player went from a stale screen to active RGBW64 output. Across the next 100 LAN checks in 221 seconds, every observation showed TV state 14, zero TV sends, player priority 150, zero player send errors and WLED live from the player. This was an observation of ordinary activity. No playback command was issued for this measurement.

The [first timing series](tests/paired-timing-dev11.jsonl) covers 93.17 s during overlapping diagnostics. The player mapped 2,793 frames and submitted 11,637 DDP frames. WLED counted 11,641 callback intervals, 11,581 accepted packets, 60 lock misses and 8,128 presentation intervals. There were no new sequence rejections or assembly discards. The player rates use the nearest receiver sample times for this run. No player images or titles were collected. Polling occurred in sequence, so counters can differ by a few packets at the sample boundaries. One intermediate receiver snapshot was 1,136 ms old.

The [second series](tests/paired-quiet-dev11.jsonl) ran with the other test polling stopped. Over two minutes it recorded 3,577 processed frames, 14,908 submissions, zero send errors, 14,910 WLED packet accepts, one lock miss, no new sequence rejections or assembly discards and 11,385 presentation intervals. Receiver cache age stayed at or below one millisecond. During this window, 86 presentation intervals exceeded 50 ms. The 95th and 99th percentile upper bounds were 33 ms and 50 ms. The two series used different content intervals and polling loads. They cannot isolate the cause of the timing difference. Use [paired_cadence.py](tests/paired_cadence.py) with either file to reproduce the analysis.

| Dev11 interval | Mapped/s | Submitted/s | WLED accepted/s | WLED presentations/s |
|---|---:|---:|---:|---:|
| Overlapping diagnostic checks | 29.98 | 124.90 | 124.30 | 87.24 |
| Dedicated timing check | 29.81 | 124.23 | 124.31 | 94.92 |

In the tested WLED fork at cde42e08, [the DDP handler](https://github.com/dustinreed-info/WLED/blob/cde42e08f9458d962d279358a42da4ed287ca616/wled00/e131.cpp) records callback, lock and presentation intervals separately. A lock miss exits before incrementing the receive count. [The output path](https://github.com/dustinreed-info/WLED/blob/cde42e08f9458d962d279358a42da4ed287ca616/wled00/FX_fcn.cpp) records a presentation when a new DDP frame reaches the bus handoff. Multiple packets can be replaced before that point. Repeated dither output is excluded. These counters cannot measure physical emitters or establish where network timing varied.

A separate [current estimate sample](tests/paired-current-dev11.csv) during ordinary use covered 63.1 s and 6,163 additional packets. The 21 reported values ranged from 364 to 1,730 mA against the configured 5,000 mA limit. The test included a slow interval followed by active output. The firmware estimate is neither a physical current measurement nor a maximum load test. The limit was left unchanged.

## Local native rebuild · dev12

The three Android native libraries were recompiled and linked with the connection-time WLED warning adjustment. The installed dev11 APK still contains the earlier warning in all three libraries. In the dev12 APK the updated text is present and the old WLED message absent from each library. APK signature verification passed. The build reported 24 passing engine tests, five probe tests and zero Android lint errors (eight engine and seven probe warnings). No living-room installation or hardware measurements were made with this rebuild. The controller's current budget remains unchanged.

## Startup and recovery · dev13 · isolated emulator

[Recovery log](tests/emulator-recovery.txt)

Two disposable builds on one Android emulator were upgraded in place from dev11 to dev13 using file outputs. They kept their pairing. With no grant, both priorities stayed at 255 while simulated HDMI 2 was selected, deselected, unreachable and selected again. The player reported state 19 throughout. TV states were 20, 7, 21 and 20. A re-pair attempt during an approved session was rejected. The player recovered after two static launcher switches, a simulated input-service outage, delayed input replies, emulator sleep and wake and a TV process restart. This verifies the simulated selection and controller state transitions.

After a full emulator reboot the kernel boot ID changed. Both controllers started in the background, the Android launcher remained foreground and the projection service reported no active session. The four idle checks passed again. Chromium verified sign-in, the corresponding idle messages and layout at 390 px and 1280 px on both fixtures. Following one fresh grant on the player, two more static launcher switch cycles restored priority 150. Stopping sharing returned both priorities to 255 and all four idle checks passed again. This exercise used a local simulated input service and emulated networking. It cannot establish how Sony standby or CEC affects a physical player.

The build passed 26 engine tests, six probe tests and eight Python tests. Android lint had no errors and reported eight engine and seven probe warnings. This candidate includes the dev12 warning change. The real devices were running dev11 at that point.

## Delayed unlock · dev14 · isolated emulator

[Wake regression log](tests/emulator-wake-dev14.txt)

On the Android 13 x86-64 emulator, two disposable packages used file outputs and a simulated input service. A test-only check kept the reported lock state true for 2.5 seconds following each screen event. With that condition on dev13, both controllers stayed in standby ten seconds after wake. The emulator reported awake, with a player projection still active. This models a delayed unlock. It does not demonstrate that the living-room devices have had this failure.

Dev14 preserved pairing across an in-place upgrade. In the delayed test the two controllers kept priority 255 during all three sampled lock periods. The emulator went back into standby during the first delay. After the second wake the player returned to priority 150. On the third wake, a different input was selected. The player stayed at 255 before regaining 150 when HDMI 2 returned. The player kept its existing projection. Neither app was allowed to unlock the device.

With the additional delay removed, both static launcher switches, input service loss, slow input checks, emulator sleep and wake and restart of the TV controller passed. A subsequent emulator reboot changed the kernel boot ID. Both controllers started automatically, with no active projection. Neither claimed LED output during the four idle input checks. With fresh consent on the emulator, both static launcher switch cycles passed again.

An earlier dev14 run on a static launcher failed the first post-reboot reattachment check. It reported one dark sample and one skipped buffer, then no further frames. The skipped buffer's contents are unknown. An immediate retry passed both switches even before the fix. The final sampler allows one early buffer after an initial dark sample without advancing the next deadline. Deterministic unit tests cover dark followed by visible, continued darkness, a failed extra read and ordinary startup. This reduces the risk of discarding the final static picture. It cannot recover a layer that Android never exposes.

A read-only comparison on the physical dev11 pair found the same player capture service and display identifiers, active output at both ends and no new sleep cycle. A sample of three seconds included 385 sends and 385 packet accepts. The check recognized that this is insufficient evidence of standby recovery. No power or playback commands were used on the physical devices for this experiment.

The engine and probe variants passed 31 and 11 unit test executions respectively, including the same 11 common tests. Thirteen Python tests passed. Lint reported zero errors and eight engine and seven probe warnings. The signed APKs contain no simulated lock. The shared engine libraries match dev13 on all three ABIs, including the conditional WLED current warning. The physical units were running dev11 at that point. Physical standby and wake, survival of the sharing grant on those devices and HDMI CEC interactions remain unverified.

## Release decision

Native Android bring-up succeeded. All-input operation, physically measured LED color, latency and HDR playback, actual controller reliability, long-duration tests and direct C1 comparison remain open. The Sony profile is uncalibrated. No release was created. Keep the existing C1 installation for normal use.

## Incomplete input recovery on the emulator

With a valid player session, dev14 stopped checking HDMI 2 after an incomplete reply. The simulated TV returned to the correct route, but the controller stayed at state 17 and the player at state 15. Three new targeted test cases initially failed. Dev15 passed 34 engine and 11 probe test executions plus 13 Python tests. The Gradle build completed with zero lint errors and eight engine and seven probe warnings. No test fixture is bundled with either APK.

The [emulator run](tests/emulator-route-dev15.txt) covers input loss, recovery from a truncated response and an empty URI, and a deliberate refusal. Both apps released priority 150 before recovery. The refusal remained terminal. After explicitly reopening the simulated TV, two static-screen checks and the moving, offline, delayed route, standby and process loss sequence passed. These results concern disposable Android 13 apps, a simulated Sony API and file output. They do not verify the physical pair after a real standby or reboot.

To reproduce, use the paired emulator procedure with the ordinary fixtures and run `tests/route-verify.py --replies` with the same ADB serial and mode file. Run this case last because it ends with a refusal. Restart the simulated controller on an active route before repeating other checks.

## 18-minute physical HDMI 2 run on dev11

The [73 samples](tests/paired-soak-dev11.csv) span 1,079.95 seconds on the actual XR-75X90K and the living-room onn 4K Pro. Samples every 15 seconds showed TV state 14 at priority 255 and player state 1 at priority 150. The controller identified the player as its active RGBW64 source at every check. The player processed 31,887 inputs and submitted 114,727 packets with no new sender errors. The receiver counter increased by 114,674 with no increase in reported drops or discards. It recorded 56 more lock misses. The counters were read sequentially and one receiver snapshot stayed unchanged before catching up. The 53-count difference does not establish exact network loss.

During a still picture the player reported many identical samples. Transmissions fell to about one per second, then resumed near 125/s on motion. Ten PSS readings ranged from 42.7 to 45.2 MiB. Preview use varied, and some rolling capture windows restarted. The observations cannot rule out a slow leak or interruptions between polls. A subsequent check found the same projection session and 385 sender and 385 receiver increments. Neither device reported a new complete sleep and wake cycle. Physical wake recovery, actual brightness and optical latency remain unverified.

## Stationary menu on dev16

On the Android 13 emulator, dev15 initially mapped a stationary launcher when HDMI 2 was reselected. The strengthened test then saw priority drop from 150 to 255 after 1.52 seconds. The earlier test checked only the first return to 150. The [dev16 test log](tests/emulator-menu-dev16.txt) covers sustained output on the same emulator. Its simulated Sony and player use separate processes, the paired connection and file outputs.

In two 30-second observation windows the player retained priority 150 and the TV stayed at 255 for 140 checks per window. Both windows saw 32 additional mapped frames. The player reported 33 RGBA samples including the initial one, 31 identical pictures, 31 refresh requests, zero dark pictures and no sampler errors or skips in each report. This is roughly one new buffer per second on a stationary menu. CPU was 4.1–4.3% of one emulator core and native heap was reported as 11 MiB. No physical LED response is inferred.

An input service outage and emulator standby each released priority. With the existing projection, the player reacquired the still picture after both interruptions. A separate moving pattern reported 59.41 changed samples/s in 10.1 seconds with no menu refresh requests in that interval. Moving input selection, slow replies, TV process loss and restart, incomplete input responses and an explicit denial were also exercised. The emulator host reported one graphics buffer handle error during each of the dev15 and dev16 runs. The cause was not isolated.

After a cold emulator reboot the controllers started with no projection. Neither claimed LED output. After fresh approval on the emulator the extended menu sequence passed again. The physical pair remained at dev11 during these checks. This test does not establish physical wake behavior, nor can it restore a stopped or revoked projection.

The Gradle run passed 37 engine and 14 probe test executions, including the 14 shared cases. Thirteen Python tests passed. Lint reported zero errors, eight engine warnings and seven probe warnings. The APK signing certificates matched the installed development build. The three ABI variants include the WLED current warning correction. Both APKs exclude the simulated delayed unlock.

## Physical interruptions on the paired player · dev11

The [40-second input trace](tests/paired-idle-dev11.csv) contains 155 samples of the active player, collected about four times per second. The TV columns repeat the latest reading, refreshed every fourth sample. At each TV check the Sony still reported the paired route and no output. At 16.29, 24.38 and 37.52 seconds the player priority fell to 255 after its processed counter stopped advancing. Two interruptions reached state 3, meaning no new Android sample for over 1.5 seconds. The first two recovered at 16.57 and 27.71 seconds. The last interruption continued through the end of the trace and WLED was no longer live. A subsequent check showed the player active again with WLED accepting its RGBW64 packets. No switch, playback or power command was sent.

This resembles the symptom reproduced with a static emulator screen. The trace contains no picture or application identity. It cannot establish exactly what the player displayed, why Android stopped delivering buffers or whether the dev16 refresh request works on this hardware.

## Sustained delivery on the same devices · dev11

The [95-second series](tests/paired-delivery-dev11.jsonl) includes both active output and idle keepalives. The [offline check](tests/ddp_delivery.py) selects consecutive intervals averaging at least 113 submissions/s. This leaves a 68.7-second run of 2,060 mappings and 8,590 submissions with zero reported local send errors. With 146 logical addresses, each frame fits one 1,178-byte DDP datagram.

WLED recorded 6,488 callback intervals, two lock misses, 48 sequence rejections and 6,438 accepted packets. The controller handed 5,455 fresh frames to its buses. There were 97 handoff gaps over 50 ms. WLED's longest HTTP response took 1,290.5 ms. To allow for polling delays, the comparison used just the 7,304 submissions between the second and penultimate player checks against all 6,488 callback intervals. Even then 816 submissions were unmatched. No failed callback timing entries were reported.

The largest discrepancy precedes the receiver's sequence checks. These counters cannot isolate sender queues, transit, wireless conditions, packets awaiting processing or receiver queues. Multiple accepted updates may be superseded before the next bus handoff. Neither an accepted packet nor a handoff measures light. The earlier two-minute run had closely matching submission and receipt rates, so this discrepancy varied over time.

## Temporary output rate comparison · physical dev11 player

The first attempt ended before changing any setting when player priority dropped. After three successive three-second readings of at least 113 submissions/s, a later attempt changed only the player's smoothing frequency. Each rate had two seconds to settle followed by roughly 16 seconds of sampling. The same layout, ICE settings, WLED controller, brightness budget and TV profile were retained.

| Requested FPS | Mapped/s | Submitted/s | Accepted/s | Fresh bus handoffs/s | Handoff gaps over 50 ms |
|---|---:|---:|---:|---:|---:|
| [125](tests/paired-rate-dev11-0-125.jsonl) | 59.30 | 125.03 | 124.99 | 95.87 | 13 |
| [100](tests/paired-rate-dev11-1-100.jsonl) | 59.38 | 99.88 | 99.98 | 79.23 | 18 |
| [80](tests/paired-rate-dev11-2-80.jsonl) | 59.57 | 76.89 | 76.85 | 69.72 | 8 |
| [125 again](tests/paired-rate-dev11-3-125.jsonl) | 44.19 | 65.62 | 65.57 | 51.69 | 18 |

The last run fell to 1.21 submissions/s in the final polling interval. It cannot serve as a matching repeat. The configured smoothing timer rounds 12.5 ms to 13 ms in InfiniteSmoothing.cpp, consistent with about 76.9 FPS at the 80 setting. Small count differences reflect sequential queries. None of these short samples reproduced the earlier large delivery gap.

The first 125 run produced the most fresh handoffs. The 80 run had fewer long gaps and fewer total updates. The windows covered different activity, so they cannot establish a preferred rate under sustained network trouble. The test kept automatic rate changes disabled and restored 125. A second read confirmed equality with all 26 backed-up configuration sections. No WLED settings were changed.

Each linked dataset can be replayed with `python3 -B tests/paired_cadence.py FILE`. The expanded Python suite passed 22 tests, including six offline delivery cases and three tests for monitoring paired input. Only tests, measurements and documentation were added after building the signed dev16 package.

## Dev16 on the physical pair

On December 12 the XR-75X90K and living-room onn 4K Pro were backed up privately, then updated in place from dev11 to dev16. The signing certificate matched. Both installed APK hashes matched the build. Both controllers started in the background. Settings, pairing identities and peer records matched the pre-update values. No LED output was active before the new sharing approval. The player progressed from state 19 to 15 and then to 1 at priority 150 after approval on the onn. The Sony reported the paired HDMI 2 route at priority 255. No extra Sony sharing approval was needed. The receiver identified the onn as its RGBW64 source.

The [first trace](tests/first-physical16.csv) had 155 player polls over 39.78 seconds with no sampled priority loss, 1,402 new mappings and 3,459 submissions. A three-second receiver check near the start counted 387 submissions and 263 accepted packets. This short sample warrants further testing. A [subsequent 12-second interval](tests/first-physical16.jsonl) had 25 mappings, 12 submissions, 12 WLED accepts and 12 fresh bus handoffs.

The [second trace](tests/hold-physical16.csv) covered a stationary picture. The player retained priority 150 across all 156 polls over 39.96 seconds, with 78 mappings, 40 submissions and zero new local send errors. TV checks stayed at 255 with no submissions. During this period the refresh requests and identical picture counts advanced. A [second receiver check](tests/hold-physical16.jsonl) had 23 mappings, 12 sends, 12 accepts and 12 bus handoffs. One update per second maintains a still color here. The app did not synthesize moving pictures.

Use paired_hold.py for the CSV files and paired_cadence.py for the JSONL files. The two dev16 traces and the earlier dev11 run use different content. These tests do not establish continuity between polls, general app support, physical brightness, or automatic resumption after a real power cycle. The player still needs a fresh Android sharing grant after the previous one ends.

## Living-room bottom strip and temporary suspension

A four-corner picture showed orange at bottom left and blue at bottom right. Mapped samples at the ends of the lower strip were approximately (125,60,2) and (21,29,127). In a separate four-second sample, ICE estimated (87,29,1) and (6,10,90) with zero white at both ends. WLED Peek reported the same two endpoint colors. A static source can send a DDP keepalive roughly once per second. The combined ICE preview can display a waiting message between these packets because RgbwPreview.h expires a sample after 500 ms. Use Mapped input to inspect the source. This does not measure the wall.

For a temporary check, player LED transmission was suspended. The test sent unicast RGBW64 directly to the single living-room WLED, using 36 identical groups at addresses 58 through 93. It used dim red, green, blue and zero for about four seconds each. It preserved the preceding combined color samples for the other addresses. During the zero interval, WLED Peek showed zero for all 36 bottom groups, yet the owner observed alternating groups on the left staying white. After the test the player resumed and WLED Peek returned to orange and blue.

After a private backup, the requested WLED restart returned to live DDP automatically within the first successful poll at 7.3 seconds. Settings were unchanged. The boot preset changed the active brightness, CCT, effect and color. All four were restored and a subsequent read matched the original runtime state. The owner then observed strobing on the first part of the lower strip. Player LED output was suspended and the living-room receiver was turned off. The player processed more input while its send count stayed at 4,081 and the WLED receive counter stayed at 44. This is a temporary software stop. A restart or reactivation could resume output. If strobing recurs, switch off the physical supply and leave it off for inspection. See [Electrical Safety First](https://www.electricalsafetyfirst.org.uk/press-and-media/avoid-housebling-hazards-for-a-safe-christmas/).

A host test compiled the local WLED cde42e08 implementations of Bus::calculateCCTQ8, Bus::autoWhiteCalcQ8 and BusDigital::encodePixelQ8 with a mock pixel sink. The 41,472 cases covered 36 addresses, eight phases, dither modes 0/2/3, CCT 105 and 127, brightness 0/128/230/255, and six colors without white. All returned zero white drive. The test included an initial high white command, followed by black. It excludes the device's bus driver, timing, power, cabling and physical chips. The source of the strobing is unresolved. At this stage no firmware, current limit or permanent WLED configuration change had been made. See the later timing trial below.

## Offline geometry and test media

A new offline candidate uses all 36 groups across the full TV width. It assigns the first 12 of 25 right lamp groups and the first 13 of 27 left groups to the matching lower corner. These counts approximate the owner's observation. The remaining groups follow their respective edges from the bottom up. The top and sides of the TV are unchanged. The candidate remained offline during suspension. See the return-to-color checks below. The Python suite passed 24 cases including two floor-layout tests.

The full 212-second 4K60 SDR and HDR10 Afterglow originals and two alternative MP4s were copied into the player’s application Movies directory and read back by SHA256. Both alternatives have 12,720 video frames, a silent AAC track and no chapter data track. The SDR alternative was transcoded to HEVC Main with BT.709. The HDR alternative retained the exact original HEVC Annex B hash, Main 10, BT.2020 and PQ. The presence of those tags cannot confirm TV HDR mode. Full-length playback on the physical player was not verified.

## Return to color and layout update

Later the owner reported that the whites had stopped strobing and the strip showed color. The player’s submission count was flat at 4,081 during the pause. Five-second reports show a new capture sampling window and 4,088 submissions at the next reading. Both Android devices reported the same boot history and the same player projection identifiers. WLED uptime continued across the return. The receiver's state and configuration both matched the pre-pause snapshot. Three further sends and three accepts were recorded during a follow-up poll.

Turning off the LED device component is temporary. In HyperHdrInstance::handlePriorityChangedLedDevice an input returning from the lowest priority can enable the device while the instance is active. The session checks cannot establish the trigger of the observed restart, and they do not isolate the white fault. The output resumed before the geometry change. The reported recovery does not demonstrate a repair or a physical standby cycle.

After a new private backup, the floor layout was applied to both Android controllers. Each full readback differed from its original only in the LED geometry. The original 58 TV zones were retained. The separate 36-address bottom strip now has 36 distinct groups instead of 28. The right lamp uses 13 visible groups, the left 14. In two sets of 61 mapped frames on the stationary four-corner picture, the maximum difference across TV and lower-strip RGB samples was zero. All groups below the screen matched the nearest corner. This verifies the mapping for this picture. It cannot determine the exact heights of the lamps.

The private browser viewer can show these four outputs separately. Its room diagram labels the optional independent white or ICE sample for a still picture and expires that sample after 1.4 seconds. This viewer is separate from the dev16 APK. The viewer has no configuration or light controls.

## Dev16 standby and dashboard return on the XR-75X90K

Both checks used the real HDMI 2 pair with a stationary four-corner picture on the onn. Only the Sony received navigation or power commands. Private before and after checks used standby_check.py. Both checks found the same player capture service and virtual display identifiers and increasing packet counts over a final three-second window. The TV made zero submissions. The player stayed in its existing approved Android session.

| TV action | Settled idle samples | First live poll after return command | Follow-up after that poll | Additional player sends / WLED accepts |
|---|---:|---:|---:|---:|
| [Standby, then wake](tests/paired-standby-dev16.jsonl) | 10 | 4.085 s | 28.171 s | 28 / 27 |
| [Open HyperHDR dashboard, then return to HDMI 2](tests/paired-return-dev16.jsonl) | 8 | 2.612 s | 39.443 s | 39 / 39 |

* Sony sleep was requested at 1.407 s and wake at 9.575 s. Both devices recorded sleep and wake in the same boot. The player was still live during the transition into sleep. Both were asleep by the 3.257 s poll. WLED reported off and its receive count stayed at 671 until recovery. The first live poll began at 13.660 s.
* The dashboard opened on request at 1.569 s. The player yielded while the Sony could not confirm the input. WLED reported off with 790 accepts from the 3.253 s poll. The return command was issued at 8.443 s. The TV reported routing path 0x2000 and the first live poll began at 11.055 s.
* Each JSON line contains elapsed seconds, TV and player power states, TV and player counters, receiver counters and the poll duration in seconds. Each Android array contains state, priority, processed count if available, sends and errors. The WLED array contains on, live, sender matches player, and total accepts. Polls started about 650 ms apart and read devices concurrently. A difference of one in the two counter deltas alone cannot establish packet loss.
* These are sampled recovery times for two individual tests. Keepalives account for the low rates on the still picture. The tests did not measure optical latency, motion, automatic playback, prolonged sleep or cold boot. Android still requires permission for a new sharing session.

## Bottom strip recurrence and estimated current

The owner observed renewed flashing after the earlier return to color. Both Android instances were paused and WLED reported off. The owner subsequently saw no flashing. WLED Peek still showed the saved white effect even when the controller reported off. The fork checks strip brightness before reporting a lit pixel. See the dev18 shutdown replay below. A software preview cannot verify the emitted light.

The local WLED build identifier was 2612124. The WS2805 pulse table in cde42e08 and its RMT conversion imply about 1.10 µs per data bit at the default factor. The [Worldsemi timing table, page 3](https://datasheet.lcsc.com/lcsc/2306301035_Worldsemi-WS2805_C5446697.pdf#page=3) specifies at least 1.25 µs. A backed-up trial used WLED's existing custom layout on the second output only, with the same five-channel order, 325/975 ns for zero, 675/625 ns for one and a 300 µs reset. These are configured values. The electrical waveform was not measured. No firmware, preset, sync or 5 A limiter changes were made. Reverting the trial means restoring the original second output with the custom override disabled. Reinitializing a bus can affect all outputs. Do this only after the physical fault has been investigated.

With both Android instances paused, a single eight-second dim amber command (RGB 28/9/1, W 0) targeted addresses 58–93. Other addresses received black. WLED accepted all 160 frames plus three black frames, reported 319 mA at four polls and returned to off. The owner noticed no flashing during that brief interval. This was a fixed pattern. The player then resumed normal RGBW64 delivery with a black fallback color set temporarily before reconnecting.

[Fourteen live readings](tests/paired-current-dev16.csv) over 40.904 s ranged from 309 to 1,043 mA at brightness 230. The receive count increased by 1,923 and the lock miss count increased by 12. Three overlapping later samples showed 1,044, 1,043 and 1,043 mA. Over that 5.994 s interval both sender and receiver counts advanced by six, with no new lock miss. None of these estimates reached the configured limit. A separate earlier four-second preview sample showed changes in 63 of 146 zones, a peak ICE white of 5/255, and 414 accepted packets. A second attempt to sample the ICE stream during the recurrence timed out. There is no synchronized optical measurement or LED channel trace at the instant of the fault.

Flashing returned under normal use and was reported again after a software shutdown. Both instances had been paused and the WLED count remained at 3,259 over a subsequent 47-second observation. The [WLED API](https://kno.wled.ge/interfaces/json-api/) reports a calculated limiter estimate. The 266 mA value when off matches 120 mA for the ESP32 plus 1 mA per logical address in this build. It cannot establish electrical isolation or physical current. After the owner power-cycled WLED the controller reported preset 1, brightness 128, no active DDP, and the trial timing still saved. The temporary black fallback was gone. The owner reported normal behavior at that point. This was standalone WLED operation.

**Fault unresolved.** Neither a restart nor the timing change prevented recurrence. Avoid further live lighting tests on a flashing installation. Keep the affected supply off pending inspection. This trace cannot distinguish controller or output-driver faults, power or signal problems and a faulty strip. It does not demonstrate a physical fix.

## Dev17 candidate on an isolated emulator

The previous player discarded 340 ms of a valid route when its next positive response took 480 ms. The new regression case failed on dev16 with zero left instead of 340 ms. Dev17 keeps at most those 340 ms, immediately honors shorter deadlines and retries after 150 ms. Subsequent late responses alone cannot keep the original grant alive. A fresh on-time reply is required.

[Paired emulator results](tests/emulator-late-dev17.txt) used Android 13 x86-64, the dev16 Sony fixture, file sinks and a stationary launcher. Both player fixtures delayed every seventh positive response by 480 ms. The dev16 player lost priority 0.88 s into the first hold. With dev17 the two ten-second holds each delivered 47 successful polls and 10 new mappings. The input outage and sleep both released the player. The seven-second holds after reconnect and wake recorded 32 and 33 successful polls. Incomplete input responses and empty input lists each caused a pause and recovered on a valid response. An explicit refusal stayed terminal. These tests exercise a simulated routing fault. They do not associate it with physical flashes.

The engine suite passed 41 test executions and the probe suite passed 14, including shared tests. Android lint reported zero errors, eight engine warnings and seven probe warnings. All 35 Python regression tests passed. The new APKs kept all native libraries byte-identical to dev16. The injected delay marker was absent from the normal application bytecode. The devices remain on dev16. No physical validation of dev17 has been performed.

## Dev18 shutdown tests

### Why a reported off state could leave white visible

On the first pause the manual shutdown procedure sent another immediate off after pausing HyperHDR. The saved controller snapshot shows power off, live off, a 700 ms transition, brightness setting 230, solid white, 283 FPS and an estimated 1,456 mA. In the local fork at `cde42e08`, `wled00/ws.cpp` gates Peek on `strip.getBrightness16()`. The power flag and actual internal brightness can disagree during a fade.

The [host replay](tests/wled_shutdown.py) compiles the HyperHDR request generator with the fork's state parser, realtime exit, brightness transition, color encoder and current estimator. It substitutes a simulated clock, a single saved color and a mock pixel sink. It excludes ESP32 scheduling, waveform generation, hardware, preset switching and segment changes. The modeled initial condition is a live session with a saved off state. The first restore request was not recorded on the wire.

In `wled00/json.cpp`, the second off sets the one-time duration to zero. If the target brightness is already zero, this request can skip the state update. In `wled00/led.cpp`, handleTransitions only advances an active transition with a positive duration. This can strand the instantaneous brightness above zero. With the old restore, a single off finished normally. Adding the second off at each integer millisecond from 1 through 750 left nonzero brightness after three seconds in **699 of 750** cases. Dev18 applied zero immediately and kept it there in **all 750** cases. The configured duration remained 700 ms. The local stop helper also now requests an explicit state refresh on this fork. It was only replayed offline.

| Simulated fallback and time of second command | Internal brightness out of 255 | WLED estimate over eight dither phases |
|---|---:|---:|
| Previous restore, solid white, 124 ms | 189.258 | 1,456 mA |
| Previous restore, solid white, 125 ms | 188.930 | 1,453–1,454 mA |
| Previous restore, black, 125 ms | 188.930 | 266 mA |
| Dev18, solid white, 125 ms | 0 | 266 mA |

The model uses four groups of 58, 36, 25 and 27 logical pixels, CCT 105, 55 mA per address at full five-channel output and the controller allowance of 120 mA. The 124 ms example reproduces the earlier estimate. The actual interval between the two HTTP requests is unknown. The same 266 mA estimate can occur for a black effect at high internal brightness or for zero brightness. These are calculated values. Neither result explains flashing during active playback or identifies the physical cause.

### Output replacement and standby

A first emulator test with the transition change alone returned to file output after wake. The receiver recorded three starts and only two matching restores. The last restore was absent. After changing worker shutdown order, the same test completed three times on the Android 13 x86-64 emulator. Each run used a disposable unpaired player, a single approved session and a loopback WLED fixture. Android reported idle before capture, priority 150 when active, 255 in standby and 150 after wake. The sender count held steady during standby. File output was restored at the end of each run.

| Run | Matching starts and restores | Valid RGBW64 packets | Malformed | Sequence gaps |
|---|---:|---:|---:|---:|
| 1 | 3/3 | 276 | 0 | 0 |
| 2 | 3/3 | 273 | 0 | 0 |
| 3 | 3/3 | 285 | 0 | 0 |

[Receiver trace](tests/emulator-shutdown-dev18.txt) and [three runs with the initial failure](tests/shutdown-runs-dev18.txt). The receiver checked 1,178-byte datagrams for 146 addresses. Sleep is part of the test, so aggregate throughput is unsuitable for a maximum-rate benchmark. This isolated test does not evaluate Sony HDMI access or physical light.

All three packaged native libraries matched their staged binaries and the corresponding test APK libraries. The engine ran 41 unit tests and the probe 14 including shared cases. All passed along with 35 Python tests and the eight existing power request combinations. Android lint reported zero errors and eight engine and seven probe warnings. Dev18 has not run on the living-room hardware or desktop. The paired route change from dev17 is included. The physical installation was paused during these lab tests.


## Dev16 playback and onn sharing indicator

After the power cycle the owner requested all four outputs. Both devices still ran dev16. The [120-second trace](tests/paired-playback-dev16.jsonl) has 25 polls. The Sony deferred to the onn at every poll. The player processed 4,305 frames, submitted 4,192 and reported zero send errors. WLED recorded 4,189 accepts, two lock misses and 3,472 presentation intervals. These are independent counters with slightly different sampling windows. The normal program contained quiet periods. The rates do not establish maximum throughput or physical stability. The flashing fault remains unresolved.

A fixed bright indicator occupied pixels 613–631 horizontally and 8–19 vertically, inclusive, in a 640 × 360 capture. Four zones sampled it. Before adjustment the right lamp tip showed changing color with an elevated minimum in each RGB channel. The indicator is a plausible source of the persistent pale tint. After a private backup, only the onn sampling geometry changed. Native sampling boxes were read back as follows.

| Zero-based address | Left | Top | Width | Height |
|---|---:|---:|---:|---:|
| 41 | 594 | 0 | 16 | 29 |
| 42 | 617 | 22 | 23 | 7 |
| 43 | 634 | 0 | 6 | 24 |
| 118 | 608 | 22 | 32 | 6 |

The other 142 zones, color calibration and Android indicator stayed unchanged. In a subsequent still scene, the HyperHDR preview and WLED Peek agreed on RGB 3, 6, 16 at address 118. The separate white preview read 0 on an 8-bit scale. In ten seconds there was just one distinct LED frame. Twelve of 146 addresses had nonzero white with a maximum of 3/255. These values are rounded software commands. They do not measure emitted light, warm/cool balance or saturation across a movie. No content was saved in the trace.

## Dev20 Twinkly validation

On the physical onn with dev19, the tree initially accepted realtime mode. After 35 submitted frames, mode polling returned HTTP 401. The controller later returned to the original movie. Restarting only the tree submitted 207 additional frames before a second 401. Matching Movie identifiers were verified again after recovery. The underlying cause is unknown. During the reported flashing the tree worker had stopped sending. WLED reported off after the player was paused, the receive count stopped and the owner reported the flashing stopped. These observations cannot identify the physical source of the fault.

The dev20 lab candidate keeps separate counters for calculated previews and local network submissions. Host loopback tests passed 20 cases. A status-only run of the same session code on the real 540-light tree recorded 36 matching Movie observations over 74.3 seconds with three fresh logins following HTTP 401. This run did not change mode or send lights.

The Android 13 emulator received an unprotected moving pattern. Its WLED fixture received 416 valid RGBW64 packets, 414 changed payloads and no malformed packets or sequence gaps. The synthetic tree received 63 valid 540-pixel frames across two realtime sessions, each followed by a return to Movie. A forced 401 recovered in the same session. The preview returned 540 coordinates and RGB commands, cleared them on standby and disable, and produced 540 calculated commands in file mode with no new tree requests, no tree datagrams and zero DDP submissions. The browser check used the owner's projected geometry on a synthetic pattern with file output. Sign-in, automatic preview, color rendering, frame bounds and the Tree toggle passed in Chromium at 1280 and 390 pixels wide. No pictures, private map, controller addresses, credentials or session tokens are included in the trace.

[Emulator and host checks](tests/twinkly-dev20.txt). See the [Twinkly guide](../tests/twinkly/README.md) for reproduction. The tests do not establish that a physical tree will stay synchronized or that the physical flashing has been resolved.

## Dev21 tree recovery and standby

The native host suite passed 27 simulated controller cases. The added cases cover spatial mirroring, idle off, respect for a manual change, a transient HTTP error after renewal, two early expirations during streaming, repeated unavailable reads and an explicit 403. The Windows-hosted Android 13 emulator used a synthetic 540-light controller and a loopback 146-address RGBW64 receiver. The first standby assertion sampled a DDP count of 331 at priority clear and 333 after shutdown. The tree was already off. This was too early to establish silence. The test now observes the tree worker entering its waiting state and checks for quiet across a separate 700 ms interval after settling.

On the rerun, the tree received 66 complete frames across sleep, wake and disable. Its two realtime transitions were each followed by off. DDP held at 319 throughout the settled standby samples. The fixture accepted 441 packets, 437 with changes and 426 with white, with no malformed packets or sequence gaps. The stream recovered after an injected HTTP 401 and 503. The synthetic preview and mirrored file preview passed Chromium checks at 1280 and 390 pixels. [Test counters](tests/twinkly-dev21.txt) distinguish calculated and transmitted pictures. Android lint reported zero errors and eight engine and seven probe warnings.

In the living room, a temporary computer sender using the earlier worker processed the paired player's compressed preview. The controller invalidated the session repeatedly. One run ended after 4,299 tree frames and 11 renewals. The supervising process observed off, reconnected and delivered over 4,000 more frames. The reason for expiry is unknown. These were computer submissions, not native dev21 throughput or physical brightness measurements.

The owner observed renewed flashing after the bottom strip resumed at the 60 Hz setting. This also happened after an earlier timing change and power cycle. Some groups had stayed lit during an earlier off command. Physical wiring, WS2805 input behavior and strip integrity are unresolved. Software color values and WLED current estimates cannot verify emitted light, line voltage, waveform quality or solder joints. The controller limit was retained. This build does not fix the flashing.

The paired onn received the dev21 APK after backup. The installed APK digest, pairing hashes and profile were checked. Android reported sharing with the player at priority 150. At this check physical output remained paused with the lower 36 addresses disabled. The native output settings were Spatial, 35%, 14 FPS, mirrored and off on idle. The source-side workaround still requires a compatible unprotected app and valid Android consent. The Sony itself remained on dev16. This installation check does not establish automatic recovery on physical hardware.
