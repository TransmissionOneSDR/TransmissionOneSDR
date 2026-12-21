package com.nnsdr.remote

import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.log10
import kotlin.math.sin

/** In-place radix-2 complex FFT. */
object Fft {
    fun transform(re: FloatArray, im: FloatArray) {
        val n = re.size
        require(n > 0 && n and (n - 1) == 0 && im.size == n) { "size must be a power of two" }
        var j = 0
        for (i in 1 until n) {
            var bit = n shr 1
            while (j and bit != 0) {
                j = j xor bit
                bit = bit shr 1
            }
            j = j xor bit
            if (i < j) {
                val t = re[i]; re[i] = re[j]; re[j] = t
                val u = im[i]; im[i] = im[j]; im[j] = u
            }
        }
        var len = 2
        while (len <= n) {
            val ang = -2.0 * PI / len
            val wr = cos(ang).toFloat()
            val wi = sin(ang).toFloat()
            var i = 0
            while (i < n) {
                var cr = 1f
                var ci = 0f
                for (k in 0 until len / 2) {
                    val a = i + k
                    val b = a + len / 2
                    val tr = re[b] * cr - im[b] * ci
                    val ti = re[b] * ci + im[b] * cr
                    re[b] = re[a] - tr; im[b] = im[a] - ti
                    re[a] += tr; im[a] += ti
                    val nr = cr * wr - ci * wi
                    ci = cr * wi + ci * wr
                    cr = nr
                }
                i += len
            }
            len = len shl 1
        }
    }
}

/**
 * Turns interleaved I/Q floats into dB spectrum lines (DC in the middle, negative
 * frequencies on the left), one line per `size` complex samples, lightly averaged.
 */
class SpectrumAnalyzer(
    val size: Int = 1024,
    private val minLineMs: Long = 0,
    private val clockMs: () -> Long = { System.nanoTime() / 1_000_000 },
    private val onLine: (FloatArray) -> Unit,
) {
    companion object {
        const val SCREEN_LINE_MS = 50L // about 20 lines a second is all the eye needs

        /** Squeezes [db] into [out] points keeping the strongest bin of each group, so a narrow signal is never skipped. */
        fun peaks(db: FloatArray, out: FloatArray) {
            for (k in out.indices) {
                val from = (k.toLong() * db.size / out.size).toInt()
                val to = maxOf(from + 1, ((k + 1L) * db.size / out.size).toInt())
                var max = db[from]
                for (i in from + 1 until to) if (db[i] > max) max = db[i]
                out[k] = max
            }
        }
    }
    private var lastLine = Long.MIN_VALUE / 2

    private val window = FloatArray(size) { (0.5 - 0.5 * cos(2.0 * PI * it / (size - 1))).toFloat() }
    private val re = FloatArray(size)
    private val im = FloatArray(size)
    private var fill = 0
    private val avg = FloatArray(size) { -120f }

    fun feed(iq: FloatArray) {
        var i = 0
        while (i + 1 < iq.size) {
            re[fill] = iq[i] * window[fill]
            im[fill] = iq[i + 1] * window[fill]
            fill++
            i += 2
            if (fill == size) {
                emit()
                fill = 0
            }
        }
    }

    private fun emit() {
        Fft.transform(re, im)
        for (k in 0 until size) {
            val src = (k + size / 2) % size
            val p = (re[src] * re[src] + im[src] * im[src]) / (size.toFloat() * size)
            val db = 10f * log10(p + 1e-12f)
            avg[k] = if (avg[k] < -119f) db else avg[k] * 0.6f + db * 0.4f
        }
        // Every block is averaged in; only some are handed to the screen.
        val now = clockMs()
        if (now - lastLine < minLineMs) return
        lastLine = now
        onLine(avg.copyOf())
    }
}
