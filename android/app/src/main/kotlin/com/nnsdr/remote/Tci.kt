package com.nnsdr.remote

import java.nio.ByteBuffer
import java.nio.ByteOrder

/** One TCI text command: `name:arg,arg;`. */
data class TciCommand(val name: String, val args: List<String>) {
    fun int(i: Int): Int? = args.getOrNull(i)?.trim()?.toIntOrNull()
    fun double(i: Int): Double? = args.getOrNull(i)?.trim()?.toDoubleOrNull()
    fun bool(i: Int): Boolean? = when (args.getOrNull(i)?.trim()?.lowercase()) {
        "true" -> true
        "false" -> false
        else -> null
    }
}

object Tci {
    fun format(name: String, vararg args: Any): String =
        if (args.isEmpty()) "$name;" else "$name:${args.joinToString(",")};"

    /** A frame may carry several commands. Empty pieces are dropped. */
    fun parse(text: String): List<TciCommand> = text.split(';').mapNotNull { piece ->
        val p = piece.trim()
        if (p.isEmpty()) return@mapNotNull null
        val colon = p.indexOf(':')
        if (colon < 0) TciCommand(p.lowercase(), emptyList())
        else TciCommand(p.substring(0, colon).trim().lowercase(), p.substring(colon + 1).split(','))
    }
}

/** Stream block types / sample formats from the TCI spec. */
object StreamType {
    const val IQ = 0
    const val RX_AUDIO = 1
    const val TX_AUDIO = 2
    const val TX_CHRONO = 3
}

object SampleFormat {
    const val INT16 = 0
    const val INT24 = 1
    const val INT32 = 2
    const val FLOAT32 = 3
}

class StreamBlock(
    val receiver: Int, val sampleRate: Int, val format: Int, val type: Int, val channels: Int,
    val length: Int, val data: ByteBuffer,
)

object StreamCodec {
    const val HEADER = 64
    const val MAX_DATA = 16384

    /** Returns null for anything malformed - the wire is untrusted. */
    fun parse(bytes: ByteArray): StreamBlock? {
        if (bytes.size < HEADER || bytes.size - HEADER > MAX_DATA) return null
        val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val receiver = b.getInt(0)
        val rate = b.getInt(4)
        val format = b.getInt(8)
        val length = b.getInt(20)
        val type = b.getInt(24)
        val channels = b.getInt(28)
        if (format !in 0..3 || channels !in 1..2 || length < 0) return null
        val data = ByteBuffer.wrap(bytes, HEADER, bytes.size - HEADER).slice().order(ByteOrder.LITTLE_ENDIAN)
        return StreamBlock(receiver, rate, format, type, channels, length, data)
    }

    /** Builds a TX_AUDIO block of int16 mono samples (what the phone sends). */
    fun buildTxAudio(sampleRate: Int, samples: ShortArray, count: Int = samples.size): ByteArray {
        val n = minOf(count, MAX_DATA / 2)
        val out = ByteBuffer.allocate(HEADER + n * 2).order(ByteOrder.LITTLE_ENDIAN)
        out.putInt(0); out.putInt(sampleRate); out.putInt(SampleFormat.INT16); out.putInt(0)
        out.putInt(0); out.putInt(n); out.putInt(StreamType.TX_AUDIO); out.putInt(1)
        for (i in 0 until 8) out.putInt(0)
        for (i in 0 until n) out.putShort(samples[i])
        return out.array()
    }

    /** Decodes block data to floats in -1..1 (interleaved if stereo). */
    fun toFloats(block: StreamBlock): FloatArray {
        val d = block.data.duplicate().order(ByteOrder.LITTLE_ENDIAN)
        return when (block.format) {
            SampleFormat.INT16 -> FloatArray(d.remaining() / 2) { d.short / 32768f }
            SampleFormat.INT32 -> FloatArray(d.remaining() / 4) { d.int / 2147483648f }
            SampleFormat.FLOAT32 -> FloatArray(d.remaining() / 4) { d.float }
            else -> FloatArray(0)
        }
    }
}

/** Boxcar decimator for the microphone (48 kHz -> 8 kHz voice), chunk-invariant. */
class Decimator(private val factor: Int) {
    private var acc = 0f
    private var n = 0

    fun process(input: ShortArray, count: Int, out: ShortArray): Int {
        var o = 0
        for (i in 0 until count) {
            acc += input[i]
            n++
            if (n == factor) {
                out[o++] = (acc / factor).toInt().coerceIn(-32768, 32767).toShort()
                acc = 0f
                n = 0
            }
        }
        return o
    }
}
