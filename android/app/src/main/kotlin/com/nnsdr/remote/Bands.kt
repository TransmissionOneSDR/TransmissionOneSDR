package com.nnsdr.remote

data class Band(val name: String, val lowHz: Long, val highHz: Long, val startHz: Long, val mode: String)

object Bands {
    val all = listOf(
        Band("160", 1_800_000, 2_000_000, 1_850_000, "lsb"),
        Band("80", 3_500_000, 4_000_000, 3_700_000, "lsb"),
        Band("40", 7_000_000, 7_300_000, 7_100_000, "lsb"),
        Band("30", 10_100_000, 10_150_000, 10_120_000, "cwu"),
        Band("20", 14_000_000, 14_350_000, 14_200_000, "usb"),
        Band("17", 18_068_000, 18_168_000, 18_120_000, "usb"),
        Band("15", 21_000_000, 21_450_000, 21_200_000, "usb"),
        Band("12", 24_890_000, 24_990_000, 24_940_000, "usb"),
        Band("11m", 26_965_000, 27_405_000, 27_185_000, "usb"),
        Band("10", 28_000_000, 29_700_000, 28_400_000, "usb"),
    )

    /** The band whose range contains [hz], or null. */
    fun formatMhz(hz: Long): String = String.format(java.util.Locale.US, "%.6f MHz", hz / 1e6)

    fun containing(hz: Long): Band? = all.firstOrNull { hz in it.lowHz..it.highHz }

    /** "20 m", "11 m": the band's name as a person reads it. */
    fun label(band: Band): String = band.name.removeSuffix("m") + " m"

    val steps = listOf(10L, 100L, 1_000L, 5_000L, 10_000L)

    /**
     * Parses what a person types: "7.074" or "7.074 MHz" -> MHz, "7074 kHz", "7074000" -> Hz.
     * A bare number is read as MHz when below 1000, kHz when below 100000, else Hz.
     * Returns null for junk or anything outside 100 kHz..60 MHz.
     */
    fun parseFrequency(text: String): Long? {
        val t = text.trim().lowercase().replace(",", ".")
        val m = Regex("""^(\d+(?:\.\d+)?)\s*(mhz|khz|hz|m|k)?$""").matchEntire(t) ?: return null
        val value = m.groupValues[1].toDoubleOrNull() ?: return null
        val hz = when (m.groupValues[2]) {
            "mhz", "m" -> value * 1_000_000
            "khz", "k" -> value * 1_000
            "hz" -> value
            else -> if (value < 1000) value * 1_000_000 else if (value < 100_000) value * 1_000 else value
        }
        val rounded = Math.round(hz)
        return if (rounded in 100_000L..60_000_000L) rounded else null
    }

    /** Snaps to the step grid so repeated presses stay on round numbers. */
    fun stepped(current: Long, delta: Long, step: Long): Long {
        val target = current + delta * step
        val snapped = Math.round(target.toDouble() / step) * step
        return snapped.coerceIn(100_000L, 60_000_000L)
    }
}

/** When a held talk or TUNE button should give up: the PC has had time to start and is not transmitting. */
object TxWatch {
    const val GRACE_MS = 1500L
    fun ended(heldMs: Long, transmitting: Boolean): Boolean = heldMs > GRACE_MS && !transmitting
}

/** Reconnect timing: 1, 2, 4, 8, 15 s (capped), reset by a successful session. */
class Backoff {
    private var attempt = 0
    fun nextDelayMs(): Long { val d = minOf(15_000L, 1000L shl minOf(attempt, 4)); attempt++; return d }
    fun reset() { attempt = 0 }
}

object SpectrumMath {
    /** Frequency under a tap at [fraction] (0..1 across the display) of an IQ span centred on [centerHz]. */
    fun tapToHz(centerHz: Long, fraction: Float, spanHz: Int, roundTo: Long = 100): Long {
        val offset = (fraction.coerceIn(0f, 1f) - 0.5) * spanHz
        val raw = centerHz + Math.round(offset)
        return (Math.round(raw.toDouble() / roundTo) * roundTo).coerceIn(100_000L, 60_000_000L)
    }
}
