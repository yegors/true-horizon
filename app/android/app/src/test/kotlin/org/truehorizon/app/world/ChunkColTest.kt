package org.truehorizon.app.world

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.floor

/** A terrain chunk's column brought onto the world, as the outside view and the map ask for it across 180°. */
class ChunkColTest {
    @Test
    fun onTheWorldItIsItself() {
        for (level in 0..7) {
            val across = Math.ceil(1296000.0 / (3 * 256 shl level)).toInt()
            for (col in 0 until across) assertEquals(col, Geo.chunkCol(level, col))
        }
    }

    @Test
    fun pastEitherEndItWraps() {
        // Level 0 is 1687.5 chunks around: chunk 1687 is half a chunk wide. Column -1 begins 256
        // samples west of 180° W, in the second half of chunk 1686; 1688 begins 128 samples into chunk 0.
        assertEquals(1686, Geo.chunkCol(0, -1))
        assertEquals(0, Geo.chunkCol(0, 1688))
        assertEquals(1, Geo.chunkCol(0, 1689))
        // Level 7, 3,375 samples around: column -1 begins at sample 3,119, in chunk 12 of 0 to 13.
        assertEquals(12, Geo.chunkCol(7, -1))
        // Twice around level 0 is a whole number of chunks: the same chunk every 3,375 columns.
        for (col in -4000..4000 step 37) assertEquals(Geo.chunkCol(0, col), Geo.chunkCol(0, col + 3375))
    }

    @Test
    fun theChunkHoldsThePlace() {
        // Near Adak (176.6° W) the view reaches past 180°: the chunk asked for is the one whose ground
        // is there, east of 180°, at every level.
        for (level in 0..7) {
            val span = 3.0 * (1 shl level) * 256 / 3600  // Degrees a chunk.
            val lon = -180.1  // A tenth of a degree west of 180° W: 179.9° E.
            val col = floor((lon + 180) / span).toInt()
            val wrapped = Geo.chunkCol(level, col)
            val sample = floor((lon + 360 + 180) * 3600 / (3.0 * (1 shl level))).toLong()  // 179.9° E, on the world.
            val holder = (sample / 256).toInt()
            // The chunk the column's first sample falls in, or the one after it: a column past the end
            // straddles two of the world's chunks when 360° is not a whole number of them.
            assertTrue("level $level: $wrapped for $holder", wrapped == holder || wrapped + 1 == holder)
        }
    }
}
