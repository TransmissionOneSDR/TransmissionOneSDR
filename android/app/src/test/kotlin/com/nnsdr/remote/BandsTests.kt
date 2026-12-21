package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class BandsTests {
    @Test fun parsesUserInput() {
        assertEquals(7_074_000L, Bands.parseFrequency("7.074"))
        assertEquals(7_074_000L, Bands.parseFrequency("7.074 MHz"))
        assertEquals(7_074_000L, Bands.parseFrequency("7,074"))
        assertEquals(7_074_000L, Bands.parseFrequency("7074"))
        assertEquals(7_074_000L, Bands.parseFrequency("7074 kHz"))
        assertEquals(27_185_000L, Bands.parseFrequency("27185000"))
        assertEquals(14_200_000L, Bands.parseFrequency("14.2m"))
    }

    @Test fun rejectsJunkAndOutOfRange() {
        assertNull(Bands.parseFrequency(""))
        assertNull(Bands.parseFrequency("abc"))
        assertNull(Bands.parseFrequency("-7"))
        assertNull(Bands.parseFrequency("7.0.7"))
        assertNull(Bands.parseFrequency("0.01"))
        assertNull(Bands.parseFrequency("900000000"))
    }

    @Test fun bandLookup() {
        assertEquals("11m", Bands.containing(27_185_000)?.name)
        assertEquals("40", Bands.containing(7_074_000)?.name)
        assertNull(Bands.containing(5_000_000))
    }

    @Test fun bandStartsAreInsideTheirBands() {
        for (b in Bands.all) assertEquals(b.name, Bands.containing(b.startHz)?.name)
    }

    @Test fun steppingSnapsToTheGrid() {
        assertEquals(7_075_000L, Bands.stepped(7_074_300, 1, 1000))
        assertEquals(7_073_000L, Bands.stepped(7_074_300, -1, 1000))
        assertEquals(27_186_000L, Bands.stepped(27_185_000, 1, 1000))
        assertEquals(100_000L, Bands.stepped(100_000, -1, 10_000))
    }

    @Test fun backoffGrowsAndCaps() {
        val b = Backoff()
        assertEquals(listOf(1000L, 2000L, 4000L, 8000L, 15000L, 15000L), List(6) { b.nextDelayMs() })
        b.reset()
        assertEquals(1000L, b.nextDelayMs())
    }
}

class SpectrumMathTests {
    @Test fun centreTapKeepsFrequencyAndEdgesSpanTheBandwidth() {
        assertEquals(27_185_000L, SpectrumMath.tapToHz(27_185_000, 0.5f, 48000))
        assertEquals(27_161_000L, SpectrumMath.tapToHz(27_185_000, 0f, 48000))
        assertEquals(27_209_000L, SpectrumMath.tapToHz(27_185_000, 1f, 48000))
        assertEquals(27_191_000L, SpectrumMath.tapToHz(27_185_000, 0.625f, 48000))
    }
    @Test fun roundsToTheGridAndClampsInput() {
        assertEquals(7_074_100L, SpectrumMath.tapToHz(7_074_000, 0.5f + 60f / 48000f, 48000))
        assertEquals(27_209_000L, SpectrumMath.tapToHz(27_185_000, 5f, 48000))
    }
}
