package info.dustinreed.ambilight;

import org.junit.Test;
import static org.junit.Assert.*;

public class MenuRefreshTest {
    @Test public void onlyRecheckAnActualSubmittedPicture() {
        Meter m=new Meter(100);
        assertEquals(-1,m.menuDelay(1000));
        m.accept(1000,0,1);
        assertEquals(-1,m.menuDelay(1900));
        m.submitted();
        assertEquals(900,m.menuDelay(1000));
        assertEquals(1,m.menuDelay(1899));
        assertEquals(0,m.menuDelay(1900));
        m.menuRequested();
        assertEquals(-1,m.menuDelay(1901));
        assertEquals(-1,m.menuDelay(2900));
        assertEquals(1,m.acquired);
        assertEquals(1,m.delivered);
        assertEquals(1,m.menuRefreshes);
        assertEquals(SignalState.STALE,SignalState.classify(m,2900));
    }

    @Test public void identicalNewBufferRenewsButDarkOrRejectedOneDoesNot() {
        Meter m=new Meter(100);
        m.accept(1000,0,1);
        m.submitted();
        m.menuRequested();
        m.accept(1920,1,1);
        m.submitted();
        assertEquals(900,m.menuDelay(1920));
        assertEquals(1,m.repeats);
        m.accept(2000,0,1);
        assertEquals(-1,m.menuDelay(2900));
        m.accept(2020,2,1);
        m.submitted();
        assertEquals(-1,m.menuDelay(2920));
        m.accept(3030,0,1);
        m.submitted();
        assertEquals(0,m.menuDelay(3930));
        assertEquals(-1,m.menuDelay(4531));
    }

    @Test public void movingFramesKeepDeferringTheCheck() {
        Meter m=new Meter(100);
        for (int i=0;i<500;i++) {
            m.accept(200+i*33,0,1);
            m.submitted();
            assertTrue(m.menuDelay(232+i*33)>0);
        }
        assertEquals(0,m.menuRefreshes);
    }
}
