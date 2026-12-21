package info.dustinreed.ambilight;
import org.junit.Test;
import static org.junit.Assert.*;

public class SignalStateTest {
    @Test public void flatGrayRequiresSustainedFreshRepeats() {
        Meter m=new Meter(100);
        int badge=Meter.FLAT_GRAY|Meter.INDICATOR_ONLY;
        m.accept(100,badge,1);
        m.accept(2500,badge|1,1);
        assertFalse(m.retryFlatVideo(2500));
        m.accept(2600,badge|1,1);
        assertTrue(m.retryFlatVideo(2600));
        assertEquals(SignalState.INDICATOR_ONLY,SignalState.classify(m,2600));
        assertFalse(m.retryFlatVideo(3200));
        m.accept(3400,0,1);
        m.accept(3600,badge|1,1);
        assertFalse(m.retryFlatVideo(3600));
        m.accept(6500,Meter.INDICATOR_ONLY|1,1);
        assertFalse(m.retryFlatVideo(6500));
    }

    @Test public void textureNeedsVisibleChangesWithoutTheBadge() {
        Meter m=new Meter(10);
        m.accept(100,0,1);
        m.accept(200,1,1);
        assertFalse(m.textureHasPicture(200));
        m.accept(250,0,1);
        assertTrue(m.textureHasPicture(250));
        assertFalse(m.textureHasPicture(1800));
        m.accept(1850,Meter.INDICATOR_ONLY,1);
        assertFalse(m.textureHasPicture(1850));
        m.accept(1900,2,1);
        assertFalse(m.textureHasPicture(1900));
    }

    @Test public void sharingIndicatorDoesNotKeepTheMenuAlive() {
        Meter m=new Meter(100);
        m.accept(110,0,1);
        m.submitted();
        m.accept(200,Meter.INDICATOR_ONLY,1);
        assertEquals(SignalState.INDICATOR_ONLY,SignalState.classify(m,200));
        assertTrue(m.waitingForTimeout(1609));
        m.accept(1110,Meter.INDICATOR_ONLY|1,1);
        assertEquals(-1,m.menuDelay(1110));
        assertFalse(m.waitingForTimeout(1610));
        assertEquals(SignalState.INDICATOR_ONLY,SignalState.classify(m,5000));
        assertTrue(m.health(5000).contains("indicator"));
        assertEquals(2,m.indicatorSamples);
        assertEquals(1,m.delivered);
        assertEquals(0,m.black);
        m.accept(5010,0,1);
        assertEquals(SignalState.STREAMING,SignalState.classify(m,5010));
        m.submitted();
        assertEquals(900,m.menuDelay(5010));
    }

    @Test public void loneIndicatorAtStartHasNoGraceAndAllowsNextPicture() {
        Meter m=new Meter(100);
        assertTrue(m.due(100000000L,60));
        m.accept(100,Meter.INDICATOR_ONLY,1);
        assertFalse(m.waitingForTimeout(100));
        assertEquals(SignalState.INDICATOR_ONLY,SignalState.classify(m,100));
        assertTrue(m.due(101000000L,60));
        m.accept(101,0,1);
        assertEquals(SignalState.STREAMING,SignalState.classify(m,101));
    }

    @Test public void permissionLossTakesPrecedenceOverTheLastRoute() {
        assertEquals(SignalState.PAIR_SHARE,SignalState.playerStatus(false,true));
        assertEquals(SignalState.PAIR_SHARE,SignalState.playerStatus(false,false));
        assertEquals(SignalState.PAIR_WAIT,SignalState.playerStatus(true,false));
        assertEquals(SignalState.PAIR_READY,SignalState.playerStatus(true,true));
    }

    @Test public void stillMenuImmediatelyAfterBlackIsSampled() {
        for (int hz:new int[]{30,60,120}) {
            Meter m=new Meter(100);
            long start=100000000L;
            assertTrue(m.due(start,hz));
            m.accept(100,2,1);
            assertEquals(SignalState.DARK,SignalState.classify(m,100));
            assertTrue(m.due(start+2000000L,hz));
            m.accept(102,0,1);
            assertEquals(SignalState.STREAMING,SignalState.classify(m,102));
            assertFalse(m.due(start+3000000L,hz));
            assertTrue(m.due(start+1000000000L/hz,hz));
            assertEquals(1,m.skips);
        }
    }

    @Test public void noRepeatedBypassOnDarkOrNormalStartup() {
        Meter m=new Meter(100);
        assertTrue(m.due(100000000L,60));
        m.accept(100,2,1);
        assertTrue(m.due(101000000L,60));
        assertFalse(m.due(102000000L,60)); // even if the extra read failed
        m.accept(103,3,1);
        assertFalse(m.due(104000000L,60));
        assertEquals(SignalState.DARK,SignalState.classify(m,104));
        Meter ordinary=new Meter(100);
        assertTrue(ordinary.due(100000000L,60));
        ordinary.accept(100,0,1);
        assertFalse(ordinary.due(102000000L,60));
        assertEquals(1,ordinary.skips);
    }

    @Test public void noInitialBlackOrStaleOutput() {
        Meter m=new Meter(10);
        assertEquals(SignalState.STARTING,SignalState.classify(m,20));
        assertEquals(SignalState.STALE,SignalState.classify(m,1511));
        m.accept(1600,2,1);
        assertEquals(SignalState.DARK,SignalState.classify(m,1600));
        m.accept(1610,0,1);
        assertEquals(SignalState.STREAMING,SignalState.classify(m,1610));
        m.delivered++;
        m.accept(1620,2,1);
        assertEquals(SignalState.STREAMING,SignalState.classify(m,1620));
        m.accept(3630,3,1);
        assertEquals(SignalState.DARK,SignalState.classify(m,3630));
        m.accept(3640,0,1);
        assertEquals(SignalState.STREAMING,SignalState.classify(m,3640));
        assertEquals(SignalState.STALE,SignalState.classify(m,5141));
        m.accept(6000,1,1);
        assertEquals(SignalState.STREAMING,SignalState.classify(m,6000));
    }
    @Test public void onlyNormalAutomaticSessionsResumeOnUnlockedWake() {
        assertTrue(SignalState.canPause(true,false,false));
        assertFalse(SignalState.canPause(false,false,false));
        assertFalse(SignalState.canPause(true,true,false));
        assertFalse(SignalState.canPause(true,false,true));
        assertFalse(SignalState.canResume(false,true,false));
        assertFalse(SignalState.canResume(true,false,false));
        assertFalse(SignalState.canResume(true,true,true));
        assertTrue(SignalState.canResume(true,true,false));
    }
}
