package info.dustinreed.ambilight;
import org.junit.Test;
import static org.junit.Assert.*;

public class MeterTest {
    @Test public void staticAndDarkAreIndependent() {
        Meter m=new Meter(100);
        m.accept(200,2,1000); m.accept(2300,3,1500);
        assertTrue(m.health(2301).startsWith("Dark"));
        m.accept(2302,0,100);
        assertEquals("Receiving pixels",m.health(2302));
        assertEquals(1,m.repeats); assertEquals(2,m.black);
        assertEquals(1500,m.maxNs);
        assertTrue(m.health(5303).startsWith("No new"));
    }
    @Test public void skippedFramesDoNotInflateChangedRate() {
        Meter m=new Meter(100);
        m.skips=3;
        m.accept(200,0,1); m.accept(300,1,1);
        assertTrue(m.report(3,1100).contains("5.00 read/s   1.00 changed/s"));
        assertEquals(0,m.delivered);
    }
    @Test public void newWindowsHaveNoSamples() {
        for(int i=0;i<5;i++) {
            Meter m=new Meter(100);
            assertEquals(9*Meter.WIDTH[i],16*Meter.HEIGHT[i]);
            assertEquals(0,m.acquired);
            assertFalse(m.report(i,100).contains("NaN"));
        }
    }
}
