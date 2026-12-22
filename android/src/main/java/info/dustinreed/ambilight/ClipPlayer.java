package info.dustinreed.ambilight;

import android.app.*;
import android.graphics.*;
import android.media.*;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.util.*;

/** Play an unprotected local clip through a TextureView, so the visible video joins the UI layer.
 * A clip with a small copy next to it, film.mp4 and film.lights.mp4, keeps its own hardware layer and
 * HDR format instead. The lights then follow the copy, without screen sharing. */
final class ClipPlayer implements TextureView.SurfaceTextureListener, SurfaceHolder.Callback {
    private static final String COPY=".lights.mp4";
    private final Dialog dialog;
    private final View view;
    private final File file, copy;
    private CompanionZones companion;
    private MediaPlayer player;
    private Surface surface;
    private LocalVideoZones zones;
    private volatile boolean ready;

    static void choose(Activity page) {
        File dir=page.getExternalFilesDir(Environment.DIRECTORY_MOVIES);
        File[] clips=dir==null ? null : dir.listFiles(f -> f.isFile() && f.getName().toLowerCase(Locale.ROOT).endsWith(".mp4") &&
            !f.getName().endsWith(COPY));
        AlertDialog.Builder menu=new AlertDialog.Builder(page).setTitle("Local MP4");
        if (clips==null || clips.length==0) {
            menu.setMessage("Add an unprotected MP4 to the app’s Movies folder.\n"+dir+"\n\nTexture playback can change HDR appearance. Use Back to exit.").setPositiveButton("Close",null);
        } else {
            Arrays.sort(clips);
            String[] names=new String[clips.length];
            for(int i=0;i<names.length;i++) names[i]=clips[i].getName()+(copy(clips[i]).isFile()?"  •  original picture, lights from small copy":"  •  texture playback");
            menu.setItems(names,(d,i) -> new ClipPlayer(page,clips[i]));
        }
        menu.show();
    }

    private static File copy(File clip) {
        String name=clip.getName();
        return new File(clip.getParentFile(),name.substring(0,name.length()-4)+COPY);
    }

    private ClipPlayer(Activity page,File clip) {
        file=clip;
        copy=copy(clip);
        dialog=new Dialog(page,android.R.style.Theme_Material_NoActionBar_Fullscreen);
        FrameLayout box=new FrameLayout(page);
        box.setBackgroundColor(Color.BLACK);
        view=copy.isFile() ? new SurfaceView(page) : new TextureView(page);
        view.setKeepScreenOn(true);
        box.addView(view,new FrameLayout.LayoutParams(-1,-1,Gravity.CENTER));
        if (view instanceof SurfaceView video) video.getHolder().addCallback(this);
        else ((TextureView)view).setSurfaceTextureListener(this);
        dialog.setContentView(box);
        dialog.setOnDismissListener(d -> release());
        dialog.setOnKeyListener((d,key,event) -> {
            if (key!=KeyEvent.KEYCODE_DPAD_CENTER && key!=KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE && key!=KeyEvent.KEYCODE_ENTER) return false;
            if (ready && event.getAction()==KeyEvent.ACTION_DOWN && event.getRepeatCount()==0) {
                if (player.isPlaying()) player.pause(); else player.start();
            }
            return true;
        });
        dialog.show();
    }

    private void error() {
        Toast.makeText(view.getContext(),"This clip could not play.",Toast.LENGTH_LONG).show();
        dialog.dismiss();
    }

    @Override public void onSurfaceTextureAvailable(SurfaceTexture t,int w,int h) {
        surface=new Surface(t);
        zones=new LocalVideoZones(view.getContext(),surface);
        play(surface,w,h);
    }

    @Override public void surfaceCreated(SurfaceHolder holder) {
        android.graphics.Rect box=holder.getSurfaceFrame();
        play(holder.getSurface(),box.width(),box.height());
        if (player!=null) companion=new CompanionZones(view.getContext(),copy,this::position);
    }
    @Override public void surfaceChanged(SurfaceHolder holder,int format,int w,int h) {}
    @Override public void surfaceDestroyed(SurfaceHolder holder) { release(); }

    // Film time in microseconds. The timestamp is anchored to the clock, so it stays exact between updates.
    private synchronized long position() {
        if (!ready || player==null) return -1;
        try {
            MediaTimestamp t=player.getTimestamp();
            return t==null ? player.getCurrentPosition()*1000L :
                t.getAnchorMediaTimeUs()+(long)((System.nanoTime()-t.getAnchorSystemNanoTime())/1000*t.getMediaClockRate());
        } catch (IllegalStateException e) { return -1; }
    }

    private void play(Surface target,int w,int h) {
        player=new MediaPlayer();
        player.setSurface(target);
        player.setOnPreparedListener(mp -> {
            if (mp!=player) return;
            int x=mp.getVideoWidth(),y=mp.getVideoHeight();
            if (x<=0 || y<=0) { error(); return; }
            float scale=Math.min((float)w/x,(float)h/y);
            view.setLayoutParams(new FrameLayout.LayoutParams(Math.round(x*scale),Math.round(y*scale),Gravity.CENTER));
            ready=true;
            mp.start();
        });
        player.setOnErrorListener((mp,what,extra) -> { error(); return true; });
        player.setOnCompletionListener(mp -> dialog.dismiss());
        try (FileInputStream data=new FileInputStream(file)) {
            player.setDataSource(data.getFD());
            player.prepareAsync();
        } catch (IOException | RuntimeException e) { error(); }
    }

    private synchronized void release() {
        ready=false;
        if (companion!=null) { companion.close(); companion=null; }
        if (zones!=null) { zones.close(); zones=null; }
        if (player!=null) { player.release(); player=null; }
        if (surface!=null) { surface.release(); surface=null; }
    }

    @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture t) { release(); return true; }
    @Override public void onSurfaceTextureSizeChanged(SurfaceTexture t,int w,int h) {}
    @Override public void onSurfaceTextureUpdated(SurfaceTexture t) {
        if (ready && zones!=null) zones.updated();
    }
}
