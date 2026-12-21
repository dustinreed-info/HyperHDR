package info.dustinreed.ambilight;

import java.net.InetAddress;
import java.net.UnknownHostException;
import java.nio.ByteBuffer;

/** Decodes lighting commands only. See android/EDGE-COLORS.md for protocol references and orientation. */
final class EdgeProtocol {
    static final int DREAM=8888, DRGB=21324;
    static final int DROP=0, SUBSCRIBE=1, FRAME=2, RELEASE=3, SKIP=4;
    static final int WIDTH=32, HEIGHT=18, COUNT=2*(WIDTH+HEIGHT)-4;
    static final int MAX_BYTES=2+3*COUNT;
    static final long EXPIRES_MS=750;
    final InetAddress peer;
    final int port, group;
    final ByteBuffer grid=ByteBuffer.allocateDirect(3*WIDTH*HEIGHT);
    final byte[] reply;
    private final byte[] rim=new byte[3*COUNT];
    private long lastReply=-1, lastFrame=-1;

    // Parse canonical private IPv4 only. Never resolve a saved name or send an unsolicited query.
    EdgeProtocol(int port,String host,int group) {
        if ((port!=DREAM && port!=DRGB) || group<0 || group>254) throw new IllegalArgumentException();
        String[] fields=host.split("\\.",-1);
        if (fields.length!=4) throw new IllegalArgumentException();
        byte[] address=new byte[4];
        for (int i=0;i<4;i++) {
            int value=Integer.parseInt(fields[i]);
            if (value<0 || value>255 || !Integer.toString(value).equals(fields[i]))
                throw new IllegalArgumentException();
            address[i]=(byte)value;
        }
        try { peer=InetAddress.getByAddress(address); }
        catch (UnknownHostException e) { throw new IllegalArgumentException(e); }
        if (!peer.isSiteLocalAddress() || address[3]==0 || address[3]==-1) throw new IllegalArgumentException();
        this.port=port;
        this.group=group;
        reply=new byte[]{(byte)0xfc,6,(byte)group,0x11,1,12,1,0};
        reply[7]=checksum(reply,7);
    }

    // The DreamScreen framing CRC covers the start marker through the last payload byte.
    static byte checksum(byte[] data,int end) {
        int crc=0;
        for (int i=0;i<end;i++) {
            crc ^= data[i]&255;
            for (int k=0;k<8;k++) crc=(crc<<1)^((crc&128)==0 ? 0 : 7);
        }
        return (byte)crc;
    }

    // Call only from the socket thread. Malformed frames never touch the grid or renew its lease.
    int receive(InetAddress from,int sourcePort,byte[] bytes,int n,long now) {
        if (!peer.equals(from) || n<2 || n>bytes.length || n>MAX_BYTES) return DROP;
        int start;
        if (port==DREAM) {
            if (sourcePort!=DREAM || n<7 || (bytes[0]&255)!=252 || (bytes[1]&255)!=n-2 ||
                    (bytes[2]&255)!=group || checksum(bytes,n-1)!=bytes[n-1]) return DROP;
            int command=((bytes[4]&255)<<8)|(bytes[5]&255);
            if (command==0x010c && (bytes[3]&1)==0 && (n==7 || (n==8 && (bytes[6]==0 || bytes[6]==1)))) {
                if (lastReply>=0 && now-lastReply<1000) return SKIP;
                lastReply=now;
                return SUBSCRIBE;
            }
            if (command!=0x0316 || n!=43) return DROP;
            start=6;
        } else {
            if (bytes[0]!=2) return DROP;
            if (bytes[1]==0 && (n==2 || n==38 || n==MAX_BYTES)) {
                lastFrame=-1;
                return RELEASE;
            }
            if (bytes[1]==0 || (n!=38 && n!=MAX_BYTES)) return DROP;
            start=2;
        }
        if (lastFrame>=0 && now-lastFrame<12) return SKIP;
        lastFrame=now;
        if (n==MAX_BYTES) System.arraycopy(bytes,start,rim,0,rim.length);
        else expand(bytes,start);
        fill();
        return FRAME;
    }

    // Clockwise from bottom left, with each corner represented once. Anchor intervals
    // span roughly one quarter of the width or half of a side.
    private static final int[] positions={0,9,17,25,33,40,48,56,65,73,81,88,96};
    private static final int[] sectors={9,8,7,6,5,4,3,2,1,12,11,10,9};
    private void expand(byte[] data,int offset) {
        for (int i=0;i<12;i++) {
            int start=positions[i], length=positions[i+1]-start;
            int a=offset+3*(sectors[i]-1), b=offset+3*(sectors[i+1]-1);
            for (int p=0;p<length;p++) for (int c=0;c<3;c++)
                rim[(start+p)*3+c]=(byte)(((data[a+c]&255)*(length-p)+(data[b+c]&255)*p+length/2)/length);
        }
    }

    // Blend opposing edge estimates. Weights vanish at the perpendicular edges, keeping
    // every supplied perimeter pixel exact. The interior is synthetic, including for Twinkly.
    private void fill() {
        final int w=WIDTH-1, h=HEIGHT-1;
        for (int y=0;y<=h;y++) for (int x=0;x<=w;x++) {
            int top=h+x, right=h+w+y, bottom=(COUNT-x)%COUNT, left=h-y;
            int horizontal=y*(h-y)*w, vertical=x*(w-x)*h;
            int scale=w*horizontal+h*vertical;
            for (int c=0;c<3;c++) {
                int row=(rim[left*3+c]&255)*(w-x)+(rim[right*3+c]&255)*x;
                int col=(rim[top*3+c]&255)*(h-y)+(rim[bottom*3+c]&255)*y;
                int value=scale==0 ? row/w : (row*horizontal+col*vertical+scale/2)/scale;
                grid.put((y*WIDTH+x)*3+c,(byte)value);
            }
        }
    }
}
