package info.dustinreed.ambilight;

import java.nio.ByteBuffer;

/** Averages a limited range BT.709 4:2:0 picture into the 32 x 18 color grid. No framework dependencies. */
final class CompanionColors {
    private static final int SAMPLES=4;

    static void read(ByteBuffer y,int yRow,int yStep,ByteBuffer u,ByteBuffer v,int cRow,int cStep,int width,int height,int[] colors) {
        if (width<2 || height<2 || colors.length!=ZoneSamples.COUNT) throw new IllegalArgumentException();
        int across=ZoneGrid.WIDTH*SAMPLES, down=ZoneGrid.HEIGHT*SAMPLES, n=SAMPLES*SAMPLES;
        for (int zone=0;zone<colors.length;zone++) {
            int left=zone%ZoneGrid.WIDTH*SAMPLES, top=zone/ZoneGrid.WIDTH*SAMPLES, sumY=0, sumU=0, sumV=0;
            for (int r=0;r<SAMPLES;r++) {
                int py=(2*(top+r)+1)*height/(2*down);
                for (int c=0;c<SAMPLES;c++) {
                    int px=(2*(left+c)+1)*width/(2*across), chroma=py/2*cRow+px/2*cStep;
                    sumY+=y.get(py*yRow+px*yStep)&255;
                    sumU+=u.get(chroma)&255;
                    sumV+=v.get(chroma)&255;
                }
            }
            float l=1.164384f*((float)sumY/n-16), cb=(float)sumU/n-128, cr=(float)sumV/n-128;
            colors[zone]=clip(l+1.792741f*cr)<<16 | clip(l-.213249f*cb-.532909f*cr)<<8 | clip(l+2.112402f*cb);
        }
    }

    private static int clip(float value) { return Math.max(0,Math.min(255,Math.round(value))); }
}
