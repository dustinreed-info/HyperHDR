package info.dustinreed.ambilight;

import android.content.*;
import android.graphics.ImageFormat;
import android.media.*;
import android.os.*;
import android.util.Log;
import java.io.*;
import java.nio.ByteBuffer;
import java.util.function.LongSupplier;

/** Decodes a small SDR copy of a film out of sight and sends its colors in step with the visible player.
 * Android keeps a hardware video layer out of screen sharing, so the visible picture itself cannot be read.
 * https://developer.android.com/reference/android/media/MediaCodec
 */
final class CompanionZones implements ServiceConnection,AutoCloseable {
    private static final long LATE_US=60_000, JUMP_US=1_000_000, REPEAT_NS=200_000_000L;
    private final Context context;
    private final File file;
    private final LongSupplier position;
    private final Thread worker=new Thread(this::run,"CompanionZones");
    private final int[] colors=new int[ZoneSamples.COUNT];
    private volatile IPlayerZones output;
    private volatile boolean closed;
    private boolean bound, filled;
    private long sentAt;
    private int sent, refused, late, seeks;
    private long offTotal, offWorst;

    /** @param position film position in microseconds, or a negative value while it is unknown */
    CompanionZones(Context context,File file,LongSupplier position) {
        this.context=context;
        this.file=file;
        this.position=position;
        try {
            bound=context.bindService(new Intent(context,PlayerZoneService.class),this,Context.BIND_AUTO_CREATE);
        } catch (RuntimeException ignored) { }
        worker.start();
    }

    @Override public void onServiceConnected(ComponentName name,IBinder service) {
        if (!closed) output=IPlayerZones.Stub.asInterface(service);
    }
    @Override public void onServiceDisconnected(ComponentName name) { output=null; }

    // A software decoder leaves the hardware decoders to the visible film.
    private static MediaCodec decoder(MediaFormat format) throws IOException {
        String mime=format.getString(MediaFormat.KEY_MIME);
        if (Build.VERSION.SDK_INT>=29) for (MediaCodecInfo info:new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos())
            if (!info.isEncoder() && info.isSoftwareOnly())
                for (String type:info.getSupportedTypes()) if (type.equalsIgnoreCase(mime)) return MediaCodec.createByCodecName(info.getName());
        return MediaCodec.createDecoderByType(mime);
    }

    private void run() {
        MediaExtractor input=new MediaExtractor();
        MediaCodec codec=null;
        try (FileInputStream data=new FileInputStream(file)) {
            input.setDataSource(data.getFD());
            MediaFormat format=null;
            for (int i=0;i<input.getTrackCount() && format==null;i++) {
                MediaFormat track=input.getTrackFormat(i);
                if (String.valueOf(track.getString(MediaFormat.KEY_MIME)).startsWith("video/")) { input.selectTrack(i); format=track; }
            }
            if (format==null) throw new IOException("No video track");
            codec=decoder(format);
            format.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
            codec.configure(format,null,null,0);
            codec.start();
            decode(input,codec);
        } catch (IOException | RuntimeException error) {
            if (!closed) Log.w(Capture.TAG,"Small copy unavailable",error);
        } finally {
            if (codec!=null) codec.release();
            input.release();
            Log.i(Capture.TAG,"Small copy • "+sent+" sent, "+refused+" refused, "+late+" late, "+seeks+" seeks, average offset "+
                (sent==0?0:offTotal/sent/1000)+" ms, worst "+offWorst/1000+" ms");
        }
    }

    private void decode(MediaExtractor input,MediaCodec codec) {
        MediaCodec.BufferInfo info=new MediaCodec.BufferInfo();
        boolean ended=false;
        while (!closed) {
            if (!ended) {
                int in=codec.dequeueInputBuffer(0);
                if (in>=0) {
                    int size=input.readSampleData(codec.getInputBuffer(in),0);
                    ended=size<0;
                    if (ended) codec.queueInputBuffer(in,0,0,0,MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                    else { codec.queueInputBuffer(in,0,size,input.getSampleTime(),0); input.advance(); }
                }
            }
            int out=codec.dequeueOutputBuffer(info,5000);
            if (out<0) { repeat(); continue; }
            if (info.size==0) { codec.releaseOutputBuffer(out,false); continue; }
            long film;
            // Hold this picture until the film reaches it. A pause keeps the last colors alive.
            while (!closed && ((film=position.getAsLong())<0 || info.presentationTimeUs-film>2000) &&
                    (film<0 || info.presentationTimeUs-film<JUMP_US)) {
                repeat();
                SystemClock.sleep(film<0 ? 10 : Math.max(1,Math.min(10,(info.presentationTimeUs-film)/1000)));
            }
            film=position.getAsLong();
            long offset=film-info.presentationTimeUs;
            if (!closed && Math.abs(offset)>=JUMP_US) {
                codec.releaseOutputBuffer(out,false);
                codec.flush();
                input.seekTo(Math.max(0,film),MediaExtractor.SEEK_TO_PREVIOUS_SYNC);
                ended=false;
                seeks++;
                continue;
            }
            if (!closed && offset<=LATE_US) {
                try (Image image=codec.getOutputImage(out)) {
                    if (image!=null && image.getFormat()==ImageFormat.YUV_420_888) {
                        Image.Plane[] p=image.getPlanes();
                        CompanionColors.read(p[0].getBuffer(),p[0].getRowStride(),p[0].getPixelStride(),p[1].getBuffer(),p[2].getBuffer(),
                            p[1].getRowStride(),p[1].getPixelStride(),image.getWidth(),image.getHeight(),colors);
                        filled=true;
                        if (send()) { offTotal+=Math.abs(offset); offWorst=Math.max(offWorst,Math.abs(offset)); }
                    }
                }
            } else late++;
            codec.releaseOutputBuffer(out,false);
        }
    }

    private void repeat() {
        if (filled && SystemClock.elapsedRealtimeNanos()-sentAt>REPEAT_NS) send();
    }

    private boolean send() {
        IPlayerZones target=output;
        sentAt=SystemClock.elapsedRealtimeNanos();
        try {
            if (target!=null && target.submit(sentAt,colors)) { sent++; return true; }
        } catch (RemoteException | RuntimeException ignored) { /* The controller may be restarting. */ }
        refused++;
        return false;
    }

    @Override public void close() {
        if (closed) return;
        closed=true;
        output=null;
        if (bound) context.unbindService(this);
    }
}
