package info.dustinreed.ambilight;

import org.junit.Test;
import java.io.IOException;
import static org.junit.Assert.*;

public class HdmiSessionTest implements HdmiSession.Target,SonyApi.Transport {
    private int status, pictures, delivered, routes, response;
    private String port="2";
    private boolean live=true, switchInput, stopDuringCapture, unavailable;
    private final HdmiSession session=new HdmiSession(new SonyApi(this),"fixture");

    @Override public boolean current() { return live; }
    @Override public void state(int code,String reason) {
        status=code;
        assertFalse(reason.contains("fixture"));
        assertFalse(reason.contains("private message"));
    }
    @Override public void image(byte[] jpeg) {
        assertArrayEquals(new byte[]{1,2,3},jpeg);
        delivered++;
    }

    @Override public String post(String service,String request,String key) throws IOException {
        if (request.contains("getMethodTypes")) {
            assertNull(key);
            String name="avContent".equals(service) ? "getPlayingContentInfo" : "getScreenshot";
            return "{\"results\":[[\""+name+"\",[],[],\"1.0\"]]}";
        }
        assertEquals("fixture",key);
        if (unavailable) throw new IOException("private message");
        if (request.contains("getPlayingContentInfo")) {
            assertEquals("avContent",service);
            routes++;
            return "{\"id\":3,\"result\":[{\"source\":\"extInput:hdmi\",\"uri\":\"extInput:hdmi?port="+port+"\"}]}";
        }
        assertEquals("system",service);
        assertTrue(request.contains("\"plane\":\"video\""));
        pictures++;
        if (switchInput) port="1";
        if (stopDuringCapture) live=false;
        return response!=0 ? "{\"error\":["+response+",\"private message\"]}" :
                              "{\"id\":2,\"result\":[{\"data\":\"AQID\"}]}";
    }

    @Test public void onlyExactPortAndStableRouteAreSubmitted() {
        for (String other : new String[]{"20","1","3","2&port=1","02"}) {
            port=other;
            assertTrue(session.next(this)>0);
        }
        assertEquals(0,pictures);
        port="2";
        switchInput=true;
        session.next(this);
        assertEquals(1,pictures);
        assertEquals(0,delivered);
        switchInput=false;
        port="2";
        assertEquals(HdmiSession.FRAME,session.next(this));
        assertEquals(1,delivered);
    }

    @Test public void revokedWorkerDiscardsInflightPicture() {
        stopDuringCapture=true;
        assertEquals(HdmiSession.STOP,session.next(this));
        assertEquals(1,pictures);
        assertEquals(0,delivered);
        assertEquals(1,routes);
    }

    @Test public void protectedPictureStopsUntilDefiniteSourceChange() {
        response=40007;
        session.next(this);
        assertEquals(SignalState.HDMI_BLOCKED,status);
        response=0;
        session.next(this);
        assertEquals(1,pictures);
        unavailable=true;
        session.next(this);
        unavailable=false;
        session.next(this);
        assertEquals(1,pictures);
        port="1";
        session.next(this);
        port="2";
        session.next(this);
        assertEquals(2,pictures);
        assertEquals(1,delivered);
    }

    @Test public void advertisedButUnsupportedVideoIsDistinctFromAuthorizationAndProtection() {
        response=15;
        assertEquals(HdmiSession.STOP,session.next(this));
        assertEquals(SignalState.HDMI_UNSUPPORTED,status);
        response=0;
        assertEquals(HdmiSession.STOP,session.next(this));
        assertEquals(SignalState.HDMI_UNSUPPORTED,status);
        assertEquals(1,routes);
        assertEquals(1,pictures);
        assertEquals(0,delivered);
    }

    @Test public void refusalIsTerminalEvenAfterWake() {
        response=403;
        assertEquals(HdmiSession.STOP,session.next(this));
        assertEquals(SignalState.HDMI_DENIED,status);
        int calls=routes;
        response=0;
        assertEquals(HdmiSession.STOP,session.next(this));
        assertEquals(calls,routes);
        assertEquals(0,delivered);
    }

    @Test public void transientFailuresUseBoundedBackoffAndRecovery() {
        unavailable=true;
        for (int expected : new int[]{1000,2000,4000,8000,16000,30000,30000}) {
            assertEquals(expected,session.next(this));
            assertEquals(SignalState.HDMI_RETRY,status);
        }
        unavailable=false;
        session.next(this);
        assertEquals(1,delivered);
        unavailable=true;
        assertEquals(1000,session.next(this));
    }
}
