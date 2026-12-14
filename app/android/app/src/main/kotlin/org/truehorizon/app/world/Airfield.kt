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
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sqrt

/**
 * What stands on the ground near the aircraft: the runways with their markings and lights, and
 * the obstacles. All of it is read from the same terrain store the panel uses (Native.runways,
 * Native.obstacles) and built around the terrain's anchor, so it sits exactly on the ground drawn.
 */
class Airfield(private val stage: Stage, private val terrain: Terrain) {
    val surfaces: MaterialInstance = stage.instance("solid")
    val lights: MaterialInstance = stage.instance("solid")

    private class Part(val entity: Int, val vertices: VertexBuffer, val indices: IndexBuffer)
    private var parts = arrayOfNulls<Part>(2)
    private var builtAnchor = -1
    private var builtLat = 0.0
    private var builtLon = 0.0
    private val matrix = FloatArray(16)
    private val zero = DoubleArray(3)

    private var bytes = ByteBuffer.allocateDirect(1).order(ByteOrder.nativeOrder())
    private var index = ByteBuffer.allocateDirect(1).order(ByteOrder.nativeOrder())
    private var count = 0
    private val a = DoubleArray(3); private val b = DoubleArray(3)

    /** Forgets what was built: the terrain store has changed. */
    fun reload() { builtAnchor = -1 }

    /**
     * What a build needs from the ground, read off the drawing thread (GroundHooks.reader): the
     * runways near, and the height of the ground under each end, which may mean a chunk read from
     * the phone's storage and unpacked. `lacking`: the finest chunks under runway ends not here yet.
     */
    private class Prepared(val latitude: Double, val longitude: Double, val runways: ByteArray, val near: IntArray,
                           val ends: FloatArray, val lacking: LongArray)
    @Volatile private var prepared: Prepared? = null
    @Volatile private var preparing = false
    // The finest chunks under runway ends that were not here when they were built: built again
    // when any of them has come.
    private var lacking = LongArray(0)
    private var lackingCheckedAt = 0L

    /** Once a frame, after the terrain's: builds what is near when the aircraft has moved on, and places it. */
    fun frame(latitude: Double, longitude: Double) {
        val now = android.os.SystemClock.elapsedRealtime()
        var groundCame = false
        if (lacking.isNotEmpty() && now - lackingCheckedAt > 1000) {
            lackingCheckedAt = now
            groundCame = lacking.any { Native.groundKind(0, Native.rowOf(it), Native.colOf(it)) != Native.MISSING }
            if (groundCame) lacking = LongArray(0)
        }
        if ((builtAnchor != terrain.anchorSerial || groundCame || Geo.distance(builtLat, builtLon, latitude, longitude) > 15000.0) && !preparing) {
            builtAnchor = terrain.anchorSerial
            builtLat = latitude; builtLon = longitude
            prepare(latitude, longitude)
        }
        prepared?.let {
            prepared = null
            lacking = it.lacking
            build(it)
        }
        terrain.matrixFor(zero, matrix)
        val tm = stage.engine.transformManager
        for (p in parts) if (p != null) tm.setTransform(tm.getInstance(p.entity), matrix)
    }

    private fun drop() {
        val e = stage.engine
        for (i in parts.indices) {
            val p = parts[i] ?: continue
            stage.scene.remove(p.entity)
            e.destroyEntity(p.entity)
            e.destroyVertexBuffer(p.vertices)
            e.destroyIndexBuffer(p.indices)
            EntityManager.get().destroy(p.entity)
            parts[i] = null
        }
    }

    private fun begin(vertices: Int) {
        bytes = ByteBuffer.allocateDirect(max(4, vertices) * STRIDE).order(ByteOrder.nativeOrder())
        index = ByteBuffer.allocateDirect(max(4, vertices) * 6).order(ByteOrder.nativeOrder())
        count = 0
    }

    // The way a light shines, when it shines one way only: set before the light's vertices are written.
    private var beamX = 0f; private var beamY = 0f; private var beamZ = 0f; private var beamed = 0f

    private fun vertex(x: Float, y: Float, z: Float, color: Int, glow: Float, clear: Float, size: Float, corner: Float) {
        if (bytes.remaining() < STRIDE) return
        bytes.putFloat(x); bytes.putFloat(y); bytes.putFloat(z)
        bytes.put((color ushr 16).toByte()); bytes.put((color ushr 8).toByte()); bytes.put(color.toByte()); bytes.put((color ushr 24).toByte())
        bytes.putFloat(glow); bytes.putFloat(clear); bytes.putFloat(size); bytes.putFloat(corner)
        bytes.putFloat(beamX); bytes.putFloat(beamY); bytes.putFloat(beamZ); bytes.putFloat(beamed)
        count++
    }

    private fun four() {
        if (index.remaining() < 24) return
        val k = count - 4
        index.putInt(k); index.putInt(k + 1); index.putInt(k + 2); index.putInt(k); index.putInt(k + 2); index.putInt(k + 3)
    }

    // A runway's own frame: `o` one end, `d` along it, `r` to the right, lengths in metres.
    private val o = FloatArray(3); private val d = FloatArray(3); private val r = FloatArray(3)

    /** A rectangle on the runway from `t0` to `t1` along it and `w0` to `w1` across. */
    private fun strip(t0: Float, t1: Float, w0: Float, w1: Float, color: Int) {
        if (bytes.remaining() < 4 * STRIDE) return
        vertex(o[0] + d[0] * t0 + r[0] * w0, o[1] + d[1] * t0, o[2] + d[2] * t0 + r[2] * w0, color, 0f, 0f, 0f, 0f)
        vertex(o[0] + d[0] * t0 + r[0] * w1, o[1] + d[1] * t0, o[2] + d[2] * t0 + r[2] * w1, color, 0f, 0f, 0f, 0f)
        vertex(o[0] + d[0] * t1 + r[0] * w1, o[1] + d[1] * t1, o[2] + d[2] * t1 + r[2] * w1, color, 0f, 0f, 0f, 0f)
        vertex(o[0] + d[0] * t1 + r[0] * w0, o[1] + d[1] * t1, o[2] + d[2] * t1 + r[2] * w0, color, 0f, 0f, 0f, 0f)
        four()
    }

    /** A four-sided patch of paint on the runway: each corner as metres along it and across. */
    private fun patch(t0: Float, w0: Float, t1: Float, w1: Float, t2: Float, w2: Float, t3: Float, w3: Float, color: Int) {
        if (bytes.remaining() < 4 * STRIDE) return
        vertex(o[0] + d[0] * t0 + r[0] * w0, o[1] + d[1] * t0, o[2] + d[2] * t0 + r[2] * w0, color, 0f, 0f, 0f, 0f)
        vertex(o[0] + d[0] * t1 + r[0] * w1, o[1] + d[1] * t1, o[2] + d[2] * t1 + r[2] * w1, color, 0f, 0f, 0f, 0f)
        vertex(o[0] + d[0] * t2 + r[0] * w2, o[1] + d[1] * t2, o[2] + d[2] * t2 + r[2] * w2, color, 0f, 0f, 0f, 0f)
        vertex(o[0] + d[0] * t3 + r[0] * w3, o[1] + d[1] * t3, o[2] + d[2] * t3 + r[2] * w3, color, 0f, 0f, 0f, 0f)
        four()
    }

    /**
     * One figure or letter of a runway's name, painted as runways paint them: plain strokes. Its
     * foot is at `t` metres from the end it names and its middle `w` metres across; `end` is 0 for
     * the runway's first end and 1 for the other, which reads the other way.
     */
    private fun figure(c: Char, end: Int, length: Float, t: Float, w: Float, tall: Float, wide: Float, stroke: Float) {
        val lines = FIGURES[c] ?: return
        val flip = if (end == 0) 1f else -1f
        for (line in lines) {
            var k = 0
            while (k + 3 < line.size) {
                // In the reader's own frame: across, then along.
                val ax = (line[k] - .5f) * wide + w; val ay = line[k + 1] * tall + t
                val bx = (line[k + 2] - .5f) * wide + w; val by = line[k + 3] * tall + t
                val lx = bx - ax; val ly = by - ay
                val n = sqrt(lx * lx + ly * ly)
                if (n > 0f) {
                    val ux = lx / n * stroke / 2; val uy = ly / n * stroke / 2
                    // Half a stroke past each end, so the strokes close at the corners.
                    val x0 = ax - ux; val y0 = ay - uy; val x1 = bx + ux; val y1 = by + uy
                    val px = -uy; val py = ux
                    fun along(y: Float) = if (end == 0) y else length - y
                    patch(along(y0 + py), (x0 + px) * flip, along(y0 - py), (x0 - px) * flip, along(y1 - py), (x1 - px) * flip, along(y1 + py), (x1 + px) * flip, PAINT)
                }
                k += 2
            }
        }
    }

    /** The runway's name at one end: its number, and under it L, C or R when it has one. Nothing when the store's name is not such a name. */
    private fun name(ident: String, end: Int, length: Float, width: Float) {
        val digits = ident.takeWhile { it.isDigit() }
        val letter = ident.drop(digits.length)
        if (digits.isEmpty() || digits.length > 2 || letter.length > 1 || (letter.isNotEmpty() && letter[0] !in "LCR")) return
        val tall = min(18f, width * .62f)
        val wide = tall * .34f
        val stroke = tall * .115f
        var t = 6f + 30f + tall * .45f
        if (letter.isNotEmpty()) { figure(letter[0], end, length, t, 0f, tall, wide, stroke); t += tall * 1.33f }
        val gap = wide * .42f
        val all = digits.length * wide + (digits.length - 1) * gap
        for (i in digits.indices) figure(digits[i], end, length, t, -all / 2 + wide / 2 + i * (wide + gap), tall, wide, stroke)
    }

    private fun light(x: Float, y: Float, z: Float, color: Int, size: Float, glow: Float) {
        if (bytes.remaining() < 4 * STRIDE) return
        for (c in 0..3) vertex(x, y, z, color, glow, 0f, size, c.toFloat())
        // The corners run 0,1,2,3 as (-,-), (+,-), (-,+), (+,+).
        if (index.remaining() < 24) return
        val k = count - 4
        index.putInt(k); index.putInt(k + 1); index.putInt(k + 3); index.putInt(k); index.putInt(k + 3); index.putInt(k + 2)
    }

    private fun runwayLight(t: Float, w: Float, color: Int, size: Float, glow: Float) =
        light(o[0] + d[0] * t + r[0] * w, o[1] + d[1] * t + .6f, o[2] + d[2] * t + r[2] * w, color, size, glow)

    /** A light that shines one way: along the runway (`way` 1) or back along it (-1). */
    private fun beamLight(t: Float, w: Float, color: Int, size: Float, glow: Float, way: Float) {
        beamX = d[0] * way; beamY = d[1] * way; beamZ = d[2] * way; beamed = 1f
        runwayLight(t, w, color, size, glow)
        beamed = 0f
    }

    private fun finish(slot: Int, material: MaterialInstance, priority: Int) {
        if (count == 0) return
        val e = stage.engine
        bytes.flip(); index.flip()
        val vb = VertexBuffer.Builder().bufferCount(1).vertexCount(count)
            .attribute(VertexBuffer.VertexAttribute.POSITION, 0, VertexBuffer.AttributeType.FLOAT3, 0, STRIDE)
            .attribute(VertexBuffer.VertexAttribute.COLOR, 0, VertexBuffer.AttributeType.UBYTE4, 12, STRIDE)
            .normalized(VertexBuffer.VertexAttribute.COLOR)
            .attribute(VertexBuffer.VertexAttribute.CUSTOM0, 0, VertexBuffer.AttributeType.FLOAT4, 16, STRIDE)
            .attribute(VertexBuffer.VertexAttribute.CUSTOM1, 0, VertexBuffer.AttributeType.FLOAT4, 32, STRIDE)
            .build(e)
        vb.setBufferAt(e, 0, bytes)
        val n = index.remaining() / 4
        val ib = IndexBuffer.Builder().indexCount(n).bufferType(IndexBuffer.Builder.IndexType.UINT).build(e)
        ib.setBuffer(e, index)
        val entity = EntityManager.get().create()
        RenderableManager.Builder(1).geometry(0, RenderableManager.PrimitiveType.TRIANGLES, vb, ib)
            .material(0, material).boundingBox(Box(0f, 0f, 0f, 200000f, 20000f, 200000f)).culling(false)
            .castShadows(false).receiveShadows(false).priority(priority).build(e, entity)
        e.transformManager.create(entity)
        stage.scene.addEntity(entity)
        parts[slot] = Part(entity, vb, ib)
    }

    /** The runways near and the ground under their ends, on the ground's reading thread: then built on the drawing thread. */
    private fun prepare(latitude: Double, longitude: Double) {
        preparing = true
        val job = {
            try {
                val bytes = Native.runways()
                val runways = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
                val dLat = Math.toDegrees(70000.0 / Geo.RADIUS)
                val dLon = dLat / max(.2, cos(Math.toRadians(latitude)))
                val near = ArrayList<Int>()
                for (i in 0 until runways.capacity() / 32) {
                    val lat = runways.getFloat(i * 32).toDouble(); val lon = runways.getFloat(i * 32 + 8).toDouble()
                    if (Math.abs(lat - latitude) > dLat || Math.abs(lon - longitude) > dLon) continue
                    if ((runways.get(i * 32 + 22).toInt() and 0xff) == 3) continue
                    near.add(i)
                }
                // The ground as the terrain draws it: the runway lies on what is seen. Where the finest
                // level is not here yet it is asked for first, and the runways laid again when it has come.
                val ends = FloatArray(near.size * 2)
                val lacking = ArrayList<Long>()
                for ((n, i) in near.withIndex()) for (end in 0..1) {
                    val la = runways.getFloat(i * 32 + end * 4).toDouble(); val lo = runways.getFloat(i * 32 + 8 + end * 4).toDouble()
                    val row = Math.floor((90 - la) * 1200 / 256).toInt(); val col = Math.floor((lo + 180) * 1200 / 256).toInt()
                    if (Native.groundKind(0, row, col) == Native.MISSING) {
                        val key = Native.key(0, row, col)
                        if (key !in lacking) lacking.add(key)
                        terrain.want?.invoke(key, 0.0)
                    }
                    ends[n * 2 + end] = Native.groundM(la, lo)
                }
                prepared = Prepared(latitude, longitude, bytes, near.toIntArray(), ends, lacking.toLongArray())
            } finally {
                preparing = false
            }
        }
        GroundHooks.reader?.invoke(job) ?: job()
    }

    private fun build(p: Prepared) {
        drop()
        val latitude = p.latitude; val longitude = p.longitude
        val anchor = terrain.anchorNow
        val runways = ByteBuffer.wrap(p.runways).order(ByteOrder.LITTLE_ENDIAN)
        val obstacles = ByteBuffer.wrap(Native.obstacles()).order(ByteOrder.LITTLE_ENDIAN)

        // Which runways and obstacles are near, and how much room they need.
        val nearRunways = p.near
        var lightsWanted = 0
        for (i in nearRunways) {
            val length = Geo.distance(runways.getFloat(i * 32).toDouble(), runways.getFloat(i * 32 + 8).toDouble(),
                                      runways.getFloat(i * 32 + 4).toDouble(), runways.getFloat(i * 32 + 12).toDouble())
            lightsWanted += (length / 60).toInt() * 2 + 60
        }
        val nearObstacles = ArrayList<Int>()
        val oLat = Math.toDegrees(40000.0 / Geo.RADIUS); val oLon = oLat / max(.2, cos(Math.toRadians(latitude)))
        for (i in 0 until obstacles.capacity() / 12) {
            val lat = obstacles.getFloat(i * 12).toDouble(); val lon = obstacles.getFloat(i * 12 + 4).toDouble()
            if (Math.abs(lat - latitude) > oLat || Math.abs(lon - longitude) > oLon) continue
            nearObstacles.add(i)
            if (nearObstacles.size >= 3000) break
        }

        // ---- Surfaces: the runways and their paint, and the obstacles' masts ----
        begin(nearRunways.size * 4 * 300 + nearObstacles.size * 8)
        val ends = ArrayList<FloatArray>()
        for ((n, i) in nearRunways.withIndex()) {
            val at = i * 32
            val lat0 = runways.getFloat(at).toDouble(); val lat1 = runways.getFloat(at + 4).toDouble()
            val lon0 = runways.getFloat(at + 8).toDouble(); val lon1 = runways.getFloat(at + 12).toDouble()
            var h0 = p.ends[n * 2]; var h1 = p.ends[n * 2 + 1]
            val e0 = runways.getShort(at + 16).toInt(); val e1 = runways.getShort(at + 18).toInt()
            if (!h0.isFinite()) h0 = if (e0 != -32768) e0 * .3048f else 0f
            if (!h1.isFinite()) h1 = if (e1 != -32768) e1 * .3048f else h0
            anchor.place(lat0, lon0, h0.toDouble(), a)
            anchor.place(lat1, lon1, h1.toDouble(), b)
            val dx = (b[0] - a[0]).toFloat(); val dy = (b[1] - a[1]).toFloat(); val dz = (b[2] - a[2]).toFloat()
            val length = sqrt(dx * dx + dz * dz)
            if (length < 150f) continue
            o[0] = a[0].toFloat(); o[1] = a[1].toFloat(); o[2] = a[2].toFloat()
            d[0] = dx / length; d[1] = dy / length; d[2] = dz / length
            r[0] = -d[2]; r[1] = 0f; r[2] = d[0]
            val widthFt = runways.getShort(at + 20).toInt() and 0xffff
            val surface = runways.get(at + 22).toInt() and 0xff
            val hard = surface != 2
            val w = if (widthFt > 0) widthFt * .3048f else if (hard) 23f else 18f
            val half = w / 2
            if (!hard) {
                strip(0f, length, -half, half, SOFT)
                continue
            }
            strip(0f, length, -half - 1.5f, half + 1.5f, SHOULDER)
            strip(0f, length, -half, half, ASPHALT)
            // Side stripes.
            strip(0f, length, -half + .4f, -half + 1.5f, PAINT)
            strip(0f, length, half - 1.5f, half - .4f, PAINT)
            // The threshold's bars, each end.
            val bar = w * .055f
            for (end in 0..1) for (k in 0..3) {
                val c = w * (.09f + .105f * k)
                val t0 = if (end == 0) 6f else length - 36f
                strip(t0, t0 + 30f, c - bar / 2, c + bar / 2, PAINT)
                strip(t0, t0 + 30f, -c - bar / 2, -c + bar / 2, PAINT)
            }
            // The centre line.
            var t = 80f
            while (t + 36f < length - 80f) { strip(t, t + 36f, -.5f, .5f, PAINT); t += 60f }
            // The aiming points.
            if (length > 1200f) for (end in 0..1) {
                val t0 = if (end == 0) 300f else length - 345f
                strip(t0, t0 + 45f, w * .16f, w * .34f, PAINT)
                strip(t0, t0 + 45f, -w * .34f, -w * .16f, PAINT)
            }
            // Its name at each end, as the store has it.
            if (length > 400f) for (end in 0..1) {
                val text = StringBuilder()
                for (k in 0 until 4) { val c = runways.get(at + 24 + end * 4 + k).toInt(); if (c in 33..126) text.append(c.toChar()) else break }
                name(text.toString(), end, length, w)
            }
            ends.add(floatArrayOf(o[0], o[1], o[2], d[0], d[1], d[2], length, half))
        }
        for (i in nearObstacles) {
            val at = i * 12
            val lat = obstacles.getFloat(at).toDouble(); val lon = obstacles.getFloat(at + 4).toDouble()
            val top = (obstacles.getShort(at + 8).toInt() and 0x7fff) * .3048
            val tall = (obstacles.getShort(at + 10).toInt() and 0x0fff) * .3048
            anchor.place(lat, lon, top, a)
            val x = a[0].toFloat(); val y = a[1].toFloat(); val z = a[2].toFloat()
            val foot = y - tall.toFloat()
            val s = 5f
            vertex(x - s, foot, z, MAST, 0f, 0f, 0f, 0f); vertex(x + s, foot, z, MAST, 0f, 0f, 0f, 0f)
            vertex(x + 1.5f, y, z, MAST, 0f, 0f, 0f, 0f); vertex(x - 1.5f, y, z, MAST, 0f, 0f, 0f, 0f)
            four()
            vertex(x, foot, z - s, MAST, 0f, 0f, 0f, 0f); vertex(x, foot, z + s, MAST, 0f, 0f, 0f, 0f)
            vertex(x, y, z + 1.5f, MAST, 0f, 0f, 0f, 0f); vertex(x, y, z - 1.5f, MAST, 0f, 0f, 0f, 0f)
            four()
        }
        finish(0, surfaces, 5)

        // ---- Lights: along the runways' edges and across their thresholds, and on lit obstacles ----
        begin(lightsWanted * 4 + nearObstacles.size * 4)
        for (e in ends) {
            o[0] = e[0]; o[1] = e[1]; o[2] = e[2]; d[0] = e[3]; d[1] = e[4]; d[2] = e[5]
            r[0] = -d[2]; r[1] = 0f; r[2] = d[0]
            val length = e[6]; val half = e[7]
            var t = 0f
            while (t <= length) {
                runwayLight(t, -half - 2f, EDGE_LIGHT, .9f, 1.5f)
                runwayLight(t, half + 2f, EDGE_LIGHT, .9f, 1.5f)
                t += 60f
            }
            // Across each end, a row that is green to an aircraft landing over it and red to one rolling
            // toward it: each lamp shines one way only.
            for (k in -3..3) {
                beamLight(-2f, k * half / 3.2f, THRESHOLD_LIGHT, .9f, 1.6f, -1f)
                beamLight(-2f, k * half / 3.2f, END_LIGHT, .9f, 1.6f, 1f)
                beamLight(length + 2f, k * half / 3.2f, THRESHOLD_LIGHT, .9f, 1.6f, 1f)
                beamLight(length + 2f, k * half / 3.2f, END_LIGHT, .9f, 1.6f, -1f)
            }
        }
        for (i in nearObstacles) {
            val at = i * 12
            if (obstacles.getShort(at + 8).toInt() and 0x8000 == 0) continue
            val top = (obstacles.getShort(at + 8).toInt() and 0x7fff) * .3048
            anchor.place(obstacles.getFloat(at).toDouble(), obstacles.getFloat(at + 4).toDouble(), top + 2.0, a)
            light(a[0].toFloat(), a[1].toFloat(), a[2].toFloat(), OBSTACLE_LIGHT, 2.2f, 1.8f)
        }
        finish(1, lights, 6)
        bytes = ByteBuffer.allocateDirect(1); index = ByteBuffer.allocateDirect(1)
    }

    fun destroy() = drop()

    private companion object {
        const val STRIDE = 48
        // The outside view's own colours, as things look: not the instruments' palette.
        val ASPHALT = 0xFF565B63.toInt()
        val SHOULDER = 0xFF8A8F96.toInt()
        val SOFT = 0xE6707C52.toInt()
        val PAINT = 0xFFE9ECEF.toInt()
        val MAST = 0xF0C4CAD2.toInt()
        val EDGE_LIGHT = 0xFFFFEBC8.toInt()
        val THRESHOLD_LIGHT = 0xFF5DFFA0.toInt()
        val END_LIGHT = 0xFFFF3B30.toInt()

        // The figures and letters a runway is named with, each as strokes: pairs of (across, along), 0 to 1.
        val FIGURES: Map<Char, Array<FloatArray>> = mapOf(
            '0' to arrayOf(floatArrayOf(.2f, 0f, .8f, 0f, 1f, .15f, 1f, .85f, .8f, 1f, .2f, 1f, 0f, .85f, 0f, .15f, .2f, 0f)),
            '1' to arrayOf(floatArrayOf(.5f, 0f, .5f, 1f, .2f, .76f)),
            '2' to arrayOf(floatArrayOf(0f, .82f, .2f, 1f, .8f, 1f, 1f, .82f, 1f, .6f, 0f, 0f, 1f, 0f)),
            '3' to arrayOf(floatArrayOf(0f, .85f, .2f, 1f, .8f, 1f, 1f, .85f, 1f, .64f, .8f, .52f, .35f, .52f),
                floatArrayOf(.8f, .52f, 1f, .4f, 1f, .15f, .8f, 0f, .2f, 0f, 0f, .15f)),
            '4' to arrayOf(floatArrayOf(.75f, 0f, .75f, 1f, 0f, .3f, 1f, .3f)),
            '5' to arrayOf(floatArrayOf(1f, 1f, 0f, 1f, 0f, .55f, .75f, .55f, 1f, .4f, 1f, .15f, .8f, 0f, .2f, 0f, 0f, .15f)),
            '6' to arrayOf(floatArrayOf(.9f, 1f, .3f, 1f, 0f, .8f, 0f, .15f, .2f, 0f, .8f, 0f, 1f, .15f, 1f, .4f, .8f, .55f, 0f, .55f)),
            '7' to arrayOf(floatArrayOf(0f, 1f, 1f, 1f, .35f, 0f)),
            '8' to arrayOf(floatArrayOf(.2f, .52f, 0f, .38f, 0f, .15f, .2f, 0f, .8f, 0f, 1f, .15f, 1f, .38f, .8f, .52f, .2f, .52f, .05f, .66f, .05f, .86f, .2f, 1f, .8f, 1f, .95f, .86f, .95f, .66f, .8f, .52f)),
            '9' to arrayOf(floatArrayOf(.1f, 0f, .7f, 0f, 1f, .2f, 1f, .85f, .8f, 1f, .2f, 1f, 0f, .85f, 0f, .6f, .2f, .45f, 1f, .45f)),
            'L' to arrayOf(floatArrayOf(0f, 1f, 0f, 0f, 1f, 0f)),
            'C' to arrayOf(floatArrayOf(1f, .85f, .8f, 1f, .2f, 1f, 0f, .85f, 0f, .15f, .2f, 0f, .8f, 0f, 1f, .15f)),
            'R' to arrayOf(floatArrayOf(0f, 0f, 0f, 1f, .8f, 1f, 1f, .85f, 1f, .64f, .8f, .5f, 0f, .5f), floatArrayOf(.45f, .5f, 1f, 0f)),
        )
        val OBSTACLE_LIGHT = 0xFFFF4A3C.toInt()
    }
}
