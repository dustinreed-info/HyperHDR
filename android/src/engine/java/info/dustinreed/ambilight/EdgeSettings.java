package info.dustinreed.ambilight;

import android.app.AlertDialog;
import android.content.Context;
import android.text.InputType;
import android.view.View;
import android.widget.*;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;

/** One opt-in sender on the player. The Sony continues to arbitrate the HDMI route. */
final class EdgeSettings {
    private static Path path(Context c) { return c.getNoBackupFilesDir().toPath().resolve("edge.input"); }

    // The runtime and dashboard live in different processes. Read a complete file or stay off.
    static EdgeProtocol read(Context c) {
        if (SonyControls.supported()) return null;
        try {
            Path file=path(c);
            if (!Files.isRegularFile(file) || Files.size(file)>64) return null;
            String[] fields=new String(Files.readAllBytes(file),StandardCharsets.US_ASCII).trim().split(" ");
            if (fields.length==3)
                return new EdgeProtocol(Integer.parseInt(fields[0]),fields[1],Integer.parseInt(fields[2]));
        } catch (IOException | IllegalArgumentException ignored) { /* Invalid configuration stays off. */ }
        return null;
    }

    private static void save(Context c,EdgeProtocol input) throws IOException {
        Path file=path(c);
        if (input==null) { Files.deleteIfExists(file); return; }
        String data=input.port+" "+input.peer.getHostAddress()+" "+input.group;
        Path tmp=file.resolveSibling("edge.tmp");
        Files.write(tmp,data.getBytes(StandardCharsets.US_ASCII));
        Files.move(tmp,file,StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
    }

    static void add(Dashboard page) {
        if (!SonyControls.supported()) page.action(label(page),v -> choose(page,(Button)v));
    }

    private static String label(Context c) {
        EdgeProtocol input=read(c);
        return "HDMI edge colors    "+(input==null?"Off":input.port==EdgeProtocol.DREAM?"DreamScreen":"DRGB");
    }

    private static void choose(Dashboard page,Button button) {
        new AlertDialog.Builder(page).setTitle("HDMI edge colors")
            .setItems(new String[]{"Off","DreamScreen • 12 sectors","DRGB • 12 sectors or 96 LEDs"},(d,which) -> {
                if (which==0) apply(page,button,null);
                else if (!Boot.enabled(page)) page.detail("Controller off","Turn on Automatic startup first.");
                else configure(page,button,which==1?EdgeProtocol.DREAM:EdgeProtocol.DRGB);
            }).setNegativeButton("Cancel",null).show();
    }

    private static void apply(Dashboard page,Button button,EdgeProtocol input) {
        try {
            save(page,input);
            button.setText(label(page));
            if (Boot.enabled(page)) Boot.reload(page);
        } catch (IOException error) { page.detail("HDMI edge colors","Could not save input settings."); }
    }

    // Keep the dialog open for corrections when entering the IP with a TV remote.
    private static void configure(Dashboard page,Button button,int port) {
        EdgeProtocol old=read(page);
        LinearLayout panel=new LinearLayout(page);
        panel.setOrientation(LinearLayout.VERTICAL);
        int pad=page.dp(22);
        panel.setPadding(pad,0,pad,0);
        EditText host=new EditText(page), group=new EditText(page);
        host.setHint("Sender IPv4 on this LAN");
        host.setInputType(InputType.TYPE_CLASS_PHONE);
        group.setHint("DreamScreen group 0–254");
        group.setInputType(InputType.TYPE_CLASS_NUMBER);
        if (old!=null && old.port==port) {
            host.setText(old.peer.getHostAddress());
            group.setText(Integer.toString(old.group));
        }
        panel.addView(host);
        panel.addView(group);
        group.setVisibility(port==EdgeProtocol.DREAM?View.VISIBLE:View.GONE);
        AlertDialog dialog=new AlertDialog.Builder(page).setTitle("Receive edge colors • UDP "+port)
            .setMessage("Requires a separate lighting sender. On a trusted LAN only. UDP has no authentication. Fresh colors take priority over sharing and appear as an estimate in Live Preview.")
            .setView(panel).setNegativeButton("Cancel",null).setPositiveButton("Enable",null).create();
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            try {
                EdgeProtocol input=new EdgeProtocol(port,host.getText().toString().trim(),
                    port==EdgeProtocol.DREAM?Integer.parseInt(group.getText().toString()):0);
                apply(page,button,input);
                dialog.dismiss();
            } catch (IllegalArgumentException invalid) {
                host.setError("Check the private IPv4 address"+(port==EdgeProtocol.DREAM?" and group":""));
                host.requestFocus();
            }
        });
    }
}
