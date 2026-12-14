package org.truehorizon.app.link

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest
import java.util.zip.CRC32

/**
 * A pack fetched from the panel, on the phone's side: every piece held to its check, the whole
 * file held to the panel's hash, and a fetch that was broken off going on where it stopped. The
 * panel's side of the same is in tests/PhoneLinkChecks.cpp, and two of the packets here are the
 * ones it wrote (tests/data/phone), so the two agree on the CRC and the hash.
 */
class PackFetchTest {
    @get:Rule val folder = TemporaryFolder()

    private val examples = File("../../../tests/data")
    private fun little(bytes: ByteArray): ByteBuffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
    private fun sha(bytes: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(bytes)
    private fun crc(bytes: ByteArray, from: Int, n: Int): Long = CRC32().apply { update(bytes, from, n) }.value

    /** A file of `size` bytes that is not all one value. */
    private fun made(size: Int): ByteArray = ByteArray(size) { ((it * 31 + it / 1024 * 7) and 0xff).toByte() }

    private fun fetchOf(name: String = "pack") = PackFetch(File(folder.root, "fetch/$name.part"), File(folder.root, "fetch/$name.notes"))

    /** Gives the fetch piece `i` of `file`, as the panel sends it. */
    private fun give(f: PackFetch, file: ByteArray, i: Int, tag: Long = f.tag): PackFetch.Took {
        val at = i * f.chunkBytes
        val n = minOf(f.chunkBytes, file.size - at)
        return f.take(tag, i.toLong(), n, crc(file, at, n), file, at)
    }

    private fun wanted(want: ByteArray): List<Int> = (0 until 128).filter { want[it shr 3].toInt() shr (it and 7) and 1 == 1 }

    @Test fun theWholeFileInAnyOrderIsTheFile() {
        val file = made(5000)
        val f = fetchOf()
        assertFalse(f.begin(sha(file), file.size.toLong(), 1024))
        assertEquals(5, f.pieces)
        val want = ByteArray(16)
        assertEquals(0L, f.request(want))
        assertEquals(listOf(0, 1, 2, 3, 4), wanted(want))
        for (i in listOf(3, 0, 4, 1)) assertEquals(PackFetch.Took.New, give(f, file, i))
        assertEquals(4 * 1024L - (1024 - 904), f.got)
        assertFalse(f.complete)
        // Taken, and not yet in the file: nothing is written where the pieces arrive. The writer does that.
        assertTrue(f.pending)
        assertArrayEquals(ByteArray(5000), File(folder.root, "fetch/pack.part").readBytes())
        f.write()
        assertFalse(f.pending)
        assertArrayEquals(file.copyOfRange(3072, 4096), File(folder.root, "fetch/pack.part").readBytes().copyOfRange(3072, 4096))
        assertEquals(PackFetch.Took.Repeated, give(f, file, 3))
        assertEquals(2L, f.request(want))
        assertEquals(listOf(0), wanted(want))
        assertEquals(PackFetch.Took.New, give(f, file, 2))
        assertTrue(f.complete)
        assertEquals(5000L, f.got)
        assertEquals(-1L, f.request(want))
        assertTrue(f.finish())
        assertArrayEquals(file, File(folder.root, "fetch/pack.part").readBytes())
        assertFalse(File(folder.root, "fetch/pack.notes").exists())
    }

    @Test fun aPieceThatFailsItsCheckIsNotKept() {
        val file = made(3000)
        val f = fetchOf()
        f.begin(sha(file), file.size.toLong(), 1024)
        val changed = file.copyOf().also { it[1500] = (it[1500].toInt() xor 0x10).toByte() }
        // The panel's CRC of the true bytes, with one bit changed on the way.
        assertEquals(PackFetch.Took.Bad, f.take(f.tag, 1, 1024, crc(file, 1024, 1024), changed, 1024))
        // A piece of another file, one past the end, and one of the wrong length.
        assertEquals(PackFetch.Took.Bad, give(f, file, 0, f.tag xor 1))
        assertEquals(PackFetch.Took.Bad, f.take(f.tag, 3, 1024, crc(file, 0, 1024), file, 0))
        assertEquals(PackFetch.Took.Bad, f.take(f.tag, 2, 1024, crc(file, 1976, 1024), file, 1976))
        assertEquals(PackFetch.Took.Bad, f.take(f.tag, 0, 512, crc(file, 0, 512), file, 0))
        assertEquals(0L, f.got)
        assertEquals(5, f.bad)
        val want = ByteArray(16)
        assertEquals(0L, f.request(want))
        assertEquals(listOf(0, 1, 2), wanted(want))
        for (i in 0..2) assertEquals(PackFetch.Took.New, give(f, file, i))
        assertTrue(f.finish())
    }

    @Test fun aFileThatIsNotThePanelsIsThrownAway() {
        val file = made(3000)
        val other = file.copyOf().also { it[10] = 99 }
        val f = fetchOf()
        f.begin(sha(file), file.size.toLong(), 1024)
        // Every piece right by its own check, and the whole not the file the panel described.
        for (i in 0..2) assertEquals(PackFetch.Took.New, give(f, other, i))
        assertTrue(f.complete)
        assertFalse(f.finish())
        assertFalse(File(folder.root, "fetch/pack.part").exists())
        assertFalse(File(folder.root, "fetch/pack.notes").exists())
        // And one that is not all there is not finished either.
        val g = fetchOf("short")
        g.begin(sha(file), file.size.toLong(), 1024)
        give(g, file, 0)
        assertFalse(g.finish())
        assertFalse(File(folder.root, "fetch/short.part").exists())
    }

    @Test fun aFetchBrokenOffGoesOnWhereItStopped() {
        val file = made(300 * 1024 + 17)
        val part = File(folder.root, "fetch/pack.part")
        val notes = File(folder.root, "fetch/pack.notes")
        var f = fetchOf()
        f.begin(sha(file), file.size.toLong(), 1024)
        for (i in 0 until 140) if (i != 7) give(f, file, i)
        f.close()  // The link dropped, or the app was shut.
        assertEquals(139 * 1024L, PackFetch.waiting(part, notes))

        f = fetchOf()
        assertTrue(f.begin(sha(file), file.size.toLong(), 1024))
        assertEquals(139 * 1024L, f.got)
        val want = ByteArray(16)
        // The one that was missed, and nothing else of the 128 from it: the rest of those came.
        assertEquals(7L, f.request(want))
        assertEquals(listOf(0), wanted(want))
        assertFalse(f.answered(8))
        give(f, file, 7)
        assertTrue(f.answered(7))
        // Then from where it stopped, 128 pieces at a time.
        assertEquals(140L, f.request(want))
        assertEquals((0 until 128).toList(), wanted(want))
        give(f, file, 141)
        assertFalse(f.answered(141))
        give(f, file, 267)
        assertTrue(f.answered(267))  // The last one asked for has come: time to ask again.
        assertEquals(140L, f.request(want))
        assertEquals(126, wanted(want).size)
        for (i in 140 until f.pieces) give(f, file, i)
        assertEquals(f.pieces - 139, f.taken)
        assertTrue(f.finish())
        assertArrayEquals(file, part.readBytes())
        assertEquals(0L, PackFetch.waiting(part, notes))
    }

    @Test fun piecesOfAnotherFileAreNotGoneOnWith() {
        val file = made(20000)
        val newer = made(20000).also { it[19999] = 1 }
        var f = fetchOf()
        f.begin(sha(file), file.size.toLong(), 1024)
        for (i in 0 until 10) give(f, file, i)
        f.close()
        // The panel's file has changed: its hash is another, so nothing fetched before is kept.
        f = fetchOf()
        assertFalse(f.begin(sha(newer), newer.size.toLong(), 1024))
        assertEquals(0L, f.got)
        for (i in 0 until f.pieces) give(f, newer, i)
        assertTrue(f.finish())
        assertArrayEquals(newer, File(folder.root, "fetch/pack.part").readBytes())
    }

    @Test fun whatMakesNoSenseIsRefused() {
        val f = fetchOf()
        for (attempt in listOf<() -> Unit>(
            { f.begin(ByteArray(32), 0, 1024) },
            { f.begin(ByteArray(32), 100, 0) },
            { f.begin(ByteArray(32), 100, 2048) },
            { f.begin(ByteArray(32), 100, 512) },  // A piece is 1024 bytes and nothing else.
            { f.begin(ByteArray(32), 100, 1023) },
            { f.begin(ByteArray(31), 100, 1024) },
            { f.begin(ByteArray(32), PackFetch.MOST_BYTES + 1, 1024) },
        )) {
            var refused = false
            try { attempt() } catch (_: java.io.IOException) { refused = true }
            assertTrue(refused)
        }
        assertEquals(PackFetch.Took.Bad, f.take(0, 0, 100, 0, ByteArray(100), 0))  // Not begun.
    }

    /** A writer that has fallen far behind is not given more than it can hold: the piece is left for the next asking. */
    @Test fun aQueueThatIsFullTakesNoMore() {
        val file = made((PackFetch.MOST_QUEUED + 3) * 1024)
        val f = fetchOf()
        f.begin(sha(file), file.size.toLong(), 1024)
        for (i in 0 until PackFetch.MOST_QUEUED) assertEquals(PackFetch.Took.New, give(f, file, i))
        assertEquals(PackFetch.Took.Later, give(f, file, PackFetch.MOST_QUEUED))
        assertEquals(PackFetch.MOST_QUEUED * 1024L, f.got)
        val want = ByteArray(16)
        assertEquals(PackFetch.MOST_QUEUED.toLong(), f.request(want))  // Still wanted.
        f.write()
        for (i in PackFetch.MOST_QUEUED until f.pieces) assertEquals(PackFetch.Took.New, give(f, file, i))
        assertTrue(f.complete)
        assertTrue(f.finish())
        assertArrayEquals(file, File(folder.root, "fetch/pack.part").readBytes())
    }

    /** Pieces taken on one thread while another writes them, as in the app: the file is whole, and a fetch closed with pieces still waiting keeps them. */
    @Test fun takenOnOneThreadAndWrittenOnAnother() {
        val file = made(700 * 1024 + 5)
        val f = fetchOf()
        f.begin(sha(file), file.size.toLong(), 1024)
        val writer = java.util.concurrent.Executors.newSingleThreadExecutor()
        fun wake() {
            if (!f.writing.compareAndSet(false, true)) return
            writer.execute {
                try { f.write() } finally { f.writing.set(false) }
                if (f.pending) wake()
            }
        }
        for (i in 0 until 400) { give(f, file, i); wake() }
        writer.submit { f.close() }.get()  // Stopped part-way: what was taken is in the file and in the notes.
        assertEquals(400 * 1024L, PackFetch.waiting(File(folder.root, "fetch/pack.part"), File(folder.root, "fetch/pack.notes")))
        val g = fetchOf()
        assertTrue(writer.submit<Boolean> { g.begin(sha(file), file.size.toLong(), 1024) }.get())
        assertEquals(400 * 1024L, g.got)
        fun wakeG() {
            if (!g.writing.compareAndSet(false, true)) return
            writer.execute {
                try { g.write() } finally { g.writing.set(false) }
                if (g.pending) wakeG()
            }
        }
        for (i in 400 until g.pieces) { give(g, file, i); wakeG() }
        assertTrue(g.complete)
        assertTrue(writer.submit<Boolean> { g.finish() }.get())
        writer.shutdown()
        assertArrayEquals(file, File(folder.root, "fetch/pack.part").readBytes())
    }

    /** The piece the panel's own code cut and checked (the last of tests/data/airspace/airspace.bin) is taken, and is that part of the file. */
    @Test fun thePanelsOwnPieceAndHashAreTheAppsToo() {
        val airspace = File(examples, "airspace/airspace.bin").readBytes()
        val chunk = Chunk().apply { read(little(File(examples, "phone/chunk.bin").readBytes()), 0) }
        val f = fetchOf()
        f.begin(sha(airspace), airspace.size.toLong(), 1024)
        assertEquals(f.tag, chunk.tag)
        assertEquals((f.pieces - 1).toLong(), chunk.index)
        assertEquals(PackFetch.Took.New, f.take(chunk.tag, chunk.index, chunk.bytes, chunk.crc, chunk.data, 0))
        for (i in 0 until f.pieces - 1) give(f, airspace, i)
        assertTrue(f.finish())
        assertArrayEquals(airspace, File(folder.root, "fetch/pack.part").readBytes())
        // And the hash the panel gave for the approach pack is the one the app works out.
        val pack = Pack().apply { read(little(File(examples, "phone/pack.bin").readBytes()), 0) }
        val approaches = File(examples, "approach/approaches.bin").readBytes()
        assertEquals(approaches.size.toLong(), pack.bytes)
        assertArrayEquals(sha(approaches), pack.hash)
        val g = fetchOf("approaches")
        g.begin(pack.hash, pack.bytes, pack.chunkBytes)
        assertEquals(pack.tag, g.tag)
    }
}
