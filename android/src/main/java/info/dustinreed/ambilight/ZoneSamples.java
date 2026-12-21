package info.dustinreed.ambilight;

/** Bounded RGB input for the Android 14 player interface. No framework dependencies. */
final class ZoneSamples {
    static final int COUNT=ZoneGrid.WIDTH*ZoneGrid.HEIGHT;
    static final int SCALE=4, WIDTH=ZoneGrid.WIDTH*SCALE, HEIGHT=ZoneGrid.HEIGHT*SCALE;
    static final long MAX_AGE_NS=150_000_000L;

    static boolean recent(long stamp,long now) {
        return stamp>0 && stamp<=now && now-stamp<=MAX_AGE_NS;
    }

    static boolean valid(int[] colors,long stamp,long opened,long last,long now) {
        if (!recent(stamp,now) || stamp<opened || stamp<=last || colors==null || colors.length!=COUNT) return false;
        for (int c:colors) if ((c&0xff000000)!=0) return false;
        return true;
    }

    // Average 4 x 4 samples per zone using the player's own scaled SDR surface.
    static void reduce(int[] pixels,int[] colors) {
        if (pixels.length!=WIDTH*HEIGHT || colors.length!=COUNT) throw new IllegalArgumentException();
        for (int zone=0;zone<COUNT;zone++) {
            int start=(zone/ZoneGrid.WIDTH*WIDTH+zone%ZoneGrid.WIDTH)*SCALE;
            int r=0,g=0,b=0;
            for (int row=0;row<SCALE;row++) {
                int i=start+row*WIDTH;
                for (int col=0;col<SCALE;col++) {
                    int c=pixels[i++];
                    r+=(c>>16)&255;
                    g+=(c>>8)&255;
                    b+=c&255;
                }
            }
            int n=SCALE*SCALE;
            colors[zone]=(r/n<<16)|(g/n<<8)|(b/n);
        }
    }
}
