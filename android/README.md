# HyperHDR for Android TV • R17 development build

[Download dev32](https://github.com/dustinreed-info/HyperHDR/releases/tag/android-tv-dev32) · [Install and roll back](#install-and-try) · [Build](#build-on-linux-x86-64) · [Tests](RESULTS.md) · [Source and notices](DISTRIBUTION.md)

Install **Ambilight-R17-Android-dev32.apk** for the full app. The smaller probe is optional. Both are debug-signed prerelease builds for a trusted network. Back up before updating. Android requires approval to start sharing again after an update.

**Capture limits.** On the tested XR-75X90K, the TV could share menus but could not supply the HDMI picture. The paired onn 4K Pro can share some pictures at the source. Netflix video was unavailable. YouTube menus appeared, but video sync remains unverified on dev26. See the [device measurements](RESULTS.md) before installing.

The Android worktree starts at [personal HyperHDR R12](https://github.com/dustinreed-info/HyperHDR/tree/92523f46292e0e9cdf5e42ef1b72b45a7c57a5cb). The Android APK has its own version, data and signing identity. The shared engine now includes [R17](https://github.com/dustinreed-info/HyperHDR/tree/f657965023fd2cef05b372f57e91f79b28e87bf8). The webOS archive is separate.

**Dev32 records sustained sender queues.** In Live Preview, open Timing and link WLED. On supported RGBW64 senders, a counter identifies continuous busy samples spanning 50 ms or longer. Adaptive preview recovers to a 6 ms reserve on stable connections.

**Dev31 adds Adaptive preview.** Select Adaptive in Live Preview to adjust buffering between 6 and 120 ms as arrival timing changes. Live, Paced and Smooth remain available. LED identification restores the latest input even on a still picture. Experimental DDP pacing lets flashes, scene changes and transitions to and from black bypass queue delays.

**Dev30 adds linked preview diagnostics.** Open **Live Preview**, then **Timing** and **Link WLED** to compare input, sender and fresh LED rates. The viewer associates each controller reading with a nearby preview frame by server time. The readings describe LED bus submissions and include sample age. They cannot measure optical delay.

**Adaptive RGBW** is optional under **ICE A/B** in the Enhanced profile. Try this with Full precision first. To limit the number of updates waiting on a busy Android UDP socket, enable the experimental queue option under WLED device settings. This applies to single-packet RGBW64 streams at 100 Hz or faster. Both controls start off. Existing profiles, automatic handoff and Android capture behavior are retained. Before a downgrade, restore the pre-dev30 ICE bank if you saved profiles with Adaptive RGBW enabled.

**Dev29 adds the strip monitor.** Open **Ambilight diagnostics** on the overview page and select **Measure frame delivery and strip output**. With WLED build 2612132 on ESP32, the dashboard shows post-limiter SK6812 or WS2805 channel averages, fresh and replaced frames, and the estimated time from a packet arriving to a new frame reaching the LED bus. Older firmware can show a subset of those readings. The default poll stays lightweight. The Twinkly panel and the Android capture and handoff paths are unchanged.

**Dev28 adds Paced preview and local timing measurements.** Live keeps the lowest viewer delay. Paced and Smooth buffer approximately 120 and 150 ms respectively in the browser and keep the matching LED overlay. Open Timing to compare arrival, decode and paint intervals. Save JSON exports the most recent 360 timing samples at most, without colors, images or addresses. The LED output timing and capture permissions are unchanged. The physical results below cover earlier builds.

**Dev26 adds optional automatic WLED handoff.** Both living-room layouts have 146 enabled addresses including the 36 groups below the TV. The physical strip has flashed intermittently. Controller readings cannot confirm physical stability. See the [test results](RESULTS.md) and [tree guide](../tests/twinkly/README.md).

## BRAVIA and WLED handoff

The paired Sony grants HDMI 2 to the player while the TV is awake on that input. Use **Auto** and approve Android sharing on the player. The Sony can monitor the selected input without sharing its own screen. Its internal apps need their own active capture session for picture matching.

| Condition | Player behavior |
|---|---|
| HDMI 2 confirmed and picture available | Send HyperHDR colors, including the bottom strip. |
| Blank capture, sharing badge alone or lost signal | Let the input expire and stop sending. Detection takes time and some overlays may still look like a picture. |
| Standby, different input or lost confirmation | Release the player output. |
| Confirmed HDMI 2 and fresh picture return | Resume within the same approved session. If Android ended sharing, approve a fresh session. |

For WLED to keep handling idle lighting, use the following settings on each HyperHDR sender that drives that controller.

1. Back up the HyperHDR profile. In WLED enable realtime reception, use a finite timeout such as 2,500 ms and leave realtime override off. Set the desired underlying lighting while sync is idle. An existing adaptive lighting service may manage that state. For darkness when idle, set WLED off. Some controllers require a nonzero remembered brightness.
2. In HyperHDR LED Hardware select WLED, DDP and **Use WLED realtime timeout when DDP stops**. Enable **Let WLED handle idle lighting**. Keep startup and background effects off. Save. The new setting defaults off and takes precedence over brightness override and original state restoration. It does not install a schedule or an adaptive service.
3. With a visible picture check WLED for active DDP. HyperHDR reads the WLED realtime timeout at connection and reports it as `output.handoffMs` in the Ambilight status. If WLED cannot report enabled reception and a finite timeout, the driver waits and retries without taking control.
4. When packets stop, WLED returns to the current underlying state after its own timeout, measured from the last packet. This also works if the sender disconnects, provided no other sender keeps realtime active. The last color can linger during that interval. HyperHDR sends no state writes or extra black frames on normal release. WLED behavior depends on the installed firmware.
5. To revert, turn off **Let WLED handle idle lighting**. Existing brightness and restore settings take effect again. Twinkly has a separate **Turn off the tree when the picture stops** option.

The timeout is the start of release. The WLED fork can add a fade of up to 700 ms before leaving realtime mode. See [handoff tests](RESULTS.md#dev26-wled-handoff-and-youtube).

### Living-room WS2805 settings

The installed onn uses **Enhanced** with automatic profile selection. Its active **Base** tuning uses RGB reserve **0.5** and **Steady first step**. These settings keep more of the tinted contribution in RGB and add hysteresis around the first code above black. The configured WLED controller splits one white channel into warm and cool. Actual color depends on the emitters, controller brightness and wall. This profile is separate from the TV and webOS profiles.

In **Live Preview → ICE A/B**, use **Undo last save** to revert the most recent save if the room adjustment is still the latest edit. To compare later, export your current bank first, then import the bundled WS2805 profile or its before-adjustment copy as a draft. Use **Try Enhanced** before saving. Saving replaces the whole bank. A fresh APK installation uses its defaults until configured.

The [room report](tests/ws2805-dev26.md) explains the measurements, scope and replay commands.

## YouTube on the paired onn

The tested YouTube TV app showed menus in sharing, then a flat gray background and the sharing icon during playback. A working menu or an active decoder alone cannot establish video capture. Use `python3 -B android/tests/player_signal.py SERIAL --youtube` on an already authorized player to check playback categories without collecting titles. Compare those results with the picture and LED counters.

Dev26 checks for the measured badge above a uniform neutral background near RGB 16. In **Auto**, if that exact blank field keeps arriving, the paired player tries EGL once on the existing projection. If it still has no usable picture, it returns to ImageReader and waits. The alternate path may receive the same surface. A fully uniform dark gray scene with only the badge could also trigger the check. This change has only been tested with synthetic input. Scene matching during YouTube playback on the physical player remains unverified.

## HDMI edge colors on the player

Dev25 can receive scene colors produced by a separate lighting device. Select **HDMI edge colors** on the player to configure DreamScreen or a DRGB source. This input defaults to Off. It can run without Android sharing, and the existing Sony pairing controls whether HDMI 2 may drive the lights. Fresh packets take precedence over other Android sources. Stop the sender to fall back to an existing sharing session. Disable the feature separately to stop listening.

Read the [source requirements, protocol, adapter build and test instructions](EDGE-COLORS.md) first. A lighting sender is required. The isolated tests used generated colors. A physical box must supply matching colors during the movie for this to work with Netflix. Live Preview shows a reconstructed grid. The optional ESP32-S3 project consumes compatible light data only. No update to an existing light controller is required.

## What happens during Netflix playback

On the paired onn, Android exposes the sharing badge while the picture underneath stays black. Starting in dev23, HyperHDR lets the last real picture expire, shows a message in Live Preview and waits for visible pictures. This behavior applies to the measured badge area on a paired player. It cannot detect every overlay, and a genuine scene confined to that small area could also be skipped. When Android exposes video again the same sharing session can resume automatically.

With an already authorized player, run `python3 -B android/tests/player_signal.py SERIAL` from the repository root while Netflix plays. The read-only test checks foreground playback, the active video codec, the HyperHDR sharing session and whether the system lists the color-zone permission. It returns fixed categories only. Android diagnostic formats vary. An inconclusive result does not establish that capture is possible. No title, keys, video frames or playback history are needed.

### Direct player colors on Android 14

Dev24 adds an app interface for a cooperating video player to send 32 × 18 RGB zones directly. **Auto** accepts this input while Android sharing is active. The built-in **Play local MP4** player implements it for unprotected local clips. It requires no server, camera or new firmware. The handoff retains the active HDMI route, display and session checks. Choose **ImageReader** or **EGL texture** to force projection alone. A device's Android version does not imply support in a third-party streaming app.

For the first test, use an empty file-output profile. Select **Auto**, grant sharing and play a local test clip from the app’s Movies directory. Watch the counts for grids, changes and submissions. When the source supplies a changing signal, the engine reports state 23. Live Preview then shows the 32 × 18 colors. When the signal stops, selection returns to the available shared picture. A black or missing shared picture still results in idle lighting.

The [local Binder interface](src/main/aidl/info/dustinreed/ambilight/IPlayerZones.aidl) accepts senders signed with the same key. Read the [integration notes](ARCHITECTURE.md#android-14-player-interface) before integrating a player. No third-party application was modified. Netflix did not supply compatible color data during testing.

To repeat the player test on an isolated Android 14 emulator, use the engine APK with default file output, approved screen sharing and Auto. Put the local, unprotected Afterglow clip in the app's Movies folder. From the repository root on the emulator host run `python3 -B android/tests/player_zones.py --serial emulator-5584` with the actual emulator serial. Enter the local test password and choose **Play local MP4**. The monitor checks for sustained state 23 with completed mappings, followed by state 1 when the picture returns. A dark segment can also trigger fallback. Confirm the grid counts under **Projection** or in the AmbilightTV diagnostic log. The [results](RESULTS.md#dev24-on-android-14) separate the emulator, real player and controller observations.

### Video zones trial on Android 16 and later

Use this only on a separate trial device without another active ambient-light app. In HyperHDR TV select **Input** until **Video zones trial** appears. Choose **Start Android sharing**, read the detector warning and select **Test once**. Approve Android sharing. The detector can affect other ambient backlight clients. The choice requires confirmation again for later sessions. Stop sharing to end the trial.

Check the zone counts on the TV with the moving pattern, then independently with the desired app. Only a valid changing 32 × 18 grid qualifies. During grid input, Live Preview represents those coarse colors. If the vendor detector supplies no data, the app falls back to normal projection. A grid during a menu says nothing about a movie. Test a known red and blue pattern for channel order and check for a changing picture with menus closed. Neither of the living-room devices offers this trial. No physical Android 16 vendor detector or protected playback has been validated.

## Install and try

1. Use the offline **Ambilight Probe** to check what Android can see. **HyperHDR TV** includes the native engine, capture and browser interface in one APK. It works independently of the probe. These development APKs use the local debug certificate. Verify the supplied hashes before installing. If building locally, retain your signing key privately for updates. Use a trusted network.
2. Check the target serial with `adb devices -l` and the SKU with `adb -s SERIAL shell getprop ro.boot.product.hardware.sku`. For a first installation use `adb -s SERIAL install Ambilight-R17-Android-dev32.apk`. For an update export your configuration first, keep a copy of your working APK and use `install -r` with the same signing certificate. A signature mismatch needs investigation before any uninstall.
3. Open **HyperHDR TV** with the remote. The first launch sets up the web sign-in code. **Automatic startup** defaults to On. On subsequent TV launcher selections the app can go directly to Android’s consent screen. Cancel to stay in the dashboard, or choose **Start screen capture** there when ready. For whole-screen sharing select the entire display where Android offers a choice. A quick start returns to the previous task after approval. This cannot switch a TV input or expose video Android withholds.
4. Open the HTTP address on the same trusted LAN or scan the QR code. It contains the URL only. Sign in with **Initial sign-in code** and change it in HyperHDR. After changing the password, use the new password. Bookmark `http://TV-IP:8090/?preview=1` with the TV’s actual address and configured port. The preview opens after login and displays sharing status even while idle. Use the base URL for configuration. The web server uses HTTP. Keep the LAN isolated and never forward the service ports to the internet. Sharing can include sensitive screens. An authorized browser with Live Preview open can see them.
5. The factory output is a file sink at `/dev/null`. Set your own layout and controller in the browser. Use WLED discovery in LED hardware settings or enter the verified address. Keep the C1 and its controller separate. Do not have two senders driving one strip. Select DDP, 16-bit and ICE RGBW only with a compatible controller. Keep WLED timeout enabled, brightness override disabled and choose a conservative update rate before trialling 125 Hz. Compare Standard and Enhanced on identical frames. Confirm channel order, white emitter, LED count and limits before physical use. No WLED or webOS update is required for the existing fork bundle.
6. The app keeps a separate Sony profile bank and SQLite database in private storage under `files/sony-x90k`. This starts from factory settings. No measured Sony correction, personal LG profile, IP, LUT or credentials ship. Retain the C1's existing profile bank on the C1. Use General → Export before changing configuration. In General choose a saved JSON file and Import to restore it. Keep separate backups of custom LUTs and ICE profiles. A browser export alone need not include them. The TV links to this workflow. Full import, export and controller discovery live in the browser.
7. To roll back, stop sharing, switch **Automatic startup** off and allow the controller to shut down. Restore the last known settings or reinstall a signed previous compatible build and restore its data. For a compatible debug downgrade, Android may accept `adb -s SERIAL install -r -d PREVIOUS.apk`. Keep the private backup until you verify the settings. For this debuggable build, while stopped, a private profile backup can be made with `adb -s SERIAL exec-out run-as info.dustinreed.ambilight tar cf - files shared_prefs > sony-private.tar`. Treat it as a secret. Check that the archive is readable before removal. Only restore your own compatible backup into the same package while stopped. Use `adb -s SERIAL uninstall info.dustinreed.ambilight` to remove the engine or append `.probe` to the package name for the probe. Uninstall deletes local data. Disconnect ADB and disable debugging when done.

## Automatic startup and standby

* On a configured installation, Android boot and app replacement can start the native controller and authenticated web server in the background. Android can delay startup. After a deliberate Force stop, open the app once. Automatic startup does not request screen sharing at boot or wake.
* During a normal approved session, screen off detaches the capture surface and clears this input. If Android preserves the session, an unlocked wake reattaches the original display automatically. From dev14 the controller also checks for unlock after the last screen event. An explicit screen-off cancels those checks. Paired player output still needs a new HDMI 2 confirmation. Stop sharing, ending the grant, a reboot or process loss requires fresh Android consent. Sweeps, offline probes, manual mode and the Sony HDMI diagnostic end on screen off. Avoid sharing private screens.
* In dev16, an approved paired HDMI 2 player using the RGBA reader can request a fresh view of a motionless menu. It waits for 900 ms of silence after a submitted non-dark frame. Check the menu refresh count in capture diagnostics. A request alone cannot keep lights on. The TV must still confirm the input and Android must supply new buffers. The physical pair resumed in one standby test and one dashboard return. See [the limits of these checks](RESULTS.md#dev16-standby-and-dashboard-return-on-the-xr-75x90k).
* With no usable picture, projection does not take over WLED. Incoming frames can resume within the same session. A static scene can also stop producing buffers. WLED may return to its previous effect after timeout. Keep startup and background effects disabled if this is the desired idle behavior.
* To run manually, stop sharing and turn **Automatic startup** off. This shuts down the controller and web UI. A manual session starts them again until you stop sharing. Turn the option back on to keep web access available.
* From dev15 the Sony retries an incomplete input response. The player will release the lights if no new confirmation arrives. An explicit denial still needs attention on the TV. Use this candidate only after backing up the working installation. Updating the player ends its current sharing session.
* Screen sharing on the XR-75X90K did **not** deliver the HDMI movie. Screen sharing directly on the onn delivered video in a separate test. Sharing a menu overlay is insufficient for scene lighting. See [the test report](RESULTS.md) for each source.

## Build on Linux x86-64

Use JDK 17, Gradle 8.12.1, Android Gradle Plugin 8.9.2, Android SDK 36 with Build Tools 35.0.0, NDK 27.2.12479018, CMake, Ninja, Git, a host C++ compiler and Python. Install the SDK and NDK using Android SDK Manager with the applicable licenses accepted. The minimum Android API is 28. Example for a recursive checkout of this branch or the supplied source archive with populated third-party directories, from the repository root:

```sh
# Git checkout only
git submodule update --init --recursive
# In a fresh Python environment
python3 -m pip install aqtinstall==3.3.0
aqt install-qt linux desktop 6.8.3 linux_gcc_64 -O "$HOME/Qt" --archives qtbase icu
aqt install-qt linux android 6.8.3 android_armv7 -O "$HOME/Qt" --archives qtbase
aqt install-qt linux android 6.8.3 android_arm64_v8a -O "$HOME/Qt" --archives qtbase
export QT_ROOT="$HOME/Qt/6.8.3"
export ANDROID_HOME="$HOME/Android/Sdk"
export ANDROID_NDK_ROOT="$ANDROID_HOME/ndk/27.2.12479018"
cd android
./build-native.sh
gradle testProbeDebugUnitTest testEngineDebugUnitTest assembleProbeDebug assembleEngineDebug
find build/outputs/apk -name '*.apk'
```

For the offline APK alone run `./build-probe.sh && gradle assembleProbeDebug`. For the emulator also install `android_x86_64` and set `ABIS="armeabi-v7a arm64-v8a x86_64"` before building. The Android part of the build stages libraries under android/build. Run the native script again after C++ edits. A Gradle clean removes the staged binaries. The scripts pin libjpeg-turbo 3.1.1 and build the host schema compiler from the fork's submodule. Keep native ABI builds sequential when generating shared FlatBuffers headers. The debug certificate is generated locally. See the [distribution notes](DISTRIBUTION.md) for component sources, signing and how to build with replacement libraries.

## Tests

Run in android/ with a C++17 host compiler. Optional replay inputs are the two raw RGB traces produced by the [R11 fixture](../tests/wled-packets/README.md).

```sh
g++ -std=c++17 -O2 -no-pie -fsanitize=address,undefined tests/rgba.cpp -o /tmp/test-rgba
/tmp/test-rgba
/tmp/test-rgba /tmp/edge/SDR.rgb /tmp/edge/HDR10.rgb
mkdir -p /tmp/hyperhdr-zone-test
javac -d /tmp/hyperhdr-zone-test src/main/java/info/dustinreed/ambilight/ZoneGrid.java tests/ZoneReplay.java
java -cp /tmp/hyperhdr-zone-test info.dustinreed.ambilight.ZoneReplay /tmp/edge/SDR.rgb /tmp/edge/HDR10.rgb
gradle testProbeDebugUnitTest testEngineDebugUnitTest
```

See [measurements and limitations](RESULTS.md) and [implementation notes](ARCHITECTURE.md).

## HDMI 2 on an XR-75X90K

This is a development build. On the tested XR-75X90K, the TV recognized the connected player but rejected the HDMI video request with [Sony error 15](https://pro-bravia.sony.net/remote-display-control/rest-api/reference/). For an onn player on HDMI 2, the working capture path runs HyperHDR TV **on the player**. Other HDMI devices and protected video remain unverified.

### Run on the player

1. Install the same engine APK on the player. Before enabling its output, stop sharing on the TV. Back up the player’s own configuration. Configure only the intended controller, zones and color settings. Never copy a TV’s whole database, credentials or identity to a player.
2. Use **Start Android sharing** and approve the player’s Android prompt once. Open the normal playback app. HyperHDR stays on the player, without a development computer. While sharing remains valid, future eligible screens feed it automatically. [Android requires consent for new capture sessions](https://developer.android.com/media/grow/media-projection). The player can continue to send while the TV is on another input unless the optional pairing below is active.
3. Open the **player’s** address on the trusted LAN, for example `http://PLAYER-IP:8090/?preview=1`. Each device has its own web login. The lightbulb toggles **Show LEDs**. Choose **Mapped input** to check the geometry, **ICE output** for the computed RGBW result or **White only** to inspect white. A changing video alone does not establish correct LED coverage. Verify the controller’s own live output and look at the physical lights separately.
4. Use the random sign-in code or a strong replacement. HyperHDR’s well-known default password permits automatic sign-in on the LAN. Anyone with access can see shared screens and control the device. A server can stay online while its image feed is idle. Keep it on a trusted, isolated network. Stop sharing before entering private information.
5. When updating from earlier development builds, first export the current settings. Replacing an APK ends its active sharing session. Reopen HyperHDR and approve on the player. A development build before dev9 could save a new layout before the first frame and continue sampling only the old zones. Reloading the saved profile on startup uses the correct layout. Dev9 retains pre-capture edits as well.

### Bottom strip geometry and dual white

Count addressable groups. For a 12 V strip with three LEDs per address, 36 addresses drive 108 emitters. If the strip has 60 LEDs per meter, group pitch is 50 mm. A different density or an offset mounting changes the result. This example assumes a centered strip running left to right below a 1,675 mm TV. Address 58 is the first lower group when the preceding output has 58 addresses. Use the actual measured width and pitch if available.

Run in the Android directory. The input is an exported HyperHDR configuration or its LED array. The output is **only the LED array**. Keep the original export for rollback. Review the output before using it in the custom LED layout editor. The classic rectangular generator cannot represent the two extra lamps.

```sh
python3 -B tests/test_bottom_strip.py
python3 -B tools/bottom_strip.py saved.json --start 58 --groups 36 --width-mm 1675 --pitch-mm 50 > bottom.json
python3 -B tests/zone-coverage.py --port 18094 --seconds 10 --groups 58 36 25 27
```

A positive `--offset-mm` moves the center right. Each sample covers the visible portion of its group. A fully outlying group repeats the nearest visible area. For the example this gives 34 unique samples. The coverage check uses an existing local forward to the web server. It reports zero-based addresses. Use moving material along all edges and allow the sharing session to continue while testing.

**White only** represents the single white value submitted by ICE. [WLED white handling](https://kno.wled.ge/features/cct/) controls the two physical white channels. With RGB-derived CCT off, the main segment temperature applies to full-strip realtime output on the tested fork. Enabling it can change ordinary effects too. It estimates temperature using the RGB channels remaining after ICE processing. Verify the result on the strip before treating it as calibrated. Neither the standard WLED Peek feed nor an ICE preview identifies a failed or reversed physical white channel.

### Optional Sony controls

On a Sony with IP control, **Sony HDMI 2 → Set up** is separate from Android sharing and the HyperHDR login. Use the TV’s existing private key. Where offered, **Normal and Pre-Shared Key** retains normal control. Do not replace another integration’s key. Only the automatic mode stores a credential, using Android Keystore and a file excluded from backups. **Manage → Stop and forget** removes it from HyperHDR. The system IP control setting is separate. Restore its prior authentication mode on the TV if no longer needed, accounting for any other authorized apps.

In unpaired mode, the TV checks the active route, requests only HDMI 2 video on localhost and confirms the route before using a picture. HTTP denial or an unsupported operation stops the session. Sony error 15 means this request is unsupported. A password reset is inappropriate. A security refusal blocks new snapshots until a definite input change. Do not attempt to defeat it. Use **Retry** only for a legitimate new test. A one-shot **Sony HDMI test** is independent of stored-key mode and only reports counts. Neither changing backends nor choosing a different decoder grants access to protected surfaces.

### Paired HDMI 2 switching

This feature uses the same APK on each device. Only a short confirmation of HDMI 2 selection passes between the controllers. No picture or Sony key is forwarded. The player needs its own active screen-sharing session. The TV needs the saved Sony authorization, but can report the input without sharing the TV screen. The XR-75X90K and an onn 4K Pro completed a [physical switch test](RESULTS.md#physical-paired-switching--dev11) between the Sony dashboard and HDMI 2 during one sharing session. This leaves the TV and player responsible for the route and pixels respectively. A computer is unnecessary after setup. Other inputs, cold boot and physical sleep recovery need separate tests.

1. Keep both devices on the same trusted LAN with stable private IPv4 addresses. Back up both profiles. Stop Android sharing on both. Leave **Automatic startup** on. Install matching builds with the same signing identity as each existing app. Verify the TV’s Sony authorization. Confirm the player’s independent WLED assignment and geometry.
2. For two already configured, awake development installs, authorize ADB and run the following command from the Android directory. Use the serial numbers shown by `adb devices` and the correct local IPv4 addresses. Both idle controllers must be running. The explicit `--background` option prepares the two public certificates, installs the link and verifies the selected route while the current apps stay on screen. It cannot approve sharing. If setup reports an existing link, inspect **HDMI 2 pairing** on both dashboards. If verification times out, keep both outputs idle and check the addresses and connectivity. For dashboard setup instead, choose **HDMI 2 pairing → Prepare** on both, then omit `--background`. That version opens both dashboards.

```sh
python3 tests/pair-hdmi.py --background --sony TV_SERIAL TV_IPV4 --player PLAYER_SERIAL PLAYER_IPV4
```

3. On HDMI 2 approve Android sharing on the player. Verify its preview and WLED status. Switch away, check the player pauses, then return and check that the existing session resumes. Allow for Sony input polling and WLED timeout. A static menu or a paused player may stop producing new frames. Returning to HDMI 2 can leave the video itself paused. Use Play to resume it. HyperHDR does not control media playback. Verify another source does not receive simultaneous control. Test TV and player sleep separately. If Android ends sharing, request a fresh session.
4. If Android ends sharing, open **HyperHDR TV on the player** from the TV launcher and approve the Android prompt. If the dashboard is already open, select **Start Android sharing**. The automatic controller does not restart a revoked projection. In dev13 the player reports **Sharing is off** until a user starts the next session. The TV can see that a player is no longer requesting output, but cannot distinguish sleep, loss of network and a stopped projection by itself.
5. For rollback, stop sharing on both, choose **HDMI 2 pairing → Remove link** on both, then use the desired independent controller. Remove and prepare again after any address, identity or installation change. To turn off Sony access, also use **Stop and forget**. Reverting to dev8 requires unlinking first as that version lacks the input restriction.

## Recovery and local media

Stop sharing and turn **Automatic startup** off first. **Save local backup** copies this TV’s entire HyperHDR profile while idle. **Roll back profile** exchanges it with the saved copy, including the database password and controller assignment. A second swap reverses the first. These copies share app storage and disappear together on uninstall. Separately export the web configuration and retain a private archive before installing a new build. If needed, on the same stopped, debuggable package, restore a verified compatible archive after first backing up the current data. Restoring can reactivate old controller addresses. Keep the controller disconnected until the assignments are checked.

For the playback experiment, choose **Play local MP4** once to create the app’s external Movies folder. Place an unprotected MP4 there, then choose it in the menu. The remote’s center button pauses or resumes, and Back closes playback. This experiment uses a texture that can alter HDR appearance or playback cadence. Use SDR for initial tests. No media files ship in the archive.

```sh
adb -s SERIAL push Afterglow-SDR.mp4 /sdcard/Android/data/info.dustinreed.ambilight/files/Movies/
```

## Reproducing the measurements

The [device report](RESULTS.md) describes the development sessions. The [raw counter excerpts](tests/sony-counters.txt) omit images, credentials and network addresses. The accepted application package identifiers are info.dustinreed.ambilight and info.dustinreed.ambilight.probe. Use only your own test hardware.

**Startup and wake regression.** Use an isolated Android emulator with the engine installed, automatic startup enabled, an existing initial login, a single factory file LED, screen sharing off and no screen lock. The test refuses physical targets. Install `websocket-client` and use the x86-64 NDK compiler for this example. Run the receiver in one terminal and the Python script in a second within 90 seconds. The script requests the web password, temporarily sets up a loopback controller, opens the launcher and waits for your Android approval on the emulator. It checks idle, active, sleep and wake across one web connection, then restores the file output and checks equality. Stop sharing afterwards. Keep an emulator snapshot in case of interruption. A pause lowers the aggregate rate in this test.

```sh
"$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/x86_64-linux-android28-clang++" \
  -std=c++17 -O2 -static-libstdc++ tests/receiver.cpp -o /tmp/r12-automation
adb -s emulator-5582 push /tmp/r12-automation /data/local/tmp/r12-automation
adb -s emulator-5582 shell chmod 700 /data/local/tmp/r12-automation
adb -s emulator-5582 shell /data/local/tmp/r12-automation
# Second terminal
python3 tests/automation.py --serial emulator-5582
```

**WLED restoration test.** The host replay uses the trusted personal WLED source tree at `cde42e08`, a C++20 compiler with undefined-behavior checks, pkg-config and the Qt 5 or Qt 6 Core development package. It reads the checkout without building or flashing firmware. From the Android directory run the following command with the path to that checkout.

```sh
python3 -B tests/wled_shutdown.py ../../wled
```

To test the network path on the isolated emulator, repeat the startup and wake regression above with `--restore` appended to both the receiver and Python commands. Capture the receiver output in a text file. This variant uses 146 addresses and a simulated saved off state. The optional `--player` on automation.py selects the unpaired player fixture built by sony-simulator-build.py. Run only one controller at a time. After the receiver exits successfully, check the requests using `python3 -B tests/wled_shutdown.py ../../wled --receiver-log receiver.txt`. [One passing receiver log](tests/emulator-shutdown-dev18.txt) is included. These tests never require a real strip.

**Preview regression.** Start the controller without screen sharing. With Node.js, playwright-core and CHROMIUM set to the browser executable, run the following in Bash. The test uses only the forwarded local endpoint and checks sign-in, preview opening, status and layout in desktop and phone viewports. Remove the forward afterwards.

```sh
adb -s SERIAL forward tcp:18094 tcp:8090
read -rs -p "Test instance password " password
printf '%s' "$password" | node tests/live-preview.cjs
unset password
adb -s SERIAL forward --remove tcp:18094
```

**Check a normal standby cycle.** With both development devices awake on an already authorized ADB connection and the player sending moving video, save a private snapshot. Use the two network ADB serials (IPv4 address and port) and the WLED IPv4 address. The tool targets the XR-75X90K and onn 4K Pro tested here. It checks the web service on port 8090, prompts for the passwords and reads a three-second output sample. It sends no ADB input, power or playback commands.

```sh
python3 -B tests/standby_check.py --tv TV_SERIAL --player PLAYER_SERIAL --wled WLED_IPV4 --save before.json
# After an ordinary sleep and wake, reconnect ADB and run the comparison.
python3 -B tests/standby_check.py --tv TV_SERIAL --player PLAYER_SERIAL --wled WLED_IPV4 --compare before.json
```

Disconnect ADB between snapshots. Keep the local baseline private and out of version control. It includes hashes of boot and session identifiers, power times and counters. A sleep and wake must be newer than the baseline on the same boot. Read the results for each device independently. The comparison checks the projection owner, capture service and virtual display, then checks for advancing processed, sent and received counts from the paired player. A paused movie may need playback to resume for this last check. Two snapshots cannot show what happened in between. Record any manual action or new grant separately. A reboot, fresh projection, or an active stream alone cannot establish uninterrupted automatic resume.

**Watch for a brief loss of output on HDMI 2.** The following read-only test works with the existing paired session. The first command replays a previous run. The second collects a new trace while leaving the current content alone. Use private IPv4 addresses and keep the trace local.

```sh
python3 -B tests/paired_hold.py tests/paired-idle-dev11.csv
python3 -B tests/paired_hold.py local-hold.csv --live TV_IPV4 PLAYER_IPV4 --seconds 40
```

It polls the player about four times per second and the TV every fourth sample. An interruption begins when the player stops reporting active capture at priority 150. A stale flag means Android stopped delivering new buffers for over 1.5 seconds. A null recovery time means the trace ended first. Transitions and their durations are limited by polling granularity. Inspect the maximum polling gap, sender errors and transmission count too. This test cannot establish a new picture, WLED receipt or physical light. Use it separately from the receiver timing test.

**Paired output timing.** Use the two configured controllers on the same trusted LAN, both on port 8090. This test needs the fork's WLED `/json/ddp?bins` statistics, an uninterrupted changing picture from the approved HDMI 2 player and Python with websocket-client. Check the IPs first. The script prompts for both passwords, records numeric state and timing without video, and refuses to overwrite the output. No ADB or computer is needed for normal operation. Stop other diagnostic polling during the measurement.

```sh
python3 -B tests/paired_cadence.py sample.jsonl --live TV_IPV4 PLAYER_IPV4 WLED_IPV4 --seconds 120
python3 -B tests/paired_cadence.py sample.jsonl
python3 -B -m unittest discover -s tests -p 'test_*.py'
```

The second command replays the analysis offline. The test rejects mixed input states, TV sends, resets and inconsistent histograms. It checks the WLED sender at both ends, but cannot detect every interruption between samples. The WLED callback, accepted packets, pushes and frames reaching the bus handoff are different counters. Compare rates over a long interval. The devices are polled in sequence and cached snapshots can skew short intervals. Timing percentiles are upper limits of histogram buckets. The final open bucket has no upper limit. None of these counters measures light output or end-to-end latency.

**Separate busy output from idle time.** With one RGBW64 sender, verify the actual number of logical LED addresses in HyperHDR. Run this example from the Android directory.

```sh
python3 -B tests/ddp_delivery.py tests/paired-delivery-dev11.jsonl --leds 146
```

The WLED driver sends one DDP datagram per frame for up to 180 RGBW64 addresses. This comparison needs that format and separate player timestamps. The default minimum of 113 submissions/s selects sustained output near the 125 FPS target. Use `--minimum` to change the cutoff. At least three consecutive polling intervals must qualify. The calculation includes all receiver callbacks but counts only the player submissions strictly inside the receiver measurement, using polling times and reported cache ages. It allows for missing callback timing entries. An unmatched count shows a discrepancy during that window. Packets can still be in transit. A zero result cannot exclude lost packets. The tool does not attribute a gap to any device, change the output rate or infer physical LED refresh.

**Probe sweep.** Choose the Pattern label, 60 fps and ImageReader, then **Run five sizes**. Approve and immediately start **Test moving pattern**. Exit the pattern after about 75 seconds and open **Last sweep**. The first window includes switching. For steady-state measurements, use a fixed single size, leave menus closed, and subtract counters across a stable interval. A duplicate is a repeat of the previous sampled RGB frame. Acquire-latest can discard older frames. A changed pixel is insufficient evidence of movie motion. To collect only application metrics use the following.

```sh
adb -s SERIAL logcat -s AmbilightTV:I
adb -s SERIAL shell dumpsys media_projection
adb -s SERIAL shell dumpsys meminfo info.dustinreed.ambilight:runtime
```

**RGBW64 loopback.** Only use a disposable installation with factory file output, one LED and no other clients. Make a separate backup first. The benchmark changes device, smoothing and LED settings for approximately 22 seconds. The Python helper restores the previous configuration in a finally block and checks equality. A hard kill, lost connection or daemon failure can prevent restoration. Verify settings before normal use and use rollback if necessary. No physical WLED controller is needed.

Start regular sharing, select fixed 640×360 and display the moving pattern. For the Sony use the following commands from android/ with Python 3, the Android SDK tools on PATH, and a Linux NDK. For another host ABI change the NDK compiler. Use the web port displayed on the TV if it differs from 8090. Keep the local password ready before launching the receiver. The receiver waits up to 90 seconds for the first packet and runs for 20 seconds from that packet. Only one sender should be active.

```sh
python3 -m pip install websocket-client
"$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi28-clang++" \
  -std=c++17 -O2 -static-libstdc++ tests/receiver.cpp -o /tmp/r12-receiver
adb -s SERIAL forward tcp:18094 tcp:8090
adb -s SERIAL push /tmp/r12-receiver /data/local/tmp/r12-receiver
adb -s SERIAL shell chmod 700 /data/local/tmp/r12-receiver
adb -s SERIAL shell /data/local/tmp/r12-receiver &
receiver=$!
python3 tests/benchmark.py --loopback
wait "$receiver"
adb -s SERIAL shell rm /data/local/tmp/r12-receiver
adb -s SERIAL forward --remove tcp:18094
```

The emulator or TV fixture supplies minimal WLED responses on loopback port 18080 and verifies 1,330-byte packets on UDP 4048. The temporary layout uses 165 narrow zones, the first 100 in the upper quarter and the remaining 65 in the bottom 8%. It exercises the exponential interpolator at 125 Hz and 16-bit ICE RGBW DDP. The receiver prints actual packet intervals, invalid packets, sequence gaps, changed payloads and white-channel activity. Preview and transmission counts can be checked independently.

**Texture comparison.** In a local test directory with the original Afterglow files, create video-only excerpts. Reference files are BGR24 byte arrays. The decoded HDR file is unsuitable for judging calibrated HDR color. Open the appropriate clip in the probe during engine sharing to repeat the original two-app experiment. For that case use the probe’s own Movies folder with package suffix .probe. The optional Python helper holds downscaled samples in memory. Use it only while the test clip is visible.

```sh
for mode in SDR HDR10; do
  ffmpeg -ss 119 -i "Afterglow-4K60-$mode.mp4" -t 42 -map 0:v:0 -c:v copy -movflags +faststart "Afterglow-$mode.mp4"
  ffmpeg -i "Afterglow-$mode.mp4" -vf 'fps=10,scale=32:18:flags=area' -pix_fmt bgr24 -f rawvideo "$mode.bgr"
done
python3 -m pip install websocket-client numpy opencv-python-headless
adb -s SERIAL forward tcp:18094 tcp:8090
# From android/, supply the reference for the clip currently playing
python3 tests/benchmark.py --compare /path/to/SDR.bgr
adb -s SERIAL forward --remove tcp:18094
```

For physical validation, record the exact source, playback timestamp, profile, LED layout, controller build, update frequency and display mode. Compare identical patterns using the same strip, power limits and camera exposure in separate trials. Measure LED latency with a high-speed recording of a synchronized screen flash and strip, and use an instrument to measure RGB and white output. Check near-black steps, warm colors, gradients, subtitles, 4:3 and HDR peaks. Repeat with preview off and on. Test normal playback, network interruption, screen off and wake separately. Record PSS, temperature, decoder drops and output gaps over a long run. None of these physical checks should be inferred from the loopback result.

### HDMI regression on a disposable emulator

Use an x86-64 emulator with no real LED assignments. Stage the x86-64 libraries first. The simulator builder uses temporary copies and separate application IDs. Only those copies permit the loopback peer or local test fixture. Install Pillow and websocket-client. Start the simulator with a text mode file containing `other` and leave it running.

```sh
python3 tests/sony-simulator-build.py /tmp/tv-test.apk
python3 tests/sony-simulator-build.py /tmp/player-test.apk --player
adb -s emulator-5554 install -r /tmp/tv-test.apk
adb -s emulator-5554 install -r /tmp/player-test.apk
adb -s emulator-5554 reverse tcp:18572 tcp:18572
printf 'other' > /tmp/hdmi-mode
python3 tests/sony-simulator.py /tmp/hdmi-mode
```

Open the simulator TV and use **Sony HDMI 2 → Set up** with the dummy value from tests/sony-simulator.py. Keep the factory file output. For the synthetic video test, close any projection, start the x86-64 receiver described above, then run the following in another terminal.

```sh
python3 tests/sony-verify.py --serial emulator-5554 --mode /tmp/hdmi-mode
```

This test ends with simulated Sony error 15 and restores the file output. Start each dashboard once and close both projections. Run the first two commands below while both controllers are idle, then approve Android sharing on the player fixture. Run the still test first. It now checks sustained menu delivery, loss and restoration of route confirmation and a sleep and wake cycle on the emulator. Add `--hold 30` to increase each of the first two check windows to 30 seconds. Select **Test moving pattern** on the player fixture for the final test. It switches inputs, simulates an outage, exercises delayed replies and sleep, and stops and restarts only the simulated TV process. The emulator must support `ss -ltnpe` with listener UIDs.

```sh
python3 tests/pair-hdmi.py --background --emulator emulator-5554
python3 tests/route-verify.py --serial emulator-5554 --mode /tmp/hdmi-mode --idle
python3 tests/route-verify.py --serial emulator-5554 --mode /tmp/hdmi-mode --still
python3 tests/route-verify.py --serial emulator-5554 --mode /tmp/hdmi-mode
```

To test late paired replies, add `--late-reply` to the disposable player build command and run the `--still` check above with `--hold 10`. Every seventh positive route reply is held for 480 ms before the player handles it. The simulated Sony keeps its normal timing. Use the emulator only. Keep both fixture outputs set to files. A production APK contains no delay injection.

To reproduce delayed unlock, build **both disposable APKs** with the additional `--late-unlock` option. Install them on the test emulator and use the same pairing procedure for fresh installs. With a moving picture and approved projection, run the final `route-verify.py` command with `--late-unlock`. The disposable builds report locked for an extra 2.5 seconds after each screen broadcast. The test checks both priorities, returns to sleep before the first retry sequence finishes and also tests wake with another input selected. These extra restrictions exist only in the temporary test builds.

For the cold-start test, reboot only the disposable emulator with `adb -s emulator-5554 reboot` while the fixture is sharing. When the emulator has fully booted, restore the reverse forward for port 18572 and wait for both runtime processes. Confirm that `adb -s emulator-5554 shell dumpsys media_projection` reports no projection. Repeat the `--idle` check without opening a dashboard. Then give the player a new grant and repeat the `--still` check. For browser coverage, forward the controller under test to port 18094 and pass the expected status substring (for example `'Sharing is off'`) to tests/live-preview.cjs.

Check the fixture log for zero additional picture requests during paired operation. Remove the two disposable packages and the reverse forward afterwards. Switch the real devices only after backing up and when the owner is available for Android prompts.

### Reproduce the player-side SDR fixture

Use the 42-second SDR excerpt described above. These commands create a silent audio track and a separate 4K HEVC version. They leave the original video unchanged. The HEVC transcode is a playback fixture and is unsuitable as a bit-exact color reference.

```sh
ffmpeg -i Afterglow-SDR.mp4 -f lavfi -i anullsrc=r=48000:cl=stereo -t 30 \
  -map 0:v:0 -map 1:a:0 -c:v copy -c:a aac -b:a 64k -movflags +faststart \
  -map_metadata -1 -map_chapters -1 Afterglow-4K.mp4
ffmpeg -i Afterglow-4K.mp4 -map 0:v:0 -map 0:a:0 -c:v libx265 -preset ultrafast \
  -pix_fmt yuv420p -color_primaries bt709 -color_trc bt709 -colorspace bt709 \
  -crf 17 -tag:v hvc1 -c:a copy -movflags +faststart Afterglow-SDR-HEVC.mp4
```

Keep the fixture in the selected app’s Movies folder. For decoder diagnostics use the video MIME type and frame counters from `adb -s SERIAL shell dumpsys media.player`. Do not collect program titles, file paths or pictures of private content. Confirm actual video decoding before interpreting capture statistics.

### Check for missing LED zones while the app is running

To check the output after a configuration change, play moving content with bright changes at all four edges. With an authorized ADB forward, use the helper below. It reads only configuration and LED colors through the local forward and prints activity counts. No images or credentials are written. Adjust the group lengths to match the four physical runs, or omit the groups for a total.

```sh
adb -s PLAYER_SERIAL forward tcp:18094 tcp:8090
python3 tests/zone-coverage.py --groups 58 36 25 27
adb -s PLAYER_SERIAL forward --remove tcp:18094
```

The two five-second samples are sequential. The helper counts an address if any channel spans more than three code values. Stable colors, subtitles, black bars and quiet scenes can lower the count. Check physical emitters separately. Press the lightbulb in Live Preview if the overlay is hidden.

## Reproduce the floor-lamp candidate offline

From the Android directory, supply the original living-room LED array from the kit. Keep the source file separate.

```sh
python3 -B tools/floor_layout.py Ambilight-R12-Android-dev26-original-leds.json --right-below 12 --left-below 13 > proposed.json
```

This helper is specific to the four strips with 58, 36, 25 and 27 groups. It leaves the TV sides and top intact. Bottom-strip groups are left to right, roughly spanning the TV width. Both lamps start at the floor. Specify the number of whole groups below screen level for each lamp. The proposed array is separate from the original. The helper performs no network requests or installation. See the [field report](RESULTS.md#living-room-bottom-strip-and-temporary-suspension) before using any physical output.

To reproduce the **onn only** adjustment from the saved floor layout, run the following command. This optional step also trims three TV zones and the right lamp tip. It assumes the observed sharing icon position, full-frame capture at 640 × 360 and the default lamp counts. Check the sampling overlay again after any change to cropping, resolution or system UI. The Android indicator stays visible.

```sh
python3 -B tools/floor_layout.py tests/ws2805-layout.json --onn-badge > onn-leds.json
```

## Replay HDMI 2 and controller evidence

Run these commands from the Android directory. These commands use local files only.

```sh
python3 -B tests/paired_transition.py standby
python3 -B tests/paired_transition.py return
python3 -B tests/paired_cadence.py tests/paired-playback-dev16.jsonl
python3 -B tests/controller_current.py tests/paired-current-dev16.csv
python3 -B -m unittest discover -s tests -p 'test_*.py'
```

For an already operating, stable RGBW64 installation, use `python3 -B tests/controller_current.py sample.csv --record WLED_IP PLAYER_IP --seconds 60`. This samples limiter estimates roughly every three seconds. It stops on inactive or unexpected output and preserves completed rows. The CSV contains no credentials, addresses or pictures. A sample below budget cannot exclude brief peaks, electrical problems or flashing. Never use the estimates as a power meter or a safety check.

The living-room bottom strip flashed even after an output pause was requested. The recorded timing trial did not prevent recurrence. Do not use the hardware trial as a setup recommendation. No WLED timing settings are installed by the Android APK.
