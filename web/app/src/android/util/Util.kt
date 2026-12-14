@file:Suppress("unused", "UNUSED_PARAMETER")
package android.util

class DisplayMetrics(val density: Float)

object Log {
    fun i(tag: String, text: String): Int { console.log("$tag: $text"); return 0 }
    fun w(tag: String, text: String, e: Throwable? = null): Int { console.warn("$tag: $text", e); return 0 }
    fun e(tag: String, text: String, e: Throwable? = null): Int { console.error("$tag: $text", e); return 0 }
}
