package org.truehorizon.app.ui

import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.sin

/**
 * The map's arithmetic, with nothing of Android in it: where a place is on the screen and back,
 * what the ring and the scale say, and which of the terrain's levels and tiles a view needs.
 */

/** Arc-seconds between the finest terrain samples: the region reader's own figure. */
const val BASE_ARCSEC = 3.0
/** Samples along each side of a terrain tile: the region store's own chunk. */
const val TILE_SAMPLES = 256
/** The terrain store's levels: each has samples twice as far apart as the one before. */
const val TERRAIN_LEVELS = 8

/** Degrees between two samples at a level. */
fun sampleDeg(level: Int): Double = BASE_ARCSEC / 3600 * (1 shl level)

/**
 * How the map is drawn this moment. The place at (latitude, longitude) is at the anchor (ox, oy);
 * `ppn` is pixels to a nautical mile, and `up` the true direction at the top of the screen.
 * A small area is drawn flat, east and north in miles from the anchor's place.
 */
class MapFrame(val width: Float, val height: Float, val ox: Float, val oy: Float, val ppn: Float, val up: Float,
               val latitude: Double, val longitude: Double) {
    val cosLat: Double = cos(Math.toRadians(latitude)).coerceAtLeast(.05)
    val cu: Float = cos(Math.toRadians(up.toDouble())).toFloat()
    val su: Float = sin(Math.toRadians(up.toDouble())).toFloat()

    fun eastNm(longitude: Double): Float = ((longitude - this.longitude) * 60 * cosLat).toFloat()
    fun northNm(latitude: Double): Float = ((latitude - this.latitude) * 60).toFloat()
    fun x(eastNm: Float, northNm: Float): Float = ox + ppn * (eastNm * cu - northNm * su)
    fun y(eastNm: Float, northNm: Float): Float = oy - ppn * (eastNm * su + northNm * cu)

    /** Miles east of the anchor's place, of a point on the screen. */
    fun eastOf(x: Float, y: Float): Float { val a = (x - ox) / ppn; val b = (oy - y) / ppn; return a * cu + b * su }
    /** Miles north of it. */
    fun northOf(x: Float, y: Float): Float { val a = (x - ox) / ppn; val b = (oy - y) / ppn; return -a * su + b * cu }
    fun latitudeAt(x: Float, y: Float): Double = latitude + northOf(x, y) / 60.0
    fun longitudeAt(x: Float, y: Float): Double = longitude + eastOf(x, y) / (60.0 * cosLat)

    /** The least box of latitude and longitude that holds the whole screen and `margin` of it more each way: south, west, north, east. */
    fun bounds(margin: Float = 0f): DoubleArray {
        val mx = width * margin; val my = height * margin
        val xs = floatArrayOf(-mx, width + mx, width + mx, -mx); val ys = floatArrayOf(-my, -my, height + my, height + my)
        var s = 90.0; var n = -90.0; var w = 180.0; var e = -180.0
        for (i in 0 until 4) {
            val lat = latitudeAt(xs[i], ys[i]); val lon = longitudeAt(xs[i], ys[i])
            s = minOf(s, lat); n = maxOf(n, lat); w = minOf(w, lon); e = maxOf(e, lon)
        }
        return doubleArrayOf(s.coerceAtLeast(-89.9), w, n.coerceAtMost(89.9), e)
    }

    /**
     * Where the anchor's place must move for a zoom by `factor` about the point (fx, fy) to leave
     * the place under that point where it is: (north, east) in miles.
     */
    fun shiftForZoom(factor: Float, fx: Float, fy: Float): FloatArray {
        val k = 1 - 1 / factor
        return floatArrayOf(northOf(fx, fy) * k, eastOf(fx, fy) * k)
    }

    /** Where the anchor's place must move for the map to follow a finger that moved by (dx, dy): (north, east) in miles. */
    fun shiftForDrag(dx: Float, dy: Float): FloatArray {
        val a = -dx / ppn; val b = dy / ppn
        return floatArrayOf(-a * su + b * cu, a * cu + b * su)
    }
}

/** The steps a ring or the scale may show, in NM: plain round figures. */
private val roundNm = floatArrayOf(.25f, .5f, 1f, 2f, 5f, 10f, 20f, 50f, 100f, 200f, 500f)

/** The largest round figure whose length on the screen is at most `px`; the least of them if none fits. */
fun roundDistance(ppn: Float, px: Float): Float {
    var best = roundNm[0]
    for (v in roundNm) if (v * ppn <= px) best = v
    return best
}

/** "0.5 NM", "10 NM". */
fun distanceWords(nm: Float): String = if (nm < 1) "${if (nm == .25f) "0.25" else "0.5"} NM" else "${nm.toInt()} NM"

/** The finest terrain level whose samples are at least a pixel apart east to west, where the map is drawn. */
fun tileLevel(ppn: Float, cosLat: Double): Int {
    var k = 0
    while (k < TERRAIN_LEVELS - 1 && ppn * sampleDeg(k) * 60 * cosLat < 1) k++
    return k
}

/** The tiles of a level that hold a box of latitude and longitude: first row, last row, first column, last column. */
fun tilesFor(level: Int, south: Double, west: Double, north: Double, east: Double): IntArray {
    val d = sampleDeg(level)
    val span = TILE_SAMPLES
    val r0 = floor(floor((90 - north) / d) / span).toInt(); val r1 = floor(ceil((90 - south) / d) / span).toInt()
    val c0 = floor(floor((west + 180) / d) / span).toInt(); val c1 = floor(ceil((east + 180) / d) / span).toInt()
    return intArrayOf(r0, r1, c0, c1)
}

/** The edges of a tile in degrees: north, west, south, east. Each sample is a pixel centred on its place. */
fun tileEdges(level: Int, row: Int, col: Int): DoubleArray {
    val d = sampleDeg(level)
    val north = 90 - row.toDouble() * TILE_SAMPLES * d + d / 2
    val west = col.toDouble() * TILE_SAMPLES * d - 180 - d / 2
    return doubleArrayOf(north, west, north - TILE_SAMPLES * d, west + TILE_SAMPLES * d)
}

/**
 * The next minute of the flight as the panel's terrain look-ahead flies it: a point a second along
 * the track, turning at the present rate, at most 3° a second and a quarter turn in all. East and
 * north in miles from the aircraft, 61 points.
 */
fun minuteAhead(trackDeg: Float, groundspeedKt: Float, turnDegPerSec: Float): FloatArray {
    val out = FloatArray(122)
    val rate = if (turnDegPerSec.isFinite()) turnDegPerSec.coerceIn(-3f, 3f) else 0f
    var e = 0.0; var n = 0.0; var t = trackDeg.toDouble(); var turned = 0.0
    val step = groundspeedKt / 3600.0
    for (i in 1..60) {
        if (abs(turned) < 90) { t += rate; turned += rate }
        e += step * sin(Math.toRadians(t)); n += step * cos(Math.toRadians(t))
        out[2 * i] = e.toFloat(); out[2 * i + 1] = n.toFloat()
    }
    return out
}
