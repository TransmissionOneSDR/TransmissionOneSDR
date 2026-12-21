package com.nnsdr.remote

import android.content.Context
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import java.util.Locale

/**
 * The receiver controls shared by the phone and tablet layouts (2026-10-09): favourite frequencies kept on the phone, AGC speed,
 * noise blankers / noise reduction / notch, filter width and squelch. They only build views and show state; everything that talks
 * to the radio is [RadioClient]. The PC's TCI server applies these to RX1, so they are disabled while RX2 is the selected receiver.
 */
class ReceiverControls(private val a: MainActivity) {
    val view = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }

    private val agcNames = listOf("off" to "Off", "long" to "Long", "slow" to "Slow", "med" to "Med", "fast" to "Fast")
    private val agcButtons = ArrayList<Pair<String, Button>>()
    private lateinit var nb1: Button
    private lateinit var nb2: Button
    private lateinit var nr: Button
    private lateinit var anf: Button
    private lateinit var sql: Button
    private lateinit var widthText: TextView
    private lateinit var sqlText: TextView
    private lateinit var favBtn: Button
    private val body = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
    private val hint = a.label("", 12f)
    private lateinit var toggle: Button
    private val allButtons = ArrayList<View>()
    private var shown = false

    init { build(); refreshFavourites() }

    private fun row(vararg items: Pair<View, Float>, heightDp: Int = 44) = LinearLayout(a).apply {
        for ((v, w) in items) addView(v, LinearLayout.LayoutParams(0, a.dp(heightDp), w))
    }

    private fun btn(text: String, onClick: () -> Unit): Button = a.button(text, onClick).also { allButtons.add(it) }

    private fun build() {
        val prefs = a.getSharedPreferences("nnsdr", Context.MODE_PRIVATE)
        shown = prefs.getBoolean("rxControlsShown", a.client.dualSpectrum)   // folded on a phone to start with
        val head = LinearLayout(a)
        head.addView(a.section("Receiver controls"), LinearLayout.LayoutParams(0, -2, 1f).apply { gravity = android.view.Gravity.CENTER_VERTICAL })
        toggle = a.button(if (shown) "Hide" else "Show") {
            shown = !shown
            body.visibility = if (shown) View.VISIBLE else View.GONE
            toggle.text = if (shown) "Hide" else "Show"
            prefs.edit().putBoolean("rxControlsShown", shown).apply()
        }
        head.addView(toggle, LinearLayout.LayoutParams(a.dp(80), a.dp(34)))
        view.addView(head)
        body.visibility = if (shown) View.VISIBLE else View.GONE
        view.addView(body)
        body.addView(hint)

        // Favourites (kept on this phone)
        body.addView(a.label("Favourites", 12f))
        favBtn = a.button("Favourites (0)") { showFavourites() }
        body.addView(row(a.button("Save this frequency") { saveFavourite() } to 1.4f, favBtn to 1f))

        // AGC
        body.addView(a.label("AGC speed", 12f))
        val agcRow = LinearLayout(a)
        for ((wire, label) in agcNames) {
            val b = btn(label) { a.client.setAgc(wire) }
            agcButtons.add(wire to b)
            agcRow.addView(b, LinearLayout.LayoutParams(0, a.dp(44), 1f))
        }
        body.addView(agcRow)

        // Noise tools
        body.addView(a.label("Noise", 12f))
        nb1 = btn("NB1") { a.client.setNoiseBlanker(0, !a.client.state.nb1) }
        nb2 = btn("NB2") { a.client.setNoiseBlanker(1, !a.client.state.nb2) }
        nr = btn("NR") { a.client.setNoiseReduction(!a.client.state.nr) }
        anf = btn("Notch") { a.client.setNotch(!a.client.state.anf) }
        body.addView(row(nb1 to 1f, nb2 to 1f, nr to 1f, anf to 1f))

        // Filter width
        body.addView(a.label("Filter width", 12f))
        widthText = a.label("-", 15f).apply { gravity = android.view.Gravity.CENTER; setTextColor(Theme.TEXT) }
        body.addView(row(btn("-") { stepWidth(-1) } to 1f, widthText to 1.4f, btn("+") { stepWidth(1) } to 1f))
        val presets = LinearLayout(a)
        for (hz in listOf(500, 1800, 2400, 2700, 3600)) {
            presets.addView(btn(if (hz < 1000) "$hz" else String.format(Locale.US, "%.1fk", hz / 1000.0)) { a.client.setFilterWidth(hz) }, LinearLayout.LayoutParams(0, a.dp(40), 1f))
        }
        body.addView(presets)

        // Squelch
        body.addView(a.label("Squelch", 12f))
        sql = btn("Squelch") { a.client.setSquelch(!a.client.state.sqlOn) }
        sqlText = a.label("-", 15f).apply { gravity = android.view.Gravity.CENTER; setTextColor(Theme.TEXT) }
        body.addView(row(sql to 1.3f, btn("-") { stepSquelch(-1) } to 0.7f, sqlText to 1f, btn("+") { stepSquelch(1) } to 0.7f))
    }

    private fun stepWidth(direction: Int) {
        val w = a.client.state.filterWidthHz
        if (w <= 0) return
        val step = if (w < 1000) 50 else 100
        a.client.setFilterWidth((w + direction * step).coerceIn(100, 10_000))
    }

    private fun stepSquelch(direction: Int) {
        a.client.setSquelchLevel((a.client.state.sqlLevel + direction * 0.02).coerceIn(0.0, 1.0))
    }

    /** The tablet shows these in a dialog, where there is nothing to fold away. */
    internal fun alwaysOpen() { body.visibility = View.VISIBLE; toggle.visibility = View.GONE }

    internal fun saveFavourite() {
        val s = a.client.state
        if (!s.connected || s.freqHz <= 0) return
        val edit = EditText(a).apply { setText(Bands.formatMhz(s.freqHz) + " " + s.mode); setSingleLine(); with(a) { styleEdit() } }
        android.app.AlertDialog.Builder(a).setTitle("Save favourite").setView(edit)
            .setPositiveButton("Save") { _, _ ->
                val name = edit.text.toString().trim().ifEmpty { Bands.formatMhz(s.freqHz) }
                saveList(Favourites.add(loadList(), Favourite(name, s.freqHz, s.mode)))
                refreshFavourites()
            }.setNegativeButton("Cancel", null).show()
    }

    internal fun showFavourites() {
        val list = loadList()
        if (list.isEmpty()) {
            android.app.AlertDialog.Builder(a).setTitle("Favourites").setMessage("None saved yet. Tune to a frequency and press Save this frequency.").setPositiveButton("OK", null).show()
            return
        }
        val items = list.map { "${it.name}   (${Bands.formatMhz(it.freqHz)} ${it.mode})" }.toTypedArray()
        android.app.AlertDialog.Builder(a).setTitle("Favourites (tap to tune)")
            .setItems(items) { _, i ->
                if (a.client.state.connected) { a.client.setFrequency(list[i].freqHz); if (list[i].mode.isNotEmpty()) a.client.setMode(list[i].mode.lowercase()) }
            }
            .setNeutralButton("Delete...") { _, _ ->
                android.app.AlertDialog.Builder(a).setTitle("Delete which favourite?")
                    .setItems(items) { _, i -> saveList(Favourites.remove(list, i)); refreshFavourites() }.setNegativeButton("Cancel", null).show()
            }
            .setNegativeButton("Close", null).show()
    }

    private fun loadList() = Favourites.decode(a.getSharedPreferences("nnsdr", Context.MODE_PRIVATE).getString("favourites", "").orEmpty())
    private fun saveList(list: List<Favourite>) { a.getSharedPreferences("nnsdr", Context.MODE_PRIVATE).edit().putString("favourites", Favourites.encode(list)).apply() }
    private fun refreshFavourites() { favBtn.text = "Favourites (${loadList().size})" }

    /** Shows the radio's state; the controls that act on RX1 are greyed while RX2 is the selected receiver. */
    fun render(s: RadioState) {
        val usable = s.connected && s.rx == 0
        for (b in allButtons) b.isEnabled = usable
        hint.text = if (s.connected && s.rx != 0) "These controls act on RX1 - select RX1 to use them." else ""
        hint.visibility = if (hint.text.isEmpty()) View.GONE else View.VISIBLE
        for ((wire, b) in agcButtons) a.setSelected(b, usable && s.agc == wire)
        a.setSelected(nb1, usable && s.nb1); a.setSelected(nb2, usable && s.nb2)
        a.setSelected(nr, usable && s.nr); a.setSelected(anf, usable && s.anf); a.setSelected(sql, usable && s.sqlOn)
        widthText.text = if (s.filterWidthHz > 0) "${s.filterWidthHz} Hz" else "-"
        sqlText.text = if (s.connected) String.format(Locale.US, "%.2f", s.sqlLevel) else "-"
    }
}
