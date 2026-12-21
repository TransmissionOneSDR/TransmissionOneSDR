package com.nnsdr.remote

/** One DX cluster spot pushed by the PC (TCI `spot:CALL,MODE,FREQ_HZ,ARGB,TEXT;`). Information only. */
data class Spot(val call: String, val mode: String, val freqHz: Long, val text: String)

/** Pure helpers for showing and using spots; unit-tested. */
object Spots {
    private val digital = setOf("FT8", "FT4", "RTTY", "PSK", "PSK31", "PSK63", "JT65", "JT9", "JS8", "DIGI", "DATA", "MFSK", "OLIVIA", "SSTV")

    /** Only spots on the band the radio is tuned to (the spectrum shows a few tens of kHz, so other bands are noise). */
    fun onSameBand(all: List<Spot>, currentHz: Long): List<Spot> {
        val band = Bands.containing(currentHz) ?: return emptyList()
        return all.filter { it.freqHz in band.lowHz..band.highHz }
    }

    /** Mode to select when tuning to [spot]: what the cluster said, else the usual sideband for that frequency. */
    fun tuneMode(spot: Spot): String {
        val m = spot.mode.trim().uppercase()
        return when {
            m == "USB" -> "usb"
            m == "LSB" -> "lsb"
            m == "CW" -> "cwu"
            m == "AM" -> "am"
            m == "FM" || m == "NFM" -> "fm"
            m in digital || m.startsWith("PSK") -> "digu"
            spot.freqHz < 10_000_000L -> "lsb"
            else -> "usb"
        }
    }

    /** Position of [spot] across a spectrum of [spanHz] centred on [centerHz]: 0..1 when visible, else null. */
    fun position(spot: Spot, centerHz: Long, spanHz: Int): Float? {
        val f = 0.5f + (spot.freqHz - centerHz).toFloat() / spanHz
        return if (f in 0f..1f) f else null
    }

    /** The visible spot closest to a tap at [tapFraction], if within [tolFraction] of the display width. */
    fun hit(spots: List<Spot>, centerHz: Long, spanHz: Int, tapFraction: Float, tolFraction: Float): Spot? =
        spots.mapNotNull { s -> position(s, centerHz, spanHz)?.let { s to kotlin.math.abs(it - tapFraction) } }
            .filter { it.second <= tolFraction }.minByOrNull { it.second }?.first

    fun describe(s: Spot): String =
        String.format(java.util.Locale.US, "%.1f kHz  %s  %s  %s", s.freqHz / 1000.0, s.call, s.mode, s.text).trim()
}
