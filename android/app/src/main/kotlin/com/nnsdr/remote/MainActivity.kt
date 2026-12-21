package com.nnsdr.remote

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.InputType
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.SeekBar
import android.widget.TextView
import java.util.Locale

private const val RENDER_MS = 100L

class MainActivity : Activity() {
    internal val ui = Handler(Looper.getMainLooper())
    internal lateinit var client: RadioClient
    @Volatile private var player: RxPlayer? = null
    internal var audioBufferMs = RxPlayer.DEFAULT_BUFFER_MS
    internal lateinit var bufBtn: Button
    internal lateinit var spotsBtn: Button
    internal lateinit var bgBtn: Button
    internal var backgroundListen = false
    private var spectrumPausedForBackground = false
    internal var bandSpots: List<Spot> = emptyList()
    private var analyzer: SpectrumAnalyzer? = null
    private var mic: MicCapture? = null
    private lateinit var spectrum: SpectrumView
    /** Non-null on a tablet: the wide RX1+RX2 layout replaces the phone's single column. */
    internal var tablet: TabletUi? = null
    /** The receiver controls (favourites, AGC, noise, filter width, squelch), shared by the phone and tablet layouts. */
    internal var rxControls: ReceiverControls? = null
    internal fun receiverControls(): ReceiverControls = ReceiverControls(this).also { rxControls = it }

    internal lateinit var hostEdit: EditText
    internal lateinit var portEdit: EditText
    internal lateinit var tokenEdit: EditText
    internal lateinit var connectBtn: Button
    internal lateinit var statusText: TextView
    private lateinit var connFields: LinearLayout
    private var panelCollapsed = false
    private var panelOverride: Boolean? = null
    private var lastConnected = false
    private lateinit var connToggle: Button
    private lateinit var optPanel: LinearLayout
    private lateinit var optToggle: Button
    private var optionsShown = false
    private lateinit var freqText: TextView
    private val modeButtons = ArrayList<Button>()
    private lateinit var bandBtn: Button
    private lateinit var smeter: ProgressBar
    private lateinit var smeterText: TextView
    private lateinit var txText: TextView
    private lateinit var pttBtn: Button
    private lateinit var tuneBtn: Button
    private lateinit var volume: SeekBar
    private lateinit var rx1Btn: Button
    private lateinit var rx2Btn: Button
    private lateinit var specBtn: Button
    internal lateinit var diagText: TextView
    private val diagTick = object : Runnable {
        override fun run() {
            diagText.text = if (client.state.connected) client.diagnostics() else ""
            ui.postDelayed(this, 1000)
        }
    }

    private var pttHeld = false
    private var tuneHeld = false
    private var txStart = 0L
    private var txNoteUntil = 0L
    private var draggingVolume = false
    private var visible = false
    private val heartbeat = object : Runnable {
        override fun run() {
            if (!pttHeld && !tuneHeld) return
            // The PC refused, hit its time limit or ended the transmission while the button is still held: stop our side too.
            if (TxWatch.ended(System.currentTimeMillis() - txStart, client.state.transmitting)) {
                if (pttHeld) setPtt(false) else setTune(false)
                showTxNote()
                return
            }
            // Re-assert = liveness; the server drops TX if these stop.
            if (pttHeld) client.requestPtt(true) else client.requestTune(true)
            ui.postDelayed(this, 500)
        }
    }

    private fun showTxNote() {
        val note = "PC stopped or refused transmit. Check remote transmit is on and a token is set."
        txNoteUntil = System.currentTimeMillis() + 6000
        val view = tablet?.txLine() ?: txText
        view.text = note
        view.setTextColor(Color.rgb(255, 90, 90))
    }

    internal fun txNoteShowing() = System.currentTimeMillis() < txNoteUntil

    /** Stops talking and TUNE: used before anything covers or replaces the held buttons. */
    internal fun endTransmit() { setPtt(false); setTune(false) }

    /** Tablet: another layout was chosen in the console menu. */
    internal fun rebuildTablet() { buildUi(); render(client.state) }

    internal fun setTune(on: Boolean) {
        if (on == tuneHeld) return
        if (on) {
            if (!client.state.connected || pttHeld) return
            tuneHeld = true; txStart = System.currentTimeMillis(); txNoteUntil = 0
            client.requestTune(true)
            ui.postDelayed(heartbeat, 500)
        } else {
            tuneHeld = false
            ui.removeCallbacks(heartbeat)
            client.requestTune(false)
        }
    }

    private val renderPending = java.util.concurrent.atomic.AtomicBoolean(false)
    private var lastRender = 0L
    private val renderTick = Runnable {
        renderPending.set(false)
        lastRender = android.os.SystemClock.uptimeMillis()
        render(client.state)
    }

    /** Many messages arrive close together: draw the newest state once, not once per message. */
    private fun requestRender() {
        if (!renderPending.compareAndSet(false, true)) return
        ui.postDelayed(renderTick, (RENDER_MS - (android.os.SystemClock.uptimeMillis() - lastRender)).coerceIn(0L, RENDER_MS))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        forcedLayout = intent?.getStringExtra("layout")
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    requestedOrientation = if (isTablet()) android.content.pm.ActivityInfo.SCREEN_ORIENTATION_FULL_SENSOR else android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
        client = RadioClient(
            onState = { _ -> requestRender() },
            onAudio = { samples, rate -> player?.play(samples, rate) },
            onIq = { rx, iq -> tablet?.feedIq(rx, iq) ?: analyzer?.feed(iq) },
            onLine = { rx, db -> ui.post { tablet?.addLine(rx, db) ?: spectrum.addLine(db) } },
        )
        client.dualSpectrum = isTablet()
        client.setCompression(getSharedPreferences("nnsdr", Context.MODE_PRIVATE).getBoolean("compress", true))
        buildUi()
        val prefs = getSharedPreferences("nnsdr", Context.MODE_PRIVATE)
        hostEdit.setText(prefs.getString("host", "192.168.1.100"))
        portEdit.setText(prefs.getString("port", "50001"))
        tokenEdit.setText(loadToken())
        audioBufferMs = prefs.getInt("audioBufferMs", RxPlayer.DEFAULT_BUFFER_MS).takeIf { it in RxPlayer.BUFFER_CHOICES_MS } ?: RxPlayer.DEFAULT_BUFFER_MS
        bufBtn.text = bufferLabel()
        backgroundListen = prefs.getBoolean("background", false)
        if (tablet == null) setOptionsShown(prefs.getBoolean("optionsShown", false), save = false)
        bgBtn.text = bgLabel()
        ListenService.onStopRequested = { ui.post { getSharedPreferences("nnsdr", Context.MODE_PRIVATE).edit().putBoolean("autoConnect", false).apply(); disconnect(); render(client.state) } }
        render(client.state)
    }

    /** Tuning to a spot moves the radio (and so the antenna switch) - only ever done by an explicit tap. */
    internal fun tuneToSpot(spot: Spot) {
        if (!client.state.connected) return
        client.setFrequency(spot.freqHz)
        client.setMode(Spots.tuneMode(spot))
    }

    internal fun showSpotList() {
        val list = bandSpots
        if (list.isEmpty()) {
            android.app.AlertDialog.Builder(this).setTitle("DX spots").setMessage("No spots on this band. Spots come from the DX cluster on the PC (open the Logbook window there).").setPositiveButton("OK", null).show()
            return
        }
        val items = list.map { Spots.describe(it) }.toTypedArray()
        android.app.AlertDialog.Builder(this).setTitle("Spots on this band (tap to tune)")
            .setItems(items) { _, i -> tuneToSpot(list[i]) }.setNegativeButton("Close", null).show()
    }

    private fun setOptionsShown(shown: Boolean, save: Boolean = true) {
        optionsShown = shown
        optPanel.visibility = if (shown) View.VISIBLE else View.GONE
        optToggle.text = if (shown) "Hide" else "Show"
        if (save) getSharedPreferences("nnsdr", Context.MODE_PRIVATE).edit().putBoolean("optionsShown", shown).apply()
    }

    internal fun compressLabel() = "Compressed audio and spectrum: " + if (client.compress) "on" else "off"

    internal fun toggleCompression() {
        client.setCompression(!client.compress)
        getSharedPreferences("nnsdr", Context.MODE_PRIVATE).edit().putBoolean("compress", client.compress).apply()
    }

    internal fun bgLabel() = "Keep listening in background: " + if (backgroundListen) "on" else "off"

    /** Background listening is receive-only: TX is always unkeyed the moment the app leaves the screen. */
    internal fun toggleBackground() {
        backgroundListen = !backgroundListen
        bgBtn.text = bgLabel()
        getSharedPreferences("nnsdr", Context.MODE_PRIVATE).edit().putBoolean("background", backgroundListen).apply()
        if (backgroundListen && android.os.Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 2) // only hides the notification if refused
        }
        if (wantConnected) { if (backgroundListen) ListenService.start(this) else ListenService.stop(this) }
    }

    internal fun bufferLabel() = "Audio buffer: $audioBufferMs ms (tap to change)"

    /** Larger buffer = fewer dropouts on a weak Wi-Fi link, more delay. Applies immediately. */
    internal fun cycleAudioBuffer() {
        val choices = RxPlayer.BUFFER_CHOICES_MS
        audioBufferMs = choices[(choices.indexOf(audioBufferMs) + 1) % choices.size]
        bufBtn.text = bufferLabel()
        getSharedPreferences("nnsdr", Context.MODE_PRIVATE).edit().putInt("audioBufferMs", audioBufferMs).apply()
        if (player != null) {
            val old = player
            player = RxPlayer(RadioClient.RX_AUDIO_RATE, audioBufferMs)
            old?.release()
        }
    }

    internal fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    internal fun shape(fill: Int, stroke: Int, radiusDp: Int = 6) = android.graphics.drawable.GradientDrawable().apply {
        setColor(fill); setStroke(dp(1), stroke); cornerRadius = dp(radiusDp).toFloat()
    }

    internal fun inset(d: android.graphics.drawable.Drawable) = android.graphics.drawable.InsetDrawable(d, dp(2))

    internal fun label(text: String, size: Float = 14f) = TextView(this).apply {
        this.text = text; textSize = size; setTextColor(Theme.CAPTION)
    }

    /** Orange section caption, like the desktop's sectionLabel. */
    internal fun section(text: String) = label(text, 12f).apply { setTextColor(Theme.ACCENT); typeface = Typeface.DEFAULT_BOLD; setPadding(0, dp(6), 0, 0) }

    internal fun styleButton(b: Button) {
        b.background = inset(android.graphics.drawable.StateListDrawable().apply {
            addState(intArrayOf(android.R.attr.state_pressed), shape(Theme.ACCENT_DARK, Theme.ACCENT))
            addState(intArrayOf(-android.R.attr.state_enabled), shape(Theme.BAR, Theme.BORDER))
            addState(intArrayOf(), shape(Theme.PANEL, Theme.BORDER))
        })
        b.setTextColor(android.content.res.ColorStateList(
            arrayOf(intArrayOf(-android.R.attr.state_enabled), intArrayOf(android.R.attr.state_pressed), intArrayOf()),
            intArrayOf(Theme.DISABLED, Theme.ACCENT_LIGHT, Theme.TEXT)))
        b.stateListAnimator = null
        b.tag = false
    }

    /** Selected receiver etc.: accent border and text on the dark-orange fill. */
    internal fun setSelected(b: Button, on: Boolean) {
        if (b.tag == on) return
        if (!on) { styleButton(b); return }
        b.tag = true
        b.background = inset(shape(Theme.ACCENT_DARK, Theme.ACCENT))
        b.setTextColor(Theme.ACCENT_LIGHT)
    }

    internal fun EditText.styleEdit() {
        setTextColor(Theme.TEXT); setHintTextColor(Theme.DISABLED)
        background = inset(shape(Theme.BAR, Theme.BORDER)); setPadding(dp(10), dp(8), dp(10), dp(8))
    }

    internal fun button(text: String, onClick: () -> Unit) = Button(this).apply {
        this.text = text; isAllCaps = false; setOnClickListener { onClick() }
        setPadding(dp(4), 0, dp(4), 0); styleButton(this)
    }

    private fun buildUi() {
        if (isTablet()) {
            val old = if (tablet != null) Triple(hostEdit.text.toString(), portEdit.text.toString(), tokenEdit.text.toString()) else null
            val ui = tablet ?: TabletUi(this).also { tablet = it }
            ui.build(resources.configuration.orientation == android.content.res.Configuration.ORIENTATION_LANDSCAPE)
            if (old != null) { hostEdit.setText(old.first); portEdit.setText(old.second); tokenEdit.setText(old.third) }
            return
        }
        // The phone layout, "operating on the go" (2026-11-30): the spectrum, tuning and every mode up front, the rest folded away,
        // and the talk button fixed below the scrolling part so it is always in the same place.
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(10), dp(8), dp(10), dp(8)) }
        fun row(heightDp: Int, vararg items: Pair<View, Float>) = LinearLayout(this).apply {
            for ((v, w) in items) addView(v, LinearLayout.LayoutParams(0, dp(heightDp), w))
        }

        // Connection: status and Connect/Disconnect always showing; the address and token fold away once connected.
        statusText = label("Disconnected", 13f)
        connectBtn = button("Connect") { onConnectClicked() }
        connToggle = button("Hide") {
            panelOverride = !panelCollapsed
            setConnPanelCollapsed(panelOverride!!)
        }
        val head = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL }
        head.addView(statusText, LinearLayout.LayoutParams(0, -2, 1f))
        head.addView(connectBtn, LinearLayout.LayoutParams(dp(110), dp(40)))
        head.addView(connToggle, LinearLayout.LayoutParams(dp(70), dp(40)))
        root.addView(head)

        connFields = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        hostEdit = EditText(this).apply { hint = "PC address"; setSingleLine(); styleEdit(); inputType = InputType.TYPE_TEXT_VARIATION_URI }
        portEdit = EditText(this).apply { hint = "port"; setSingleLine(); styleEdit(); inputType = InputType.TYPE_CLASS_NUMBER }
        val addr = LinearLayout(this)
        addr.addView(hostEdit, LinearLayout.LayoutParams(0, -2, 3f))
        addr.addView(portEdit, LinearLayout.LayoutParams(0, -2, 1.2f))
        connFields.addView(addr)
        tokenEdit = EditText(this).apply { hint = "access token"; setSingleLine(); styleEdit(); inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD }
        val tokenLine = LinearLayout(this)
        tokenLine.addView(tokenEdit, LinearLayout.LayoutParams(0, -2, 3f))
        tokenLine.addView(button("Find PC") { onFindPcClicked() }, LinearLayout.LayoutParams(0, -2, 1.5f))
        connFields.addView(tokenLine)
        root.addView(connFields)

        rx1Btn = button("RX1") { client.selectReceiver(0); spectrum.clearWaterfall() }
        rx2Btn = button("RX2") { client.selectReceiver(1); spectrum.clearWaterfall() }
        root.addView(row(40, rx1Btn to 1f, rx2Btn to 1f))

        freqText = label("--.------ MHz", 34f).apply {
            typeface = Typeface.MONOSPACE; setTextColor(Theme.ACCENT_LIGHT); gravity = Gravity.CENTER
            contentDescription = "Frequency. Tap to type one."
            setOnClickListener { typeFrequency() }
        }
        root.addView(freqText)
        smeterText = label("S-meter", 13f).apply { setTextColor(Theme.TEXT) }
        root.addView(smeterText)
        smeter = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply { max = 100; progressTintList = android.content.res.ColorStateList.valueOf(Theme.ACCENT); progressBackgroundTintList = android.content.res.ColorStateList.valueOf(Theme.BORDER) }
        root.addView(smeter, LinearLayout.LayoutParams(-1, dp(12)))

        spectrum = SpectrumView(this)
        root.addView(spectrum, LinearLayout.LayoutParams(-1, dp(190)))
        spectrum.onTap = { f ->
            val hz = client.state.freqHz
            if (client.state.connected && hz > 0) client.setFrequency(SpectrumMath.tapToHz(hz, f, 48000))
        }
        spectrum.onSpotTap = { spot -> tuneToSpot(spot) }
        analyzer = SpectrumAnalyzer(1024, SpectrumAnalyzer.SCREEN_LINE_MS) { line -> ui.post { spectrum.addLine(line) } }

        stepBtn = button(stepLabel()) {
            stepIndex = (stepIndex + 1) % Bands.steps.size
            stepBtn.text = stepLabel()
        }
        root.addView(row(56, button("\u25C0 Down") { tuneBy(-1) } to 1f, stepBtn to 1.2f, button("Up \u25B6") { tuneBy(1) } to 1f))

        modeButtons.clear()
        for (names in Modes.rows) {
            val line = LinearLayout(this)
            for (name in names) {
                val b = button(name) { client.setMode(name.lowercase()) }
                b.textSize = 12f; b.minWidth = 0; b.minimumWidth = 0
                modeButtons.add(b)
                line.addView(b, LinearLayout.LayoutParams(0, dp(44), 1f))
            }
            root.addView(line)
        }

        val controls = receiverControls()
        bandBtn = button("Band") { chooseBand() }
        spotsBtn = button("Spots (0)") { showSpotList() }
        root.addView(row(48, bandBtn to 1f, button("Favourites") { controls.showFavourites() } to 1f, spotsBtn to 1f))
        root.addView(controls.view)

        val optHead = LinearLayout(this)
        optHead.addView(section("Volume and listening"), LinearLayout.LayoutParams(0, -2, 1f).apply { gravity = Gravity.CENTER_VERTICAL })
        optToggle = button("Show") { setOptionsShown(!optionsShown) }
        optHead.addView(optToggle, LinearLayout.LayoutParams(dp(80), dp(34)))
        root.addView(optHead)
        optPanel = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        volume = SeekBar(this).apply {
            max = 100
            contentDescription = "Volume"
            progressTintList = android.content.res.ColorStateList.valueOf(Theme.ACCENT); thumbTintList = android.content.res.ColorStateList.valueOf(Theme.ACCENT_LIGHT)
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(s: SeekBar, p: Int, fromUser: Boolean) { if (fromUser) client.setVolume(p) }
                override fun onStartTrackingTouch(s: SeekBar) { draggingVolume = true }
                override fun onStopTrackingTouch(s: SeekBar) { draggingVolume = false }
            })
        }
        optPanel.addView(volume, LinearLayout.LayoutParams(-1, dp(44)))
        specBtn = button("Spectrum: on") {
            client.setSpectrumEnabled(!client.spectrumEnabled)
            specBtn.text = if (client.spectrumEnabled) "Spectrum: on" else "Spectrum: off"
            if (!client.spectrumEnabled) spectrum.clearWaterfall()
        }
        bufBtn = button(bufferLabel()) { cycleAudioBuffer() }
        bgBtn = button(bgLabel()) { toggleBackground() }
        optPanel.addView(specBtn, LinearLayout.LayoutParams(-1, dp(40)))
        optPanel.addView(bufBtn, LinearLayout.LayoutParams(-1, dp(40)))
        optPanel.addView(bgBtn, LinearLayout.LayoutParams(-1, dp(40)))
        val compressBtn = button(compressLabel()) {}
        compressBtn.setOnClickListener { toggleCompression(); compressBtn.text = compressLabel() }
        optPanel.addView(compressBtn, LinearLayout.LayoutParams(-1, dp(40)))
        diagText = label("", 11f)
        optPanel.addView(diagText)
        root.addView(optPanel)

        root.addView(section("Transmit tune (keys the radio)").apply { setPadding(0, dp(18), 0, 0) })
        tuneBtn = button("TUNE (hold)") {}.apply {
            setOnTouchListener { v, e -> holdTouch(v, e) { down -> setTune(down) }; true }
        }
        root.addView(tuneBtn, LinearLayout.LayoutParams(-1, dp(56)))

        // The fixed bar: transmit status and the talk button, outside the scrolling part.
        val talkBar = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(Theme.BAR); setPadding(dp(10), dp(6), dp(10), dp(14)) }
        txText = label("TX: idle", 13f)
        talkBar.addView(txText)
        pttBtn = button("PUSH TO TALK (hold)") {}.apply {
            textSize = 20f
            setOnTouchListener { v, e -> holdTouch(v, e) { down -> setPtt(down) }; true }
        }
        talkBar.addView(pttBtn, LinearLayout.LayoutParams(-1, dp(92)))

        val screen = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(Theme.BG) }
        screen.addView(android.widget.ScrollView(this).apply { isFillViewport = true; addView(root) }, LinearLayout.LayoutParams(-1, 0, 1f))
        screen.addView(talkBar, LinearLayout.LayoutParams(-1, -2))
        window.statusBarColor = Theme.BAR; window.navigationBarColor = Theme.BAR
        setContentView(screen)
    }

    /** Phone: typing a frequency (the box stays open until it can be read, or Cancel). */
    private fun typeFrequency() {
        val edit = EditText(this).apply { hint = "MHz, e.g. 7.074"; setSingleLine(); styleEdit(); inputType = InputType.TYPE_CLASS_TEXT }
        val dialog = android.app.AlertDialog.Builder(this).setTitle("Go to frequency").setView(edit)
            .setPositiveButton("Go", null).setNegativeButton("Cancel", null).show()
        dialog.getButton(android.app.AlertDialog.BUTTON_POSITIVE).setOnClickListener {
            val hz = Bands.parseFrequency(edit.text.toString())
            if (hz == null) { edit.error = "e.g. 7.074"; return@setOnClickListener }
            if (client.state.connected) client.setFrequency(hz)
            dialog.dismiss()
        }
    }

    /** Phone: the band list. Choosing one moves the radio (and so the antenna switch), as the band buttons always have. */
    private fun chooseBand() {
        android.app.AlertDialog.Builder(this).setTitle("Band")
            .setItems(Bands.all.map { Bands.label(it) }.toTypedArray()) { _, i ->
                if (client.state.connected) { client.setFrequency(Bands.all[i].startHz); client.setMode(Bands.all[i].mode) }
            }.setNegativeButton("Cancel", null).show()
    }

    internal fun holdTouch(v: View, e: MotionEvent, action: (Boolean) -> Unit) {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> { v.parent?.requestDisallowInterceptTouchEvent(true); v.isPressed = true; action(true) }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> { v.isPressed = false; action(false) }
        }
    }

    internal var stepIndex = 2
    internal lateinit var stepBtn: Button
    internal lateinit var gotoEdit: EditText
    internal var wantConnected = false
    private var reconnectPending = false
    private val backoff = Backoff()

    internal fun stepLabel(): String {
        val s = Bands.steps[stepIndex]
        return if (s >= 1000) "${s / 1000} kHz" else "$s Hz"
    }

    internal fun goToTyped() {
        val hz = Bands.parseFrequency(gotoEdit.text.toString())
        if (hz == null) { gotoEdit.error = "e.g. 7.074"; return }
        gotoEdit.error = null
        if (client.state.connected) client.setFrequency(hz)
        gotoEdit.setText("")
    }

    internal fun onConnectClicked() {
        val prefs = getSharedPreferences("nnsdr", Context.MODE_PRIVATE)
        if (wantConnected || client.state.connected) { prefs.edit().putBoolean("autoConnect", false).apply(); disconnect(); return }   // the user's own Disconnect: stay disconnected
        val host = hostEdit.text.toString().trim()
        val port = portEdit.text.toString().trim().toIntOrNull() ?: 50001
        prefs.edit().putString("host", host).putString("port", port.toString()).putBoolean("autoConnect", true).apply()
        saveToken(tokenEdit.text.toString())
        wantConnected = true
        backoff.reset()
        startConnection()
    }

    private fun startConnection() {
        val host = hostEdit.text.toString().trim()
        val port = portEdit.text.toString().trim().toIntOrNull() ?: 50001
        if (player == null) player = RxPlayer(RadioClient.RX_AUDIO_RATE, audioBufferMs)
        if (backgroundListen) ListenService.start(this)
        client.connect(host, port, tokenEdit.text.toString())
    }

    /** User- or lifecycle-initiated: stops for good (no auto-reconnect). */
    private fun disconnect() {
        wantConnected = false
        ui.removeCallbacks(reconnect)
        reconnectPending = false
        setPtt(false)
        setTune(false)
        client.disconnect()
        player?.release(); player = null
        ListenService.stop(this)
    }

    private val reconnect = Runnable { reconnectPending = false; if (wantConnected && !client.state.connected && client.state.status != "Connecting...") startConnection() }

    /** A dropped link is retried with back-off; TX is never resumed - the operator presses PTT again. */
    private fun maybeScheduleReconnect(s: RadioState) {
        if (s.connected) { backoff.reset(); return }
        if (s.status.startsWith("Refused")) {
            if (wantConnected) { wantConnected = false; player?.release(); player = null; ListenService.stop(this) }
            return
        } // a wrong token will not fix itself - stop retrying
        if (!wantConnected || reconnectPending || s.status == "Connecting...") return
        reconnectPending = true
        ui.postDelayed(reconnect, backoff.nextDelayMs())
    }

    internal fun tuneBy(direction: Long) {
        val f = client.state.freqHz
        if (client.state.connected && f > 0) client.setFrequency(Bands.stepped(f, direction, Bands.steps[stepIndex]))
    }


    internal fun setPtt(on: Boolean) {
        if (on == pttHeld) return
        if (on) {
            if (!client.state.connected || tuneHeld) return
            if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), 1); return
            }
            pttHeld = true; txStart = System.currentTimeMillis(); txNoteUntil = 0
            val m = MicCapture { buf, n -> if (pttHeld) client.sendTxAudio(buf, n) }
            mic = m
            if (!m.start()) { pttHeld = false; mic = null; return }
            client.requestPtt(true)
            ui.postDelayed(heartbeat, 500)
        } else {
            pttHeld = false
            ui.removeCallbacks(heartbeat)
            mic?.stop(); mic = null
            client.endTxAudio()
            client.requestPtt(false)
        }
    }

    private fun render(s: RadioState) {
        maybeScheduleReconnect(s)
        if (!visible) return   // listening in the background: nothing to draw
        rxControls?.render(s)
        bandSpots = Spots.onSameBand(s.spots, s.freqHz)
        val tab = tablet
        if (tab != null) { // the tablet layout has its own connection panel and lays everything out itself
            tab.render(s)
            return
        }
        if (s.connected != lastConnected) { lastConnected = s.connected; panelOverride = null }
        setConnPanelCollapsed(panelOverride ?: s.connected)
        spectrum.spots = bandSpots; spectrum.centerHz = s.freqHz
        spotsBtn.text = "Spots (${bandSpots.size})"
        rx1Btn.text = "RX1"; setSelected(rx1Btn, s.rx == 0)
        rx2Btn.text = "RX2"; setSelected(rx2Btn, s.rx == 1)
        rx2Btn.isEnabled = s.rx2Available
        statusText.text = if (wantConnected && !s.connected && s.status != "Connecting...") s.status + " - retrying" else if (s.status.startsWith("Refused")) s.status + " - check the token in Settings > TCI Server" else s.status
        connectBtn.text = if (wantConnected || s.connected) "Disconnect" else "Connect"
        freqText.text = if (s.freqHz > 0) String.format(Locale.US, "%.6f MHz", s.freqHz / 1e6) else "--.------ MHz"
        modeButtons.forEachIndexed { i, b -> setSelected(b, s.mode.equals(Modes.all[i], ignoreCase = true)) }
        bandBtn.text = Bands.containing(s.freqHz)?.let { Bands.label(it) } ?: "Band"
        smeterText.text = String.format(Locale.US, "Signal %.0f dBm  (%s)", s.smeterDbm, sUnits(s.smeterDbm))
        smeter.progress = ((s.smeterDbm + 127.0) / 93.0 * 100.0).coerceIn(0.0, 100.0).toInt()
        if (!draggingVolume) volume.progress = s.volume
        if (!txNoteShowing()) {
            val on = s.transmitting || s.tuning
            txText.text = if (on) String.format(Locale.US, "%s  %.1f W   SWR %.1f", if (s.tuning || tuneHeld) "TUNING" else "TRANSMITTING", s.txPowerW, s.swr) else "TX: idle"
            txText.setTextColor(if (on) Color.rgb(255, 90, 90) else Theme.CAPTION)
        }
    }

    // ---- Finding the PC, pairing, and keeping the connection (2026-10-09) ----

    /** The Wi-Fi network's own broadcast address (a few routers drop 255.255.255.255), or null. */
    @Suppress("DEPRECATION")
    private fun wifiBroadcast(): java.net.InetAddress? = try {
        val d = (applicationContext.getSystemService(Context.WIFI_SERVICE) as android.net.wifi.WifiManager).dhcpInfo
        if (d == null || d.ipAddress == 0 || d.netmask == 0) null else {
            val b = (d.ipAddress and d.netmask) or d.netmask.inv()   // little-endian ints
            java.net.InetAddress.getByAddress(byteArrayOf(b.toByte(), (b shr 8).toByte(), (b shr 16).toByte(), (b shr 24).toByte()))
        }
    } catch (_: Exception) { null }

    /** "Find PC": asks the network which PCs are running the radio program, then fills in the address (and offers to pair). */
    internal fun onFindPcClicked() {
        val wait = android.app.AlertDialog.Builder(this).setTitle("Looking for your PC...").setMessage("Searching the Wi-Fi network.").setCancelable(true).show()
        val broadcast = wifiBroadcast()
        Thread {
            val pcs = Discovery.findPcs(extraBroadcast = broadcast)
            ui.post {
                wait.dismiss()
                when {
                    pcs.isEmpty() -> android.app.AlertDialog.Builder(this).setTitle("No PC found")
                        .setMessage("Check that the PC is on, Transmission One SDR is running with its TCI server started (Settings > TCI Server), \"Let the phone app find this PC\" is ticked there, and this phone is on the same Wi-Fi. You can still type the address in by hand.")
                        .setPositiveButton("OK", null).show()
                    pcs.size == 1 -> pcChosen(pcs[0])
                    else -> android.app.AlertDialog.Builder(this).setTitle("Choose your PC")
                        .setItems(pcs.map { "${it.name}  (${it.host})" }.toTypedArray()) { _, i -> pcChosen(pcs[i]) }
                        .setNegativeButton("Cancel", null).show()
                }
            }
        }.start()
    }

    private fun pcChosen(pc: FoundPc) {
        hostEdit.setText(pc.host)
        portEdit.setText(pc.port.toString())
        if (!pc.tokenRequired) { statusText.text = "Found ${pc.name}"; return }
        val haveToken = tokenEdit.text.isNotEmpty()
        android.app.AlertDialog.Builder(this).setTitle("Found ${pc.name}")
            .setMessage(if (haveToken) "Get the access token again from the PC? You will have to click Allow on the PC."
                        else "This PC needs an access token. Let the PC give it to this phone? You will have to click Allow on the PC.")
            .setPositiveButton("Pair") { _, _ -> startPairing(pc) }
            .setNegativeButton(if (haveToken) "Keep mine" else "Not now", null).show()
    }

    /** Asks the PC for its token. The PC shows a box with this code; the operator clicks Allow there. */
    private fun startPairing(pc: FoundPc) {
        val code = Discovery.newCode()
        val nonce = Discovery.newNonce()
        val cancelled = java.util.concurrent.atomic.AtomicBoolean(false)
        val dialog = android.app.AlertDialog.Builder(this).setTitle("Waiting for the PC")
            .setMessage("On the PC, a box asks whether to allow this phone. Check that it shows the code\n\n        $code\n\nthen click Allow. This waits up to a minute.")
            .setCancelable(false).setNegativeButton("Cancel") { _, _ -> cancelled.set(true) }.show()
        Thread {
            val result = Discovery.pair(pc.host, android.os.Build.MODEL ?: "Android phone", code, nonce, cancelled = { cancelled.get() })
            ui.post {
                dialog.dismiss()
                if (cancelled.get()) return@post
                when (result) {
                    is PairResult.Token -> {
                        tokenEdit.setText(result.token)
                        saveToken(result.token)
                        statusText.text = "Paired with ${pc.name}"
                        if (!wantConnected && !client.state.connected) onConnectClicked()
                    }
                    PairResult.Denied -> android.app.AlertDialog.Builder(this).setTitle("Not allowed").setMessage("The PC did not allow this phone.").setPositiveButton("OK", null).show()
                    PairResult.NoAnswer -> android.app.AlertDialog.Builder(this).setTitle("No answer")
                        .setMessage("The PC did not answer in time. Try again and click Allow on the PC when its box appears.").setPositiveButton("OK", null).show()
                }
            }
        }.start()
    }

    /** The token is kept encrypted (Android Keystore), never in plain text. */
    internal fun saveToken(token: String) {
        val prefs = getSharedPreferences("nnsdr", Context.MODE_PRIVATE)
        if (SecureStore.save(this, "token", token)) prefs.edit().remove("token").apply()
    }

    private fun loadToken(): String {
        val prefs = getSharedPreferences("nnsdr", Context.MODE_PRIVATE)
        SecureStore.load(this, "token")?.let { return it }
        val old = prefs.getString("token", "").orEmpty()   // saved in plain text by an earlier version: move it into the Keystore
        if (old.isNotEmpty()) saveToken(old)
        return old
    }

    private var networkCallback: android.net.ConnectivityManager.NetworkCallback? = null

    /** When Wi-Fi comes back (or the phone moves to another network), try again at once instead of waiting out the back-off. */
    private fun watchNetwork() {
        if (networkCallback != null) return
        try {
            val cm = getSystemService(Context.CONNECTIVITY_SERVICE) as android.net.ConnectivityManager
            val cb = object : android.net.ConnectivityManager.NetworkCallback() {
                override fun onAvailable(network: android.net.Network) {
                    ui.post {
                        if (wantConnected && !client.state.connected && client.state.status != "Connecting...") {
                            ui.removeCallbacks(reconnect); reconnectPending = false; backoff.reset(); startConnection()
                        }
                    }
                }
            }
            cm.registerDefaultNetworkCallback(cb)
            networkCallback = cb
        } catch (_: Exception) {}
    }

    private fun unwatchNetwork() {
        val cb = networkCallback ?: return
        networkCallback = null
        try { (getSystemService(Context.CONNECTIVITY_SERVICE) as android.net.ConnectivityManager).unregisterNetworkCallback(cb) } catch (_: Exception) {}
    }

    /** Tablets get the wide layout; a phone keeps its single column. */
    // Developer aid: `am start ... --es layout phone|tablet` forces a layout (an emulator cannot always change its own screen size).
    private var forcedLayout: String? = null
    private fun isTablet() = when (forcedLayout ?: intent?.getStringExtra("layout")) {
        "phone" -> false
        "tablet" -> true
        else -> resources.configuration.smallestScreenWidthDp >= 600
    }

    override fun onConfigurationChanged(newConfig: android.content.res.Configuration) {
        super.onConfigurationChanged(newConfig)
        if (tablet != null) { buildUi(); render(client.state) } // landscape <-> portrait
    }

    /** Once connected, the address/port/token fields are dead weight: fold them away (status and Disconnect stay). */
    private fun setConnPanelCollapsed(collapsed: Boolean) {
        if (collapsed == panelCollapsed) return
        panelCollapsed = collapsed
        connToggle.text = if (collapsed) "Show" else "Hide"
        connFields.visibility = if (collapsed) View.GONE else View.VISIBLE
    }

    /** IARU HF convention: S9 = -73 dBm, 6 dB per S-unit. */
    private fun sUnits(dbm: Double): String =
        if (dbm >= -73.0) "S9+%d".format(Locale.US, Math.round(dbm + 73.0).toInt())
        else "S%d".format(Locale.US, maxOf(0, 9 - Math.round((-73.0 - dbm) / 6.0).toInt()))

    // Any way of leaving the screen ends a transmission and stops the audio.
    override fun onPause() { setPtt(false); setTune(false); client.requestTune(false); super.onPause() }
    override fun onStop() {
        visible = false
        ui.removeCallbacks(diagTick)
        unwatchNetwork()
        if (backgroundListen && wantConnected) {
            // Keep audio + controls; drop the ~3 Mbps spectrum stream nobody can see.
            if (client.spectrumEnabled) { client.setSpectrumEnabled(false); spectrumPausedForBackground = true }
        } else disconnect()
        super.onStop()
    }
    override fun onStart() {
        super.onStart()
        visible = true
        ui.removeCallbacks(diagTick); ui.post(diagTick)
        requestRender()
        watchNetwork()
        // Coming back to the app (or opening it) reconnects by itself if it was connected when you left, unless you pressed Disconnect.
        // Receive only: nothing transmits until the PTT button is held.
        val prefs = getSharedPreferences("nnsdr", Context.MODE_PRIVATE)
        if (!wantConnected && !client.state.connected && prefs.getBoolean("autoConnect", false) && hostEdit.text.toString().isNotBlank()) {
            wantConnected = true
            backoff.reset()
            startConnection()
        }
        if (spectrumPausedForBackground) { spectrumPausedForBackground = false; client.setSpectrumEnabled(true); if (tablet == null) spectrum.clearWaterfall() }
    }
    override fun onDestroy() { ListenService.onStopRequested = null; disconnect(); ui.removeCallbacks(renderTick); super.onDestroy() }
}
