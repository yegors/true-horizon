package org.truehorizon.app.link

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import javax.crypto.spec.SecretKeySpec

/**
 * The app's readers against the example packets the panel's code wrote (tests/data/phone, written
 * by tests/PhoneLinkChecks.cpp --write). Each `<name>.bin` is one message as the panel sends or
 * reads it, and `<name>.txt` is every field of it as text. The generated reader (Wire.kt) must
 * give the same text, byte for byte, and the app's signing must give the signatures the panel's
 * gave under the same key.
 */
class WireTest {
    /** The test runs in the app module's folder (app/android/app). */
    private val folder = File("../../../tests/data/phone")

    private class Example(val type: Int, val size: Int, val dump: (ByteBuffer) -> String)

    private fun text(fill: (StringBuilder) -> Unit): String = StringBuilder().also(fill).toString()

    private val examples = mapOf(
        "flight" to Example(Flight.TYPE, Flight.SIZE) { b -> Flight().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "nav" to Example(Nav.TYPE, Nav.SIZE) { b -> Nav().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "path" to Example(Path.TYPE, Path.SIZE) { b -> Path().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "glide" to Example(Glide.TYPE, Glide.SIZE) { b -> Glide().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "status" to Example(Status.TYPE, Status.SIZE) { b -> Status().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "alert" to Example(AlertDetail.TYPE, AlertDetail.SIZE) { b -> AlertDetail().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "procedure" to Example(Procedure.TYPE, Procedure.SIZE) { b -> Procedure().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "words" to Example(Words.TYPE, Words.SIZE) { b -> Words().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "ack" to Example(Ack.TYPE, Ack.SIZE) { b -> Ack().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "pong" to Example(Pong.TYPE, Pong.SIZE) { b -> Pong().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "welcome" to Example(Welcome.TYPE, Welcome.SIZE) { b -> Welcome().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "hello" to Example(Hello.TYPE, Hello.SIZE) { b -> Hello().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "ping" to Example(Ping.TYPE, Ping.SIZE) { b -> Ping().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "command" to Example(Command.TYPE, Command.SIZE) { b -> Command().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "pack" to Example(Pack.TYPE, Pack.SIZE) { b -> Pack().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "chunk" to Example(Chunk.TYPE, Chunk.SIZE) { b -> Chunk().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "fetch" to Example(Fetch.TYPE, Fetch.SIZE) { b -> Fetch().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "ground" to Example(GroundPiece.TYPE, GroundPiece.SIZE) { b -> GroundPiece().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "store" to Example(GroundStore.TYPE, GroundStore.SIZE) { b -> GroundStore().let { m -> m.read(b, 0); text { m.dump(it) } } },
        "want" to Example(Want.TYPE, Want.SIZE) { b -> Want().let { m -> m.read(b, 0); text { m.dump(it) } } },
    )

    private fun packet(name: String): ByteArray = File(folder, "$name.bin").readBytes()

    private fun little(bytes: ByteArray): ByteBuffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)

    @Test
    fun everyExampleReadsBackAsItsText() {
        val found = folder.listFiles { f -> f.name.endsWith(".bin") }?.map { it.name.removeSuffix(".bin") }?.sorted()
        assertTrue("No example packets in ${folder.absolutePath}", !found.isNullOrEmpty())
        // A message added to tools/phonelink.py gets an example, and a reader checked here.
        assertEquals("The examples in tests/data/phone and the ones this check reads", examples.keys.sorted(), found)
        for ((name, example) in examples) {
            val bytes = packet(name)
            assertEquals("$name.bin: its length", example.size, bytes.size)
            // The header: the magic, the version and the length are checked by the call the app itself makes.
            assertEquals("$name.bin: its type", example.type, Wire.typeOf(little(bytes), bytes.size))
            val want = File(folder, "$name.txt").readBytes()
            val have = example.dump(little(bytes)).toByteArray(Charsets.UTF_8)
            if (!want.contentEquals(have)) {
                // As text first, so a failure shows the field that differs; then the bytes themselves.
                assertEquals("$name.bin read by Wire.kt, against $name.txt", String(want, Charsets.UTF_8), String(have, Charsets.UTF_8))
                assertArrayEquals("$name.bin read by Wire.kt, against $name.txt", want, have)
            }
        }
    }

    /**
     * What the app sends: read from the example and written again, it is the same bytes. The
     * writer leaves the gaps between fields alone, so it writes into zeroes, as PanelLink does.
     */
    @Test
    fun whatTheAppWritesIsWhatThePanelReads() {
        fun again(name: String, write: (ByteBuffer, ByteBuffer) -> Unit) {
            val bytes = packet(name)
            val out = ByteArray(bytes.size)
            write(little(bytes), little(out))
            assertArrayEquals("$name: written again", bytes, out)
        }
        again("hello") { from, to -> Hello().apply { read(from, 0) }.write(to, 0) }
        again("ping") { from, to -> Ping().apply { read(from, 0) }.write(to, 0) }
        again("command") { from, to -> Command().apply { read(from, 0) }.write(to, 0) }
        again("fetch") { from, to -> Fetch().apply { read(from, 0) }.write(to, 0) }
        again("want") { from, to -> Want().apply { read(from, 0) }.write(to, 0) }
    }

    /** A datagram of the link in another version is known for one, and nothing else is. */
    @Test
    fun aPanelOfAnotherVersionIsKnownForOne() {
        val welcome = packet("welcome")
        assertEquals(0, PanelLink.otherVersion(little(welcome), welcome.size))
        val newer = welcome.copyOf().also { it[2] = (Wire.VERSION + 1).toByte() }
        assertEquals(-1, Wire.typeOf(little(newer), newer.size))
        assertEquals(Wire.VERSION + 1, PanelLink.otherVersion(little(newer), newer.size))
        val noise = welcome.copyOf().also { it[0] = 0; it[2] = 9 }
        assertEquals(0, PanelLink.otherVersion(little(noise), noise.size))
        assertEquals(0, PanelLink.otherVersion(little(newer), 4))
    }

    /**
     * The hello, the command, the fetch and the want were signed by the panel's code (PhoneSign.h) under the key
     * 00 01 02 ... 0f. The app's own signing (PanelLink.sign) must give the
     * same 8 bytes: the HMAC-SHA-256 of every byte before the signature, cut to its first 8.
     */
    @Test
    fun theAppSignsAsThePanelDoes() {
        val link = PanelLink("WireTest")
        val known = SecretKeySpec(ByteArray(16) { it.toByte() }, "HmacSHA256")
        val other = SecretKeySpec(ByteArray(16) { (it + 1).toByte() }, "HmacSHA256")
        for (name in listOf("hello", "command", "fetch", "want")) {
            val signed = packet(name)
            val mine = signed.copyOf()
            mine.fill(0, mine.size - 8, mine.size)
            link.sign(known, mine)
            assertArrayEquals("$name: the app's signature under 00..0f", signed, mine)
            link.sign(other, mine)
            assertFalse("$name: another key signs differently", signed.contentEquals(mine))
            // And any byte of the message changed changes the signature.
            val changed = signed.copyOf()
            changed[8] = (changed[8].toInt() xor 1).toByte()
            link.sign(known, changed)
            assertFalse("$name: a changed message signs differently",
                signed.copyOfRange(signed.size - 8, signed.size).contentEquals(changed.copyOfRange(changed.size - 8, changed.size)))
        }
    }

    private fun hex(bytes: ByteArray) = bytes.joinToString("") { "%02x".format(it.toInt() and 0xff) }

    /**
     * What the panel sends is signed under a key of the session's own. The vector the panel's code
     * is held to in tests/PhoneLinkChecks.cpp (streamSigning): under the pairing secret
     * 00 01 02 ... 0f, the key of session 0xCAFEF00D, and under that key the tag of the twelve
     * bytes "TRUE HORIZON". The app must make the same key and the same tag.
     */
    @Test
    fun theStreamsKeyAndTagAreThePanels() {
        val secret = ByteArray(16) { it.toByte() }
        val key = PanelLink.streamKey(secret, 0xCAFEF00DL)
        assertEquals("5458988d4a75389254fc76f13bf7e53b64292df46eb66cf204ad35ca46872f11", hex(key.encoded))
        val vector = "TRUE HORIZON".toByteArray(Charsets.US_ASCII).copyOf(12 + 8)
        assertFalse(PanelLink.signed(key, vector, vector.size))
        assertTrue(PanelLink.bare(vector, vector.size))
        PanelLink("WireTest").sign(key, vector)
        assertEquals("1f6e3d34ccd2caef", hex(vector.copyOfRange(12, 20)))
        assertTrue(PanelLink.signed(key, vector, vector.size))
        assertFalse(PanelLink.bare(vector, vector.size))
        // Another session's key, and another pairing's, are other keys.
        assertFalse(PanelLink.signed(PanelLink.streamKey(secret, 0xCAFEF00EL), vector, vector.size))
        assertFalse(PanelLink.signed(PanelLink.streamKey(ByteArray(16) { (it + 1).toByte() }, 0xCAFEF00DL), vector, vector.size))
        // The pairing secret itself is not the stream's key.
        assertFalse(PanelLink.signed(SecretKeySpec(secret, "HmacSHA256"), vector, vector.size))
    }

    /**
     * Every example of what the panel sends, but the pieces, was signed by the panel's code under
     * that key. The app's check takes each, and takes none of them in another session, under
     * another pairing, with any one byte changed, or with its tag gone.
     */
    @Test
    fun everyMessageThePanelSendsIsTakenOnlyWhenThePanelSignedIt() {
        val secret = ByteArray(16) { it.toByte() }
        val key = PanelLink.streamKey(secret, 0xCAFEF00DL)
        val otherSession = PanelLink.streamKey(secret, 0xCAFEF00CL)
        val otherPairing = PanelLink.streamKey(ByteArray(16) { (it + 1).toByte() }, 0xCAFEF00DL)
        for (name in listOf("flight", "nav", "path", "glide", "status", "alert", "procedure", "words", "pack", "store", "ack", "pong")) {
            val message = packet(name)
            assertTrue("$name: signed by the panel", PanelLink.signed(key, message, message.size))
            assertFalse("$name: in another session", PanelLink.signed(otherSession, message, message.size))
            assertFalse("$name: under another pairing", PanelLink.signed(otherPairing, message, message.size))
            // Any byte of it changed: the header's type and count, the panel's clock, a reading, the tag.
            for (at in message.indices) {
                val changed = message.copyOf()
                changed[at] = (changed[at].toInt() xor 0x04).toByte()
                assertFalse("$name: byte $at changed", PanelLink.signed(key, changed, changed.size))
            }
            val untagged = message.copyOf().also { it.fill(0, it.size - 8, it.size) }
            assertFalse("$name: with no tag", PanelLink.signed(key, untagged, untagged.size))
        }
        // The pieces of a file and of the ground carry no tag of the stream: a file is held to the hash
        // in its signed Pack, and a chunk of ground to its own signature (below).
        assertFalse(PanelLink.signed(key, packet("chunk"), Chunk.SIZE))
    }

    /**
     * A welcome is what gives the session, so it is signed with the pairing secret itself, and it
     * carries the number of the hello it answers. The example answers the example hello.
     */
    @Test
    fun aWelcomeIsSignedWithThePairingSecretAndNamesItsHello() {
        val pairing = SecretKeySpec(ByteArray(16) { it.toByte() }, "HmacSHA256")
        val bytes = packet("welcome")
        val welcome = Welcome().apply { read(little(bytes), 0) }
        val hello = Hello().apply { read(little(packet("hello")), 0) }
        assertEquals(Result.Done, welcome.result)
        assertEquals(0xCAFEF00DL, welcome.session)
        assertEquals(hello.nonce, welcome.nonce)
        assertTrue(PanelLink.signed(pairing, bytes, bytes.size))
        // The session's own key does not sign it, and another pairing's secret does not.
        assertFalse(PanelLink.signed(PanelLink.streamKey(ByteArray(16) { it.toByte() }, welcome.session), bytes, bytes.size))
        assertFalse(PanelLink.signed(SecretKeySpec(ByteArray(16) { (it + 1).toByte() }, "HmacSHA256"), bytes, bytes.size))
        // The session, the hello's number or the result changed on the way: not what the panel signed.
        for (at in 0 until bytes.size - 8) {
            val changed = bytes.copyOf()
            changed[at] = (changed[at].toInt() xor 0x04).toByte()
            assertFalse("byte $at changed", PanelLink.signed(pairing, changed, changed.size))
        }
    }

    /**
     * The panel's offer of a file, the Pack that says Ready, is signed by the panel as the rest of
     * its stream is (here under the key of session 0xCAFEF00D and the secret 00 01 02 ... 0f).
     * The app takes an offer only when that signature is right: one whose hash, length or number
     * was changed on the way, or that someone without the key made up, is not signed by the panel.
     */
    @Test
    fun thePanelsOfferIsTakenOnlyWhenThePanelSignedIt() {
        val known = PanelLink.streamKey(ByteArray(16) { it.toByte() }, 0xCAFEF00DL)
        val other = PanelLink.streamKey(ByteArray(16) { (it + 1).toByte() }, 0xCAFEF00DL)
        val offer = packet("pack")
        val pack = Pack().apply { read(little(offer), 0) }
        assertEquals(PackState.Ready, pack.state)
        assertEquals(0x5EED1234L, pack.opener)
        assertTrue(PanelLink.signed(known, offer, Pack.SIZE))
        assertFalse(PanelLink.signed(other, offer, Pack.SIZE))
        // Any byte of it changed: the hash, the length, the number it answers, the state.
        for (at in 0 until Pack.SIZE - 8) {
            val changed = offer.copyOf()
            changed[at] = (changed[at].toInt() xor 0x04).toByte()
            assertFalse("byte $at changed", PanelLink.signed(known, changed, Pack.SIZE))
        }
        // One that carries no signature at all.
        val bare = offer.copyOf().also { it.fill(0, Pack.SIZE - 8, Pack.SIZE) }
        assertFalse(PanelLink.signed(known, bare, Pack.SIZE))
        assertFalse(PanelLink.signed(known, offer, 8))
        assertFalse(PanelLink.signed(known, offer, Pack.SIZE + 1))
    }

    /**
     * A chunk of the panel's ground is signed whole (PhoneLink.h, ground::signChunk): its
     * description and the SHA-256 of its packed bytes. The example piece is of the chunk in
     * ground-packed.dat, signed under 00 01 02 ... 0f; the app must find the same signature, and
     * find none for the chunk with a byte changed or under another description.
     */
    @Test
    fun aChunkOfGroundIsTakenOnlyWhenThePanelSignedIt() {
        val piece = GroundPiece().apply { read(little(packet("ground")), 0) }
        val packed = File(folder, "ground-packed.dat").readBytes()
        assertEquals(piece.total, packed.size.toLong())
        assertEquals(GroundKind.Heights, piece.kind)
        assertArrayEquals(packed.copyOfRange(piece.index * 1024, piece.index * 1024 + piece.bytes), piece.data.copyOf(piece.bytes))
        val known = SecretKeySpec(ByteArray(16) { it.toByte() }, "HmacSHA256")
        fun signature(text: ByteArray): ByteArray {
            val mac = javax.crypto.Mac.getInstance("HmacSHA256")
            mac.init(known)
            return mac.doFinal(text).copyOf(8)
        }
        val text = groundSigned(piece.level, piece.kind, piece.row, piece.col, piece.store, piece.total, piece.sum, packed)
        assertArrayEquals(piece.mac, signature(text))
        val spoilt = packed.copyOf().also { it[it.size / 2] = (it[it.size / 2].toInt() xor 1).toByte() }
        assertFalse(piece.mac.contentEquals(signature(groundSigned(piece.level, piece.kind, piece.row, piece.col, piece.store, piece.total, piece.sum, spoilt))))
        assertFalse(piece.mac.contentEquals(signature(groundSigned(piece.level, piece.kind, piece.row, piece.col + 1, piece.store, piece.total, piece.sum, packed))))
        assertFalse(piece.mac.contentEquals(signature(groundSigned(piece.level, GroundKind.Water, piece.row, piece.col, piece.store, piece.total, piece.sum, packed))))
    }

    /** Only a datagram from the panel's own address and port is read. */
    @Test
    fun onlyThePanelsAddressIsHeard() {
        val panel = java.net.InetAddress.getByAddress(byteArrayOf(10, 71, 86, 1))
        val same = java.net.InetAddress.getByAddress(byteArrayOf(10, 71, 86, 1))
        val neighbour = java.net.InetAddress.getByAddress(byteArrayOf(10, 71, 86, 7))
        assertTrue(PanelLink.fromPanel(same, Wire.PORT, panel, Wire.PORT))
        assertFalse(PanelLink.fromPanel(neighbour, Wire.PORT, panel, Wire.PORT))
        assertFalse(PanelLink.fromPanel(same, Wire.PORT + 1, panel, Wire.PORT))
        assertFalse(PanelLink.fromPanel(null, Wire.PORT, panel, Wire.PORT))
        assertFalse(PanelLink.fromPanel(same, Wire.PORT, null, Wire.PORT))
    }
}
