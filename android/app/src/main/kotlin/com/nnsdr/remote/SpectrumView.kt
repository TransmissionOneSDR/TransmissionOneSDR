package com.nnsdr.remote

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.view.View

/** Spectrum trace on top, scrolling waterfall below. Feed dB lines from the UI thread. */
class SpectrumView(context: Context) : View(context) {
    var onTap: ((Float) -> Unit)? = null
    /** Spots on the current band, the frequency the display is centred on, and what a tap on a marker does. */
    var spots: List<Spot> = emptyList()
    var centerHz: Long = 0
    var onSpotTap: ((Spot) -> Unit)? = null
    var spanKhz = 48
    /** Just the trace, filling the view and shaded: the tablet's backdrop behind the frequency. */
    var traceOnly = false
    private val label = Paint().apply { color = Color.rgb(150, 165, 180); textSize = 26f; isAntiAlias = true }
    private val wfW = 512
    private val wfH = 160
    private val bmp = Bitmap.createBitmap(wfW, wfH, Bitmap.Config.ARGB_8888).also { it.eraseColor(Color.BLACK) }
    private val px = IntArray(wfW)
    private val line = Paint().apply { color = Color.rgb(90, 220, 120); strokeWidth = 2f; style = Paint.Style.STROKE; isAntiAlias = true }
    private val fill = Paint().apply { color = Color.argb(60, 90, 220, 120); style = Paint.Style.FILL }
    private val bg = Paint().apply { color = Color.rgb(12, 16, 22) }
    private val spotLine = Paint().apply { color = Color.argb(200, 255, 208, 96); strokeWidth = 2f }
    private val spotText = Paint().apply { color = Color.rgb(255, 224, 140); textSize = 24f; isAntiAlias = true }
    private val grid = Paint().apply { color = Color.rgb(50, 60, 70); strokeWidth = 1f }
    private val path = Path()
    private var last: FloatArray? = null
    private val src = Rect()
    private val dst = Rect()
    private var top = 0 // the newest row; the bitmap is a ring, so scrolling copies nothing
    private val wfPoints = FloatArray(wfW)
    private val tracePoints = FloatArray(256)
    private val fillPath = Path()
    private val centre = Paint().apply { color = Color.rgb(140, 60, 60); strokeWidth = 1f }
    var floorDb = -120f
    var topDb = -30f

    fun clearWaterfall() { bmp.eraseColor(Color.BLACK); last = null; invalidate() }

    fun addLine(db: FloatArray) {
        last = db
        SpectrumAnalyzer.peaks(db, wfPoints)
        for (x in 0 until wfW) px[x] = colour(wfPoints[x])
        top = (top + wfH - 1) % wfH
        bmp.setPixels(px, 0, wfW, 0, top, wfW, 1)
        invalidate()
    }

    private fun colour(db: Float): Int {
        val t = ((db - floorDb) / (topDb - floorDb)).coerceIn(0f, 1f)
        val r = (255 * ((t - 0.5f) * 2f).coerceIn(0f, 1f)).toInt()
        val g = (255 * (if (t < 0.5f) t * 2f else 2f - t * 2f).coerceIn(0f, 1f) * 0.9f).toInt()
        val b = (255 * (1f - t * 2f).coerceIn(0f, 1f) * 0.6f + 60 * t).toInt().coerceIn(0, 255)
        return Color.rgb(r, g, b)
    }

    override fun onDraw(canvas: Canvas) {
        val w = width.toFloat()
        val h = height.toFloat()
        canvas.drawRect(0f, 0f, w, h, bg)
        val specH = if (traceOnly) h else h * 0.4f
        if (!traceOnly) {
            for (i in 1 until 4) canvas.drawLine(w * i / 4, 0f, w * i / 4, specH, grid)
            canvas.drawLine(w / 2, 0f, w / 2, h, centre)
        }
        last?.let { db ->
            path.reset()
            val n = tracePoints.size
            SpectrumAnalyzer.peaks(db, tracePoints)
            for (k in 0 until n) {
                val t = ((tracePoints[k] - floorDb) / (topDb - floorDb)).coerceIn(0f, 1f)
                val x = w * k / (n - 1)
                val y = specH - t * specH
                if (k == 0) path.moveTo(x, y) else path.lineTo(x, y)
            }
            fillPath.set(path); fillPath.lineTo(w, specH); fillPath.lineTo(0f, specH); fillPath.close()
            canvas.drawPath(fillPath, fill)
            canvas.drawPath(path, line)
        }
        if (traceOnly) {
            canvas.drawColor(Color.argb(110, 0, 0, 0))
            return
        }
        val half = spanKhz / 2
        for (i in 0..4) {
            val txt = if (i == 2) "0" else (if (i < 2) "-" else "+") + (kotlin.math.abs(i - 2) * half / 2) + "k"
            val x = (w * i / 4f - label.measureText(txt) / 2f).coerceIn(2f, w - label.measureText(txt) - 2f)
            canvas.drawText(txt, x, specH - 6f, label)
        }
        drawSpots(canvas, w, specH)
        // Newest row first: from [top] to the end of the ring, then the wrapped part below it.
        val wfTop = specH.toInt()
        val split = wfTop + ((height - wfTop).toLong() * (wfH - top) / wfH).toInt()
        src.set(0, top, wfW, wfH); dst.set(0, wfTop, width, split)
        canvas.drawBitmap(bmp, src, dst, null)
        if (top > 0) {
            src.set(0, 0, wfW, top); dst.set(0, split, width, height)
            canvas.drawBitmap(bmp, src, dst, null)
        }
    }

    /** Markers for visible spots; labels are packed into a few rows so neighbours do not overprint. */
    private fun drawSpots(canvas: Canvas, w: Float, specH: Float) {
        if (spots.isEmpty() || centerHz <= 0) return
        val rowEnd = floatArrayOf(-1f, -1f, -1f)
        val rowH = spotText.textSize + 2f
        for (s in spots) {
            val p = Spots.position(s, centerHz, spanKhz * 1000) ?: continue
            val x = p * w
            canvas.drawLine(x, 0f, x, specH, spotLine)
            val tw = spotText.measureText(s.call)
            val left = (x + 3f).coerceAtMost(w - tw - 2f)
            val row = rowEnd.indexOfFirst { left > it + 6f }
            if (row >= 0) { canvas.drawText(s.call, left, rowH * (row + 1), spotText); rowEnd[row] = left + tw }
        }
    }

    override fun onTouchEvent(e: android.view.MotionEvent): Boolean {
        if (traceOnly) return false
        if (e.actionMasked == android.view.MotionEvent.ACTION_UP && width > 0) {
            val frac = e.x / width
            // ~14 dp either side of a marker counts as hitting it; a tap elsewhere tunes to that frequency as before.
            val tol = 14f * resources.displayMetrics.density / width
            val spot = Spots.hit(spots, centerHz, spanKhz * 1000, frac, tol)
            if (spot != null && onSpotTap != null) onSpotTap!!.invoke(spot) else onTap?.invoke(frac)
            performClick()
        }
        return true
    }

    override fun performClick(): Boolean = super.performClick()
}
