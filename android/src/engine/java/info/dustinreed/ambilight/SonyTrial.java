package info.dustinreed.ambilight;

import android.app.AlertDialog;
import android.graphics.*;
import android.os.*;
import android.text.InputType;
import android.view.*;
import android.widget.*;
import java.util.*;

/** Short, explicitly authorized test of the local TV's video plane. No images leave this process. */
final class SonyTrial {
    private static final int SAMPLES=40, PERIOD_MS=250;

    static void controls(Dashboard page) {
        if (!"Sony".equalsIgnoreCase(Build.MANUFACTURER)) return;
        page.action("Sony HDMI test", v -> {
            if (SonyKey.enabled(page)) { page.detail("HDMI 2 is configured","Stop and forget automatic HDMI capture before a separate diagnostic."); return; }
            if (Capture.active) { page.detail("Capture in progress","Stop sharing before running the separate HDMI test."); return; }
            EditText key=new EditText(page);
            key.setHint("Sony IP control key for this session");
            key.setSingleLine(true);
            key.setSaveEnabled(false);
            key.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
            key.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
            AlertDialog d=new AlertDialog.Builder(page).setTitle("HDMI • local counters only")
                .setMessage("Use an unprotected moving test pattern. Enter this TV’s own IP control pre-shared key. After Android approval, switch to HDMI within 20 seconds. The app compares screen sharing and Sony video for up to 10 seconds. Test images stay local and are never sent to preview or LEDs.")
                .setView(key).setNegativeButton("Cancel",null)
                .setPositiveButton("Test once",(dialog,id) -> {
                    String value=key.getText().toString();
                    key.getText().clear();
                    if (SonyApi.validKey(value)) page.requestSony(value);
                    else page.detail("Invalid key","Use 1–128 printable ASCII characters without spaces.");
                }).create();
            d.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
            d.show();
        });
        page.action("Last HDMI test",v -> page.detail("Local video plane",
            page.getSharedPreferences("tv",0).getString("sonyResult","No completed HDMI test.")));
    }

    private int samples, changed, dark, width, height;
    private int[] previous;
    private long elapsed;

    // Validate dimensions before decoding. Compare scaled pixels without writing pictures to disk.
    private void read(byte[] jpeg) throws SonyApi.Refusal {
        BitmapFactory.Options opts=new BitmapFactory.Options();
        opts.inJustDecodeBounds=true;
        BitmapFactory.decodeByteArray(jpeg,0,jpeg.length,opts);
        width=opts.outWidth; height=opts.outHeight;
        if (!"image/jpeg".equals(opts.outMimeType) || width<1 || width>1920 || height<1 || height>1080)
            throw new SonyApi.Refusal("Unexpected Sony image dimensions or format.");
        opts.inJustDecodeBounds=false;
        opts.inSampleSize=width>960 ? 4 : 1;
        Bitmap image=BitmapFactory.decodeByteArray(jpeg,0,jpeg.length,opts);
        if (image==null) throw new SonyApi.Refusal("Could not decode the Sony JPEG.");
        try {
            int w=image.getWidth(), h=image.getHeight();
            int[] rgb=new int[w*h];
            image.getPixels(rgb,0,w,0,0,w,h);
            boolean black=true;
            for (int pixel:rgb) if ((pixel & 0xfcfcfc)!=0) { black=false; break; }
            if (black) dark++;
            if (previous!=null && !Arrays.equals(previous,rgb)) changed++;
            previous=rgb;
            samples++;
        } finally { image.recycle(); }
    }

    // Never poll after an authorization, transport, decode or protection failure.
    void run(Capture service,String key) {
        SonyApi api=new SonyApi();
        try {
            if (!"Sony".equalsIgnoreCase(Build.MANUFACTURER) || !service.running()) return;
            api.check();
            long start=SystemClock.elapsedRealtime();
            while (service.running() && samples<SAMPLES && SystemClock.elapsedRealtime()-start<10000) {
                long before=SystemClock.elapsedRealtime();
                byte[] jpeg=api.video(key);
                if (!service.running()) return;
                read(jpeg);
                long duration=SystemClock.elapsedRealtime()-before;
                elapsed+=duration;
                if (duration<PERIOD_MS) SystemClock.sleep(PERIOD_MS-duration);
            }
            service.completeTrial(String.format(Locale.US,
                "Sony video %d×%d • %d JPEGs • %d changed pairs • %d dark • %.1f ms mean request + decode. Trial capped at 4/s. Verify the pattern separately.",
                width,height,samples,changed,dark,elapsed/(double)Math.max(1,samples)));
        } catch (SonyApi.Refusal e) {
            service.completeTrial(e.getMessage());
        } catch (Exception e) {
            service.completeTrial("Local Sony service unavailable or invalid reply. No further requests.");
        }
    }
}
