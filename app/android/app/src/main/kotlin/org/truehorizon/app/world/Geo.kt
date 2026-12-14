package org.truehorizon.app.world

import kotlin.math.asin
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Where things are. The outside view is drawn on a round Earth: every point is placed from its
 * latitude, longitude and height, so far ground sits below the horizon by as much as it really
 * does. Positions are kept relative to an anchor on the ground near the aircraft, in metres
 * along the anchor's east, up and south (the renderer's x, y and z).
 */
object Geo {
    const val RADIUS = 6371008.8
    const val FOOT = 0.3048
    const val NM = 1852.0

    /**
     * The column of a chunk of the terrain store (256 samples a side; level k has a sample every
     * 3 * 2^k arc-seconds, counted east from 180° W) brought onto the world. Past 180° the columns go
     * on, beyond the store's own; this is the chunk that holds the column's first sample, wrapped. A
     * column is wrapped by its samples, not by whole chunks, as 360° is not a whole number of chunks
     * (1687.5 at level 0) but is of samples, as the phone's cache wraps them (GroundCache.h).
     */
    fun chunkCol(level: Int, col: Int): Int {
        val around = 1296000L / (3L shl level)  // Samples around the world.
        return ((col.toLong() * 256).mod(around) / 256).toInt()
    }

    /** The Sun's direction at a time and place: `out` is (east, up, south), a unit vector. Returns its elevation in degrees. */
    fun sun(year: Int, month: Int, day: Int, utcSeconds: Double, latitude: Double, longitude: Double, out: FloatArray): Double {
        // Days since J2000 (the usual low-precision formulae; good to a fraction of a degree).
        val a = (14 - month) / 12
        val y = year + 4800 - a
        val m = month + 12 * a - 3
        val jdn = day + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045
        val d = jdn - 2451545.0 + (utcSeconds - 43200.0) / 86400.0
        val g = Math.toRadians((357.529 + 0.98560028 * d) % 360.0)
        val q = (280.459 + 0.98564736 * d) % 360.0
        val l = Math.toRadians(q + 1.915 * sin(g) + 0.020 * sin(2 * g))
        val e = Math.toRadians(23.439 - 0.00000036 * d)
        val ra = atan2(cos(e) * sin(l), cos(l))
        val dec = asin(sin(e) * sin(l))
        val gmst = (18.697374558 + 24.06570982441908 * d) % 24.0
        val hourAngle = Math.toRadians(gmst * 15.0 + longitude) - ra
        val lat = Math.toRadians(latitude)
        val up = sin(lat) * sin(dec) + cos(lat) * cos(dec) * cos(hourAngle)
        val east = -cos(dec) * sin(hourAngle)
        val north = cos(lat) * sin(dec) - sin(lat) * cos(dec) * cos(hourAngle)
        out[0] = east.toFloat(); out[1] = up.toFloat(); out[2] = (-north).toFloat()
        return Math.toDegrees(asin(up.coerceIn(-1.0, 1.0)))
    }

    /**
     * The Moon's direction at a time and place, as it is seen from the ground: `out` is (east, up,
     * south), a unit vector. Returns its height in degrees. The usual short series (the six largest
     * terms of its longitude, the four largest of its latitude): good to about a quarter of a degree,
     * half the Moon's own width. Checked against the solar eclipses of 2017 and 2024, where it must
     * stand on the Sun.
     */
    fun moon(year: Int, month: Int, day: Int, utcSeconds: Double, latitude: Double, longitude: Double, out: FloatArray): Double {
        val a = (14 - month) / 12
        val y = year + 4800 - a
        val m = month + 12 * a - 3
        val jdn = day + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045
        val d = jdn - 2451545.0 + (utcSeconds - 43200.0) / 86400.0
        val mean = Math.toRadians(218.316 + 13.176396 * d)
        val anomaly = Math.toRadians(134.963 + 13.064993 * d)
        val node = Math.toRadians(93.272 + 13.229350 * d)
        val fromSun = Math.toRadians(297.850 + 12.190749 * d)
        val sunAnomaly = Math.toRadians(357.529 + 0.98560028 * d)
        val lon = mean + Math.toRadians(6.289 * sin(anomaly) + 1.274 * sin(2 * fromSun - anomaly) + 0.658 * sin(2 * fromSun) +
            0.214 * sin(2 * anomaly) - 0.186 * sin(sunAnomaly) - 0.114 * sin(2 * node))
        val lat = Math.toRadians(5.128 * sin(node) + 0.281 * sin(anomaly + node) + 0.278 * sin(anomaly - node) + 0.173 * sin(2 * fromSun - node))
        val km = 385001.0 - 20905.0 * cos(anomaly)
        val e = Math.toRadians(23.439 - 0.00000036 * d)
        val x = cos(lat) * cos(lon)
        val yy = cos(e) * cos(lat) * sin(lon) - sin(e) * sin(lat)
        val z = sin(e) * cos(lat) * sin(lon) + cos(e) * sin(lat)
        val ra = atan2(yy, x)
        val dec = asin(z.coerceIn(-1.0, 1.0))
        val gmst = (18.697374558 + 24.06570982441908 * d) % 24.0
        val hourAngle = Math.toRadians(gmst * 15.0 + longitude) - ra
        val here = Math.toRadians(latitude)
        // From the Earth's centre, then from the ground: the Moon is near enough for that to move it by up to a degree.
        val east = -cos(dec) * sin(hourAngle) * km
        val up = (sin(here) * sin(dec) + cos(here) * cos(dec) * cos(hourAngle)) * km - RADIUS / 1000.0
        val north = (cos(here) * sin(dec) - sin(here) * cos(dec) * cos(hourAngle)) * km
        val length = sqrt(east * east + up * up + north * north)
        out[0] = (east / length).toFloat(); out[1] = (up / length).toFloat(); out[2] = (-north / length).toFloat()
        return Math.toDegrees(asin((up / length).coerceIn(-1.0, 1.0)))
    }

    fun wrap360(v: Float): Float = v - 360f * floor(v / 360f)
    fun wrap180(v: Float): Float = v - 360f * floor((v + 180f) / 360f)

    /** Great-circle distance in metres. */
    fun distance(lat0: Double, lon0: Double, lat1: Double, lon1: Double): Double {
        val a = Math.toRadians(lat0); val b = Math.toRadians(lat1)
        val dl = Math.toRadians(lon1 - lon0)
        val s = sin((b - a) / 2); val t = sin(dl / 2)
        return 2 * RADIUS * asin(sqrt((s * s + cos(a) * cos(b) * t * t).coerceIn(0.0, 1.0)))
    }
}

/** The ground point the scene is laid out around. */
class Anchor(val latitude: Double, val longitude: Double) {
    private val sinLat = sin(Math.toRadians(latitude)); private val cosLat = cos(Math.toRadians(latitude))
    private val sinLon = sin(Math.toRadians(longitude)); private val cosLon = cos(Math.toRadians(longitude))
    // Its own east, north and up, as directions from the Earth's centre.
    private val ex = -sinLon; private val ey = cosLon
    private val nx = -sinLat * cosLon; private val ny = -sinLat * sinLon; private val nz = cosLat
    private val ux = cosLat * cosLon; private val uy = cosLat * sinLon; private val uz = sinLat

    /** A point's place: (east, up, south) of the anchor, in metres. `height` is above the geoid. */
    fun place(latitude: Double, longitude: Double, height: Double, out: DoubleArray, at: Int = 0) {
        val lat = Math.toRadians(latitude); val lon = Math.toRadians(longitude)
        place(sin(lat), cos(lat), sin(lon), cos(lon), height, out, at)
    }

    /** The same with the angles' sines and cosines already worked out: a grid has few of each. */
    fun place(sinLat: Double, cosLat: Double, sinLon: Double, cosLon: Double, height: Double, out: DoubleArray, at: Int) {
        val r = Geo.RADIUS + height
        val x = r * cosLat * cosLon - Geo.RADIUS * ux
        val y = r * cosLat * sinLon - Geo.RADIUS * uy
        val z = r * sinLat - Geo.RADIUS * uz
        out[at] = x * ex + y * ey
        out[at + 1] = x * ux + y * uy + z * uz
        out[at + 2] = -(x * nx + y * ny + z * nz)
    }

    /**
     * The east, up and south of another place, as directions in the anchor's frame: the nine
     * numbers of the turn from the anchor's frame to that place's own (rows east, up, south).
     */
    fun frame(latitude: Double, longitude: Double, out: DoubleArray) {
        val lat = Math.toRadians(latitude); val lon = Math.toRadians(longitude)
        val sl = sin(lat); val cl = cos(lat); val so = sin(lon); val co = cos(lon)
        direction(-so, co, 0.0, out, 0)
        direction(cl * co, cl * so, sl, out, 3)
        direction(sl * co, sl * so, -cl, out, 6)
    }

    private fun direction(x: Double, y: Double, z: Double, out: DoubleArray, at: Int) {
        out[at] = x * ex + y * ey
        out[at + 1] = x * ux + y * uy + z * uz
        out[at + 2] = -(x * nx + y * ny + z * nz)
    }
}
