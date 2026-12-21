package info.dustinreed.ambilight;

import org.junit.Test;
import static org.junit.Assert.*;

public final class ZoneGridTest {
    private final ZoneGrid grid=new ZoneGrid();
    private final int[] colors=new int[32*18];
    private boolean sample(long now) { return grid.accept(now,true,32,18,colors); }

    @Test public void packedRgbAndOrder() {
        colors[0]=0xff0000;
        colors[31]=0x00ff00;
        colors[32]=0x0000ff;
        colors[575]=0x12a076;
        assertFalse(sample(100));
        assertFalse(sample(120));
        colors[1]=0xff4400;
        assertTrue(sample(150));
        assertTrue(grid.rgb.isDirect());
        assertEquals(0,grid.rgb.position());
        assertEquals(1728,grid.rgb.capacity());
        assertEquals(255,grid.rgb.get(0)&255);
        assertEquals(0,grid.rgb.get(2)&255);
        assertEquals(255,grid.rgb.get(31*3+1)&255);
        assertEquals(255,grid.rgb.get(32*3+2)&255);
        assertEquals(0x12,grid.rgb.get(1725)&255);
        assertEquals(0xa0,grid.rgb.get(1726)&255);
        assertEquals(0x76,grid.rgb.get(1727)&255);
        assertEquals(1,grid.changed);
    }

    @Test public void rejectsMalformedAndNonVideoMetadata() {
        assertFalse(grid.accept(1,false,32,18,colors));
        assertFalse(grid.accept(2,true,18,32,colors));
        assertFalse(grid.accept(3,true,32,18,null));
        assertFalse(grid.accept(4,true,32,18,new int[575]));
        assertFalse(grid.accept(5,true,32,18,new int[577]));
        assertEquals(5,grid.rejected);
        assertEquals(0,grid.received);
    }

    @Test public void staleOrInterruptedRequiresFreshChanges() {
        colors[0]=colors[1]=0x004477;
        assertFalse(sample(10));
        colors[5]=0x55;
        assertTrue(sample(20));
        assertTrue(sample(700));
        assertTrue(grid.live(769));
        assertFalse(grid.live(770));
        colors[5]=0x11;
        assertFalse(sample(770));
        colors[5]=0x22;
        assertTrue(sample(780));
        grid.reset();
        assertFalse(grid.live(780));
        colors[5]=0x33;
        assertFalse(sample(790));
    }

    @Test public void blackOrIsolatedLightCannotDriveOutput() {
        assertFalse(sample(0));
        colors[31]=0xffffff;
        assertFalse(sample(10));
        colors[31]=0xaabbcc;
        colors[12]=0x030303;
        assertFalse(sample(20));
        assertEquals(3,grid.dark);
        colors[12]=0x555555;
        assertFalse(sample(30));
        colors[12]=0x555556;
        assertTrue(sample(40));
        colors[12]=0;
        assertFalse(sample(50));
        assertFalse(grid.live(51));
    }
}
