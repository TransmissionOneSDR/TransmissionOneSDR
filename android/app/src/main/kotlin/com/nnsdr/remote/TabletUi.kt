package com.nnsdr.remote

import android.app.AlertDialog
import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.StateListDrawable
import android.text.InputType
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.GridLayout
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextClock
import android.widget.TextView
import java.util.Locale

/**
 * The tablet layout (screens 600 dp wide and up), after the PC touch console's Modern look (2026-12-11): cards of finger-sized tiles
 * on a 12-column grid that fills the screen, with three ready-made layouts (see [TabletLayouts]) chosen in the console menu.
 *
 * It only builds views and shows state. Everything that talks to the radio (connecting, PTT, tuning, the safety logic) stays in
 * [MainActivity] / [RadioClient], so the phone and tablet layouts cannot drift apart on anything that matters.
 */
internal class TabletUi(private val a: MainActivity) {
    private val cardColour = Color.parseColor("#18181c")
    private val cardBorder = Color.parseColor("#3c3c44")
    private val tileColour = Color.parseColor("#212328")
    private val heading = Color.parseColor("#ffb000")
    private val selectedFill = Color.parseColor("#472b16")
    private val selectedBorder = Color.parseColor("#ff8c32")
    private val selectedText = Color.parseColor("#ffb878")

    private val analyzers = arrayOfNulls<SpectrumAnalyzer>(2)
    private val views = arrayOf(ArrayList<SpectrumView>(), ArrayList<SpectrumView>())
    private val modeButtons = ArrayList<Button>()
    private val bandButtons = ArrayList<Button>()
    private val rxTiles = ArrayList<Button>()   // act on RX1 only: greyed while RX2 is the one listened to

    private var freqText: TextView? = null
    private var bandText: TextView? = null
    private var backdrop: SpectrumView? = null
    private var ritBtn: Button? = null
    private var splitBtn: Button? = null
    private var nrBtn: Button? = null
    private var nbBtn: Button? = null
    private var notchBtn: Button? = null
    private var agcBtn: Button? = null
    private var squelchBtn: Button? = null
    private var volume: SeekBar? = null
    private var volumeLabel: TextView? = null
    private var favTiles: LinearLayout? = null
    private var favShown: String? = null
    private var rx2Freq: TextView? = null
    private var rx2Info: TextView? = null

    private lateinit var connBar: LinearLayout
    private lateinit var meterText: TextView
    private lateinit var meter: ProgressBar
    private lateinit var rx1Btn: Button
    private lateinit var rx2Btn: Button
    private lateinit var connectBtn: Button
    private lateinit var txText: TextView
    private lateinit var txPower: ProgressBar

    private var lastConnected: Boolean? = null
    private var connOverride: Boolean? = null // chosen in the console menu
    private var draggingVolume = false
    private var landscape = true

    private val agcOrder = listOf("off", "long", "slow", "med", "fast")

    fun txLine(): TextView = txText

    /** Spectrum data for one receiver (worker thread); each receiver has its own analyzer. */
    fun feedIq(rx: Int, iq: FloatArray) { analyzers.getOrNull(rx)?.feed(iq) }

    /** A ready-made line from the PC (UI thread). */
    fun addLine(rx: Int, db: FloatArray) { views.getOrNull(rx)?.forEach { if (it.visibility == View.VISIBLE) it.addLine(db) } }

    private fun prefs() = a.getSharedPreferences("nnsdr", Context.MODE_PRIVATE)
    private fun layout() = TabletLayouts.saved(prefs().getString("tabletLayout", null))

    // ---- building --------------------------------------------------------------------------------------------------

    fun build(landscape: Boolean) {
        a.endTransmit()   // the button being held is about to be replaced
        this.landscape = landscape
        views.forEach { it.clear() }
        modeButtons.clear(); bandButtons.clear(); rxTiles.clear()
        freqText = null; bandText = null; backdrop = null; ritBtn = null; splitBtn = null
        nrBtn = null; nbBtn = null; notchBtn = null; agcBtn = null; squelchBtn = null
        volume = null; volumeLabel = null; favTiles = null; favShown = null; rx2Freq = null; rx2Info = null
        for (rx in 0..1) analyzers[rx] = SpectrumAnalyzer(1024, SpectrumAnalyzer.SCREEN_LINE_MS) { line -> a.ui.post { addLine(rx, line) } }

        // Parts the rest of the app holds on to, whichever cards this layout has.
        a.receiverControls()
        a.stepBtn = tile(a.stepLabel()) { a.stepIndex = (a.stepIndex + 1) % Bands.steps.size; a.stepBtn.text = a.stepLabel() }
        a.spotsBtn = tile("Spots (0)") { a.showSpotList() }
        a.bufBtn = tile(a.bufferLabel()) { a.cycleAudioBuffer() }
        a.bgBtn = tile(a.bgLabel()) { a.toggleBackground() }
        a.diagText = a.label("", 11f)

        val screen = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL; setBackgroundColor(Theme.BG); setPadding(a.dp(6), a.dp(4), a.dp(6), a.dp(4))
        }
        screen.addView(buildConnectionBar())

        val grid = TabletLayouts.grid(layout(), landscape)
        val cells = CellLayout(a, grid.rows, a.dp(5))
        for ((card, cell) in grid.cells) cells.add(buildCard(card, cell), cell)
        if (!grid.cells.containsKey(TabletCard.FAVOURITES)) favTiles = null
        screen.addView(cells, LinearLayout.LayoutParams(-1, 0, 1f))

        a.setContentView(screen)
        a.window.statusBarColor = Theme.BAR; a.window.navigationBarColor = Theme.BAR
        lastConnected = null
    }

    /** Address, token and Find PC, along the top until connected. */
    private fun buildConnectionBar(): LinearLayout {
        a.hostEdit = EditText(a).apply { hint = "PC address"; setSingleLine(); with(a) { styleEdit() }; inputType = InputType.TYPE_TEXT_VARIATION_URI }
        a.portEdit = EditText(a).apply { hint = "port"; setSingleLine(); with(a) { styleEdit() }; inputType = InputType.TYPE_CLASS_NUMBER }
        a.tokenEdit = EditText(a).apply { hint = "access token"; setSingleLine(); with(a) { styleEdit() }; inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD }
        a.statusText = a.label("Disconnected", 13f)
        connBar = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        connBar.addView(LinearLayout(a).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(a.hostEdit, LinearLayout.LayoutParams(0, -2, 2f))
            addView(a.portEdit, LinearLayout.LayoutParams(0, -2, 0.7f))
            addView(a.tokenEdit, LinearLayout.LayoutParams(0, -2, 1.6f))
            addView(tile("Find PC") { a.onFindPcClicked() }, LinearLayout.LayoutParams(a.dp(110), a.dp(42)))
        })
        connBar.addView(a.statusText)
        return connBar
    }

    private fun buildCard(card: TabletCard, cell: Cell): View = when (card) {
        TabletCard.FREQ -> frequencyCard()
        TabletCard.SIGNAL -> signalCard()
        TabletCard.MODE -> titled("Mode").apply {
            for (names in Modes.rows) addView(row(*names.map { m ->
                tile(m, 13f) { a.client.setMode(m.lowercase()) }.also { modeButtons.add(it) }
            }.toTypedArray()), weighted())
        }
        TabletCard.BAND -> titled("Band").apply {
            val across = if (cell.cols >= 8) 5 else if (cell.cols >= 4) 4 else 3
            for (chunk in Bands.all.chunked(across)) {
                val tiles: MutableList<View> = chunk.map { b ->
                    tile(b.name) { a.client.setFrequency(b.startHz); a.client.setMode(b.mode) }.also { bandButtons.add(it) }
                }.toMutableList()
                while (tiles.size < across) tiles.add(View(a))   // keep the last row's tiles the same width
                addView(row(*tiles.toTypedArray()), weighted())
            }
        }
        TabletCard.TUNE -> titled("Tune").apply {
            addView(row(tile("- step") { a.tuneBy(-1) }, a.stepBtn, tile("+ step") { a.tuneBy(1) }), weighted())
            ritBtn = tile("RIT") { a.client.setRit(!a.client.state.rit) }.also { rxTiles.add(it) }
            splitBtn = tile("Split") { a.client.setSplit(!a.client.state.split) }.also { rxTiles.add(it) }
            addView(row(ritBtn!!, splitBtn!!, tile("Go to...") { showKeypad(a.client.selectedRx) }), weighted())
        }
        TabletCard.RECEIVER -> titled("Receiver").apply {
            nrBtn = tile("NR") { a.client.setNoiseReduction(!a.client.state.nr) }
            nbBtn = tile("NB") { a.client.setNoiseBlanker(0, !a.client.state.nb1) }
            notchBtn = tile("Notch") { a.client.setNotch(!a.client.state.anf) }
            agcBtn = tile("AGC") { a.client.setAgc(agcOrder[(agcOrder.indexOf(a.client.state.agc) + 1) % agcOrder.size]) }
            squelchBtn = tile("Squelch") { a.client.setSquelch(!a.client.state.sqlOn) }
            rxTiles.addAll(listOf(nrBtn!!, nbBtn!!, notchBtn!!, agcBtn!!, squelchBtn!!))
            addView(row(nrBtn!!, nbBtn!!), weighted())
            addView(row(notchBtn!!, agcBtn!!), weighted())
            addView(row(squelchBtn!!, tile("More...") { showReceiverControls() }), weighted())
        }
        TabletCard.VOLUME -> titled("Volume").apply {
            volumeLabel = getChildAt(0) as TextView
            volume = SeekBar(a).apply {
                max = 100
                contentDescription = "Volume"
                progressTintList = ColorStateList.valueOf(Theme.ACCENT); thumbTintList = ColorStateList.valueOf(Theme.ACCENT_LIGHT)
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(s: SeekBar, p: Int, fromUser: Boolean) { if (fromUser) a.client.setVolume(p) }
                    override fun onStartTrackingTouch(s: SeekBar) { draggingVolume = true }
                    override fun onStopTrackingTouch(s: SeekBar) { draggingVolume = false }
                })
            }
            addView(volume, weighted())
        }
        TabletCard.FAVOURITES -> titled("Favourites (kept on this tablet)").apply {
            favTiles = LinearLayout(a)
            addView(favTiles, weighted())
        }
        TabletCard.SPECTRUM -> card().apply { addView(scope(0), weighted()) }
        TabletCard.RX2 -> rx2Card()
        TabletCard.PTT -> transmitCard()
    }

    private fun frequencyCard(): View {
        val frame = FrameLayout(a).apply { background = a.shape(cardColour, cardBorder, 10); clipToOutline = true; setPadding(a.dp(1), a.dp(1), a.dp(1), a.dp(1)) }
        backdrop = SpectrumView(a).apply {
            traceOnly = true
            visibility = if (prefs().getBoolean("tabletBackdrop", true)) View.VISIBLE else View.GONE
        }
        views[0].add(backdrop!!)
        frame.addView(backdrop, FrameLayout.LayoutParams(-1, -1))

        freqText = fitted("--.---.---", 90).apply {
            typeface = Typeface.DEFAULT_BOLD; setTextColor(Theme.ACCENT_LIGHT)
            contentDescription = "Frequency. Tap to type one."
            setOnClickListener { showKeypad(a.client.selectedRx) }
        }
        bandText = a.label("", 12f).apply { gravity = Gravity.CENTER; setTextColor(Theme.TEXT) }
        // The signal meter sits above the digits, centred, taking its height from the digits rather than adding any.
        meterText = a.label("", 14f).apply { setTextColor(Theme.TEXT); gravity = Gravity.CENTER; maxLines = 1; includeFontPadding = false }
        meter = bar()
        val left = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL }
        left.addView(meterText, LinearLayout.LayoutParams(-1, -2))
        left.addView(meter, LinearLayout.LayoutParams(a.dp(260), a.dp(6)))
        left.addView(freqText, weighted())
        left.addView(bandText, LinearLayout.LayoutParams(-1, -2))
        val clock = TextClock(a).apply {
            format12Hour = "HH:mm\nEEE d MMM"; format24Hour = "HH:mm\nEEE d MMM"
            gravity = Gravity.CENTER; textSize = 18f; setTextColor(Theme.TEXT)
        }
        val front = LinearLayout(a).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(a.dp(10), a.dp(4), a.dp(12), a.dp(6)) }
        front.addView(left, LinearLayout.LayoutParams(0, -1, 1f))
        front.addView(clock)
        frame.addView(front, FrameLayout.LayoutParams(-1, -1))
        return frame
    }

    private fun signalCard(): View = titled("Console").apply {
        rx1Btn = tile("RX1") { a.client.selectReceiver(0) }
        rx2Btn = tile("RX2") { a.client.selectReceiver(1) }
        connectBtn = tile("Connect", 13f) { a.onConnectClicked() }
        a.connectBtn = connectBtn
        addView(row(rx1Btn, rx2Btn, tile("Console menu", 13f) { showConsoleMenu() }, connectBtn), weighted())
    }

    private fun rx2Card(): View = card().apply {
        val head = LinearLayout(a).apply { gravity = Gravity.CENTER_VERTICAL }
        rx2Freq = TextView(a).apply {
            textSize = 28f; typeface = Typeface.DEFAULT_BOLD; setTextColor(Theme.ACCENT_LIGHT)
            setOnClickListener { if (a.client.state.rx2Available) showKeypad(1) }
        }
        rx2Info = a.label("", 14f).apply { gravity = Gravity.END; setTextColor(Theme.TEXT) }
        head.addView(a.label("RX2", 13f).apply { setTextColor(heading); setPadding(0, 0, a.dp(10), 0) })
        head.addView(rx2Freq)
        head.addView(rx2Info, LinearLayout.LayoutParams(0, -2, 1f))
        addView(head)
        addView(scope(1), weighted())
    }

    private fun transmitCard(): View = card().apply {
        txText = a.label("TX: idle", 13f)
        addView(txText)
        txPower = bar()
        addView(txPower, LinearLayout.LayoutParams(-1, a.dp(8)).apply { bottomMargin = a.dp(4) })
        val tune = tile("TUNE (hold)", 15f) {}.apply { setOnTouchListener { v, e -> a.holdTouch(v, e) { down -> a.setTune(down) }; true } }
        val talk = tile("PTT - hold to talk", 18f) {}.apply {
            val red = StateListDrawable().apply {
                addState(intArrayOf(android.R.attr.state_pressed), a.shape(Color.parseColor("#d94f3f"), Color.parseColor("#ff6b57"), 8))
                addState(intArrayOf(), a.shape(Color.parseColor("#8f2f26"), Color.parseColor("#ff6b57"), 8))
            }
            background = a.inset(red)
            setTextColor(Theme.TEXT)
            setOnTouchListener { v, e -> a.holdTouch(v, e) { down -> a.setPtt(down) }; true }
        }
        addView(LinearLayout(a).apply {
            addView(tune, LinearLayout.LayoutParams(0, -1, 1f))
            addView(talk, LinearLayout.LayoutParams(0, -1, 2f))
        }, weighted())
    }

    /** A spectrum and waterfall that tunes its own receiver when tapped. */
    private fun scope(rx: Int) = SpectrumView(a).apply {
        onTap = { f ->
            val hz = infoOf(a.client.state, rx).freqHz
            if (a.client.state.connected && hz > 0) a.client.setFrequency(SpectrumMath.tapToHz(hz, f, 48000), rx)
        }
        onSpotTap = { spot ->
            if (a.client.state.connected) { a.client.setFrequency(spot.freqHz, rx); a.client.setMode(Spots.tuneMode(spot), rx) }
        }
        views[rx].add(this)
    }

    private fun infoOf(s: RadioState, rx: Int) = if (rx == 0) s.rx1 else s.rx2

    // ---- pieces ----------------------------------------------------------------------------------------------------

    private fun card() = LinearLayout(a).apply {
        orientation = LinearLayout.VERTICAL; background = a.shape(cardColour, cardBorder, 10)
        setPadding(a.dp(7), a.dp(3), a.dp(7), a.dp(5))
    }

    private fun titled(title: String) = card().apply {
        addView(a.label(title, 12f).apply { setTextColor(heading); typeface = Typeface.DEFAULT_BOLD; maxLines = 1 })
    }

    private fun weighted() = LinearLayout.LayoutParams(-1, 0, 1f)

    private fun row(vararg items: View) = LinearLayout(a).apply {
        for (v in items) addView(v, LinearLayout.LayoutParams(0, -1, 1f))
    }

    /** A tile that takes whatever room its card gives it (Android's own minimum sizes would push rows off a small tablet). */
    private fun tile(text: String, size: Float = 15f, onClick: () -> Unit) = a.button(text, onClick).apply {
        styleTile(this)
        textSize = size; minHeight = 0; minimumHeight = 0; minWidth = 0; minimumWidth = 0
        setPadding(a.dp(2), 0, a.dp(2), 0); maxLines = 2
    }

    private fun fitted(text: String, largestSp: Int) = TextView(a).apply {
        this.text = text; gravity = Gravity.CENTER; maxLines = 1
        setAutoSizeTextTypeUniformWithConfiguration(14, largestSp, 1, TypedValue.COMPLEX_UNIT_SP)
    }

    private fun bar() = ProgressBar(a, null, android.R.attr.progressBarStyleHorizontal).apply {
        max = 100
        progressTintList = ColorStateList.valueOf(Theme.ACCENT)
        progressBackgroundTintList = ColorStateList.valueOf(Theme.BORDER)
    }

    // ---- dialogs ---------------------------------------------------------------------------------------------------

    private fun showConsoleMenu() {
        a.endTransmit()   // a dialog covers the transmit buttons
        val backdropOn = prefs().getBoolean("tabletBackdrop", true)
        val layouts = TabletLayout.values()
        val items = layouts.map { (if (it == layout()) "● " else "○ ") + it.title + " layout" } + listOf(
            "Spectrum behind the frequency: " + if (backdropOn) "on" else "off",
            "Spectrum stream: " + if (a.client.spectrumEnabled) "on" else "off",
            "More receiver controls...",
            "DX spots (${a.bandSpots.size})...",
            "Listening options...",
            "Show or hide the connection details",
        )
        AlertDialog.Builder(a).setTitle("Console menu")
            .setItems(items.toTypedArray()) { _, i ->
                if (i < layouts.size) {
                    prefs().edit().putString("tabletLayout", layouts[i].name).apply()
                    a.rebuildTablet()
                } else when (i - layouts.size) {
                    0 -> {
                        prefs().edit().putBoolean("tabletBackdrop", !backdropOn).apply()
                        backdrop?.visibility = if (backdropOn) View.GONE else View.VISIBLE
                    }
                    1 -> {
                        a.client.setSpectrumEnabled(!a.client.spectrumEnabled)
                        if (!a.client.spectrumEnabled) views.forEach { list -> list.forEach { it.clearWaterfall() } }
                    }
                    2 -> showReceiverControls()
                    3 -> a.showSpotList()
                    4 -> showOptions()
                    else -> { connOverride = connBar.visibility == View.VISIBLE; applyConnVisibility(a.client.state.connected) }
                }
            }
            .setNegativeButton("Close", null).show()
    }

    /** AGC speed, both noise blankers, filter width, squelch level and favourites: the same controls the phone has. */
    private fun showReceiverControls() {
        a.endTransmit()
        val controls = a.rxControls ?: return
        (controls.view.parent as? ViewGroup)?.removeView(controls.view)
        controls.alwaysOpen()
        controls.render(a.client.state)
        AlertDialog.Builder(a).setView(ScrollView(a).apply {
            setPadding(a.dp(16), a.dp(8), a.dp(16), 0); addView(controls.view)
        }).setPositiveButton("Close", null).show()
    }

    private fun showOptions() {
        val items = arrayOf(a.bufferLabel(), a.bgLabel(), a.compressLabel())
        AlertDialog.Builder(a).setTitle("Listening options")
            .setItems(items) { _, i -> when (i) { 0 -> a.cycleAudioBuffer(); 1 -> a.toggleBackground(); else -> a.toggleCompression() } }
            .setNeutralButton("Link figures") { _, _ ->
                AlertDialog.Builder(a).setTitle("Link figures").setMessage(a.diagText.text.ifEmpty { "Not connected." }).setPositiveButton("OK", null).show()
            }
            .setNegativeButton("Close", null).show()
    }

    /** Big number pad: type MHz (7.074) or kHz (7074). */
    private fun showKeypad(rx: Int) {
        a.endTransmit()
        var text = ""
        val display = TextView(a).apply { textSize = 34f; typeface = Typeface.MONOSPACE; setTextColor(Theme.ACCENT_LIGHT); gravity = Gravity.CENTER; setPadding(0, a.dp(8), 0, a.dp(8)) }
        fun refresh() { display.text = if (text.isEmpty()) "-" else text; display.setTextColor(Theme.ACCENT_LIGHT) }
        refresh()
        val grid = GridLayout(a).apply { columnCount = 3 }
        val keys = listOf("7", "8", "9", "4", "5", "6", "1", "2", "3", ".", "0", "<")
        for ((i, k) in keys.withIndex()) {
            val b = a.button(k) {
                when {
                    k == "<" -> text = text.dropLast(1)
                    k == "." -> if (!text.contains('.') && text.length < 12) text += "."
                    text.length < 12 -> text += k
                }
                refresh()
            }.apply { textSize = 26f }
            grid.addView(b, GridLayout.LayoutParams(GridLayout.spec(i / 3, 1f), GridLayout.spec(i % 3, 1f)).apply { width = 0; height = a.dp(if (landscape) 52 else 64) })
        }
        val body = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(a.dp(16), a.dp(8), a.dp(16), 0); addView(display); addView(grid) }
        val dialog = AlertDialog.Builder(a).setTitle("Frequency for RX${rx + 1}").setView(body)
            .setPositiveButton("Go", null).setNegativeButton("Cancel", null).create()
        dialog.setOnShowListener {
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener {
                val hz = Bands.parseFrequency(text)
                if (hz == null) { display.text = "e.g. 7.074"; display.setTextColor(Color.rgb(255, 90, 90)) }
                else { if (a.client.state.connected) a.client.setFrequency(hz, rx); dialog.dismiss() }
            }
        }
        dialog.show()
    }

    // ---- state -> views --------------------------------------------------------------------------------------------

    private fun applyConnVisibility(connected: Boolean) {
        connBar.visibility = if (connOverride ?: connected) View.GONE else View.VISIBLE
    }

    private fun sUnits(dbm: Double): String =
        if (dbm >= -73.0) "S9+%d".format(Locale.US, Math.round(dbm + 73.0).toInt())
        else "S%d".format(Locale.US, maxOf(0, 9 - Math.round((-73.0 - dbm) / 6.0).toInt()))

    private fun meterLevel(dbm: Double) = ((dbm + 127.0) / 93.0 * 100.0).coerceIn(0.0, 100.0).toInt()

    /** "7.146.000", the way the PC console groups MHz, kHz and Hz. */
    private fun grouped(hz: Long) =
        if (hz > 0) String.format(Locale.US, "%d.%03d.%03d", hz / 1_000_000, hz / 1000 % 1000, hz % 1000) else "--.---.---"

    /** The favourites card shows the newest few; it is rebuilt only when the saved list changes. */
    private fun renderFavourites() {
        val box = favTiles ?: return
        val saved = prefs().getString("favourites", "").orEmpty()
        if (saved == favShown) return
        favShown = saved
        box.removeAllViews()
        val room = if (landscape) 5 else 4
        val tiles: MutableList<View> = Favourites.decode(saved).take(room).map { f ->
            tile(f.name, 13f) {
                if (a.client.state.connected) { a.client.setFrequency(f.freqHz); if (f.mode.isNotEmpty()) a.client.setMode(f.mode.lowercase()) }
            }
        }.toMutableList()
        tiles.add(tile("Save this", 13f) { a.endTransmit(); a.rxControls?.saveFavourite() })
        tiles.add(tile("All...", 13f) { a.endTransmit(); a.rxControls?.showFavourites() })
        for (t in tiles) box.addView(t, LinearLayout.LayoutParams(0, -1, 1f))
    }

    fun render(s: RadioState) {
        if (lastConnected != s.connected) {
            lastConnected = s.connected; connOverride = null
            if (!s.connected) views.forEach { list -> list.forEach { it.clearWaterfall() } }   // no frozen picture of a link that has gone
        }
        applyConnVisibility(s.connected)
        a.statusText.text = if (a.wantConnected && !s.connected && s.status != "Connecting...") s.status + " - retrying"
            else if (s.status.startsWith("Refused")) s.status + " - check the token in Settings > TCI Server" else s.status
        connectBtn.text = if (a.wantConnected || s.connected) "Disconnect" else "Connect"

        setSelected(rx1Btn, s.connected && s.rx == 0)
        setSelected(rx2Btn, s.rx == 1)
        rx2Btn.isEnabled = s.rx2Available
        meterText.text = if (s.connected) String.format(Locale.US, "%s   %.0f dBm   RX%d", sUnits(s.smeterDbm), s.smeterDbm, s.rx + 1) else "Not connected"
        meter.progress = meterLevel(s.smeterDbm)

        freqText?.text = grouped(s.freqHz)
        val band = Bands.containing(s.freqHz)
        bandText?.text = "RX${s.rx + 1} ${s.mode}" + (band?.let { "  -  ${Bands.label(it)}" } ?: "") + "  -  tap the frequency to type one"

        modeButtons.forEachIndexed { i, b -> setSelected(b, s.mode.equals(Modes.all[i], ignoreCase = true)) }
        bandButtons.forEachIndexed { i, b -> setSelected(b, band != null && Bands.all[i].name == band.name) }

        val usable = s.connected && s.rx == 0
        for (b in rxTiles) b.isEnabled = usable
        ritBtn?.let { setSelected(it, usable && s.rit) }
        splitBtn?.let { setSelected(it, usable && s.split) }
        nrBtn?.let { setSelected(it, usable && s.nr) }
        nbBtn?.let { setSelected(it, usable && s.nb1) }
        notchBtn?.let { setSelected(it, usable && s.anf) }
        squelchBtn?.let { setSelected(it, usable && s.sqlOn) }
        agcBtn?.let { b ->
            setSelected(b, usable && s.agc.isNotEmpty() && s.agc != "off")
            b.text = if (s.agc.isEmpty()) "AGC" else "AGC " + s.agc.replaceFirstChar { it.uppercase() }
        }

        volumeLabel?.text = "Volume (RX${s.rx + 1})  ${s.volume}%"
        if (!draggingVolume) volume?.progress = s.volume

        // Spots and the centre frequency for each spectrum.
        for (rx in 0..1) {
            val hz = infoOf(s, rx).freqHz
            val spots = Spots.onSameBand(s.spots, hz)
            views[rx].forEach { it.centerHz = hz; if (!it.traceOnly) it.spots = spots }
        }
        rx2Freq?.text = if (s.rx2Available) grouped(s.rx2.freqHz) else "RX2 is off"
        rx2Info?.text = if (s.rx2Available) "${s.rx2.mode}   ${sUnits(s.rx2.smeterDbm)}" else "switch it on at the PC"
        a.spotsBtn.text = "Spots (${a.bandSpots.size})"
        renderFavourites()

        val on = s.transmitting || s.tuning
        if (!a.txNoteShowing()) {
            txText.text = if (on) String.format(Locale.US, "%s  %.1f W   SWR %.1f", if (s.tuning) "TUNING" else "TRANSMITTING", s.txPowerW, s.swr) else "TX: idle"
            txText.setTextColor(if (on) Color.rgb(255, 90, 90) else Theme.CAPTION)
        }
        // Power bar scale follows the size of the signal (HL2 alone a few watts; with an amplifier much more).
        val scale = when { s.txPowerW > 100 -> 200.0; s.txPowerW > 10 -> 100.0; else -> 10.0 }
        txPower.progress = (s.txPowerW / scale * 100.0).coerceIn(0.0, 100.0).toInt()
    }

    /** The tablet's tiles stand out from their cards, with the colours of the PC console's Modern look. */
    private fun styleTile(b: Button) {
        b.background = a.inset(StateListDrawable().apply {
            addState(intArrayOf(android.R.attr.state_pressed), a.shape(selectedFill, selectedBorder, 8))
            addState(intArrayOf(-android.R.attr.state_enabled), a.shape(Theme.BAR, Theme.BORDER, 8))
            addState(intArrayOf(), a.shape(tileColour, cardBorder, 8))
        })
        b.setTextColor(ColorStateList(
            arrayOf(intArrayOf(-android.R.attr.state_enabled), intArrayOf(android.R.attr.state_pressed), intArrayOf()),
            intArrayOf(Theme.DISABLED, selectedText, Theme.TEXT)))
        b.tag = false
    }

    private fun setSelected(b: Button, on: Boolean) {
        if (b.tag == on) return
        if (!on) { styleTile(b); return }
        b.tag = true
        b.background = a.inset(a.shape(selectedFill, selectedBorder, 8))
        b.setTextColor(selectedText)
    }
}
