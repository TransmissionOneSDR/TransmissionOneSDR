package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RadioModelTests {
    private fun feed(m: RadioModel, text: String) = Tci.parse(text).forEach { m.apply(it) }

    @Test fun tracksReceiverOneAlone() {
        val m = RadioModel()
        feed(m, "vfo:0,0,11630000;modulation:0,am;rx_volume:0,0,40;rx_channel_sensors:0,0,-74.0;ready;")
        val s = m.snapshot(0, true, "Ready")
        assertEquals(11_630_000L, s.freqHz); assertEquals("AM", s.mode); assertEquals(40, s.volume)
        assertEquals(-74.0, s.smeterDbm, 1e-9); assertTrue(s.ready); assertFalse(s.rx2Available)
    }

    @Test fun rx2AppearsOnlyOnceTheServerMentionsIt() {
        val m = RadioModel()
        feed(m, "vfo:0,0,7100000;")
        assertFalse(m.rx2Available)
        assertEquals(0, m.snapshot(1, true, "Ready").rx) // asking for RX2 before it exists stays on RX1
        feed(m, "vfo:1,0,14200000;modulation:1,usb;rx_volume:1,0,25;rx_channel_sensors:1,0,-90.5;")
        assertTrue(m.rx2Available)
        val s2 = m.snapshot(1, true, "Ready")
        assertEquals(1, s2.rx); assertEquals(14_200_000L, s2.freqHz); assertEquals("USB", s2.mode)
        assertEquals(25, s2.volume); assertEquals(-90.5, s2.smeterDbm, 1e-9)
        assertEquals(7_100_000L, m.snapshot(0, true, "Ready").freqHz) // RX1 untouched
    }

    @Test fun snapshotCarriesBothReceiversAtOnce() {
        val m = RadioModel()
        feed(m, "vfo:0,0,7100000;modulation:0,lsb;rx_channel_sensors:0,0,-80.0;")
        assertEquals(RxInfo(), m.snapshot(0, true, "Ready").rx2) // RX2 not enabled: nothing to show
        feed(m, "vfo:1,0,14200000;modulation:1,usb;rx_volume:1,0,25;rx_channel_sensors:1,0,-90.5;")
        val s = m.snapshot(0, true, "Ready") // RX1 selected, yet RX2's details are present
        assertEquals(7_100_000L, s.rx1.freqHz); assertEquals("LSB", s.rx1.mode); assertEquals(-80.0, s.rx1.smeterDbm, 1e-9)
        assertEquals(14_200_000L, s.rx2.freqHz); assertEquals("USB", s.rx2.mode); assertEquals(25, s.rx2.volume)
        assertEquals(-90.5, s.rx2.smeterDbm, 1e-9)
    }

    @Test fun ignoresOutOfRangeReceiversAndJunk() {
        val m = RadioModel()
        feed(m, "vfo:5,0,1000000;vfo:0,1,999;vfo:0,0,notanumber;rx_volume:0,0;modulation:9,usb;")
        val s = m.snapshot(0, true, "x")
        assertEquals(0L, s.freqHz); assertEquals(0, s.volume); assertEquals("", s.mode); assertFalse(s.rx2Available)
    }

    @Test fun transmitStateIsTransceiverZeroOnly() {
        val m = RadioModel()
        feed(m, "trx:1,true;tune:1,true;")
        assertFalse(m.transmitting); assertFalse(m.tuning)
        feed(m, "trx:0,true;tx_sensors:0,-30.0,4.5,4.5,1.3;")
        assertTrue(m.transmitting); assertEquals(4.5, m.txPowerW, 1e-9); assertEquals(1.3, m.swr, 1e-9)
    }
}

class RadioModelTrxCountTests {
    private fun feed(m: RadioModel, text: String) = Tci.parse(text).forEach { m.apply(it) }

    @Test fun rx2AppearsAndVanishesWithTheReceiverCount() {
        val m = RadioModel()
        feed(m, "trx_count:1;vfo:0,0,7100000;")
        assertFalse(m.rx2Available)
        feed(m, "trx_count:2;") // RX2 switched on at the PC, no reconnect
        assertTrue(m.rx2Available)
        feed(m, "vfo:1,0,14200000;")
        assertEquals(14_200_000L, m.snapshot(1, true, "Ready").freqHz)
        feed(m, "trx_count:1;") // and off again
        assertFalse(m.rx2Available)
        assertEquals(0, m.snapshot(1, true, "Ready").rx) // a phone still asking for RX2 lands on RX1
        assertEquals(7_100_000L, m.snapshot(0, true, "Ready").freqHz)
        feed(m, "trx_count:2;vfo:1,0,3700000;")
        assertEquals(3_700_000L, m.snapshot(1, true, "Ready").freqHz) // stale RX2 state was cleared, new one used
    }
}

class PrefillPolicyTests {
    @Test fun waitsForTheCushionThenPlays() {
        val p = PrefillPolicy(2400)
        assertEquals(PrefillPolicy.Action.NONE, p.update(0))
        assertEquals(PrefillPolicy.Action.NONE, p.update(2399))
        assertEquals(PrefillPolicy.Action.START, p.update(2400))
        assertEquals(PrefillPolicy.Action.NONE, p.update(1000)); assertTrue(p.playing)
    }

    @Test fun pausesOnUnderrunAndRefillsBeforeResuming() {
        val p = PrefillPolicy(2400)
        p.update(5000)
        assertEquals(PrefillPolicy.Action.PAUSE, p.update(0))
        assertFalse(p.playing)
        assertEquals(PrefillPolicy.Action.NONE, p.update(600)) // not enough yet - stay paused, no stutter
        assertEquals(PrefillPolicy.Action.START, p.update(2500))
    }
}

class SpotsTests {
    private fun feed(m: RadioModel, text: String) = Tci.parse(text).forEach { m.apply(it) }

    @Test fun modelTracksSpotsNewestFirstAndDeletes() {
        val m = RadioModel()
        feed(m, "spot:K1ABC,USB,14250000,4294955104,1234 big signal;spot:DL2XYZ,CW,14010000,4284546912,0000 x;")
        assertEquals(listOf("DL2XYZ", "K1ABC"), m.snapshot(0, true, "").spots.map { it.call })
        feed(m, "spot:K1ABC,USB,14251000,1,moved;") // an update counts as newest again
        assertEquals(listOf("K1ABC", "DL2XYZ"), m.snapshot(0, true, "").spots.map { it.call })
        assertEquals(14_251_000L, m.snapshot(0, true, "").spots[0].freqHz)
        feed(m, "spot_delete:DL2XYZ;spot:BAD,USB,notanumber,1,x;spot:,USB,14000000,1,nocall;")
        assertEquals(listOf("K1ABC"), m.snapshot(0, true, "").spots.map { it.call })
        feed(m, "clear_spots;")
        assertTrue(m.snapshot(0, true, "").spots.isEmpty())
    }

    @Test fun onlyTheCurrentBandIsShown() {
        val all = listOf(Spot("A", "USB", 14_250_000, ""), Spot("B", "CW", 7_010_000, ""), Spot("C", "FT8", 14_074_000, ""))
        assertEquals(listOf("A", "C"), Spots.onSameBand(all, 14_200_000).map { it.call })
        assertEquals(listOf("B"), Spots.onSameBand(all, 7_100_000).map { it.call })
        assertTrue(Spots.onSameBand(all, 5_000_000).isEmpty()) // between bands: nothing
        assertEquals(listOf("A"), Spots.onSameBand(listOf(Spot("A", "AM", 27_185_000, "")), 27_300_000).map { it.call }) // 11m CB
    }

    @Test fun modeChoiceUsesTheSpotThenTheUsualSideband() {
        assertEquals("cwu", Spots.tuneMode(Spot("A", "CW", 14_010_000, "")))
        assertEquals("digu", Spots.tuneMode(Spot("A", "FT8", 14_074_000, "")))
        assertEquals("lsb", Spots.tuneMode(Spot("A", "", 7_150_000, "")))
        assertEquals("usb", Spots.tuneMode(Spot("A", "", 14_250_000, "")))
        assertEquals("usb", Spots.tuneMode(Spot("A", "usb", 3_700_000, "")))
    }

    @Test fun tapHitsTheNearestVisibleMarkerOnly() {
        val a = Spot("A", "USB", 14_200_000, ""); val b = Spot("B", "USB", 14_205_000, ""); val far = Spot("F", "USB", 14_260_000, "")
        val spots = listOf(a, b, far)
        assertEquals(0.5f, Spots.position(a, 14_200_000, 48_000)!!, 1e-6f)
        assertEquals(null, Spots.position(far, 14_200_000, 48_000)) // outside the 48 kHz view
        assertEquals(b, Spots.hit(spots, 14_200_000, 48_000, 0.5f + 5f / 48f, 0.03f))
        assertEquals(a, Spots.hit(spots, 14_200_000, 48_000, 0.51f, 0.03f))
        assertEquals(null, Spots.hit(spots, 14_200_000, 48_000, 0.8f, 0.03f)) // empty water: falls through to tap-to-tune
    }
}
