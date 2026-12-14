package org.truehorizon.app.data

import java.io.ByteArrayInputStream
import java.io.File
import java.io.InputStream
import java.io.RandomAccessFile
import java.io.SequenceInputStream
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.zip.CRC32
import java.util.zip.GZIPInputStream

/** The data the owner brings to the app. Each is one file, built on the owner's own computer. */
enum class Pack(val title: String, val word: String) {
    /** A terrain region: the ground for the outside view and the map (web/refresh/region.py writes one). */
    Terrain("Terrain", "terrain"),
    /** The airspace store (tools/airspace.py). */
    Airspace("Airspace", "airspace"),
    /** The approach pack (tools/approach). */
    Approaches("Approaches", "approaches"),
    /** The terrain store's runways (terrain/runways.bin on the panel's card): the outside view's runways and the maps'. */
    Runways("Runways", "runways"),
    /** The terrain store's obstacles (terrain/obstacles.bin): the masts and towers the outside view draws. */
    Obstacles("Obstacles", "obstacles"),
}

/** What a pack's file looks like, and how its size and date are said. Nothing here needs a phone: it is tested on its own. */
object PackFormat {
    // ---- What a file is -------------------------------------------------------------------------------
    enum class Kind(val pack: Pack?) {
        Terrain(Pack.Terrain), Airspace(Pack.Airspace), Approaches(Pack.Approaches), Runways(Pack.Runways), Obstacles(Pack.Obstacles),
        StorePiece(null), Unknown(null)
    }

    /**
     * What a file is, from its first bytes:
     *   a terrain region   gzip, and "GNCW" once unzipped
     *   the approach pack  "GNCAPCH" and a zero
     *   the airspace store "GNCA", version 1 or 2 (2 carries a checksum of itself: airspaceSeal)
     *   the store's runways and obstacles  "GNCR" and "GNCO", version 1
     */
    fun kindOf(input: InputStream): Kind {
        val head = ByteArray(8)
        val n = readFully(input, head)
        if (n < 8) return Kind.Unknown
        fun starts(text: String) = text.indices.all { head[it] == text[it].code.toByte() }
        return when {
            head[0] == 0x1f.toByte() && head[1] == 0x8b.toByte() -> try {
                val inner = ByteArray(4)
                val unzipped = GZIPInputStream(SequenceInputStream(ByteArrayInputStream(head), input))
                if (readFully(unzipped, inner) == 4 && String(inner, Charsets.ISO_8859_1) == "GNCW") Kind.Terrain else Kind.Unknown
            } catch (_: Exception) {
                Kind.Unknown
            }
            starts("GNCAPCH") && head[7] == 0.toByte() -> Kind.Approaches
            starts("GNCA") && (head[4] == 1.toByte() || head[4] == 2.toByte()) && head[5] == 0.toByte() -> Kind.Airspace
            starts("GNCR") && head[4] == 1.toByte() && head[5] == 0.toByte() -> Kind.Runways
            starts("GNCO") && head[4] == 1.toByte() && head[5] == 0.toByte() -> Kind.Obstacles
            starts("GNCT") -> Kind.StorePiece
            else -> Kind.Unknown
        }
    }

    private fun readFully(input: InputStream, to: ByteArray): Int {
        var have = 0
        while (have < to.size) {
            val n = input.read(to, have, to.size - have)
            if (n < 0) break
            have += n
        }
        return have
    }

    // ---- The airspace store's seal ------------------------------------------------------------------
    /** What an airspace store's file says of itself: its checksum matches, it is of the version that had none, or it is damaged. */
    enum class Seal { Sealed, NotSealed, Broken }

    /**
     * Holds a whole airspace store to its own checksum, as the panel's reader does (firmware/panel/
     * Airspace.h, readHeader and believe): a version 2 store has in its header, at byte 44, the
     * CRC-32 of the 44 bytes of the header before it (its counts and its dates), its records, its names
     * and its outlines, in that order and without the padding between them. A version 1 store has none and is taken as it was before, not sealed. A file
     * cut short, or one whose header points outside it, is broken.
     */
    fun airspaceSeal(file: File): Seal = try {
        RandomAccessFile(file, "r").use { f ->
            val head = ByteArray(64)
            f.readFully(head)
            fun u32(at: Int): Long = (head[at].toLong() and 0xff) or ((head[at + 1].toLong() and 0xff) shl 8) or
                ((head[at + 2].toLong() and 0xff) shl 16) or ((head[at + 3].toLong() and 0xff) shl 24)
            val version = head[4].toInt()
            val record = (head[6].toInt() and 0xff) or ((head[7].toInt() and 0xff) shl 8)
            if (String(head, 0, 4, Charsets.ISO_8859_1) != "GNCA" || head[5] != 0.toByte() || (version != 1 && version != 2)) return@use Seal.Broken
            val count = u32(8); val namesAt = u32(12); val namesBytes = u32(16); val geometryAt = u32(20); val geometryBytes = u32(24)
            val length = f.length()
            if (record != AIRSPACE_RECORD || count <= 0 || namesAt != 64 + count * record || geometryAt < namesAt + namesBytes ||
                geometryAt + geometryBytes > length) return@use Seal.Broken
            if (version == 1) return@use Seal.NotSealed
            val sum = CRC32()
            val buffer = ByteArray(1 shl 16)
            fun add(from: Long, bytes: Long) {
                f.seek(from)
                var left = bytes
                while (left > 0) {
                    val n = f.read(buffer, 0, minOf(left, buffer.size.toLong()).toInt())
                    if (n <= 0) throw IllegalStateException("cut short")
                    sum.update(buffer, 0, n)
                    left -= n
                }
            }
            sum.update(head, 0, 44)
            add(64, count * record + namesBytes)
            add(geometryAt, geometryBytes)
            if (sum.value == u32(44)) Seal.Sealed else Seal.Broken
        }
    } catch (_: Exception) {
        Seal.Broken
    }
    /** The size of one record of the airspace store (airspace::Record). */
    private const val AIRSPACE_RECORD = 52

    /** A zipped region, unzipped into one array of exactly its size (a zip file's last four bytes say how long it is unzipped). */
    fun unzip(file: File): ByteArray {
        val size = RandomAccessFile(file, "r").use { f ->
            f.seek(f.length() - 4)
            val b = ByteArray(4)
            f.readFully(b)
            (b[0].toLong() and 0xff) or ((b[1].toLong() and 0xff) shl 8) or ((b[2].toLong() and 0xff) shl 16) or ((b[3].toLong() and 0xff) shl 24)
        }
        if (size <= 0 || size > Int.MAX_VALUE - 16) throw IllegalStateException("a region of $size bytes")
        val out = ByteArray(size.toInt())
        GZIPInputStream(file.inputStream().buffered(1 shl 16), 1 shl 16).use { z ->
            if (readFully(z, out) != out.size || z.read() >= 0) throw IllegalStateException("not the size it says")
        }
        return out
    }

    // ---- Plain words ------------------------------------------------------------------------------------
    /** A size as a person says it: "310 MB", "14 KB", "1.2 GB". */
    fun amount(bytes: Long): String = when {
        bytes >= 1L shl 30 -> String.format(Locale.US, "%.1f GB", bytes / (1L shl 30).toDouble())
        bytes >= 1L shl 20 -> "${(bytes + (1L shl 19)) shr 20} MB"
        bytes >= 1L shl 10 -> "${(bytes + (1L shl 9)) shr 10} KB"
        else -> "$bytes bytes"
    }

    /** `part` in the unit `whole` is said in, without the unit: "40" of "310 MB". */
    fun amountOf(part: Long, whole: Long): String = when {
        whole >= 1L shl 30 -> String.format(Locale.US, "%.1f", part / (1L shl 30).toDouble())
        whole >= 1L shl 20 -> "${part shr 20}"
        whole >= 1L shl 10 -> "${part shr 10}"
        else -> "$part"
    }

    fun day(ms: Long): String = SimpleDateFormat("d MMMM yyyy", Locale.US).format(Date(ms))

    /** "terrain", "terrain and airspace", "terrain, airspace and approaches". */
    fun listed(words: List<String>): String = when (words.size) {
        0 -> ""
        1 -> words[0]
        else -> words.dropLast(1).joinToString(", ") + " and " + words.last()
    }
}
