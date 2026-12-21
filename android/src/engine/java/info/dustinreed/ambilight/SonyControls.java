package info.dustinreed.ambilight;

import android.app.AlertDialog;
import android.os.Build;
import android.text.InputType;
import android.view.*;
import android.widget.*;

final class SonyControls {
    static boolean supported() { return "Sony".equalsIgnoreCase(Build.MANUFACTURER); }

    private static String label(Dashboard page) {
        return "Sony HDMI 2    "+(SonyKey.enabled(page)?"Manage":"Set up");
    }

    static void add(Dashboard page) {
        if (!supported()) return;
        page.action(label(page),v -> {
            Button button=(Button)v;
            if (!SonyKey.enabled(page)) { enter(page,button); return; }
            new AlertDialog.Builder(page).setTitle("Sony HDMI 2 • Experimental")
                .setMessage("HyperHDR checks HDMI 2 automatically. Some TVs identify the input but cannot supply its video (Sony error 15). Anyone with web access can see Live Preview. Stop and forget removes the saved key from HyperHDR.")
                .setPositiveButton("Retry",(d,id) -> Boot.reload(page))
                .setNeutralButton("Replace key",(d,id) -> enter(page,button))
                .setNegativeButton("Stop and forget",(d,id) -> update(page,button,null)).show();
        });
    }

    // The key is entered only on the TV. No intent, shared preference, JS or logging carries it.
    private static void enter(Dashboard page,Button button) {
        if (!Boot.enabled(page)) { page.detail("Controller off","Turn on Automatic startup first."); return; }
        EditText field=new EditText(page);
        field.setHint("Sony IP control pre-shared key");
        field.setSingleLine(true);
        field.setSaveEnabled(false);
        field.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        field.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        field.setImeOptions(android.view.inputmethod.EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        AlertDialog dialog=new AlertDialog.Builder(page).setTitle("Allow automatic HDMI 2 capture?")
            .setMessage("Use this TV’s own IP control key. HyperHDR will encrypt it on this TV and request HDMI 2 pictures from Sony when awake. Pictures feed your LEDs and web preview. The default web password allows anyone on your LAN to view them. Start with an unprotected source.")
            .setView(field).setNegativeButton("Cancel",null)
            .setPositiveButton("Save and enable",(d,id) -> {
                String value=field.getText().toString();
                field.getText().clear();
                if (SonyApi.validKey(value)) update(page,button,value);
                else page.detail("Invalid key","Use 1–128 printable ASCII characters without spaces.");
            }).create();
        dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        dialog.setOnDismissListener(d -> field.getText().clear());
        dialog.show();
    }

    private static void update(Dashboard page,Button button,String value) {
        button.setEnabled(false);
        new Thread(() -> {
            boolean success=false;
            try {
                if (value==null) SonyKey.forget(page);
                else SonyKey.save(page,value);
                success=true;
            } catch (Exception ignored) { /* No key material or platform errors in logs. */ }
            boolean saved=success;
            page.runOnUiThread(() -> {
                if (Boot.enabled(page)) Boot.reload(page);
                if (page.isDestroyed() || page.isFinishing()) return;
                button.setText(label(page));
                button.setEnabled(true);
                button.requestFocus();
                if (!saved) page.detail("Storage error","Check Android Keystore. Check the HDMI 2 status before leaving.");
                else if (value!=null) page.detail("HDMI 2 enabled","Select HDMI 2 with an unprotected moving picture. The controller will check for video automatically.");
                else page.detail("HDMI 2 stopped","The stored key was removed. Android screen sharing is controlled separately.");
            });
        },"SonyKeyStorage").start();
    }
}
