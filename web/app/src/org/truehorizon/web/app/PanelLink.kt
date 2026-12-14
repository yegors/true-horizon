// The phone's end of the phone link (app/android/.../link/PanelLink.kt), for a page. The app's own
// class talks through a UDP socket on two threads of its own; a page has neither. This is the same
// protocol on one thread: what the app's transmit and receive loops do, done each frame (`pump`),
// with the datagrams carried by the page (`wire`) instead of a socket. The messages are the
// app's own readers and writers (Wire.kt), and the commands are signed with the pairing secret as
// the app signs them. What the panel sends is held to its signature as the app holds it: a welcome
// to the pairing secret and the hello it answers, the rest to the session's key. The page's
// datagrams are handed over in the order they were made, so the app's check that none is older
// than the last one taken has nothing to do here and is left out.
package org.truehorizon.app.link

import java.nio.ByteBuffer
import java.nio.ByteOrder

/** The newest message of one type, as it arrived. */
class Latest(size: Int) {
    val bytes = ByteArray(size)
    var serial = 0
    var at = 0L

    fun put(from: ByteArray, n: Int, now: Long) {
        from.copyInto(bytes, 0, 0, n)
        at = now
        serial++
    }

    fun copy(to: ByteBuffer) { to.clear(); to.put(bytes); to.flip() }
}

enum class LinkState { Off, Searching, Connected, Lost }

class Outcome(val command: Int, val result: Int, val note: String, val heard: Boolean = true)

/** Where the datagrams go and come from: the page, which hands them to and from the panel's program. */
interface Datagrams {
    fun send(bytes: ByteArray, n: Int)
    /** The next datagram for the phone into `into`: its length, or 0 when there is none. */
    fun receive(into: ByteArray): Int
}

class PanelLink(private val phoneName: String) {
    val flight = Latest(Flight.SIZE)
    val nav = Latest(Nav.SIZE)
    val path = Latest(Path.SIZE)
    val glide = Latest(Glide.SIZE)
    val status = Latest(Status.SIZE)
    val alert = Latest(AlertDetail.SIZE)
    val procedure = Latest(Procedure.SIZE)
    val words = Latest(Words.SIZE)

    var state = LinkState.Off; private set
    var panelId = ""; private set
    var firmware = ""; private set
    var refused = false; private set
    var clockOffset = 0L; private set
    var clockKnown = false; private set
    var rttMs = 0; private set
    var bestRttMs = 0; private set
    var flightsPerSecond = 0; private set
    var lostInLastMinute = 0; private set
    var longestGapMs = 0; private set
    var heardAt = 0L; private set
    /** Datagrams dropped because the panel did not sign them. 0 on a page, where nobody else can send one. */
    var badTags = 0L; private set
    var onOutcome: ((Outcome) -> Unit)? = null

    private class Pending(val bytes: ByteArray, val command: Int, val counter: Long) {
        var firstSentAt = 0L
        var sentAt = 0L
    }

    var wire: Datagrams? = null
    private val queue = ArrayDeque<Pending>()
    private var key: ByteArray? = null
    private var session = 0L
    // The key of the session that is on (HMAC of "THS1" and the session, under the pairing secret). Null with none.
    private var sessionKey: ByteArray? = null
    private var counter = (kotlin.js.Date.now().toLong() / 50) and 0x3fffffffL
    // The number in the hello last said, and the pings of the last two seconds (number and time): a
    // welcome and a pong are taken only for the hello and the ping they carry back.
    private var helloNonce = 0L
    private val pings = LongArray(8)
    private var pingSlot = 0
    private var challenge = 0L
    private var helloAt = 0L
    private var pingAt = 0L
    private val rtts = IntArray(32)
    private val offsets = LongArray(32)
    private var samples = 0

    fun now(): Long = android.os.SystemClock.elapsedRealtime()
    fun panelNow(): Long = now() + clockOffset

    fun start(secret: ByteArray) {
        key = secret
        sessionKey = null; helloNonce = 0; pings.fill(0); badTags = 0
        session = 0; samples = 0; clockKnown = false; refused = false; challenge = 0; helloAt = 0
        state = LinkState.Searching
    }

    fun send(command: Int, a: Int = 0, b: Int = 0, x: Float = Float.NaN, y: Float = Float.NaN,
             latitude: Double = Double.NaN, longitude: Double = Double.NaN, text: String = "") {
        val k = key ?: return
        if (state != LinkState.Connected) {
            onOutcome?.invoke(Outcome(command, Result.Refused, "No panel connected", false))
            return
        }
        val c = Command()
        c.session = session
        c.counter = ++counter
        c.command = command
        c.a = a; c.b = b; c.x = x; c.y = y
        c.latitude = latitude; c.longitude = longitude
        c.text = text
        val bytes = ByteArray(Command.SIZE)
        c.write(ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN), 0)
        sign(k, bytes)
        queue.addLast(Pending(bytes, command, c.counter))
    }

    /** One frame of the link: the panel's datagrams read, then the hello, ping or command due sent. */
    fun pump() {
        val w = wire ?: return
        if (state == LinkState.Off) return
        while (true) {
            val n = w.receive(inBytes)
            if (n <= 0) break
            heard(n, now())
        }
        transmit(w, now())
    }

    // ---- Sending: hello, pings, commands (PanelLink.kt's transmit) -------------------------------
    private val hello = ByteArray(Hello.SIZE)
    private val ping = ByteArray(Ping.SIZE)
    private val pingBuffer = ByteBuffer.wrap(ping).order(ByteOrder.LITTLE_ENDIAN)
    private val pingMessage = Ping()

    private fun transmit(w: Datagrams, t: Long) {
        val quiet = heardAt != 0L && t - heardAt > SILENCE_MS
        if (state == LinkState.Connected && quiet) {
            state = LinkState.Lost
            session = 0
            sessionKey = null
            challenge = 0
            val dropped = queue.toList(); queue.clear()
            for (p in dropped) onOutcome?.invoke(Outcome(p.command, Result.Refused, "The panel stopped answering", false))
        }
        if (state != LinkState.Connected && t - helloAt >= HELLO_EVERY_MS) {
            helloAt = t
            val h = Hello()
            helloNonce = number()
            h.nonce = helloNonce
            h.challenge = challenge
            h.phoneName = phoneName
            h.write(ByteBuffer.wrap(hello).order(ByteOrder.LITTLE_ENDIAN), 0)
            key?.let { sign(it, hello) }
            w.send(hello, hello.size)
        }
        if (state == LinkState.Connected && t - pingAt >= PING_EVERY_MS) {
            pingAt = t
            pingMessage.appMs = t and 0xffffffffL
            pingMessage.nonce = number()
            pings[pingSlot++ % pings.size] = (pingMessage.nonce shl 32) or pingMessage.appMs
            pingMessage.write(pingBuffer, 0)
            w.send(ping, ping.size)
        }
        val p = queue.firstOrNull()
        if (p != null && state == LinkState.Connected) {
            if (p.firstSentAt != 0L && t - p.firstSentAt > GIVE_UP_MS) {
                queue.removeFirst()
                onOutcome?.invoke(Outcome(p.command, Result.Refused, "No answer from the panel", false))
            } else if (t - p.sentAt >= RESEND_MS) {
                if (p.firstSentAt == 0L) p.firstSentAt = t
                p.sentAt = t
                w.send(p.bytes, p.bytes.size)
            }
        }
    }

    // ---- Receiving (PanelLink.kt's receive, one datagram at a time) ------------------------------
    private val inBytes = ByteArray(1500)
    private val buffer = ByteBuffer.wrap(inBytes).order(ByteOrder.LITTLE_ENDIAN)
    private val welcome = Welcome()
    private val pong = Pong()
    private val ack = Ack()
    private var lastSequence = -1
    private var windowAt = 0L
    private var inWindow = 0
    private var lastFlightAt = 0L
    private var gapWindowAt = 0L
    private var gap = 0L
    private val lost = IntArray(60)
    private var lostSecond = 0L

    private fun heard(n: Int, t: Long) {
        val bytes = inBytes
        val type = Wire.typeOf(buffer, n)
        if (type < 0) return
        // Everything but a welcome and the pieces is signed under the session's key, and dropped when it is not.
        if (type != Type.Welcome && type != Type.Chunk && type != Type.GroundPiece) {
            val k = sessionKey ?: return
            if (!signed(k, bytes, n)) {
                badTags++
                return
            }
        }
        when (type) {
            Type.Flight -> if (n == Flight.SIZE) {
                heardAt = t
                flight.put(bytes, n, t)
                val sequence = buffer.getShort(4).toInt() and 0xffff
                val second = t / 1000
                if (second != lostSecond) {
                    var k = lostSecond + 1
                    while (k <= second && k - lostSecond <= 60) { lost[(k % 60).toInt()] = 0; k++ }
                    lostSecond = second
                    lostInLastMinute = lost.sum()
                }
                if (lastSequence >= 0) {
                    val missed = ((sequence - lastSequence) and 0xffff) - 1
                    if (missed in 1..999) lost[(second % 60).toInt()] += missed
                }
                lastSequence = sequence
                inWindow++
                if (t - windowAt >= 1000) {
                    flightsPerSecond = (inWindow * 1000L / (t - windowAt)).toInt()
                    inWindow = 0
                    windowAt = t
                }
                if (lastFlightAt != 0L && t - lastFlightAt > gap) gap = t - lastFlightAt
                lastFlightAt = t
                if (t - gapWindowAt >= 10000) {
                    longestGapMs = gap.toInt()
                    gap = 0
                    gapWindowAt = t
                } else if (gap > longestGapMs) longestGapMs = gap.toInt()
            }
            Type.Nav -> if (n == Nav.SIZE) nav.put(bytes, n, t)
            Type.Path -> if (n == Path.SIZE) path.put(bytes, n, t)
            Type.Glide -> if (n == Glide.SIZE) glide.put(bytes, n, t)
            Type.Status -> if (n == Status.SIZE) status.put(bytes, n, t)
            Type.AlertDetail -> if (n == AlertDetail.SIZE) alert.put(bytes, n, t)
            Type.Procedure -> if (n == Procedure.SIZE) procedure.put(bytes, n, t)
            Type.Words -> if (n == Words.SIZE) words.put(bytes, n, t)
            Type.Welcome -> if (n == Welcome.SIZE) {
                welcome.read(buffer, 0)
                // The answer to the hello last said, signed with the pairing secret. A refusal cannot be
                // signed (the panel that says it shares no secret with this phone) and gives no session.
                if (helloNonce == 0L || welcome.nonce != helloNonce) return
                if (welcome.result != Result.BadSignature && !(key?.let { signed(it, bytes, n) } ?: false)) {
                    badTags++
                    return
                }
                if (welcome.result == Result.Done && welcome.session != 0L) {
                    if (welcome.session != session) {
                        session = welcome.session
                        sessionKey = streamKey(key ?: return, session)
                        lastSequence = -1
                    }
                    panelId = welcome.panelId
                    firmware = welcome.firmware
                    refused = false
                    challenge = 0
                    heardAt = t
                    state = LinkState.Connected
                } else if (welcome.result == Result.Challenge && welcome.challenge != 0L && state != LinkState.Connected) {
                    if (challenge != welcome.challenge) {
                        challenge = welcome.challenge
                        helloAt = 0
                    }
                } else if (welcome.result == Result.BadSignature) refused = true
            }
            Type.Pong -> if (n == Pong.SIZE) {
                pong.read(buffer, 0)
                heardAt = t
                // Only the answer to a ping this link sent, and only once.
                val at = pings.indexOf((pong.nonce shl 32) or pong.appMs)
                if (pong.nonce != 0L && at >= 0) pings[at] = 0
                val rtt = ((t and 0xffffffffL) - pong.appMs).toInt()
                if (pong.nonce != 0L && at >= 0 && rtt in 0..2000) {
                    rttMs = rtt
                    val offset = pong.panelMs - (t - rtt / 2)
                    val i = samples++ % rtts.size
                    rtts[i] = rtt
                    offsets[i] = offset
                    var best = 0
                    val have = minOf(samples, rtts.size)
                    for (k in 1 until have) if (rtts[k] < rtts[best]) best = k
                    bestRttMs = rtts[best]
                    clockOffset = offsets[best]
                    clockKnown = true
                }
            }
            Type.Ack -> if (n == Ack.SIZE) {
                ack.read(buffer, 0)
                heardAt = t
                val p = queue.firstOrNull()
                val done = if (p != null && p.counter == ack.counter) queue.removeFirst() else null
                if (ack.result == Result.BadSession) {
                    state = LinkState.Lost
                    session = 0
                    sessionKey = null
                }
                done?.let { onOutcome?.invoke(Outcome(it.command, ack.result, ack.note)) }
            }
        }
    }

    /** The last 8 bytes of `message` become the first 8 of the HMAC-SHA-256 of all before them, under `k`. */
    private fun sign(k: ByteArray, message: ByteArray) {
        val mac = HmacSha256.mac(k, message, message.size - 8)
        mac.copyInto(message, message.size - 8, 0, 8)
    }

    /** True when the first `n` bytes of `message` end with the first 8 bytes of the HMAC-SHA-256 of all before them, under `k`. */
    private fun signed(k: ByteArray, message: ByteArray, n: Int): Boolean {
        if (n < 9 || n > message.size) return false
        val want = HmacSha256.mac(k, message, n - 8)
        var differ = 0
        for (i in 0 until 8) differ = differ or (want[i].toInt() xor message[n - 8 + i].toInt())
        return differ == 0
    }

    /** The key of `session`: the HMAC, under the pairing secret, of "THS1" and the session's number, little-endian (PhoneSign.h, streamKey). */
    private fun streamKey(secret: ByteArray, session: Long): ByteArray {
        val text = byteArrayOf('T'.code.toByte(), 'H'.code.toByte(), 'S'.code.toByte(), '1'.code.toByte(),
            session.toByte(), (session shr 8).toByte(), (session shr 16).toByte(), (session shr 24).toByte())
        return HmacSha256.mac(secret, text, text.size)
    }

    /** A random number that is never 0, for a hello or a ping. */
    private fun number(): Long {
        while (true) {
            val v = kotlin.random.Random.nextInt().toLong() and 0xffffffffL
            if (v != 0L) return v
        }
    }

    companion object {
        const val HELLO_EVERY_MS = 400L
        const val PING_EVERY_MS = 250L
        const val RESEND_MS = 120L
        const val GIVE_UP_MS = 2500L
        const val SILENCE_MS = 2000L
        /** The age of the panel's last drawn frame, as the app's own link works it out: the panel's 32-bit clock goes round. */
        fun frameAgeMs(panelMs: Long, frameMs: Long, sinceArrivalMs: Long): Long {
            val d = (panelMs - frameMs) and 0xffffffffL
            return (if (d >= 0x80000000L) 0L else d) + maxOf(0L, sinceArrivalMs)
        }
    }
}

/** HMAC-SHA-256 (RFC 2104, FIPS 180-4): what javax.crypto's HmacSHA256 gives the app. */
object HmacSha256 {
    private val K = intArrayOf(
        0x428a2f98, 0x71374491, -0x4a3f0431, -0x164a245b, 0x3956c25b, 0x59f111f1, -0x6dc07d5c, -0x54e3a12b,
        -0x27f85568, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, -0x7f214e02, -0x6423f959, -0x3e640e8c,
        -0x1b64963f, -0x1041b87a, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        -0x67c1aeae, -0x57ce3993, -0x4ffcd838, -0x40a68039, -0x391ff40d, -0x2a586eb9, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, -0x7e3d36d2, -0x6d8dd37b,
        -0x5d40175f, -0x57e599b5, -0x3db47490, -0x3893ae5d, -0x2e6d17e7, -0x2966f9dc, -0xbf1ca7b, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, -0x7b3787ec, -0x7338fdf8, -0x6f410006, -0x5baf9315, -0x41065c09, -0x398e870e)

    fun sha256(data: ByteArray, length: Int = data.size): ByteArray {
        val h = intArrayOf(0x6a09e667, -0x4498517b, 0x3c6ef372, -0x5ab00ac6, 0x510e527f, -0x64fa9774, 0x1f83d9ab, 0x5be0cd19)
        val total = ((length + 9 + 63) / 64) * 64
        val m = ByteArray(total)
        data.copyInto(m, 0, 0, length)
        m[length] = 0x80.toByte()
        val bits = length.toLong() * 8
        for (i in 0 until 8) m[total - 1 - i] = (bits ushr (8 * i)).toByte()
        val w = IntArray(64)
        for (block in 0 until total step 64) {
            for (i in 0 until 16) w[i] = ((m[block + 4 * i].toInt() and 0xff) shl 24) or ((m[block + 4 * i + 1].toInt() and 0xff) shl 16) or
                ((m[block + 4 * i + 2].toInt() and 0xff) shl 8) or (m[block + 4 * i + 3].toInt() and 0xff)
            for (i in 16 until 64) {
                val s0 = w[i - 15].rotateRight(7) xor w[i - 15].rotateRight(18) xor (w[i - 15] ushr 3)
                val s1 = w[i - 2].rotateRight(17) xor w[i - 2].rotateRight(19) xor (w[i - 2] ushr 10)
                w[i] = w[i - 16] + s0 + w[i - 7] + s1
            }
            var a = h[0]; var b = h[1]; var c = h[2]; var d = h[3]; var e = h[4]; var f = h[5]; var g = h[6]; var hh = h[7]
            for (i in 0 until 64) {
                val t1 = hh + (e.rotateRight(6) xor e.rotateRight(11) xor e.rotateRight(25)) + ((e and f) xor (e.inv() and g)) + K[i] + w[i]
                val t2 = (a.rotateRight(2) xor a.rotateRight(13) xor a.rotateRight(22)) + ((a and b) xor (a and c) xor (b and c))
                hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2
            }
            h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh
        }
        val out = ByteArray(32)
        for (i in 0 until 8) for (j in 0 until 4) out[4 * i + j] = (h[i] ushr (24 - 8 * j)).toByte()
        return out
    }

    fun mac(key: ByteArray, message: ByteArray, length: Int): ByteArray {
        val k = ByteArray(64)
        (if (key.size > 64) sha256(key) else key).copyInto(k)
        val inner = ByteArray(64 + length)
        for (i in 0 until 64) inner[i] = (k[i].toInt() xor 0x36).toByte()
        message.copyInto(inner, 64, 0, length)
        val outer = ByteArray(64 + 32)
        for (i in 0 until 64) outer[i] = (k[i].toInt() xor 0x5c).toByte()
        sha256(inner).copyInto(outer, 64)
        return sha256(outer)
    }
}
