package com.nnsdr.remote

import android.content.Context
import android.view.View
import android.view.ViewGroup

/** Places each child in its [Cell] of a grid that fills the space given, so a layout never scrolls. */
internal class CellLayout(context: Context, private val rows: Int, private val gap: Int) : ViewGroup(context) {
    private val cells = HashMap<View, Cell>()

    fun add(view: View, cell: Cell) {
        cells[view] = cell
        addView(view)
    }

    private fun edge(index: Int, count: Int, size: Int) = index * (size + gap) / count

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val w = MeasureSpec.getSize(widthMeasureSpec)
        val h = MeasureSpec.getSize(heightMeasureSpec)
        for ((view, c) in cells) {
            val cw = edge(c.col + c.cols, TabletLayouts.COLUMNS, w) - edge(c.col, TabletLayouts.COLUMNS, w) - gap
            val ch = edge(c.row + c.rows, rows, h) - edge(c.row, rows, h) - gap
            view.measure(MeasureSpec.makeMeasureSpec(maxOf(0, cw), MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(maxOf(0, ch), MeasureSpec.EXACTLY))
        }
        setMeasuredDimension(w, h)
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        for ((view, c) in cells) {
            val x = edge(c.col, TabletLayouts.COLUMNS, r - l)
            val y = edge(c.row, rows, b - t)
            view.layout(x, y, x + view.measuredWidth, y + view.measuredHeight)
        }
    }
}
