package info.dustinreed.ambilight;

import android.app.AppOpsManager;
import android.content.*;
import android.os.Process;
import android.os.ResultReceiver;
import android.provider.Settings;
import android.util.Log;

/** Starts the network controller. Projection always comes from the foreground dashboard.
 * The dashboard only opens by itself where the owner has allowed sharing without a question over ADB. */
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
                && enabled(c)) {
            start(c,null);
            share(c);
        }
    }

    // Both permissions are off by default. The dashboard returns to the previous screen once sharing runs.
    // https://developer.android.com/guide/components/activities/background-starts
    private static void share(Context c) {
        int mode=c.getSystemService(AppOpsManager.class)
            .checkOpNoThrow("android:project_media",Process.myUid(),c.getPackageName());
        if (mode!=AppOpsManager.MODE_ALLOWED || !Settings.canDrawOverlays(c)) return;
        c.startActivity(new Intent(c,Dashboard.class).setAction(Intent.ACTION_MAIN)
            .addCategory(Intent.CATEGORY_LEANBACK_LAUNCHER).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }
}
