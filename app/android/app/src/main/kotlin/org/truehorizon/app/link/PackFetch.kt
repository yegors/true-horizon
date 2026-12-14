package org.truehorizon.app.link

import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.security.MessageDigest
import java.util.BitSet
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import java.util.zip.CRC32

/**
 * One pack on its way from the panel (docs/systems/phone-link.md, "Packs"): the file as far as it
 * has come, which of its pieces are in it, and the checks.
 *
 * The pieces go into `part`, each at its own place, as they arrive in any order. `notes` says
 * which file they are pieces of (its SHA-256 and length) and which have come, so a fetch that was
 * broken off goes on where it stopped, and never mixes pieces of two files. Nothing here is the
 * pack the app uses: `finish` reads the whole of `part` once more against the panel's hash, and
 * only then may it be moved into place.
 *
 * Two threads use it, and the disk belongs to one of them. The thread the link's messages arrive
 * on checks each piece and notes it in memory (`take`, `request`, `answered`): it never touches
 * the disk, for the Flight messages arrive on it too and a write can stall for a long while.
 * Everything that touches the disk (`begin`, `write`, `close`, `finish`, `discard`) is for one
 * writer thread, which takes the pieces from a queue. `begin` comes first, before the receiving
 * thread is given the object.
 */
class PackFetch(private val part: File, private val notes: File) {
    /** Later: right, but the writer is far behind and there is no room to hold it; it is asked for again. */
    enum class Took { New, Repeated, Bad, Later }

    /** The file's length, the size of every piece but the last, and how many pieces. 0 before `begin`. */
    var bytes = 0L; private set
    var chunkBytes = 0; private set
    var pieces = 0; private set
    val hash = ByteArray(32)
    /** The first four bytes of the hash, as the panel's messages carry it. */
    var tag = 0L; private set

    // ---- The receiving thread's: memory only ------------------------------------------------------
    private var have = BitSet()
    private var haveCount = 0
    private val crc = CRC32()
    private var asked = -1
    private var askedLast = -1

    /** Pieces taken, pieces that had come before, and pieces that failed their check, since `begin`. */
    var taken = 0; private set
    var repeated = 0; private set
    var bad = 0; private set

    val complete: Boolean get() = pieces > 0 && haveCount == pieces

    /** How much of the file has come, in bytes. */
    val got: Long get() {
        if (pieces == 0) return 0
        val n = haveCount.toLong() * chunkBytes
        return if (have.get(pieces - 1)) n - (chunkBytes - lastBytes()) else n
    }

    private fun lastBytes(): Int = (bytes - (pieces - 1).toLong() * chunkBytes).toInt()

    // ---- From the one thread to the other ---------------------------------------------------------
    private class Piece(val index: Int, val data: ByteArray)
    private val queue = ConcurrentLinkedQueue<Piece>()
    private val queued = AtomicInteger(0)
    /** Pieces are waiting to be written. */
    val pending: Boolean get() = queued.get() > 0
    /** Set while a `write` is on its way to the writer thread or running there, by whoever sends it. */
    val writing = AtomicBoolean(false)
    /** A piece could not be written (the disk is full, or gone). What came is not all in the file: the fetch cannot go on. */
    @Volatile var failed = false; private set
    /** The longest one piece took to write, and one save of the notes, in ms. On the writer thread: for the log. */
    @Volatile var slowestWriteMs = 0L; private set
    @Volatile var slowestSaveMs = 0L; private set

    // ---- The writer thread's: the file ------------------------------------------------------------
    private var file: RandomAccessFile? = null
    private var written = BitSet()
    private var unsaved = 0
    val open: Boolean get() = file != null

    /**
     * Starts on the file the panel describes, or goes on with it. True when pieces fetched before
     * were kept. Throws when the description makes no sense or the phone has no room. Reads the
     * disk: for the writer thread, before any other call.
     */
    fun begin(fileHash: ByteArray, length: Long, pieceBytes: Int): Boolean {
        close()
        // A piece is 1024 bytes: what the panel's messages are built for. Any other number is not the panel's.
        if (fileHash.size != 32 || length <= 0 || length > MOST_BYTES || pieceBytes != PIECE_BYTES) throw IOException("not a file this app fetches")
        System.arraycopy(fileHash, 0, hash, 0, 32)
        bytes = length
        chunkBytes = pieceBytes
        pieces = ((length + pieceBytes - 1) / pieceBytes).toInt()
        tag = (hash[0].toLong() and 0xff) or ((hash[1].toLong() and 0xff) shl 8) or ((hash[2].toLong() and 0xff) shl 16) or ((hash[3].toLong() and 0xff) shl 24)
        written = BitSet(pieces)
        taken = 0; repeated = 0; bad = 0
        slowestWriteMs = 0; slowestSaveMs = 0
        asked = -1; askedLast = -1
        unsaved = 0
        failed = false
        queue.clear()
        queued.set(0)
        val kept = readNotes()
        if (!kept) {
            notes.delete()
            part.delete()
            part.parentFile?.mkdirs()
            val room = part.parentFile?.usableSpace ?: Long.MAX_VALUE
            if (room < length + ROOM_TO_SPARE) throw NoRoom(length)
        }
        val f = RandomAccessFile(part, "rw")
        if (f.length() != length) f.setLength(length)
        file = f
        have = written.clone() as BitSet
        haveCount = have.cardinality()
        if (!kept) save()
        return kept
    }

    class NoRoom(val bytes: Long) : IOException("no room")

    /** The notes of a fetch broken off, if they are of this very file and its part is still there. */
    private fun readNotes(): Boolean {
        try {
            if (!notes.isFile || !part.isFile || part.length() != bytes) return false
            DataInputStream(notes.inputStream().buffered()).use { s ->
                if (s.readInt() != NOTES_MAGIC || s.readLong() != bytes || s.readInt() != chunkBytes) return false
                val theirs = ByteArray(32)
                s.readFully(theirs)
                if (!theirs.contentEquals(hash)) return false
                val bits = ByteArray((pieces + 7) / 8)
                s.readFully(bits)
                val set = BitSet.valueOf(bits)
                if (set.length() > pieces) return false
                written = set
            }
            return true
        } catch (_: Exception) {
            written = BitSet(pieces)
            return false
        }
    }

    /**
     * Writes down which pieces are in the file. With `settled`, what is in `part` is put on the
     * disk first, which can take a while; the saves made as pieces are written do without. Should
     * the phone lose power between the two, the notes say more than the part holds, and the check
     * of the whole file finds it out.
     */
    private fun save(settled: Boolean = false) {
        val f = file ?: return
        val from = System.nanoTime()
        try {
            if (settled) f.fd.sync()
            val next = File(notes.path + ".new")
            DataOutputStream(next.outputStream().buffered()).use { s ->
                s.writeInt(NOTES_MAGIC)
                s.writeLong(bytes)
                s.writeInt(chunkBytes)
                s.write(hash)
                s.write(written.toByteArray().copyOf((pieces + 7) / 8))
            }
            if (!next.renameTo(notes)) next.delete()
            unsaved = 0
        } catch (_: Exception) {
        }
        if (!settled) slowestSaveMs = maxOf(slowestSaveMs, (System.nanoTime() - from) / 1_000_000)
    }

    /**
     * A piece from the panel: `count` bytes of `data` from `offset`, its number, and the CRC-32 the
     * panel worked out for it. Kept only when it is a piece of this file, of the right length, and
     * its bytes give that CRC. It is noted here and handed to the writer: nothing is written on
     * the thread this is called on. Whoever calls it sees to it that `write` then runs.
     */
    fun take(pieceTag: Long, index: Long, count: Int, pieceCrc: Long, data: ByteArray, offset: Int): Took {
        if (pieces == 0 || failed) return Took.Bad
        if (pieceTag != tag || index < 0 || index >= pieces) { bad++; return Took.Bad }
        val i = index.toInt()
        val want = if (i == pieces - 1) lastBytes() else chunkBytes
        if (count != want || offset < 0 || offset + count > data.size) { bad++; return Took.Bad }
        crc.reset()
        crc.update(data, offset, count)
        if (crc.value != pieceCrc) { bad++; return Took.Bad }
        if (have.get(i)) { repeated++; return Took.Repeated }
        if (queued.get() >= MOST_QUEUED) return Took.Later
        queued.incrementAndGet()
        queue.add(Piece(i, data.copyOfRange(offset, offset + count)))
        have.set(i)
        haveCount++
        taken++
        return Took.New
    }

    /** Writes the pieces that are waiting into the file, and now and then the notes. The writer thread. */
    fun write() {
        val f = file
        while (true) {
            val piece = queue.poll() ?: return
            queued.decrementAndGet()
            if (f == null || failed) continue
            val from = System.nanoTime()
            try {
                f.seek(piece.index.toLong() * chunkBytes)
                f.write(piece.data)
            } catch (_: IOException) {
                failed = true
                continue
            }
            written.set(piece.index)
            slowestWriteMs = maxOf(slowestWriteMs, (System.nanoTime() - from) / 1_000_000)
            if (++unsaved >= SAVE_EVERY) save()
        }
    }

    /**
     * What to ask the panel for next: fills `want` (16 bytes, 128 bits, lowest first) and gives the
     * number of the piece bit 0 stands for, the first that has not come. -1 when all have.
     */
    fun request(want: ByteArray): Long {
        val first = have.nextClearBit(0)
        if (first >= pieces) { asked = -1; askedLast = -1; return -1 }
        want.fill(0)
        var last = first
        for (n in 0 until WINDOW) {
            val i = first + n
            if (i >= pieces) break
            if (!have.get(i)) {
                want[n shr 3] = (want[n shr 3].toInt() or (1 shl (n and 7))).toByte()
                last = i
            }
        }
        asked = first
        askedLast = last
        return first.toLong()
    }

    /** True when the last request has been answered as far as it will be: every piece of it has come, or the last of them has (the panel sends them in order). */
    fun answered(index: Long): Boolean {
        if (asked < 0) return true
        if (index == askedLast.toLong()) return true
        return have.nextClearBit(asked) > askedLast
    }

    /**
     * The whole file read once more: true when its length and SHA-256 are the panel's. The part is
     * then whole and may be moved into place (`part` is closed). False: it is thrown away with its
     * notes, and the next fetch starts from nothing. The writer thread.
     */
    fun finish(): Boolean {
        write()
        val whole = !failed && pieces > 0 && written.cardinality() == pieces
        close()
        var good = false
        if (whole && part.length() == bytes) {
            try {
                val digest = MessageDigest.getInstance("SHA-256")
                part.inputStream().use { s ->
                    val buffer = ByteArray(1 shl 16)
                    while (true) {
                        val n = s.read(buffer)
                        if (n < 0) break
                        digest.update(buffer, 0, n)
                    }
                }
                good = digest.digest().contentEquals(hash)
            } catch (_: Exception) {
            }
        }
        if (good) notes.delete() else discard()
        return good
    }

    /** Stops for now: what is waiting is written, and the file put on the disk. What has come is kept, for the next `begin` of the same file. The writer thread. */
    fun close() {
        write()
        if (file != null) save(true)
        try { file?.close() } catch (_: Exception) { }
        file = null
    }

    /** Throws away what has come. The writer thread. */
    fun discard() {
        try { file?.close() } catch (_: Exception) { }
        file = null
        queue.clear()
        queued.set(0)
        part.delete()
        notes.delete()
        File(notes.path + ".new").delete()
        written = BitSet()
    }

    companion object {
        const val WINDOW = 128
        /** The size of every piece but the last: what one Chunk message carries. */
        const val PIECE_BYTES = 1024
        /** The most pieces held for the writer: 4 MB. Past it a piece is not taken, and is asked for again. */
        const val MOST_QUEUED = 4096
        /** The largest file this fetches. The approach pack is about 13 MB. */
        const val MOST_BYTES = 64L shl 20
        const val ROOM_TO_SPARE = 16L shl 20
        private const val SAVE_EVERY = 512
        private const val NOTES_MAGIC = 0x54484631  // "THF1"

        /** How much of a fetch broken off is waiting in `part`, in bytes, by its notes. 0 when there is none. */
        fun waiting(part: File, notes: File): Long {
            try {
                if (!notes.isFile || !part.isFile) return 0
                DataInputStream(notes.inputStream().buffered()).use { s ->
                    if (s.readInt() != NOTES_MAGIC) return 0
                    val bytes = s.readLong()
                    val chunk = s.readInt()
                    if (bytes <= 0 || chunk <= 0 || part.length() != bytes) return 0
                    s.skipBytes(32)
                    val pieces = ((bytes + chunk - 1) / chunk).toInt()
                    val bits = ByteArray((pieces + 7) / 8)
                    s.readFully(bits)
                    return minOf(bytes, BitSet.valueOf(bits).cardinality().toLong() * chunk)
                }
            } catch (_: Exception) {
                return 0
            }
        }
    }
}
