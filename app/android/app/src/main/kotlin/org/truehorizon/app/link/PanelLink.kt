package org.truehorizon.app.link

import android.net.Network
import android.os.SystemClock
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.SocketTimeoutException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.ArrayDeque
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/** The newest message of one type, as it arrived. The drawing thread reads it when `serial` moves. */
class Latest(size: Int) {
    val bytes = ByteArray(size)
    @Volatile var serial = 0
    /** When it arrived, on the phone's clock (ms since it started). 0 before the first. */
    @Volatile var at = 0L

    fun put(from: ByteArray, n: Int, now: Long) {
        synchronized(this) {
            System.arraycopy(from, 0, bytes, 0, n)
            at = now
            serial++
        }
    }

    /**
     * Forgets it: the link it came over has ended, and what it said is not to be shown as now.
     * `at` is 0 again, as before the first. `serial` moves, so whoever kept a copy reads the
     * emptied one in its place: all zeros, which every message reads as nothing valid.
     */
    fun clear() {
        synchronized(this) {
            bytes.fill(0)
            at = 0
            serial++
        }
    }

    /** Copies the newest into `to` (little-endian, at 0). */
    fun copy(to: ByteBuffer) {
        synchronized(this) { to.clear(); to.put(bytes); to.flip() }
    }
}

enum class LinkState {
    /** Not started. */
    Off,
    /** Saying hello: no panel has answered yet. */
    Searching,
    /** The panel has welcomed this phone and its stream is arriving. */
    Connected,
    /** It was answering and has gone quiet. The app keeps trying. */
    Lost,
}

/** What became of a command. `heard`: the panel itself answered; false when the app gave up waiting or had no panel to ask. */
class Outcome(val command: Int, val result: Int, val note: String, val heard: Boolean = true)

/**
 * The phone's end of the phone link (docs/systems/phone-link.md): one UDP socket to the panel.
 * It says hello until the panel answers, pings four times a second to keep the stream coming and
 * to match the two clocks, keeps the newest message of each type for the drawing thread, and
 * sends each signed command until the panel says what became of it.
 *
 * The link is alive only while the stream is. A panel answers every ping, session or not, so a
 * pong says nothing about whether it still streams to this phone: a panel that restarted answers
 * pings and sends nothing more. When no Flight message has come for [SILENCE_MS] the link is Lost,
 * what the messages said is forgotten, and the app says hello again.
 *
 * Nothing is shown or acted on that the panel did not sign. A welcome is taken when the pairing
 * secret signed it and it names the hello this phone last said; everything after it but the pieces
 * of a file and of the ground ends with a tag under the key of the session that welcome gave
 * ([streamKey]), and is dropped and counted ([badTags]) when the tag is not that. A device on the
 * network that forges the panel's address can then show the pilot nothing, answer no command and
 * give no session. The pieces are held to hashes the panel signs.
 *
 * `clock` and `log` are the phone's own unless a test gives others.
 */
class PanelLink(
    private val phoneName: String,
    private val clock: () -> Long = { SystemClock.elapsedRealtime() },
    private val log: (String, Throwable?) -> Unit = { words, e ->
        if (e != null) android.util.Log.w("TrueHorizon", words, e) else android.util.Log.i("TrueHorizon", words)
    },
) {
    val flight = Latest(Flight.SIZE)
    val nav = Latest(Nav.SIZE)
    val path = Latest(Path.SIZE)
    val glide = Latest(Glide.SIZE)
    val status = Latest(Status.SIZE)
    val alert = Latest(AlertDetail.SIZE)
    val procedure = Latest(Procedure.SIZE)
    /** What the panel writes on its flight display, ready to draw: the director's cards, the bar, the start-up. */
    val words = Latest(Words.SIZE)
    private var wordsSaid = false
    /** The messages the pages and the flight display show: forgotten together when the link they came over ends. */
    private val shown = arrayOf(flight, nav, path, glide, status, alert, procedure, words)
    /** What the panel's card holds that the phone may fetch, by [PackKind]. */
    val packs = Array(4) { Latest(Pack.SIZE) }
    /** The panel's terrain store, as it last described it (GroundStore). */
    val groundStore = Latest(GroundStore.SIZE)

    @Volatile var state = LinkState.Off; private set
    @Volatile var panelId = ""; private set
    @Volatile var firmware = ""; private set
    /** The hello was refused: this phone's secret is not the panel's (the panel forgot it). */
    @Volatile var refused = false; private set
    /**
     * The version of the link's messages the panel speaks, when it is not this app's. 0: the same,
     * or not heard yet. The two then cannot talk, and one of them needs its newer software.
     */
    @Volatile var panelVersion = 0; private set
    /** Called once, on the receiving thread, when `panelVersion` is first found to differ. */
    @Volatile var onOtherVersion: ((Int) -> Unit)? = null

    // ---- The two clocks ------------------------------------------------------------------------
    /** Panel clock minus phone clock, in ms, from the round trips with the least delay. */
    @Volatile var clockOffset = 0L; private set
    @Volatile var clockKnown = false; private set
    /** The last round trip, and the shortest of the last 32, in ms. */
    @Volatile var rttMs = 0; private set
    @Volatile var bestRttMs = 0; private set

    // ---- Quality, for the debug overlay and the settings page ----------------------------------
    // All of it is of the stream that is arriving now: while the link is not Connected each reads 0,
    // and never a figure left from before the break.
    @Volatile var flightsPerSecond = 0; private set
    @Volatile var lostInLastMinute = 0; private set
    /** The longest wait between two Flight messages in the last ten seconds, ms. */
    @Volatile var longestGapMs = 0; private set
    /**
     * When the stream was last heard: the newest Flight message, or the Welcome that began the
     * connection while none has come yet. Pongs and acks do not count: the panel sends those to
     * anyone, with or without a session.
     */
    @Volatile var heardAt = 0L; private set
    /**
     * Datagrams from the panel's address that were dropped, since the link was started, because the
     * panel did not sign them: made up by another device, changed on the way, or recorded in a
     * session that has ended. 0 on a network with nobody else on it. A panel that restarts while
     * the link is up adds a few, its last answers to the session it no longer has.
     */
    @Volatile var badTags = 0L; private set
    /**
     * Signed messages dropped, since the link was started, because one of their type with a later
     * panel clock had been taken already: a datagram that came late or twice, or one recorded
     * earlier in the session and sent again.
     */
    @Volatile var outOfTurn = 0L; private set
    /**
     * How old the panel's last drawn frame was when the newest Flight message left it, ms; -1 with
     * no message held. Only bank, pitch, turn rate and load are read anew for each message: the
     * rest is that frame's copy (see [frameAgeMs]).
     */
    @Volatile private var frameAgeSent = -1
    /** When the panel last began answering (ms since the phone started). 0 before the first time. */
    @Volatile var connectedAt = 0L; private set

    /** Called on the link's thread when a command is answered or given up on. */
    @Volatile var onOutcome: ((Outcome) -> Unit)? = null

    // ---- Packs fetched from the panel (data/PanelPacks.kt). All three are called on the receiving thread.
    /** A Pack message arrived: the datagram (read it before returning) and the time. */
    @Volatile var onPack: ((ByteBuffer, Long) -> Unit)? = null
    /** A piece of a pack arrived. */
    @Volatile var onChunk: ((ByteBuffer, Long) -> Unit)? = null
    /** A piece of a chunk of the terrain store arrived (link/GroundStream.kt), and the store's description. */
    @Volatile var onGround: ((ByteBuffer, Long) -> Unit)? = null
    @Volatile var onGroundStore: ((ByteBuffer, Long) -> Unit)? = null
    /** Called after every datagram, and ten times a second when none comes. */
    @Volatile var onPass: ((Long) -> Unit)? = null
    /** Called when the link is stopped, on the thread that stopped it. */
    @Volatile var onStop: (() -> Unit)? = null
    /** Flight messages since the link started, and the longest wait between two since `worstFlightGapMs` was last set to 0. For measuring what a fetch costs the stream. */
    @Volatile var flightCount = 0L; private set
    @Volatile var worstFlightGapMs = 0L

    private class Pending(val bytes: ByteArray, val command: Int, val counter: Long) {
        var firstSentAt = 0L
        var sentAt = 0L
    }

    private val lock = Object()
    private val queue = ArrayDeque<Pending>()
    private var socket: DatagramSocket? = null
    private var address: InetAddress? = null
    private var port = Wire.PORT
    private var key: SecretKeySpec? = null
    private var secret: ByteArray? = null
    // The key of the session that is on, which what the panel streams is signed under. Null with no session.
    @Volatile private var sessionKey: SecretKeySpec? = null
    private val random = java.security.SecureRandom()
    @Volatile private var running = false
    private var rx: Thread? = null
    private var tx: Thread? = null
    @Volatile private var session = 0L
    // Commands are numbered upward and never start again: the panel refuses a number it has seen in
    // this session, and it may give the same session back after a short break or a restart of the app.
    // So the count starts from the clock, well above anything an earlier run could have reached.
    private var counter = (System.currentTimeMillis() / 50) and 0x3fffffffL
    // The number in the hello last said: random, new for each, never 0. A welcome is taken only when
    // it carries this back, so one recorded in an earlier exchange gives no session.
    @Volatile private var helloNonce = 0L
    // The pings of the last two seconds, each as its random number (high half) and its time (low
    // half). A pong is taken once, for the ping it carries both of; 0: no ping there.
    private val pings = java.util.concurrent.atomic.AtomicLongArray(8)
    private var pingSlot = 0
    // Each Fetch carries a number higher than the one before, inside what is signed: the panel takes
    // none that is not higher than the last, so a request recorded off the air cannot be sent again.
    // Like the commands' count it starts from the clock, above anything an earlier run reached.
    private val fetchCounter = java.util.concurrent.atomic.AtomicLong((System.currentTimeMillis() / 20) and 0x3fffffffL)
    private val wantCounter = java.util.concurrent.atomic.AtomicLong((System.currentTimeMillis() / 20) and 0x3fffffffL)
    // The number the panel asked the next hello to carry (0: none yet), and when the last hello left.
    @Volatile private var challenge = 0L
    @Volatile private var helloAt = 0L
    private val rtts = IntArray(32)
    private val offsets = LongArray(32)
    private var samples = 0
    // Goes up each time the messages are forgotten. The receiving thread starts its own counts
    // again when it sees it has moved.
    private val forgotten = java.util.concurrent.atomic.AtomicInteger()

    fun now(): Long = clock()

    /**
     * How old the frame the newest Flight message copies is by now, ms: what it was when the
     * message left, and the time since that arrived. -1 with no message held. Past
     * [FRAME_LIMIT_MS] the panel's drawing loop has stalled: the attitude is still read anew, and
     * every other reading stands where that frame left it.
     */
    fun frameAgeMs(): Long {
        val sent = frameAgeSent
        val at = flight.at
        return if (sent < 0 || at == 0L) -1 else sent + (now() - at).coerceAtLeast(0)
    }

    /** How long ago the newest Flight message arrived, ms; -1 with none held. */
    fun flightAgeMs(): Long {
        val at = flight.at
        return if (at == 0L) -1 else (now() - at).coerceAtLeast(0)
    }

    /**
     * Forgets what the panel said: the link it came over has ended, or the panel began a new
     * session. Nothing from before is then shown as current, and the figures of the link's
     * quality read as none. The two clocks are matched again too: a panel that restarted counts
     * its milliseconds from nothing.
     */
    private fun forget() {
        for (l in shown) l.clear()
        frameAgeSent = -1
        flightsPerSecond = 0
        lostInLastMinute = 0
        longestGapMs = 0
        rttMs = 0
        bestRttMs = 0
        clockKnown = false
        forgotten.incrementAndGet()
    }

    /** The link was up and is not: forgets its session and its messages, and gives up on the commands waiting. The hellos start again. */
    private fun lose(why: String) {
        state = LinkState.Lost
        synchronized(lock) { session = 0; sessionKey = null }
        challenge = 0
        forget()
        fail(why)
    }

    /** The panel's clock now, as nearly as the phone knows it (the low 32 bits, as the panel counts). */
    fun panelNow(): Long = now() + clockOffset

    /** Starts talking to the panel at `to`. `network`: the Wi-Fi network the socket must use. */
    fun start(to: InetAddress, toPort: Int, secret: ByteArray, network: Network?) {
        stop()
        address = to
        port = toPort
        key = SecretKeySpec(secret, "HmacSHA256")
        this.secret = secret.copyOf()
        session = 0
        sessionKey = null
        helloNonce = 0
        for (i in 0 until pings.length()) pings.set(i, 0)
        badTags = 0
        outOfTurn = 0
        samples = 0
        clockKnown = false
        refused = false
        panelVersion = 0
        challenge = 0
        helloAt = 0
        running = true
        state = LinkState.Searching
        val s = DatagramSocket()
        s.soTimeout = 100
        try { network?.bindSocket(s) } catch (_: Exception) { }
        socket = s
        rx = Thread({ receive(s) }, "th-link-rx").apply { priority = Thread.MAX_PRIORITY; start() }
        tx = Thread({ transmit(s) }, "th-link-tx").apply { start() }
    }

    fun stop() {
        if (running) onStop?.invoke()
        running = false
        synchronized(lock) { queue.clear(); lock.notifyAll() }
        socket?.close()
        socket = null
        rx?.join(500)
        tx?.join(500)
        rx = null
        tx = null
        state = LinkState.Off
        forget()
    }

    /** Sends a command (a [Cmd]) to the panel. It goes at once and again until it is answered. */
    fun send(command: Int, a: Int = 0, b: Int = 0, x: Float = Float.NaN, y: Float = Float.NaN,
             latitude: Double = Double.NaN, longitude: Double = Double.NaN, text: String = "") {
        val k = key ?: return
        if (state != LinkState.Connected) {
            onOutcome?.invoke(Outcome(command, Result.Refused, "No panel connected", false))
            return
        }
        synchronized(lock) {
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
            queue.add(Pending(bytes, command, c.counter))
            lock.notifyAll()
        }
    }

    /**
     * Asks the panel for pieces of the pack it has open: the 128 from `first` that `want` names
     * (bit n of it is piece first + n). Signed, sent once and not answered: the pieces are the
     * answer, and whoever asked asks again for what does not come.
     */
    fun fetch(kind: Int, tag: Long, first: Long, want: ByteArray) {
        val k = key ?: return
        val s = socket ?: return
        if (state != LinkState.Connected) return
        val f = Fetch()
        f.session = session
        f.kind = kind
        f.tag = tag
        f.first = first
        f.counter = fetchCounter.incrementAndGet() and 0xffffffffL
        System.arraycopy(want, 0, f.want, 0, f.want.size)
        val bytes = ByteArray(Fetch.SIZE)
        f.write(ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN), 0)
        sign(k, bytes)
        try { s.send(DatagramPacket(bytes, bytes.size, address, port)) } catch (_: Exception) { }
    }

    /**
     * Asks the panel for chunks of its terrain store, most wanted first (`count` of `items`): this
     * list in place of the last. Signed, sent once and not answered: the pieces are the answer.
     * False when the link is not up to send it.
     */
    fun want(store: Long, items: Array<Wanted>, count: Int): Boolean {
        val k = key ?: return false
        val s = socket ?: return false
        if (state != LinkState.Connected) return false
        val w = Want()
        w.session = session
        w.store = store
        w.counter = wantCounter.incrementAndGet() and 0xffffffffL
        w.count = minOf(count, w.items.size)
        for (i in 0 until w.count) {
            val from = items[i]; val to = w.items[i]
            to.level = from.level; to.first = from.first; to.row = from.row; to.col = from.col
            System.arraycopy(from.mask, 0, to.mask, 0, 8)
        }
        val bytes = ByteArray(Want.SIZE)
        w.write(ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN), 0)
        sign(k, bytes)
        return try { s.send(DatagramPacket(bytes, bytes.size, address, port)); true } catch (_: Exception) { false }
    }

    /** The pairing secret's HMAC-SHA-256 of `message`, first 8 bytes: as the panel signs a chunk of its ground. Null before the link starts. */
    fun panelSignature(message: ByteArray): ByteArray? {
        val k = key ?: return null
        val mac = Mac.getInstance("HmacSHA256")
        mac.init(k)
        return mac.doFinal(message).copyOf(8)
    }

    /**
     * True when the first `n` bytes of `message` end with the panel's signature in the session that
     * is on: the HMAC of all before it under the session's key. Every Pack is signed so, and none
     * reaches [onPack] that is not; nothing is fetched on the word of one that fails this.
     */
    fun signedByPanel(message: ByteArray, n: Int): Boolean {
        val k = sessionKey ?: return false
        return signed(k, message, n)
    }

    internal fun sign(k: SecretKeySpec, message: ByteArray) {
        val mac = Mac.getInstance("HmacSHA256")
        mac.init(k)
        mac.update(message, 0, message.size - 8)
        System.arraycopy(mac.doFinal(), 0, message, message.size - 8, 8)
    }

    // ---- Sending: hello, pings, commands -------------------------------------------------------
    private fun transmit(s: DatagramSocket) {
        val hello = ByteArray(Hello.SIZE)
        val ping = ByteArray(Ping.SIZE)
        val pingBuffer = ByteBuffer.wrap(ping).order(ByteOrder.LITTLE_ENDIAN)
        val pingMessage = Ping()
        var pingAt = 0L
        while (running) {
            val t = now()
            try {
                if (state == LinkState.Connected && quiet(t, heardAt)) {
                    // The stream has stopped, whatever still answers the pings: the panel will want a
                    // hello before it streams again.
                    lose("The panel stopped answering")
                }
                if (state != LinkState.Connected && t - helloAt >= HELLO_EVERY_MS) {
                    helloAt = t
                    val h = Hello()
                    var number: Long
                    do number = random.nextInt().toLong() and 0xffffffffL while (number == 0L)
                    helloNonce = number
                    h.nonce = number
                    h.challenge = challenge
                    h.phoneName = phoneName
                    h.write(ByteBuffer.wrap(hello).order(ByteOrder.LITTLE_ENDIAN), 0)
                    key?.let { sign(it, hello) }
                    s.send(DatagramPacket(hello, hello.size, address, port))
                }
                if (state == LinkState.Connected && t - pingAt >= PING_EVERY_MS) {
                    pingAt = t
                    pingMessage.appMs = t and 0xffffffffL
                    // A number nobody can know beforehand, so a pong got ready earlier answers no ping.
                    var number: Long
                    do number = random.nextInt().toLong() and 0xffffffffL while (number == 0L)
                    pingMessage.nonce = number
                    pings.set(pingSlot++ % pings.length(), (number shl 32) or pingMessage.appMs)
                    pingMessage.write(pingBuffer, 0)
                    s.send(DatagramPacket(ping, ping.size, address, port))
                }
                var wait = PING_EVERY_MS / 2
                var gaveUp: Pending? = null
                synchronized(lock) {
                    val p = queue.peekFirst()
                    if (p != null && state == LinkState.Connected) {
                        if (p.firstSentAt != 0L && t - p.firstSentAt > GIVE_UP_MS) {
                            gaveUp = queue.removeFirst()
                            wait = 0
                        } else if (t - p.sentAt >= RESEND_MS) {
                            if (p.firstSentAt == 0L) p.firstSentAt = t
                            p.sentAt = t
                            s.send(DatagramPacket(p.bytes, p.bytes.size, address, port))
                            wait = RESEND_MS
                        } else wait = minOf(wait, RESEND_MS - (t - p.sentAt))
                    }
                    if (wait > 0 && running) lock.wait(wait)
                }
                // Told outside the lock: whoever hears it may send a command of its own.
                gaveUp?.let { onOutcome?.invoke(Outcome(it.command, Result.Refused, "No answer from the panel", false)) }
            } catch (_: Exception) {
                // The network went away under the socket: keep trying, calmly.
                try { Thread.sleep(200) } catch (_: InterruptedException) { }
            }
        }
    }

    private fun fail(why: String) {
        val dropped = synchronized(lock) { ArrayList(queue).also { queue.clear() } }
        for (p in dropped) onOutcome?.invoke(Outcome(p.command, Result.Refused, why, false))
    }

    // ---- Receiving -------------------------------------------------------------------------------
    // The receiving thread's own counts. No other thread touches them.
    private val welcome = Welcome()
    private val pong = Pong()
    private val ack = Ack()
    private var forgottenSeen = 0
    private var lastSequence = -1
    private var windowAt = 0L
    private var inWindow = 0
    private var lastFlightAt = 0L
    private var gapWindowAt = 0L
    private var gap = 0L
    private val lost = IntArray(60)  // Per second, for the last minute.
    private var lostSecond = 0L
    private var complained = false
    // The check of the stream's tags: the HMAC made ready with the session's key, which is set
    // again when the key is another, and the 32 bytes it writes. Nothing is made for a message.
    private val streamMac: Mac = Mac.getInstance("HmacSHA256")
    private var streamMacKey: SecretKeySpec? = null
    private val digest = ByteArray(32)
    // The panel's clock in the newest message taken of each type in this session (a Pack by its kind,
    // after the types). -1: none yet.
    private val newest = LongArray(40) { -1L }

    /** True when the first `n` bytes end with the tag of the session that is on. */
    private fun streamSigned(k: SecretKeySpec, bytes: ByteArray, n: Int): Boolean {
        if (n <= TAG_BYTES) return false
        if (k !== streamMacKey) {
            streamMac.init(k)
            streamMacKey = k
        }
        streamMac.update(bytes, 0, n - TAG_BYTES)
        streamMac.doFinal(digest, 0)
        var differ = 0
        for (i in 0 until TAG_BYTES) differ = differ or (digest[i].toInt() xor bytes[n - TAG_BYTES + i].toInt())
        return differ == 0
    }

    /**
     * True when a signed message of `slot` stamped `panelMs` is the newest of its slot so far, and
     * notes it. A signed message can still be sent again by someone who recorded it, in the session
     * it was signed in. Its stamp is in what was signed, so it cannot be made to look newer.
     */
    private fun inTurn(slot: Int, panelMs: Long, sameAgain: Boolean): Boolean {
        if (!later(panelMs, newest[slot], sameAgain)) {
            outOfTurn++
            return false
        }
        newest[slot] = panelMs
        return true
    }

    private fun receive(s: DatagramSocket) {
        val bytes = ByteArray(1500)
        val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val packet = DatagramPacket(bytes, bytes.size)
        complained = false
        while (running) {
            var heard = true
            try {
                packet.length = bytes.size
                s.receive(packet)
            } catch (_: SocketTimeoutException) {
                heard = false
            } catch (_: Exception) {
                if (!running) return
                try { Thread.sleep(100) } catch (_: InterruptedException) { }
                continue
            }
            // A datagram that cannot be read, or that something told of it chokes on, is dropped and
            // the next one is read: nothing that arrives over the air may end the app. Said once.
            try {
                if (!heard) {
                    onPass?.invoke(now())
                } else if (fromPanel(packet.address, packet.port, address, port)) {
                    // Only what comes from the panel's own address and port is read. (A device on the same
                    // network can still forge that, which is why what matters is signed.)
                    val t = now()
                    if (take(bytes, buffer, packet.length, t)) onPass?.invoke(t)
                }
            } catch (e: Exception) {
                if (!complained) {
                    complained = true
                    try { log("link: a datagram could not be read and was dropped", e) } catch (_: Exception) { }
                }
            }
        }
    }

    /** Reads one datagram from the panel. False when it is not a message this app reads. */
    private fun take(bytes: ByteArray, buffer: ByteBuffer, n: Int, t: Long): Boolean {
        val f = forgotten.get()
        if (f != forgottenSeen) {
            // The messages were forgotten: the counts begin again with the next stream.
            forgottenSeen = f
            lastSequence = -1
            windowAt = 0; inWindow = 0
            lastFlightAt = 0; gapWindowAt = 0; gap = 0
            lost.fill(0); lostSecond = 0
            samples = 0
            wordsSaid = false
            newest.fill(-1L)
        }
        val type = Wire.typeOf(buffer, n)
        if (type < 0) {
            // Not a message this app reads. From a panel of another version, that is worth saying. It
            // cannot be signed, since nothing past its header is read, so it is believed only while no
            // panel is: with the link up, the panel is signing in this app's version, and a datagram of
            // another is not the panel's.
            val other = otherVersion(buffer, n)
            if (other != 0 && panelVersion != other && state != LinkState.Connected) {
                panelVersion = other
                onOtherVersion?.invoke(other)
            }
            return false
        }
        // Everything the panel sends but a welcome and the pieces is signed in the session that is on,
        // header and count and all. One that is not is dropped here, before anything reads it: it is
        // shown nowhere, answers no command, and does not keep the link up. With no session there is
        // no key, and nothing to count it against. A pong with no tag at all is the panel saying it
        // has no session: dropped the same, and not counted as someone else's.
        if (type != Type.Welcome && type != Type.Chunk && type != Type.GroundPiece) {
            val k = sessionKey ?: return false
            if (!streamSigned(k, bytes, n)) {
                if (type != Type.Pong || !bare(bytes, n)) badTags++
                return false
            }
            // The panel's own, in this app's version: whatever spoke another one is gone, or was never the panel.
            if (panelVersion != 0) panelVersion = 0
        }
        // What the panel streams is kept only while the link is up: a message from before the welcome,
        // or after the link was called lost, belongs to no connection the app is showing.
        val up = state == LinkState.Connected
        // The panel's clock as the message was stamped: the first field of every message of the stream.
        val stamp = if (n >= 12) buffer.getInt(8).toLong() and 0xffffffffL else 0L
        when (type) {
            Type.Flight -> if (n == Flight.SIZE && up) {
                // One that arrives after a newer one, or twice, or that someone recorded and sent again,
                // is not shown in the newer one's place and does not keep the link up. A Flight message
                // is stamped as it leaves, so each is later than the last.
                if (!inTurn(type, stamp, false)) return true
                heardAt = t
                val sequence = buffer.getShort(4).toInt() and 0xffff
                frameAgeSent = frameAgeMs(buffer.getInt(8).toLong() and 0xffffffffL, buffer.getInt(12).toLong() and 0xffffffffL, 0).toInt()
                flight.put(bytes, n, t)
                val second = t / 1000
                if (second != lostSecond) {
                    // A new second: let go of the count from a minute ago.
                    var k = lostSecond + 1
                    while (k <= second && k - lostSecond <= 60) { lost[(k % 60).toInt()] = 0; k++ }
                    lostSecond = second
                    var sum = 0
                    for (v in lost) sum += v
                    lostInLastMinute = sum
                }
                if (lastSequence >= 0) {
                    val missed = ((sequence - lastSequence) and 0xffff) - 1
                    if (missed in 1..999) lost[(second % 60).toInt()] += missed
                }
                lastSequence = sequence
                inWindow++
                if (t - windowAt >= 1000) {
                    // The first of a stream opens the window and is no rate yet.
                    flightsPerSecond = if (windowAt == 0L) 0 else (inWindow * 1000L / (t - windowAt)).toInt()
                    inWindow = 0
                    windowAt = t
                }
                if (lastFlightAt != 0L && t - lastFlightAt > gap) gap = t - lastFlightAt
                if (lastFlightAt != 0L && t - lastFlightAt > worstFlightGapMs) worstFlightGapMs = t - lastFlightAt
                flightCount++
                lastFlightAt = t
                if (t - gapWindowAt >= 10000) {
                    longestGapMs = gap.toInt()
                    gap = 0
                    gapWindowAt = t
                } else if (gap > longestGapMs) longestGapMs = gap.toInt()
            }
            // The slower messages are stamped when the panel's frame filled them, and a frame's copy may
            // go twice: the same stamp again is taken, an older one is not.
            Type.Nav -> if (n == Nav.SIZE && up && inTurn(type, stamp, true)) nav.put(bytes, n, t)
            Type.Path -> if (n == Path.SIZE && up && inTurn(type, stamp, true)) path.put(bytes, n, t)
            Type.Glide -> if (n == Glide.SIZE && up && inTurn(type, stamp, true)) glide.put(bytes, n, t)
            Type.Status -> if (n == Status.SIZE && up && inTurn(type, stamp, true)) status.put(bytes, n, t)
            Type.AlertDetail -> if (n == AlertDetail.SIZE && up && inTurn(type, stamp, true)) alert.put(bytes, n, t)
            Type.Procedure -> if (n == Procedure.SIZE && up && inTurn(type, stamp, true)) procedure.put(bytes, n, t)
            Type.Words -> if (n == Words.SIZE && up && inTurn(type, stamp, true)) {
                words.put(bytes, n, t)
                if (!wordsSaid) {
                    // Once a session, for the log: the panel's words do arrive, and read as it wrote them.
                    wordsSaid = true
                    val w = Words().also { it.read(buffer, 0) }
                    log("link: the panel's words arrive. Bar ${w.barLeft}/${w.barRight}: \"${w.barLabel}\" \"${w.barTitle}\" \"${w.barWhere}\" \"${w.barLine}\" \"${w.barDetail}\"; heads: \"${w.speedHead[0].label} ${w.speedHead[0].value}\" \"${w.headingHead[0].label} ${w.headingHead[0].value}\" \"${w.altitudeHead[0].label} ${w.altitudeHead[0].value}\"; start-up: \"${w.bootHeadline}\"", null)
                }
            }
            Type.Pack -> if (n == Pack.SIZE) {
                val kind = bytes[12].toInt() and 0xff  // Pack.kind
                if (kind < packs.size && inTurn(32 + kind, stamp, true)) {
                    packs[kind].put(bytes, n, t)
                    onPack?.invoke(buffer, t)
                }
            }
            Type.Chunk -> if (n == Chunk.SIZE) onChunk?.invoke(buffer, t)
            Type.GroundPiece -> if (n == GroundPiece.SIZE) onGround?.invoke(buffer, t)
            Type.GroundStore -> if (n == GroundStore.SIZE && inTurn(type, stamp, true)) {
                groundStore.put(bytes, n, t)
                onGroundStore?.invoke(buffer, t)
            }
            Type.Welcome -> if (n == Welcome.SIZE) {
                welcome.read(buffer, 0)
                // The answer to the hello this phone last said, and to no other: an answer to an earlier
                // one, the panel's own or one somebody recorded, is let go by.
                val said = helloNonce
                if (said == 0L || welcome.nonce != said) return false
                // An answer to this hello in this app's version: whatever spoke another one is gone.
                if (panelVersion != 0) panelVersion = 0
                // A session and a challenge are taken only on the panel's signature, under the pairing
                // secret: a welcome is what gives the session, and so the key everything after it is
                // held to. A refusal cannot be signed (the panel that says it shares no secret with
                // this phone), so it is believed for what it is: a reason to show, and no session.
                val refusal = welcome.result == Result.BadSignature
                if (!refusal && !(key?.let { signed(it, bytes, n) } ?: false)) {
                    badTags++
                    return false
                }
                if (welcome.result == Result.Done && welcome.session != 0L) {
                    val began = welcome.session != session
                    if (began) {
                        // A new session: the count of commands starts again, and so does the stream. What
                        // the last session said is not this one's, even where the link never went quiet.
                        val k = streamKey(secret ?: return false, welcome.session)
                        synchronized(lock) { session = welcome.session; sessionKey = k }
                        forget()
                    }
                    panelId = welcome.panelId
                    firmware = welcome.firmware
                    refused = false
                    challenge = 0
                    if (began || state != LinkState.Connected) {
                        // The stream is given SILENCE_MS from here to begin. A welcome heard again while
                        // the link is up does not start that wait over: only the stream keeps it up.
                        heardAt = t
                        connectedAt = t
                    }
                    state = LinkState.Connected
                    synchronized(lock) { lock.notifyAll() }
                } else if (welcome.result == Result.Challenge && welcome.challenge != 0L && state != LinkState.Connected) {
                    // The panel wants the hello said again with its number in it, to know it is said now
                    // and is not an old one sent again by someone else. It goes at once.
                    if (challenge != welcome.challenge) {
                        challenge = welcome.challenge
                        helloAt = 0
                        synchronized(lock) { lock.notifyAll() }
                    }
                } else if (welcome.result == Result.BadSignature) refused = true
            }
            // A pong is for the round trip and the two clocks, and says nothing of the stream: the
            // panel answers anyone's ping. One that comes while the link is not up is no figure of it.
            Type.Pong -> if (n == Pong.SIZE && up) {
                pong.read(buffer, 0)
                // Only the answer to a ping this phone sent, and only once: the panel signs a pong for
                // whoever pings it, so the tag alone does not say the ping was this phone's.
                val sent = (pong.nonce shl 32) or pong.appMs
                var mine = false
                if (pong.nonce != 0L) for (i in 0 until pings.length()) if (pings.compareAndSet(i, sent, 0)) { mine = true; break }
                val rtt = ((t and 0xffffffffL) - pong.appMs).toInt()
                if (!mine) outOfTurn++
                else if (rtt in 0..2000) {
                    rttMs = rtt
                    // The panel's clock when the ping was half-way there and back.
                    val offset = pong.panelMs - (t - rtt / 2)
                    val i = samples++ % rtts.size
                    rtts[i] = rtt
                    offsets[i] = offset
                    var best = 0
                    val have = minOf(samples, rtts.size)
                    for (k in 1 until have) if (rtts[k] < rtts[best]) best = k
                    bestRttMs = rtts[best]
                    // The round trip with the least delay says most exactly what the panel's clock reads.
                    clockOffset = offsets[best]
                    clockKnown = true
                }
            }
            Type.Ack -> if (n == Ack.SIZE) {
                ack.read(buffer, 0)
                var done: Pending? = null
                synchronized(lock) {
                    val p = queue.peekFirst()
                    if (p != null && p.counter == ack.counter) {
                        done = queue.removeFirst()
                        lock.notifyAll()
                    }
                }
                done?.let { onOutcome?.invoke(Outcome(it.command, ack.result, ack.note)) }
                // The panel began a new session without this phone: say hello again. The commands still
                // waiting were signed for the old one and would only be refused the same way.
                if (ack.result == Result.BadSession && state == LinkState.Connected) lose("The panel began again")
            }
        }
        return true
    }

    companion object {
        const val HELLO_EVERY_MS = 400L
        const val PING_EVERY_MS = 250L
        const val RESEND_MS = 120L
        const val GIVE_UP_MS = 2500L

        /** True when a datagram's sender is the panel this link talks to. */
        fun fromPanel(sender: InetAddress?, senderPort: Int, panel: InetAddress?, panelPort: Int): Boolean =
            sender != null && panel != null && senderPort == panelPort && sender == panel

        /** A signature is the first 8 bytes of an HMAC-SHA-256. */
        const val TAG_BYTES = 8

        /**
         * The key what the panel sends in `session` is signed under: the HMAC-SHA-256, under the
         * pairing secret, of "THS1" and the session's number, little-endian (PhoneSign.h,
         * streamKey). A message signed in one session is then signed in no other.
         */
        fun streamKey(secret: ByteArray, session: Long): SecretKeySpec {
            val mac = Mac.getInstance("HmacSHA256")
            mac.init(SecretKeySpec(secret, "HmacSHA256"))
            val text = byteArrayOf('T'.code.toByte(), 'H'.code.toByte(), 'S'.code.toByte(), '1'.code.toByte(),
                session.toByte(), (session shr 8).toByte(), (session shr 16).toByte(), (session shr 24).toByte())
            return SecretKeySpec(mac.doFinal(text), "HmacSHA256")
        }

        /** True when the last 8 of the first `n` bytes of `message` are all 0: no signature at all. */
        fun bare(message: ByteArray, n: Int): Boolean {
            if (n < TAG_BYTES || n > message.size) return false
            var any = 0
            for (i in n - TAG_BYTES until n) any = any or message[i].toInt()
            return any == 0
        }

        /**
         * True when a message stamped `panelMs` on the panel's clock is later than the newest one
         * taken, `newest` (-1: none yet in this session). The clock is 32 bits and goes round every
         * 49 days: up to half the way round ahead is later. `sameAgain`: the same stamp is taken
         * too, for the messages a frame of the panel fills and the radio may send twice.
         */
        fun later(panelMs: Long, newest: Long, sameAgain: Boolean): Boolean {
            if (newest < 0) return true
            val ahead = (panelMs - newest).toInt()
            return ahead > 0 || (sameAgain && ahead == 0)
        }

        /** True when the first `n` bytes of `message` end with the first 8 bytes of the HMAC-SHA-256 of all before them, under `k`. */
        fun signed(k: SecretKeySpec, message: ByteArray, n: Int): Boolean {
            if (n < 9 || n > message.size) return false
            val mac = Mac.getInstance("HmacSHA256")
            mac.init(k)
            mac.update(message, 0, n - 8)
            val want = mac.doFinal()
            var differ = 0
            for (i in 0 until 8) differ = differ or (want[i].toInt() xor message[n - 8 + i].toInt())
            return differ == 0
        }
        /**
         * The version of a datagram that has the link's magic and is of another version than this
         * app's; 0 for anything else. The header is the same in every version.
         */
        fun otherVersion(b: ByteBuffer, length: Int): Int {
            if (length < Wire.HEADER || (b.getShort(0).toInt() and 0xffff) != Wire.MAGIC) return 0
            val v = b.get(2).toInt() and 0xff
            return if (v != Wire.VERSION) v else 0
        }

        /**
         * With no Flight message for this long (they come 50 a second) the app calls the panel lost.
         * The panel itself stops streaming three seconds after the last ping it heard.
         */
        const val SILENCE_MS = 2000L

        /** Past this age the frame a Flight message copies is stale: the panel draws many a second. */
        const val FRAME_LIMIT_MS = 1000L

        /**
         * True when the stream has stopped: nothing has been heard of it for longer than
         * [SILENCE_MS]. `heardAt` is when the newest Flight message came, or the Welcome that began
         * the connection (0: neither yet, and nothing to call quiet). Pongs are not in it.
         */
        fun quiet(now: Long, heardAt: Long): Boolean = heardAt != 0L && now - heardAt > SILENCE_MS

        /**
         * How old the panel's last drawn frame is: `panelMs - frameMs` as the Flight message carries
         * them (the panel's clock when it was sent, and when the frame it copies was drawn), and
         * the time since the message arrived. The panel's clock is 32 bits and goes round every 49
         * days: the difference is taken round with it. A frame stamped a moment after the message's
         * own time (another task wrote it) has no age, as the panel itself counts (PhoneLink.h, since).
         */
        fun frameAgeMs(panelMs: Long, frameMs: Long, sinceArrivalMs: Long): Long {
            val sent = (panelMs - frameMs).toInt()
            return (if (sent < 0) 0L else sent.toLong()) + sinceArrivalMs.coerceAtLeast(0)
        }
    }
}
