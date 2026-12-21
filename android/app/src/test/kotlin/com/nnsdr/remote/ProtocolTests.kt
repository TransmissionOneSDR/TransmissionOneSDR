package com.nnsdr.remote

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin

class ProtocolTests {
    @Test fun formatsAndParsesCommands() {
        assertEquals("vfo:0,0,7074000;", Tci.format("vfo", 0, 0, 7074000))
        assertEquals("start;", Tci.format("start"))
        val cmds = Tci.parse("vfo:0,0,7074000;modulation:0,USB;ready;;junk")
        assertEquals(4, cmds.size)
        assertEquals("vfo", cmds[0].name)
        assertEquals(7074000, cmds[0].int(2))
        assertEquals("usb", cmds[1].args[1].lowercase())
        assertEquals("ready", cmds[2].name)
        assertTrue(cmds[2].args.isEmpty())
        assertEquals("junk", cmds[3].name)
    }

    @Test fun parsesBoolAndDoubleSafely() {
        val c = Tci.parse("rx_channel_sensors:0,0,-73.5;trx:0,true;")
        assertEquals(-73.5, c[0].double(2)!!, 1e-9)
        assertNull(c[0].int(2))
        assertNull(c[0].double(9))
        assertEquals(true, c[1].bool(1))
        assertNull(c[1].bool(0))
    }

    @Test fun txAudioBlockLayoutMatchesSpec() {
        val block = StreamCodec.buildTxAudio(8000, shortArrayOf(1, -2, 300))
        val b = ByteBuffer.wrap(block).order(ByteOrder.LITTLE_ENDIAN)
        assertEquals(64 + 6, block.size)
        assertEquals(8000, b.getInt(4))
        assertEquals(SampleFormat.INT16, b.getInt(8))
        assertEquals(3, b.getInt(20))
        assertEquals(StreamType.TX_AUDIO, b.getInt(24))
        assertEquals(1, b.getInt(28))
        assertEquals(-2, b.getShort(66).toInt())
    }

    @Test fun parseRejectsMalformedBlocks() {
        assertNull(StreamCodec.parse(ByteArray(10)))
        assertNull(StreamCodec.parse(ByteArray(64 + 20000)))
        val bad = StreamCodec.buildTxAudio(8000, shortArrayOf(1))
        bad[8] = 9 // unknown format
        assertNull(StreamCodec.parse(bad))
    }

    @Test fun roundTripsAudioBlock() {
        val samples = ShortArray(100) { (it * 300 - 15000).toShort() }
        val blk = StreamCodec.parse(StreamCodec.buildTxAudio(8000, samples))!!
        val f = StreamCodec.toFloats(blk)
        assertEquals(100, f.size)
        assertEquals(samples[7] / 32768f, f[7], 1e-6f)
    }

    @Test fun decimatorIsChunkInvariant() {
        val x = ShortArray(600) { (1000 * sin(2 * PI * it / 40)).toInt().toShort() }
        val whole = ShortArray(100)
        Decimator(6).process(x, 600, whole)
        val d = Decimator(6)
        val parts = ShortArray(100)
        var o = 0
        var pos = 0
        for (n in listOf(7, 100, 1, 250, 242)) {
            val tmp = x.copyOfRange(pos, pos + n)
            val out = ShortArray(n)
            val c = d.process(tmp, n, out)
            System.arraycopy(out, 0, parts, o, c)
            o += c
            pos += n
        }
        assertEquals(100, o)
        assertArrayEquals(whole, parts)
    }

    @Test fun fftPlacesToneInExpectedBin() {
        val n = 256
        val re = FloatArray(n) { cos(2 * PI * 20 * it / n).toFloat() }
        val im = FloatArray(n) { sin(2 * PI * 20 * it / n).toFloat() }
        Fft.transform(re, im)
        val peak = (0 until n).maxByOrNull { re[it] * re[it] + im[it] * im[it] }
        assertEquals(20, peak)
    }

    @Test fun analyzerPutsPositiveOffsetRightOfCentre() {
        var line: FloatArray? = null
        val a = SpectrumAnalyzer(256) { line = it }
        val iq = FloatArray(512) { i ->
            val t = i / 2
            if (i % 2 == 0) cos(2 * PI * 32 * t / 256).toFloat() else sin(2 * PI * 32 * t / 256).toFloat()
        }
        a.feed(iq)
        val l = line!!
        val peak = l.indices.maxByOrNull { l[it] }!!
        assertEquals(128 + 32, peak)
    }
}
