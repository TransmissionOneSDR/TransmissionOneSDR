package com.nnsdr.remote

import android.media.MediaCodec
import android.media.MediaFormat
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Compressed audio and ready-made spectrum lines, offered by the PC program from 2026-12-08 (its
 * tci_phone_stream.hpp). Opus uses Android's own codec: every supported phone can decode it, but only Android 10
 * and later can encode it, so talk audio stays uncompressed on older ones.
 */
object PhoneStreams {
    const val OPUS_RX = 100
    const val OPUS_TX = 101
    const val SPECTRUM = 102

    /** One spectrum line's bytes back to dB. */
    fun spectrumDb(data: ByteBuffer): FloatArray {
        val d = data.duplicate()
        return FloatArray(d.remaining()) { (d.get().toInt() and 0xFF) * (150f / 255f) - 150f }
    }

    /** The identification header Android's Opus decoder wants (mono). */
    fun opusHead(rate: Int): ByteArray = ByteBuffer.allocate(19).order(ByteOrder.LITTLE_ENDIAN).apply {
        put("OpusHead".toByteArray()); put(1); put(1); putShort(0); putInt(rate); putShort(0); put(0)
    }.array()

    fun txBlock(packet: ByteArray): ByteArray = ByteBuffer.allocate(StreamCodec.HEADER + packet.size).order(ByteOrder.LITTLE_ENDIAN).apply {
        putInt(0); putInt(RadioClient.TX_AUDIO_RATE); putInt(SampleFormat.INT16); putInt(0)
        putInt(0); putInt(packet.size); putInt(OPUS_TX); putInt(1)
        position(StreamCodec.HEADER); put(packet)
    }.array()
}

/** Receiver audio: Opus packets in, [RadioClient.RX_AUDIO_RATE] samples out. Use from one thread. */
class OpusRxDecoder {
    private var rate = RadioClient.RX_AUDIO_RATE
    private val info = MediaCodec.BufferInfo()
    private var timeUs = 0L
    private val codec = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_AUDIO_OPUS).apply {
        val format = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_OPUS, RadioClient.RX_AUDIO_RATE, 1)
        fun nanos(v: Long) = ByteBuffer.allocate(8).order(ByteOrder.nativeOrder()).putLong(v).apply { flip() }
        format.setByteBuffer("csd-0", ByteBuffer.wrap(PhoneStreams.opusHead(RadioClient.RX_AUDIO_RATE)))
        format.setByteBuffer("csd-1", nanos(0))
        format.setByteBuffer("csd-2", nanos(80_000_000))
        configure(format, null, null, 0)
        start()
    }

    fun decode(packet: ByteArray, out: (FloatArray) -> Unit) {
        val i = codec.dequeueInputBuffer(10_000)
        if (i >= 0) {
            codec.getInputBuffer(i)!!.apply { clear(); put(packet) }
            codec.queueInputBuffer(i, 0, packet.size, timeUs, 0)
            timeUs += 20_000
        }
        while (true) {
            val o = codec.dequeueOutputBuffer(info, 0)
            if (o == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) { rate = codec.outputFormat.getInteger(MediaFormat.KEY_SAMPLE_RATE); continue }
            if (o < 0) break
            val shorts = codec.getOutputBuffer(o)!!.apply { position(info.offset); limit(info.offset + info.size) }
                .order(ByteOrder.nativeOrder()).asShortBuffer()
            // The decoder usually answers at 48 kHz. The sound holds nothing above 12 kHz, so every other sample is exact.
            val step = maxOf(1, rate / RadioClient.RX_AUDIO_RATE)
            val pcm = FloatArray(shorts.remaining() / step) { shorts.get(it * step) / 32768f }
            codec.releaseOutputBuffer(o, false)
            if (pcm.isNotEmpty()) out(pcm)
        }
    }

    fun release() { runCatching { codec.stop() }; runCatching { codec.release() } }
}

/** Talk audio: 8 kHz samples in, Opus packets out. The constructor throws where Android cannot encode Opus. */
class OpusTxEncoder {
    private val info = MediaCodec.BufferInfo()
    private var samples = 0L
    private val codec: MediaCodec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_AUDIO_OPUS).also {
        val format = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_OPUS, RadioClient.TX_AUDIO_RATE, 1)
        format.setInteger(MediaFormat.KEY_BIT_RATE, 24_000)
        try { it.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE); it.start() }
        catch (e: Exception) { it.release(); throw e }
    }

    fun encode(pcm: ShortArray, count: Int, out: (ByteArray) -> Unit) {
        val i = codec.dequeueInputBuffer(10_000)
        if (i >= 0) {
            codec.getInputBuffer(i)!!.apply { clear(); order(ByteOrder.nativeOrder()).asShortBuffer().put(pcm, 0, count) }
            codec.queueInputBuffer(i, 0, count * 2, samples * 1_000_000 / RadioClient.TX_AUDIO_RATE, 0)
            samples += count
        }
        drain(0, out)
    }

    /** No more input: hands out the packets still inside. Waits at most a tenth of a second or so. */
    fun finish(out: (ByteArray) -> Unit) {
        val i = codec.dequeueInputBuffer(10_000)
        if (i < 0) return
        codec.queueInputBuffer(i, 0, 0, samples * 1_000_000 / RadioClient.TX_AUDIO_RATE, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
        drain(20_000, out)
    }

    private fun drain(waitUs: Long, out: (ByteArray) -> Unit) {
        var turns = 0
        while (turns++ < 50) {
            val o = codec.dequeueOutputBuffer(info, waitUs)
            if (o == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) continue
            if (o < 0) break
            val buffer = codec.getOutputBuffer(o)!!
            if (info.size > 0 && info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG == 0) {
                val packet = ByteArray(info.size)
                buffer.position(info.offset); buffer.get(packet)
                out(packet)
            }
            val last = info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0
            codec.releaseOutputBuffer(o, false)
            if (last) break
        }
    }

    fun release() { runCatching { codec.stop() }; runCatching { codec.release() } }
}
