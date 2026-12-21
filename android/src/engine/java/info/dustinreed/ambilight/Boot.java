package info.dustinreed.ambilight;

import android.content.*;
import android.os.ResultReceiver;
import android.util.Log;

/** Only start the network controller. Projection always comes from the foreground dashboard. */
public final class Boot extends BroadcastReceiver {
    static boolean enabled(Context c) {
        return c.getSharedPreferences("login",0).contains("initial") &&
            c.getSharedPreferences("automation",0).getBoolean("enabled",true);
    }

    static boolean start(Context c, ResultReceiver check) { return start(c,check,false); }

    static void reload(Dashboard page) {
        if (!enabled(page)) { page.detail("Controller off","Turn on Automatic startup first."); return; }
        if (!start(page,null,true)) page.detail("Controller unavailable","Open HyperHDR TV and retry.");
    }

    private static boolean start(Context c,ResultReceiver check,boolean reload) {
        try {
            Intent intent=new Intent(c,Controller.class).putExtra("automatic",enabled(c)).putExtra("reload",reload);
            if (check!=null) intent.putExtra("check",check);
            return c.startForegroundService(intent)!=null;
        } catch (RuntimeException e) {
            Log.w(Capture.TAG,"Controller startup restricted",e);
            Output.state="Android blocked startup. Open HyperHDR TV to retry.";
            return false;
        }
    }

    @Override public void onReceive(Context c, Intent intent) {
        String action=intent.getAction();
        if ((Intent.ACTION_BOOT_COMPLETED.equals(action) || Intent.ACTION_MY_PACKAGE_REPLACED.equals(action))
                && enabled(c)) start(c,null);
    }
}
