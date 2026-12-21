package com.nnsdr.remote

import android.annotation.SuppressLint
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder

/**
 * Decides when RX audio playback runs. Playback starts only once [prefillFrames] are queued (a cushion
 * against Wi-Fi jitter) and, if the queue runs dry, pauses and refills instead of stuttering. Pure, so it is
 * unit-tested.
 */
class PrefillPolicy(private val prefillFrames: Int) {
    enum class Action { NONE, START, PAUSE }

    var playing = false
        private set

    /** True when so much is already queued that adding more would only add delay. */
    fun tooMuch(queuedFrames: Long): Boolean = playing && queuedFrames > prefillFrames * 2L

    fun update(queuedFrames: Long): Action = when {
        !playing && queuedFrames >= prefillFrames -> { playing = true; Action.START }
        playing && queuedFrames <= 0 -> { playing = false; Action.PAUSE }
        else -> Action.NONE
    }
}

/**
 * Plays the RX audio stream. [bufferMs] is the jitter cushion: playback waits until that much audio is
 * queued and re-fills after an underrun. Larger = fewer dropouts on a weak link, more delay. The track holds
 * up to three times the cushion; anything beyond that is dropped so delay can never build up.
 */
class RxPlayer(private val rate: Int, bufferMs: Int = DEFAULT_BUFFER_MS) {
    companion object {
        const val DEFAULT_BUFFER_MS = 100
        val BUFFER_CHOICES_MS = intArrayOf(100, 250, 500, 1000)
    }

    private val prefillFrames = rate * bufferMs / 1000
    private val policy = PrefillPolicy(prefillFrames)
    private val minBuf = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT)
    private val track = AudioTrack.Builder()
        .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
        .setAudioFormat(AudioFormat.Builder().setSampleRate(rate).setEncoding(AudioFormat.ENCODING_PCM_16BIT).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
        .setBufferSizeInBytes(maxOf(minBuf, prefillFrames * 3 * 2))
        .setTransferMode(AudioTrack.MODE_STREAM)
        .build()
    private var framesWritten = 0L

    fun play(samples: FloatArray, sampleRate: Int) {
        if (sampleRate != rate) return
        val pcm = ShortArray(samples.size) { (samples[it].coerceIn(-1f, 1f) * 32767f).toInt().toShort() }
        try {
            // Looked at BEFORE writing: that is the only moment an emptied buffer can be seen.
            val before = queued()
            apply(policy.update(before))
            if (policy.tooMuch(before)) return
            val n = track.write(pcm, 0, pcm.size, AudioTrack.WRITE_NON_BLOCKING)
            if (n > 0) framesWritten += n
            apply(policy.update(queued()))
        } catch (e: IllegalStateException) { /* released while a block was in flight */ }
    }

    private fun queued() = framesWritten - (track.playbackHeadPosition.toLong() and 0xFFFFFFFFL)

    private fun apply(action: PrefillPolicy.Action) = when (action) {
        PrefillPolicy.Action.START -> track.play()
        PrefillPolicy.Action.PAUSE -> track.pause()
        PrefillPolicy.Action.NONE -> {}
    }

    fun release() { runCatching { track.stop() }; runCatching { track.release() } }
}

/** Captures the microphone at 48 kHz and hands 8 kHz mono int16 blocks to [onBlock] while running. */
class MicCapture(private val onBlock: (ShortArray, Int) -> Unit) {
    @Volatile private var running = false
    private var thread: Thread? = null

    @SuppressLint("MissingPermission")
    fun start(): Boolean {
        if (running) return true
        val rate = 48000
        val min = AudioRecord.getMinBufferSize(rate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
        if (min <= 0) return false
        val rec = try {
            AudioRecord(MediaRecorder.AudioSource.VOICE_COMMUNICATION, rate, AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT, maxOf(min, rate / 5 * 2))
        } catch (e: Exception) { return false }
        if (rec.state != AudioRecord.STATE_INITIALIZED) { rec.release(); return false }
        running = true
        thread = Thread({
            val dec = Decimator(rate / RadioClient.TX_AUDIO_RATE)
            val inBuf = ShortArray(960) // 20 ms
            val out = ShortArray(960 / 6 + 1)
            rec.startRecording()
            try {
                while (running) {
                    val n = rec.read(inBuf, 0, inBuf.size)
                    if (n <= 0) break
                    val m = dec.process(inBuf, n, out)
                    if (m > 0) onBlock(out, m)
                }
            } finally { runCatching { rec.stop() }; rec.release() }
        }, "mic").also { it.start() }
        return true
    }

    fun stop() { running = false; thread?.join(500); thread = null }
}
