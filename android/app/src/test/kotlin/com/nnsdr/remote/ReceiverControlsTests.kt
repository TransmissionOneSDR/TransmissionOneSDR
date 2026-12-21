package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ReceiverControlsTests {
    private fun model(vararg wire: String): RadioState {
        val m = RadioModel()
        for (w in wire) Tci.parse(w).forEach { m.apply(it) }
        return m.snapshot(0, true, "Ready")
    }

    @Test fun readsTheReceiverControlsTheServerReports() {
        val s = model(
            "agc_mode:0,med;", "rx_nb_enable_ex:0,true,0;", "rx_nb_enable_ex:0,false,1;", "rx_nr_enable:0,true;",
            "rx_anf_enable:0,true;", "rx_filter_width_ex:0,2400;", "sql_enable:0,true;", "sql_level:0,0.16;",
        )
        assertEquals("med", s.agc)
        assertTrue(s.nb1); assertFalse(s.nb2)
        assertTrue(s.nr); assertTrue(s.anf)
        assertEquals(2400, s.filterWidthHz)
        assertTrue(s.sqlOn)
        assertEquals(0.16, s.sqlLevel, 1e-9)
    }

    @Test fun ignoresReceiverTwoAndNonsense() {
        val s = model("rx_nr_enable:1,true;", "rx_filter_width_ex:0,50;", "rx_filter_width_ex:0,99999;", "agc_mode:1,fast;", "rx_nb_enable_ex:0,true,7;")
        assertFalse(s.nr)
        assertEquals(0, s.filterWidthHz)
        assertEquals("", s.agc)
        assertFalse(s.nb1); assertFalse(s.nb2)
    }

    @Test fun laterReportsReplaceEarlierOnes() {
        val s = model("rx_filter_width_ex:0,2400;", "rx_filter_width_ex:0,500;", "rx_nr_enable:0,true;", "rx_nr_enable:0,false;")
        assertEquals(500, s.filterWidthHz)
        assertFalse(s.nr)
    }

    @Test fun commandsHaveTheWireShapeTheServerExpects() {
        assertEquals("agc_mode:0,slow;", Tci.format("agc_mode", 0, "slow"))
        assertEquals("rx_nb_enable_ex:0,true,1;", Tci.format("rx_nb_enable_ex", 0, true, 1))
        assertEquals("rx_filter_width_ex:0,1800;", Tci.format("rx_filter_width_ex", 0, 1800))
    }

    @Test fun favouritesRoundTripAndRejectJunk() {
        val list = listOf(Favourite("20m FT8", 14_074_000, "USB"), Favourite("Net | with bar", 3_760_000, "LSB"))
        val back = Favourites.decode(Favourites.encode(list))
        assertEquals(2, back.size)
        assertEquals(Favourite("20m FT8", 14_074_000, "USB"), back[0])
        assertEquals("Net   with bar", back[1].name)   // the | became a space
        assertEquals(3_760_000L, back[1].freqHz)

        assertEquals(0, Favourites.decode("garbage\n12|USB|x\n99999999999|USB|x\n|USB|x").size)   // not a frequency, or out of range
        assertEquals(Bands.formatMhz(7_074_000), Favourites.decode("7074000|USB|").first().name)   // no name given: the frequency
    }

    @Test fun addingAnExistingFrequencyRenamesInsteadOfDuplicating() {
        var list = listOf(Favourite("old", 7_074_000, "USB"), Favourite("other", 3_760_000, "LSB"))
        list = Favourites.add(list, Favourite("new", 7_074_000, "USB"))
        assertEquals(2, list.size)
        assertEquals("new", list[0].name)
        assertEquals(1, Favourites.remove(list, 0).size)
    }

    @Test fun theListIsCapped() {
        var list = emptyList<Favourite>()
        for (i in 1..60) list = Favourites.add(list, Favourite("f$i", 1_000_000L + i * 1000L, "USB"))
        assertEquals(Favourites.MAX, list.size)
        assertEquals("f60", list[0].name)
    }
}
