package info.dustinreed.ambilight;

import android.app.AlertDialog;
import java.nio.file.Files;

/** Private debug provisioning exchanges public certificates over already-authorized ADB connections. */
final class RouteControls {
    static void open(Dashboard page) {
        if (Capture.active) { page.detail("Sharing in progress","Stop sharing before changing the link."); return; }
        if (!Boot.enabled(page)) { page.detail("Controller off","Turn on Automatic startup first."); return; }
        boolean tv=SonyControls.supported();
        boolean paired=RouteIdentity.paired(page);
        if (tv && !SonyKey.enabled(page) && !paired) {
            page.detail("Sony IP control needed","Set up Sony HDMI 2 on this TV before pairing.");
            return;
        }
        new AlertDialog.Builder(page).setTitle(paired?"HDMI 2 paired":"Prepare HDMI 2 pairing")
            .setMessage((tv?"This TV confirms HDMI 2 selection. Video stays on the player. ":
                "This player can send LEDs only while the TV confirms HDMI 2. Start Android sharing on this player. ")+
                (paired?"Removing this link restores independent output. Stop sharing on both devices before unlinking.":
                "Prepare both devices, then use the developer pairing tool over authorized ADB. Only public certificates and local addresses are exchanged."))
            .setPositiveButton(paired?"Remove link":"Prepare",(d,i) -> update(page,paired))
            .setNegativeButton("Cancel",null).show();
    }

    private static void update(Dashboard page,boolean remove) {
        new Thread(() -> {
            String note;
            try {
                if (remove) Files.deleteIfExists(RouteIdentity.path(page,"peer"));
                else RouteIdentity.prepare(page);
                note=remove?"Link removed on this device. Check the other device before starting.":"Public certificate ready. Run pair-hdmi.py for both devices.";
            } catch (Exception problem) { note="Pairing failed. Check Android Keystore and storage."; }
            String result=note;
            page.runOnUiThread(() -> {
                if (page.isFinishing() || page.isDestroyed()) return;
                if (remove) Boot.reload(page);
                page.detail("HDMI 2 pairing",result);
            });
        },"RouteIdentity").start();
    }
}
