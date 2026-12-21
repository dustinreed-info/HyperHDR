package info.dustinreed.ambilight;

import android.app.KeyguardManager;
import android.content.*;
import android.os.*;

/** Main-thread screen events shared by the controller and capture services.
 * https://developer.android.com/reference/android/app/KeyguardManager#isDeviceLocked()
 * https://developer.android.com/reference/android/os/PowerManager#isInteractive() */
final class DisplayMonitor extends BroadcastReceiver implements AutoCloseable {
    interface Listener { void changed(boolean ready); }
    private final Context owner;
    private final Listener listener;
    private final Handler main=new Handler(Looper.getMainLooper());
    private final WakeState state=new WakeState();
    private final Runnable retry=this::check;
    private boolean closed;

    DisplayMonitor(Context owner,Listener listener) {
        this.owner=owner;
        this.listener=listener;
    }

    void start() {
        IntentFilter filter=new IntentFilter(Intent.ACTION_SCREEN_OFF);
        filter.addAction(Intent.ACTION_SCREEN_ON);
        filter.addAction(Intent.ACTION_USER_PRESENT);
        owner.registerReceiver(this,filter);
        check();
    }

    @Override public void onReceive(Context c,Intent event) {
        state.screen(Intent.ACTION_SCREEN_OFF.equals(event.getAction()));
        check();
    }

    // Wake and unlock can finish after the last broadcast. Handler delays never wake the device.
    private void check() {
        if (closed) return;
        main.removeCallbacks(retry);
        boolean interactive=owner.getSystemService(PowerManager.class).isInteractive();
        boolean locked=owner.getSystemService(KeyguardManager.class).isDeviceLocked();
        boolean changed=state.update(interactive,locked);
        int delay=state.retryDelay();
        if (delay>0) main.postDelayed(retry,delay);
        if (changed) listener.changed(state.ready());
    }

    @Override public void close() {
        closed=true;
        main.removeCallbacks(retry);
        owner.unregisterReceiver(this);
    }
}
