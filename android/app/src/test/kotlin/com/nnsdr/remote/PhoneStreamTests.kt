package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Test
import java.nio.ByteBuffer

class PhoneStreamTests {
    @Test fun spectrumBytesCoverTheSameDbRangeThePcUses() {
        val db = PhoneStreams.spectrumDb(ByteBuffer.wrap(byteArrayOf(0, 255.toByte(), 85)))
        assertEquals(-150f, db[0], 0.01f)
        assertEquals(0f, db[1], 0.01f)
        assertEquals(-100f, db[2], 0.01f)
    }

    @Test fun talkBlockCarriesTheWholePacketBehindTheStreamHeader() {
        val block = StreamCodec.parse(PhoneStreams.txBlock(byteArrayOf(1, 2, 3)))!!
        assertEquals(PhoneStreams.OPUS_TX, block.type)
        assertEquals(RadioClient.TX_AUDIO_RATE, block.sampleRate)
        assertEquals(3, block.length)
        assertEquals(3, block.data.remaining())
    }

    @Test fun opusHeaderIsNineteenBytes() {
        val head = PhoneStreams.opusHead(24000)
        assertEquals(19, head.size)
        assertEquals("OpusHead", String(head, 0, 8))
    }
}
