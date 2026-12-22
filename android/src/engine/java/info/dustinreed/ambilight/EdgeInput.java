package info.dustinreed.ambilight;

import android.os.SystemClock;
import android.net.wifi.WifiManager;
import java.io.IOException;
import java.net.*;

/** Single reusable UDP buffer and RGB grid, independent of Android screen sharing. */
final class EdgeInput implements DirectInput,AutoCloseable {
    private final EdgeProtocol protocol;
    private final DisplayMonitor display;
    private final WifiManager.MulticastLock groupTraffic;
    private final Thread worker=new Thread(this::run,"EdgeColors");
    private volatile DatagramSocket socket;
    private volatile boolean closed, awake, bound;
    private volatile int epoch;
    private volatile long valid, invalid, submitted, replies;

    EdgeInput(Controller service,EdgeProtocol protocol) {
        this.protocol=protocol;
        WifiManager wifi=service.getApplicationContext().getSystemService(WifiManager.class);
        groupTraffic=protocol.port==EdgeProtocol.DREAM && wifi!=null &&
            service.getPackageManager().hasSystemFeature("android.hardware.wifi")
            ? wifi.createMulticastLock("HyperHDR-DreamScreen") : null;
        display=new DisplayMonitor(service,ready -> {
            awake=ready;
            epoch++;
            // DreamScreen announces subscriptions to the LAN. Do not hold a Wi-Fi
            // receive lock for unicast DRGB or during standby.
            if (groupTraffic!=null) {
                if (ready && !groupTraffic.isHeld()) groupTraffic.acquire();
                else if (!ready && groupTraffic.isHeld()) groupTraffic.release();
            }
            if (!ready) Output.endEdges(this);
        });
    }

    void start() {
        display.start();
        worker.start();
    }

    @Override public boolean available() { return awake && !closed; }
    @Override public int source() { return SignalState.EDGE_COLORS; }

    @Override public String status(boolean live) {
        String mode=protocol.port==EdgeProtocol.DREAM ? "DreamScreen" : "DRGB";
        String state=!awake ? "Standby" : !bound ? "UDP unavailable • Retrying" :
            live ? "Live • estimated colors" : "Waiting for edge colors";
        return mode+"  •  "+state+"\n"+valid+" valid   /   "+submitted+" submitted   /   "+invalid+
            " rejected"+(protocol.port==EdgeProtocol.DREAM?"   /   "+replies+" subscriptions":"");
    }

    // Retry bind failures after network changes. Closing the socket wakes a blocked read.
    private void run() {
        while (!closed) {
            try (DatagramSocket udp=new DatagramSocket(protocol.port)) {
                socket=udp;
                udp.setSoTimeout(125);
                bound=true;
                receive(udp);
            } catch (IOException | SecurityException error) {
                if (closed) return;
            } finally {
                bound=false;
                socket=null;
                Output.endEdges(this);
            }
            if (!closed) try { Thread.sleep(2000); }
            catch (InterruptedException stop) { return; }
        }
    }

    // A byte beyond the maximum makes truncation distinguishable from a complete frame.
    private void receive(DatagramSocket udp) throws IOException {
        byte[] bytes=new byte[EdgeProtocol.MAX_BYTES+1];
        DatagramPacket packet=new DatagramPacket(bytes,bytes.length);
        DatagramPacket reply=new DatagramPacket(protocol.reply,protocol.reply.length,protocol.peer,protocol.port);
        while (!closed) {
            Output.expireEdges(this);
            int token=epoch;
            packet.setLength(bytes.length);
            try { udp.receive(packet); }
            catch (SocketTimeoutException retry) { continue; }
            if (!available() || token!=epoch) continue;
            int result=protocol.receive(packet.getAddress(),packet.getPort(),bytes,packet.getLength(),SystemClock.elapsedRealtime());
            if (result==EdgeProtocol.DROP) invalid++;
            else if (result==EdgeProtocol.RELEASE) Output.endEdges(this);
            else if (result==EdgeProtocol.SUBSCRIBE && Output.edgesAllowed(this)) {
                udp.send(reply);
                replies++;
            } else if (result==EdgeProtocol.FRAME) {
                valid++;
                if (token==epoch && Output.edges(this,protocol.grid)) submitted++;
            }
        }
    }

    @Override public void close() {
        closed=true;
        display.close();
        if (groupTraffic!=null && groupTraffic.isHeld()) groupTraffic.release();
        DatagramSocket current=socket;
        if (current!=null) current.close();
        worker.interrupt();
    }
}
