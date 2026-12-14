package org.truehorizon.app

import org.truehorizon.app.gpu.Batch
import org.truehorizon.app.gpu.Glyphs
import org.truehorizon.app.link.Fd
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.Leg
import org.truehorizon.app.link.Nav
import org.truehorizon.app.link.State
import org.truehorizon.app.link.Valid
import org.truehorizon.app.link.Vertical
import org.truehorizon.app.link.Words
import org.truehorizon.app.nat.Native
import org.truehorizon.app.ui.AirKind
import org.truehorizon.app.ui.AirLine
import org.truehorizon.app.ui.AirspaceSet
import org.truehorizon.app.ui.readAirspace
import org.truehorizon.app.ui.thinRing
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.hypot
import kotlin.math.ln
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * The moving map beside the flight display on a phone: a square of the flight display's own glass at the right,
 * slid out by its handle (Instruments.kt draws the handle and takes the finger; the flight display narrows to make
 * room, as it does for a tablet's map). Drawn with the display's own batch, so the page shows it too.
 *
 * Track up, the aircraft low in the square so most of it is what lies ahead, a ring at the range. Under it the
 * ground from the terrain store, coloured by height and lit from the north-west as the Map page's tiles are, with
 * what is within 500 ft below the aircraft in amber and what is above it in red, as terrain alerting judges it.
 * Over it the airspace from the panel's own store, as the panel's map draws it (ui/MapAirspace.kt): outlines in the
 * airspace's own colour, the kind in the line, firm with a soft band inside for what is in play at this height and
 * faint for the rest. Then the runways, the leg and the plan in magenta, and the nearest aerodromes the panel sends
 * (Words.barNear), green when the glide model reaches them. It composes nothing the panel decides.
 */
class MapInset {
    /** Asked to be out, and how far out it is: 0 put away, 1 out. */
    var wanted = false
    var shown = 0f
    var range = 2
        private set

    companion object {
        /** What its keys do, as the display's actions (Instruments.act): its glass, nearer, farther. */
        const val BODY = 26
        const val ZOOM_IN = 27
        const val ZOOM_OUT = 28
        val RANGES = floatArrayOf(2.5f, 5f, 10f, 20f, 40f)
    }

    fun zoomIn() { range = max(0, range - 1) }
    fun zoomOut() { range = min(RANGES.size - 1, range + 1) }
    val rangeNm get() = RANGES[range]

    /** Eases toward where it is wanted, unless a finger holds it. */
    fun step(dt: Float, held: Boolean) {
        if (held) return
        val goal = if (wanted) 1f else 0f
        shown += (goal - shown) * (1f - exp(-dt * 12f))
        if (abs(goal - shown) < .002f) shown = goal
    }

    // ---- The ground: a grid of the store's samples about the aircraft, north up -----------------------------
    private var level = -1
    private var row0 = 0
    private var col0 = 0
    private var k = 0
    private var gridRange = -1f
    private var gridAt = 0L
    private var heights = ShortArray(0)
    private var colours = IntArray(0)
    private var colouredAt = 0L
    private var colouredFor = Float.NaN
    private var colouredWarning = false
    private var runways: ByteBuffer? = null
    private var runwaysAt = 0L

    private var step = 1
    private var gridSerial = -1

    /**
     * Where the ground is read: the phone's copy of the store may have to be read from its storage,
     * which the drawing thread must never wait for, so the app hands the read to a thread of its own.
     * Null (the showcase page, whose region is in memory): read at once.
     */
    private val reader: ((() -> Unit) -> Unit)? get() = org.truehorizon.app.world.GroundHooks.reader
    private class Grid(val level: Int, val step: Int, val k: Int, val row0: Int, val col0: Int, val range: Float, val serial: Int, val heights: ShortArray)
    @Volatile private var ready: Grid? = null
    @Volatile private var reading = false

    private fun seconds(l: Int) = 3.0 * (1 shl l)

    /** The phone has samples of its own at this level here, not ones spread from the level above (Terrain.kind). */
    private fun stored(l: Int, lat: Double, lon: Double): Boolean {
        val chunk = seconds(l) * 256
        val row = floor((90 - lat) * 3600 / chunk).toInt(); val col = floor((lon + 180) * 3600 / chunk).toInt()
        return Native.groundKind(l, row, col) == 0
    }

    private fun refresh(lat: Double, lon: Double, now: Long) {
        // What was read meanwhile, adopted.
        ready?.let { g ->
            ready = null
            level = g.level; step = g.step; k = g.k; row0 = g.row0; col0 = g.col0; gridRange = g.range; gridSerial = g.serial
            heights = g.heights
            if (colours.size != k * k) colours = IntArray(k * k)
            colouredFor = Float.NaN
        }
        if (reading) return
        val r = rangeNm
        // Some 70 samples across the ground the square can show, at the store's nearest level.
        val wantSec = 2.6 * r / 70 * 60
        val wanted = (ln(wantSec / 3.0) / ln(2.0)).roundToInt().coerceIn(0, 7)
        // Read from the finest level that holds its own samples here, every so many of them: a coarser level
        // the store only spreads would draw as blocks.
        var finest = 7
        for (l in 0..7) if (stored(l, lat, lon)) { finest = l; break }
        val l = if (finest <= wanted) finest else finest
        val st = if (finest <= wanted) 1 shl (wanted - finest) else 1
        val sec = seconds(l) * st
        val rowC = floor((90 - lat) * 3600 / sec).toInt()
        val colC = floor((lon + 180) * 3600 / sec).toInt()
        val across = ((2.6 * r * 60 / sec).toInt() + 3)
        val kk = min(120, (across / max(.25, cos(Math.toRadians(lat)))).toInt() + 3)
        val moved = abs(rowC - (row0 + k / 2)) > k / 8 || abs(colC - (col0 + k / 2)) > k / 8
        // Ground that has come since is read in too, though not at once: it comes a chunk at a time.
        val serial = Native.groundSerial()
        val newGround = serial != gridSerial && now - gridAt > 2000
        if (l == level && st == step && kk == k && r == gridRange && !moved && !newGround && now - gridAt < 8000) return
        gridAt = now
        val g0 = rowC - kk / 2; val c0 = colC - kk / 2
        val read = { try { readGrid(l, st, kk, g0, c0, r, serial) } finally { reading = false } }
        reading = true
        val on = reader
        if (on != null) on(read) else { read(); refresh(lat, lon, now) }
    }

    /** The grid of heights the inset is drawn from, on the ground's reading thread. */
    private fun readGrid(l: Int, st: Int, kk: Int, g0: Int, c0: Int, r: Float, serial: Int) {
        run {
            val h = ShortArray(kk * kk)
            // Each sample the mean of four of the store's, half a step apart, so stepping over its finer samples
            // does not alias into blocks: water where most of the four are.
            if (st >= 2) {
                val k2 = 2 * kk
                val fine = ShortArray(k2 * k2)
                Native.heights(l, g0 * st, c0 * st, k2, st / 2, fine, null)
                for (i in 0 until kk) for (j in 0 until kk) {
                    val a = (2 * i) * k2 + 2 * j
                    val s0 = fine[a].toInt(); val s1 = fine[a + 1].toInt(); val s2 = fine[a + k2].toInt(); val s3 = fine[a + k2 + 1].toInt()
                    val wet = (s0 and 1) + (s1 and 1) + (s2 and 1) + (s3 and 1)
                    val m = ((s0 and -2) + (s1 and -2) + (s2 and -2) + (s3 and -2)) / 4
                    h[i * kk + j] = ((m and -2) or (if (wet >= 2) 1 else 0)).toShort()
                }
            } else Native.heights(l, g0 * st, c0 * st, kk, st, h, null)
            ready = Grid(l, st, kk, g0, c0, r, serial, h)
        }
    }

    private fun colour(altFt: Float, warning: Boolean, lat: Double, now: Long) {
        if (abs(altFt - colouredFor) < 40f && warning == colouredWarning && now - colouredAt < 1000) return
        colouredWarning = warning
        colouredFor = altFt; colouredAt = now
        val sec = seconds(level) * step
        val dy = sec * 30.87; val dx = dy * max(.2, cos(Math.toRadians(lat)))
        val gain = 2.4f
        for (i in 0 until k) for (j in 0 until k) {
            val at = i * k + j
            val raw = heights[at].toInt()
            if (raw and 1 != 0) { colours[at] = P.WATER; continue }
            val m = (raw and -2).toFloat()
            val e = if (j + 1 < k) (heights[at + 1].toInt() and -2).toFloat() else m
            val wv = if (j > 0) (heights[at - 1].toInt() and -2).toFloat() else m
            val n = if (i > 0) (heights[at - k].toInt() and -2).toFloat() else m
            val s = if (i + 1 < k) (heights[at + k].toInt() and -2).toFloat() else m
            val east = (e - wv) / (2 * dx).toFloat(); val north = (n - s) / (2 * dy).toFloat()
            // Lit from the north-west: a slope that faces it is lighter.
            val lit = (1f + gain * (north - east) * 6f).coerceIn(.55f, 1.5f)
            var c = P.tint(m, lit)
            if (altFt.isFinite()) {
                val ft = m * 3.28084f
                // As the outside view marks it: at or above the aircraft amber, red while the panel warns; and
                // the last 500 ft below it faintly, so what is coming close shows before it is reached.
                // One ramp, so the edge runs smoothly between the samples: nothing 500 ft below, a little at 100 ft
                // below, full at 150 ft above.
                val over = ft - altFt
                if (over > -500f) {
                    val t = ((over + 500f) / 650f).coerceIn(0f, 1f)
                    c = P.mix(c, if (warning && over > 0f) P.RED_GROUND else P.AMBER_GROUND, .62f * t * t * (3f - 2f * t))
                }
            }
            colours[at] = c
        }
    }

    private fun runways(now: Long): ByteBuffer? {
        if (runways == null || now - runwaysAt > 6000) {
            runwaysAt = now
            val bytes = Native.runways()
            runways = if (bytes.isEmpty()) null else ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        }
        return runways
    }

    // ---- Airspace: what the panel's reader has about the square ---------------------------------------------
    private var air: AirspaceSet? = null
    @Volatile private var airRead: AirspaceSet? = null
    @Volatile private var airReading = false
    private var airSerial = -1
    private var airRange = -1f
    private var airLat = 0.0
    private var airLon = 0.0
    private var airAt = 0L
    private var airPoints = FloatArray(1024)
    private var airNormals = FloatArray(1024)
    private var airInner = FloatArray(1024)
    private val airQuad = FloatArray(8)

    /**
     * Keeps `air` to what is about the square: read again when the aircraft has gone a quarter of the range from where
     * it was read, when the range changes, and when another store is in. Read on the ground's thread, as the heights
     * are: the panel's code may be busy with a region, and the drawing never waits for it.
     */
    private fun airspace(lat: Double, lon: Double, now: Long) {
        airRead?.let { air = it; airRead = null }
        val serial = Native.airspaceSerial()
        if (serial == 0) { air = null; airSerial = 0; return }
        if (airReading || now - airAt < 500) return
        val r = rangeNm
        val wide = max(.2, cos(Math.toRadians(lat)))
        val moved = abs(lat - airLat) * 60 > r * .25 || abs(lon - airLon) * 60 * wide > r * .25
        if (serial == airSerial && r == airRange && !moved) return
        airAt = now; airSerial = serial; airRange = r; airLat = lat; airLon = lon
        // The square shows 1.3 ranges from the aircraft at most, whichever way it is turned, and the aircraft may go a
        // quarter of one before the next reading. An airspace under a thirtieth of the range across is a speck: left out.
        val dLat = r * 1.6 / 60; val dLon = dLat / wide
        val least = (r / 30.0 / 60 * 1e6).toInt()
        val read: () -> Unit = {
            try {
                val set = readAirspace(lat - dLat, lon - dLon, lat + dLat, lon + dLon, if (r <= 10f) 10 else 20, least, 120)
                if (set != null) airRead = set
            } finally { airReading = false }
        }
        airReading = true
        val on = reader
        if (on != null) on(read) else read()
    }

    /** Dashes along an outline, in step all the way round it: each a short line, so a curve of many short sides is dashed as one. */
    private fun dashedRing(b: Batch, p: FloatArray, n: Int, on: Float, off: Float, width: Float, colour: Int) {
        val period = on + off
        var phase = 0f
        for (i in 0 until n) {
            val j = (i + 1) % n
            val x0 = p[2 * i]; val y0 = p[2 * i + 1]; val dx = p[2 * j] - x0; val dy = p[2 * j + 1] - y0
            val length = hypot(dx, dy)
            if (length < 1e-3f) continue
            var from = floor(phase / period) * period - phase
            while (from < length) {
                val a = max(from, 0f); val e = min(from + on, length)
                if (e > a) b.line(x0 + dx * a / length, y0 + dy * a / length, x0 + dx * e / length, y0 + dy * e / length, width, colour)
                from += period
            }
            phase += length
        }
    }

    /**
     * The outlines, in the map's own turned frame: the faint ones first, so what is in play lies over them. In play
     * is the panel's rule: the floor no more than 1,500 ft above the aircraft or the altitude asked of the director,
     * the ceiling no more than 500 ft below. The band inside a firm line is a strip along each side, shaded from the
     * line's tint to nothing and mitred at the corners so it is one ribbon: the airspace is on the left of the way round.
     */
    private fun outlines(b: Batch, d: Float, set: AirspaceSet, f: Flight, lat: Double, lon: Double, cosLat: Double, ax: Float, ay: Float, ppn: Float, reach: Float) {
        val lat0 = (lat * 1e6).roundToInt(); val lon0 = (lon * 1e6).roundToInt()
        val kx = (6e-5 * cosLat).toFloat() * ppn; val ky = 6e-5f * ppn
        val altFt = if (f.valid and Valid.Altitude != 0 && f.altFt.isFinite()) f.altFt else Float.NaN
        val target = if (f.fdFlags and Fd.On != 0 && f.fdVertical != Vertical.Unset) f.selectedAltitude.toFloat() else Float.NaN
        for (pass in 0..1) for (v in set.volumes) {
            val inPlay = v.inPlay(altFt, target)
            if (inPlay != (pass == 1)) continue
            val cx = ((v.west / 2 + v.east / 2) - lon0) * kx; val cy = ((v.south / 2 + v.north / 2) - lat0) * ky
            if (hypot(cx, cy) > reach + hypot((v.east - v.west) * kx / 2, (v.north - v.south) * ky / 2)) continue
            val strength = if (v.matters) (if (inPlay) 0xE6 else 0x58) else (if (inPlay) 0x80 else 0x42)
            val colour = (strength shl 24) or P.AIR
            val band = if (inPlay && v.matters) (if (v.kind == AirKind.ClassB) 10f else 7.5f) * d else 0f
            for (ring in v.rings) {
                val n = ring.size / 2
                if (airPoints.size < 2 * n) { airPoints = FloatArray(2 * n); airNormals = FloatArray(2 * n); airInner = FloatArray(2 * n) }
                val p = airPoints
                for (i in 0 until n) { p[2 * i] = ax + (ring[2 * i + 1] - lon0) * kx; p[2 * i + 1] = ay - (ring[2 * i] - lat0) * ky }
                val kept = thinRing(p, n, 2f * d)
                if (kept < 3) continue
                // Each side's unit normal into the airspace.
                val nrm = airNormals
                for (i in 0 until kept) {
                    val j = (i + 1) % kept
                    val dx = p[2 * j] - p[2 * i]; val dy = p[2 * j + 1] - p[2 * i + 1]; val length = max(hypot(dx, dy), 1e-3f)
                    nrm[2 * i] = dy / length; nrm[2 * i + 1] = -dx / length
                }
                if (band > 0f) {
                    val inner = airInner
                    for (i in 0 until kept) {
                        val a = (i + kept - 1) % kept
                        // A sharp corner's mitre is kept short.
                        val k = band / max(1 + nrm[2 * a] * nrm[2 * i] + nrm[2 * a + 1] * nrm[2 * i + 1], .4f)
                        inner[2 * i] = p[2 * i] + (nrm[2 * a] + nrm[2 * i]) * k; inner[2 * i + 1] = p[2 * i + 1] + (nrm[2 * a + 1] + nrm[2 * i + 1]) * k
                    }
                    val q = airQuad
                    for (i in 0 until kept) {
                        val j = (i + 1) % kept
                        // A strip whose inner edge runs backwards, at a short side by a sharp corner, is left out.
                        if ((inner[2 * j] - inner[2 * i]) * (p[2 * j] - p[2 * i]) + (inner[2 * j + 1] - inner[2 * i + 1]) * (p[2 * j + 1] - p[2 * i + 1]) <= 0) continue
                        q[0] = p[2 * i]; q[1] = p[2 * i + 1]; q[2] = p[2 * j]; q[3] = p[2 * j + 1]
                        q[4] = inner[2 * j]; q[5] = inner[2 * j + 1]; q[6] = inner[2 * i]; q[7] = inner[2 * i + 1]
                        b.shade(q, P.AIR_BAND, P.AIR_BAND, P.AIR, P.AIR)
                    }
                }
                when (v.line) {
                    AirLine.Dashed -> dashedRing(b, p, kept, 7f * d, 4.5f * d, 1.4f * d, colour)
                    AirLine.Fine -> dashedRing(b, p, kept, 3f * d, 3.5f * d, 1f * d, colour)
                    AirLine.Heavy -> b.path(p, kept, 2.4f * d, colour, closed = true)
                    else -> b.path(p, kept, 1.4f * d, colour, closed = true)
                }
                if (v.line == AirLine.Ticked) {
                    // A tick every 11 dp, leaning back and pointing in.
                    var phase = 0f
                    for (i in 0 until kept) {
                        val j = (i + 1) % kept
                        val dx = p[2 * j] - p[2 * i]; val dy = p[2 * j + 1] - p[2 * i + 1]; val length = hypot(dx, dy)
                        if (length < 1e-3f) continue
                        val ux = dx / length; val uy = dy / length
                        var at = ceil(phase / (11f * d)) * 11f * d - phase
                        while (at < length) {
                            val x = p[2 * i] + ux * at; val y = p[2 * i + 1] + uy * at
                            b.line(x, y, x + (nrm[2 * i] - ux * .5f) * 5f * d, y + (nrm[2 * i + 1] - uy * .5f) * 5f * d, 1.2f * d, colour)
                            at += 11f * d
                        }
                        phase += length
                    }
                }
            }
        }
    }

    // ---- Drawing -------------------------------------------------------------------------------------------
    private val point = FloatArray(2)
    private val labels = ArrayList<Label>()
    private class Label(val text: String, val x: Float, val y: Float, val colour: Int, val big: Boolean)

    /**
     * The square at (x, y), `s` on a side. `hit` registers its keys with the display. The aircraft is at the
     * view's place (f.viewLatitude), turned by its track, or its heading without one.
     */
    fun draw(b: Batch, d: Float, x: Float, y: Float, s: Float, f: Flight, nav: Nav, words: Words?, fresh: Boolean,
             heading: Float, word: Glyphs.Face, tiny: Glyphs.Face, prose: Glyphs.Face, now: Long,
             hit: (Float, Float, Float, Float, Int) -> Unit) {
        b.glass(x, y, s, s, 12 * d, P.BACK, 6f)
        hit(x, y, s, s, BODY)
        b.clip(x + 1, y + 1, s - 2, s - 2)
        val placed = fresh && f.valid and Valid.View != 0
        if (!placed) {
            b.text(word, "NO POSITION", x + s / 2, y + s / 2 + word.capHeight / 2, P.FAINT, Batch.CENTRE)
            b.unclip()
            frame(b, d, x, y, s)
            return
        }
        val lat = f.viewLatitude * 1e-7; val lon = f.viewLongitude * 1e-7
        val tracked = f.valid and Valid.Track != 0 && f.track.isFinite()
        val up = if (tracked) f.track else heading
        val r = rangeNm
        val ax = x + s / 2; val ay = y + s * .64f
        val ppn = (s * .64f - 16 * d) / r
        val cosLat = cos(Math.toRadians(lat))
        // From a place to the square, before the turn.
        fun place(pLat: Double, pLon: Double) {
            point[0] = ax + ((pLon - lon) * 60 * cosLat * ppn).toFloat()
            point[1] = ay - ((pLat - lat) * 60 * ppn).toFloat()
        }
        // And after it, for words that stay upright.
        val turn = Math.toRadians(-up.toDouble()); val tc = cos(turn).toFloat(); val ts = sin(turn).toFloat()
        fun turned() {
            val px = point[0] - ax; val py = point[1] - ay
            point[0] = ax + tc * px - ts * py; point[1] = ay + ts * px + tc * py
        }

        refresh(lat, lon, now)
        airspace(lat, lon, now)
        val altFt = if (f.valid and Valid.GpsAltitude != 0 && f.gpsAltFt.isFinite()) f.gpsAltFt else f.altFt
        colour(altFt, f.state and State.TerrainWarning != 0, lat, now)

        b.push()
        b.rotate(-up, ax, ay)
        // The ground, each cell shaded between its four samples.
        val sec = seconds(level) * step / 3600.0
        val reach = s * .82f
        for (i in 0 until k - 1) {
            val la0 = 90 - (row0 + i) * sec; val la1 = la0 - sec
            val y0 = ay - ((la0 - lat) * 60 * ppn).toFloat(); val y1 = ay - ((la1 - lat) * 60 * ppn).toFloat()
            if (abs((y0 + y1) / 2 - ay) > reach) continue
            for (j in 0 until k - 1) {
                val lo0 = -180 + (col0 + j) * sec
                val x0 = ax + ((lo0 - lon) * 60 * cosLat * ppn).toFloat()
                val x1 = x0 + (sec * 60 * cosLat * ppn).toFloat()
                val mx = (x0 + x1) / 2 - ax; val my = (y0 + y1) / 2 - ay
                if (mx * mx + my * my > reach * reach) continue
                val at = i * k + j
                b.shade(x0, y0, x1 - x0 + .6f, y1 - y0 + .6f, colours[at], colours[at + 1], colours[at + k + 1], colours[at + k])
            }
        }
        // Rings: the range, and half of it.
        b.circle(ax, ay, r * ppn, P.RING, 1.1f * d)
        b.circle(ax, ay, r * ppn / 2, P.RING_HALF, .9f * d)

        // The airspace, over the ground and under what is flown.
        val airNow = air
        if (airNow != null) outlines(b, d, airNow, f, lat, lon, cosLat, ax, ay, ppn, s * .95f)

        // The runways, as their pavement at this scale, never thinner than a line.
        labels.clear()
        val rw = runways(now)
        if (rw != null) {
            val reachDeg = r * 1.4 / 60
            for (i in 0 until rw.capacity() / 32) {
                val at = i * 32
                val la0 = rw.getFloat(at).toDouble()
                if (abs(la0 - lat) > reachDeg) continue
                val lo0 = rw.getFloat(at + 8).toDouble()
                if (abs(lo0 - lon) * cosLat > reachDeg) continue
                if ((rw.get(at + 22).toInt() and 0xff) == 3) continue
                val la1 = rw.getFloat(at + 4).toDouble(); val lo1 = rw.getFloat(at + 12).toDouble()
                val widthFt = rw.getShort(at + 20).toInt() and 0xffff
                place(la0, lo0); val x0 = point[0]; val y0 = point[1]
                place(la1, lo1)
                val wide = max(1.6f * d, (if (widthFt > 0) widthFt else 100) / 6076f * ppn)
                b.line(x0, y0, point[0], point[1], wide + 1.6f * d, P.RUNWAY_EDGE)
                b.line(x0, y0, point[0], point[1], wide, P.RUNWAY)
            }
        }

        // The plan in faint magenta, the leg flown in full magenta, the waypoint a diamond.
        val active = nav.leg and Leg.Active != 0
        if (nav.planCount > 1) {
            for (i in 0 until min(nav.planCount, nav.plan.size) - 1) {
                val p = nav.plan[i]; val q = nav.plan[i + 1]
                place(p.latitude * 1e-7, p.longitude * 1e-7); val x0 = point[0]; val y0 = point[1]
                place(q.latitude * 1e-7, q.longitude * 1e-7)
                b.line(x0, y0, point[0], point[1], 2f * d, P.PLAN)
            }
            for (i in 0 until min(nav.planCount, nav.plan.size)) {
                val p = nav.plan[i]
                if (active && i == nav.planIndex) continue
                place(p.latitude * 1e-7, p.longitude * 1e-7)
                b.circle(point[0], point[1], 3.2f * d, P.PLAN_POINT)
                turned(); labels.add(Label(p.ident, point[0], point[1], P.PLAN_WORD, false))
            }
        }
        if (active && nav.toLatitude != 0) {
            place(nav.fromLatitude * 1e-7, nav.fromLongitude * 1e-7); val x0 = point[0]; val y0 = point[1]
            place(nav.toLatitude * 1e-7, nav.toLongitude * 1e-7)
            b.line(x0, y0, point[0], point[1], 5.5f * d, P.MAGENTA_GLOW)
            b.line(x0, y0, point[0], point[1], 2.6f * d, P.MAGENTA)
            val tx = point[0]; val ty = point[1]
            b.quad(tx, ty - 6 * d, tx + 6 * d, ty, tx, ty + 6 * d, tx - 6 * d, ty, P.MAGENTA)
            b.quad(tx, ty - 3 * d, tx + 3 * d, ty, tx, ty + 3 * d, tx - 3 * d, ty, P.BACK_SOLID)
            turned(); labels.add(Label(nav.toIdent, point[0], point[1], P.MAGENTA, true))
        }

        // The nearest aerodromes: a ring, green when a glide reaches it.
        if (words != null) for (i in 0 until min(words.barNearCount, 4)) {
            val a = words.barNear[i]
            if (a.latitude == 0 && a.longitude == 0) continue
            if (active && a.ident == nav.toIdent) continue
            place(a.latitude * 1e-7, a.longitude * 1e-7)
            val c = if (a.glide != 0) P.GREEN else P.AIRPORT
            b.circle(point[0], point[1], 6.5f * d, P.BACK_SOLID)
            b.circle(point[0], point[1], 6.5f * d, c, 1.6f * d)
            turned(); labels.add(Label(a.ident, point[0], point[1], c, false))
        }
        b.pop()

        // Words stay upright, beside what they name.
        for (l in labels) {
            val face = if (l.big) word else tiny
            val tw = face.width(l.text)
            val lx = l.x + 9 * d; val ly = l.y - 9 * d
            b.box(lx - 3 * d, ly - face.capHeight / 2 - 4 * d, tw + 6 * d + l.text.length * .8f * d, face.capHeight + 8 * d, 3 * d, P.LABEL_BACK)
            b.text(face, l.text, lx, ly + face.capHeight / 2, l.colour, Batch.LEFT, .8f * d)
        }

        // The airspace in play, named as the panel's map names it: the class letter or the ident, and the ceiling over the
        // floor in hundreds of feet, here on one line (C 25/SFC). At the point well inside each, out to the 20 NM range,
        // and only where that is in the square and on no other word: a small map has no room to look for another place.
        if (airNow != null && r <= 20f) {
            val altBaro = if (f.valid and Valid.Altitude != 0 && f.altFt.isFinite()) f.altFt else Float.NaN
            val asked = if (f.fdFlags and Fd.On != 0 && f.fdVertical != Vertical.Unset) f.selectedAltitude.toFloat() else Float.NaN
            val wordsTaken = labels.size
            for (v in airNow.volumes) {
                if (!v.matters || !v.inPlay(altBaro, asked)) continue
                if (min((v.east - v.west) * cosLat, (v.north - v.south).toDouble()) * 6e-5 * ppn < 56 * d) continue
                place(v.labelLatitude * 1e-6, v.labelLongitude * 1e-6); turned()
                val text = v.tag + " " + v.limitHundreds(true) + "/" + v.limitHundreds(false)
                val tw = tiny.width(text) + text.length * .8f * d
                val lx = point[0] - tw / 2; val ly = point[1]
                val tall = tiny.capHeight + 8 * d
                if (lx < x + 8 * d || lx + tw > x + s - 8 * d || ly < y + 34 * d || ly > y + s - 50 * d) continue
                var clear = hypot(point[0] - ax, point[1] - ay) > 22 * d
                for (i in 0 until labels.size) {
                    val l = labels[i]
                    // A word of the map's own stands right of and above its place; one of these is centred on its own.
                    val ours = i >= wordsTaken
                    val ow = (if (l.big) word else tiny).width(l.text) + l.text.length * .8f * d
                    val ox = if (ours) l.x - ow / 2 else l.x + 9 * d; val oy = if (ours) l.y else l.y - 9 * d
                    clear = clear && !(lx < ox + ow + 6 * d && lx + tw + 6 * d > ox && abs(ly - oy) < tall)
                }
                if (!clear) continue
                b.box(lx - 3 * d, ly - tall / 2, tw + 6 * d, tall, 3 * d, P.LABEL_BACK)
                b.text(tiny, text, lx, ly + tiny.capHeight / 2, P.AIR_WORD, Batch.LEFT, .8f * d)
                labels.add(Label(text, point[0], ly, P.AIR_WORD, false))
            }
        }

        // The track ahead, and the aircraft.
        b.line(ax, ay - 10 * d, ax, ay - r * ppn, 1.2f * d, P.TRACK_LINE, 4 * d, 4 * d)
        aircraft(b, d, ax, ay)

        // The edges fade into the glass, so the ground has no hard end.
        val fadeH = 26 * d
        b.shade(x, y, s, fadeH, P.BACK_SOLID, 0x0004070C)
        b.shade(x, y + s - fadeH, s, fadeH, 0x0004070C, P.BACK_SOLID)
        // The range, at the ring's top; north, at the top right.
        val rangeText = (if (r % 1f != 0f) "${r.toInt()}.${((r % 1f) * 10).roundToInt()}" else r.toInt().toString()) + " NM"
        b.text(tiny, rangeText, ax - 7 * d, ay - r * ppn + 15 * d, P.DIM, Batch.RIGHT, 1f * d)
        north(b, d, x + s - 20 * d, y + 20 * d, up, tiny)
        val upWord = if (tracked) "TRK UP" else "HDG UP"
        b.text(tiny, upWord, x + 12 * d, y + 16 * d + tiny.capHeight / 2, P.DIM, Batch.LEFT, 1.1f * d)
        // Range keys, bottom right.
        val kw = 30 * d; val kx = x + s - 10 * d - kw; val ky = y + s - 10 * d - kw
        // − shows more ground, + comes closer.
        key(b, d, kx - kw - 6 * d, ky, kw, false); hit(kx - kw - 6 * d - 4 * d, ky - 6 * d, kw + 7 * d, kw + 12 * d, ZOOM_OUT)
        key(b, d, kx, ky, kw, true); hit(kx - 3 * d, ky - 6 * d, kw + 13 * d, kw + 12 * d, ZOOM_IN)
        b.unclip()
        frame(b, d, x, y, s)
    }

    private fun frame(b: Batch, d: Float, x: Float, y: Float, s: Float) {
        b.box(x, y, s, s, 12 * d, P.EDGE, max(1f, .8f * d))
        b.box(x + 12 * d, y, s - 24 * d, max(1f, .8f * d), 0f, P.TOP)
    }

    private fun key(b: Batch, d: Float, x: Float, y: Float, kw: Float, plus: Boolean) {
        b.glass(x, y, kw, kw, 7 * d, P.KEY, 4f)
        b.box(x, y, kw, kw, 7 * d, P.EDGE, max(1f, .8f * d))
        val mx = x + kw / 2; val my = y + kw / 2
        b.rect(mx - 6 * d, my - .9f * d, 12 * d, 1.8f * d, P.INK)
        if (plus) b.rect(mx - .9f * d, my - 6 * d, 1.8f * d, 12 * d, P.INK)
    }

    /** A small aircraft seen from above, nose up, white over a dark edge so it reads on any ground. */
    private fun aircraft(b: Batch, d: Float, x: Float, y: Float) {
        val u = 1.05f * d
        for (pass in 0..1) {
            val c = if (pass == 0) P.OUTLINE else P.INK
            val g = if (pass == 0) 1.6f * d else 0f
            b.quad(x - 1.6f * u - g, y - 10 * u - g, x + 1.6f * u + g, y - 10 * u - g, x + 1.6f * u + g, y + 9 * u + g, x - 1.6f * u - g, y + 9 * u + g, c)
            b.quad(x - 11 * u - g, y + 1 * u - g, x + 11 * u + g, y + 1 * u - g, x + 11 * u + g, y + 3.8f * u + g, x - 11 * u - g, y + 3.8f * u + g, c)
            b.quad(x - 1.6f * u, y - 2 * u - g, x + 1.6f * u, y - 2 * u - g, x + 11 * u + g, y + 1 * u - g, x - 11 * u - g, y + 1 * u - g, c)
            b.quad(x - 5 * u - g, y + 7 * u - g, x + 5 * u + g, y + 7 * u - g, x + 5 * u + g, y + 9.2f * u + g, x - 5 * u - g, y + 9.2f * u + g, c)
        }
    }

    /** North, turned as the map is: a small arrow in a ring with N beside its tip. */
    private fun north(b: Batch, d: Float, x: Float, y: Float, up: Float, tiny: Glyphs.Face) {
        b.circle(x, y, 12 * d, P.KEY)
        b.circle(x, y, 12 * d, P.EDGE, max(1f, .8f * d))
        val a = Math.toRadians(-up.toDouble()); val sn = sin(a).toFloat(); val cs = cos(a).toFloat()
        fun px(along: Float, across: Float) = x + (along * sn + across * cs) * d
        fun py(along: Float, across: Float) = y + (-along * cs + across * sn) * d
        b.triangle(px(8f, 0f), py(8f, 0f), px(-1f, -4f), py(-1f, -4f), px(-1f, 4f), py(-1f, 4f), P.RED_NORTH)
        b.triangle(px(-8f, 0f), py(-8f, 0f), px(-1f, -4f), py(-1f, -4f), px(-1f, 4f), py(-1f, 4f), P.DIM)
    }

    private object P {
        val BACK = 0xE6060B12.toInt()
        val BACK_SOLID = 0xFF04070C.toInt()
        val EDGE = 0x26FFFFFF
        val TOP = 0x1CFFFFFF
        val KEY = 0xD00A121D.toInt()
        val INK = 0xFFF2F6FA.toInt()
        val DIM = 0xFF93A5B8.toInt()
        val FAINT = 0xFF5B6B7C.toInt()
        val GREEN = 0xFF4ADE9B.toInt()
        val MAGENTA = 0xFFFF5CD2.toInt()
        val MAGENTA_GLOW = 0x55FF5CD2
        val PLAN = 0x99FF5CD2.toInt()
        val PLAN_POINT = 0xCCFF5CD2.toInt()
        val PLAN_WORD = 0xFFE9A6DA.toInt()
        val AIRPORT = 0xFF9BE3FF.toInt()
        // Airspace, the panel's own colour for it (airInk): without its strength, which the line's kind and whether it is
        // in play give; the band's tint at the line, fading to none of it.
        const val AIR = 0x0093A7FF
        const val AIR_BAND = 0x3093A7FF
        val AIR_WORD = 0xFF93A7FF.toInt()
        val RUNWAY = 0xFFDDE4EC.toInt()
        val RUNWAY_EDGE = 0xAA04070C.toInt()
        val RING = 0x55FFFFFF
        val RING_HALF = 0x26FFFFFF
        val TRACK_LINE = 0x88FFFFFF.toInt()
        val OUTLINE = 0xE004070C.toInt()
        val LABEL_BACK = 0xB804070C.toInt()
        val RED_NORTH = 0xFFE5484D.toInt()
        val WATER = 0xFF0E2A52.toInt()
        val AMBER_GROUND = 0xFFFFB224.toInt()
        val RED_GROUND = 0xFFE5484D.toInt()

        // As the Map page's tiles (ui/MapTiles.kt), a little lighter for a small square: deep slate low, paler
        // and greyer high but never near white.
        val TINTS = arrayOf(
            floatArrayOf(0f, 30f, 44f, 46f), floatArrayOf(100f, 34f, 50f, 50f), floatArrayOf(300f, 41f, 58f, 56f), floatArrayOf(600f, 52f, 68f, 64f),
            floatArrayOf(1000f, 66f, 79f, 74f), floatArrayOf(1500f, 82f, 92f, 89f), floatArrayOf(2200f, 100f, 108f, 108f),
            floatArrayOf(3000f, 120f, 127f, 131f), floatArrayOf(4200f, 144f, 151f, 158f),
        )

        fun tint(metres: Float, shade: Float): Int {
            var i = 1
            while (i < TINTS.size - 1 && TINTS[i][0] < metres) i++
            val lo = TINTS[i - 1]; val hi = TINTS[i]
            val t = ((metres - lo[0]) / (hi[0] - lo[0])).coerceIn(0f, 1f)
            val r = ((lo[1] + (hi[1] - lo[1]) * t) * shade).coerceIn(0f, 255f).toInt()
            val g = ((lo[2] + (hi[2] - lo[2]) * t) * shade).coerceIn(0f, 255f).toInt()
            val bl = ((lo[3] + (hi[3] - lo[3]) * t) * shade).coerceIn(0f, 255f).toInt()
            return (0xFF shl 24) or (r shl 16) or (g shl 8) or bl
        }

        fun mix(c0: Int, c1: Int, t: Float): Int {
            fun ch(s: Int) = (((c0 ushr s) and 0xff) + (((c1 ushr s) and 0xff) - ((c0 ushr s) and 0xff)) * t).toInt() and 0xff
            return (0xFF shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
        }
    }
}
