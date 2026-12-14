package org.truehorizon.app.ui

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.truehorizon.app.nat.Native
import org.truehorizon.app.world.Geo
import kotlin.math.sqrt
import org.truehorizon.app.world.GroundHooks
import kotlin.math.max
import kotlin.math.min

/**
 * The terrain under the map, in tiles: squares of 256 of the region's samples at one of its eight
 * levels, coloured by height and shaded from the north-west. A tile is painted once, off the main
 * thread, and kept; the view draws the tiles it has, stretched to the zoom of the moment, so a pinch
 * never waits for one. While the tiles of the right level are being painted, those of the levels
 * either side stand in for them. Where a level has no terrain, the finest coarser level that has
 * some paints the tile instead: the reader's own filling-in would show as steps once shaded.
 */

private val water = Color(0xFF0B2244)
/** Where water meets land: a thin lighter line, so a coast reads at a glance. */
private val shore = Color(0xFF1D4878)

// Dark and cool, as the outside view's ground is under a page: deep slate low, paler and greyer
// high but never near white, so white lettering reads over a mountain. The relief's light does
// the drawing, and magenta, green, amber and ice stay the loudest.
private val tints = arrayOf(
    floatArrayOf(0f, 23f, 34f, 37f), floatArrayOf(100f, 27f, 40f, 41f), floatArrayOf(300f, 33f, 47f, 46f), floatArrayOf(600f, 42f, 56f, 54f),
    floatArrayOf(1000f, 55f, 67f, 64f), floatArrayOf(1500f, 71f, 81f, 79f), floatArrayOf(2200f, 88f, 97f, 98f),
    floatArrayOf(3000f, 108f, 116f, 121f), floatArrayOf(4200f, 132f, 140f, 148f),
)

private fun tint(metres: Float, shade: Float): Int {
    var i = 1
    while (i < tints.size - 1 && tints[i][0] < metres) i++
    val lo = tints[i - 1]; val hi = tints[i]
    val t = ((metres - lo[0]) / (hi[0] - lo[0])).coerceIn(0f, 1f)
    val r = ((lo[1] + (hi[1] - lo[1]) * t) * shade).coerceIn(0f, 255f).toInt()
    val g = ((lo[2] + (hi[2] - lo[2]) * t) * shade).coerceIn(0f, 255f).toInt()
    val b = ((lo[3] + (hi[3] - lo[3]) * t) * shade).coerceIn(0f, 255f).toInt()
    return (0xFF shl 24) or (r shl 16) or (g shl 8) or b
}

/**
 * Where the app has terrain: the chunks of each level the phone holds of the panel's store
 * (link/GroundStream.kt), or a region's. A tile of the map is a chunk of the store.
 */
class Coverage {
    /** The phone knows the ground here, at its coarsest level at least. */
    fun has(latitude: Double, longitude: Double): Boolean {
        val span = sampleDeg(TERRAIN_LEVELS - 1) * TILE_SAMPLES
        return holds(TERRAIN_LEVELS - 1, kotlin.math.floor((90 - latitude) / span).toInt(), kotlin.math.floor((longitude + 180) / span).toInt())
    }

    /** The level holds this tile: its heights, or open water. `col` may be past 180°: the tile on the world is looked up. */
    fun holds(level: Int, row: Int, col: Int): Boolean = Native.groundKind(level, row, Geo.chunkCol(level, col)).let { it == 0 || it == 1 }

    /** The tile to paint for a tile of a level: itself, or the one of the finest coarser level that holds it. Null where none does. */
    fun holder(level: Int, row: Int, col: Int): IntArray? {
        var k = level; var r = row; var c = col
        while (!holds(k, r, c)) {
            if (k >= TERRAIN_LEVELS - 1) return null
            k++; r = r shr 1; c = c shr 1
        }
        return intArrayOf(k, r, c)
    }

    companion object {
        fun read(): Coverage? = if (Native.groundTag() != 0 || Native.hasRegion()) Coverage() else null
    }
}

/** One tile: its picture, or none where the app has no terrain. */
class Tile(val level: Int, val row: Int, val col: Int, val image: Bitmap?) {
    private val edges = tileEdges(level, row, col)
    val north = edges[0]; val west = edges[1]; val south = edges[2]; val east = edges[3]
}

/** What the view wants painted, most wanted first: (level, row, col) each. Set by the view as it draws. */
class TileWish(val tiles: List<IntArray>)

/**
 * The tiles a view of `level` wants over a box: each tile of that level, or where the level has
 * no terrain, the coarser tile that holds it; nearest the middle first, then those one level
 * coarser, so a zoom out has them ready.
 */
fun tileWish(cover: Coverage, level: Int, b: DoubleArray, middleLat: Double, middleLon: Double): TileWish {
    val seen = HashSet<Long>()
    val out = ArrayList<IntArray>()
    for (k in intArrayOf(level, level + 1)) {
        if (k >= TERRAIN_LEVELS) break
        val r = tilesFor(k, b[0], b[1], b[2], b[3])
        val span = sampleDeg(k) * TILE_SAMPLES
        val mr = (90 - middleLat) / span; val mc = (middleLon + 180) / span
        val cells = ArrayList<IntArray>()
        for (row in r[0]..r[1]) for (col in r[2]..r[3]) cells.add(intArrayOf(row, col))
        cells.sortBy { (it[0] + .5 - mr) * (it[0] + .5 - mr) + (it[1] + .5 - mc) * (it[1] + .5 - mc) }
        for (c in cells) {
            // A tile of the level looked at that the phone does not have yet is asked of the panel,
            // the nearest the middle first; until it comes, the coarser one that holds it is painted.
            // Its column brought onto the world: a view across 180° has columns past either end.
            val onWorld = Geo.chunkCol(k, c[1])
            if (k == level && Native.groundKind(k, c[0], onWorld) == Native.MISSING) {
                val away = sqrt((c[0] + .5 - mr) * (c[0] + .5 - mr) + (c[1] + .5 - mc) * (c[1] + .5 - mc)) * span * 111_320
                GroundHooks.want?.invoke(Native.key(k, c[0], onWorld), away)
            }
            val t = cover.holder(k, c[0], c[1]) ?: continue
            if (seen.add(tileKey(t[0], t[1], t[2]))) out.add(t)
        }
    }
    return TileWish(out)
}

fun tileKey(level: Int, row: Int, col: Int): Long =
    (level.toLong() shl 56) or ((row.toLong() and 0xFFFFFFF) shl 28) or (col.toLong() and 0xFFFFFFF)

object MapTiles {
    /** Goes up by one each time a tile is ready: the view draws again. */
    var version by mutableIntStateOf(0); private set
    @Volatile var wish: TileWish? = null
    private const val KEEP = 120
    private val cache = object : LinkedHashMap<Long, Tile>(160, .75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<Long, Tile>?) = size > KEEP
    }
    private var serial = -1
    private val paint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val rect = RectF()

    fun get(level: Int, row: Int, col: Int): Tile? = synchronized(cache) { cache[tileKey(level, row, col)] }

    /** Forgets every tile: other terrain was loaded. */
    fun forget(newSerial: Int) {
        synchronized(cache) { cache.clear() }
        serial = newSerial
        version++
    }
    fun serial() = serial

    /**
     * Draws the tiles kept that fall in the frame: the other levels first, coarse to fine, then the
     * wanted level over them. On an Android canvas already turned to the map's `up`.
     */
    fun draw(canvas: Canvas, f: MapFrame, want: Int) {
        val b = f.bounds(.05f)
        val all = synchronized(cache) { cache.values.toList() }
        val shown = all.filter {
            it.image != null && it.level >= want - 2 && it.south < b[2] && it.north > b[0] && it.west < b[3] && it.east > b[1]
        }.sortedWith(compareBy<Tile> { it.level == want }.thenByDescending { it.level })
        for (t in shown) {
            val left = f.ox + f.ppn * f.eastNm(t.west); val right = f.ox + f.ppn * f.eastNm(t.east)
            val top = f.oy - f.ppn * f.northNm(t.north); val bottom = f.oy - f.ppn * f.northNm(t.south)
            rect.set(left, top, right, bottom)
            canvas.drawBitmap(t.image!!, null, rect, paint)
        }
    }

    /** The next tile the view wants and does not have: (level, row, col), or null. */
    private fun next(): IntArray? = wish?.tiles?.firstOrNull { get(it[0], it[1], it[2]) == null }

    /** Paints the tiles wanted, one at a time, and returns when there is none left to paint. */
    suspend fun paintWanted(cover: Coverage?, terrainSerial: Int) {
        if (serial != terrainSerial) forget(terrainSerial)
        if (cover == null) return
        var painted = 0
        while (painted < 6) {
            val want = next() ?: return
            val tile = withContext(Dispatchers.Default) { paintTile(want[0], want[1], want[2], cover) }
            if (serial != terrainSerial) return
            synchronized(cache) { cache[tileKey(tile.level, tile.row, tile.col)] = tile }
            painted++
            version++
        }
    }
}

/**
 * Off the main thread: one tile. Clear where the app has no terrain; no picture at all when none of it is covered.
 *
 * The relief is shaded by how squarely the ground faces a light in the north-west, half way up the sky,
 * as a chart's is, with the slope taken over the eight samples round each one: a ridge that runs across
 * the grid is a line and not a staircase, and steep ground keeps its shape instead of going to two flat
 * tones. A tile with a shore in it is painted at twice the samples: the land's colours run into one
 * another, and the shore is drawn where the water round a point crosses half, so a coast is a smooth
 * line whatever the zoom.
 */
private fun paintTile(level: Int, row: Int, col: Int, cover: Coverage): Tile {
    val n = TILE_SAMPLES
    if (!cover.holds(level, row, col)) return Tile(level, row, col, null)
    val d = sampleDeg(level)
    // Two samples more on each side: one for the shading at the edges, one more for the water round the edge's samples.
    val pad = 2
    val m = n + 2 * pad
    val heights = ShortArray(m * m)
    Native.heights(level, row * n - pad, col * n - pad, m, 1, heights, null)
    val north = 90 - row.toDouble() * n * d
    val cosLat = kotlin.math.cos(Math.toRadians(north - n * d / 2)).coerceAtLeast(.05)
    val metresNorth = (d * 60 * 1852).toFloat(); val metresEast = (metresNorth * cosLat).toFloat()
    val relief = 1.5f * (1 + .2f * level)
    val even = 1.inv()
    // Each sample's own colour as land (the tile's, and one ring round it), and whether it is water.
    val land = IntArray(m * m)
    var wetCount = 0
    for (i in 1 until m - 1) for (j in 1 until m - 1) {
        val at = i * m + j
        val v = heights[at].toInt()
        if (v and 1 != 0) wetCount++
        val e = heights[at + 1].toInt() and even; val w = heights[at - 1].toInt() and even
        val up = heights[at - m].toInt() and even; val down = heights[at + m].toInt() and even
        val ne = heights[at - m + 1].toInt() and even; val nw = heights[at - m - 1].toInt() and even
        val se = heights[at + m + 1].toInt() and even; val sw = heights[at + m - 1].toInt() and even
        val east = relief * ((ne + 2 * e + se) - (nw + 2 * w + sw)) / (8 * metresEast)
        val northward = relief * ((nw + 2 * up + ne) - (sw + 2 * down + se)) / (8 * metresNorth)
        // Against level ground's 1: a slope is as bright as it faces the light and no brighter (never near
        // white: lettering reads over a mountain), and a shaded one darkens by degrees to the one turned away.
        val facing = ((1 + .707f * (east - northward)) / kotlin.math.sqrt(1 + east * east + northward * northward)).coerceAtLeast(0f)
        val away = (1 - facing).coerceAtLeast(0f)
        land[at] = tint((v and even).toFloat(), if (facing >= 1) 1 + (facing - 1) else 1 - .4f * away * (2 - away))
    }
    if (wetCount == 0) {
        val pixels = IntArray(n * n)
        for (i in 0 until n) System.arraycopy(land, (i + pad) * m + pad, pixels, i * n, n)
        return Tile(level, row, col, Bitmap.createBitmap(pixels, n, n, Bitmap.Config.ARGB_8888).also { it.prepareToDraw() })
    }
    val sea = water.toArgb(); val coast = shore.toArgb()
    if (wetCount == (m - 2) * (m - 2)) {
        val pixels = IntArray(n * n); pixels.fill(sea)
        return Tile(level, row, col, Bitmap.createBitmap(pixels, n, n, Bitmap.Config.ARGB_8888).also { it.prepareToDraw() })
    }
    // How much water is round each sample: itself, its four neighbours and its four corners, the nearer the heavier.
    val wet = FloatArray(m * m)
    for (at in 0 until m * m) if (heights[at].toInt() and 1 != 0) wet[at] = 1f
    val round = FloatArray(m * m)
    for (i in 1 until m - 1) for (j in 1 until m - 1) {
        val c = i * m + j
        round[c] = (4 * wet[c] + 2 * (wet[c - 1] + wet[c + 1] + wet[c - m] + wet[c + m]) + wet[c - m - 1] + wet[c - m + 1] + wet[c + m - 1] + wet[c + m + 1]) / 16f
    }
    val fine = 2
    val size = n * fine
    val pixels = IntArray(size * size)
    val seaR = (sea shr 16) and 0xff; val seaG = (sea shr 8) and 0xff; val seaB = sea and 0xff
    val coastR = (coast shr 16) and 0xff; val coastG = (coast shr 8) and 0xff; val coastB = coast and 0xff
    for (a in 0 until size) {
        // Where this pixel's middle is among the samples' middles (the tile's first sample is `pad`).
        val y = (a + .5f) / fine - .5f + pad
        val i0 = y.toInt(); val fy = y - i0
        for (b in 0 until size) {
            val x = (b + .5f) / fine - .5f + pad
            val j0 = x.toInt(); val fx = x - j0
            val c00 = i0 * m + j0; val c01 = c00 + 1; val c10 = c00 + m; val c11 = c10 + 1
            val w00 = (1 - fx) * (1 - fy); val w01 = fx * (1 - fy); val w10 = (1 - fx) * fy; val w11 = fx * fy
            val l00 = land[c00]; val l01 = land[c01]; val l10 = land[c10]; val l11 = land[c11]
            var r = ((l00 shr 16) and 0xff) * w00 + ((l01 shr 16) and 0xff) * w01 + ((l10 shr 16) and 0xff) * w10 + ((l11 shr 16) and 0xff) * w11
            var g = ((l00 shr 8) and 0xff) * w00 + ((l01 shr 8) and 0xff) * w01 + ((l10 shr 8) and 0xff) * w10 + ((l11 shr 8) and 0xff) * w11
            var bl = (l00 and 0xff) * w00 + (l01 and 0xff) * w01 + (l10 and 0xff) * w10 + (l11 and 0xff) * w11
            // A pond of one sample has too little water round it to pass half: it is kept by its own sample.
            val wetHere = max(round[c00] * w00 + round[c01] * w01 + round[c10] * w10 + round[c11] * w11,
                .68f * (wet[c00] * w00 + wet[c01] * w01 + wet[c10] * w10 + wet[c11] * w11))
            if (wetHere > .3f) {
                // Water from where half of what is round the point is water, over a soft edge; just inside it, the shore's line.
                val t = ((wetHere - .44f) / .12f).coerceIn(0f, 1f)
                val inWater = t * t * (3 - 2 * t)
                val line = (1 - kotlin.math.abs(wetHere - .60f) / .12f).coerceIn(0f, 1f) * .8f
                val wr = seaR + (coastR - seaR) * line; val wg = seaG + (coastG - seaG) * line; val wb = seaB + (coastB - seaB) * line
                r += (wr - r) * inWater; g += (wg - g) * inWater; bl += (wb - bl) * inWater
            }
            pixels[a * size + b] = (0xFF shl 24) or (r.toInt() shl 16) or (g.toInt() shl 8) or bl.toInt()
        }
    }
    val image = Bitmap.createBitmap(pixels, size, size, Bitmap.Config.ARGB_8888)
    image.prepareToDraw()
    return Tile(level, row, col, image)
}
