package org.truehorizon.app.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.zip.GZIPOutputStream

/** A file is taken for what its first bytes say it is. The web showcase's own packs are the examples. */
class PackFormatTest {
    // The tests run in the app's folder: the showcase's data is three folders up.
    private val data = File("../../../web/data")

    private fun kind(bytes: ByteArray) = PackFormat.kindOf(ByteArrayInputStream(bytes))
    private fun zipped(bytes: ByteArray) = ByteArrayOutputStream().also { out -> GZIPOutputStream(out).use { it.write(bytes) } }.toByteArray()

    @Test fun theShowcasesPacksAreKnownForWhatTheyAre() {
        assumeTrue(data.isDirectory)
        assertEquals(PackFormat.Kind.Terrain, File(data, "terrain.bin").inputStream().use { PackFormat.kindOf(it) })
        assertEquals(PackFormat.Kind.Airspace, File(data, "airspace.bin").inputStream().use { PackFormat.kindOf(it) })
        assertEquals(PackFormat.Kind.Approaches, File(data, "approach.bin").inputStream().use { PackFormat.kindOf(it) })
    }

    /** The showcase's airspace store matches its own checksum; with one byte of it changed, or cut short, it does not; the older version has none to match. */
    @Test fun anAirspaceStoreIsHeldToItsChecksum() {
        assumeTrue(data.isDirectory)
        val whole = File(data, "airspace.bin").readBytes()
        assertEquals(2, whole[4].toInt())
        val file = File.createTempFile("airspace", ".bin")
        try {
            fun seal(bytes: ByteArray): PackFormat.Seal { file.writeBytes(bytes); return PackFormat.airspaceSeal(file) }
            assertEquals(PackFormat.Seal.Sealed, seal(whole))
            // A byte of a record, of a name and of an outline: each is under the checksum.
            val namesAt = java.nio.ByteBuffer.wrap(whole).order(java.nio.ByteOrder.LITTLE_ENDIAN).getInt(12)
            for (at in intArrayOf(64 + 20, namesAt + 3, whole.size - 5)) {
                val spoiled = whole.copyOf()
                spoiled[at] = (spoiled[at].toInt() xor 0x10).toByte()
                assertEquals("byte $at", PackFormat.Seal.Broken, seal(spoiled))
            }
            assertEquals(PackFormat.Seal.Broken, seal(whole.copyOf(whole.size - 8)))
            assertEquals(PackFormat.Seal.Broken, seal(whole.copyOf(40)))
            assertEquals(PackFormat.Seal.Broken, seal("GNCA, but nothing of a store after it. Sixty-four bytes are needed to say so.".toByteArray()))
            // The version before had no checksum: taken, and known not to be sealed.
            val old = whole.copyOf()
            old[4] = 1
            assertEquals(PackFormat.Seal.NotSealed, seal(old))
        } finally {
            file.delete()
        }
    }

    @Test fun aRegionUnzipsToExactlyItsSize() {
        assumeTrue(data.isDirectory)
        val region = PackFormat.unzip(File(data, "terrain.bin"))
        assertEquals("GNCW", String(region, 0, 4, Charsets.ISO_8859_1))
        assertTrue(region.size > 1_000_000)
    }

    @Test fun otherFilesAreRefused() {
        assertEquals(PackFormat.Kind.Unknown, kind(ByteArray(0)))
        assertEquals(PackFormat.Kind.Unknown, kind("GNCA".toByteArray()))
        assertEquals(PackFormat.Kind.Unknown, kind("A photograph, say.".toByteArray()))
        assertEquals(PackFormat.Kind.Unknown, kind(zipped("Some other zipped file".toByteArray())))
        assertEquals(PackFormat.Kind.Unknown, kind(byteArrayOf(0x1f, 0x8b.toByte(), 8, 0, 0, 0, 0, 0, 1, 2, 3)))
        assertEquals(PackFormat.Kind.Unknown, kind("GNCA\u0003\u00004\u0000".toByteArray(Charsets.ISO_8859_1)))
        assertEquals(PackFormat.Kind.StorePiece, kind("GNCT\u0001\u0000\u0000\u0000rest".toByteArray(Charsets.ISO_8859_1)))
    }

    @Test fun thePacksAreToldApartByTheirFirstBytes() {
        assertEquals(PackFormat.Kind.Terrain, kind(zipped("GNCW\u0001\u0000\u0000\u0000".toByteArray(Charsets.ISO_8859_1))))
        assertEquals(PackFormat.Kind.Airspace, kind("GNCA\u0001\u00004\u0000".toByteArray(Charsets.ISO_8859_1)))
        // And the store that carries a checksum of itself.
        assertEquals(PackFormat.Kind.Airspace, kind("GNCA\u0002\u00004\u0000".toByteArray(Charsets.ISO_8859_1)))
        assertEquals(PackFormat.Kind.Approaches, kind("GNCAPCH\u0000".toByteArray(Charsets.ISO_8859_1)))
        // The terrain store's tables, as the panel's card has them and as the panel sends them.
        assertEquals(PackFormat.Kind.Runways, kind("GNCR\u0001\u0000\u0000\u0000\u0002\u0000\u0000\u0000".toByteArray(Charsets.ISO_8859_1)))
        assertEquals(PackFormat.Kind.Obstacles, kind("GNCO\u0001\u0000\u0000\u0000\u0002\u0000\u0000\u0000".toByteArray(Charsets.ISO_8859_1)))
        assertEquals(PackFormat.Kind.Unknown, kind("GNCR\u0002\u0000\u0000\u0000".toByteArray(Charsets.ISO_8859_1)))
        assertEquals(Pack.Runways, PackFormat.Kind.Runways.pack)
        assertEquals(Pack.Obstacles, PackFormat.Kind.Obstacles.pack)
    }

    @Test fun sizesAndListsAreSaidPlainly() {
        assertEquals("310 MB", PackFormat.amount(310L shl 20))
        assertEquals("14 KB", PackFormat.amount(14468))
        assertEquals("1.5 GB", PackFormat.amount(3L shl 29))
        assertEquals("900 bytes", PackFormat.amount(900))
        assertEquals("40", PackFormat.amountOf(40L shl 20, 310L shl 20))
        assertEquals("0.5", PackFormat.amountOf(1L shl 29, 3L shl 30))
        assertEquals("terrain", PackFormat.listed(listOf("terrain")))
        assertEquals("terrain and airspace", PackFormat.listed(listOf("terrain", "airspace")))
        assertEquals("terrain, airspace and approaches", PackFormat.listed(listOf("terrain", "airspace", "approaches")))
    }
}
