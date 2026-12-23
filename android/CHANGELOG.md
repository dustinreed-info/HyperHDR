# R13 Android TV development notes

## 18.0-dev43

* Includes the latest changes from the original HyperHDR project.
* A phone or browser that sleeps with the live preview open no longer makes the app store more and more unsent colors.
* A new color table saved under the same name is loaded without a restart.
* Closed connections from film players are released at once.
* Changing the smoothing settings while the lights are running is safe.

## 18.0-dev42

* A film that is already playing gets its lights back after this app restarts or is updated.

## 18.0-dev40

* The lights stay on during a film when the TV answers late. On a crowded Wi-Fi the confirmation of the HDMI input could miss its deadline, and the lights fell back to white or went dark. While a player sends film colors, up to 10 seconds of silence are now accepted. Another selected input still turns the lights off at once.

## 18.0-dev39

* Screen sharing pauses by itself while a player on this device sends its own film colors, and continues afterwards. Reading the screen next to a 4K HDR film could freeze the picture.
* Sharing can start by itself after a restart or an update. This needs two permissions that only the owner can give over ADB: PROJECT_MEDIA and SYSTEM_ALERT_WINDOW. Without them nothing changes.

## 18.0-dev37

* Play local MP4 can keep Dolby Vision or HDR. Put a small SDR copy next to the clip, named like it with .lights.mp4 at the end. The lights follow the copy and screen sharing is not needed. This covers local clips only, not other apps.

## 18.0-dev36

* New option to match mixed colors to the white LEDs. Gray no longer turns blue as it gets darker. It is off until the white LED color is set.
* A slow instance skips old pictures instead of storing them. Before, several open previews could fill the memory and block the web page.
* The web page opens on the lights you used last, or on the first with its LED output on.

## 18.0-dev35
* The Twinkly tree recovers faster when another client, such as a home automation poll, takes over its login. The first takeover can pause the picture for up to 3 seconds, later ones for about a second. Before, a second takeover within 8 seconds paused the picture.
* Tree colors are deeper at the same brightness.

## 18.0-dev34

* The Twinkly tree recovers by itself after a Wi-Fi drop, a power cycle or an unfinished handoff. Another sender is never taken over. Loopback tests cover each case.
* JSON client sockets are freed on disconnect (upstream #1607).

## 13.0-dev27 shared preview

* Merged the webOS R13 engine into the dev26 Android branch. The new Smooth option buffers the viewer only. A still image can resume after a long interruption with a repeat message.
* Retained the Android sharing status, edge and zone indicators, tree display and paired routing. No migration or new permission. See [dev26 hardware results](RESULTS.md) for the scope of prior testing.

## 12.0-dev26 living-room trial

* Updated the paired onn after backup and verified the APK, unchanged route and layout. The Sony stays on dev16. Verified WLED handoff with a controlled output pause. The separate room settings use Enhanced ICE with RGB reserve 0.5 and Steady first step in Base. Added a [matched WS2805 replay](tests/ws2805-dev26.md). No production binary changes after installation.

* Added optional stream-only WLED output. A finite DDP timeout releases control on picture loss or disconnection without restoring a stale snapshot or changing brightness. Existing profiles keep the previous behavior until enabled.
* Extended the paired player's sharing indicator detector to uniform gray backgrounds near code 16. Auto can try EGL on the same approved projection and return to ImageReader if the picture is still unavailable. Added a read-only YouTube playback check.
* Added timed WLED host tests, an Android loopback test for state writes and checks against both Afterglow traces. See [results](RESULTS.md#dev26-wled-handoff-and-youtube). No physical YouTube or Netflix picture sync claim.

## 12.0-dev25 lab candidate

* Added optional DreamScreen subscription and direct DRGB input on the player with a separate network sender. Existing profiles default to Off. The controller can operate without a MediaProjection session when it has a color source.
* Added input validation, a 750 ms freshness limit, automatic route and display gating, return to existing sharing, dashboard counts and an estimate label in Live Preview.
* Included an independent ESP32-S3 light stream adapter project. It reads compatible GRB light commands and sends DRGB to the player. No HDMI video processing takes place on that board.
* Exercised the Android player and paired Sony simulator, WLED RGBW64 loopback and a simulated 540-pixel tree. [Test details](RESULTS.md#dev25-external-lighting-receiver) separate generated samples from physical results. No dev25 deployment, hardware qualification, Netflix confirmation or publication.

## 12.0-dev24 development build

* Added a local player interface for Android 14. Auto can accept RGB grids over Binder from a player with the same signing certificate. The built-in local player now supplies grids from its own unprotected MP4 surface.
* Verified the interface on Android 14 in an emulator and on the living-room onn. Afterglow supplied grids. Netflix continued to use a secure Dolby Vision video decoder and supplied no compatible colors. The sharing badge alone no longer keeps outputs active.
* Installed on the paired onn after an application backup. The Sony remains on dev16. No firmware changes, system API backport, Netflix compatibility claim or public release.

## 12.0-dev23 lab candidate

* Added the opt-in **Video zones trial** on API 36 and later. It passes changing 32 × 18 RGB video grids through the existing native mapper, WLED and tree pipeline. Screen sharing stays available when the grid disappears. The tested Sony and onn firmware lack this interface.
* Includes the dev22 paired-player fix. A lone sharing indicator in the measured location no longer renews the capture input. The dashboard and Live Preview report the missing picture. Normal pictures can return in the same sharing session.
* Added a read-only player report, timed grid tests, two Afterglow replays and emulator checks for transitions between indicator, grid and picture. See the [test evidence](RESULTS.md#dev23-video-zone-trial).
* Compiled against Android SDK 36 with target 35 and minimum 28. Signed development APKs only. No physical dev23 installation, firmware change, public release or verified Netflix lighting.

## 12.0-dev21 candidate

* Added an option to swap the tree's left and right colors independently of map orientation. Another option switches an owned tree off when the source ends. The default restores the original mode.
* Pause tree transmission during a lost mode check and recheck the controller before continuing. Respect manual effect changes. An authentication failure during shutdown can still prevent restoration.
* Local testing covered transient failures during renewal, standby and wake, both preview modes and the primary RGBW64 stream. The paired onn was upgraded after a private backup. The lower strip has flashed even when addressed black. Its physical fault remains unresolved.

## 12.0-dev20 candidate

* Added a Tree panel in authenticated Live Preview. It distinguishes submitted colors from a local preview profile with both physical outputs inactive. Both use the same native renderer.
* Recheck the controller and refresh an invalid session once after HTTP 401. Check mode before resuming. Stop after repeated rejection, lost ownership or a controller mismatch.
* Verified both native outputs on the emulator. A separate desktop session check used the physical tree without sending any colors.

## 12.0-dev19

* Integrated Twinkly as an optional second output. Added Cinematic, Spatial and Festive, configurable projection, independent frame rate and a brightness cap, dashboard diagnostics and mode restoration checks.
* Separated tree settings from WLED so a tree edit need not restart the primary driver. This build retains the dev18 shutdown changes.
* Installed on the paired onn. The Twinkly controller rejected two sessions and the owner reported renewed flashing. Output was paused.

## 12.0-dev18 candidate

* When restoring a saved off state with DDP timeout enabled, HyperHDR now sends a one-time immediate transition. The normal WLED transition remains in the saved configuration.
* The LED worker now finishes WLED shutdown before it exits on output replacement. Its readiness handler is connected before the thread starts.
* Added a host reproduction with the WLED fork and an Android emulator test for actual power requests and 146-address RGBW64 traffic. The native build includes the connection warning change for WLED's current estimate.
* No installation on physical devices. Live flashing remains unresolved. The previous physical build is dev16. Do not resume this installation based on the lab tests.

## 12.0-dev17 candidate

* A late positive answer to an HDMI 2 status request can no longer cancel an otherwise valid earlier response unless the reported deadline is shorter. Late answers cannot renew permission. The player retries sooner after slow checks.
* Added a repeatable 480 ms delay to the disposable player test build. Normal builds do not include the simulation. The native libraries are identical to dev16.
* No physical deployment or WLED change is included. The controller and strip fault remains unresolved.

## 12.0-dev16

* One real standby cycle and one return from the Sony dashboard restored paired output without new consent. Added offline replay tests and a read-only WLED current logger.
* The lower strip strobed again after a timing trial. The Android outputs were suspended. A subsequent WLED power cycle started its own preset. The cause remains open. Keep the affected lights out of service pending inspection.
* Applied the backed-up, reproducible 36-zone bottom and floor-lamp layout to the two Android profiles. Added a read-only HDMI 2 continuity check.

* Fixed a reproduced loss of LED priority on a stationary emulator menu after reselecting HDMI 2. The paired player can request another RGBA buffer from its authorized display. No previous frame is resent to simulate capture.
* Added a refresh count to the capture report and extended the emulator test to check sustained output, an input service outage and standby on the launcher.
* Added an offline check for delivery gaps during sustained single-packet RGBW64 output. The report separates the player, WLED packet counters and bus handoffs.
* Installed and hash-checked on the XR-75X90K and the living-room onn 4K Pro. Both retained their settings and pairing. A fresh approval on the player restored output. Two 40-second checks recorded no loss of priority, including one during a stationary picture.

## 12.0-dev15

* A truncated Sony input reply or a missing input URI could permanently stop automatic switching. Input detection now waits and retries. A valid HDMI 2 response allows a new session grant.
* Explicit refusals and mismatched response IDs still block output. The change cannot make the Sony supply HDMI video. Capture remains on the approved player.
* Disposable Android 13 apps reproduced the dev14 failure and verified dev15 recovery. Dev11 was still on the physical pair during those tests.

## 12.0-dev14

* Fixed a case where Android had already delivered its last wake broadcast but was still reporting a locked display. Capture and both input controllers now recheck until the display is interactive and unlocked. They cancel retries on screen-off or shutdown. A stopped sharing session still requires approval.
* After a surface starts with an all-dark sample, one immediate follow-up can pass the sample limiter. This covers a rapid second frame on a still menu. Sustained darkness still yields no initial LED output.
* Added a read-only standby comparison for the XR-75X90K and living-room player. It checks device history, session continuity and delivery counters separately.
* Added a delayed-unlock regression using two disposable emulator apps. The delay only exists in the test builds.
* This local candidate retains the dev12 WLED warning change and dev13 sharing diagnostics. The physical pair was still on dev11 at that point.

## 12.0-dev13

* The player distinguishes a missing Android sharing session from a confirmed session waiting for HDMI 2. The Sony distinguishes a temporary input-check failure from a pairing error and a selected input with no recent player request.
* When sharing ends, the player discards its deadline and any response still in flight. A new session needs another request to the TV.
* Opening the existing controller notification uses the same launch intent as the Android TV shortcut. Notification visibility depends on the OS and user settings. No new permission is requested.
* Added a read-only paired timing benchmark and offline regression tests for WLED interval counts.
* Local build for emulator verification. The living-room pair was running dev11.

## 12.0-dev12

* The WLED driver checks the controller's reported current estimate at connection. It warns when the estimate reaches a positive configured current budget. The existing Wi-Fi quality and LED count warnings remain. HyperHDR leaves the controller’s current limit alone.
* This APK is a local rebuild. Physical switching measurements below apply to dev11, which was installed at the time.

## 12.0-dev11

* The XR-75X90K and onn 4K Pro were paired using authorized ADB without opening either dashboard. The player performed its own Android screen sharing. The TV verified the selected input.
* The player detaches its surface while waiting for HDMI 2 and attaches a new surface to the same granted display when selected. A stationary launcher previously left the player waiting indefinitely for a new frame.
* The physical moving-pattern test stopped output during a Sony dashboard visit and restarted it on return to HDMI 2. Wake and process restart were tested only on the emulator. Android can end a session and require approval again.

## 12.0-dev10

* During paired HDMI 2 handoff, the TV accounts for a player grant even if the reply is lost. Local capture waits for that interval to end. The dashboard and Live Preview show when the previous LED source is stopping.
* The offline bottom strip tool estimates coverage from the group pitch, TV width and horizontal offset. It preserves other edges and lamps. No layout change happens on install.
* The zone checker reports the number of distinct sample areas and the range of white values at the start of each strip. WLED splits the single white drive between its emitters.

## 12.0-dev9

* The shared mapper remembers layout edits made while waiting for the first frame. A regression test requires all 165 synthetic zones to be active at both mapping and ICE output.
* Optional pairing lets an authorized Sony controller confirm HDMI 2 for a separate Android player running the same APK. The player handles the picture and LED output locally. This feature was tested on an emulator only.
* The dashboard guards against an immediate second press on the sharing control after approval. The app still honors Android revocation.
* Live Preview distinguishes an unsupported Sony request, waiting for the paired input and paired controller errors. The player has its own address and login.

## 12.0-dev8

* The Sony input parser handles the connected CEC player on HDMI 2. Experimental local Sony capture supports opt-in key storage, bounded decoding, resume checks and refusal reporting. This XR-75X90K returned error 15 for the HDMI picture request.
* HyperHDR on the living-room onn 4K Pro captured the test player and drove the existing WLED device. Reapplying the saved layout during sharing resolved one-zone output on this installation. Use dev9 for the source fix.

## Deployment status

Dev26 is a debug-signed prerelease on the personal fork. The packaged engine uses relative paths for native source diagnostics, so its hash differs from the earlier hardware trial. Read [installation and rollback](README.md), [measurements](RESULTS.md) and [design](ARCHITECTURE.md) before testing. Android sharing needs user approval. HDMI sources other than the tested player, protected video, physical color and latency, and automatic switching after reboot remain open. Do not update an active player unless the owner can grant sharing again.
