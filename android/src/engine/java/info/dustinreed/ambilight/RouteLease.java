package info.dustinreed.ambilight;

/** Monotonic local deadline. Peer replies can shorten a grant, never extend the TV's observation. */
final class RouteLease {
    // Two 2.3 s input checks, the polling delay and one client query must fit before expiry.
    static final int MAX_MS=6000, REMOTE_MS=1250, MAX_RTT=400;
    // Allow a 200 ms publication tick and time for the native priority clear and final packets.
    static final int DRAIN_MS=350;
    // A film that sends its colors shows that this player is still in use. Silence on a slow
    // network does not end its light for this long. A denial still does so at once.
    static final int HOLD_MS=10000;
    private volatile long until, heldUntil;
    private long localAfter, grantUntil, grantAfter=Long.MAX_VALUE;

    // The previous process may have granted a player interval immediately before a restart.
    synchronized void restartTv(long now) {
        clear();
        grantUntil=0;
        localAfter=now+REMOTE_MS+DRAIN_MS;
        grantAfter=Long.MAX_VALUE;
    }

    // Reserve local output before publishing the change. A concurrent player request must
    // observe either this reservation or a grant whose deadline is already recorded.
    synchronized boolean tvLocal(long now) {
        if (left(now)>0 || now<localAfter) return false;
        grantAfter=Long.MAX_VALUE;
        return true;
    }

    // Arm only after Output has invalidated the old TV frames. Repeated ticks do not defer it.
    synchronized void tvQuiet(long now) {
        if (grantAfter==Long.MAX_VALUE) grantAfter=now+DRAIN_MS;
    }

    // Count even a lost reply as delivered. A negative observation stops new grants but
    // cannot revoke an earlier grant on a disconnected player.
    synchronized int offer(long now) {
        if (now<grantAfter) return 0;
        int ms=Math.min(REMOTE_MS,left(now));
        if (ms>0) {
            grantUntil=Math.max(grantUntil,now+ms);
            localAfter=Math.max(localAfter,grantUntil+DRAIN_MS);
        }
        return ms;
    }

    // Only an actual grant counts here. The restart hold and the setup check say
    // nothing about whether an authorized player is requesting LED output.
    synchronized boolean playerRequested(long now) {
        return grantUntil>now;
    }

    synchronized void clear() { until=heldUntil=0; }
    // The connection failed, which says nothing about the selected input.
    synchronized void lost() { until=0; }
    boolean held(long now) { return heldUntil>now; }
    int left(long now) { return (int)Math.min(MAX_MS,Math.max(0L,until-now)); }

    // Slow route reads count against the lease too.
    synchronized void observed(long start,boolean match) { until=match?start+MAX_MS:0; }

    // A response contains a remaining interval. Start at request time to include transit and queuing.
    synchronized void received(long sent,long now,int remaining) {
        if (remaining<=0 || remaining>MAX_MS || sent<0 || now<sent) {
            clear();
            return;
        }
        heldUntil=sent+HOLD_MS;
        long deadline=sent+Math.min(remaining,REMOTE_MS);
        // A late positive reply cannot grant time. Respect a shorter deadline while keeping
        // the previous on-time authorization valid until its original expiry at the latest.
        until=now-sent>MAX_RTT ? Math.min(until,deadline) : deadline;
    }

    // The TV waits 150 ms after writing each reply. Retry one slow exchange at that cadence.
    static long pollDelay(long sent,long now) {
        return now-sent>MAX_RTT ? 150 : 400;
    }
}
