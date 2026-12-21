package info.dustinreed.ambilight;

import java.io.*;

/** Compute model grids from local 640×360 RGB traces and check the adapter byte for byte.
 * This does not model a specific TV's tone mapping, zone packing or vendor detector.
 */
public final class ZoneReplay {
    private static final int WIDTH=640, HEIGHT=360;
    private static final int STEP=20;

    private static void replay(String file) throws IOException {
        byte[] frame=new byte[WIDTH*HEIGHT*3];
        int[] colors=new int[ZoneGrid.WIDTH*ZoneGrid.HEIGHT];
        ZoneGrid grid=new ZoneGrid();
        int count=0,live=0;
        try (InputStream in=new BufferedInputStream(new FileInputStream(file))) {
            while (true) {
                int read=in.readNBytes(frame,0,frame.length);
                if (read==0) break;
                if (read!=frame.length) throw new EOFException("Partial RGB frame");
                for (int i=0;i<colors.length;i++) {
                    int r=0,g=0,b=0;
                    for (int y=0;y<STEP;y++) {
                        int j=3*((i/ZoneGrid.WIDTH*STEP+y)*WIDTH+i%ZoneGrid.WIDTH*STEP);
                        for (int x=0;x<STEP;x++) {
                            r+=frame[j++]&255;
                            g+=frame[j++]&255;
                            b+=frame[j++]&255;
                        }
                    }
                    int area=STEP*STEP;
                    colors[i]=(r/area<<16)|(g/area<<8)|(b/area);
                }
                if (grid.accept(count*100L,true,ZoneGrid.WIDTH,ZoneGrid.HEIGHT,colors)) live++;
                for (int i=0;i<colors.length;i++) {
                    int actual=((grid.rgb.get(3*i)&255)<<16)|((grid.rgb.get(3*i+1)&255)<<8)|(grid.rgb.get(3*i+2)&255);
                    if (actual!=colors[i]) throw new AssertionError("RGB order or position mismatch");
                }
                count++;
            }
        }
        if (count!=390 || grid.received!=count || grid.rejected!=0 || live==0)
            throw new AssertionError("Expected one 390-frame Afterglow trace and changing grids");
        System.out.printf("%d model grids, %d zones checked, %d changing, %d dark or isolated, %d eligible%n",
            count,count*colors.length,grid.changed,grid.dark,live);
    }

    public static void main(String[] args) throws IOException {
        if (args.length!=2) throw new IllegalArgumentException("Expected SDR.rgb HDR10.rgb");
        for (String file:args) replay(file);
    }
}
