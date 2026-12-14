package org.truehorizon.app.world

import com.google.android.filament.Box
import com.google.android.filament.EntityManager
import com.google.android.filament.IndexBuffer
import com.google.android.filament.MaterialInstance
import com.google.android.filament.RenderableManager
import com.google.android.filament.VertexBuffer
import org.truehorizon.app.gpu.Stage
import org.truehorizon.app.nat.Native
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.PriorityBlockingQueue
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * The ground, from the terrain store the panel itself reads: the phone's copy of it, which the
 * panel sends chunk by chunk (link/GroundStream.kt, tools/phone/GroundCache.h), or a region file
 * imported. The store is a pyramid: level 0 has a sample every 3 seconds of arc, each level above
 * half as many. The ground is drawn as square tiles of 128 samples a side, fine near the eye and
 * coarser with distance, each built once on a worker thread and kept.
 *
 * Where the phone does not have a level's chunk yet, the tile is built from the levels above (as
 * the panel's own ground is) and said to be `partial`; the chunk is asked for ([want]), and when
 * it comes the tile is built again in place. A tile is split into finer ones only where the finer
 * level's chunk is here: until then the coarser tile stands, and nothing is ever left blank.
 */
class Terrain(private val stage: Stage) {
    companion object {
        const val N = 128
        const val LEVELS = 8
        private const val SIDE = N + 1
        private const val VERTICES = SIDE * SIDE + 4 * SIDE
        private const val STRIDE = 40
        private const val MAX_TILES = 220
        /** Samples read beyond each edge of a tile: what the shadows look through near the tile. */
        private const val BORDER = 48
        /** Beyond that the shadows look through every fourth sample, this many of them each way. */
        private const val FAR_STEP = 4
        private const val FAR_REACH = 48
        private const val FAR_SIDE = N / FAR_STEP + 1 + 2 * FAR_REACH
        private const val BLOCK = 75
        /** The sun's bearing may move this far, in degrees, before a tile's shadows are worked out again. */
        private const val SHADOW_TURN = .6
        /** How far the sun may rise or sink (as a tangent) before a tile's shadows are worked out again. */
        private const val SHADOW_RISE = .015f
        /** Each side of the sun's height, the band in which a tile's shadow numbers are exact: the soft edge (materials/terrain.mat) and SHADOW_RISE, with room to spare. */
        private const val SHADOW_BAND = .085f
        private val RINGS = intArrayOf(1, 3, 6)
        private val RING_WEIGHT = floatArrayOf(.25f, .35f, .40f)
    }

    private class Tile(val level: Int, val row: Int, val col: Int) {
        /** 0 asked for, 1 built and waiting for the drawing thread, 2 drawn from, 3 gone. */
        @Volatile var state = 0
        var bytes: ByteBuffer? = null
        /** The sun's bearing its shadows were worked out for; not a number when they were not. */
        @Volatile var shadowsFor = Double.NaN
        @Volatile var shadowsTan = 0f
        /** Its vertices worked out again for a sun that has moved, waiting for the drawing thread. */
        @Volatile var fresh: ByteBuffer? = null
        @Volatile var freshFor = Double.NaN
        @Volatile var freshTan = 0f
        @Volatile var stale = false
        /** Built with some of its samples from a coarser level than its own: built again when they come. */
        @Volatile var partial = false
        /** The chunks of its own level it was built without (Native keys). */
        @Volatile var lacking: LongArray? = null
        /** Being built again for the ground that has come, not for the sun. */
        @Volatile var redo = false
        // One worker builds a tile at a time: a redo and a shadow rebuild taken by two workers
        // would otherwise mix one's vertices with the other's box.
        val building = java.util.concurrent.atomic.AtomicBoolean(false)
        @Volatile var freshBox: FloatArray? = null
        val centre = DoubleArray(3)
        var radius = 0.0
        var box = FloatArray(6)
        var entity = 0
        var vertices: VertexBuffer? = null
        var shown = false
        var usedAt = 0L
        var drawnAt = 0L
        var wanted = 0.0
        val key get() = (level.toLong() shl 56) or (row.toLong() shl 28) or col.toLong()
    }

    val material: MaterialInstance = stage.instance("terrain")
    private val indices: IndexBuffer
    private val tiles = HashMap<Long, Tile>()
    private val built = ConcurrentLinkedQueue<Tile>()
    private val asked = PriorityBlockingQueue<Tile>(64) { a, b -> a.wanted.compareTo(b.wanted) }
    /** Tiles drawn with shadows for where the sun was: worked out again when nothing new is waiting. */
    private val staleTiles = ConcurrentLinkedQueue<Tile>()
    /** The sun's direction (east, up, south), for the shadows the ground throws on itself. */
    @Volatile private var sunEast = 0f
    @Volatile private var sunUp = -1f
    @Volatile private var sunSouth = 0f
    @Volatile private var sunTan = 0f
    @Volatile private var sunBearing = Double.NaN
    private val drawn = ArrayList<Tile>()
    private val wantedNow = ArrayList<Tile>()
    private var hasData = false
    /** What the phone knows of each chunk asked about since the ground last changed: its GroundKind. */
    private val kinds = HashMap<Long, Int>()
    private var kindsFor = -1
    private var groundSeen = -1
    private var lackingWantedAt = 0L
    private var groundCheckedAt = 0L
    /**
     * Told of each chunk the ground wants and the phone does not have: its key (Native.key) and how
     * far it is from the eye, in metres. Called on the drawing thread and the builders'; set by the
     * app to its stream of the panel's ground. Null on the showcase page, whose region is whole.
     */
    val want: ((Long, Double) -> Unit)? get() = GroundHooks.want
    private var loadingSince = 0L
    private var waiting = false
    @Volatile private var anchor = Anchor(0.0, 0.0)
    @Volatile private var generation = 0
    private var running = true
    private var frame = 0L
    private val camera = DoubleArray(3)
    private val turn = DoubleArray(9)
    private val matrix = FloatArray(16)
    /** How finely the ground is drawn: a tile is split when the eye is nearer than this many of its widths. */
    var detail = 1.5
    /** How many tiles the last frame drew, and how many are kept. */
    var shownCount = 0; private set
    val keptCount get() = tiles.size
    /** True when the phone has terrain: a copy of the panel's store, or a region. Without it the ground is flat and plain. */
    val present get() = hasData

    /** True when the phone knows the ground under this place, at its coarsest level at least. Elsewhere the app knows nothing of it. */
    fun covers(latitude: Double, longitude: Double): Boolean {
        if (!hasData) return false
        val step = 3.0 * (1 shl (LEVELS - 1)) * 2 * N / 3600.0
        val k = kind(LEVELS - 1, Math.floor((90 - latitude) / step).toInt(), Math.floor((longitude + 180) / step).toInt())
        return k == 0 || k == 1
    }

    private val workers = Array(2) { Thread({ work(it) }, "th-terrain-$it").apply { start() } }

    /**
     * Where the sun is (east, up, south; a unit vector). The ground's shadows are worked out for its
     * bearing and are exact for a band about its height; within that band the height is the
     * material's business, so a shadow grows and shrinks every frame, and a tile is done again only
     * when the sun has turned or climbed a little.
     */
    fun sun(east: Float, up: Float, south: Float) {
        sunEast = east; sunUp = up; sunSouth = south
        sunTan = up / max(.001f, sqrt(east * east + south * south))
        sunBearing = if (up > -.06f) Math.toDegrees(Math.atan2(east.toDouble(), -south.toDouble())) else Double.NaN
    }

    private fun moved(t: Tile) = turned(t.shadowsFor, sunBearing) || (!sunBearing.isNaN() && Math.abs(t.shadowsTan - sunTan) > SHADOW_RISE)

    private fun turned(a: Double, b: Double): Boolean {
        if (a.isNaN() && b.isNaN()) return false
        if (a.isNaN() || b.isNaN()) return true
        val d = Math.abs(a - b) % 360.0
        return (if (d > 180) 360 - d else d) > SHADOW_TURN
    }

    init {
        // One list of triangles for every tile: the grid, then a skirt down each edge to hide the joins.
        val count = N * N * 6 + 4 * N * 12
        val ib = ByteBuffer.allocateDirect(count * 2).order(ByteOrder.nativeOrder())
        for (i in 0 until N) for (j in 0 until N) {
            val a = i * SIDE + j; val b = a + SIDE
            ib.putShort(a.toShort()); ib.putShort(b.toShort()); ib.putShort((a + 1).toShort())
            ib.putShort((a + 1).toShort()); ib.putShort(b.toShort()); ib.putShort((b + 1).toShort())
        }
        for (edge in 0 until 4) for (k in 0 until N) {
            val a = edgeVertex(edge, k); val b = edgeVertex(edge, k + 1)
            val c = SIDE * SIDE + edge * SIDE + k; val d = c + 1
            // Both ways round: a skirt is seen from either side.
            for (v in intArrayOf(a, c, b, b, c, d, a, b, c, b, d, c)) ib.putShort(v.toShort())
        }
        ib.flip()
        indices = IndexBuffer.Builder().indexCount(count).bufferType(IndexBuffer.Builder.IndexType.USHORT).build(stage.engine)
        indices.setBuffer(stage.engine, ib)
    }

    private fun edgeVertex(edge: Int, k: Int) = when (edge) {
        0 -> k
        1 -> N * SIDE + k
        2 -> k * SIDE
        else -> k * SIDE + N
    }

    private fun key(level: Int, row: Int, col: Int) = (level.toLong() shl 56) or (row.toLong() shl 28) or col.toLong()

    /** The terrain data changed (a region was loaded or cleared): everything is built again. */
    fun reload() {
        generation++
        asked.clear()
        staleTiles.clear()
        for (t in tiles.values) destroy(t)
        tiles.clear()
        drawn.clear()
        kinds.clear()
        kindsFor = -1
        hasData = Native.groundTag() != 0 || Native.hasRegion()
    }

    /** How many tiles are held now, drawn or not: at most MAX_TILES and a few. */
    val held get() = tiles.size

    private fun destroy(t: Tile) {
        t.state = 3
        if (t.entity != 0) {
            if (t.shown) stage.scene.remove(t.entity)
            stage.engine.destroyEntity(t.entity)
            EntityManager.get().destroy(t.entity)
            t.entity = 0
        }
        t.vertices?.let { stage.engine.destroyVertexBuffer(it) }
        t.vertices = null
        t.bytes = null
    }

    /**
     * What the phone knows of a chunk (not a tile: a chunk is two tiles a side): its GroundKind, or
     * Native.MISSING. `col` may be past 180° either way (the tiles are chosen around the eye): it is
     * the chunk on the world that is looked up (chunkKey).
     */
    private fun kind(level: Int, row: Int, col: Int): Int {
        val serial = Native.groundSerial()
        if (serial != kindsFor) { kinds.clear(); kindsFor = serial }
        val c = Geo.chunkCol(level, col)
        return kinds.getOrPut(Native.key(level, row, c)) { Native.groundKind(level, row, c) }
    }

    /** The key a chunk is asked for by: its column brought onto the world, as kind() looks it up. */
    private fun chunkKey(level: Int, row: Int, col: Int) = Native.key(level, row, Geo.chunkCol(level, col))

    /**
     * Chooses and places this frame's tiles. The eye is at (latitude, longitude, metres above the
     * geoid). Returns the anchor the frame is laid out around.
     */
    fun frame(latitude: Double, longitude: Double, altitude: Double): Anchor {
        frame++
        // Re-anchor when the aircraft has flown far from the old one: single-precision vertex positions stay exact.
        if (Geo.distance(anchor.latitude, anchor.longitude, latitude, longitude) > 150000.0 || (frame == 1L)) {
            anchor = Anchor(Math.round(latitude * 4) / 4.0, Math.round(longitude * 4) / 4.0)
            generation++
            loadingSince = android.os.SystemClock.elapsedRealtime()
            asked.clear()
            staleTiles.clear()
            for (t in tiles.values) destroy(t)
            tiles.clear()
            drawn.clear()
        }
        val a = anchor
        a.place(latitude, longitude, altitude, camera)
        a.frame(latitude, longitude, turn)

        // What the worker has finished becomes something to draw.
        var made = 0
        while (made < 3) {
            val t = built.poll() ?: break
            if (tiles[t.key] !== t) continue
            if (t.state == 2) {
                // Its shadows for where the sun is now, or the ground that has come since: the same
                // vertices, given new numbers, and a box that holds them.
                val fresh = t.fresh ?: continue
                t.vertices?.setBufferAt(stage.engine, 0, fresh)
                t.freshBox?.let {
                    t.box = it
                    val rm = stage.engine.renderableManager
                    rm.setAxisAlignedBoundingBox(rm.getInstance(t.entity), Box(it[0], it[1], it[2], it[3], it[4], it[5]))
                }
                t.freshBox = null
                t.shadowsFor = t.freshFor
                t.shadowsTan = t.freshTan
                t.fresh = null
                t.stale = false
                made++
                continue
            }
            if (t.state != 1) continue
            adopt(t)
            made++
        }

        // Ground has come: the tiles built without it are built again, nearest first, a few times a
        // second at most, and each shows what it had until then.
        val groundNow = Native.groundSerial()
        val clockNow = android.os.SystemClock.elapsedRealtime()
        // What the partial tiles still lack is wanted again now and then: a chunk asked for while the
        // panel was out of reach, or that the panel could not read, is not forgotten.
        if (clockNow - lackingWantedAt >= 5000) {
            lackingWantedAt = clockNow
            val w = want
            if (w != null) for (t in tiles.values) {
                if (!t.partial || t.state != 2) continue
                val lacking = t.lacking ?: continue
                for (key in lacking) if (kind(Native.levelOf(key), Native.rowOf(key), Native.colOf(key)) == Native.MISSING) w(key, t.wanted)
            }
        }
        if (groundNow != groundSeen) {
            val clock = clockNow
            if (clock - groundCheckedAt >= 400) {
                groundSeen = groundNow
                groundCheckedAt = clock
                for (t in tiles.values) {
                    if (!t.partial || t.state != 2 || t.redo) continue
                    val lacking = t.lacking ?: continue
                    if (lacking.any { kind(Native.levelOf(it), Native.rowOf(it), Native.colOf(it)) != Native.MISSING }) { t.redo = true; asked.add(t) }
                }
            }
        }
        wantedNow.clear()
        waiting = false
        if (hasData) {
            // How far the ground can be seen: to the horizon, and the high ground beyond it.
            val range = min(650000.0, sqrt(2 * Geo.RADIUS * max(altitude, 10.0)) + 240000.0)
            val step = 3.0 * (1 shl (LEVELS - 1)) * N / 3600.0
            val dLat = Math.toDegrees(range / Geo.RADIUS)
            val dLon = dLat / max(.2, cos(Math.toRadians(latitude)))
            val r0 = ((90 - (latitude + dLat)) / step).toInt().coerceAtLeast(0)
            val r1 = ((90 - (latitude - dLat)) / step).toInt()
            val c0 = Math.floor((longitude - dLon + 180) / step).toInt()
            val c1 = Math.floor((longitude + dLon + 180) / step).toInt()
            for (r in r0..r1) for (c in c0..c1) choose(LEVELS - 1, r, c)
        }

        // Show what was chosen, hide what was not, and put each where the eye sees it.
        // A tile whose four quarters have taken its place is still looked at each frame, so "looked at"
        // is not "drawn": it must leave the scene, or it stays where it last was, in front of the eye.
        for (t in wantedNow) t.drawnAt = frame
        for (t in drawn) if (t.drawnAt != frame && t.shown) { stage.scene.remove(t.entity); t.shown = false }
        drawn.clear()
        val tm = stage.engine.transformManager
        for (t in wantedNow) {
            if (!t.shown) { stage.scene.addEntity(t.entity); t.shown = true }
            val x = t.centre[0] - camera[0]; val y = t.centre[1] - camera[1]; val z = t.centre[2] - camera[2]
            // `turn` has rows east, up, south of the eye's own frame: a point's east is row 0 dot it.
            matrix[0] = turn[0].toFloat(); matrix[1] = turn[3].toFloat(); matrix[2] = turn[6].toFloat(); matrix[3] = 0f
            matrix[4] = turn[1].toFloat(); matrix[5] = turn[4].toFloat(); matrix[6] = turn[7].toFloat(); matrix[7] = 0f
            matrix[8] = turn[2].toFloat(); matrix[9] = turn[5].toFloat(); matrix[10] = turn[8].toFloat(); matrix[11] = 0f
            matrix[12] = (turn[0] * x + turn[1] * y + turn[2] * z).toFloat()
            matrix[13] = (turn[3] * x + turn[4] * y + turn[5] * z).toFloat()
            matrix[14] = (turn[6] * x + turn[7] * y + turn[8] * z).toFloat()
            matrix[15] = 1f
            tm.setTransform(tm.getInstance(t.entity), matrix)
            drawn.add(t)
            if (!t.stale && moved(t)) { t.stale = true; staleTiles.add(t) }
        }
        shownCount = drawn.size
        // Said once after each fresh start: how long the ground took to come in whole.
        if (loadingSince != 0L && !waiting && drawn.isNotEmpty() && asked.isEmpty() && built.isEmpty()) {
            android.util.Log.i("TrueHorizon", "start: ground in full ${android.os.SystemClock.elapsedRealtime() - loadingSince} ms after it was first asked for, ${drawn.size} tiles")
            loadingSince = 0L
        }
        if (tiles.size > MAX_TILES) trim()
        return a
    }

    /** Where a point is in the eye's own frame (east, up, south of the eye), for things placed over the ground. */
    fun toEye(a: Anchor, latitude: Double, longitude: Double, height: Double, out: FloatArray, at: Int = 0) {
        a.place(latitude, longitude, height, scratch)
        val x = scratch[0] - camera[0]; val y = scratch[1] - camera[1]; val z = scratch[2] - camera[2]
        out[at] = (turn[0] * x + turn[1] * y + turn[2] * z).toFloat()
        out[at + 1] = (turn[3] * x + turn[4] * y + turn[5] * z).toFloat()
        out[at + 2] = (turn[6] * x + turn[7] * y + turn[8] * z).toFloat()
    }

    private val scratch = DoubleArray(3)

    /**
     * Where the eye is, with no ground asked for or drawn: for what is placed in the sky (the flight director's
     * path) where the phone has no ground for the place. The anchor stays where it was; places are worked out in
     * double precision from it, so one far away costs nothing that shows.
     */
    fun eyeOnly(latitude: Double, longitude: Double, altitude: Double) {
        anchor.place(latitude, longitude, altitude, camera)
        anchor.frame(latitude, longitude, turn)
    }

    /** Goes up when the anchor moves: what is placed around it must be built again. */
    val anchorSerial get() = generation
    val anchorNow get() = anchor

    /** The transform that puts something built around `centre` (a place in the anchor's frame) where the eye sees it. */
    fun matrixFor(centre: DoubleArray, out: FloatArray) {
        val x = centre[0] - camera[0]; val y = centre[1] - camera[1]; val z = centre[2] - camera[2]
        out[0] = turn[0].toFloat(); out[1] = turn[3].toFloat(); out[2] = turn[6].toFloat(); out[3] = 0f
        out[4] = turn[1].toFloat(); out[5] = turn[4].toFloat(); out[6] = turn[7].toFloat(); out[7] = 0f
        out[8] = turn[2].toFloat(); out[9] = turn[5].toFloat(); out[10] = turn[8].toFloat(); out[11] = 0f
        out[12] = (turn[0] * x + turn[1] * y + turn[2] * z).toFloat()
        out[13] = (turn[3] * x + turn[4] * y + turn[5] * z).toFloat()
        out[14] = (turn[6] * x + turn[7] * y + turn[8] * z).toFloat()
        out[15] = 1f
    }

    private fun tile(level: Int, row: Int, col: Int, wanted: Double): Tile {
        val k = key(level, row, col)
        tiles[k]?.let { return it }
        val t = Tile(level, row, col)
        t.wanted = wanted
        tiles[k] = t
        asked.add(t)
        return t
    }

    private fun ready(level: Int, row: Int, col: Int, wanted: Double): Boolean {
        val t = tile(level, row, col, wanted)
        t.usedAt = frame
        return t.state == 2
    }

    private fun choose(level: Int, row: Int, col: Int) {
        val seconds = 3.0 * (1 shl level)
        val span = seconds * N / 3600.0
        val lat = 90 - (row + .5) * span
        if (lat - span / 2 > 90 || lat + span / 2 < -90) return
        val lon = -180 + (col + .5) * span
        val width = span * 111195.0
        anchor.place(lat, lon, 0.0, scratch)
        val dx = scratch[0] - camera[0]; val dy = scratch[1] - camera[1]; val dz = scratch[2] - camera[2]
        val distance = max(0.0, sqrt(dx * dx + dy * dy + dz * dz) - width * .75)
        if (distance > 700000.0) return
        if (level == LEVELS - 1) {
            // Nothing at all known here yet: no tile, rather than one of made-up ground. Asked for first.
            val top = kind(level, row shr 1, col shr 1)
            if (top != 0 && top != 1) {
                if (top == Native.MISSING) want?.invoke(chunkKey(level, row shr 1, col shr 1), distance)
                return
            }
        }
        val t = tile(level, row, col, distance)
        t.usedAt = frame
        t.wanted = distance
        var split = level > 0 && distance < width * detail
        if (split) {
            val r = row * 2; val c = col * 2
            // The four finer tiles are of one chunk of the level below: (row, col). Water, or a level
            // the store has nothing of there, says no more than this tile. A chunk not here yet is
            // asked for, and this tile stands until it comes.
            val finer = kind(level - 1, row, col)
            if (finer == Native.MISSING) want?.invoke(chunkKey(level - 1, row, col), distance)
            if (finer != 0) split = false
            else {
                var all = true
                for (i in 0 until 4) if (!ready(level - 1, r + (i shr 1), c + (i and 1), distance)) all = false
                if (!all) waiting = true
                if (all) {
                    for (i in 0 until 4) choose(level - 1, r + (i shr 1), c + (i and 1))
                    return
                }
            }
        }
        if (t.state == 2) wantedNow.add(t)
    }

    private fun adopt(t: Tile) {
        val e = stage.engine
        val vb = VertexBuffer.Builder().bufferCount(1).vertexCount(VERTICES)
            .attribute(VertexBuffer.VertexAttribute.POSITION, 0, VertexBuffer.AttributeType.FLOAT3, 0, STRIDE)
            .attribute(VertexBuffer.VertexAttribute.CUSTOM0, 0, VertexBuffer.AttributeType.BYTE4, 12, STRIDE)
            .normalized(VertexBuffer.VertexAttribute.CUSTOM0)
            .attribute(VertexBuffer.VertexAttribute.UV0, 0, VertexBuffer.AttributeType.FLOAT2, 16, STRIDE)
            .attribute(VertexBuffer.VertexAttribute.UV1, 0, VertexBuffer.AttributeType.FLOAT2, 24, STRIDE)
            .attribute(VertexBuffer.VertexAttribute.CUSTOM1, 0, VertexBuffer.AttributeType.FLOAT2, 32, STRIDE)
            .build(e)
        vb.setBufferAt(e, 0, t.bytes!!)
        t.bytes = null
        t.vertices = vb
        t.entity = EntityManager.get().create()
        val b = t.box
        RenderableManager.Builder(1).geometry(0, RenderableManager.PrimitiveType.TRIANGLES, vb, indices)
            .material(0, material).boundingBox(Box(b[0], b[1], b[2], b[3], b[4], b[5]))
            .castShadows(false).receiveShadows(false).priority(4).build(e, t.entity)
        e.transformManager.create(t.entity)
        t.state = 2
    }

    /** Lets go of the tiles least recently wanted. */
    private fun trim() {
        val old = tiles.values.filter { it.usedAt < frame - 240 }.sortedBy { it.usedAt }
        for (t in old.take(tiles.size - MAX_TILES + 20)) {
            asked.remove(t)
            staleTiles.remove(t)
            destroy(t)
            tiles.remove(t.key)
        }
    }

    // ---- Building a tile (the workers' threads) --------------------------------------------------
    private fun work(which: Int) {
        // Well below the thread that draws: building ground must never cost the picture a frame.
        android.os.Process.setThreadPriority(8)
        // The tile's samples and a border of BORDER more all round. The slope needs one beyond each edge,
        // the shading of hollows and ridges looks 6 out, the water's edge 2, and the shadows look as far
        // as the border goes and then through a coarser window far beyond it. A point on an edge reads
        // the same samples whichever tile it is built for, so no seam shows between tiles.
        val n = SIDE + 2 * BORDER
        val heights = ShortArray(n * n)
        val block = ShortArray(BLOCK * BLOCK)
        val missed = LongArray(33)  // A count, then the chunks missed: of the tile's level and the coarser ones standing in.
        val lacking = ArrayList<Long>()
        val far = ShortArray(FAR_SIDE * FAR_SIDE)
        val sky = FloatArray(SIDE * SIDE)
        val cover = FloatArray(n * n)
        val place = DoubleArray(3)
        val sinLat = DoubleArray(SIDE); val cosLat = DoubleArray(SIDE)
        val sinLon = DoubleArray(SIDE); val cosLon = DoubleArray(SIDE)
        while (running) {
            var t = try { asked.poll(150, java.util.concurrent.TimeUnit.MILLISECONDS) } catch (_: InterruptedException) { return }
            // Shadows are done again by one worker only, a tile at a time with a breath between: there is no hurry.
            if (t == null) {
                if (which != 0) continue
                t = staleTiles.poll() ?: continue
            }
            // Another worker has it: that one sees to a redo asked meanwhile (below).
            if (!t.building.compareAndSet(false, true)) continue
            try {
                build(t, which, n, heights, block, missed, lacking, far, sky, cover, place, sinLat, cosLat, sinLon, cosLon)
            } catch (_: InterruptedException) {
                return
            } finally {
                t.building.set(false)
                // Ground came while it was being built: once more, with it.
                if (t.redo && t.state == 2) asked.add(t)
            }
        }
    }

    private fun build(t: Tile, which: Int, n: Int, heights: ShortArray, block: ShortArray, missed: LongArray, lacking: ArrayList<Long>,
                      far: ShortArray, sky: FloatArray, cover: FloatArray, place: DoubleArray,
                      sinLat: DoubleArray, cosLat: DoubleArray, sinLon: DoubleArray, cosLon: DoubleArray) {
        run {
            val again = t.state == 2
            if (t.state != 0 && !again) return
            val redo = again && t.redo
            if (again && !redo && !moved(t)) { t.stale = false; return }
            if (redo) t.redo = false
            val a = anchor
            val born = generation
            val seconds = 3.0 * (1 shl t.level)
            val row0 = t.row * N; val col0 = t.col * N
            // Read a block at a time, noting what came from a coarser level and which of this level's
            // chunks the phone does not have: they are asked for, nearest first, as the tile is.
            var found = 0
            lacking.clear()
            for (br in 0 until n / BLOCK) for (bc in 0 until n / BLOCK) {
                found = found or Native.heights(t.level, row0 - BORDER + br * BLOCK, col0 - BORDER + bc * BLOCK, BLOCK, 1, block, missed)
                for (i in 1..missed[0].toInt()) {
                    if (missed[i] !in lacking) lacking.add(missed[i])
                    want?.invoke(missed[i], t.wanted)
                }
                for (y in 0 until BLOCK) System.arraycopy(block, y * BLOCK, heights, (br * BLOCK + y) * n + bc * BLOCK, BLOCK)
            }
            val partial = found and (Native.COARSER or Native.NOTHING) != 0
            val lackingNow = if (partial) lacking.toLongArray() else null
            val bearing = sunBearing
            val se = sunEast; val ss = sunSouth; val tan = sunTan
            val shadows = !bearing.isNaN()
            var highest = -32768
            if (shadows) {
                Native.heights(t.level, row0 - FAR_REACH * FAR_STEP, col0 - FAR_REACH * FAR_STEP, FAR_SIDE, FAR_STEP, far, null)
                for (v in far) { val h = v.toInt() and -2; if (h > highest) highest = h }
                for (v in heights) { val h = v.toInt() and -2; if (h > highest) highest = h }
            }
            val bytes = ByteBuffer.allocateDirect(VERTICES * STRIDE).order(ByteOrder.nativeOrder())
            val latMid = 90 - (row0 + N / 2) * seconds / 3600.0
            val lonMid = -180 + (col0 + N / 2) * seconds / 3600.0
            a.place(latMid, lonMid, 0.0, t.centre)
            for (i in 0 until SIDE) {
                val lat = Math.toRadians(90 - (row0 + i) * seconds / 3600.0)
                sinLat[i] = sin(lat); cosLat[i] = cos(lat)
                val lon = Math.toRadians(-180 + (col0 + i) * seconds / 3600.0)
                sinLon[i] = sin(lon); cosLon[i] = cos(lon)
            }
            // The water's edge. A sample says water or land and nothing between, so drawn as it stands a
            // shore is a staircase. Each sample is given a number instead: the share of water among it and
            // its neighbours, made into -1 (land all round) to 1 (water all round), and held to its own side
            // of nought, so no sample changes what it is. The shore is drawn where that number crosses
            // nought (materials/terrain.mat), which runs between the samples in a smooth line.
            val w0 = BORDER - 3; val w1 = n - BORDER + 3
            for (i in w0 until w1) for (j in w0 until w1) {
                val at = i * n + j
                var sum = 0
                sum += (heights[at - n - 1].toInt() and 1) + 2 * (heights[at - n].toInt() and 1) + (heights[at - n + 1].toInt() and 1)
                sum += 2 * (heights[at - 1].toInt() and 1) + 4 * (heights[at].toInt() and 1) + 2 * (heights[at + 1].toInt() and 1)
                sum += (heights[at + n - 1].toInt() and 1) + 2 * (heights[at + n].toInt() and 1) + (heights[at + n + 1].toInt() and 1)
                val v = sum / 8f - 1f
                cover[at] = if (heights[at].toInt() and 1 != 0) max(v, .16f) else min(v, -.16f)
            }
            // Water that runs corner to corner between two land samples would be cut where the triangles
            // join the land samples: one of the two is let through, so a narrow river stays one river.
            for (i in w0 until w1 - 1) for (j in w0 until w1 - 1) {
                val at = i * n + j
                if (heights[at].toInt() and 1 != 0 && heights[at + n + 1].toInt() and 1 != 0 &&
                    heights[at + 1].toInt() and 1 == 0 && heights[at + n].toInt() and 1 == 0) {
                    cover[at + 1] = max(cover[at + 1], .05f)
                }
            }
            // The grid's own coordinates: minutes of arc from a whole minute near the tile, so they stay exact.
            val gridLon = Math.floor((-180 + col0 * seconds / 3600.0) * 60)
            val gridLat = Math.floor((90 - (row0 + N) * seconds / 3600.0) * 60)
            val north = seconds * 30.8874796
            // How high the ground stands toward the sun from each place, as the tangent of the angle up to
            // it: the sun is hidden there while it is lower than that. Worked out at every other sample and
            // shared out between, which is finer than a shadow's soft edge needs. Each march looks a sample
            // further, then two, then four at a time, on through the far window; and it stops as soon as the
            // answer is settled for where the sun is: already hidden by a clear margin, or no ground in
            // reach high enough to hide it.
            if (shadows) {
                val lit = tan - SHADOW_BAND; val hid = tan + SHADOW_BAND
                val flat = sqrt((se * se + ss * ss).toDouble()).coerceAtLeast(1e-4)
                for (i in 0 until SIDE step 2) {
                    val east = north * max(.05, cosLat[i])
                    val stride = min(east, north)
                    val dCol = (se / flat * stride / east).toFloat()
                    val dRow = (ss / flat * stride / north).toFloat()
                    val bend = (stride / (2 * Geo.RADIUS)).toFloat()
                    val pace = stride.toFloat()
                    for (j in 0 until SIDE step 2) {
                        val h = (heights[(i + BORDER) * n + (j + BORDER)].toInt() and -2).toFloat()
                        val room = highest - h
                        var skyline = -.25f
                        var k = 1
                        var fr = i + BORDER + dRow; var fc = j + BORDER + dCol
                        while (fr >= 0f && fc >= 0f && fr < n - 1 && fc < n - 1) {
                            if (skyline > hid || room / (pace * k) - bend * k < lit) break
                            val r = fr.toInt(); val c = fc.toInt()
                            val u = fc - c; val w = fr - r
                            val p = r * n + c
                            val top = (heights[p].toInt() and -2) * (1 - u) + (heights[p + 1].toInt() and -2) * u
                            val low = (heights[p + n].toInt() and -2) * (1 - u) + (heights[p + n + 1].toInt() and -2) * u
                            val tangent = (top * (1 - w) + low * w - h) / (pace * k) - bend * k
                            if (tangent > skyline) skyline = tangent
                            val step = if (k < 4) 1 else if (k < 12) 2 else 4
                            k += step; fr += step * dRow; fc += step * dCol
                        }
                        // On through the far window, from where the near one ended: every other of its samples.
                        var gr = (i + FAR_REACH * FAR_STEP + dRow * k) / FAR_STEP
                        var gc = (j + FAR_REACH * FAR_STEP + dCol * k) / FAR_STEP
                        while (gr >= 0f && gc >= 0f && gr < FAR_SIDE - 1 && gc < FAR_SIDE - 1) {
                            if (skyline > hid || room / (pace * k) - bend * k < lit) break
                            val r = gr.toInt(); val c = gc.toInt()
                            val u = gc - c; val w = gr - r
                            val p = r * FAR_SIDE + c
                            val top = (far[p].toInt() and -2) * (1 - u) + (far[p + 1].toInt() and -2) * u
                            val low = (far[p + FAR_SIDE].toInt() and -2) * (1 - u) + (far[p + FAR_SIDE + 1].toInt() and -2) * u
                            val tangent = (top * (1 - w) + low * w - h) / (pace * k) - bend * k
                            if (tangent > skyline) skyline = tangent
                            k += 2 * FAR_STEP
                            gr += 2 * dRow; gc += 2 * dCol
                        }
                        // Kept within the band: what is stored is then the true figure held between two limits,
                        // whichever step the march stopped at, so doing a tile again never moves a shadow's edge.
                        sky[i * SIDE + j] = skyline.coerceIn(lit, hid)
                    }
                }
                for (i in 0 until SIDE step 2) for (j in 1 until SIDE step 2) sky[i * SIDE + j] = (sky[i * SIDE + j - 1] + sky[i * SIDE + j + 1]) / 2
                for (i in 1 until SIDE step 2) for (j in 0 until SIDE) sky[i * SIDE + j] = (sky[(i - 1) * SIDE + j] + sky[(i + 1) * SIDE + j]) / 2
            } else java.util.Arrays.fill(sky, -.25f)
            var x0 = Float.MAX_VALUE; var y0 = Float.MAX_VALUE; var z0 = Float.MAX_VALUE
            var x1 = -Float.MAX_VALUE; var y1 = -Float.MAX_VALUE; var z1 = -Float.MAX_VALUE
            for (i in 0 until SIDE) {
                val east = north * max(.05, cosLat[i])
                val v = ((90 - (row0 + i) * seconds / 3600.0) * 60).toFloat()
                for (j in 0 until SIDE) {
                    val at = (i + BORDER) * n + (j + BORDER)
                    val raw = heights[at].toInt()
                    val h = (raw and -2).toFloat()
                    a.place(sinLat[i], cosLat[i], sinLon[j], cosLon[j], h.toDouble(), place, 0)
                    val x = (place[0] - t.centre[0]).toFloat()
                    val y = (place[1] - t.centre[1]).toFloat()
                    val z = (place[2] - t.centre[2]).toFloat()
                    if (x < x0) x0 = x; if (x > x1) x1 = x
                    if (y < y0) y0 = y; if (y > y1) y1 = y
                    if (z < z0) z0 = z; if (z > z1) z1 = z
                    // The slope, from the samples either side.
                    val de = ((heights[at + 1].toInt() and -2) - (heights[at - 1].toInt() and -2)) / (2 * east)
                    val dn = ((heights[at - n].toInt() and -2) - (heights[at + n].toInt() and -2)) / (2 * north)
                    val length = sqrt(de * de + dn * dn + 1)
                    // How the ground stands to the ground around it, at three distances: above 0 in a hollow,
                    // below on a ridge, as the mean slope up to the ring around it. The light is dimmed by it
                    // (materials/terrain.mat), which is what makes a valley read as a valley.
                    var open = 0f
                    for (k in 0 until 3) {
                        val r = RINGS[k]
                        var sum = 0
                        sum += (heights[at - r].toInt() and -2); sum += (heights[at + r].toInt() and -2)
                        sum += (heights[at - r * n].toInt() and -2); sum += (heights[at + r * n].toInt() and -2)
                        sum += (heights[at - r * n - r].toInt() and -2); sum += (heights[at - r * n + r].toInt() and -2)
                        sum += (heights[at + r * n - r].toInt() and -2); sum += (heights[at + r * n + r].toInt() and -2)
                        open += RING_WEIGHT[k] * (sum / 8f - h) / (r * north.toFloat() * 1.2f)
                    }
                    val skyline = sky[i * SIDE + j]
                    bytes.putFloat(x); bytes.putFloat(y); bytes.putFloat(z)
                    // The slope's east and north (its up follows from them), the water's edge, and the hollow.
                    bytes.put((-de / length * 127).toInt().toByte())
                    bytes.put((dn / length * 127).toInt().toByte())
                    bytes.put((cover[at] * 127).toInt().toByte())
                    bytes.put((open.coerceIn(-1f, 1f) * 127).toInt().toByte())
                    bytes.putFloat(h); bytes.putFloat(skyline)
                    bytes.putFloat(((-180 + (col0 + j) * seconds / 3600.0) * 60).toFloat()); bytes.putFloat(v)
                    bytes.putFloat(((-180 + (col0 + j) * seconds / 3600.0) * 60 - gridLon).toFloat())
                    bytes.putFloat(((90 - (row0 + i) * seconds / 3600.0) * 60 - gridLat).toFloat())
                }
            }
            // The skirts: each edge again, lower.
            val drop = (seconds * N * 30.9 * .03 + 40).toFloat()
            for (edge in 0 until 4) for (k in 0 until SIDE) {
                val from = edgeVertex(edge, k) * STRIDE
                for (b in 0 until STRIDE) bytes.put(bytes.get(from + b))
                val at = bytes.position() - STRIDE
                bytes.putFloat(at + 4, bytes.getFloat(at + 4) - drop)
            }
            y0 -= drop
            bytes.flip()
            if (born != generation || t.state == 3) return
            val box = floatArrayOf((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2, (x1 - x0) / 2 + 1, (y1 - y0) / 2 + 1, (z1 - z0) / 2 + 1)
            if (again) {
                t.freshFor = bearing
                t.freshTan = tan
                t.freshBox = box
                t.partial = partial
                t.lacking = lackingNow
                t.fresh = bytes
                built.add(t)
                // The breath between: the sun takes minutes to turn as far as the shadows are allowed to lag.
                // Ground that has come is not kept waiting.
                if (!redo) Thread.sleep(120)
                return
            }
            t.box = box
            t.partial = partial
            t.lacking = lackingNow
            t.shadowsFor = bearing
            t.shadowsTan = tan
            t.bytes = bytes
            t.state = 1
            built.add(t)
        }
    }

    /** Stops the worker and lets go of every tile: the stage destroys the material next, and Filament wants nothing left using it. */
    fun destroy() {
        running = false
        for (w in workers) w.interrupt()
        generation++
        asked.clear()
        built.clear()
        staleTiles.clear()
        for (t in tiles.values) destroy(t)
        tiles.clear()
        drawn.clear()
        stage.engine.destroyIndexBuffer(indices)
    }
}

/**
 * What the app gives the ground's readers, set once as it starts (Session): where to ask for the
 * chunks the phone lacks, and a thread to read the ground on that is not the drawing thread's.
 * Left null on the showcase page, whose region is whole and in memory.
 */
object GroundHooks {
    @Volatile var want: ((Long, Double) -> Unit)? = null
    @Volatile var reader: ((() -> Unit) -> Unit)? = null
}
