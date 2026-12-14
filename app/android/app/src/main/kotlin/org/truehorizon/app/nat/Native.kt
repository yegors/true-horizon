package org.truehorizon.app.nat

/**
 * The panel's own code, compiled into the app (src/main/cpp). It reads terrain regions, the
 * navigation database, the airspace store and the approach pack, as the panel reads them, and
 * keeps the phone's copy of the panel's terrain store.
 */
object Native {
    init { System.loadLibrary("th") }

    external fun loadRegion(data: ByteArray): Int
    external fun clearRegion()
    external fun loadAirspace(data: ByteArray): Int
    external fun loadApproaches(root: String): Int
    external fun hasRegion(): Boolean

    // The ground: the phone's copy of the panel's terrain store (tools/phone/GroundCache.h).
    external fun groundOpen(root: String, tag: Int, others: Boolean): Boolean
    /** Deletes the folders of every store but the one open. */
    external fun groundDropOthers()
    external fun groundClose()
    external fun groundTag(): Int
    /** Goes up whenever what the phone knows of the ground changes. */
    external fun groundSerial(): Int
    external fun groundPut(level: Int, row: Int, col: Int, kind: Int, packed: ByteArray?, bytes: Int, sum: Int): Boolean
    /** The link's GroundKind of a chunk, or [MISSING]. */
    external fun groundKind(level: Int, row: Int, col: Int): Int
    /**
     * A square of samples, `n` by `n`, every `step`th from (row, col) of a level: even metres, bit 0
     * set over water. Bits of [LAND], [COARSER], [NOTHING]. `missed`, when given (16 long), gets
     * how many chunks of the level were not here, then their keys.
     */
    external fun heights(level: Int, row: Int, col: Int, n: Int, step: Int, out: ShortArray, missed: LongArray?): Int
    external fun groundM(latitude: Double, longitude: Double): Float
    /**
     * The missing chunks of a level nearest (row, col), ring by ring from ring `from` out to
     * `reach` (rings `wide` times as wide as tall), only under known land when `landUnder`: at
     * most `most` keys into `out`. Returns (the ring of the first) shl 32 or (how many).
     */
    external fun groundNearestMissing(level: Int, row: Int, col: Int, from: Int, reach: Int, wide: Double, landUnder: Boolean,
                                      out: LongArray, most: Int): Long
    external fun groundMisses(out: LongArray): Int
    /** Chunks of each level (8), water, refused, bytes on the phone, chunks unpacked, chunks found spoilt. */
    external fun groundStats(out: LongArray)
    external fun groundTrim(budget: Long, latitude: Double, longitude: Double, keepFrom: Int): Long
    /** How far in the last trim had to reach, in widths of a chunk of each one's own level: infinite when all fitted. */
    external fun groundHorizon(): Double
    external fun groundClear()
    external fun loadTables(runways: ByteArray?, obstacles: ByteArray?): Boolean
    external fun runways(): ByteArray
    external fun obstacles(): ByteArray

    // Airspace, as the panel's own reader answers (firmware/panel/Airspace.h). The app's map decodes these with ui/MapAirspace.kt.
    /** Which airspace store is in: 0 without one, else a number that changes with each store loaded. Takes no lock: it may be asked every frame. */
    external fun airspaceSerial(): Int
    /**
     * The airspace whose box touches the given one (degrees), as numbers: the store's serial, its
     * first day and the day it expires (yyyymmdd), how many follow, and for each its number in the
     * store, kind, flags, floor and ceiling in feet, frequency above 100 MHz in kHz, its box
     * (south, west, north, east), the point well inside it, the number of its rings, and each ring
     * as a count and that many (latitude, longitude), all in millionths of a degree. `rangeNm` is
     * the map's range, by which the panel decides which kinds show (0: every kind); one whose box
     * is under `least` millionths of a degree both ways is left out; at most `most` are given.
     * Null without a store.
     */
    external fun airspaceIn(south: Double, west: Double, north: Double, east: Double, rangeNm: Int, least: Int, most: Int): IntArray?
    /**
     * A line for each of those airspaces, by its number in the store `serial`: ident, name, detail,
     * times of use, how the panel says it in a sentence, and its tower's frequency above 100 MHz in
     * kHz from the navigation database (0: none), separated by tabs. Null when another store has
     * been loaded since.
     */
    external fun airspaceWords(serial: Int, records: IntArray): String?

    external fun search(query: String, havePosition: Boolean, latitude: Double, longitude: Double): String
    external fun nearest(latitude: Double, longitude: Double, most: Int): String
    external fun airportsIn(south: Double, west: Double, north: Double, east: Double, minRunway: Int, most: Int): String
    external fun navdataDate(): String
    external fun approaches(ident: String): String
    external fun approachCycle(): String

    const val LAND = 1
    const val COARSER = 2
    const val NOTHING = 4
    const val MISSING = 254

    /** A chunk's key, as GroundCache makes them. */
    fun key(level: Int, row: Int, col: Int): Long = (level.toLong() shl 48) or ((row.toLong() and 0xffffff) shl 24) or (col.toLong() and 0xffffff)
    fun levelOf(key: Long) = (key ushr 48).toInt()
    fun rowOf(key: Long) = ((key ushr 24) and 0xffffff).toInt()
    fun colOf(key: Long) = (key and 0xffffff).toInt()
}
