package info.dustinreed.ambilight;

import android.app.*;
import android.content.*;
import android.content.res.ColorStateList;
import android.graphics.*;
import android.graphics.drawable.*;
import android.media.projection.MediaProjectionManager;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.util.*;

public final class Dashboard extends Activity {
    static final String[] SOURCES = {"Menus","YouTube","Local SDR","Local HDR10","Plex","Jellyfin",
        "Kodi","HDMI","Console","Streaming app","Pattern"};
    static final int MINT=0xff74edcb, PALE=0xffe5edf9, SOFT=0xffa6b9d6, DARK=0xff101726;
    private final Handler timer = new Handler(Looper.getMainLooper());
    private TextView stats, engine, last, hardware, controls;
    private Button path, start, size, test, speed, strategy, source;
    private SharedPreferences prefs;
    private int index, input, backend;
    private boolean fast, adaptive, sweep, launcher, awaiting, visible, returnToSource;

    // A TV launcher selection can go directly to Android consent. Never prompt from boot or wake.
    private void launch(Intent intent) {
        launcher=Intent.ACTION_MAIN.equals(intent.getAction()) && intent.hasCategory(Intent.CATEGORY_LEANBACK_LAUNCHER);
    }
    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        launch(intent);
    }
    void quickStart() {
        if (launcher && visible && !awaiting && !Capture.active && !isFinishing() && !isDestroyed()) {
            launcher=false;
            returnToSource=true;
            request(false);
        }
    }
    LinearLayout panel, commands;
    TextView url;
    ImageView qr;
    // An OK repeat can land on the same button as it changes from Start to Stop.
    private long approvedAt;
    private MediaProjectionManager projection;
    int dp(int n) { return Math.round(n*getResources().getDisplayMetrics().density); }

    private GradientDrawable tile(int color) {
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(9));
        bg.setColor(color);
        return bg;
    }

    TextView label(LinearLayout parent,String text,int sp,int color) {
        TextView t = new TextView(this);
        t.setText(text); t.setTextSize(sp); t.setTextColor(color);
        t.setPadding(dp(8),dp(5),dp(8),dp(5));
        t.setLineSpacing(dp(2),1);
        parent.addView(t,new LinearLayout.LayoutParams(-1,-2));
        return t;
    }

    Button action(String name,View.OnClickListener listener) {
        Button b = new Button(this);
        b.setAllCaps(false); b.setText(name); b.setTextSize(15);
        b.setGravity(Gravity.START|Gravity.CENTER_VERTICAL);
        b.setPadding(dp(14),0,dp(10),0); b.setFocusable(true);
        int[] focus = {android.R.attr.state_focused};
        StateListDrawable states = new StateListDrawable();
        states.addState(focus,tile(MINT)); states.addState(new int[]{android.R.attr.state_pressed},tile(0xffabddff));
        states.addState(new int[]{},tile(0xff212f47)); b.setBackground(states);
        b.setTextColor(new ColorStateList(new int[][]{focus,{}},new int[]{DARK,PALE}));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1,dp(43)); p.bottomMargin=dp(6);
        commands.addView(b,p); b.setOnClickListener(listener); return b;
    }

    private LinearLayout column(LinearLayout root,float weight) {
        ScrollView scroll = new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);
        root.addView(scroll,new LinearLayout.LayoutParams(0,-1,weight));
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(10),0,dp(10),dp(15));
        scroll.addView(layout); return layout;
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        if (state==null && getSharedPreferences("login",0).contains("initial")) launch(getIntent());
        awaiting=state!=null && state.getBoolean("awaiting");
        prefs = getSharedPreferences("tv",0);
        backend = prefs.getInt("backend",0);
        if (backend<0 || backend>=3) backend=0;
        index = prefs.getInt("level",3); input = prefs.getInt("source",0);
        fast = prefs.getBoolean("fast",false); adaptive = prefs.getBoolean("adaptive",true);
        sweep = state != null && state.getBoolean("sweep");
        projection = getSystemService(MediaProjectionManager.class);
        LinearLayout root = new LinearLayout(this);
        root.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,new int[]{0xff172839,0xff0b1020,0xff121831}));
        root.setPadding(dp(22),dp(18),dp(22),dp(10));
        commands = column(root,34); panel = column(root,66);
        label(commands,getString(R.string.app_name),24,PALE).setTypeface(Typeface.DEFAULT_BOLD);
        label(commands,"R12     /     DEVELOPMENT",12,MINT);
        start = action("",v -> {
            if (SystemClock.elapsedRealtime()-approvedAt<650) return;
            if (Capture.active) {
                Capture.summary = "Stopped • start again to grant a new session.";
                stopService(new Intent(this,Capture.class));
                Capture.active = false;
            } else request(false);
        });
        Output.controls(this);
        test = action("Run five sizes  ·  75 s",v -> request(true));
        size = action("",v -> { index=(index+1)%5; choices(); });
        speed = action("",v -> { fast=!fast; choices(); });
        strategy = action("",v -> { adaptive=!adaptive; choices(); });
        path = action("",v -> {
            backend=(backend+1)%(Build.VERSION.SDK_INT>=36 ? 4 : 3);
            choices();
        });
        source = action("",v -> { input=(input+1)%SOURCES.length; choices(); });
        action("Test moving pattern",v -> pattern());
        action("Play local MP4",v -> ClipPlayer.choose(this));
        action("Last sweep",v -> detail("Last sweep",prefs.getString("history","No completed samples.")));
        action("Device details",v -> detail("Device report",Device.report(this)));
        controls = label(panel,"CAPTURE    /    IDLE",13,MINT);
        stats = label(panel,"",16,PALE); stats.setBackground(tile(0xff1d2b40));
        engine = label(panel,"",14,MINT);
        hardware = label(panel,Build.MANUFACTURER+"  "+Build.MODEL+"    •    Android "+Build.VERSION.RELEASE+
            "    •    "+Build.SUPPORTED_ABIS[0],14,SOFT);
        last = label(panel,"",14,PALE);
        Output.extras(this);
        label(panel,"Auto accepts scene colors from compatible local players. The built-in MP4 player sends colors directly. Other apps need their own integration or a visible shared picture.",13,SOFT);
        label(panel,"Sharing shows whatever Android makes visible. If menus work but a movie stays black, the video layer may be protected or absent. Stop before opening private content.",13,SOFT);
        setContentView(root); start.requestFocus(); choices();
    }

    private void choices() {
        size.setText("Size    "+Meter.WIDTH[index]+" × "+Meter.HEIGHT[index]);
        strategy.setText(adaptive ? "Adaptive resolution" : "Fixed resolution");
        path.setText(new String[]{"Input    Auto","Input    ImageReader","Input    EGL texture","Input    Video zones trial"}[backend]);
        speed.setText(fast ? "Limit    120 fps trial" : "Limit    60 fps");
        source.setText("Label    "+SOURCES[input]);
        prefs.edit().putInt("backend",backend==3?0:backend).putInt("level",index).putInt("source",input).putBoolean("adaptive",adaptive)
            .putBoolean("fast",fast).apply();
    }

    void detail(String name,String value) {
        new AlertDialog.Builder(this).setTitle(name).setMessage(value).setPositiveButton("Close",null).show();
    }

    private String sonyKey;
    void requestSony(String key) {
        if (Capture.active || awaiting) return;
        awaiting=true; launcher=false;
        sonyKey=key;
        try { startActivityForResult(projection.createScreenCaptureIntent(),13); }
        catch (RuntimeException e) { awaiting=false; sonyKey=null; Capture.summary="Screen sharing is unavailable."; }
    }

    private void request(boolean all) {
        if (Capture.active || awaiting) return;
        if (backend==3 && !all) {
            launcher=false;
            new AlertDialog.Builder(this).setTitle("Test Android video colors?")
                .setMessage("Requests the system’s ambient backlight detector during this sharing session. It can interrupt another lighting app. HyperHDR uses normal screen sharing if no changing video colors arrive. Protected playback may still be blank.")
                .setNegativeButton("Cancel",null)
                .setPositiveButton("Test once",(dialog,button) -> share(false)).show();
            return;
        }
        share(all);
    }

    private void share(boolean all) {
        if (Capture.active || awaiting) return;
        awaiting=true; launcher=false;
        sweep = all;
        try { startActivityForResult(projection.createScreenCaptureIntent(),12); }
        catch (RuntimeException e) { awaiting=false; returnToSource=false; Capture.summary="Screen sharing is unavailable on this build."; }
    }

    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state); state.putBoolean("sweep",sweep); state.putBoolean("awaiting",awaiting);
    }

    @Override protected void onActivityResult(int req,int result,Intent data) {
        super.onActivityResult(req,result,data);
        if (req!=12 && req!=13) return;
        awaiting=false;
        boolean previous=returnToSource;
        returnToSource=false;
        String key=sonyKey;
        sonyKey=null;
        if (req==13 && key==null) { Capture.summary="Test interrupted. Start the HDMI test again."; return; }
        if (result!=RESULT_OK || data==null) { Capture.summary="Sharing was declined. Choose Start to retry."; return; }
        try {
            if (req==13) {
                startForegroundService(new Intent(this,Capture.class).putExtra("grant",data)
                    .putExtra("keep",Output.keep(this)).putExtra("sonyTrial",key).putExtra("backend",1).putExtra("adaptive",false).putExtra("level",3));
                return;
            }
            if (!Output.prepare(this)) { Capture.summary="Controller unavailable. Retry from this screen."; return; }
            approvedAt=SystemClock.elapsedRealtime();
            startForegroundService(new Intent(this,Capture.class).putExtra("grant",data).putExtra("sweep",sweep)
                .putExtra("keep",Output.keep(this))
                .putExtra("backend",sweep && backend==3 ? 0 : backend).putExtra("level",index).putExtra("adaptive",adaptive).putExtra("fast",fast).putExtra("source",input));
            if (previous) moveTaskToBack(true);
        } catch (RuntimeException e) { Capture.summary="Android refused the foreground service. Reopen and retry."; }
    }

    // Repaint only while visible. The screen is itself a changing source when this page is visible.
    private void update() {
        boolean live=Capture.active;
        if (live && test.hasFocus()) start.requestFocus();
        start.setText(live?"Stop Android sharing":"Start Android sharing");
        for (Button b : new Button[]{size,speed,strategy,test,source,path}) {
            b.setEnabled(!live); b.setAlpha(live ? 0.48f : 1f);
        }
        boolean sony=!live && !Capture.hdmi.isEmpty();
        controls.setText(sony ? "AUTOMATIC    /    HDMI 2" :
            live?"LIVE    /    MEDIA PROJECTION":"READY    /    MEDIA PROJECTION");
        stats.setText(sony?Capture.hdmi:Capture.summary);
        engine.setText(Output.status());
        last.setText(sony ? "Use HDMI 2 pairing for linked devices. Manage the Sony key separately on the TV." :
            live?"Leave this page to test the selected source. The label does not switch inputs.":
            "Start sharing once per session. A sweep tests five sizes for 15 seconds each.");
        Output.refresh(this);
        timer.postDelayed(this::update,1000);
    }

    @Override protected void onResume() { super.onResume(); visible=true; Output.resume(this,launcher); update(); }
    @Override protected void onPause() { visible=false; launcher=false; timer.removeCallbacksAndMessages(null); super.onPause(); }

    // A changing stripe, warm swatches, neutral steps and asymmetric corners reveal stale frames or rotation.
    private void pattern() {
        Dialog dialog = new Dialog(this,android.R.style.Theme_Material_NoActionBar_Fullscreen);
        dialog.setContentView(new View(this) {
            final Paint p=new Paint();
            final int[] colors={0xffed405b,0xffff7700,0xffffa300,0xffffe000,0xffff80af,0xffffffff,0xff00d7ae,0xff4477ff};
            @Override protected void onDraw(Canvas c) {
                int w=getWidth(), h=getHeight();
                c.drawColor(Color.BLACK);
                for (int i=0;i<8;i++) {
                    p.setColor(colors[i]); c.drawRect(i*w/8,0,(i+1)*w/8,h*.43f,p);
                    p.setColor(Color.rgb(i,i,i)); c.drawRect(i*w/8,h*.5f,(i+1)*w/8,h*.92f,p);
                }
                p.setColor(Color.WHITE);
                int x=(int)((SystemClock.uptimeMillis()%3000)*w/3000);
                c.drawRect(x,h*.92f,x+w/12,h,p);
                postInvalidateOnAnimation();
            }
        });
        dialog.show();
    }
}
