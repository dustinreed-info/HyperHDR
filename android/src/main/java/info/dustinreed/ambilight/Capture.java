package info.dustinreed.ambilight;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.graphics.PixelFormat;
import android.hardware.display.*;
import android.media.*;
import android.media.projection.*;
import android.os.*;
import android.util.Log;
import android.view.Surface;
import java.nio.ByteBuffer;
import java.util.Locale;

/** Own exactly one user-approved projection and display. All surface changes run on one worker. */
public final class Capture extends Service {
    static { System.loadLibrary("probe"); }
    static native int pack(ByteBuffer src,int w,int h,int row,int pixel,ByteBuffer out,boolean previous);
    static final String TAG = "AmbilightTV";
    static volatile String hdmi = "";
    static volatile String summary = "Choose a source, then allow screen sharing.";
    static volatile String history = "";
    static volatile boolean active;
    static volatile int level;
    private final HandlerThread thread = new HandlerThread("AmbientPixels");
    private Handler worker;
    private MediaProjection projection;
    private VirtualDisplay display;
    private ImageReader reader, spare;
    private boolean menuScheduled, menuFailed;
    private final Runnable menuCheck=this::checkMenu;
    private TextureReader texture;
    private int backend;
    private boolean useGl;
    private boolean flatRetried, testingTexture;
    private ByteBuffer rgb;
    private Meter meter;
    private ZoneReader detector;
    private PlayerZoneService.Endpoint playerZones;
    private ZoneGrid zones;
    private String zoneNote="";
    private long zoneStarted;
    private boolean zoneFailed;
    private boolean previous, automatic, sweep, retried, trial, keep, paused, displayOff, routePaused;
    private long trialStarted, baseline, duplicateBase, darkBase;
    String trialResult;
    boolean running() { return !stopping && active; }

    // The vendor test receives the same explicit consent and screen-off handling as a normal session.
    private void beginTrial(String key) {
        trialStarted=SystemClock.elapsedRealtime();
        worker.postDelayed(() -> {
            if (!running()) return;
            baseline=meter.acquired;
            duplicateBase=meter.repeats;
            darkBase=meter.black;
            Output.trial(this,key);
        },20000);
        worker.postDelayed(() -> completeTrial("Sony test timed out."),35000);
    }

    void completeTrial(String result) {
        worker.post(() -> {
            if (!running() || trialResult!=null) return;
            trialResult=result+"\nAndroid 640×360 • "+(meter.acquired-baseline)+" sampled • "+
                (meter.repeats-duplicateBase)+" identical • "+(meter.black-darkBase)+" dark";
            Log.i(TAG,trialResult.replace('\n',' '));
            finish(trialResult);
        });
    }
    private int dpi, slow, source;
    private long logAt;
    private long baseCpu, baseTime, lastSweep;
    private int ceiling;
    private volatile boolean stopping;
    private String mode;

    private DisplayMonitor screen;

    private void displayChanged(boolean ready) {
        worker.post(() -> {
            displayOff=!ready;
            updateSurface();
        });
    }

    // Pause the consumer on a paired source change. Reattaching asks the compositor for
    // a current image even when the player was sitting on an unchanged menu.
    void routeAllowed(boolean allowed) {
        boolean pause=!allowed;
        worker.post(() -> {
            if (stopping || !SignalState.canPause(keep,sweep,trial) || routePaused==pause) return;
            routePaused=pause;
            updateSurface();
        });
    }

    // Only the original, still-authorized display can resume. An input event cannot wake it.
    // https://developer.android.com/reference/android/hardware/display/VirtualDisplay#setSurface(android.view.Surface)
    private void updateSurface() {
        if (stopping || display==null) return;
        try {
            boolean interactive=getSystemService(PowerManager.class).isInteractive();
            boolean locked=getSystemService(KeyguardManager.class).isDeviceLocked();
            boolean asleep=displayOff || !interactive || locked;
            if (asleep || routePaused) {
                if (!SignalState.canPause(keep,sweep,trial)) {
                    finish("Screen off. Approve a new session after wake.");
                    return;
                }
                if (!paused) {
                    paused=true;
                    worker.removeCallbacks(monitor);
                    if (asleep) Output.signal(SignalState.PAUSED);
                    display.setSurface(null);
                    releaseConsumer();
                    rgb=null;
                }
                summary=asleep?"Screen off • Waiting for an unlocked display":"Waiting for the paired input";
                Output.publish(this,true);
            } else if (SignalState.canResume(paused,interactive,locked)) {
                retried=false;
                if (testingTexture) useGl=false;
                flatRetried=testingTexture=false;
                paused=false;
                Output.signal(SignalState.STARTING);
                configure(level);
                startZones();
                summary="Resuming screen sharing…";
                Output.publish(this,true);
                worker.postDelayed(monitor,1000);
            }
        } catch (RuntimeException e) { failed(e); }
    }

    private final MediaProjection.Callback callback = new MediaProjection.Callback() {
        @Override public void onStop() { finish("Android ended sharing. Start again to request permission."); }
    };
    @Override public IBinder onBind(Intent i) { return null; }

    @Override public void onCreate() {
        super.onCreate();
        thread.start();
        worker = new Handler(thread.getLooper());
        screen=new DisplayMonitor(this,this::displayChanged);
        screen.start();
    }

    // Enter the foreground before redeeming a one-use MediaProjection grant.
    @Override public int onStartCommand(Intent i, int flags, int id) {
        if (i!=null && "stop".equals(i.getAction())) {
            finish("Stopped. Approve a new session to start again.");
            return START_NOT_STICKY;
        }
        if (active || stopping) return START_NOT_STICKY;
        if (i == null || !i.hasExtra("grant")) { stopSelf(); return START_NOT_STICKY; }
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel("capture","Screen capture",NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this,0,new Intent(this,Dashboard.class),PendingIntent.FLAG_IMMUTABLE);
        PendingIntent end=PendingIntent.getService(this,1,new Intent(this,Capture.class).setAction("stop"),PendingIntent.FLAG_IMMUTABLE);
        Notification notice = new Notification.Builder(this,"capture").setSmallIcon(R.drawable.icon)
            .setContentTitle(getString(R.string.app_name)).setContentText("Sharing screen • open to stop")
            .addAction(new Notification.Action.Builder(null,"Stop sharing",end).build())
            .setOngoing(true).setContentIntent(open).build();
        if (Build.VERSION.SDK_INT >= 29) startForeground(12,notice,ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
        else startForeground(12,notice);
        active = true;
        history = "";
        summary = "Starting capture…";
        keep = i.getBooleanExtra("keep",false);
        sweep = i.getBooleanExtra("sweep",false);
        automatic = !sweep && i.getBooleanExtra("adaptive",true);
        backend = i.getIntExtra("backend",0);
        useGl = backend==2;
        level = sweep ? 0 : i.getIntExtra("level",3);
        ceiling = i.getBooleanExtra("fast",false) ? 120 : 60;
        source = i.getIntExtra("source",0);
        mode = sweep ? "Sweep" : automatic ? "Adaptive" : "Fixed";
        dpi = getResources().getDisplayMetrics().densityDpi;
        worker.post(() -> {
            try {
                Intent grant = i.getParcelableExtra("grant");
                projection = getSystemService(MediaProjectionManager.class).getMediaProjection(Activity.RESULT_OK,grant);
                if (projection == null) { finish("Permission expired. Request sharing again."); return; }
                projection.registerCallback(callback,worker);
                configure(level);
                trial=i.hasExtra("sonyTrial");
                if (trial) {
                    String key=i.getStringExtra("sonyTrial");
                    i.removeExtra("sonyTrial");
                    Output.signal(SignalState.DIAGNOSTIC);
                    beginTrial(key);
                } else Output.start(this);
                // The initial display check may have completed before projection setup.
                updateSurface();
                if (!paused) {
                    startZones();
                    Output.publish(this,true);
                    worker.postDelayed(monitor,1000);
                }
            } catch (RuntimeException | LinkageError e) { failed(e); }
        });
        return START_NOT_STICKY;
    }

    // On Android 14+ the token cannot create a second display. Swap readers on the original display.
    private void configure(int index) {
        int width = Meter.WIDTH[index], height = Meter.HEIGHT[index];
        if (display != null) display.setSurface(null);
        releaseConsumer();
        Surface surface;
        if (useGl) {
            try {
                texture=new TextureReader(width,height,worker,this::textureFrame);
                surface=texture.surface;
            } catch (RuntimeException e) {
                if (backend!=0) throw e;
                useGl=false;
                Log.w(TAG,"EGL unavailable, retrying ImageReader",e);
                surface=setupReader(width,height);
            }
        } else {
            surface=setupReader(width,height);
        }
        if (display == null) {
            display = projection.createVirtualDisplay("Ambilight",width,height,dpi,
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,surface,null,worker);
            if (display == null) throw new IllegalStateException("Android refused a virtual display");
        } else {
            display.resize(width,height,dpi);
            display.setSurface(surface);
        }
        rgb = ByteBuffer.allocateDirect(width*height*3);
        previous = false;
        slow = 0;
        level = index;
        logAt = baseTime = lastSweep = SystemClock.elapsedRealtime();
        baseCpu = android.os.Process.getElapsedCpuTime();
        meter = new Meter(baseTime);
        if (reader!=null) {
            ImageReader current=reader;
            worker.post(() -> frame(current));
        }
    }

    private Surface setupReader(int width,int height) {
        reader=ImageReader.newInstance(width,height,PixelFormat.RGBA_8888,3);
        reader.setOnImageAvailableListener(this::frame,worker);
        return reader.getSurface();
    }

    // Reuse the same authorized display and alternate at most two RGBA readers.
    // A fresh surface can prompt a compositor update on a stationary launcher.
    // A silent reader is never polled again until an actual new sample arrives.
    // https://developer.android.com/reference/android/hardware/display/VirtualDisplay#setSurface(android.view.Surface)
    private void checkMenu() {
        menuScheduled=false;
        if (stopping || paused || reader==null || display==null || !Output.menuAllowed(this)) return;
        long delay=meter.menuDelay(SystemClock.elapsedRealtime());
        if (delay<0) return;
        if (delay>0) {
            menuScheduled=worker.postDelayed(menuCheck,delay);
            return;
        }
        try {
            if (!getSystemService(PowerManager.class).isInteractive() ||
                getSystemService(KeyguardManager.class).isDeviceLocked()) return;
            if (spare==null) {
                spare=ImageReader.newInstance(reader.getWidth(),reader.getHeight(),PixelFormat.RGBA_8888,3);
                spare.setOnImageAvailableListener(this::frame,worker);
            }
            // Never submit a leftover buffer from the spare reader's previous turn.
            Image pending=spare.acquireLatestImage();
            if (pending!=null) pending.close();
            if (stopping || !Output.menuAllowed(this)) return;
            display.setSurface(spare.getSurface());
            ImageReader previousReader=reader;
            reader=spare;
            spare=previousReader;
            meter.menuRequested();
        } catch (RuntimeException error) {
            // Optional refresh failure must not end a working sharing session.
            menuFailed=true;
            Log.w(TAG,"Menu refresh unavailable • "+error.getClass().getSimpleName());
        }
    }

    // The optional system detector shares this projection's grant, worker and route lifetime.
    // No zone callback may outlive a pause or claim a different player's priority.
    private void startZones() {
        if (trial || sweep || stopping || paused) return;
        // A cooperating player can supply video colors independently of projection.
        // Use the ordinary projection unless a fresh sequence of real grids arrives.
        if (backend==0 && playerZones==null) {
            playerZones=new PlayerZoneService.Endpoint(worker,colors -> {
                if (stopping || paused || playerZones==null) return;
                if (zones==null) zones=new ZoneGrid();
                zoneFrame(true,ZoneGrid.WIDTH,ZoneGrid.HEIGHT,colors);
            });
            return;
        }
        if (backend!=3 || zoneFailed || detector!=null || Build.VERSION.SDK_INT<36) return;
        zoneStarted=SystemClock.elapsedRealtime();
        zones=new ZoneGrid();
        try {
            detector=new ZoneReader(this,new ZoneReader.Sink() {
                @Override public void colors(boolean valid,int w,int h,int[] pixels) {
                    zoneFrame(valid,w,h,pixels);
                }
                @Override public void lost() { stopZones("Detector interrupted"); }
            });
            if (!detector.open(worker)) stopZones("Detector unavailable or busy");
        } catch (RuntimeException | LinkageError e) {
            stopZones("Android did not provide a detector");
        }
    }

    private void zoneFrame(boolean valid,int w,int h,int[] colors) {
        if (zones==null || paused || stopping) return;
        if (zones.accept(SystemClock.elapsedRealtime(),valid,w,h,colors) &&
                Output.videoZones(this,zones.rgb)) zones.submitted++;
    }

    private boolean usingZones(long now) {
        return zones!=null && zones.live(now);
    }

    private void stopZones(String reason) {
        if (reason!=null) {
            zoneFailed=true;
            zoneNote=reason+" • Using screen sharing";
        }
        zones=null;
        if (playerZones!=null) playerZones.close();
        playerZones=null;
        if (detector!=null && Build.VERSION.SDK_INT>=36) detector.close();
        detector=null;
    }

    private void releaseConsumer() {
        stopZones(null);
        worker.removeCallbacks(menuCheck);
        menuScheduled=menuFailed=false;
        if (spare!=null) { spare.setOnImageAvailableListener(null,null); spare.close(); spare=null; }
        if (reader!=null) { reader.setOnImageAvailableListener(null,null); reader.close(); reader=null; }
        if (texture!=null) { texture.close(); texture=null; }
    }

    private void textureFrame() {
        if (texture==null || stopping || paused) return;
        try {
            long t=System.nanoTime();
            if (texture.acquire() && meter.due(t,ceiling)) sample(t,texture.read(),Meter.WIDTH[level]*4,4);
        } catch (RuntimeException e) {
            if (++meter.errors==1) Log.w(TAG,"Cannot read EGL surface",e);
        }
    }

    private void sample(long t,ByteBuffer bytes,int row,int pixel) {
        int w=Meter.WIDTH[level], h=Meter.HEIGHT[level];
        int result=pack(bytes.position()==0 ? bytes : bytes.slice(),w,h,row,pixel,rgb,previous);
        if (result < 0) { meter.errors++; return; }
        // Apply this measured geometry only to a paired player's live input.
        // Keep diagnostics, the Sony and unpaired captures pixel-exact.
        if ((result & Meter.INDICATOR_ONLY)!=0 && (trial || sweep || !Output.menuAllowed(this)))
            result &= ~(Meter.INDICATOR_ONLY|Meter.FLAT_GRAY);
        previous=true;
        long now=SystemClock.elapsedRealtime();
        meter.accept(now,result,System.nanoTime()-t);
        if (!trial && !usingZones(now) && SignalState.classify(meter,now)==SignalState.STREAMING && Output.frame(rgb,w,h)) {
            meter.submitted();
            if (!menuScheduled && !menuFailed && reader!=null && !meter.dark &&
                    SignalState.canPause(keep,sweep,trial) && Output.menuAllowed(this)) {
                menuScheduled=worker.postDelayed(menuCheck,meter.menuDelay(now));
            }
        }
    }

    // Never wait for network I/O or JPEG encoding here. ImageReader discards obsolete buffers.
    private void frame(ImageReader sender) {
        if (sender != reader || stopping || paused) return;
        try (Image image = sender.acquireLatestImage()) {
            if (image == null) return;
            long t = System.nanoTime();
            if (!meter.due(t,ceiling)) return;
            if (image.getFormat()!=PixelFormat.RGBA_8888 || image.getWidth()!=sender.getWidth() ||
                    image.getHeight()!=sender.getHeight() || image.getPlanes().length<1) {
                meter.errors++; return;
            }
            Image.Plane plane = image.getPlanes()[0];
            sample(t,plane.getBuffer(),plane.getRowStride(),plane.getPixelStride());
        } catch (RuntimeException e) {
            if (++meter.errors == 1) Log.w(TAG,"Cannot read RGBA surface",e);
        }
    }

    // Keep fixed sweeps comparable. Adaptive mode reduces load only on measured pressure.
    private final Runnable monitor=this::tick;
    private void tick() {
        if (stopping || paused) return;
        try {
            long now = SystemClock.elapsedRealtime();
            long wall = Math.max(1,now-baseTime);
            double cpu = 100.0*(android.os.Process.getElapsedCpuTime()-baseCpu)/wall;
            String report = meter.report(level,now);
            String diagnostics = String.format(Locale.US,
                "%s  •  ≤%d/s  •  CPU %.1f%% of one core  •  native heap %d MiB",
                mode+(useGl?" / EGL "+texture.renderer:" / RGBA"),ceiling,cpu,Debug.getNativeHeapAllocatedSize()>>20);
            if (meter.menuRefreshes>0) diagnostics+="  •  "+meter.menuRefreshes+" menu refresh requests";
            if (meter.indicatorSamples>0) diagnostics+="  •  "+meter.indicatorSamples+" indicator-only samples";
            summary = meter.health(now)+"\n"+report+"\n"+diagnostics;
            if (detector!=null && zones!=null && zones.received==0 && now-zoneStarted>=5000)
                stopZones(zones.rejected>0 ? "Unsupported video grid" : "No video color data");
            if (zones!=null) {
                summary=(usingZones(now) ? (playerZones!=null ? "32×18 player zones" : "32×18 Android zones") : "Screen sharing • Waiting for changing zones")+
                    "    "+zones.received+" grids   "+zones.changed+" changed   "+zones.dark+" dark or isolated   "+
                    zones.rejected+" rejected   "+zones.submitted+" submitted\nProjection • "+summary;
            } else if (!zoneNote.isEmpty()) summary=zoneNote+"\n"+summary;
            if (trial) {
                long delay=20-(now-trialStarted)/1000;
                summary=delay>0 ? "Switch to unprotected HDMI now • "+delay+" s until test." :
                                  "Comparing local HDMI and Android counters. Sharing stops automatically.";
                Output.publish(this,true);
                worker.postDelayed(monitor,1000);
                return;
            }
            int state=SignalState.classify(meter,now);
            if (!usingZones(now) && state!=SignalState.STREAMING && !meter.waitingForTimeout(now)) Output.signal(state);
            Output.publish(this,true);
            if (!sweep && now-logAt>=4900) {
                Log.i(TAG,summary.replace('\n',' ')+"  "+Output.status().replace('\n',' '));
                logAt=now;
            }
            // Test the other consumer once on the same authorized display. Returning
            // to ImageReader also restores periodic refreshes for motionless menus.
            if (!usingZones(now) && !sweep && backend==0 && !useGl && !flatRetried && meter.retryFlatVideo(now)) {
                flatRetried=true;
                useGl=true;
                configure(level);
                testingTexture=useGl;
                startZones();
                Log.i(TAG,useGl ? "Flat video field, trying EGL" : "Keeping ImageReader after EGL setup failed");
            } else if (!usingZones(now) && testingTexture && wall>=3000 && !meter.textureHasPicture(now)) {
                testingTexture=useGl=false;
                configure(level);
                startZones();
                Log.i(TAG,"No usable EGL picture, returned to ImageReader");
            } else if (!usingZones(now) && (meter.acquired == 0 || meter.errors>=3) && wall > 3000 && !retried) {
                retried = true;
                testingTexture=false;
                if (backend==0) useGl=!useGl;
                configure(level);
                startZones();
                Log.w(TAG,"Reattached idle capture surface");
            } else if (sweep && now-lastSweep >= 15000) {
                String record = Dashboard.SOURCES[source]+"  "+report.replace('\n',' ')+"  "+diagnostics+"  "+Output.status().replace('\n',' ');
                history += record+"\n";
                Log.i(TAG,record);
                if (BuildConfig.FLAVOR.equals("probe")) getSharedPreferences("tv",0).edit().putString("history",history).apply();
                if (level == 4) { finish("Sweep finished. View results below."); return; }
                retried = false;
                configure(level+1);
            } else if (!sweep) {
                // A hidden video layer can become visible again as soon as the user changes inputs.
                if (automatic && !usingZones(now) && wall > 3000 && state==SignalState.STREAMING) {
                    boolean busy = cpu > 115 || meter.processingNs / Math.max(1,meter.acquired) > 6500000;
                    slow = busy ? slow + 1 : 0;
                    if (slow >= 3 && level > 0) { configure(level-1); startZones(); mode = "Reduced load"; }
                    else if (slow >= 3) { ceiling = 30; mode = "Reduced load"; }
                }
            }
            worker.postDelayed(monitor,1000);
        } catch (RuntimeException e) { failed(e); }
    }

    private void failed(Throwable e) {
        Log.e(TAG,"Capture failed",e);
        finish("Capture unavailable • "+e.getClass().getSimpleName()+". Stop other sharing and try again.");
    }

    private void finish(String reason) {
        summary = reason;
        stopSelf();
    }

    @Override public void onDestroy() {
        stopping = true;
        screen.close();
        worker.post(() -> {
            if (projection != null) projection.unregisterCallback(callback);
            if (display != null) display.release();
            releaseConsumer();
            if (projection != null) projection.stop();
            rgb = null;
            active = false;
            Output.stop(this,keep);
            thread.quitSafely();
        });
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
