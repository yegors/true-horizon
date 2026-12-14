package org.truehorizon.app.ui

import org.truehorizon.app.nat.Native
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Airspace as the map, its profile and the flight display's small map draw it: what the panel's own
 * reader gives of its store (Native.airspaceIn), and the panel's rules about it (firmware/panel/
 * Airspace.h and AirspaceMap.h), kept in the panel's own arithmetic so the two screens agree on
 * which side of a line a point is. Nothing of Android is in here, and nothing of the store's file:
 * the page for the browser compiles this file as it is.
 *
 * The store holds published boundaries only: no NOTAMs, no temporary restrictions, and no
 * knowledge of whether a part-time area is active.
 */

/** The panel's kinds (airspace::Kind). */
object AirKind {
    const val ClassB = 0
    const val ClassC = 1
    const val ClassD = 2
    const val Restricted = 3
    const val Prohibited = 4
    const val Danger = 5
    const val Warning = 6
    const val Alert = 7
    const val Advisory = 8
    const val Moa = 9
}

/** The panel's flags (airspace::Flag). */
object AirFlag {
    const val FloorAgl = 1
    const val CeilingAgl = 2
    const val NoCeiling = 4
    const val PartTime = 8
    const val ControlZone = 16
    const val TerminalArea = 32
    /** The floor is a flight level, given in feet. */
    const val FloorLevel = 64
    const val CeilingLevel = 128
}

/** How an outline is drawn: the panel's five lines (AirLine). */
enum class AirLine { Solid, Heavy, Dashed, Ticked, Fine }

/**
 * One airspace. Places are millionths of a degree, as the store has them. `rings` are its outlines,
 * each (latitude, longitude) pairs: a ring inside another is a hole, and each is turned with the
 * airspace on its left. Limits are feet above sea level unless a flag says above ground or a flight level.
 */
class AirVolume(val record: Int, val kind: Int, val flags: Int, val floorFt: Int, val ceilingFt: Int, val khz: Int,
                val south: Int, val west: Int, val north: Int, val east: Int, val labelLatitude: Int, val labelLongitude: Int,
                val rings: Array<IntArray>) {
    /** Its ident on the map, its name, a detail (the unit and sector, or who controls it), its times of use. */
    var ident = ""
    var name = ""
    var detail = ""
    var times = ""
    /** As the panel says it in a sentence: "Seattle Class B", "Restricted area R-6714A". */
    var spoken = ""
    /** Its tower's frequency from the navigation database, above 100 MHz in kHz, for when the store gives none. */
    var towerKhz = 0

    /** It takes a clearance. */
    val controlled: Boolean get() = kind <= AirKind.ClassD
    /** Somewhere to stay out of, whatever the radio says. */
    val keepOut: Boolean get() = kind == AirKind.Restricted || kind == AirKind.Prohibited || kind == AirKind.Danger
    /** What the map always shows and the panel speaks of; the rest only ask for care. */
    val matters: Boolean get() = controlled || keepOut
    val fromSurface: Boolean get() = flags and AirFlag.FloorAgl != 0 && floorFt <= 0
    /** A limit of it is given above the ground, so on the profile it follows the ground. */
    val followsGround: Boolean get() = (flags and AirFlag.FloorAgl != 0 && floorFt > 0) || flags and AirFlag.CeilingAgl != 0
    val partTime: Boolean get() = flags and AirFlag.PartTime != 0

    /** Its floor and ceiling in feet above sea level, over ground at `groundFt`. */
    fun floorAt(groundFt: Float): Float =
        if (flags and AirFlag.FloorAgl != 0) (if (floorFt <= 0) -1e6f else groundFt + floorFt) else floorFt.toFloat()
    fun ceilingAt(groundFt: Float): Float =
        if (flags and AirFlag.NoCeiling != 0) 1e6f else if (flags and AirFlag.CeilingAgl != 0) groundFt + ceilingFt else ceilingFt.toFloat()

    /** The panel's line for its kind: Class B heavy, C plain, D dashed, an area to keep out of ticked on its inside, the rest fine dashes. */
    val line: AirLine get() = when {
        kind == AirKind.ClassB -> AirLine.Heavy
        kind == AirKind.ClassD -> AirLine.Dashed
        keepOut -> AirLine.Ticked
        controlled -> AirLine.Solid
        else -> AirLine.Fine
    }

    /** What stands before its limits on the map: the class letter, or its ident. */
    val tag: String get() = if (controlled) "BCD"[kind].toString() else ident

    /** What it is, as the panel's sheet heads it. */
    val kindWords: String get() = when (kind) {
        AirKind.ClassB -> "Class B"
        AirKind.ClassC -> "Class C"
        AirKind.ClassD -> "Class D"
        AirKind.Restricted -> "Restricted area"
        AirKind.Prohibited -> "Prohibited area"
        AirKind.Danger -> "Danger area"
        AirKind.Warning -> "Warning area"
        AirKind.Alert -> "Alert area"
        AirKind.Advisory -> "Advisory area"
        AirKind.Moa -> "Military operations area"
        else -> "Airspace"
    }
    /** "Control zone" or "Terminal area", for controlled airspace that is one. */
    val partWords: String get() = if (!controlled) "" else if (flags and AirFlag.ControlZone != 0) "Control zone"
        else if (flags and AirFlag.TerminalArea != 0) "Terminal area" else ""

    /** The name the sheet shows large: a controlled airspace's name, an area's ident. */
    val title: String get() = (if (controlled) name else ident).ifEmpty { spoken.ifEmpty { kindWords } }
    /** And the line under it: the sector, or an area's name and who controls it. */
    val second: String get() = if (controlled || name == ident) detail else if (detail.isEmpty()) name else "$name · $detail"

    /** The frequency the sheet shows, above 100 MHz in kHz (0: none), and what it calls it. */
    val frequencyKhz: Int get() = if (khz != 0) khz else towerKhz
    val frequencyWords: String get() = if (khz == 0 || detail.startsWith("Tower")) "Tower" else if (detail.contains("Approach")) "Approach" else "Frequency"

    /**
     * The panel told of an airspace by its number in its own store and sent its name: whether this one,
     * at that number in the phone's copy, is it. The name is a controlled airspace's name or an area's
     * ident, as the panel's strip writes it, which may be cut short to fit. A copy of another cycle,
     * where the number is some other airspace, fails this, and the phone then singles none out. The shelves
     * of a terminal area share its name and lie together in the store, so the limits the panel sent with the
     * name (its strip's ceiling and floor, as limitBare writes them) have to be this one's too.
     */
    fun isTold(told: String, top: String = "", floor: String = ""): Boolean =
        told.length >= 3 && (if (controlled) name else ident).startsWith(told) &&
            (top.isEmpty() || top == limitBare(true)) && (floor.isEmpty() || floor == limitBare(false))

    /**
     * The sectors of a terminal area, a zone and the area over it, the lettered parts of a restricted
     * area: to the pilot one airspace. Controlled airspace by its class, name and ident; an area to keep out
     * of by its number without its last letter (airspace::related).
     */
    fun related(other: AirVolume): Boolean {
        if (record == other.record) return true
        // Two aerodromes' zones can share a town's name: one airspace only with the same ident too, or when one has none.
        if (controlled) return kind == other.kind && name == other.name && (ident.isEmpty() || other.ident.isEmpty() || ident == other.ident)
        if (!keepOut || !other.keepOut) return false
        val n = stemLength(ident)
        return n == stemLength(other.ident) && ident.regionMatches(0, other.ident, 0, n)
    }

    private fun limit(ceiling: Boolean, none: String, surface: String, each: (ft: Int, agl: Boolean) -> String): String {
        if (ceiling && flags and AirFlag.NoCeiling != 0) return none
        val ft = if (ceiling) ceilingFt else floorFt
        val agl = flags and (if (ceiling) AirFlag.CeilingAgl else AirFlag.FloorAgl) != 0
        val level = flags and (if (ceiling) AirFlag.CeilingLevel else AirFlag.FloorLevel) != 0
        if (agl && ft <= 0) return surface
        if (level) return "FL" + (ft / 100).toString().padStart(3, '0')
        return each(ft, agl)
    }
    /** A limit for a sentence or a sheet: "2,500 ft", "1,200 ft AGL", "FL180", "surface", "unlimited" (the panel's airFeet). */
    fun limitFeet(ceiling: Boolean): String = limit(ceiling, "unlimited", "surface") { ft, agl -> grouped(ft) + if (agl) " ft AGL" else " ft" }
    /** A limit for the map, in hundreds of feet as a chart prints it: "25", "12 AGL", "FL180", "SFC", "UNL" (airHundreds). */
    fun limitHundreds(ceiling: Boolean): String = limit(ceiling, "UNL", "SFC") { ft, agl -> ((ft + 50) / 100).toString() + if (agl) " AGL" else "" }
    /** A limit for the profile, whose scale is in feet: "2,500", "1,200 AGL", "FL180", "SFC", "UNL" (airLimit). */
    fun limitBare(ceiling: Boolean): String = limit(ceiling, "UNL", "SFC") { ft, agl -> grouped(ft) + if (agl) " AGL" else "" }
    /** Floor to ceiling for the profile: "3,000–10,000", "SFC–2,500". */
    val limits: String get() = limitBare(false) + "–" + limitBare(true)

    /**
     * Whether a place is inside it: a line from the place crosses its rings an odd number of times.
     * In single precision on differences from the place, as the panel's (airspace::contains).
     */
    fun contains(latitude: Int, longitude: Int): Boolean {
        if (latitude < south || latitude > north || longitude < west || longitude > east) return false
        var inside = false
        for (ring in rings) {
            val n = ring.size / 2
            for (i in 0 until n) {
                val j = (i + 1) % n
                val ay = (ring[2 * i] - latitude).toFloat(); val by = (ring[2 * j] - latitude).toFloat()
                if ((ay > 0) == (by > 0)) continue
                val ax = (ring[2 * i + 1] - longitude).toFloat(); val bx = (ring[2 * j + 1] - longitude).toFloat()
                if (ax + (bx - ax) * (ay / (ay - by)) > 0) inside = !inside
            }
        }
        return inside
    }

    /** Miles from a place to the nearest of its sides. Not "inside": ask [contains] for that. */
    fun edgeNm(latitude: Int, longitude: Int): Float {
        val kx = 6e-5f * cos(latitude * 1e-6f * RADIANS); val ky = 6e-5f
        var best = 1e18f
        for (ring in rings) {
            val n = ring.size / 2
            for (i in 0 until n) {
                val j = (i + 1) % n
                val ax = (ring[2 * i + 1] - longitude) * kx; val ay = (ring[2 * i] - latitude) * ky
                val dx = (ring[2 * j + 1] - longitude) * kx - ax; val dy = (ring[2 * j] - latitude) * ky - ay
                val l2 = dx * dx + dy * dy
                val t = (if (l2 > 0) -(ax * dx + ay * dy) / l2 else 0f).coerceIn(0f, 1f)
                val x = ax + dx * t; val y = ay + dy * t
                best = min(best, x * x + y * y)
            }
        }
        return sqrt(best)
    }

    /**
     * In play for this flight: where it is, or is going, or just above it (floor no more than
     * 1,500 ft above the higher of the aircraft and its target, ceiling no more than 500 ft below
     * the lower). Held by 200 ft once it is. Without an altitude everything is. A limit above
     * ground is taken over ground anywhere up to 5,000 ft: in play sooner, not later (airInPlay).
     */
    fun inPlay(altFt: Float, targetFt: Float, was: Boolean = false): Boolean {
        if (!altFt.isFinite()) return true
        val t = if (targetFt.isFinite()) targetFt else altFt
        val slack = if (was) 200f else 0f
        return floorAt(0f) <= max(altFt, t) + 1500 + slack && ceilingAt(if (flags and AirFlag.CeilingAgl != 0) 5000f else 0f) >= min(altFt, t) - 500 - slack
    }

    /**
     * Where a straight path over the ground is over it, whatever the height: up to four stretches,
     * each (from, to) in miles from the path's start, in order. The path leaves (latitude,
     * longitude) on the true `bearing` and is `lengthNm` long, on a plane of miles east and north
     * of its start, as the panel's (airspace::passage). Empty when it is never over it.
     */
    fun passage(latitude: Double, longitude: Double, bearing: Float, lengthNm: Float): FloatArray {
        val lat0 = (latitude * 1e6).roundToInt(); val lon0 = (longitude * 1e6).roundToInt()
        val sinB = sin(bearing * RADIANS); val cosB = cos(bearing * RADIANS)
        val kx = 6e-5f * max(.05f, cos(latitude.toFloat() * RADIANS))
        val most = 8
        val cut = FloatArray(most)
        var cuts = 0; var ahead = 0
        for (ring in rings) {
            val n = ring.size / 2
            for (i in 0 until n) {
                val j = (i + 1) % n
                val ax = (ring[2 * i + 1] - lon0) * kx; val ay = (ring[2 * i] - lat0) * 6e-5f
                val bx = (ring[2 * j + 1] - lon0) * kx; val by = (ring[2 * j] - lat0) * 6e-5f
                // To the right of the path.
                val ac = ax * cosB - ay * sinB; val bc = bx * cosB - by * sinB
                if ((ac > 0) == (bc > 0)) continue
                // Along it.
                val aa = ax * sinB + ay * cosB; val ba = bx * sinB + by * cosB
                val along = aa + (ba - aa) * (ac / (ac - bc))
                if (along <= 0) continue
                ahead++  // However far: an odd number of them and the path starts inside.
                if (along > lengthNm) continue
                if (cuts == most) {  // Full: the farthest goes.
                    if (along >= cut[most - 1]) continue
                    cuts--
                }
                var at = cuts++
                while (at > 0 && cut[at - 1] > along) { cut[at] = cut[at - 1]; at-- }
                cut[at] = along
            }
        }
        val out = FloatArray(8)
        var count = 0
        var inside = ahead and 1 != 0
        var from = 0f
        for (i in 0 until cuts) {
            if (inside && count < 4) { out[2 * count] = from; out[2 * count + 1] = cut[i]; count++ }
            from = cut[i]
            inside = !inside
        }
        if (inside && count < 4) { out[2 * count] = from; out[2 * count + 1] = lengthNm; count++ }
        return out.copyOf(2 * count)
    }
}

private const val RADIANS = 0.0174532925f

/** What one question of the store gave: which store it was, its first day and the day it expires (yyyymmdd), and the airspace. */
class AirspaceSet(val serial: Int, val effective: Int, val expires: Int, val volumes: List<AirVolume>) {
    /** Their numbers in the store, to ask their words by. */
    fun records(): IntArray = IntArray(volumes.size) { volumes[it].record }

    /** Gives each its words, from the lines of Native.airspaceWords. */
    fun name(words: String) {
        val lines = words.split('\n')
        for ((k, v) in volumes.withIndex()) {
            val f = lines.getOrNull(k)?.split('\t') ?: continue
            if (f.size < 6) continue
            v.ident = f[0]; v.name = f[1]; v.detail = f[2]; v.times = f[3]; v.spoken = f[4]; v.towerKhz = f[5].toIntOrNull() ?: 0
        }
    }

    /**
     * The airspace over a place, lowest first: by its floor, one from the surface before any other,
     * then by its ceiling. So a list of them reads upward, as the air is climbed through.
     */
    fun at(latitude: Int, longitude: Int): List<AirVolume> =
        volumes.filter { it.contains(latitude, longitude) }.sortedWith(compareBy<AirVolume>({ it.floorAt(0f) }, { it.ceilingAt(0f) }, { it.record }))
}

/** The numbers of Native.airspaceIn as airspace, without their words. Null when they are not whole. */
fun airspaceSet(numbers: IntArray): AirspaceSet? {
    if (numbers.size < 4) return null
    val count = numbers[3]
    if (count < 0) return null
    val volumes = ArrayList<AirVolume>(count)
    var at = 4
    for (k in 0 until count) {
        if (at + 13 > numbers.size) return null
        val ringCount = numbers[at + 12]
        if (ringCount < 0 || ringCount > numbers.size) return null
        var p = at + 13
        val rings = ArrayList<IntArray>(ringCount)
        for (r in 0 until ringCount) {
            if (p >= numbers.size) return null
            val n = numbers[p]
            if (n < 0 || n > numbers.size || p + 1 + 2 * n > numbers.size) return null
            rings.add(numbers.copyOfRange(p + 1, p + 1 + 2 * n))
            p += 1 + 2 * n
        }
        volumes.add(AirVolume(numbers[at], numbers[at + 1], numbers[at + 2], numbers[at + 3], numbers[at + 4], numbers[at + 5], numbers[at + 6],
            numbers[at + 7], numbers[at + 8], numbers[at + 9], numbers[at + 10], numbers[at + 11], rings.toTypedArray()))
        at = p
    }
    return AirspaceSet(numbers[0], numbers[1], numbers[2], volumes)
}

/**
 * The airspace in a box of degrees, with its words, from the panel's reader. `rangeNm` is the map's
 * range, by which the panel decides which kinds show; `least` leaves out what is smaller than that
 * many millionths of a degree both ways. Null without a store, or when the store was changed while
 * it was read: Native.airspaceSerial tells the two apart. It waits for the panel's code: never on
 * the thread that draws.
 */
fun readAirspace(south: Double, west: Double, north: Double, east: Double, rangeNm: Int, least: Int, most: Int): AirspaceSet? {
    val numbers = Native.airspaceIn(south, west, north, east, rangeNm, least, most) ?: return null
    val set = airspaceSet(numbers) ?: return null
    set.name(Native.airspaceWords(set.serial, set.records()) ?: return null)
    return set
}

/** An area's ident without its last letter, when that letter follows a figure: "R-6714A" is 6 long (airspace::stemLength). */
private fun stemLength(ident: String): Int {
    val n = ident.length
    return if (n >= 2 && ident[n - 1] in 'A'..'Z' && ident[n - 2] in '0'..'9') n - 1 else n
}

/** The store is past its cycle, by the GPS date (yyyymmdd, 0 when there is none): still drawn, and said to be expired. */
fun airspaceExpired(today: Int, expires: Int): Boolean = today != 0 && today >= expires

/** A day of the store's, "2026-10-29". */
fun airspaceDay(yyyymmdd: Int): String =
    (yyyymmdd / 10000).toString().padStart(4, '0') + "-" + (yyyymmdd / 100 % 100).toString().padStart(2, '0') + "-" + (yyyymmdd % 100).toString().padStart(2, '0')

/** A whole number with its thousands parted, "12,500". */
fun grouped(value: Int): String {
    val digits = (if (value < 0) -value.toLong() else value.toLong()).toString()
    val out = StringBuilder()
    for ((i, c) in digits.withIndex()) {
        if (i > 0 && (digits.length - i) % 3 == 0) out.append(',')
        out.append(c)
    }
    return if (value < 0) "-$out" else out.toString()
}

/** A frequency given above 100 MHz in kHz, as the panel writes it: "126.30", "118.275". */
fun megahertz(khzAbove100: Int): String {
    val khz = 100000 + khzAbove100
    val thousandths = (khz % 1000).toString().padStart(3, '0')
    return "${khz / 1000}." + if (khzAbove100 % 10 != 0) thousandths else thousandths.substring(0, 2)
}

/**
 * Where the aircraft is by an airspace, as the panel's sheet says it: a name for the row and its
 * words. Inside its outline: below it, above it or inside it by the altitude, or only "Over or
 * under it" when a limit follows the ground or there is no altitude. Outside: how far its edge is.
 */
fun airspaceWhere(v: AirVolume, latitude: Int, longitude: Int, altFt: Float): Pair<String, String> {
    if (!v.contains(latitude, longitude)) {
        val tenths = (v.edgeNm(latitude, longitude) * 10).roundToInt()
        return "Its edge" to "${tenths / 10}.${tenths % 10} NM"
    }
    val lo = v.floorAt(0f); val hi = v.ceilingAt(0f)
    if (!altFt.isFinite() || v.followsGround) return "You are" to "Over or under it"
    return "You are" to when {
        altFt < lo -> grouped(((lo - altFt) / 10).roundToInt() * 10) + " ft below it"
        altFt > hi -> grouped(((altFt - hi) / 10).roundToInt() * 10) + " ft above it"
        else -> "Inside it"
    }
}

/**
 * Thins an outline already on the screen, in place: a point closer than `least` pixels to the last
 * one kept is dropped, and so is the last when it lies that close to the first. `p` holds (x, y)
 * pairs, `n` of them. How many are left: under three, it is too small to draw.
 */
fun thinRing(p: FloatArray, n: Int, least: Float): Int {
    if (n <= 0) return 0
    val least2 = least * least
    var kept = 1
    for (i in 1 until n) {
        val dx = p[2 * i] - p[2 * kept - 2]; val dy = p[2 * i + 1] - p[2 * kept - 1]
        if (dx * dx + dy * dy < least2) continue
        p[2 * kept] = p[2 * i]; p[2 * kept + 1] = p[2 * i + 1]
        kept++
    }
    if (kept > 1) {
        val dx = p[0] - p[2 * kept - 2]; val dy = p[1] - p[2 * kept - 1]
        if (dx * dx + dy * dy < least2) kept--
    }
    return kept
}
