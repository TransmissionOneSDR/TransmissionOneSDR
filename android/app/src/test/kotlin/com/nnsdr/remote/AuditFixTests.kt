package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class AuditFixTests {
    @Test fun aNarrowSignalSurvivesSqueezing() {
        val db = FloatArray(1024) { -110f }
        db[513] = -40f
        val out = FloatArray(256)
        SpectrumAnalyzer.peaks(db, out)
        assertEquals(-40f, out[128], 0f)
        assertEquals(1, out.count { it > -100f })
    }

    @Test fun linesAreHandedToTheScreenNoFasterThanAsked() {
        var now = 0L
        var lines = 0
        val a = SpectrumAnalyzer(256, 50, { now }) { lines++ }
        repeat(100) { a.feed(FloatArray(512)); now += 10 } // one block every 10 ms for a second
        assertEquals(20, lines)
    }

    @Test fun audioBeyondTwiceTheCushionIsDroppedOnlyWhilePlaying() {
        val p = PrefillPolicy(2400)
        assertFalse(p.tooMuch(9000))
        p.update(2400)
        assertFalse(p.tooMuch(4800))
        assertTrue(p.tooMuch(4801))
    }

    @Test fun aHeldTransmitButtonGivesUpOnlyAfterTheGraceTime() {
        assertFalse(TxWatch.ended(500, false))
        assertFalse(TxWatch.ended(5000, true))
        assertTrue(TxWatch.ended(2000, false))
    }
}
