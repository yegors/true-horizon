package org.truehorizon.app.link

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.SocketTimeoutException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/**
 * Whether the link is alive, and whether what it holds is what the panel says now. The panel
 * answers every ping, session or not (firmware/panel/PhoneLink.h: "Anyone is told the time"), so
 * a panel that restarted still answers and streams nothing: only the stream says the link is up.
 * And whether what it holds is the panel's at all: a device that forges the panel's address shows
 * the app nothing, gives it no session and answers none of its commands.
 */
class LinkLivenessTest {
    // ---- The stream gone quiet -------------------------------------------------------------------
    @Test
    fun theLinkIsQuietWhenNoFlightHasComeForTheLimit() {
        // Nothing heard yet: nothing to call quiet.
        assertFalse(PanelLink.quiet(50_000, 0))
        assertFalse(PanelLink.quiet(1_000, 1_000))
        assertFalse(PanelLink.quiet(1_000 + PanelLink.SILENCE_MS, 1_000))
        assertTrue(PanelLink.quiet(1_001 + PanelLink.SILENCE_MS, 1_000))
    }

    // ---- Messages out of their turn ----------------------------------------------------------------
    @Test
    fun aMessageNoLaterThanTheLastOneTakenIsNotTaken() {
        // The first of a session, whatever the panel's clock reads.
        assertTrue(PanelLink.later(0, -1, false))
        assertTrue(PanelLink.later(4_000_000_000L, -1, false))
        assertTrue(PanelLink.later(1_020, 1_000, false))
        // Some were lost on the way: the next to come is still later.
        assertTrue(PanelLink.later(9_000, 1_000, false))
        // The same one twice, one that arrived after a newer one, and one recorded long before.
        assertFalse(PanelLink.later(1_000, 1_000, false))
        assertFalse(PanelLink.later(980, 1_000, false))
        assertFalse(PanelLink.later(5, 600_000, false))
        // A message the panel's frame filled may go twice with one stamp: taken again, never an older one.
        assertTrue(PanelLink.later(1_000, 1_000, true))
        assertFalse(PanelLink.later(999, 1_000, true))
    }

    @Test
    fun thePanelsClockGoesRoundAfter49Days() {
        assertTrue(PanelLink.later(5, 0xfffffff0L, false))
        assertFalse(PanelLink.later(0xfffffff0L, 5, false))
        // Half the way round ahead is the furthest that is later.
        assertTrue(PanelLink.later(1_000 + 0x7fffffffL, 1_000, false))
        assertFalse(PanelLink.later((1_000 + 0x80000000L) and 0xffffffffL, 1_000, false))
    }

    // ---- The panel's last drawn frame ------------------------------------------------------------
    @Test
    fun theFramesAgeIsWhatItWasWhenSentAndTheTimeSince() {
        assertEquals(100L, PanelLink.frameAgeMs(1_000, 900, 0))
        assertEquals(150L, PanelLink.frameAgeMs(1_000, 900, 50))
        assertEquals(0L, PanelLink.frameAgeMs(1_000, 1_000, 0))
        // Stamped by the drawing loop a moment after the radio read its clock: no age, as the panel counts.
        assertEquals(10L, PanelLink.frameAgeMs(1_000, 1_003, 10))
        // A stalled drawing loop: the messages keep coming and the frame they copy grows old.
        assertTrue(PanelLink.frameAgeMs(61_000, 60_000, 1) > PanelLink.FRAME_LIMIT_MS)
        assertFalse(PanelLink.frameAgeMs(60_040, 60_000, 20) > PanelLink.FRAME_LIMIT_MS)
    }

    @Test
    fun theFramesAgeGoesRoundWithThePanelsClock() {
        // The panel's clock is 32 bits: the frame was drawn 16 ms before it went round, the message sent 5 ms after.
        assertEquals(21L, PanelLink.frameAgeMs(5, 0xfffffff0L, 0))
        assertEquals(121L, PanelLink.frameAgeMs(5, 0xfffffff0L, 100))
        assertEquals(0L, PanelLink.frameAgeMs(0xfffffff0L, 5, 0))
        assertEquals(0x7fffffffL, PanelLink.frameAgeMs(0x7fffffffL, 0, 0))
    }

    // ---- A message forgotten ---------------------------------------------------------------------
    @Test
    fun aForgottenMessageIsEmptyAndWhoeverCopiedItIsTold() {
        val latest = Latest(4)
        latest.put(byteArrayOf(1, 2, 3, 4), 4, 777)
        val serial = latest.serial
        assertEquals(777L, latest.at)
        latest.clear()
        assertEquals(0L, latest.at)
        assertNotEquals(serial, latest.serial)
        val copy = ByteBuffer.allocate(8)
        latest.copy(copy)
        assertEquals(0, copy.getInt(0))
    }

    // ---- The link itself, against a panel that restarts ------------------------------------------
    /**
     * A panel on this machine, as far as the link needs one: it welcomes a hello with a session,
     * streams Flight messages 50 a second while it has one, and answers every ping, session or not.
     * It signs as the panel does: the welcome with the pairing secret and the hello's number in it,
     * the rest under the session's key; a pong with no session goes bare. [inject] sends whatever a
     * device forging the panel's address would, from the panel's own address and port.
     */
    private class FakePanel(private val secret: ByteArray) : AutoCloseable {
        private val socket = DatagramSocket(0, InetAddress.getLoopbackAddress()).apply { soTimeout = 5 }
        val port: Int get() = socket.localPort
        @Volatile var session = 0L
        @Volatile var welcoming = true
        @Volatile var nextSession = 0x1001L
        @Volatile var hellos = 0
        @Volatile var pongs = 0
        /** The number in the last hello heard: on the air for anyone to read. */
        @Volatile var helloNonce = 0L
        /** The last challenge a hello carried back. 0: none has carried one. */
        @Volatile var challengeHeard = 0L
        /** False: the stream stops, and the session stays. */
        @Volatile var streaming = true
        /** False: commands are heard and not answered. */
        @Volatile var acking = true
        @Volatile var commands = 0
        @Volatile var commandCounter = 0L
        @Volatile var command = 0
        /** The newest Flight message sent, as it went: what someone listening could record. */
        @Volatile var lastFlight: ByteArray? = null
        @Volatile private var phone: InetAddress? = null
        @Volatile private var phonePort = 0
        @Volatile private var running = true
        private val thread = Thread({ run() }, "fake-panel").apply { start() }

        private fun run() {
            val bytes = ByteArray(1500)
            val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            val packet = DatagramPacket(bytes, bytes.size)
            val out = ByteArray(1500)
            val outBuffer = ByteBuffer.wrap(out).order(ByteOrder.LITTLE_ENDIAN)
            var sequence = 0
            var flightAt = 0L
            while (running) {
                var heard = true
                try {
                    packet.length = bytes.size
                    socket.receive(packet)
                } catch (_: SocketTimeoutException) {
                    heard = false
                } catch (_: Exception) {
                    return
                }
                try {
                    if (heard) {
                        val n = packet.length
                        when (Wire.typeOf(buffer, n)) {
                            Type.Hello -> {
                                val hello = Hello().also { it.read(buffer, 0) }
                                helloNonce = hello.nonce
                                if (hello.challenge != 0L) challengeHeard = hello.challenge
                                phone = packet.address; phonePort = packet.port
                                hellos++
                                if (welcoming) {
                                    if (session == 0L) { session = nextSession; sequence = 0 }
                                    out.fill(0, 0, Welcome.SIZE)
                                    welcome(session, hello.nonce).write(outBuffer, 0)
                                    sign(SecretKeySpec(secret, "HmacSHA256"), out, Welcome.SIZE)
                                    socket.send(DatagramPacket(out, Welcome.SIZE, packet.address, packet.port))
                                }
                            }
                            Type.Ping -> {
                                val ping = Ping().also { it.read(buffer, 0) }
                                val p = Pong()
                                p.appMs = ping.appMs
                                p.panelMs = ms() and 0xffffffffL
                                p.nonce = ping.nonce
                                out.fill(0, 0, Pong.SIZE)
                                p.write(outBuffer, 0)
                                // Anyone is told the time; only the phone of a session is told it signed.
                                if (session != 0L) sign(PanelLink.streamKey(secret, session), out, Pong.SIZE)
                                socket.send(DatagramPacket(out, Pong.SIZE, packet.address, packet.port))
                                pongs++
                            }
                            Type.Command -> {
                                val c = Command().also { it.read(buffer, 0) }
                                commandCounter = c.counter
                                command = c.command
                                commands++
                                if (acking && session != 0L) {
                                    out.fill(0, 0, Ack.SIZE)
                                    ack(c.counter, c.command, Result.Done).write(outBuffer, 0)
                                    sign(PanelLink.streamKey(secret, session), out, Ack.SIZE)
                                    socket.send(DatagramPacket(out, Ack.SIZE, packet.address, packet.port))
                                }
                            }
                        }
                    }
                    val now = ms()
                    if (session != 0L && streaming && phone != null && now - flightAt >= 20) {
                        flightAt = now
                        val f = Flight()
                        f.sequence = sequence++ and 0xffff
                        f.panelMs = now and 0xffffffffL
                        f.frameMs = now and 0xffffffffL
                        out.fill(0, 0, Flight.SIZE)
                        f.write(outBuffer, 0)
                        sign(PanelLink.streamKey(secret, session), out, Flight.SIZE)
                        lastFlight = out.copyOf(Flight.SIZE)
                        socket.send(DatagramPacket(out, Flight.SIZE, phone, phonePort))
                    }
                } catch (_: Exception) {
                    if (!running) return
                }
            }
        }

        fun ms() = System.nanoTime() / 1_000_000

        fun welcome(session: Long, nonce: Long) = Welcome().also {
            it.session = session
            it.result = Result.Done
            it.panelId = "TEST"
            it.panelMs = ms() and 0xffffffffL
            it.nonce = nonce
        }

        fun ack(counter: Long, command: Int, result: Int) = Ack().also {
            it.counter = counter
            it.command = command
            it.result = result
        }

        /** Sends `n` bytes to the phone from the panel's own address and port, as a forger of them would. */
        fun inject(bytes: ByteArray, n: Int = bytes.size) {
            socket.send(DatagramPacket(bytes, n, phone ?: return, phonePort))
        }

        /** The panel loses its power and comes back: no session, no stream, and every ping still answered. */
        fun restart(welcomeAgain: Boolean) {
            welcoming = welcomeAgain
            nextSession++
            session = 0
        }

        override fun close() {
            running = false
            socket.close()
            thread.join(1000)
        }
    }

    companion object {
        /** The pairing secret of these checks, and one a stranger might try. */
        val SECRET = ByteArray(16) { it.toByte() }
        val STRANGERS = ByteArray(16) { (it + 100).toByte() }

        /** The last 8 of the first `n` bytes become the first 8 of the HMAC-SHA-256 of all before them, under `key`. */
        fun sign(key: SecretKeySpec, message: ByteArray, n: Int) {
            val mac = Mac.getInstance("HmacSHA256")
            mac.init(key)
            mac.update(message, 0, n - 8)
            System.arraycopy(mac.doFinal(), 0, message, n - 8, 8)
        }

        /** One message as bytes, written into zeroes, its tag left empty. */
        fun bytesOf(size: Int, write: (ByteBuffer) -> Unit): ByteArray =
            ByteArray(size).also { write(ByteBuffer.wrap(it).order(ByteOrder.LITTLE_ENDIAN)) }
    }

    private fun newLink() = PanelLink("LinkLivenessTest", clock = { System.nanoTime() / 1_000_000 + 1_000_000 }, log = { _, _ -> })

    private fun flightHeld(link: PanelLink): Flight {
        val copy = ByteBuffer.allocate(Flight.SIZE).order(ByteOrder.LITTLE_ENDIAN)
        link.flight.copy(copy)
        return Flight().also { it.read(copy, 0) }
    }

    private fun waitFor(what: String, limitMs: Long = 10_000, test: () -> Boolean) {
        val until = System.nanoTime() + limitMs * 1_000_000
        while (!test()) {
            assertTrue("Waited $limitMs ms for: $what", System.nanoTime() < until)
            Thread.sleep(10)
        }
    }

    @Test
    fun aPanelThatRestartsAndStillAnswersPingsIsLostAndGreetedAgain() {
        // The phone's clock, well away from 0, which stands for "never".
        val link = newLink()
        FakePanel(SECRET).use { panel ->
            try {
                link.start(InetAddress.getLoopbackAddress(), panel.port, SECRET, null)
                waitFor("the first connection and its stream") { link.state == LinkState.Connected && link.flight.at != 0L }
                waitFor("a round trip") { link.clockKnown }
                assertTrue(link.frameAgeMs() in 0..PanelLink.FRAME_LIMIT_MS)
                val hellosBefore = panel.hellos

                // The panel restarts and will not welcome anyone yet. It answers every ping all the while.
                panel.restart(welcomeAgain = false)
                val pongsAtRestart = panel.pongs
                waitFor("the link to be called lost") { link.state == LinkState.Lost }
                assertTrue("The panel went on answering pings", panel.pongs > pongsAtRestart)
                // What the last session said is forgotten, and the link's figures read as none.
                assertEquals(0L, link.flight.at)
                assertEquals(-1L, link.frameAgeMs())
                assertEquals(-1L, link.flightAgeMs())
                assertEquals(0, link.flightsPerSecond)
                assertEquals(0, link.rttMs)
                assertFalse(link.clockKnown)
                waitFor("the app to say hello again") { panel.hellos > hellosBefore }

                // Now it welcomes, with a new session: the stream is back.
                panel.welcoming = true
                waitFor("the second connection and its stream") { link.state == LinkState.Connected && link.flight.at != 0L }
                assertNotEquals(0L, panel.session)
                // And it stays: the stream keeps the link up.
                Thread.sleep(PanelLink.SILENCE_MS + 500)
                assertEquals(LinkState.Connected, link.state)
                // Every datagram of it was the panel's own. (The restart may have left a few of the old
                // session's on the way, which are counted and are not a forger's.)
                assertTrue("Bad tags from a panel that signs: ${link.badTags}", link.badTags <= 8)
            } finally {
                link.stop()
            }
        }
        assertEquals(LinkState.Off, link.state)
        assertEquals(0L, link.flight.at)
    }

    // ---- What the panel did not sign ---------------------------------------------------------------
    /**
     * A Flight message from the panel's address that the panel did not sign: made up with another
     * key, with no tag at all, or signed in another session. None is shown, each is counted, and
     * none keeps the link up. The panel's own, recorded and sent again, is not taken a second time.
     */
    @Test
    fun aForgedFlightMessageIsDroppedAndDoesNotKeepTheLinkUp() {
        val link = newLink()
        FakePanel(SECRET).use { panel ->
            try {
                link.start(InetAddress.getLoopbackAddress(), panel.port, SECRET, null)
                waitFor("the connection and its stream") { link.state == LinkState.Connected && link.flight.at != 0L }
                assertEquals(0L, link.badTags)
                // The panel's stream stops, so that nothing of its own comes between the forgeries.
                panel.streaming = false
                Thread.sleep(100)
                val recorded = panel.lastFlight!!
                val serial = link.flight.serial
                val outOfTurn = link.outOfTurn
                fun forged(): ByteArray = bytesOf(Flight.SIZE) { b ->
                    Flight().also {
                        it.sequence = 40_000
                        it.panelMs = (panel.ms() + 60_000) and 0xffffffffL  // Later than anything the panel sent.
                        it.frameMs = it.panelMs
                        it.valid = Valid.Attitude
                        it.bank = 77f
                    }.write(b, 0)
                }
                // Signed by someone without the pairing secret.
                panel.inject(forged().also { sign(PanelLink.streamKey(STRANGERS, panel.session), it, it.size) })
                // Not signed at all.
                panel.inject(forged())
                // Signed with the pairing secret itself, which is not the stream's key.
                panel.inject(forged().also { sign(SecretKeySpec(SECRET, "HmacSHA256"), it, it.size) })
                // Signed by the panel in another session.
                panel.inject(forged().also { sign(PanelLink.streamKey(SECRET, panel.session + 1), it, it.size) })
                // The panel's own, with one byte of it changed on the way.
                panel.inject(recorded.copyOf().also { it[36] = (it[36].toInt() xor 0x40).toByte() })
                waitFor("the five to be counted") { link.badTags >= 5 }
                assertEquals(5L, link.badTags)
                assertEquals("Nothing forged was kept", serial, link.flight.serial)
                assertEquals(0f, flightHeld(link).bank, 0f)
                // The panel's own, recorded and sent again as it was: signed, and no later than the one taken.
                panel.inject(recorded)
                waitFor("the one sent again to be counted") { link.outOfTurn > outOfTurn }
                assertEquals(serial, link.flight.serial)
                assertEquals(5L, link.badTags)
                assertEquals(LinkState.Connected, link.state)
                // Forgeries 20 a second, and the panel's answers to pings: neither is the stream, and the link is lost.
                // (The panel welcomes no hello from here, so that the link, once lost, stays lost to be seen.)
                panel.welcoming = false
                val until = System.nanoTime() + 6_000_000_000L
                while (link.state == LinkState.Connected && System.nanoTime() < until) {
                    panel.inject(forged().also { sign(PanelLink.streamKey(STRANGERS, panel.session), it, it.size) })
                    Thread.sleep(50)
                }
                assertEquals(LinkState.Lost, link.state)
                waitFor("what the link held to be forgotten") { link.flight.at == 0L }
            } finally {
                link.stop()
            }
        }
    }

    /**
     * A welcome is what gives the app its session. One the panel did not sign gives none, though it
     * names the hello on the air; and the panel's own, signed, from another hello gives none either.
     */
    @Test
    fun aForgedWelcomeGivesNoSession() {
        val link = newLink()
        FakePanel(SECRET).use { panel ->
            try {
                panel.welcoming = false  // The panel itself says nothing yet.
                link.start(InetAddress.getLoopbackAddress(), panel.port, SECRET, null)
                waitFor("a hello on the air") { panel.hellos > 0 }
                val pairing = SecretKeySpec(SECRET, "HmacSHA256")
                val until = System.nanoTime() + 1_500_000_000L
                var sent = 0
                while (System.nanoTime() < until) {
                    val nonce = panel.helloNonce
                    // Made up for the hello just heard, and signed with a key that is not the pairing's.
                    panel.inject(bytesOf(Welcome.SIZE) { panel.welcome(0x7777, nonce).write(it, 0) }
                        .also { sign(SecretKeySpec(STRANGERS, "HmacSHA256"), it, it.size) })
                    // The same with no signature.
                    panel.inject(bytesOf(Welcome.SIZE) { panel.welcome(0x7777, nonce).write(it, 0) })
                    // The panel's own welcome, signed, recorded from a hello said another time.
                    panel.inject(bytesOf(Welcome.SIZE) { panel.welcome(0x7777, (nonce + 1) and 0xffffffffL).write(it, 0) }
                        .also { sign(pairing, it, it.size) })
                    // A challenge that is not the panel's: taken, the next hello would carry its number.
                    panel.inject(bytesOf(Welcome.SIZE) { b ->
                        panel.welcome(0, nonce).also { it.result = Result.Challenge; it.challenge = 0xBADL }.write(b, 0)
                    }.also { sign(SecretKeySpec(STRANGERS, "HmacSHA256"), it, it.size) })
                    sent++
                    assertEquals(LinkState.Searching, link.state)
                    Thread.sleep(40)
                }
                assertEquals(LinkState.Searching, link.state)
                assertEquals(0L, link.flight.at)
                // Those that named the hello and were not signed by the panel are counted; a hello may have
                // gone between reading its number and sending, so not every round's are.
                assertTrue("Forged welcomes counted: ${link.badTags} in $sent rounds", link.badTags >= 3)
                assertEquals("No hello carried the forged challenge", 0L, panel.challengeHeard)
                // And then the panel answers: its session, and no other.
                panel.welcoming = true
                waitFor("the panel's own welcome and its stream") { link.state == LinkState.Connected && link.flight.at != 0L }
                assertEquals(0x1001L, panel.session)
                // The stream is checked under the key of the panel's session: it arrives, so that is the session held.
                waitFor("a round trip") { link.clockKnown }
            } finally {
                link.stop()
            }
        }
    }

    /**
     * An answer the panel did not sign completes no command: the command goes on being sent until
     * the panel's own answer comes, and that is the one the pilot is told.
     */
    @Test
    fun aForgedAckDoesNotCompleteACommand() {
        val link = newLink()
        val outcomes = java.util.concurrent.CopyOnWriteArrayList<Outcome>()
        link.onOutcome = { outcomes.add(it) }
        FakePanel(SECRET).use { panel ->
            try {
                link.start(InetAddress.getLoopbackAddress(), panel.port, SECRET, null)
                waitFor("the connection and its stream") { link.state == LinkState.Connected && link.flight.at != 0L }
                panel.acking = false  // The panel hears the command and its answer is late.
                link.send(Cmd.SetBaro, a = 3002)
                waitFor("the command to reach the panel") { panel.commands > 0 }
                val counter = panel.commandCounter
                val before = link.badTags
                fun answer(result: Int) = bytesOf(Ack.SIZE) { panel.ack(counter, Cmd.SetBaro, result).write(it, 0) }
                // "Refused", from someone without the secret; "Done" with no signature; and one signed in another session.
                panel.inject(answer(Result.Refused).also { sign(PanelLink.streamKey(STRANGERS, panel.session), it, it.size) })
                panel.inject(answer(Result.Done))
                panel.inject(answer(Result.Refused).also { sign(PanelLink.streamKey(SECRET, panel.session + 1), it, it.size) })
                waitFor("the three to be counted") { link.badTags >= before + 3 }
                Thread.sleep(300)
                assertTrue("A forged answer completed the command: ${outcomes.map { it.result }}", outcomes.isEmpty())
                // The command is still being sent: the panel has heard it again since.
                val heard = panel.commands
                waitFor("the command sent again") { panel.commands > heard }
                // The panel's own answer completes it.
                panel.acking = true
                waitFor("the panel's answer") { outcomes.isNotEmpty() }
                assertEquals(1, outcomes.size)
                assertEquals(Result.Done, outcomes[0].result)
                assertEquals(Cmd.SetBaro, outcomes[0].command)
                assertTrue(outcomes[0].heard)
            } finally {
                link.stop()
            }
        }
    }
}
