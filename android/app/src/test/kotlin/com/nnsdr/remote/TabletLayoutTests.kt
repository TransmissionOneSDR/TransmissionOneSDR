package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class TabletLayoutTests {
    @Test
    fun everyLayoutFitsItsGridWithoutOverlaps() {
        for (layout in TabletLayout.values()) for (landscape in listOf(true, false)) {
            val grid = TabletLayouts.grid(layout, landscape)
            val taken = HashSet<Pair<Int, Int>>()
            for ((card, c) in grid.cells) {
                assertTrue("$layout $card off the grid", c.col >= 0 && c.row >= 0 && c.col + c.cols <= 12 && c.row + c.rows <= grid.rows)
                for (x in c.col until c.col + c.cols) for (y in c.row until c.row + c.rows) assertTrue("$layout $landscape $card overlaps", taken.add(x to y))
            }
            // Frequency, signal (which holds the console menu) and the talk button are always there.
            assertTrue(grid.cells.keys.containsAll(listOf(TabletCard.FREQ, TabletCard.SIGNAL, TabletCard.PTT)))
        }
    }

    @Test
    fun unknownSavedLayoutIsStandard() {
        assertEquals(TabletLayout.STANDARD, TabletLayouts.saved(null))
        assertEquals(TabletLayout.STANDARD, TabletLayouts.saved("nonsense"))
        assertEquals(TabletLayout.TWO_RECEIVERS, TabletLayouts.saved("TWO_RECEIVERS"))
    }

    @Test
    fun ritAndSplitFollowThePc() {
        val model = RadioModel()
        Tci.parse("rit_enable:0,true;split_enable:0,true;").forEach { model.apply(it) }
        val on = model.snapshot(0, true, "Ready")
        assertTrue(on.rit && on.split)
    }
}
