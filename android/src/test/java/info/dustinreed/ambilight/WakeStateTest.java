package info.dustinreed.ambilight;

import static org.junit.Assert.*;
import org.junit.Test;

public class WakeStateTest {
    @Test public void delayedUnlockNeedsNoSecondBroadcast() {
        WakeState s=new WakeState();
        assertTrue(s.update(true,false));
        s.screen(true);
        assertTrue(s.update(false,true));
        assertFalse(s.ready());
        assertEquals(0,s.retryDelay());
        s.screen(false);
        assertFalse(s.update(false,false));
        for (int i=0;i<5;++i) {
            assertEquals(500,s.retryDelay());
            assertFalse(s.update(true,true));
            assertFalse(s.ready());
        }
        assertTrue(s.update(true,false));
        assertTrue(s.ready());
        assertEquals(0,s.retryDelay());
        s.screen(false);
        assertFalse(s.update(true,false));
    }

    @Test public void standbyCancelsPendingUnlockEvenWithStalePowerState() {
        WakeState s=new WakeState();
        s.screen(false);
        assertTrue(s.update(true,true));
        assertEquals(500,s.retryDelay());
        s.screen(true);
        assertFalse(s.update(true,false));
        assertFalse(s.ready());
        assertEquals(0,s.retryDelay());
        s.screen(false);
        assertTrue(s.update(true,false));
    }

    @Test public void startingLockedBacksOffUntilBothPredicatesPass() {
        WakeState s=new WakeState();
        assertTrue(s.update(false,true));
        for (int i=0;i<10;i++) assertEquals(500,s.retryDelay());
        assertEquals(5000,s.retryDelay());
        assertFalse(s.update(false,false));
        assertEquals(5000,s.retryDelay());
        assertFalse(s.update(true,true));
        assertTrue(s.update(true,false));
        assertEquals(0,s.retryDelay());
    }
}
