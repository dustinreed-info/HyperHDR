package info.dustinreed.ambilight;

import org.junit.Test;
import static org.junit.Assert.*;
import java.util.concurrent.atomic.AtomicInteger;

public class SonyApiTest {
    @Test public void videoOnlyAndNoCredentialForDiscovery() throws Exception {
        SonyApi a=new SonyApi((service,request,key) -> {
            if (request.contains("getMethodTypes")) {
                assertNull(key);
                return "{\"results\":[[\"getScreenshot\",[],[],\"1.0\"]]}";
            }
            assertTrue(request.contains("\"plane\":\"video\""));
            assertEquals("test",key);
            return "{\"result\":[{\"data\":\"AQID\"}]}";
        });
        a.check();
        assertArrayEquals(new byte[]{1,2,3},a.video("test"));
    }

    @Test public void physicalPortIsRequiredEvenWithMissingOrConflictingKind() throws Exception {
        for (String kind : new String[]{"","extInput:hdmi","extInput:cec","tv"}) {
            SonyApi a=new SonyApi((service,request,key) -> "{\"result\":[{\"source\":\""+kind+
                "\",\"uri\":\"extInput:hdmi?port=2\"}]}");
            assertEquals(kind.isEmpty() || kind.equals("extInput:hdmi"),a.hdmi2("fixture"));
        }
        SonyApi b=new SonyApi((service,request,key) -> "{\"result\":[{\"uri\":\"extInput:hdmi?port=1\"}]}");
        assertFalse(b.hdmi2("fixture"));
    }

    @Test public void onnCecRouteWithoutSourceMatchesOnlyAPlayerOnHdmi2() throws Exception {
        String player="extInput:cec?type=player&port=2";
        for (String uri : new String[]{player,player+"&logicalAddr=b",player+"&logicalAddr=4"}) {
            SonyApi api=new SonyApi((service,request,key) -> "{\"result\":[{\"source\":\"\",\"uri\":\""+uri+"\"}]}");
            assertTrue(api.hdmi2("fixture"));
        }
        for (String uri : new String[]{"extInput:cec?type=player&port=1&logicalAddr=b",
                "extInput:cec?type=audio&port=3&logicalAddr=5","extInput:cec?type=player&port=3"}) {
            SonyApi api=new SonyApi((service,request,key) -> "{\"result\":[{\"source\":\"extInput:cec\",\"uri\":\""+uri+"\"}]}");
            assertFalse(api.hdmi2("fixture"));
        }
        for (String extra : new String[]{"&logicalAddr=5","&port=1","0","&logicalAddr=b&port=2"}) {
            SonyApi api=new SonyApi((service,request,key) -> "{\"result\":[{\"uri\":\""+player+extra+"\"}]}");
            assertThrows(SonyApi.Unavailable.class,() -> api.hdmi2("fixture"));
        }
    }

    @Test public void partialAndEmptyInputRepliesDoNotPoisonLaterPolling() throws Exception {
        for (String bad:new String[]{"{\"id\":3,\"result\":[", "{\"result\":[]}", "{\"result\":[{}]}", "{}"}) {
            AtomicInteger counter=new AtomicInteger();
            SonyApi a=new SonyApi((service,request,key) -> {
                assertEquals("avContent",service);
                return counter.getAndIncrement()==0 ? bad : "{\"id\":3,\"result\":[{\"uri\":\"extInput:hdmi?port=2\"}]}";
            });
            assertThrows(SonyApi.Unavailable.class,() -> a.hdmi2("fixture"));
            assertTrue(a.hdmi2("fixture"));
        }
    }

    @Test public void inputErrorsAndMismatchedIdsAreTerminal() {
        for (String bad:new String[]{"{\"error\":[403,\"private\"]}", "{\"error\":\"private\"}",
                "{\"id\":2,\"result\":[{\"uri\":\"extInput:hdmi?port=2\"}]}",
                "{\"id\":\"private\",\"result\":[]}"}) {
            SonyApi a=new SonyApi((service,request,key) -> bad);
            Exception e=assertThrows(SonyApi.Refusal.class,() -> a.hdmi2("fixture"));
            assertFalse(e.getMessage().contains("private"));
        }
    }

    @Test public void incompleteDiscoveryCanRecoverButAnUnsupportedMethodCannot() throws Exception {
        AtomicInteger calls=new AtomicInteger();
        SonyApi a=new SonyApi((service,request,key) -> {
            assertNull(key);
            return calls.getAndIncrement()==0 ? "{\"results\":[" :
                "{\"results\":[[\"getPlayingContentInfo\",[],[],\"1.0\"]]}";
        });
        assertThrows(SonyApi.Unavailable.class,a::checkInput);
        a.checkInput();
        for (String bad:new String[]{"{\"results\":[]}", "{\"error\":[403, \"denied\"]}"}) {
            SonyApi b=new SonyApi((service,request,key) -> bad);
            assertThrows(SonyApi.Refusal.class,b::checkInput);
        }
    }

    @Test public void refusalIsTerminalAndDoesNotEchoServerText() {
        AtomicInteger requests=new AtomicInteger();
        SonyApi a=new SonyApi((service,request,key) -> {
            requests.incrementAndGet();
            return "{\"error\":[40007,\"untrusted text\"]}";
        });
        assertThrows(SonyApi.Refusal.class,() -> a.video("test\ninvalid"));
        assertThrows(SonyApi.Refusal.class,() -> a.video(""));
        assertEquals(0,requests.get());
        Exception e=assertThrows(SonyApi.Refusal.class,() -> a.video("test"));
        assertFalse(e.getMessage().contains("untrusted"));
        assertEquals(1,requests.get());
    }

    @Test public void unavailableAndInvalidRepliesAreRejected() {
        SonyApi a=new SonyApi((service,request,key) -> "{\"results\":[],\"result\":[{\"data\":\"\"}]}");
        assertThrows(SonyApi.Refusal.class,a::check);
        assertThrows(SonyApi.Refusal.class,() -> a.video("test"));
    }
}
