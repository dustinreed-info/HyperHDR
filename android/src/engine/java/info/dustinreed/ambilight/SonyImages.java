package info.dustinreed.ambilight;

import android.graphics.*;
import java.nio.ByteBuffer;

/** Decode only bounded Sony JPEGs. The projection adapter already handles RGBA rows and NEON. */
final class SonyImages {
    private final BitmapFactory.Options options=new BitmapFactory.Options();
    private ByteBuffer rgba;
    private Bitmap bitmap;
    ByteBuffer rgb;
    int width,height;
    boolean previous;

    int read(byte[] jpeg) throws SonyApi.Refusal {
        if (jpeg==null || jpeg.length<4 || jpeg.length>SonyApi.LIMIT)
            throw new SonyApi.Refusal("Invalid HDMI JPEG size.");
        options.inBitmap=null;
        options.inJustDecodeBounds=true;
        options.inSampleSize=1;
        BitmapFactory.decodeByteArray(jpeg,0,jpeg.length,options);
        int w=options.outWidth, h=options.outHeight;
        if (!"image/jpeg".equals(options.outMimeType) || w<2 || w>1920 || h<2 || h>1080)
            throw new SonyApi.Refusal("Unexpected HDMI image format.");
        int scale=1;
        while ((w+scale-1)/scale>768 || (h+scale-1)/scale>432) scale*=2;
        options.inJustDecodeBounds=false;
        options.inSampleSize=scale;
        options.inPreferredConfig=Bitmap.Config.ARGB_8888;
        options.inMutable=true;
        if (bitmap!=null && bitmap.getWidth()==(w+scale-1)/scale && bitmap.getHeight()==(h+scale-1)/scale)
            options.inBitmap=bitmap;
        else release();
        bitmap=BitmapFactory.decodeByteArray(jpeg,0,jpeg.length,options);
        if (bitmap==null || bitmap.getConfig()!=Bitmap.Config.ARGB_8888 ||
                bitmap.getWidth()<2 || bitmap.getHeight()<2 || bitmap.getWidth()>768 || bitmap.getHeight()>432)
            throw new SonyApi.Refusal("Unsupported HDMI image.");
        width=bitmap.getWidth();
        height=bitmap.getHeight();
        int bytes=bitmap.getByteCount();
        if (rgba==null || rgba.capacity()!=bytes) rgba=ByteBuffer.allocateDirect(bytes);
        if (rgb==null || rgb.capacity()!=width*height*3) {
            rgb=ByteBuffer.allocateDirect(width*height*3);
            previous=false;
        }
        rgba.clear();
        bitmap.copyPixelsToBuffer(rgba);
        rgba.flip();
        int flags=Capture.pack(rgba,width,height,bitmap.getRowBytes(),4,rgb,previous);
        if (flags<0) throw new SonyApi.Refusal("Unusable HDMI image buffer.");
        previous=true;
        return flags;
    }

    void release() {
        if (bitmap!=null) bitmap.recycle();
        bitmap=null;
        options.inBitmap=null;
        rgba=rgb=null;
        previous=false;
    }
}
