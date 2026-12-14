@file:Suppress("unused", "UNUSED_PARAMETER")
package android.os

class Looper private constructor() { companion object { private val main = Looper(); fun getMainLooper() = main } }

/** Runs what it is given at once: there is one thread. */
class Handler(looper: Looper) {
    fun post(r: () -> Unit): Boolean { r(); return true }
}

object SystemClock {
    private val zero = js("performance.now()") as Double
    fun elapsedRealtime(): Long = ((js("performance.now()") as Double)).toLong()
    fun uptimeMillis(): Long = elapsedRealtime()
}

object Process { fun setThreadPriority(p: Int) {} }

object PowerManager {
    const val THERMAL_STATUS_NONE = 0
    const val THERMAL_STATUS_LIGHT = 1
    const val THERMAL_STATUS_MODERATE = 2
    const val THERMAL_STATUS_SEVERE = 3
}
