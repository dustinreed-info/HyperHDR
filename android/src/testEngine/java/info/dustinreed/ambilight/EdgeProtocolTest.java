package info.dustinreed.ambilight;

import org.junit.Test;
import java.net.InetAddress;
import java.util.Arrays;
import static org.junit.Assert.*;
import static info.dustinreed.ambilight.EdgeProtocol.*;

public class EdgeProtocolTest {
    private static final String HOST="192.168.7.2";
    private final EdgeProtocol dream=new EdgeProtocol(DREAM,HOST,1), rgb=new EdgeProtocol(DRGB,HOST,0);
    private static final byte[] STREAM=java.util.HexFormat.of().parseHex(
        "fc2901110316000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122230b");

    private int packet(EdgeProtocol input,byte[] b,long now) {
        return input.receive(input.peer,input.port,b,b.length,now);
    }
    private int red(EdgeProtocol input,int x,int y) {
        return input.grid.get((y*WIDTH+x)*3)&255;
    }

    @Test public void documentedModeAndDiscoveryCrc() {
        assertEquals(0xc6,checksum(new byte[]{-4,6,1,33,3,1,0},7)&255);
        assertEquals(0x2a,checksum(new byte[]{-4,5,-1,48,1,10},6)&255);
    }

    @Test public void acceptOnlyPrivateLiteralSender() {
        for (String ip:new String[]{"localhost","10.0.0.1.example","192.168.0.1:4","10.0.0.01","10.256.0.1",
            "::1","127.0.0.1","0.0.0.0","172.32.0.1","10.0.0.255","192.168.1.0","8.8.8.8","invalid"})
            assertThrows(IllegalArgumentException.class,()->new EdgeProtocol(DREAM,ip,1));
        new EdgeProtocol(DREAM,"172.31.1.1",254);
        new EdgeProtocol(DRGB,"10.0.0.1",0);
        assertThrows(IllegalArgumentException.class,()->new EdgeProtocol(DREAM,HOST,255));
        assertThrows(IllegalArgumentException.class,()->new EdgeProtocol(8000,HOST,1));
    }

    @Test public void unicastReplyRateAndSource() throws Exception {
        byte[] query={-4,5,1,48,1,12,-1};
        assertEquals(DROP,dream.receive(InetAddress.getByName("192.168.7.3"),DREAM,query,7,0));
        assertEquals(DROP,dream.receive(dream.peer,7777,query,7,0));
        assertEquals(DROP,packet(new EdgeProtocol(DREAM,HOST,2),query,0));
        assertEquals(SUBSCRIBE,packet(dream,query,0));
        assertArrayEquals(new byte[]{-4,6,1,17,1,12,1,87},dream.reply);
        assertEquals(DROP,packet(dream,dream.reply,5000));
        assertEquals(SKIP,packet(dream,query,999));
        assertEquals(SUBSCRIBE,packet(dream,new byte[]{-4,6,1,48,1,12,1,-113},1000));
    }

    @Test public void rejectEverySingleBitErrorAndEveryShortRead() {
        for (int bit=0;bit<STREAM.length*8;bit++) {
            byte[] corrupt=STREAM.clone();
            corrupt[bit/8]^=1<<(bit%8);
            assertEquals(DROP,packet(dream,corrupt,0));
        }
        for (int i=0;i<STREAM.length;i++)
            assertEquals(DROP,dream.receive(dream.peer,DREAM,STREAM,i,0));
        assertEquals(DROP,packet(dream,Arrays.copyOf(STREAM,44),0));
        assertEquals(FRAME,packet(dream,STREAM,0));
    }

    @Test public void orientationAndChannels() {
        assertEquals(FRAME,packet(dream,STREAM,0));
        assertEquals(18,red(dream,0,0));
        assertEquals(12,red(dream,16,0));
        assertEquals(6,red(dream,31,0));
        assertEquals(21,red(dream,0,8));
        assertEquals(3,red(dream,31,8));
        assertEquals(24,red(dream,0,17));
        assertEquals(30,red(dream,15,17));
        assertEquals(0,red(dream,31,17));
        assertEquals(1,dream.grid.get(1726));
        assertEquals(2,dream.grid.get(1727));
        byte[] packet=new byte[38];
        packet[0]=2;
        packet[1]=1;
        System.arraycopy(STREAM,6,packet,2,36);
        assertEquals(FRAME,packet(rgb,packet,0));
        assertEquals(dream.grid,rgb.grid);
    }

    @Test public void completeRimClockwiseFromBottomLeft() {
        byte[] b=new byte[MAX_BYTES];
        b[0]=2;
        b[1]=1;
        for (int i=0;i<COUNT;i++) b[2+i*3]=(byte)i;
        assertEquals(FRAME,packet(rgb,b,10));
        for (int x=0;x<32;x++) {
            assertEquals((96-x)%96,red(rgb,x,17));
            assertEquals(17+x,red(rgb,x,0));
        }
        for (int y=0;y<18;y++) {
            assertEquals(17-y,red(rgb,0,y));
            assertEquals(48+y,red(rgb,31,y));
        }
    }

    @Test public void preserveBlackWhiteAndConstantColors() {
        byte[] packet=new byte[38];
        packet[0]=2;
        packet[1]=1;
        for (int tone=0;tone<=255;tone+=17) {
            Arrays.fill(packet,2,38,(byte)tone);
            assertEquals(FRAME,packet(rgb,packet,20L*tone));
            for (int pos=0;pos<rgb.grid.capacity();pos++) assertEquals(tone,rgb.grid.get(pos)&255);
        }
    }

    @Test public void rateLimitAndExplicitRelease() {
        byte[] b=new byte[38];
        b[0]=2;
        b[1]=1;
        assertEquals(FRAME,packet(rgb,b,0));
        assertEquals(SKIP,packet(rgb,b,11));
        assertEquals(FRAME,packet(rgb,b,12));
        assertEquals(RELEASE,packet(rgb,new byte[]{2,0},13));
        assertEquals(FRAME,packet(rgb,b,14));
        assertEquals(DROP,packet(rgb,new byte[]{1,0},15));
        assertEquals(DROP,packet(rgb,Arrays.copyOf(b,39),36));
        assertEquals(DROP,packet(rgb,Arrays.copyOf(b,MAX_BYTES+1),36));
    }
}
