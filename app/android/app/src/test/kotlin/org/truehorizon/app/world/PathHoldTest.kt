package org.truehorizon.app.world

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.truehorizon.app.link.Path
import org.truehorizon.app.link.PathShape
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * The path held between the panel's messages: flown through at the display's own rate, its gates stay where they
 * are in the world while the panel sends it again and again from farther on, and a path built again fades in.
 */
class PathHoldTest {
    /** A path as the panel flies it: straight on 140 degrees, then a gentle turn right, a point every 90 m. */
    private class Flown {
        val e = DoubleArray(240); val n = DoubleArray(240); val s = DoubleArray(240); val track = DoubleArray(240)
        init {
            var t = 140.0; var x = 0.0; var y = 0.0
            for (i in 0 until 240) {
                e[i] = x; n[i] = y; s[i] = i * 90.0; track[i] = t
                if (i > 30) t += 2.0
                x += 90 * sin(t * PI / 180); y += 90 * cos(t * PI / 180)
            }
        }
        fun at(d: Double, out: DoubleArray) {
            val i = (d / 90).toInt().coerceIn(0, 238); val u = d / 90 - i
            out[0] = e[i] + (e[i + 1] - e[i]) * u; out[1] = n[i] + (n[i + 1] - n[i]) * u
        }
    }

    /** The panel's message at `along` metres flown: from the aircraft there, its first point three behind its nearest. */
    private fun message(p: Path, f: Flown, along: Double, ms: Long, born: Long, plane: DoubleArray, fixOff: Double) {
        val idx = (along / 90).roundToInt()
        val first = maxOf(0, idx - 3)
        p.panelMs = ms; p.bornMs = born; p.shape = PathShape.Tunnel
        p.halfM = 67f; p.gapM = 370.4f; p.startM = f.s[first].toFloat(); p.originAltFt = 3000f
        // The origin: where the aircraft is, as the fix moved on gives it (a few centimetres off), moved to its own
        // half metre as the points are rounded (PhoneLink.h, fillPath); to a centimetre, as 1e-7 degree is.
        val e2 = (plane[0] * 2).roundToInt(); val n2 = (plane[1] * 2).roundToInt()
        p.originLatitude = ((n2 / 2.0 - fixOff) * 100).roundToInt(); p.originLongitude = ((e2 / 2.0 + fixOff) * 100).roundToInt()
        var k = 0
        for (i in first until 240) {
            if (k >= 64 || f.s[i] > f.s[idx] + 4074 + 100) break
            val q = p.points[k++]
            q.east = (f.e[i] * 2).roundToInt() - e2; q.north = (f.n[i] * 2).roundToInt() - n2
            q.up = 0; q.track = (f.track[i] * 100).roundToInt() % 36000
        }
        p.count = k
    }

    @Test
    fun gatesStayWhereTheyAreAsThePathIsSentAgain() {
        val f = Flown()
        val hold = PathHold()
        val p = Path()
        val plane = DoubleArray(2); val eye = DoubleArray(2)
        val speed = 60.0  // m/s
        val dt = 1f / 60
        val gap = 370.4f
        val seen = HashMap<Int, DoubleArray>()        // Each gate's place in the world when first seen.
        val last = HashMap<Int, DoubleArray>()
        var worst = 0.0; var worstStep = 0.0
        val r = FloatArray(4)
        var nextMessage = 0.0
        for (frame in 0 until 60 * 40) {
            val t = frame * dt.toDouble()
            val along = 200 + speed * t
            f.at(along, plane)
            if (t >= nextMessage) {
                nextMessage += .5
                // The panel's frames and the fix's rounding: a few centimetres one way or the other each time.
                message(p, f, along, (t * 1000).toLong(), 1000L, plane, .03 * sin(frame * 1.7))
            }
            // The eye: where the display has the aircraft now.
            f.at(along, eye)
            val origin = { it: Path, out: FloatArray ->
                out[0] = (it.originLongitude / 100.0 - eye[0]).toFloat(); out[1] = 0f; out[2] = -(it.originLatitude / 100.0 - eye[1]).toFloat()
            }
            hold.frame(p, 3000f, dt, origin)
            assertTrue(hold.place(hold.held, 3000f, origin))
            val h = hold.held
            assertEquals("the eye's place along the path", along, h.here.toDouble(), 1.0)
            var at = h.firstFrame(gap)
            while (at <= h.here + 3950f && h.along(at, r)) {
                val key = (at / gap).roundToInt()
                val w = doubleArrayOf(eye[0] + r[0], eye[1] - r[2])
                val first = seen.getOrPut(key) { w }
                worst = maxOf(worst, hypot(w[0] - first[0], w[1] - first[1]))
                last[key]?.let { worstStep = maxOf(worstStep, hypot(w[0] - it[0], w[1] - it[1])) }
                last[key] = w
                at += gap
            }
        }
        assertTrue("gates seen: ${seen.size}", seen.size > 15)
        assertTrue("a gate moved $worst m in the world", worst < .2)
        assertTrue("a gate stepped $worstStep m in a frame", worstStep < .01)
    }

    @Test
    fun aPathBuiltAgainGrowsInOverTheOld() {
        val f = Flown()
        val hold = PathHold()
        val p = Path()
        val plane = DoubleArray(2)
        f.at(500.0, plane)
        val origin = { it: Path, out: FloatArray ->
            out[0] = (it.originLongitude / 100.0 - plane[0]).toFloat(); out[1] = 0f; out[2] = -(it.originLatitude / 100.0 - plane[1]).toFloat()
        }
        message(p, f, 500.0, 1000, 1000L, plane, 0.0)
        for (i in 0 until 60) hold.frame(p, 3000f, 1f / 60, origin)
        assertEquals(1f, hold.grow, 1e-3f)
        message(p, f, 500.0, 2000, 2000L, plane, 0.0)
        hold.frame(p, 3000f, 1f / 60, origin)
        assertEquals(0f, hold.grow, 1e-3f)
        assertEquals(1f, hold.goneFade, 1e-3f)
        assertEquals(1000L, hold.gone.path.bornMs)
        for (i in 0 until 24) hold.frame(p, 3000f, 1f / 60, origin)
        assertTrue(abs(hold.grow - .5f) < .02f && abs(hold.goneFade - .5f) < .02f)
    }
}
