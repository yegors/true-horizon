package org.truehorizon.app.ui

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.hypot

/** The map's arithmetic: a place goes to the screen and back, a pinch keeps what is under the fingers, the tiles hold the view. */
class MapGeometryTest {
    private fun frame(up: Float, latitude: Double = 47.5, longitude: Double = -122.3, ppn: Float = 34f) =
        MapFrame(2200f, 800f, 1100f, 512f, ppn, up, latitude, longitude)

    @Test
    fun aPlaceGoesToTheScreenAndBack() {
        for (up in floatArrayOf(0f, 37f, 148.5f, 270f)) {
            val f = frame(up)
            for ((x, y) in listOf(0f to 0f, 1700f to 90f, 300f to 760f, 1100f to 512f)) {
                val lat = f.latitudeAt(x, y); val lon = f.longitudeAt(x, y)
                val e = f.eastNm(lon); val n = f.northNm(lat)
                assertEquals("x at up $up", x, f.x(e, n), .01f)
                assertEquals("y at up $up", y, f.y(e, n), .01f)
            }
        }
    }

    @Test
    fun trackUpPutsTheTrackAtTheTop() {
        // Flying east with track up, a place a mile east is straight above the anchor.
        val f = frame(90f)
        assertEquals(f.ox, f.x(1f, 0f), .01f)
        assertEquals(f.oy - f.ppn, f.y(1f, 0f), .01f)
        // North is then to the left.
        assertEquals(f.ox - f.ppn, f.x(0f, 1f), .01f)
    }

    @Test
    fun aPinchKeepsThePlaceUnderTheFingers() {
        for (up in floatArrayOf(0f, 63f, 200f)) {
            val f = frame(up)
            val fx = 1500f; val fy = 200f
            val lat = f.latitudeAt(fx, fy); val lon = f.longitudeAt(fx, fy)
            val factor = 1.7f
            val s = f.shiftForZoom(factor, fx, fy)
            val g = MapFrame(f.width, f.height, f.ox, f.oy, f.ppn * factor, up, f.latitude + s[0] / 60.0, f.longitude + s[1] / (60.0 * f.cosLat))
            val e = g.eastNm(lon); val n = g.northNm(lat)
            assertEquals("x at up $up", fx, g.x(e, n), .5f)
            assertEquals("y at up $up", fy, g.y(e, n), .5f)
        }
    }

    @Test
    fun aDragMovesThePlaceWithTheFinger() {
        val f = frame(120f)
        val x0 = 700f; val y0 = 300f; val dx = 180f; val dy = -95f
        val lat = f.latitudeAt(x0, y0); val lon = f.longitudeAt(x0, y0)
        val s = f.shiftForDrag(dx, dy)
        val g = MapFrame(f.width, f.height, f.ox, f.oy, f.ppn, f.up, f.latitude + s[0] / 60.0, f.longitude + s[1] / (60.0 * f.cosLat))
        // Within a pixel: the new frame is drawn flat about its own middle, whose latitude has moved.
        assertEquals(x0 + dx, g.x(g.eastNm(lon), g.northNm(lat)), 1f)
        assertEquals(y0 + dy, g.y(g.eastNm(lon), g.northNm(lat)), 1f)
    }

    @Test
    fun theRingAndTheScaleAreRoundFigures() {
        assertEquals(10f, roundDistance(34f, 400f), 0f)
        assertEquals(5f, roundDistance(34f, 339f), 0f)
        assertEquals(.25f, roundDistance(34f, 2f), 0f)
        assertEquals("0.5 NM", distanceWords(.5f))
        assertEquals("20 NM", distanceWords(20f))
    }

    @Test
    fun theLevelHasSamplesAboutAPixelApart() {
        for (ppn in floatArrayOf(2f, 10f, 34f, 200f, 560f)) {
            val k = tileLevel(ppn, .68)
            val px = ppn * sampleDeg(k) * 60 * .68
            if (k in 1 until TERRAIN_LEVELS - 1) assertTrue("level $k at $ppn: $px px", px >= 1 && px < 2)
            if (k == 0) assertTrue(px >= 1)
        }
    }

    @Test
    fun theTilesHoldTheView() {
        val f = frame(33f)
        val b = f.bounds(.1f)
        for (k in 0 until TERRAIN_LEVELS) {
            val r = tilesFor(k, b[0], b[1], b[2], b[3])
            val north = tileEdges(k, r[0], r[2])[0]; val west = tileEdges(k, r[0], r[2])[1]
            val south = tileEdges(k, r[1], r[3])[2]; val east = tileEdges(k, r[1], r[3])[3]
            assertTrue("level $k", north >= b[2] && south <= b[0] && west <= b[1] && east >= b[3])
        }
    }

    @Test
    fun theMinuteAheadTurnsAQuarterAtMost() {
        val straight = minuteAhead(0f, 120f, 0f)
        assertEquals(2f, straight[121], .001f)  // 120 kt for a minute, due north.
        assertEquals(0f, straight[120], .001f)
        val turning = minuteAhead(0f, 120f, 9f)  // Held to 3° a second, and 90° in all.
        val e = turning[120]; val n = turning[121]
        assertTrue("turned right", e > 1f && n > .3f)
        // The last steps run due east.
        assertEquals(turning[119], n, .001f)
        assertTrue(hypot(turning[120] - turning[118], turning[121] - turning[119]) > .03f)
    }
}
