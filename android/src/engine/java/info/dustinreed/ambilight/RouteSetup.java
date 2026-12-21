package info.dustinreed.ambilight;

import android.os.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;

/** Development builds only. Authorized run-as can request the same public identity as the
 * dashboard without taking over the screen. The only watched directory is private to this app.
 * https://developer.android.com/reference/android/os/FileObserver */
final class RouteSetup extends FileObserver {
    private final Controller owner;
    private final Handler main=new Handler(Looper.getMainLooper());
    private volatile boolean closed;
    private boolean busy;

    @SuppressWarnings("deprecation") // String constructor supports API 28
    RouteSetup(Controller c) {
        super(c.getNoBackupFilesDir().getAbsolutePath(),FileObserver.CLOSE_WRITE);
        owner=c;
    }

    @Override public void onEvent(int event,String path) {
        if (closed || (event&CLOSE_WRITE)==0) return;
        if ("route.prepare".equals(path) || "route.apply".equals(path))
            main.post(() -> request(path.substring("route.".length())));
    }

    // Only acknowledge a completed operation. Never include exception text or credentials.
    static void reply(Controller owner,String value) {
        try {
            Path next=RouteIdentity.path(owner,"answer.tmp");
            Files.write(next,value.getBytes(StandardCharsets.US_ASCII));
            Files.move(next,RouteIdentity.path(owner,"answer"),StandardCopyOption.ATOMIC_MOVE,
                StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException error) {
            android.util.Log.w(Capture.TAG,"Unable to report local pairing readiness");
        }
    }

    private void request(String action) {
        if (closed || !BuildConfig.DEBUG) return;
        try {
            if (!Files.deleteIfExists(RouteIdentity.path(owner,action))) return;
        } catch (IOException error) { return; }
        if (busy || Capture.active || !Boot.enabled(owner)) { reply(owner,"busy"); return; }
        boolean prepare=action.equals("prepare");
        if ((SonyControls.supported() && !SonyKey.enabled(owner)) || prepare==RouteIdentity.paired(owner)) {
            reply(owner,"unavailable");
            return;
        }
        busy=true;
        new Thread(() -> {
            boolean ok=false;
            try {
                if (prepare) RouteIdentity.prepare(owner);
                else new RouteIdentity(owner); // validate peer material before changing the active route
                ok=true;
            } catch (Exception ignored) { /* Return a generic failure only. */ }
            boolean valid=ok;
            main.post(() -> {
                busy=false;
                if (closed) return;
                if (!valid || Capture.active || !Boot.enabled(owner) || prepare==RouteIdentity.paired(owner)) {
                    reply(owner,"unavailable");
                } else if (prepare) reply(owner,"ready");
                else owner.applyPairing();
            });
        },"PairSetup").start();
    }

    void close() {
        closed=true;
        stopWatching();
        main.removeCallbacksAndMessages(null);
    }
}
