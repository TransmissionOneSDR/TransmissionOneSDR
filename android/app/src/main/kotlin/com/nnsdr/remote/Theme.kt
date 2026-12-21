package com.nnsdr.remote

import android.graphics.Color

/** Desktop theme (app/hl2_gui/theme.hpp): near-black panels, thin borders, orange accent. Shared by the phone and tablet layouts. */
internal object Theme {
    val BG = Color.parseColor("#0b0c0f"); val BAR = Color.parseColor("#0e0f13"); val PANEL = Color.parseColor("#15171b")
    val BORDER = Color.parseColor("#24262b"); val TEXT = Color.parseColor("#e8e8ea"); val CAPTION = Color.parseColor("#9a9a9e")
    val ACCENT = Color.parseColor("#db6833"); val ACCENT_LIGHT = Color.parseColor("#f0915c"); val ACCENT_DARK = Color.parseColor("#2a1a10")
    val DISABLED = Color.parseColor("#55565a")
}
