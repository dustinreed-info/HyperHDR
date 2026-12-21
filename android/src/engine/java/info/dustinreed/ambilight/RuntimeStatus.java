package info.dustinreed.ambilight;

import android.content.*;
import android.os.SystemClock;

// Only explicit, in-app broadcasts from the native service reach this receiver.
public final class RuntimeStatus extends BroadcastReceiver {
    @Override public void onReceive(Context c,Intent i) {
        Capture.hdmi = i.hasExtra("hdmi") ? i.getStringExtra("hdmi") : "";
        Capture.summary = i.getStringExtra("summary");
        Capture.active = i.getBooleanExtra("active",false);
        Output.state = i.getStringExtra("engine");
        Output.port = i.getIntExtra("port",0);
        Output.heartbeat = SystemClock.elapsedRealtime();
        if (i.hasExtra("sonyResult"))
            c.getSharedPreferences("tv",0).edit().putString("sonyResult",i.getStringExtra("sonyResult")).apply();
        if (i.hasExtra("history"))
            c.getSharedPreferences("tv",0).edit().putString("history",i.getStringExtra("history")).apply();
    }
}
