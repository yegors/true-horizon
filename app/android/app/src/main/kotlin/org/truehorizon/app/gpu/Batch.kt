package org.truehorizon.app.gpu

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/**
 * Everything flat on the flight display, gathered into one list of triangles a frame: boxes,
 * lines, letters, glass. Coordinates are pixels of the screen, from its top left. Colours are
 * the display's own, as 0xAARRGGBB.
 *
 * Nothing here allocates while drawing.
 */
class Batch(private val maxVertices: Int = 60000, private val maxIndices: Int = 120000) {
    companion object {
        const val STRIDE = 44
        const val MAX_RANGES = 48
        const val LEFT = 0
        const val CENTRE = 1
        const val RIGHT = 2
        private const val SOLID = 0f
        private const val GLYPH = 1f
        private const val BOX = 2f
        private const val STROKE = 3f
        private const val SCENE = 4f
        private const val GLASS = 5f
    }

    /**
     * One frame's list. The GPU takes a list some time after it is handed over, so a list is not
     * written again until the GPU has said it is done with it (`release`): `held` counts the
     * hand-overs still out.
     */
    class Sheet(maxVertices: Int, maxIndices: Int) {
        val vertices: ByteBuffer = ByteBuffer.allocateDirect(maxVertices * STRIDE).order(ByteOrder.nativeOrder())
        val indices: ByteBuffer = ByteBuffer.allocateDirect(maxIndices * 4).order(ByteOrder.nativeOrder())
        var held = 0
        val release = Runnable { held-- }
    }

    private val sheets = ArrayList<Sheet>()
    /** The list being written this frame. */
    lateinit var sheet: Sheet; private set
    val sheetCount get() = sheets.size
    lateinit var vertices: ByteBuffer; private set
    lateinit var indices: ByteBuffer; private set
    private var count = 0
    private var indexCount = 0

    // Ranges of indices, each with the part of the screen it may draw in (0 width: all of it).
    val rangeStart = IntArray(MAX_RANGES)
    val rangeCount = IntArray(MAX_RANGES)
    val rangeClip = IntArray(MAX_RANGES * 4)
    var ranges = 0; private set

    private var width = 1f
    private var height = 1f
    /** False when the outside view has no blurred copies to draw glass from. */
    var blurred = true
    /** Multiplies every colour's alpha: a whole group fades with it. */
    var alpha = 1f

    // A turn and a shift applied to what is drawn: for what banks with the horizon.
    private var ma = 1f; private var mb = 0f; private var mc = 0f; private var md = 1f; private var mx = 0f; private var my = 0f
    private val saved = FloatArray(6 * 8)
    private var depth = 0

    fun begin(w: Int, h: Int) {
        // A list the GPU is done with, or a new one when every list is still out.
        var free: Sheet? = null
        for (i in sheets.indices) if (sheets[i].held == 0) { free = sheets[i]; break }
        sheet = free ?: Sheet(maxVertices, maxIndices).also { sheets.add(it) }
        vertices = sheet.vertices
        indices = sheet.indices
        vertices.clear()
        indices.clear()
        count = 0
        indexCount = 0
        width = w.toFloat()
        height = h.toFloat()
        ranges = 1
        rangeStart[0] = 0
        rangeCount[0] = 0
        for (i in 0 until 4) rangeClip[i] = 0
        alpha = 1f
        ma = 1f; mb = 0f; mc = 0f; md = 1f; mx = 0f; my = 0f
        depth = 0
    }

    /** Closes the frame's list. The bytes of vertices and of indices used. */
    fun end() {
        rangeCount[ranges - 1] = indexCount - rangeStart[ranges - 1]
        vertices.limit(count * STRIDE)
        vertices.position(0)
        indices.limit(indexCount * 4)
        indices.position(0)
    }

    val vertexCount get() = count
    val triangleCount get() = indexCount / 3

    /** From here on, nothing is drawn outside this box. */
    fun clip(x: Float, y: Float, w: Float, h: Float) = range(x.toInt(), y.toInt(), max(1, w.toInt()), max(1, h.toInt()))

    fun unclip() = range(0, 0, 0, 0)

    private fun range(x: Int, y: Int, w: Int, h: Int) {
        val k = ranges - 1
        if (rangeClip[4 * k] == x && rangeClip[4 * k + 1] == y && rangeClip[4 * k + 2] == w && rangeClip[4 * k + 3] == h) return
        if (indexCount == rangeStart[k]) {
            // Nothing drawn in the open range yet: it becomes this one.
        } else if (ranges < MAX_RANGES) {
            rangeCount[k] = indexCount - rangeStart[k]
            ranges++
            rangeStart[ranges - 1] = indexCount
        } else return
        val n = ranges - 1
        rangeClip[4 * n] = x; rangeClip[4 * n + 1] = y; rangeClip[4 * n + 2] = w; rangeClip[4 * n + 3] = h
    }

    // ---- Turning and shifting ----------------------------------------------------------------
    fun push() {
        val o = depth * 6
        saved[o] = ma; saved[o + 1] = mb; saved[o + 2] = mc; saved[o + 3] = md; saved[o + 4] = mx; saved[o + 5] = my
        depth++
    }

    fun pop() {
        depth--
        val o = depth * 6
        ma = saved[o]; mb = saved[o + 1]; mc = saved[o + 2]; md = saved[o + 3]; mx = saved[o + 4]; my = saved[o + 5]
    }

    /** Turns what follows by `degrees` clockwise about (cx, cy). */
    fun rotate(degrees: Float, cx: Float, cy: Float) {
        val r = Math.toRadians(degrees.toDouble())
        val c = cos(r).toFloat()
        val s = sin(r).toFloat()
        // New = Old * (T(c) R T(-c))
        val ta = c; val tb = s; val tc = -s; val td = c
        val tx = cx - c * cx + s * cy
        val ty = cy - s * cx - c * cy
        val na = ma * ta + mc * tb
        val nb = mb * ta + md * tb
        val nc = ma * tc + mc * td
        val nd = mb * tc + md * td
        mx += ma * tx + mc * ty
        my += mb * tx + md * ty
        ma = na; mb = nb; mc = nc; md = nd
    }

    fun translate(dx: Float, dy: Float) {
        mx += ma * dx + mc * dy
        my += mb * dx + md * dy
    }

    // ---- The lowest level ----------------------------------------------------------------------
    private fun room(v: Int, i: Int) = count + v <= maxVertices && indexCount + i <= maxIndices

    private fun vertex(x: Float, y: Float, u: Float, v: Float, m0: Float, m1: Float, color: Int, a: Float, h0: Float, h1: Float, h2: Float, mode: Float) {
        val px = ma * x + mc * y + mx
        val py = mb * x + md * y + my
        val b = vertices
        b.putFloat(px / width * 2f - 1f)
        b.putFloat(1f - py / height * 2f)
        b.putFloat(u); b.putFloat(v)
        b.putFloat(m0); b.putFloat(m1)
        b.put((color ushr 16).toByte()); b.put((color ushr 8).toByte()); b.put(color.toByte())
        b.put((((color ushr 24) and 0xff) * a * alpha + .5f).toInt().toByte())
        b.putFloat(h0); b.putFloat(h1); b.putFloat(h2); b.putFloat(mode)
        count++
    }

    private fun quadIndices(base: Int) {
        val i = indices
        i.putInt(base); i.putInt(base + 1); i.putInt(base + 2)
        i.putInt(base); i.putInt(base + 2); i.putInt(base + 3)
        indexCount += 6
    }

    // ---- Boxes ---------------------------------------------------------------------------------
    /** A box with rounded corners, filled; or only its outline `stroke` pixels wide, inside the edge. */
    fun box(x: Float, y: Float, w: Float, h: Float, radius: Float, color: Int, stroke: Float = 0f, feather: Float = 0f) {
        if (!room(4, 6) || w <= 0f || h <= 0f) return
        @Suppress("NAME_SHADOWING") val stroke = if (feather > 0f) -feather else stroke
        val hx = w / 2; val hy = h / 2
        val cx = x + hx; val cy = y + hy
        val r = min(radius, min(hx, hy))
        val e = 1f
        val base = count
        vertex(x - e, y - e, -hx - e, -hy - e, stroke, 0f, color, 1f, hx, hy, r, BOX)
        vertex(x + w + e, y - e, hx + e, -hy - e, stroke, 0f, color, 1f, hx, hy, r, BOX)
        vertex(x + w + e, y + h + e, hx + e, hy + e, stroke, 0f, color, 1f, hx, hy, r, BOX)
        vertex(x - e, y + h + e, -hx - e, hy + e, stroke, 0f, color, 1f, hx, hy, r, BOX)
        quadIndices(base)
        @Suppress("UNUSED_VARIABLE") val unused = cx + cy
    }

    fun circle(cx: Float, cy: Float, r: Float, color: Int, stroke: Float = 0f, feather: Float = 0f) = box(cx - r, cy - r, 2 * r, 2 * r, r, color, stroke, feather)

    /**
     * Glass: the outside view behind the box, blurred, under `tint` (its alpha is how much of the
     * tint covers the view). `blur` 0 is sharp; each step doubles the blur.
     */
    fun glass(x: Float, y: Float, w: Float, h: Float, radius: Float, tint: Int, blur: Float = 4f, feather: Float = 0f) {
        if (!room(4, 6) || w <= 0f || h <= 0f) return
        val hx = w / 2; val hy = h / 2
        val r = min(radius, min(hx, hy))
        val base = count
        val keep = alpha
        alpha = 1f  // The tint's alpha is its strength, not its opacity.
        val soft = -feather
        // With no blur to give, the view behind stays sharp and the tint does more of the work.
        @Suppress("NAME_SHADOWING") val blur = if (blurred) blur else 0f
        @Suppress("NAME_SHADOWING") val tint = if (blurred) tint else {
            val a = min(255, ((tint ushr 24) and 0xff) + 40)
            (a shl 24) or (tint and 0xffffff)
        }
        vertex(x - 1, y - 1, -hx - 1, -hy - 1, soft, blur, tint, 1f, hx, hy, r, GLASS)
        vertex(x + w + 1, y - 1, hx + 1, -hy - 1, soft, blur, tint, 1f, hx, hy, r, GLASS)
        vertex(x + w + 1, y + h + 1, hx + 1, hy + 1, soft, blur, tint, 1f, hx, hy, r, GLASS)
        vertex(x - 1, y + h + 1, -hx - 1, hy + 1, soft, blur, tint, 1f, hx, hy, r, GLASS)
        alpha = keep
        quadIndices(base)
    }

    /** The outside view, over the whole box. `shade` multiplies it (0xFFFFFFFF: as it is). */
    fun scene(x: Float, y: Float, w: Float, h: Float, u0: Float, v0: Float, u1: Float, v1: Float, shade: Int = -1, edge: Float = 0f) {
        if (!room(4, 6)) return
        val base = count
        vertex(x, y, u0, v0, edge, 0f, shade, 1f, 0f, 0f, 0f, SCENE)
        vertex(x + w, y, u1, v0, edge, 0f, shade, 1f, 0f, 0f, 0f, SCENE)
        vertex(x + w, y + h, u1, v1, edge, 0f, shade, 1f, 0f, 0f, 0f, SCENE)
        vertex(x, y + h, u0, v1, edge, 0f, shade, 1f, 0f, 0f, 0f, SCENE)
        quadIndices(base)
    }

    /** A box shaded from one colour at its top to another at its foot. */
    fun shade(x: Float, y: Float, w: Float, h: Float, top: Int, foot: Int) = shade(x, y, w, h, top, top, foot, foot)

    /** A box shaded between its four corners: top left, top right, bottom right, bottom left. */
    fun shade(x: Float, y: Float, w: Float, h: Float, c0: Int, c1: Int, c2: Int, c3: Int) {
        if (!room(4, 6) || w <= 0f || h <= 0f) return
        val base = count
        vertex(x, y, 0f, 0f, 0f, 0f, c0, 1f, 0f, 0f, 0f, SOLID)
        vertex(x + w, y, 0f, 0f, 0f, 0f, c1, 1f, 0f, 0f, 0f, SOLID)
        vertex(x + w, y + h, 0f, 0f, 0f, 0f, c2, 1f, 0f, 0f, 0f, SOLID)
        vertex(x, y + h, 0f, 0f, 0f, 0f, c3, 1f, 0f, 0f, 0f, SOLID)
        quadIndices(base)
    }

    /** Four corners in order round them (x, y pairs in `p`), shaded between their colours: a wall seen in perspective. */
    fun shade(p: FloatArray, c0: Int, c1: Int, c2: Int, c3: Int) {
        if (!room(4, 6)) return
        val base = count
        vertex(p[0], p[1], 0f, 0f, 0f, 0f, c0, 1f, 0f, 0f, 0f, SOLID)
        vertex(p[2], p[3], 0f, 0f, 0f, 0f, c1, 1f, 0f, 0f, 0f, SOLID)
        vertex(p[4], p[5], 0f, 0f, 0f, 0f, c2, 1f, 0f, 0f, 0f, SOLID)
        vertex(p[6], p[7], 0f, 0f, 0f, 0f, c3, 1f, 0f, 0f, 0f, SOLID)
        quadIndices(base)
    }

    // ---- Lines ---------------------------------------------------------------------------------
    /** A straight line `width` pixels wide with square ends; dashed when `dash` is not 0 (`dash` on, `gap` off). */
    fun line(x0: Float, y0: Float, x1: Float, y1: Float, width: Float, color: Int, dash: Float = 0f, gap: Float = 0f, glow: Float = 0f) {
        if (!room(4, 6)) return
        val dx = x1 - x0; val dy = y1 - y0
        val length = hypot(dx, dy)
        if (length < 1e-3f) return
        val nx = -dy / length; val ny = dx / length
        val half = width / 2
        val e = half + glow + 1f
        val period = if (dash > 0f) dash + gap else 0f
        val base = count
        vertex(x0 + nx * e, y0 + ny * e, e, dash / 2, glow, 0f, color, 1f, half, period, dash, STROKE)
        vertex(x1 + nx * e, y1 + ny * e, e, length + dash / 2, glow, 0f, color, 1f, half, period, dash, STROKE)
        vertex(x1 - nx * e, y1 - ny * e, -e, length + dash / 2, glow, 0f, color, 1f, half, period, dash, STROKE)
        vertex(x0 - nx * e, y0 - ny * e, -e, dash / 2, glow, 0f, color, 1f, half, period, dash, STROKE)
        quadIndices(base)
    }

    /** A line that is one colour at its start and another at its end: a rule that fades out. */
    fun fadeLine(x0: Float, y0: Float, x1: Float, y1: Float, width: Float, from: Int, to: Int) {
        if (!room(4, 6)) return
        val dx = x1 - x0; val dy = y1 - y0
        val length = hypot(dx, dy)
        if (length < 1e-3f) return
        val nx = -dy / length; val ny = dx / length
        val half = width / 2
        val e = half + 1f
        val base = count
        vertex(x0 + nx * e, y0 + ny * e, e, 0f, 0f, 0f, from, 1f, half, 0f, 0f, STROKE)
        vertex(x1 + nx * e, y1 + ny * e, e, length, 0f, 0f, to, 1f, half, 0f, 0f, STROKE)
        vertex(x1 - nx * e, y1 - ny * e, -e, length, 0f, 0f, to, 1f, half, 0f, 0f, STROKE)
        vertex(x0 - nx * e, y0 - ny * e, -e, 0f, 0f, 0f, from, 1f, half, 0f, 0f, STROKE)
        quadIndices(base)
    }

    /** A line through `n` points (x, y pairs in `p`), with its corners joined. */
    fun path(p: FloatArray, n: Int, width: Float, color: Int, closed: Boolean = false) {
        if (n < 2) return
        val segments = if (closed) n else n - 1
        if (!room(2 * n + 2, 6 * segments)) return
        val half = width / 2
        val e = half + 1f
        val base = count
        for (i in 0 until n) {
            val x = p[2 * i]; val y = p[2 * i + 1]
            val a = if (i > 0 || closed) (i - 1 + n) % n else i
            val c = if (i < n - 1 || closed) (i + 1) % n else i
            var d0x = x - p[2 * a]; var d0y = y - p[2 * a + 1]
            var d1x = p[2 * c] - x; var d1y = p[2 * c + 1] - y
            val l0 = hypot(d0x, d0y); val l1 = hypot(d1x, d1y)
            if (l0 > 1e-4f) { d0x /= l0; d0y /= l0 } else { d0x = d1x / max(l1, 1e-4f); d0y = d1y / max(l1, 1e-4f) }
            if (l1 > 1e-4f) { d1x /= l1; d1y /= l1 } else { d1x = d0x; d1y = d0y }
            // The corner's own direction across the line, lengthened so the line keeps its width.
            var nx = -(d0y + d1y); var ny = d0x + d1x
            val nl = hypot(nx, ny)
            if (nl < 1e-4f) { nx = -d0y; ny = d0x } else { nx /= nl; ny /= nl }
            val k = min(3f, 1f / max(.3f, abs(nx * -d0y + ny * d0x)))
            vertex(x + nx * e * k, y + ny * e * k, e, 0f, 0f, 0f, color, 1f, half, 0f, 0f, STROKE)
            vertex(x - nx * e * k, y - ny * e * k, -e, 0f, 0f, 0f, color, 1f, half, 0f, 0f, STROKE)
        }
        val ix = indices
        for (i in 0 until segments) {
            val a = base + 2 * i
            val b = base + 2 * ((i + 1) % n)
            ix.putInt(a); ix.putInt(b); ix.putInt(b + 1)
            ix.putInt(a); ix.putInt(b + 1); ix.putInt(a + 1)
        }
        indexCount += 6 * segments
    }

    private val arcPoints = FloatArray(2 * 130)

    /** An arc of a circle, from `from` degrees clockwise through `sweep`; 0 degrees is up. */
    fun arc(cx: Float, cy: Float, r: Float, from: Float, sweep: Float, width: Float, color: Int) {
        val n = min(129, max(2, (abs(sweep) / 3f).toInt() + 2))
        for (i in 0 until n) {
            val a = Math.toRadians((from + sweep * i / (n - 1)).toDouble())
            arcPoints[2 * i] = cx + (sin(a) * r).toFloat()
            arcPoints[2 * i + 1] = cy - (cos(a) * r).toFloat()
        }
        path(arcPoints, n, width, color)
    }

    // ---- Filled shapes ---------------------------------------------------------------------------
    /** A filled shape with `n` corners in order (x, y pairs), bulging outward everywhere. Its edge is softened by a pixel. */
    fun fill(p: FloatArray, n: Int, color: Int) {
        if (n < 3 || !room(2 * n, 3 * (n - 2) + 6 * n)) return
        val base = count
        // Which way round: outward is to the right of each edge one way, to the left the other.
        var area = 0f
        for (i in 0 until n) {
            val j = (i + 1) % n
            area += p[2 * i] * p[2 * j + 1] - p[2 * j] * p[2 * i + 1]
        }
        val sign = if (area > 0) 1f else -1f
        for (i in 0 until n) {
            val a = (i - 1 + n) % n
            val c = (i + 1) % n
            val x = p[2 * i]; val y = p[2 * i + 1]
            var d0x = x - p[2 * a]; var d0y = y - p[2 * a + 1]
            var d1x = p[2 * c] - x; var d1y = p[2 * c + 1] - y
            val l0 = max(hypot(d0x, d0y), 1e-4f); val l1 = max(hypot(d1x, d1y), 1e-4f)
            d0x /= l0; d0y /= l0; d1x /= l1; d1y /= l1
            var nx = (d0y + d1y) * sign; var ny = -(d0x + d1x) * sign
            val nl = max(hypot(nx, ny), 1e-4f)
            nx /= nl; ny /= nl
            val k = min(4f, 1f / max(.25f, abs(nx * d0y * sign - ny * d0x * sign)))
            vertex(x - nx * .5f * k, y - ny * .5f * k, 0f, 0f, 0f, 0f, color, 1f, 0f, 0f, 0f, SOLID)
            vertex(x + nx * .5f * k, y + ny * .5f * k, 0f, 0f, 0f, 0f, color, 0f, 0f, 0f, 0f, SOLID)
        }
        val ix = indices
        for (i in 1 until n - 1) {
            ix.putInt(base); ix.putInt(base + 2 * i); ix.putInt(base + 2 * (i + 1))
        }
        for (i in 0 until n) {
            val a = base + 2 * i
            val b = base + 2 * ((i + 1) % n)
            ix.putInt(a); ix.putInt(b); ix.putInt(b + 1)
            ix.putInt(a); ix.putInt(b + 1); ix.putInt(a + 1)
        }
        indexCount += 3 * (n - 2) + 6 * n
    }

    private val shape = FloatArray(16)

    fun triangle(x0: Float, y0: Float, x1: Float, y1: Float, x2: Float, y2: Float, color: Int) {
        shape[0] = x0; shape[1] = y0; shape[2] = x1; shape[3] = y1; shape[4] = x2; shape[5] = y2
        fill(shape, 3, color)
    }

    fun quad(x0: Float, y0: Float, x1: Float, y1: Float, x2: Float, y2: Float, x3: Float, y3: Float, color: Int) {
        shape[0] = x0; shape[1] = y0; shape[2] = x1; shape[3] = y1; shape[4] = x2; shape[5] = y2; shape[6] = x3; shape[7] = y3
        fill(shape, 4, color)
    }

    /** A plain box with sharp corners and edges on whole pixels. */
    fun rect(x: Float, y: Float, w: Float, h: Float, color: Int) = box(x, y, w, h, 0f, color)

    // ---- Letters ---------------------------------------------------------------------------------
    /** Text with its baseline at `y`. Returns its width. */
    fun text(f: Glyphs.Face, s: CharSequence, x: Float, y: Float, color: Int, align: Int = LEFT, tracking: Float = 0f): Float {
        val w = f.width(s) + tracking * max(0, s.length - 1)
        var pen = Math.round(if (align == CENTRE) x - w / 2 else if (align == RIGHT) x - w else x).toFloat()
        val by = Math.round(y).toFloat()
        for (i in 0 until s.length) pen += glyph(f, f.index(s[i]), pen, by, color) + tracking
        return w
    }

    fun text(f: Glyphs.Face, s: CharArray, n: Int, x: Float, y: Float, color: Int, align: Int = LEFT): Float {
        val w = f.width(s, n)
        var pen = Math.round(if (align == CENTRE) x - w / 2 else if (align == RIGHT) x - w else x).toFloat()
        val by = Math.round(y).toFloat()
        for (i in 0 until n) pen += glyph(f, f.index(s[i]), pen, by, color)
        return w
    }

    /** One character with its pen at (x, y). Returns its advance. Not rounded: rolling digits move smoothly. */
    fun glyph(f: Glyphs.Face, i: Int, x: Float, y: Float, color: Int): Float {
        val w = f.width[i]
        if (w > 0f && room(4, 6)) {
            val gx = x + f.left[i]; val gy = y + f.top[i]
            val h = f.height[i]
            val base = count
            vertex(gx, gy, f.u0[i], f.v0[i], 0f, 0f, color, 1f, 0f, 0f, 0f, GLYPH)
            vertex(gx + w, gy, f.u1[i], f.v0[i], 0f, 0f, color, 1f, 0f, 0f, 0f, GLYPH)
            vertex(gx + w, gy + h, f.u1[i], f.v1[i], 0f, 0f, color, 1f, 0f, 0f, 0f, GLYPH)
            vertex(gx, gy + h, f.u0[i], f.v1[i], 0f, 0f, color, 1f, 0f, 0f, 0f, GLYPH)
            quadIndices(base)
        }
        return f.advance[i]
    }
}
