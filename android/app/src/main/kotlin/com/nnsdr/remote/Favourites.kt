package com.nnsdr.remote

/** A saved frequency + mode, kept on the phone. */
data class Favourite(val name: String, val freqHz: Long, val mode: String)

/** The phone's own list of favourite frequencies. Pure encode/decode (one line per entry: `freqHz|mode|name`) so it is unit-tested. */
object Favourites {
    const val MAX = 40

    fun encode(list: List<Favourite>): String =
        list.joinToString("\n") { "${it.freqHz}|${it.mode.filterNot { c -> c == '|' || c == '\n' }}|${clean(it.name)}" }

    fun decode(text: String): List<Favourite> = text.lines().mapNotNull { line ->
        val parts = line.split('|', limit = 3)
        if (parts.size < 3) return@mapNotNull null
        val hz = parts[0].trim().toLongOrNull()?.takeIf { it in 100_000L..60_000_000L } ?: return@mapNotNull null
        Favourite(clean(parts[2]).ifEmpty { Bands.formatMhz(hz) }, hz, parts[1].trim().uppercase())
    }.take(MAX)

    /** Adds [fav] at the top; a favourite already at the same frequency and mode is replaced (renamed) rather than duplicated. */
    fun add(list: List<Favourite>, fav: Favourite): List<Favourite> =
        (listOf(fav) + list.filterNot { it.freqHz == fav.freqHz && it.mode == fav.mode }).take(MAX)

    fun remove(list: List<Favourite>, index: Int): List<Favourite> = list.filterIndexed { i, _ -> i != index }

    private fun clean(name: String) = name.replace('|', ' ').replace('\n', ' ').trim().take(40)
}
