package com.nnsdr.remote

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class DiscoveryTests {
    @Test fun parsesAPcReply() {
        val pc = Discovery.parseHere("192.168.0.128", """TOSDR-HERE 1 {"name":"SHACK-PC","port":50001,"token":true}""")
        assertNotNull(pc)
        assertEquals("SHACK-PC", pc!!.name)
        assertEquals(50001, pc.port)
        assertTrue(pc.tokenRequired)
        assertEquals("192.168.0.128", pc.host)
    }

    @Test fun anUnnamedPcShowsItsAddress() {
        assertEquals("10.0.0.5", Discovery.parseHere("10.0.0.5", """TOSDR-HERE 1 {"port":50001}""")!!.name)
    }

    @Test fun rejectsJunkReplies() {
        assertNull(Discovery.parseHere("h", "hello"))
        assertNull(Discovery.parseHere("h", "TOSDR-HERE 1 {not json"))
        assertNull(Discovery.parseHere("h", """TOSDR-HERE 1 {"port":0}"""))
        assertNull(Discovery.parseHere("h", """TOSDR-HERE 1 {"port":70000}"""))
        assertNull(Discovery.parseHere("h", """TOSDR-HERE 1 {"port":"50001"}"""))
        assertNull(Discovery.parseHere("h", "TOSDR-HERE 1 " + "x".repeat(600)))
    }

    @Test fun buildsAPairRequestTheServerAccepts() {
        val text = Discovery.buildPair("Pixel 8", "4821", "9f3c2ab41d7e0a11")
        assertTrue(text.startsWith("TOSDR-PAIR 1 "))
        val o = MiniJson.parseFlat(text.removePrefix("TOSDR-PAIR 1 "))!!
        assertEquals("Pixel 8", o["name"])
        assertEquals("4821", o["code"])
        assertEquals("9f3c2ab41d7e0a11", o["nonce"])
    }

    @Test fun aTokenReplyMustCarryOurNonce() {
        val nonce = "9f3c2ab41d7e0a11"
        val good = """TOSDR-TOKEN 1 {"nonce":"$nonce","token":"abc123"}"""
        assertEquals(PairResult.Token("abc123"), Discovery.parsePairReply(good, nonce))
        assertNull(Discovery.parsePairReply(good, "ffffffffffffffff"))   // someone else's pairing
        assertEquals(PairResult.Denied, Discovery.parsePairReply("""TOSDR-DENIED 1 {"nonce":"$nonce"}""", nonce))
        assertEquals(PairResult.Denied, Discovery.parsePairReply("""TOSDR-TOKEN 1 {"nonce":"$nonce","token":""}""", nonce))
        assertNull(Discovery.parsePairReply("garbage", nonce))
        assertNull(Discovery.parsePairReply("""TOSDR-TOKEN 1 {"token":"abc"}""", nonce))
    }

    @Test fun codesAndNoncesLookRight() {
        repeat(50) {
            assertTrue(Discovery.newCode().matches(Regex("[0-9]{4}")))
            assertTrue(Discovery.newNonce().matches(Regex("[0-9a-f]{16}")))
        }
        assertFalse(Discovery.newNonce() == Discovery.newNonce())
    }

    @Test fun miniJsonHandlesEscapesAndRejectsBadInput() {
        val o = MiniJson.parseFlat("""{"a":"x\"y\\z","n":-1.5,"b":false}""")!!
        assertEquals("x\"y\\z", o["a"])
        assertEquals(-1.5, o["n"])
        assertEquals(false, o["b"])
        assertNull(MiniJson.parseFlat("""{"a":}"""))
        assertNull(MiniJson.parseFlat("[1]"))
        assertNull(MiniJson.parseFlat("""{"a":"unterminated"""))
        assertEquals("""{"k":"a\"b"}""", MiniJson.obj("k" to "a\"b"))
    }
}
