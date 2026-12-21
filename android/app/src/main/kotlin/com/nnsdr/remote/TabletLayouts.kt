package com.nnsdr.remote

/** The tablet's cards and where each ready-made layout puts them, on a 12-column grid like the PC touch console's. No views here, so it is unit-tested. */
enum class TabletCard { FREQ, SIGNAL, MODE, BAND, TUNE, RECEIVER, VOLUME, FAVOURITES, SPECTRUM, RX2, PTT }

data class Cell(val col: Int, val row: Int, val cols: Int, val rows: Int)

data class TabletGrid(val rows: Int, val cells: Map<TabletCard, Cell>)

enum class TabletLayout(val title: String) { STANDARD("Standard"), SPECTRUM("Spectrum"), TWO_RECEIVERS("Two receivers") }

object TabletLayouts {
    const val COLUMNS = 12

    fun saved(name: String?): TabletLayout = TabletLayout.values().firstOrNull { it.name == name } ?: TabletLayout.STANDARD

    fun grid(layout: TabletLayout, landscape: Boolean): TabletGrid = if (landscape) landscape(layout) else portrait(layout)

    private fun landscape(layout: TabletLayout): TabletGrid = TabletGrid(18, when (layout) {
        TabletLayout.STANDARD -> mapOf(
            TabletCard.FREQ to Cell(0, 0, 7, 4), TabletCard.SIGNAL to Cell(7, 0, 5, 4),
            TabletCard.MODE to Cell(0, 4, 4, 5), TabletCard.TUNE to Cell(4, 4, 4, 5), TabletCard.RECEIVER to Cell(8, 4, 4, 5),
            TabletCard.BAND to Cell(0, 9, 8, 5), TabletCard.VOLUME to Cell(8, 9, 4, 3),
            TabletCard.FAVOURITES to Cell(0, 14, 8, 4), TabletCard.PTT to Cell(8, 12, 4, 6),
        )
        TabletLayout.SPECTRUM -> mapOf(
            TabletCard.FREQ to Cell(0, 0, 7, 3), TabletCard.SIGNAL to Cell(7, 0, 5, 3), TabletCard.SPECTRUM to Cell(0, 3, 12, 7),
            TabletCard.MODE to Cell(0, 10, 4, 5), TabletCard.BAND to Cell(4, 10, 4, 5), TabletCard.TUNE to Cell(8, 10, 4, 3),
            TabletCard.VOLUME to Cell(8, 13, 4, 2), TabletCard.FAVOURITES to Cell(0, 15, 8, 3), TabletCard.PTT to Cell(8, 15, 4, 3),
        )
        TabletLayout.TWO_RECEIVERS -> mapOf(
            TabletCard.FREQ to Cell(0, 0, 6, 4), TabletCard.SIGNAL to Cell(0, 4, 6, 4), TabletCard.RX2 to Cell(6, 0, 6, 8),
            TabletCard.SPECTRUM to Cell(0, 8, 12, 5), TabletCard.MODE to Cell(0, 13, 3, 5), TabletCard.BAND to Cell(3, 13, 3, 5),
            TabletCard.VOLUME to Cell(6, 13, 3, 2), TabletCard.TUNE to Cell(6, 15, 3, 3), TabletCard.PTT to Cell(9, 13, 3, 5),
        )
    })

    /** Portrait: the same cards, one below another at full width. */
    private fun portrait(layout: TabletLayout): TabletGrid {
        val stack = when (layout) {
            TabletLayout.STANDARD -> listOf(TabletCard.FREQ to 6, TabletCard.SIGNAL to 2, TabletCard.TUNE to 4, TabletCard.MODE to 4,
                TabletCard.BAND to 4, TabletCard.RECEIVER to 4, TabletCard.VOLUME to 2, TabletCard.FAVOURITES to 3, TabletCard.PTT to 5)
            TabletLayout.SPECTRUM -> listOf(TabletCard.FREQ to 5, TabletCard.SIGNAL to 2, TabletCard.SPECTRUM to 9, TabletCard.TUNE to 4,
                TabletCard.MODE to 4, TabletCard.BAND to 4, TabletCard.VOLUME to 2, TabletCard.FAVOURITES to 3, TabletCard.PTT to 4)
            TabletLayout.TWO_RECEIVERS -> listOf(TabletCard.FREQ to 5, TabletCard.SIGNAL to 2, TabletCard.RX2 to 9, TabletCard.SPECTRUM to 8,
                TabletCard.TUNE to 4, TabletCard.MODE to 4, TabletCard.BAND to 4, TabletCard.VOLUME to 2, TabletCard.PTT to 4)
        }
        var row = 0
        val cells = stack.associate { (card, height) -> card to Cell(0, row, COLUMNS, height).also { row += height } }
        return TabletGrid(row, cells)
    }
}
