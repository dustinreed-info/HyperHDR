package info.dustinreed.ambilight;

import android.app.KeyguardManager;
import android.os.*;
import android.util.Log;
import java.util.Locale;

/** The worker is owned by the controller. It does not hold or recreate an Android projection. */
final class SonySource {
    private final Controller service;
    private final HandlerThread thread=new HandlerThread("SonyHdmi",android.os.Process.THREAD_PRIORITY_BACKGROUND);
    private final Handler worker;
    private final SonyImages decoder=new SonyImages();
    private HdmiSession session;
    private volatile int generation;
    private volatile boolean closed;
    private int status=-1, interval=65;
    private String note="";
    private long started, lastReport;
    private Meter meter;
    private final DisplayMonitor display;

    SonySource(Controller owner) {
        service=owner;
        thread.start();
        worker=new Handler(thread.getLooper());
        display=new DisplayMonitor(owner,this::change);
        display.start();
    }

    private boolean awake() {
        return service.getSystemService(PowerManager.class).isInteractive()
            && !service.getSystemService(KeyguardManager.class).isDeviceLocked();
    }

    // Invalidate outstanding HTTP responses before clearing the LED input. All transitions start on main.
    private synchronized void change(boolean ready) {
        int cycle=++generation;
        worker.removeCallbacksAndMessages(null);
        boolean pause=!ready;
        set(pause ? SignalState.PAUSED : SignalState.HDMI_WAIT,pause ? "Paused during standby" : "Checking HDMI 2");
        worker.post(() -> {
            reset();
            if (!pause && cycle==generation && !closed) new Reader(cycle).run();
        });
    }

    synchronized void close() {
        closed=true;
        ++generation;
        display.close();
        worker.removeCallbacksAndMessages(null);
        worker.post(() -> { reset(); session=null; });
        thread.quitSafely();
        Output.sonyState(service,SignalState.IDLE,"");
    }

    private void reset() {
        decoder.release();
        meter=null;
        interval=65;
    }

    private void set(int next,String message) {
        if (next!=SignalState.HDMI_LIVE && (status!=next || !note.equals(message)))
            Log.i(Capture.TAG,"Sony HDMI 2 • "+message);
        status=next;
        note=message;
        Output.sonyState(service,next,message);
    }

    private final class Reader implements Runnable,HdmiSession.Target {
        private final int cycle;
        private long before;
        Reader(int token) { cycle=token; }
        public boolean current() { return !closed && cycle==generation && awake(); }

        @Override public void run() {
            if (!current()) return;
            if (session==null) {
                try { session=new HdmiSession(new SonyApi(),SonyKey.read(service)); }
                catch (Exception e) {
                    state(SignalState.HDMI_DENIED,"Key unavailable • Replace it on the TV");
                    return;
                }
            }
            before=SystemClock.elapsedRealtime();
            int delay;
            try { delay=session.next(this); }
            catch (RuntimeException e) {
                state(SignalState.HDMI_DENIED,"Unexpected Sony response • Retry on the TV");
                return;
            }
            if (delay==HdmiSession.STOP || !current()) return;
            // At most 30 requests/s. Reserve CPU time for TV playback after each sequential sample.
            if (delay==HdmiSession.FRAME) {
                long cost=SystemClock.elapsedRealtime()-before;
                interval=(int)Math.min(1000,Math.max(34,(interval*7+cost*2)/8));
                delay=(int)Math.max(12,interval-cost);
            }
            worker.postDelayed(this,delay);
        }

        public void state(int next,String message) {
            synchronized (SonySource.this) {
                if (!current()) return;
                if (meter!=null) reset();
                if (status!=next || !note.equals(message)) set(next,message);
            }
        }

        public void image(byte[] jpeg) throws SonyApi.Refusal {
            int flags=decoder.read(jpeg);
            long now=SystemClock.elapsedRealtime();
            if (now-before>=1200) {
                state(SignalState.HDMI_RETRY,"Late "+decoder.width+"×"+decoder.height+" HDMI picture after "+(now-before)+" ms • "+
                    ((flags&2)!=0?"dark":"visible")+" • discarded");
                interval=1000;
                return;
            }
            synchronized (SonySource.this) {
                if (!current()) return;
                if (meter==null) {
                    started=lastReport=now;
                    meter=new Meter(now);
                }
                meter.accept(now,flags,(now-before)*1000000);
                if (SignalState.classify(meter,now)==SignalState.DARK) {
                    if (status!=SignalState.HDMI_DARK) set(SignalState.HDMI_DARK,"No visible HDMI picture");
                    interval=500;
                    return;
                }
                if (status!=SignalState.HDMI_LIVE) set(SignalState.HDMI_LIVE,"Receiving HDMI 2 pictures");
                if (Output.sonyFrame(decoder.rgb,decoder.width,decoder.height)) meter.delivered++;
                if (now-lastReport>=5000) {
                    lastReport=now;
                    String summary=String.format(Locale.US,
                        "%d×%d • %.1f read/s • %d JPEGs • %d identical • %d dark • %d submitted • %.1f ms mean",
                        decoder.width,decoder.height,1000.*meter.acquired/Math.max(1,now-started),
                        meter.acquired,meter.repeats,meter.black,meter.delivered,meter.processingNs/1e6/meter.acquired);
                    Log.i(Capture.TAG,"Sony HDMI 2 "+summary);
                    set(status,summary);
                }
            }
        }
    }
}
