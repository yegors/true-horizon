// The parts of the Java library the app's files use that Kotlin/JS does not have. Each app package
// sees them by the Java names through its own typealiases (Packages.kt), as a JVM file sees
// java.lang without an import.
package org.truehorizon.web.jvm

import kotlin.math.PI

object JMath {
    fun toRadians(d: Double): Double = d * (PI / 180.0)
    fun toDegrees(r: Double): Double = r * (180.0 / PI)
    fun floor(x: Double): Double = kotlin.math.floor(x)
    fun abs(x: Double): Double = kotlin.math.abs(x)
    fun abs(x: Float): Float = kotlin.math.abs(x)
    fun abs(x: Int): Int = kotlin.math.abs(x)
    fun abs(x: Long): Long = kotlin.math.abs(x)
    fun asin(x: Double): Double = kotlin.math.asin(x)
    fun atan(x: Double): Double = kotlin.math.atan(x)
    fun atan2(y: Double, x: Double): Double = kotlin.math.atan2(y, x)
    fun tan(x: Double): Double = kotlin.math.tan(x)
    fun exp(x: Double): Double = kotlin.math.exp(x)
    fun sqrt(x: Double): Double = kotlin.math.sqrt(x)
    // Java's rounding: half up, to an Int for a Float and a Long for a Double.
    fun round(x: Float): Int = kotlin.math.floor(x + .5f).toInt()
    fun round(x: Double): Long = kotlin.math.floor(x + .5).toLong()
}

private val started = js("performance.now()") as Double

object JSystem {
    fun nanoTime(): Long = ((js("performance.now()") as Double) * 1e6).toLong()
    fun currentTimeMillis(): Long = (js("Date.now()") as Double).toLong()
    fun arraycopy(src: Any, srcPos: Int, dest: Any, destPos: Int, length: Int) {
        val s: dynamic = src; val d: dynamic = dest
        if (s === d && srcPos < destPos) { for (i in length - 1 downTo 0) d[destPos + i] = s[srcPos + i] }
        else for (i in 0 until length) d[destPos + i] = s[srcPos + i]
    }
}

class InterruptedException : Exception()

fun interface Runnable { fun run() }

/**
 * A thread, on a page that has one. Started, its body is run again at every frame (Threads.pump)
 * until it is interrupted. A body here is a worker's loop: the moment it would wait for more work
 * (a queue's poll, a sleep), it is told it is interrupted instead, returns, and goes on from the
 * top next frame. Each frame the workers have a few milliseconds between them.
 */
class JThread(private val body: () -> Unit, @Suppress("UNUSED_PARAMETER") name: String = "") {
    constructor(body: Runnable, name: String = "") : this({ body.run() }, name)
    private var live = false
    var priority = 5
    fun start() { live = true; Threads.all += this }
    fun interrupt() { live = false; Threads.all -= this }
    fun join(@Suppress("UNUSED_PARAMETER") ms: Long = 0) {}
    internal fun runOnce() {
        if (!live) return
        try { body() } catch (_: InterruptedException) { }
    }
    companion object {
        const val MAX_PRIORITY = 10
        fun sleep(@Suppress("UNUSED_PARAMETER") ms: Long) { throw InterruptedException() }
    }
}

object Threads {
    internal val all = ArrayList<JThread>()
    /** When this frame's share of work ends, on performance.now()'s clock. */
    var until = 0.0
    fun now(): Double = js("performance.now()") as Double
    /** True when the workers have had their share of this frame: a wait in one ends its turn. */
    fun spent(): Boolean = now() >= until
    fun pump(budgetMs: Double) {
        until = now() + budgetMs
        for (t in all.toList()) { if (spent()) break; t.runOnce() }
    }
}

class Charset internal constructor(val name: String)
object Charsets { val UTF_8 = Charset("UTF-8") }

@Target(AnnotationTarget.FIELD, AnnotationTarget.PROPERTY) annotation class JvmField
@Target(AnnotationTarget.FUNCTION) annotation class JvmStatic
@Target(AnnotationTarget.FIELD, AnnotationTarget.PROPERTY) annotation class Volatile

/** "%02x", "%d", "%s", "%.1f" and the like: what the app's files format. */
fun format(pattern: String, args: Array<out Any?>): String {
    val out = StringBuilder()
    var i = 0; var k = 0
    while (i < pattern.length) {
        val c = pattern[i]
        if (c != '%') { out.append(c); i++; continue }
        var j = i + 1
        while (j < pattern.length && pattern[j] in "0123456789.-+") j++
        val spec = pattern.substring(i + 1, j); val kind = pattern[j]
        if (kind == '%') { out.append('%'); i = j + 1; continue }
        val zero = spec.startsWith("0"); val width = spec.substringBefore('.').trimStart('0', '-', '+').toIntOrNull() ?: 0
        val digits = if ('.' in spec) spec.substringAfter('.').toInt() else 6
        val a = args[k++]
        var s = when (kind) {
            'x' -> ((a as Number).toLong() and if (a is Byte) 0xff else if (a is Short) 0xffff else if (a is Int) 0xffffffffL else -1L).toString(16)
            'X' -> ((a as Number).toLong() and if (a is Byte) 0xff else 0xffffffffL).toString(16).uppercase()
            'd' -> (a as Number).toLong().toString()
            'f' -> fixed((a as Number).toDouble(), digits)
            else -> a.toString()
        }
        if (spec.startsWith("+") && kind in "df" && !s.startsWith("-")) s = "+$s"
        while (s.length < width) s = (if (zero) "0" else " ") + s
        out.append(s)
        i = j + 1
    }
    return out.toString()
}

private fun fixed(v: Double, digits: Int): String = (v.asDynamic().toFixed(digits) as String)
