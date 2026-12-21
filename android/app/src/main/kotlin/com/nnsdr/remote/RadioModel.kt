package com.nnsdr.remote

/** What the server last said about one receiver (the tablet layout shows both at once). */
data class RxInfo(val freqHz: Long = 0, val mode: String = "", val volume: Int = 0, val smeterDbm: Double = -140.0)

/** Radio state as last reported by the server, for the receiver currently selected on the phone. */
data class RadioState(
    val connected: Boolean = false,
    val ready: Boolean = false,
    val rx: Int = 0,
    val rx2Available: Boolean = false,
    val freqHz: Long = 0,
    val mode: String = "",
    val volume: Int = 0,
    val smeterDbm: Double = -140.0,
    val transmitting: Boolean = false,
    val tuning: Boolean = false,
    val txPowerW: Double = 0.0,
    val swr: Double = 1.0,
    val status: String = "Disconnected",
    val spots: List<Spot> = emptyList(), // newest first, every band; filter with Spots.onSameBand
    val rx1: RxInfo = RxInfo(),          // both receivers whichever is selected (used by the tablet layout)
    val rx2: RxInfo = RxInfo(),
    // Receiver controls the PC reports for RX1 (see ReceiverControls).
    val agc: String = "",         // off / long / slow / med / fast / custom
    val nb1: Boolean = false,
    val nb2: Boolean = false,
    val nr: Boolean = false,
    val anf: Boolean = false,      // the notch
    val filterWidthHz: Int = 0,    // 0 = not reported (an older PC program)
    val sqlOn: Boolean = false,
    val sqlLevel: Double = 0.0,
    val rit: Boolean = false,
    val split: Boolean = false,
)

/**
 * Applies server commands to per-receiver state. Pure (no network) so it is unit-tested.
 * RX2 "exists" once the server has said anything about receiver 1 (it only does while RX2 is enabled).
 */
class RadioModel {
    private class Rx { var freq = 0L; var mode = ""; var volume = 0; var smeter = -140.0 }

    private val rxs = arrayOf(Rx(), Rx())
    var rx2Available = false
        private set
    var transmitting = false; private set
    var tuning = false; private set
    var txPowerW = 0.0; private set
    var swr = 1.0; private set
    var ready = false; private set
    private var agc = ""
    private var nb1 = false; private var nb2 = false; private var nr = false; private var anf = false
    private var filterWidthHz = 0
    private var sqlOn = false; private var sqlLevel = 0.0
    private var rit = false; private var split = false

    // Insertion order = arrival order; an updated spot is re-inserted so it counts as newest.
    private val spotMap = LinkedHashMap<String, Spot>()
    private var spotCache: List<Spot>? = null

    fun apply(c: TciCommand) {
        val rx = c.int(0)?.takeIf { it in 0..1 }
        when (c.name) {
            "ready" -> ready = true
            "spot" -> {
                val call = c.args.getOrNull(0)?.trim().orEmpty()
                val hz = c.args.getOrNull(2)?.trim()?.toLongOrNull()
                if (call.isNotEmpty() && hz != null && hz > 0) {
                    spotMap.remove(call)
                    spotMap[call] = Spot(call, c.args.getOrNull(1)?.trim().orEmpty(), hz, c.args.getOrNull(4)?.trim().orEmpty())
                    spotCache = null
                }
            }
            "spot_delete" -> c.args.getOrNull(0)?.trim()?.let { if (spotMap.remove(it) != null) spotCache = null }
            "clear_spots" -> { spotMap.clear(); spotCache = null }
            // The server re-announces the receiver count when RX2 is switched on or off on the PC, so RX2 can
            // appear or vanish without a reconnect.
            "trx_count" -> c.int(0)?.let { n -> if (n >= 2) rx2Available = true else { rx2Available = false; rxs[1] = Rx() } }
            "vfo" -> if (rx != null && c.int(1) == 0) c.args.getOrNull(2)?.trim()?.toLongOrNull()?.let { seen(rx); rxs[rx].freq = it }
            "modulation" -> if (rx != null) c.args.getOrNull(1)?.trim()?.uppercase()?.let { seen(rx); rxs[rx].mode = it }
            "rx_volume" -> if (rx != null) c.int(2)?.let { seen(rx); rxs[rx].volume = it }
            "rx_channel_sensors" -> if (rx != null) c.double(2)?.let { seen(rx); rxs[rx].smeter = it }
            "trx" -> if (c.int(0) == 0) c.bool(1)?.let { transmitting = it }
            "tune" -> if (c.int(0) == 0) c.bool(1)?.let { tuning = it }
            // RX1 receiver controls: the PC applies and reports these for receiver 0 only.
            "agc_mode" -> if (c.int(0) == 0) c.args.getOrNull(1)?.trim()?.lowercase()?.let { agc = it }
            "rx_nb_enable_ex" -> if (c.int(0) == 0) c.bool(1)?.let { on -> when (c.int(2)) { 0 -> nb1 = on; 1 -> nb2 = on } }
            "rx_nr_enable" -> if (c.int(0) == 0) c.bool(1)?.let { nr = it }
            "rx_anf_enable" -> if (c.int(0) == 0) c.bool(1)?.let { anf = it }
            "rx_filter_width_ex" -> if (c.int(0) == 0) c.int(1)?.takeIf { it in 100..10_000 }?.let { filterWidthHz = it }
            "rit_enable" -> if (c.int(0) == 0) c.bool(1)?.let { rit = it }
            "split_enable" -> if (c.int(0) == 0) c.bool(1)?.let { split = it }
            "sql_enable" -> if (c.int(0) == 0) c.bool(1)?.let { sqlOn = it }
            "sql_level" -> if (c.int(0) == 0) c.double(1)?.let { sqlLevel = it }
            "tx_sensors" -> { txPowerW = c.double(2) ?: txPowerW; swr = c.double(4) ?: swr }
        }
    }

    private fun seen(rx: Int) { if (rx == 1) rx2Available = true }

    private fun info(i: Int) = rxs[i].let { RxInfo(it.freq, it.mode, it.volume, it.smeter) }

    fun snapshot(selected: Int, connected: Boolean, status: String): RadioState {
        val r = rxs[if (selected == 1 && rx2Available) 1 else 0]
        return RadioState(
            connected = connected, ready = ready, rx = if (selected == 1 && rx2Available) 1 else 0,
            rx2Available = rx2Available, freqHz = r.freq, mode = r.mode, volume = r.volume, smeterDbm = r.smeter,
            transmitting = transmitting, tuning = tuning, txPowerW = txPowerW, swr = swr, status = status,
            spots = spotCache ?: spotMap.values.reversed().also { spotCache = it },
            rx1 = info(0), rx2 = if (rx2Available) info(1) else RxInfo(),
            agc = agc, nb1 = nb1, nb2 = nb2, nr = nr, anf = anf, filterWidthHz = filterWidthHz, sqlOn = sqlOn, sqlLevel = sqlLevel,
            rit = rit, split = split,
        )
    }
}
