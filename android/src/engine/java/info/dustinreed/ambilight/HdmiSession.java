package info.dustinreed.ambilight;

import java.io.IOException;
import org.json.JSONException;

/** One authorized Sony session. A single worker owns all messages and never queues image requests. */
final class HdmiSession {
    interface Target {
        boolean current();
        void state(int status,String message);
        void image(byte[] jpeg) throws SonyApi.Refusal;
    }

    private final SonyApi api;
    private final String key;
    private boolean checked,blocked;
    private String terminal;
    private int terminalStatus=SignalState.HDMI_DENIED;
    private int delay=1000;
    static final int STOP=-1, FRAME=0, WAIT=1000;

    HdmiSession(SonyApi api,String key) {
        this.api=api;
        this.key=key;
    }

    // Confirm the same route on both sides of each snapshot to discard input transitions.
    int next(Target target) {
        if (!target.current()) return STOP;
        if (terminal!=null) {
            target.state(terminalStatus,terminal);
            return STOP;
        }
        String operation="Detect video API";
        try {
            if (!checked) {
                api.check();
                if (!target.current()) return STOP;
                operation="Detect input API";
                api.checkInput();
                checked=true;
            }
            if (!target.current()) return STOP;
            operation="Read input";
            if (!api.hdmi2(key)) {
                blocked=false;
                delay=WAIT;
                target.state(SignalState.HDMI_WAIT,"Waiting for HDMI 2");
                return WAIT;
            }
            if (blocked) {
                target.state(SignalState.HDMI_BLOCKED,"Picture refused • Waiting for a different input");
                return 3000;
            }
            if (!target.current()) return STOP;
            operation="Read video";
            byte[] jpeg=api.video(key);
            if (!target.current()) return STOP;
            operation="Confirm input";
            if (!api.hdmi2(key)) {
                target.state(SignalState.HDMI_WAIT,"Input changed • Picture discarded");
                return WAIT;
            }
            if (!target.current()) return STOP;
            operation="Decode picture";
            target.image(jpeg);
            delay=WAIT;
            return FRAME;
        } catch (SonyApi.Blocked e) {
            blocked=true;
            target.state(SignalState.HDMI_BLOCKED,e.getMessage());
            return 3000;
        } catch (SonyApi.Refusal | JSONException e) {
            if (e instanceof SonyApi.UnsupportedVideo) terminalStatus=SignalState.HDMI_UNSUPPORTED;
            terminal=operation+" • "+(e instanceof SonyApi.Refusal?e.getMessage():"Unexpected Sony reply. Check the TV.");
            target.state(terminalStatus,terminal);
            return STOP;
        } catch (IOException e) {
            String reason=e instanceof SonyApi.Unavailable ? e.getMessage() :
                e instanceof java.net.SocketTimeoutException ? "Timeout" :
                e instanceof java.net.ConnectException ? "Connection unavailable" :
                e instanceof java.net.ProtocolException ? "HTTP protocol failure" :
                e instanceof java.io.EOFException ? "Incomplete reply" :
                e instanceof java.net.SocketException ? "Socket closed" : "Transport failure";
            target.state(SignalState.HDMI_RETRY,operation+" • "+reason+" • Retrying in "+delay/1000+" s");
            int wait=delay;
            delay=Math.min(30000,delay*2);
            return wait;
        }
    }
}
