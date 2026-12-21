package info.dustinreed.ambilight;

import java.util.Arrays;
import org.junit.Test;
import static org.junit.Assert.*;

public final class ZoneSamplesTest {
    private final int[] colors=new int[ZoneSamples.COUNT];
    private final int[] pixels=new int[ZoneSamples.WIDTH*ZoneSamples.HEIGHT];

    @Test public void rejectsWrongPacketShapeAndColorFormat() {
        assertFalse(ZoneSamples.valid(null,20,8,15,30));
        assertFalse(ZoneSamples.valid(new int[575],20,8,15,30));
        assertFalse(ZoneSamples.valid(new int[577],20,8,15,30));
        colors[575]=0xff112233;
        assertFalse(ZoneSamples.valid(colors,20,8,15,30));
        colors[575]=0xffffff;
        assertTrue(ZoneSamples.valid(colors,20,8,15,30));
    }

    @Test public void rejectsLateDuplicateFutureAndPreviousRoute() {
        assertFalse(ZoneSamples.valid(colors,6,8,0,20));
        assertFalse(ZoneSamples.valid(colors,21,8,10,20));
        assertFalse(ZoneSamples.valid(colors,10,8,10,20));
        assertFalse(ZoneSamples.valid(colors,9,8,10,20));
        assertFalse(ZoneSamples.valid(colors,0,0,0,1));
        assertFalse(ZoneSamples.valid(colors,13,8,10,150000014L));
        assertTrue(ZoneSamples.valid(colors,13,8,10,150000013L));
    }

    @Test public void correctRgbAveragesAndOrientation() {
        Arrays.fill(pixels,0xff000000);
        pixels[0]=0xffff0000;
        pixels[127]=0xff00ff00;
        pixels[pixels.length-1]=0xff0000ff;
        for (int y=4;y<8;y++) for (int x=0;x<4;x++) pixels[y*128+x]=0xffa83917;
        ZoneSamples.reduce(pixels,colors);
        assertEquals(0x0f0000,colors[0]);
        assertEquals(0x000f00,colors[31]);
        assertEquals(0xa83917,colors[32]);
        assertEquals(0x00000f,colors[575]);
        assertEquals(4,Arrays.stream(colors).filter(c -> c!=0).count());
    }

    @Test public void coloredFramesQualifyAndExpire() {
        ZoneGrid grid=new ZoneGrid();
        for (int i=0;i<8;i++) {
            Arrays.fill(pixels,0xff803000+i);
            ZoneSamples.reduce(pixels,colors);
            assertEquals(i!=0,grid.accept(i*50L,true,32,18,colors));
        }
        assertEquals(7,grid.changed);
        assertFalse(grid.live(1100));
    }
}
