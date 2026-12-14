@file:Suppress("unused", "UNUSED_PARAMETER")
package android.view

import android.content.Context

class Surface
class Display

/** The page's canvas, as the display's surface. The page tells it its size in pixels. */
class SurfaceView(val context: Context) {
    var width = 0; private set
    var height = 0; private set
    val display: Display? = null
    internal var onResize: ((Int, Int) -> Unit)? = null
    fun resize(w: Int, h: Int) { width = w; height = h; onResize?.invoke(w, h) }
}

/** The browser's frame callback. */
class Choreographer private constructor() {
    fun interface FrameCallback { fun doFrame(frameTimeNanos: Long) }
    private val waiting = ArrayList<FrameCallback>()
    fun postFrameCallback(c: FrameCallback) { if (c !in waiting) waiting += c; ask() }
    fun removeFrameCallback(c: FrameCallback) { waiting -= c }
    private var asked = false
    private fun ask() {
        if (asked) return
        asked = true
        kotlinx.browser.window.requestAnimationFrame { ms ->
            asked = false
            val now = (ms * 1e6).toLong()
            val these = waiting.toList(); waiting.clear()
            for (c in these) c.doFrame(now)
        }
    }
    companion object { private val one = Choreographer(); fun getInstance() = one }
}

/** A finger on the display: the page's pointer events, as Android's touch events carry them. */
class MotionEvent(val actionMasked: Int, private val xs: FloatArray, private val ys: FloatArray, private val ids: IntArray,
                  val actionIndex: Int, val eventTime: Long) {
    val x get() = xs[0]
    val y get() = ys[0]
    val pointerCount get() = xs.size
    fun getX(i: Int) = xs[i]
    fun getY(i: Int) = ys[i]
    fun getPointerId(i: Int) = ids[i]
    fun findPointerIndex(id: Int) = ids.indexOf(id)
    companion object {
        const val ACTION_DOWN = 0
        const val ACTION_UP = 1
        const val ACTION_MOVE = 2
        const val ACTION_CANCEL = 3
        const val ACTION_POINTER_DOWN = 5
        const val ACTION_POINTER_UP = 6
    }
}
