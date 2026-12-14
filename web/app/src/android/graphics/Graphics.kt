// Android's text drawing, as the display's lettering (gpu/Glyphs.kt) uses it, over a 2D canvas.
// The faces are the app's own Barlow files, loaded by the page as web fonts named after the file.
@file:Suppress("unused", "UNUSED_PARAMETER")
package android.graphics

import android.content.res.AssetManager
import java.nio.ByteBuffer
import kotlinx.browser.document
import org.w3c.dom.CanvasRenderingContext2D
import org.w3c.dom.HTMLCanvasElement
import kotlin.math.ceil
import kotlin.math.floor

class Typeface private constructor(val family: String) {
    companion object {
        fun createFromAsset(assets: AssetManager, path: String) = Typeface(path.substringAfterLast('/').substringBeforeLast('.'))
    }
}

class Rect {
    var left = 0; var top = 0; var right = 0; var bottom = 0
    fun width() = right - left
    fun height() = bottom - top
    val isEmpty get() = left >= right || top >= bottom
}

class Bitmap private constructor(val width: Int, val height: Int) {
    enum class Config { ALPHA_8 }
    internal val canvas = (document.createElement("canvas") as HTMLCanvasElement).also { it.width = width; it.height = height }
    internal val g = canvas.getContext("2d", js("({willReadFrequently: true})")) as CanvasRenderingContext2D
    /** The sheet's coverage, a byte a pixel, as an ALPHA_8 bitmap's are. */
    fun copyPixelsToBuffer(to: ByteBuffer) {
        val data = g.getImageData(0.0, 0.0, width.toDouble(), height.toDouble()).data
        val n = width * height
        val d: dynamic = data
        for (i in 0 until n) to.put((d[4 * i + 3] as Int).toByte())
    }
    companion object { fun createBitmap(w: Int, h: Int, c: Config) = Bitmap(w, h) }
}

class Paint(flags: Int = 0) {
    var color = -1
    var isSubpixelText = false
    var isLinearText = false
    var typeface: Typeface? = null
    var textSize = 12f
    internal fun font() = "${textSize}px \"${typeface?.family ?: "sans-serif"}\""
    private fun measure(s: String): dynamic {
        val g = scratch
        g.font = font()
        return g.measureText(s)
    }
    fun getTextBounds(chars: CharArray, start: Int, count: Int, bounds: Rect) = bounds(chars.concatToString(start, start + count), bounds)
    fun getTextBounds(s: String, start: Int, end: Int, bounds: Rect) = bounds(s.substring(start, end), bounds)
    private fun bounds(s: String, r: Rect) {
        val m = measure(s)
        val l = -(m.actualBoundingBoxLeft as Double); val rt = m.actualBoundingBoxRight as Double
        val t = -(m.actualBoundingBoxAscent as Double); val b = m.actualBoundingBoxDescent as Double
        if (rt - l <= 0.0 || b - t <= 0.0 || s.isBlank()) { r.left = 0; r.top = 0; r.right = 0; r.bottom = 0; return }
        r.left = floor(l).toInt(); r.right = ceil(rt).toInt(); r.top = floor(t).toInt(); r.bottom = ceil(b).toInt()
    }
    fun getTextWidths(chars: CharArray, start: Int, count: Int, widths: FloatArray): Int {
        for (i in 0 until count) widths[i] = (measure(chars[start + i].toString()).width as Double).toFloat()
        return count
    }
    companion object {
        const val ANTI_ALIAS_FLAG = 1
        private val scratch = (document.createElement("canvas") as HTMLCanvasElement).getContext("2d") as CanvasRenderingContext2D
    }
}

class Canvas(private val bitmap: Bitmap) {
    fun drawText(chars: CharArray, start: Int, count: Int, x: Float, y: Float, paint: Paint) {
        val g = bitmap.g
        g.font = paint.font()
        g.fillStyle = "#fff"
        g.asDynamic().textBaseline = "alphabetic"
        g.fillText(chars.concatToString(start, start + count), x.toDouble(), y.toDouble())
    }
}
