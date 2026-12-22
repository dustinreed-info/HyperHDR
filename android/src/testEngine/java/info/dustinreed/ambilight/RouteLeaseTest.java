package info.dustinreed.ambilight;
import static org.junit.Assert.*;
import org.junit.Test;

public class RouteLeaseTest {
    @Test public void routeReadsAndTransitConsumeTheSameDeadline() {
        RouteLease tv=new RouteLease(), box=new RouteLease();
        assertEquals(0,tv.left(10));
        tv.observed(100,true);
        assertEquals(3700,tv.left(2400));
        box.received(2400,2430,tv.left(2410));
        assertEquals(1220,box.left(2430));
        box.received(5900,5960,tv.left(5910));
        assertEquals(130,box.left(5960));
        assertEquals(0,box.left(6090));
        assertEquals(0,tv.left(6100));
        tv.observed(6500,true);
        tv.observed(6800,false);
        assertEquals(0,tv.left(6900));
    }

    @Test public void twoSlowChecksDoNotInterruptAConfirmedRoute() {
        RouteLease tv=new RouteLease(), box=new RouteLease();
        for (long t=2400;t<=16000;t+=400) {
            long lastStart=100+((t-2400)/2600)*2600;
            tv.observed(lastStart,true);
            box.received(t,t+40,tv.left(t+20));
            assertTrue(box.left(t+440)>0);
        }
    }

    @Test public void lostRepliesAndStandbyDoNotReturnControlToTheTvEarly() {
        RouteLease tv=new RouteLease(), player=new RouteLease();
        assertTrue(tv.tvLocal(100));
        tv.observed(200,true);
        assertFalse(tv.tvLocal(201));
        assertEquals(0,tv.offer(700)); // still waiting for Output to invalidate old frames
        tv.tvQuiet(800);
        tv.tvQuiet(1000);
        assertEquals(0,tv.offer(1149));
        player.received(1140,1170,tv.offer(1150));
        assertTrue(player.left(1171)>0);
        assertEquals(1250,tv.offer(1550)); // possible delivery just before disconnect
        tv.observed(1600,false);
        tv.clear();
        assertEquals(0,tv.offer(1700));
        assertFalse(tv.tvLocal(3149));
        assertTrue(tv.tvLocal(3150));
        tv.observed(3200,true);
        assertEquals(0,tv.offer(3800)); // requires a fresh local stop
    }

    @Test public void restartAndRouteExpiryRetainTheFinalDrainInterval() {
        RouteLease tv=new RouteLease();
        tv.restartTv(500);
        assertFalse(tv.tvLocal(2099));
        assertTrue(tv.tvLocal(2100));
        tv.observed(2200,true);
        tv.tvQuiet(2300);
        assertEquals(100,tv.offer(8100));
        assertFalse(tv.tvLocal(8200));
        assertEquals(0,tv.offer(8200));
        assertTrue(tv.tvLocal(8550));
    }

    @Test public void aFilmSurvivesSilenceButNotADenial() {
        RouteLease player=new RouteLease();
        assertFalse(player.held(100));
        player.received(1000,1040,1250);
        player.lost();
        assertEquals(0,player.left(1100));
        assertTrue(player.held(10999));
        assertFalse(player.held(11000));
        // A late reply cannot grant time, but it still confirms the input.
        player.received(12000,12900,1250);
        assertEquals(0,player.left(12900));
        assertTrue(player.held(21999));
        player.received(13000,13040,0);
        assertFalse(player.held(13041));
        player.received(14000,14040,1250);
        player.clear(); // standby or a new session
        assertFalse(player.held(14041));
    }

    @Test public void setupAndRestartAreNotPlayerRequests() {
        RouteLease tv=new RouteLease();
        tv.restartTv(500);
        tv.observed(510,true);
        assertFalse(tv.playerRequested(512));
        tv.tvQuiet(512);
        assertEquals(0,tv.offer(520));
        assertFalse(tv.playerRequested(521));
        assertEquals(1250,tv.offer(900));
        assertTrue(tv.playerRequested(2149));
        assertFalse(tv.playerRequested(2150));
        tv.clear();
        assertFalse(tv.tvLocal(2150));
        assertTrue(tv.tvLocal(2500));
    }

    @Test public void overlappingChecksNeverGiveBothCapturesPermission() {
        RouteLease tv=new RouteLease(), box=new RouteLease();
        tv.restartTv(0);
        int tvFrames=0, playerFrames=0;
        for (long t=0;t<60000;t+=10) {
            if (t%1300==0) tv.observed(t,t%5200<2600);
            if (t%200==0 && !tv.tvLocal(t)) tv.tvQuiet(t);
            if (t%400==0 && (t%3200)<2400) box.received(t-10,t,tv.offer(t));
            boolean local=tv.tvLocal(t), remote=box.left(t)>0;
            assertFalse(local && remote);
            if (local) tvFrames++;
            if (remote) playerFrames++;
        }
        assertTrue(tvFrames>0 && playerFrames>0);
    }

    @Test public void offlineLateInvalidAndSwitchedInputsFailClosed() {
        RouteLease box=new RouteLease();
        for (int value : new int[]{0,-1,Integer.MAX_VALUE,RouteLease.MAX_MS+1}) {
            box.received(100,101,2000);
            box.received(110,120,value);
            assertEquals(0,box.left(120));
        }
        box.received(100,501,4500);
        assertEquals(0,box.left(502));
        box.received(700,800,2200);
        box.clear();
        assertEquals(0,box.left(800));
    }
    @Test public void aDelayedPositiveReplyCanOnlyShortenAnExistingLease() {
        RouteLease player=new RouteLease();
        player.received(0,30,1250);
        player.received(430,910,1250);
        assertEquals(340,player.left(910));
        assertEquals(0,player.left(1250));
        player.received(1400,1820,1250);
        assertEquals(0,player.left(1821));
        player.received(2000,2030,1250);
        player.received(2430,2910,550);
        assertEquals(70,player.left(2910));
        player.received(2940,3350,1250);
        assertEquals(0,player.left(3350));
    }

    @Test public void nextOnTimeResponseArrivesWithinTheOriginalGrant() {
        RouteLease player=new RouteLease();
        player.received(0,30,1250);
        long next=30+RouteLease.pollDelay(0,30);
        assertEquals(430,next);
        long late=next+480;
        player.received(next,late,1250);
        long retry=late+RouteLease.pollDelay(next,late);
        assertEquals(1060,retry);
        assertTrue(player.left(retry+30)>0);
        player.received(retry,retry+30,1250);
        assertEquals(1220,player.left(retry+30));
    }

    @Test public void repeatedLateMessagesCannotKeepPowerOn() {
        RouteLease player=new RouteLease();
        player.received(0,30,1250);
        for (int i=430;i<10000;i+=630) {
            player.received(i,i+480,1250);
            assertEquals(Math.max(0,1250-(i+480)),player.left(i+480));
        }
    }

    @Test public void lateDenialOrInvalidTimingIsAlwaysFinal() {
        RouteLease player=new RouteLease();
        for (int value : new int[]{0,-1,6001,Integer.MAX_VALUE}) {
            player.received(0,30,1250);
            player.received(430,910,value);
            assertEquals(0,player.left(910));
        }
        player.received(0,30,1250);
        player.received(200,100,1250);
        assertEquals(0,player.left(100));
        player.received(0,30,1250);
        player.clear();
        player.received(430,910,1250);
        assertEquals(0,player.left(910));
    }
}
