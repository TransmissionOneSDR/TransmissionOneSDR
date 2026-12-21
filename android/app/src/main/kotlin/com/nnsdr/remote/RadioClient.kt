package com.nnsdr.remote

import android.os.Handler
import android.os.HandlerThread
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okio.ByteString
import okio.ByteString.Companion.toByteString
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong

/**
 * WebSocket TCI client. OkHttp's reader thread only enqueues: everything else (parsing, FFT, audio) runs
 * on a worker thread, so a slow phone can never delay the pong that keeps the link alive. If the worker
 * falls behind, stream blocks are dropped (never text commands). Callbacks arrive on the worker thread.
 */
class RadioClient(
    private val onState: (RadioState) -> Unit,
    private val onAudio: (FloatArray, Int) -> Unit,
    private val onIq: (Int, FloatArray) -> Unit, // receiver, interleaved I/Q
    private val onLine: (Int, FloatArray) -> Unit = { _, _ -> }, // receiver, a spectrum line in dB worked out by the PC
) {
    companion object {
        const val RX_AUDIO_RATE = 24000
        const val TX_AUDIO_RATE = 8000
        private const val MAX_QUEUED_BLOCKS = 24
    }

    private val http = OkHttpClient.Builder().pingInterval(10, TimeUnit.SECONDS).readTimeout(0, TimeUnit.MILLISECONDS).build()
    private val worker = HandlerThread("radio-rx").also { it.start() }
    private val work = Handler(worker.looper)

    @Volatile private var socket: WebSocket? = null
    private var model = RadioModel()
    private var connected = false
    private var status = "Disconnected"

    private val queued = AtomicInteger(0)
    private val textCount = AtomicLong(0)
    private val audioCount = AtomicLong(0)
    private val iqCount = AtomicLong(0)
    private val droppedCount = AtomicLong(0)
    private val bytesIn = AtomicLong(0)
    @Volatile private var lastError = ""
    @Volatile private var iqWanted = true
    private var diagMarkTime = System.currentTimeMillis()
    private var diagMarkBytes = 0L

    /** Ask the PC for compressed audio and ready-made spectrum lines. An older PC program never offers them. */
    @Volatile var compress = true
        private set
    @Volatile private var pcOffers = false
    private var rxDecoder: OpusRxDecoder? = null // worker thread only
    private var txEncoder: OpusTxEncoder? = null
    private var txEncoderFailed = false
    private val lowData get() = compress && pcOffers
    private val txLock = Any() // not the client's own lock: the mic thread must not wait on message handling

    private fun releaseDecoder() { work.post { rxDecoder?.release(); rxDecoder = null } }

    private fun spectrum(rx: Int, on: Boolean) {
        send(if (lowData) Tci.format("nn_spec", rx, on) else Tci.format(if (on) "iq_start" else "iq_stop", rx))
    }

    /** Switching while connected moves the running streams across. */
    fun setCompression(on: Boolean) {
        if (on == compress) return
        val running = if (connected && iqWanted) iqReceivers() else emptyList()
        for (rx in running) spectrum(rx, false)
        compress = on
        if (connected && pcOffers) send(Tci.format("nn_opus", on))
        for (rx in running) spectrum(rx, true)
    }

    /** Talk audio from the microphone thread: Opus where the PC and this phone both can, else uncompressed. */
    fun sendTxAudio(pcm: ShortArray, count: Int): Unit = synchronized(txLock) {
        if (lowData && txEncoder == null && !txEncoderFailed) {
            txEncoder = try { OpusTxEncoder() } catch (e: Exception) { txEncoderFailed = true; null }
        }
        val encoder = txEncoder
        if (!lowData || encoder == null) { sendBinary(StreamCodec.buildTxAudio(TX_AUDIO_RATE, pcm, count)); return@synchronized }
        try { encoder.encode(pcm, count) { sendBinary(PhoneStreams.txBlock(it)) } }
        catch (e: Exception) { lastError = "mic encoder: ${e.message}"; txEncoder?.release(); txEncoder = null; txEncoderFailed = true }
    }

    /** End of an over: send what the compressor still holds before closing it. */
    fun endTxAudio(): Unit = synchronized(txLock) {
        txEncoder?.let { e -> runCatching { e.finish { sendBinary(PhoneStreams.txBlock(it)) } }; e.release() }
        txEncoder = null
    }

    /**
     * Tablet layout: the spectrum of BOTH receivers is streamed (RX2 once it exists) while audio, and the controls,
     * still follow [selectedRx]. Set before connecting. Off (the phone) = only the selected receiver's spectrum.
     */
    @Volatile var dualSpectrum = false
    @Volatile private var rx2IqStarted = false

    /** Receiver the phone is showing/controlling/listening to (0 = RX1, 1 = RX2). PTT is always transceiver 0. */
    @Volatile var selectedRx = 0
        private set
    @Volatile var state = RadioState()
        private set

    private fun publish() {
        val s = synchronized(this) {
            if (selectedRx == 1 && !model.rx2Available) selectedRx = 0
            model.snapshot(selectedRx, connected, status).also { state = it }
        }
        onState(s)
    }

    private fun setStatus(newStatus: String, isConnected: Boolean = false) {
        synchronized(this) {
            connected = isConnected
            status = newStatus
            if (!isConnected) { model = RadioModel(); selectedRx = 0; rx2IqStarted = false; pcOffers = false }
        }
        publish()
    }

    fun connect(host: String, port: Int, token: String) {
        disconnect()
        val t = token.trim()
        val url = "ws://$host:$port/" + if (t.isEmpty()) "" else "?token=" + java.net.URLEncoder.encode(t, "UTF-8")
        for (c in listOf(textCount, audioCount, iqCount, droppedCount, bytesIn)) c.set(0)
        queued.set(0)
        lastError = ""
        diagMarkTime = System.currentTimeMillis(); diagMarkBytes = 0
        setStatus("Connecting...")
        val req = try { Request.Builder().url(url).build() } catch (e: IllegalArgumentException) {
            setStatus("Bad address"); return
        }
        socket = http.newWebSocket(req, object : WebSocketListener() {
            override fun onOpen(ws: WebSocket, response: Response) {
                work.post { if (socket === ws) { setStatus("Connected", true); sendInit(ws) } }
            }
            override fun onMessage(ws: WebSocket, text: String) {
                bytesIn.addAndGet(text.length.toLong())
                textCount.incrementAndGet()
                work.post { if (socket === ws) safely { handleText(text) } }
            }
            override fun onMessage(ws: WebSocket, bytes: ByteString) {
                bytesIn.addAndGet(bytes.size.toLong())
                if (queued.incrementAndGet() > MAX_QUEUED_BLOCKS) {
                    queued.decrementAndGet(); droppedCount.incrementAndGet(); return
                }
                work.post {
                    try { if (socket === ws) safely { handleBinary(bytes.toByteArray()) } } finally { queued.decrementAndGet() }
                }
            }
            // The server ends a session with a close frame (bad token, server stopped, ...). We must answer it,
            // otherwise the socket sits half-open showing "Connected" with nothing arriving.
            override fun onClosing(ws: WebSocket, code: Int, reason: String) {
                ws.close(code, reason)
                work.post {
                    if (socket === ws) {
                        socket = null
                        lastError = "server closed $code $reason"
                        setStatus(if (code == 1008) "Refused: ${reason.ifEmpty { "not allowed" }}" else "Disconnected")
                    }
                }
            }
            override fun onClosed(ws: WebSocket, code: Int, reason: String) {
                work.post { if (socket === ws) { socket = null; lastError = "closed $code $reason"; setStatus("Disconnected") } }
            }
            override fun onFailure(ws: WebSocket, t: Throwable, response: Response?) {
                work.post {
                    if (socket === ws) {
                        socket = null
                        lastError = t.message ?: t.javaClass.simpleName
                        setStatus(if (response?.code == 401 || response?.code == 403) "Refused (token?)" else "Failed: $lastError")
                    }
                }
            }
        })
    }

    /** A bug in message handling must never silently kill the link - it is reported instead. */
    private inline fun safely(block: () -> Unit) {
        try { block() } catch (e: Exception) { lastError = "handler: ${e.javaClass.simpleName} ${e.message ?: ""}" }
    }

    private fun sendInit(ws: WebSocket) {
        pcOffers = false
        synchronized(txLock) { txEncoderFailed = false } // a new session tries the mic compressor again
        for (c in listOf(
            Tci.format("nn_phone", 1),
            Tci.format("audio_samplerate", RX_AUDIO_RATE),
            Tci.format("audio_stream_sample_type", "int16"),
            Tci.format("audio_stream_channels", 1),
            Tci.format("iq_samplerate", 48000),
            Tci.format("rx_sensors_enable", true, 200),
            Tci.format("tx_sensors_enable", true, 200),
            Tci.format("audio_start", 0),
        )) ws.send(c)
        if (iqWanted) ws.send(Tci.format("iq_start", 0))
    }

    fun disconnect() {
        val s = socket
        socket = null
        s?.close(1000, "bye")
        releaseDecoder()
        if (connected) setStatus("Disconnected")
    }

    /** Switches the receiver that is displayed, controlled and heard. Ignored until RX2 exists. */
    fun selectReceiver(rx: Int) {
        val target = if (rx == 1 && state.rx2Available) 1 else 0
        val old = selectedRx
        if (target == old || !connected) return
        selectedRx = target
        send(Tci.format("audio_stop", old))
        if (!dualSpectrum) spectrum(old, false) // dual: both spectra keep running, only the audio moves
        send(Tci.format("audio_start", target))
        if (iqWanted && !dualSpectrum) spectrum(target, true)
        work.post { publish() }
    }

    /** Receivers whose spectrum is currently streamed. */
    private fun iqReceivers(): List<Int> =
        if (dualSpectrum) (if (model.rx2Available) listOf(0, 1) else listOf(0)) else listOf(selectedRx)

    /** Spectrum (IQ) is by far the biggest stream (~3 Mbps per receiver); turning it off leaves audio + controls. */
    fun setSpectrumEnabled(on: Boolean) {
        iqWanted = on
        if (!connected) return
        for (rx in iqReceivers()) spectrum(rx, on)
        rx2IqStarted = on && dualSpectrum && model.rx2Available
    }
    val spectrumEnabled: Boolean get() = iqWanted

    /** One line of link diagnostics: counts since connect, current data rate, last error. */
    fun diagnostics(): String {
        val now = System.currentTimeMillis()
        val b = bytesIn.get()
        val dt = (now - diagMarkTime).coerceAtLeast(1)
        val kbps = (b - diagMarkBytes) * 8.0 / dt
        diagMarkTime = now; diagMarkBytes = b
        return "text ${textCount.get()}  audio ${audioCount.get()}  iq ${iqCount.get()}  dropped ${droppedCount.get()}  " +
            String.format(java.util.Locale.US, "%.0f kbit/s", kbps) + if (lastError.isNotEmpty()) "  last: $lastError" else ""
    }

    fun send(text: String): Boolean = socket?.send(text) ?: false
    fun sendBinary(bytes: ByteArray): Boolean = socket?.send(bytes.toByteString()) ?: false

    // [rx] defaults to the selected receiver; the tablet layout addresses either one directly.
    fun setFrequency(hz: Long, rx: Int = selectedRx) { send(Tci.format("vfo", rx, 0, hz)) }
    fun setMode(mode: String, rx: Int = selectedRx) { send(Tci.format("modulation", rx, mode)) }
    fun setVolume(pct: Int, rx: Int = selectedRx) { send(Tci.format("rx_volume", rx, 0, pct.coerceIn(0, 100))) }
    // Receiver controls: the PC applies these to RX1.
    fun setAgc(mode: String) { send(Tci.format("agc_mode", 0, mode)) }
    fun setNoiseBlanker(index: Int, on: Boolean) { send(Tci.format("rx_nb_enable_ex", 0, on, index)) }
    fun setNoiseReduction(on: Boolean) { send(Tci.format("rx_nr_enable", 0, on)) }
    fun setNotch(on: Boolean) { send(Tci.format("rx_anf_enable", 0, on)) }
    fun setFilterWidth(hz: Int) { send(Tci.format("rx_filter_width_ex", 0, hz.coerceIn(100, 10_000))) }
    fun setSquelch(on: Boolean) { send(Tci.format("sql_enable", 0, on)) }
    fun setSquelchLevel(level: Double) { send(Tci.format("sql_level", 0, String.format(java.util.Locale.US, "%.2f", level.coerceIn(0.0, 1.0)))) }
    fun setRit(on: Boolean) { send(Tci.format("rit_enable", 0, on)) }
    fun setSplit(on: Boolean) { send(Tci.format("split_enable", 0, on)) }
    fun requestPtt(on: Boolean) { send(if (on) Tci.format("trx", 0, true, "tci") else Tci.format("trx", 0, false)) }
    fun requestTune(on: Boolean) { send(Tci.format("tune", 0, on)) }

    private fun handleText(text: String) {
        var lostRx2 = false
        var offered = false
        synchronized(this) {
            val hadRx2 = model.rx2Available
            Tci.parse(text).forEach { model.apply(it); if (it.name == "nn_phone") offered = true }
            lostRx2 = hadRx2 && !model.rx2Available && selectedRx == 1
        }
        if (offered && !pcOffers) {
            // The spectrum started the old way before the PC answered: move it across.
            val running = if (iqWanted) (if (rx2IqStarted) listOf(0, 1) else listOf(selectedRx)) else emptyList()
            for (rx in running) spectrum(rx, false)
            pcOffers = true
            if (compress) send(Tci.format("nn_opus", true))
            for (rx in running) spectrum(rx, true)
        }
        if (lostRx2) {
            // RX2 was switched off on the PC while we were listening to it: the server already dropped its
            // streams, so go back to RX1 and re-subscribe.
            selectedRx = 0
            send(Tci.format("audio_start", 0)); if (iqWanted) spectrum(0, true)
        }
        if (dualSpectrum) {
            // RX2 spectrum follows RX2 being switched on/off at the PC.
            if (!model.rx2Available) rx2IqStarted = false
            else if (iqWanted && !rx2IqStarted && connected) { spectrum(1, true); rx2IqStarted = true }
        }
        if (model.ready && status == "Connected") setStatus("Ready", true) else publish()
    }

    private fun handleBinary(bytes: ByteArray) {
        val b = StreamCodec.parse(bytes) ?: return
        when (b.type) {
            PhoneStreams.OPUS_RX -> if (b.receiver == selectedRx) {
                audioCount.incrementAndGet()
                val packet = ByteArray(b.data.remaining()).also { b.data.duplicate().get(it) }
                try {
                    val decoder = rxDecoder ?: OpusRxDecoder().also { rxDecoder = it }
                    decoder.decode(packet) { onAudio(it, RX_AUDIO_RATE) }
                } catch (e: Exception) {
                    // This phone cannot play it: go back to uncompressed audio.
                    lastError = "audio decoder: ${e.message}"
                    rxDecoder?.release(); rxDecoder = null
                    send(Tci.format("nn_opus", false))
                }
            }
            PhoneStreams.SPECTRUM -> if (dualSpectrum || b.receiver == selectedRx) { iqCount.incrementAndGet(); onLine(b.receiver, PhoneStreams.spectrumDb(b.data)) }
            StreamType.RX_AUDIO -> if (b.receiver == selectedRx) { audioCount.incrementAndGet(); onAudio(StreamCodec.toFloats(b), b.sampleRate) }
            StreamType.IQ -> if (dualSpectrum || b.receiver == selectedRx) { iqCount.incrementAndGet(); onIq(b.receiver, StreamCodec.toFloats(b)) }
        }
    }
}
