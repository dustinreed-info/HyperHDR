package info.dustinreed.ambilight;

import static org.junit.Assert.*;
import java.nio.ByteBuffer;
import org.junit.Test;

public class CompanionColorsTest {
    // Left and right half in one color each, with padded rows as hardware decoders use them.
    private static int[] halves(int width,int height,int cStep,int[] left,int[] right) {
        int row=width+24, cRow=(width/2)*cStep+16;
        ByteBuffer y=ByteBuffer.allocate(row*height), u=ByteBuffer.allocate(cRow*height/2+2), v=ByteBuffer.allocate(cRow*height/2+2);
        for (int j=0;j<height;j++) for (int i=0;i<width;i++) {
            int[] c=i<width/2 ? left : right;
            y.put(j*row+i,(byte)c[0]);
            u.put(j/2*cRow+i/2*cStep,(byte)c[1]);
            v.put(j/2*cRow+i/2*cStep,(byte)c[2]);
        }
        int[] colors=new int[ZoneSamples.COUNT];
        CompanionColors.read(y,row,1,u,v,cRow,cStep,width,height,colors);
        return colors;
    }

    private static void near(int expected,int actual) {
        for (int shift=0;shift<24;shift+=8)
            assertTrue(Integer.toHexString(expected)+" "+Integer.toHexString(actual),Math.abs((expected>>shift&255)-(actual>>shift&255))<=2);
    }

    // BT.709 limited range values from ITU-R BT.709, 8 bit.
    @Test public void primariesAndSides() {
        int[] red={63,102,240}, green={173,42,26}, blue={32,240,118}, white={235,128,128}, black={16,128,128};
        for (int step=1;step<=2;step++) for (int[] size:new int[][]{{640,360},{640,352},{426,240}}) {
            int[] a=halves(size[0],size[1],step,red,blue), b=halves(size[0],size[1],step,green,white), c=halves(size[0],size[1],step,black,black);
            for (int zone=0;zone<ZoneSamples.COUNT;zone++) {
                boolean first=zone%ZoneGrid.WIDTH<ZoneGrid.WIDTH/2;
                near(first ? 0xff0000 : 0x0000ff,a[zone]);
                near(first ? 0x00ff00 : 0xffffff,b[zone]);
                assertEquals(0,c[zone]);
            }
        }
    }
}
