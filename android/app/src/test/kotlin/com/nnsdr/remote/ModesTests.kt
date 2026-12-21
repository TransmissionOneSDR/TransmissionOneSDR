package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Test

class ModesTests {
    @Test
    fun offersEveryModeTheServerTakesOnce() {
        // kAllTciModes in the PC program's src/hl2/tci/tci_mode_mapper.cpp
        val server = setOf("AM", "SAM", "DSB", "LSB", "USB", "FM", "DIGL", "DIGU", "CWL", "CWU")
        assertEquals(server, Modes.all.toSet())
        assertEquals(server.size, Modes.all.size)
    }

    @Test
    fun rowsAreTheSameLengthSoTheButtonsLineUp() {
        assertEquals(1, Modes.rows.map { it.size }.distinct().size)
    }
}

class BandLabelTests {
    @Test
    fun everyBandReadsAsMetres() {
        assertEquals(listOf("160 m", "80 m", "40 m", "30 m", "20 m", "17 m", "15 m", "12 m", "11 m", "10 m"), Bands.all.map { Bands.label(it) })
    }
}
