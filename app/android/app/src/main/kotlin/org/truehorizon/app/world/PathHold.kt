package org.truehorizon.app.world

import org.truehorizon.app.link.Path
import org.truehorizon.app.link.PathShape
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min

/**
 * The flight director's path as the display holds it between messages, and where its points are in the eye's
 * frame (east, up, south of the eye) each frame.
 *
 * The panel sends the path twice a second, its points measured from where the aircraft is then. The display
 * keeps the last message and places it each frame from where the eye is now, so the path is fixed in the world
 * and moves exactly as the ground does. Each part of it that repeats (a gate, a post, a rung) is at a whole
 * number of the path's gap along it, counted from the panel's own distance at the first point, so a message sent
 * again, with its first point farther on, puts each where the last put it. What the link's half-metre steps still
 * move it by is taken out over a moment. A path built again fades out where it was while the new one grows in.
 */
class PathHold {
    /** One message held, and where its points are this frame. */
    class Held {
        val path = Path()
        /** What a message sent again moved the points by, taken out over a moment: metres, in the eye's frame. */
        var offX = 0f; var offY = 0f; var offZ = 0f
        val x = FloatArray(64); val y = FloatArray(64); val z = FloatArray(64)
        /** Metres along the path, from the panel's own distance at the first point. */
        val s = FloatArray(64)
        /** The path's direction at each point, true, in radians. */
        val track = FloatArray(64)
        var n = 0
        /** The origin's height in the eye's frame, the eye's own height above the geoid less the origin's. */
        var oy = 0f
        /** How far along the path the eye is. */
        var here = 0f
        /**
         * Added to the panel's distance at the first point: so that a point the last message also had keeps the
         * distance it had there. Counted afresh from each message, the rounding of the points between would move
         * every gate a little each time.
         */
        var sShift = 0f
        /** The piece of the path the last along() found the place on, and how far along that piece. */
        var alongJ = 0; var alongU = 0f

        /**
         * The points in the eye's frame, from the origin's place in it (`ox`, `oy`, `oz`) and the altimeter now;
         * and how far along the path the eye is. False when there is nothing to place.
         */
        fun place(ox0: Float, oy0: Float, oz0: Float, altFt: Float): Boolean {
            n = min(path.count, 64)
            if (n < 2) return false
            val curtain = path.shape == PathShape.Curtain
            if (!curtain && (!altFt.isFinite() || !path.originAltFt.isFinite())) return false
            val ox = ox0 + offX; val oz = oz0 + offZ
            oy = oy0 + offY
            val base = if (curtain) oy else (path.originAltFt - altFt) * .3048f + oy
            var at = path.startM + sShift
            var best = Float.MAX_VALUE
            here = at
            for (i in 0 until n) {
                val g = path.points[i]
                val px = ox + g.east * .5f; val pz = oz - g.north * .5f
                if (i > 0) at += hypot(px - x[i - 1], pz - z[i - 1])
                x[i] = px; y[i] = base + g.up * .3048f; z[i] = pz
                s[i] = at
                track[i] = (g.track * .01 * PI / 180).toFloat()
                // The eye's place along the path: its foot on the nearest piece.
                if (i > 0) {
                    val ax = x[i - 1]; val az = z[i - 1]; val dx = px - ax; val dz = pz - az
                    val len2 = dx * dx + dz * dz
                    val u = if (len2 > 1e-3f) ((-ax * dx - az * dz) / len2).coerceIn(0f, 1f) else 0f
                    val fx = ax + dx * u; val fz = az + dz * u
                    val d2 = fx * fx + fz * fz
                    if (d2 < best) { best = d2; here = s[i - 1] + (at - s[i - 1]) * u }
                }
            }
            return true
        }

        /**
         * Where the path is `at` metres along it, in the eye's frame, into out[o..o+3]: east, up, south and its
         * track; and the piece it is on, in alongJ and alongU. False past either end.
         */
        fun along(at: Float, out: FloatArray, o: Int = 0): Boolean {
            if (n < 2 || at < s[0] || at > s[n - 1]) return false
            var j = 1
            while (j < n - 1 && s[j] < at) j++
            val u = ((at - s[j - 1]) / max(1e-3f, s[j] - s[j - 1])).coerceIn(0f, 1f)
            out[o] = x[j - 1] + (x[j] - x[j - 1]) * u
            out[o + 1] = y[j - 1] + (y[j] - y[j - 1]) * u
            out[o + 2] = z[j - 1] + (z[j] - z[j - 1]) * u
            var turn = track[j] - track[j - 1]
            if (turn > PI) turn -= (2 * PI).toFloat() else if (turn < -PI) turn += (2 * PI).toFloat()
            out[o + 3] = track[j - 1] + turn * u
            alongJ = j; alongU = u
            return true
        }

        /** The first whole number of `gap` along the path from a little behind the eye: where its repeating parts start. */
        fun firstFrame(gap: Float) = kotlin.math.ceil(max(here - 60f, s[0]) / gap) * gap
    }

    /** The path now, and the one it replaced while that fades out. */
    val held = Held(); val gone = Held()
    /** How far the path now has grown in, and how far the one it replaced is still shown, 0..1. */
    var grow = 0f; private set
    var goneFade = 0f; private set

    /**
     * Each frame, with the message as it stands and where its origin is in the eye's frame (`origin` writes east, up,
     * south into its array for a path's origin). A new message of the same path is placed where the last put it;
     * a path built again replaces it, and the old one fades out where it was.
     */
    fun frame(path: Path, altFt: Float, dt: Float, origin: (Path, FloatArray) -> Unit) {
        grow = min(1f, grow + dt / FADE_S)
        goneFade = max(0f, goneFade - dt / FADE_S)
        val keep = exp(-dt / SETTLE_S)
        held.offX *= keep; held.offY *= keep; held.offZ *= keep
        val h = held.path
        if (path.panelMs == h.panelMs && path.bornMs == h.bornMs && path.count == h.count && path.startM == h.startM) return
        val same = path.bornMs == h.bornMs && path.shape == h.shape && path.count > 1 && h.count > 1
        // A point a little ahead, at the same distance along the path in both: where the last message put it and
        // where this one does.
        if (same && place(held, altFt, origin) && held.along(held.here + 250f, r)) {
            val at = held.here + 250f
            val x0 = r[0]; val y0 = r[1]; val z0 = r[2]
            val oldN = held.n
            held.x.copyInto(wasX); held.z.copyInto(wasZ); held.s.copyInto(wasS)
            copy(path, h)
            val ox = held.offX; val oy = held.offY; val oz = held.offZ
            held.offX = 0f; held.offY = 0f; held.offZ = 0f
            // The new first point among the old ones: its distance along the path is the one it had.
            if (place(held, altFt, origin)) {
                var best = 4f; var match = -1
                for (j in 0 until oldN) {
                    val d2 = (wasX[j] - held.x[0]).let { it * it } + (wasZ[j] - held.z[0]).let { it * it }
                    if (d2 < best) { best = d2; match = j }
                }
                if (match >= 0) held.sShift += wasS[match] - held.s[0]
            }
            if (place(held, altFt, origin) && held.along(at, r)) {
                val dx = x0 - r[0]; val dy = y0 - r[1]; val dz = z0 - r[2]
                if (dx * dx + dy * dy + dz * dz < 30f * 30f) { held.offX = dx; held.offY = dy; held.offZ = dz }
            } else { held.offX = ox; held.offY = oy; held.offZ = oz }
            return
        }
        if (!same && h.count > 1 && grow > 0f) {
            copy(h, gone.path)
            gone.offX = held.offX; gone.offY = held.offY; gone.offZ = held.offZ; gone.sShift = held.sShift
            goneFade = grow
        }
        if (!same) grow = 0f
        copy(path, h)
        held.sShift = 0f
        held.offX = 0f; held.offY = 0f; held.offZ = 0f
    }

    /** Places a held path from where its origin is in the eye's frame now. */
    fun place(h: Held, altFt: Float, origin: (Path, FloatArray) -> Unit): Boolean {
        if (min(h.path.count, 64) < 2) { h.n = 0; return false }
        origin(h.path, o)
        return h.place(o[0], o[1], o[2], altFt)
    }

    private val r = FloatArray(4); private val o = FloatArray(3)
    private val wasX = FloatArray(64); private val wasZ = FloatArray(64); private val wasS = FloatArray(64)

    companion object {
        /** How long a path built again takes to grow in, and the old one to fade out: the panel's own. */
        const val FADE_S = .8f
        /** How quickly what a message sent again moved the points by is taken out. */
        const val SETTLE_S = .35f

        fun copy(from: Path, to: Path) {
            to.panelMs = from.panelMs; to.bornMs = from.bornMs
            to.originLatitude = from.originLatitude; to.originLongitude = from.originLongitude; to.originAltFt = from.originAltFt
            to.halfM = from.halfM; to.gapM = from.gapM; to.startM = from.startM; to.count = from.count; to.shape = from.shape
            for (i in 0 until min(from.count, 64)) {
                val a = from.points[i]; val b = to.points[i]
                b.east = a.east; b.north = a.north; b.up = a.up; b.track = a.track
            }
        }
    }
}
