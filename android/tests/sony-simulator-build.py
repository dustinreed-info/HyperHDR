"""Build a separate emulator-only APK with a loopback fixture port. No production test switches."""
from pathlib import Path
import tempfile
import shutil
import subprocess
import argparse

def edit(path, old, new):
    source = path.read_text()
    if source.count(old) != 1:
        raise RuntimeError("Test substitution no longer matches " + path.name)
    path.write_text(source.replace(old, new))

def delayed_unlock(path):
    # Simulate an interactive device whose keyguard still reports locked 2.5 s
    # after its final broadcast. This only makes the actual OS check stricter.
    edit(path, "private boolean closed;", "private boolean closed;\n    private long testUnlockAt;")
    edit(path, "state.screen(Intent.", "testUnlockAt=SystemClock.elapsedRealtime()+2500;\n        state.screen(Intent.")
    edit(path, "boolean locked=owner.", "boolean locked=SystemClock.elapsedRealtime()<testUnlockAt || owner.")


def build(output, player=False, late_unlock=False, late_reply=False, indicator=False):
    if indicator and not player:
        raise ValueError("The indicator test requires the disposable player")
    if late_reply and not player:
        raise ValueError("Delayed HDMI replies require the emulator player")
    base = Path(__file__).resolve().parents[1]
    if not (base / "build/native/engine/x86_64/libhyperhdr.so").is_file():
        raise RuntimeError("Stage the native x86_64 engine first")
    with tempfile.TemporaryDirectory() as tmp:
        target = Path(tmp)
        for name in ["build.gradle", "gradle.properties", "settings.gradle"]:
            shutil.copy2(base / name, target / name)
        shutil.copytree(base / "src", target / "src")
        (target / "build").mkdir()
        (target / "build/native").symlink_to(base / "build/native", target_is_directory=True)
        edit(target / "build.gradle", "applicationId 'info.dustinreed.ambilight'",
             "applicationId 'info.dustinreed.ambilight.playerfixture'" if player else
             "applicationId 'info.dustinreed.ambilight.simulator'")
        edit(target / "build.gradle", "'app_name', 'HyperHDR TV'", "'app_name', 'HDMI simulator ONLY'")
        engine = target / "src/engine/java/info/dustinreed/ambilight"
        edit(engine / "SonyControls.java", '"Sony".equalsIgnoreCase(Build.MANUFACTURER)',
             'false' if player else 'Build.FINGERPRINT.contains("sdk_gphone")')
        edit(engine / "RouteIdentity.java", "if (!peer.isSiteLocalAddress())",
             "if (!peer.isLoopbackAddress())")
        edit(engine / "SonyApi.java", "http://127.0.0.1/sony/", "http://127.0.0.1:18572/sony/")
        if indicator:
            # Feed only the isolated player's test pattern. The marker is in its own
            # data directory. Exercise the production JNI packer and the idle path.
            capture = target / "src/main/java/info/dustinreed/ambilight/Capture.java"
            edit(capture, "private Meter meter;", "private Meter meter;\n    private ByteBuffer fixture;")
            edit(capture, "int result=pack(", """
        boolean inject=new java.io.File(getFilesDir(),"indicator.test").exists();
        if (inject) {
            if (fixture==null || fixture.capacity()!=w*h*4) {
                fixture=ByteBuffer.allocateDirect(w*h*4);
                if (new java.io.File(getFilesDir(),"flat.test").exists())
                    for(int offset=0;offset<w*h*4;offset+=4)
                        fixture.putInt(offset,0x101010ff);
                for(int y=h*8/360; y<(h*20+359)/360; ++y)
                    for(int x=w*613/640; x<(w*632+639)/640; ++x)
                        fixture.putInt((y*w+x)*4,0x99bbaaff);
            }
            bytes=fixture;
            row=w*4;
            pixel=4;
        }
        int result=pack(""")
            edit(capture, "trial || sweep || !Output.menuAllowed(this)",
                 "trial || sweep || (!inject && !Output.menuAllowed(this))")
            # Exercise the real video grid handoff independently of platform HAL support.
            edit(capture, "meter.accept(now,result,System.nanoTime()-t);", """
        meter.accept(now,result,System.nanoTime()-t);
        if (inject && new java.io.File(getFilesDir(),"zones.test").exists()) {
            if (zones==null) zones=new ZoneGrid();
            int[] pixels=new int[32*18];
            for (int i=0;i<pixels.length;++i)
                pixels[i]=i%32<16 ? 0x902808 : (0x102070+(int)(meter.acquired%80));
            zoneFrame(true,32,18,pixels);
        }""")
        if late_reply:
            # Delay every seventh positive TLS response locally. Denials pass through immediately.
            edit(engine / "RouteLink.java", "private int previous=-1;",
                 "private int previous=-1, delayedTestCounter;")
            edit(engine / "RouteLink.java", "int remaining=in.readInt();",
                 "int remaining=in.readInt();\n"
                 "                if (remaining>0 && ++delayedTestCounter%7==0) {\n"
                 "                    android.util.Log.i(Capture.TAG, \"Injected 480 ms route delay\");\n"
                 "                    Thread.sleep(480);\n"
                 "                }")
        if late_unlock:
            delayed_unlock(target / "src/main/java/info/dustinreed/ambilight/DisplayMonitor.java")
        subprocess.run(["gradle", "assembleEngineDebug"], cwd=target, check=True)
        shutil.copy2(target / "build/outputs/apk/engine/debug/Ambilight-engine-debug.apk", output)

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output")
    parser.add_argument("--player", action="store_true")
    parser.add_argument("--indicator", action="store_true", help="Allow synthetic badge input on the emulator")
    parser.add_argument("--late-unlock", action="store_true", help="Report locked for 2.5 seconds after each screen event")
    parser.add_argument("--late-reply", action="store_true", help="Delay every seventh positive reply on the emulator player")
    build(**vars(parser.parse_args()))
