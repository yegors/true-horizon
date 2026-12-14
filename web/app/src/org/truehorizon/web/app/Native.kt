// The app's native library (nat/Native.kt, cpp/th_jni.cpp) is the panel's own code. On the page the
// panel's code is already there, in the panel's program beside the app: the readers here ask it.
package org.truehorizon.app.nat

import org.khronos.webgl.Int16Array
import org.khronos.webgl.Int32Array
import org.khronos.webgl.Int8Array

object Native {
    /** The panel's program as site/runtime.js runs it: `panel` its exports, `memory` its memory. */
    var program: dynamic = null
    private val panel: dynamic get() = program.panel
    private val buffer: dynamic get() = program.memory.buffer

    fun hasRegion(): Boolean = panel.appRegionLevels() as Int != 0
    /** The page's region stands for the panel's store: no store of the phone's own. */
    fun groundTag(): Int = 0
    fun groundSerial(): Int = 1
    fun groundKind(level: Int, row: Int, col: Int): Int = panel.appGroundKind(level, row, col) as Int

    /** As the app's: bits of LAND, COARSER and NOTHING. The region reads coarser levels outside its boxes itself. */
    fun heights(level: Int, row: Int, col: Int, n: Int, step: Int, out: ShortArray, missed: LongArray?): Int {
        val land = panel.appHeights(level, row, col, n, step) as Int
        if (land < 0) return NOTHING
        out.unsafeCast<Int16Array>().set(Int16Array(buffer, panel.appHeightsBuffer() as Int, n * n))
        return if (land == 1) LAND else 0
    }

    fun groundM(latitude: Double, longitude: Double): Float = (panel.appGround(latitude, longitude) as Double).toFloat()

    private fun bytes(at: Int, n: Int): ByteArray {
        val out = ByteArray(n)
        if (n > 0) out.unsafeCast<Int8Array>().set(Int8Array(buffer, at, n))
        return out
    }
    fun runways(): ByteArray = bytes(panel.appRunways() as Int, panel.appRunwayBytes() as Int)
    fun obstacles(): ByteArray = bytes(panel.appObstacles() as Int, panel.appObstacleBytes() as Int)

    // Airspace, from the store the page's panel holds: the panel's program answers what the app's own
    // library answers on a phone (web/WebPanel.cpp, appAirspaceIn and appAirspaceWords), in the same numbers and words.
    fun airspaceSerial(): Int = panel.appAirspaceSerial() as Int
    fun airspaceIn(south: Double, west: Double, north: Double, east: Double, rangeNm: Int, least: Int, most: Int): IntArray? {
        val n = panel.appAirspaceIn(south, west, north, east, rangeNm, least, most) as Int
        if (n < 4) return null
        val out = IntArray(n)
        out.unsafeCast<Int32Array>().set(Int32Array(buffer, panel.appAirspaceBuffer() as Int, n))
        return out
    }
    fun airspaceWords(serial: Int, records: IntArray): String? {
        val at = panel.appAirspaceAsk(records.size) as Int
        if (at == 0) return null
        Int32Array(buffer, at, records.size).set(records.unsafeCast<Int32Array>())
        val n = panel.appAirspaceWords(serial, records.size) as Int
        if (n < 0) return null
        return bytes(panel.appAirspaceWordsBuffer() as Int, n).decodeToString()
    }

    const val LAND = 1
    const val COARSER = 2
    const val NOTHING = 4
    const val MISSING = 254

    fun key(level: Int, row: Int, col: Int): Long = (level.toLong() shl 48) or ((row.toLong() and 0xffffff) shl 24) or (col.toLong() and 0xffffff)
    fun levelOf(key: Long) = (key ushr 48).toInt()
    fun rowOf(key: Long) = ((key ushr 24) and 0xffffff).toInt()
    fun colOf(key: Long) = (key and 0xffffff).toInt()
}
