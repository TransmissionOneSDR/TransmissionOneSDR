package com.nnsdr.remote

import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.SocketTimeoutException
import java.security.SecureRandom

/** A PC that answered the "is there a radio here?" broadcast. */
data class FoundPc(val host: String, val name: String, val port: Int, val tokenRequired: Boolean)

/** How a pairing attempt ended. */
sealed class PairResult {
    data class Token(val token: String) : PairResult()
    object Denied : PairResult()
    object NoAnswer : PairResult()
}

/**
 * Finding the PC on the home network and getting its access token without typing (the PC side is TciServer + tci_discovery.hpp).
 * Wire format, UDP port 50002:
 *   phone -> "TOSDR-DISCOVER 1"                                       (broadcast)
 *   PC    -> "TOSDR-HERE 1 {"name":"SHACK-PC","port":50001,"token":true}"
 *   phone -> "TOSDR-PAIR 1 {"name":"Pixel 8","code":"4821","nonce":"..."}"   (to one PC)
 *   PC    -> "TOSDR-TOKEN 1 {"nonce":"...","token":"..."}"  only after the operator clicks Allow on the PC,
 *            or "TOSDR-DENIED 1 {"nonce":"..."}"
 * The parsing and building are pure functions so they are unit-tested; the sockets are thin wrappers around them.
 * Everything arriving from the network is untrusted.
 */
object Discovery {
    const val PORT = 50002
    const val REQUEST = "TOSDR-DISCOVER 1"
    private const val HERE = "TOSDR-HERE 1 "
    private const val PAIR = "TOSDR-PAIR 1 "
    private const val TOKEN = "TOSDR-TOKEN 1 "
    private const val DENIED = "TOSDR-DENIED 1 "
    private const val MAX_DATAGRAM = 512

    fun parseHere(host: String, text: String): FoundPc? {
        if (text.length > MAX_DATAGRAM || !text.startsWith(HERE)) return null
        val o = MiniJson.parseFlat(text.substring(HERE.length)) ?: return null
        val port = (o["port"] as? Number)?.toInt() ?: return null
        if (port !in 1..65535) return null
        val name = (o["name"] as? String)?.trim().orEmpty().take(64).ifEmpty { host }
        return FoundPc(host, name, port, o["token"] == true)
    }

    fun buildPair(name: String, code: String, nonce: String): String =
        PAIR + MiniJson.obj("name" to name.take(40).ifBlank { "Android phone" }, "code" to code, "nonce" to nonce)

    /** The token for a reply that matches [nonce]; [PairResult.Denied] for a matching refusal; null for anything else. */
    fun parsePairReply(text: String, nonce: String): PairResult? {
        if (text.length > MAX_DATAGRAM) return null
        val body = when {
            text.startsWith(TOKEN) -> text.substring(TOKEN.length)
            text.startsWith(DENIED) -> text.substring(DENIED.length)
            else -> return null
        }
        val o = MiniJson.parseFlat(body) ?: return null
        if (o["nonce"] != nonce) return null   // someone else's pairing, or a stray packet
        if (text.startsWith(DENIED)) return PairResult.Denied
        val token = (o["token"] as? String).orEmpty()
        return if (token.isEmpty()) PairResult.Denied else PairResult.Token(token)
    }

    private val random = SecureRandom()
    fun newCode(): String = String.format(java.util.Locale.US, "%04d", random.nextInt(10000))
    fun newNonce(): String = (1..16).map { "0123456789abcdef"[random.nextInt(16)] }.joinToString("")

    /** Broadcasts the request and collects answers for [timeoutMs]. Blocking: call from a background thread. */
    fun findPcs(timeoutMs: Int = 1500, extraBroadcast: InetAddress? = null): List<FoundPc> {
        val found = LinkedHashMap<String, FoundPc>()
        try {
            DatagramSocket().use { socket ->
                socket.broadcast = true
                socket.soTimeout = 200
                val data = REQUEST.toByteArray()
                for (target in listOfNotNull(InetAddress.getByName("255.255.255.255"), extraBroadcast)) {
                    try { socket.send(DatagramPacket(data, data.size, target, PORT)) } catch (_: Exception) {}
                }
                val deadline = System.currentTimeMillis() + timeoutMs
                val buf = ByteArray(MAX_DATAGRAM + 1)
                while (System.currentTimeMillis() < deadline) {
                    val packet = DatagramPacket(buf, buf.size)
                    try { socket.receive(packet) } catch (_: SocketTimeoutException) { continue }
                    val host = packet.address.hostAddress ?: continue
                    val pc = parseHere(host, String(packet.data, 0, packet.length)) ?: continue
                    found[host] = pc
                }
            }
        } catch (_: Exception) { /* no network: nothing found */ }
        return found.values.toList()
    }

    /**
     * Asks the PC at [host] to hand over its access token. The operator has to click Allow on the PC, so this waits up to
     * [timeoutMs]; [cancelled] is polled so the phone's Cancel button works. Blocking: call from a background thread.
     */
    fun pair(host: String, name: String, code: String, nonce: String, timeoutMs: Int = 50_000, cancelled: () -> Boolean = { false }): PairResult {
        try {
            DatagramSocket().use { socket ->
                socket.soTimeout = 300
                val data = buildPair(name, code, nonce).toByteArray()
                socket.send(DatagramPacket(data, data.size, InetAddress.getByName(host), PORT))
                val deadline = System.currentTimeMillis() + timeoutMs
                val buf = ByteArray(MAX_DATAGRAM + 1)
                while (System.currentTimeMillis() < deadline && !cancelled()) {
                    val packet = DatagramPacket(buf, buf.size)
                    try { socket.receive(packet) } catch (_: SocketTimeoutException) { continue }
                    if (packet.address.hostAddress != host) continue   // only the PC we asked
                    parsePairReply(String(packet.data, 0, packet.length), nonce)?.let { return it }
                }
            }
        } catch (_: Exception) {}
        return PairResult.NoAnswer
    }
}

/** Just enough JSON for the flat objects above (strings, numbers, booleans), with no dependency. Null for anything else. */
object MiniJson {
    fun obj(vararg pairs: Pair<String, String>): String =
        pairs.joinToString(",", "{", "}") { (k, v) -> "\"${esc(k)}\":\"${esc(v)}\"" }

    private fun esc(s: String) = buildString { for (c in s) when {
        c == '"' -> append("\\\""); c == '\\' -> append("\\\\"); c < ' ' -> append(' '); else -> append(c)
    } }

    fun parseFlat(text: String): Map<String, Any>? {
        var i = 0
        fun skip() { while (i < text.length && text[i].isWhitespace()) i++ }
        fun str(): String? {
            if (i >= text.length || text[i] != '"') return null
            i++
            val sb = StringBuilder()
            while (i < text.length) {
                val c = text[i++]
                when (c) {
                    '"' -> return sb.toString()
                    '\\' -> {
                        if (i >= text.length) return null
                        when (val e = text[i++]) {
                            '"', '\\', '/' -> sb.append(e)
                            'n' -> sb.append('\n'); 't' -> sb.append('\t'); 'r' -> sb.append('\r')
                            'u' -> { if (i + 4 > text.length) return null; sb.append(text.substring(i, i + 4).toIntOrNull(16)?.toChar() ?: return null); i += 4 }
                            else -> return null
                        }
                    }
                    else -> sb.append(c)
                }
            }
            return null
        }
        skip()
        if (i >= text.length || text[i] != '{') return null
        i++
        val out = LinkedHashMap<String, Any>()
        skip()
        if (i < text.length && text[i] == '}') return out
        while (true) {
            skip()
            val key = str() ?: return null
            skip()
            if (i >= text.length || text[i] != ':') return null
            i++
            skip()
            val value: Any = when {
                i < text.length && text[i] == '"' -> str() ?: return null
                text.startsWith("true", i) -> { i += 4; true }
                text.startsWith("false", i) -> { i += 5; false }
                else -> {
                    val start = i
                    while (i < text.length && (text[i].isDigit() || text[i] == '-' || text[i] == '.')) i++
                    text.substring(start, i).toDoubleOrNull() ?: return null
                }
            }
            out[key] = value
            skip()
            if (i >= text.length) return null
            if (text[i] == ',') { i++; continue }
            if (text[i] == '}') return out
            return null
        }
    }
}
