package org.truehorizon.app.gpu

import android.content.res.AssetManager
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.Typeface
import com.google.android.filament.Engine
import com.google.android.filament.Texture
import java.nio.ByteBuffer

/**
 * The display's lettering: Barlow, drawn once at each size the layout uses into one sheet on the
 * GPU. Figures are tabular: every digit takes the same width, so a number does not shift as it
 * counts.
 */
class Glyphs(assets: AssetManager) {
    companion object {
        /** Figures and labels: Barlow Semi Condensed SemiBold. */
        const val NUMBERS = 0
        /** Words: Barlow SemiBold. */
        const val WORDS = 1
        /** Running text: Barlow Medium. */
        const val TEXT = 2
        /** The large figures: lighter than the small ones, which need their weight. */
        const val FIGURES = 3
        const val SIZE = 2048
        private const val FIRST = 32
        private const val LAST = 126
        /** Beyond ASCII: degree, middle dot, en dash, multiplication sign, ellipsis, prime, and the plus-minus and
         *  minus signs. Every sign the panel's own words use (firmware/panel/PanelUi.h) has to be here, or it is drawn as "?". */
        private const val EXTRA = "°·–×…′±−"
        private val COUNT = LAST - FIRST + 1 + EXTRA.length
    }

    class Face(val px: Float) {
        val u0 = FloatArray(COUNT); val v0 = FloatArray(COUNT); val u1 = FloatArray(COUNT); val v1 = FloatArray(COUNT)
        /** The glyph's box, relative to the pen on the baseline. */
        val left = FloatArray(COUNT); val top = FloatArray(COUNT); val width = FloatArray(COUNT); val height = FloatArray(COUNT)
        val advance = FloatArray(COUNT)
        var capHeight = 0f
        var digit = 0f

        fun index(c: Char): Int {
            val i = c.code
            if (i in FIRST..LAST) return i - FIRST
            val k = EXTRA.indexOf(c)
            return if (k >= 0) LAST - FIRST + 1 + k else '?'.code - FIRST
        }

        fun width(s: CharSequence, from: Int = 0, to: Int = s.length): Float {
            var w = 0f
            for (i in from until to) w += advance[index(s[i])]
            return w
        }

        fun width(s: CharArray, n: Int): Float {
            var w = 0f
            for (i in 0 until n) w += advance[index(s[i])]
            return w
        }
    }

    private val faces = arrayOf(
        Typeface.createFromAsset(assets, "fonts/BarlowSemiCondensed-SemiBold.ttf"),
        Typeface.createFromAsset(assets, "fonts/Barlow-SemiBold.ttf"),
        Typeface.createFromAsset(assets, "fonts/Barlow-Medium.ttf"),
        Typeface.createFromAsset(assets, "fonts/BarlowSemiCondensed-Medium.ttf"),
    )
    private val made = HashMap<Int, Face>()
    private val bitmap = Bitmap.createBitmap(SIZE, SIZE, Bitmap.Config.ALPHA_8)
    private val canvas = Canvas(bitmap)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = -1; isSubpixelText = true; isLinearText = true }
    private var penX = 2
    private var penY = 2
    private var rowHeight = 0
    /** Set when a size has been added since the sheet last went to the GPU. */
    var dirty = true; private set
    var texture: Texture? = null; private set

    /** The face `font` at `px` pixels (the size of its em). Made on first use. */
    fun face(font: Int, px: Float): Face {
        val size = Math.round(px * 2) / 2f
        val key = font * 100000 + (size * 2).toInt()
        made[key]?.let { return it }
        val f = Face(size)
        paint.typeface = faces[font]
        paint.textSize = size
        val bounds = Rect()
        val one = CharArray(1)
        val widths = FloatArray(1)
        for (i in 0 until COUNT) {
            one[0] = if (i <= LAST - FIRST) (FIRST + i).toChar() else EXTRA[i - (LAST - FIRST + 1)]
            paint.getTextBounds(one, 0, 1, bounds)
            paint.getTextWidths(one, 0, 1, widths)
            f.advance[i] = widths[0]
            val w = bounds.width() + 2
            val h = bounds.height() + 2
            if (bounds.isEmpty) continue
            if (penX + w + 1 > SIZE) { penX = 2; penY += rowHeight + 1; rowHeight = 0 }
            if (penY + h + 1 > SIZE) continue  // The sheet is full: the glyph is left blank.
            canvas.drawText(one, 0, 1, (penX - bounds.left + 1).toFloat(), (penY - bounds.top + 1).toFloat(), paint)
            f.u0[i] = penX / SIZE.toFloat(); f.v0[i] = penY / SIZE.toFloat()
            f.u1[i] = (penX + w) / SIZE.toFloat(); f.v1[i] = (penY + h) / SIZE.toFloat()
            f.left[i] = bounds.left - 1f; f.top[i] = bounds.top - 1f
            f.width[i] = w.toFloat(); f.height[i] = h.toFloat()
            penX += w + 1
            if (h > rowHeight) rowHeight = h
        }
        // Tabular figures: the widest digit's width for all of them, each centred in it.
        var widest = 0f
        for (c in '0'..'9') widest = maxOf(widest, f.advance[f.index(c)])
        for (c in '0'..'9') {
            val i = f.index(c)
            f.left[i] += (widest - f.advance[i]) / 2
            f.advance[i] = widest
        }
        f.digit = widest
        paint.getTextBounds("H", 0, 1, bounds)
        f.capHeight = bounds.height().toFloat()
        made[key] = f
        dirty = true
        return f
    }

    /** Sends the sheet to the GPU if a size was added. Call on the drawing thread. */
    fun upload(engine: Engine) {
        if (!dirty) return
        val t = texture ?: Texture.Builder().width(SIZE).height(SIZE).levels(1)
            .sampler(Texture.Sampler.SAMPLER_2D).format(Texture.InternalFormat.R8).build(engine).also { texture = it }
        val pixels = ByteBuffer.allocateDirect(SIZE * SIZE)
        bitmap.copyPixelsToBuffer(pixels)
        pixels.flip()
        t.setImage(engine, 0, Texture.PixelBufferDescriptor(pixels, Texture.Format.R, Texture.Type.UBYTE))
        dirty = false
    }
}
