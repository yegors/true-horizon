package org.truehorizon.app.ui

import android.graphics.Paint
import android.graphics.Typeface
import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableDoubleStateOf
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.PathFillType
import androidx.compose.ui.graphics.StampedPathEffectStyle
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.truehorizon.app.Instruments
import org.truehorizon.app.Session
import org.truehorizon.app.link.Airspace
import org.truehorizon.app.link.Approach
import org.truehorizon.app.link.Fd
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.GlideFlag
import org.truehorizon.app.link.Leg
import org.truehorizon.app.link.Nav
import org.truehorizon.app.link.PlaceSource
import org.truehorizon.app.link.ProcedureFlag
import org.truehorizon.app.link.State
import org.truehorizon.app.link.Valid
import org.truehorizon.app.link.Vertical
import org.truehorizon.app.nat.Native
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.hypot
import kotlin.math.ln
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * The moving map and the ground ahead. Everything on it is the panel's: the position, the leg and
 * the plan, the approach's fixes, how far the glide reaches. The app adds only the picture under
 * them: the terrain, airports and runways, read by the panel's own readers from the data in the
 * app. Without a position there is no aircraft on the map. Airspace is drawn from the panel's own
 * store as the panel's map draws it (firmware/panel/AirspaceMap.h): outlines by kind with a soft
 * band on their inside, a label of ceiling over floor, and slabs on the profile.
 *
 * It is moved by hand: drag, pinch, double tap. Moved away from the aircraft it stays where it was
 * put, and Re-centre brings it back. A place touched on it opens its card.
 */

/** The closest and the farthest the map zooms: dp to a nautical mile. */
private const val CLOSEST = 200f
private const val FARTHEST = .6f
/** How long the map takes to do what a touch asked of it as a whole: a double tap's zoom, Re-centre, the turn to north up or track up. */
private const val EASE_MS = 220f
/** Fast at first and settling: the one ease of all three. `t` from 0 to 1. */
private fun eased(t: Float): Float = 1 - (1 - t).pow(3)
/** An angle as the short way round from north, -180 to 180. */
private fun shortWay(degrees: Float): Float = (((degrees + 180f) % 360f) + 360f) % 360f - 180f

private class Airfield(val ident: String, val name: String, val latitude: Double, val longitude: Double, val elevationFt: Int, val runwayHundredsFt: Int)
private class RunwayLine(val lat1: Double, val lon1: Double, val lat2: Double, val lon2: Double)

/** An airspace the profile's line passes over or under: the stretches of the line it is over, (from, to) in miles. */
private class Slab(val volume: AirVolume, val stretch: FloatArray)

/**
 * The ground along a line from the aircraft, in feet; not a number where the app has no terrain.
 * With it the airspace over the line, and the obstacles beside it: (miles along, top in feet above
 * sea level, height in feet) for each.
 */
private class Profile(val groundFt: FloatArray, val rangeNm: Float, val bearing: Float, val toLeg: Boolean,
                      val slabs: List<Slab> = emptyList(), val towers: FloatArray = FloatArray(0)) {
    /** The ground at a distance along it, between its samples; sea level where the app has none. */
    fun groundAt(nm: Float): Float {
        val f = (nm / rangeNm).coerceIn(0f, 1f) * (groundFt.size - 1)
        val i = f.toInt().coerceAtMost(groundFt.size - 2)
        val a = groundFt[i]; val b = groundFt[i + 1]
        return if (a.isFinite() && b.isFinite()) a + (b - a) * (f - i) else if (a.isFinite()) a else if (b.isFinite()) b else 0f
    }
}

/** The airspace's own colour, the panel's (airInk): a pale blue-violet kept apart from the colours that mean something else. */
private val AirInk = Color(0xFF93A7FF)

/** The box the airspace was last read for, the panel's range it was read at, and how far out the map was. */
private class AirQuery(val box: DoubleArray, val range: Int, val octave: Int)

/** An airspace drawn this frame that may carry a label: up to three places just inside its longer sides, each (x, y, length). */
private class AirShown(val volume: AirVolume, val inPlay: Boolean, val chosen: Boolean, val spots: FloatArray)

/** What the drawing of airspace keeps between frames, so a frame makes nothing new: the thread that draws is its only user. */
private object AirScratch {
    var points = FloatArray(2048)
    val outline = Path().apply { fillType = PathFillType.EvenOdd }
}

/** The panel's map range that suits a ring: the kinds that only ask for care show at 10 NM and closer. */
private fun airRange(ringNm: Float): Int = if (ringNm <= 10f) 10 else 20

/** The date the panel's GPS gives, yyyymmdd; 0 without one. An airspace store is expired by it, as on the panel. */
private fun today(): Int {
    val f = Session.flight
    return if (ready() && has(f.valid, Valid.Clock) && f.year > 2000) f.year * 10000 + f.month * 100 + f.day else 0
}

/** The director has an altitude set, as the panel's verticalSet. */
private fun verticalSet(f: Flight): Boolean = has(f.fdFlags, Fd.On) && f.fdVertical != Vertical.Unset

/** The altitude the director is asked for; not a number when it is asked for none. */
private fun targetFt(): Float {
    val f = Session.flight
    return if (ready() && verticalSet(f)) f.selectedAltitude.toFloat() else Float.NaN
}

/** The box the airports were last read for. */
private class AirportQuery(val box: DoubleArray, val least: Int, val serial: Int)

/** Something on the map a finger can touch, where it was last drawn. */
private class Hit(val x: Float, val y: Float, val place: () -> MapPlace)

/** What the map keeps while the app runs, so opening it again shows it as it was left. */
private object MapMemory {
    var northUp by mutableStateOf(false)
    /** How far the map has turned to what `northUp` asks: 0 track up, 1 north up, between them while it turns. */
    var north by mutableFloatStateOf(0f)
    /** The zoom: dp to a nautical mile. */
    var dpPerNm by mutableFloatStateOf(12f)
    /** The map keeps the aircraft at its anchor. False once the pilot has moved it away. */
    var follow by mutableStateOf(true)
    /** Where the map is, once moved away from the aircraft, and the way it was turned then. */
    var centreLat by mutableDoubleStateOf(0.0)
    var centreLon by mutableDoubleStateOf(0.0)
    var frozenUp by mutableFloatStateOf(0f)
    /** The ground along the track, under the map. Null: as suits the screen. */
    var profileShown by mutableStateOf<Boolean?>(null)
    var chosen by mutableStateOf<MapPlace?>(null)
    /** The card stands on the side away from the place it is about. */
    var cardRight by mutableStateOf(false)

    var airfields by mutableStateOf<List<Airfield>>(emptyList())
    var runways by mutableStateOf<List<RunwayLine>>(emptyList())
    var profile by mutableStateOf<Profile?>(null)
    /** The airspace about the view, as the panel's reader gave it; null before it is read, and without a store. */
    var airspace by mutableStateOf<AirspaceSet?>(null)
    /** Which airspace store the panel's code holds: -1 not asked yet, 0 none. */
    var airSerial by mutableIntStateOf(-1)
    var airQuery: AirQuery? = null
    /** The airspace under the place the pilot touched. */
    var airChosen by mutableStateOf<AirPick?>(null)
    /** What was in play at the last frame: held by 200 ft, so an airspace on the line does not come and go. */
    val airInPlay = HashSet<Int>()
    /** Where each airspace's label was last put, on the ground, so it stays there while it fits. */
    val airLabels = HashMap<Int, IntArray>()
    /** The obstacle table, 12 bytes each, sorted by latitude: read with the runways. */
    var obstacles: ByteBuffer? = null
    /** The climb or descent, smoothed over four seconds as the panel's profile smooths it: a gust is not a climb. */
    var vsFpm = 0f
    /** The grade of the ground's clearance last shown (0 above the path, 1 under 500 ft, 2 under 1,000 ft, 3 not in question): a better one takes 100 ft more. */
    var clearance = 3
    var coverage by mutableStateOf<Coverage?>(null)
    var coverageSerial by mutableIntStateOf(-1)
    var query: AirportQuery? = null
    /** Where the aircraft was last: the last place the panel gave. */
    var latitude = 0.0
    var longitude = 0.0
    var centred by mutableStateOf(false)

    // From the last drawing: for the hands, the feed and the facts.
    @Volatile var frame: MapFrame? = null
    @Volatile var ringNm = 10f
    var hits: List<Hit> = emptyList()
    var width = 0f
    var height = 0f
    var density = 1f
}

private fun airportsIn(box: DoubleArray, least: Int): List<Airfield> =
    Native.airportsIn(box[0], box[1], box[2], box[3], least, 4000).lineSequence().mapNotNull { line ->
        val f = line.split('\t')
        if (f.size < 6) null else Airfield(f[0], f[1].trim(), f[2].toDoubleOrNull() ?: return@mapNotNull null, f[3].toDoubleOrNull() ?: return@mapNotNull null,
            f[4].toIntOrNull() ?: 0, f[5].toIntOrNull() ?: 0)
    }.sortedByDescending { it.runwayHundredsFt }.take(400).toList()

private fun runwayLines(): List<RunwayLine> {
    val bytes = Native.runways()
    val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
    return List(bytes.size / 32) { i ->
        val at = i * 32
        RunwayLine(b.getFloat(at).toDouble(), b.getFloat(at + 8).toDouble(), b.getFloat(at + 4).toDouble(), b.getFloat(at + 12).toDouble())
    }
}

private fun ground(latitude: Double, longitude: Double, bearing: Float, rangeNm: Float, cover: Coverage?): FloatArray {
    val n = 97
    val out = FloatArray(n) { Float.NaN }
    if (cover == null) return out
    val cosLat = cos(Math.toRadians(latitude)).coerceAtLeast(.05)
    val ub = sin(Math.toRadians(bearing.toDouble())); val vb = cos(Math.toRadians(bearing.toDouble()))
    for (i in 0 until n) {
        val d = rangeNm * i / (n - 1.0)
        var top = Float.NaN
        // The highest of the line and a quarter mile either side, as the panel's profile: a peak is never shaved.
        for (side in doubleArrayOf(-.25, 0.0, .25)) {
            val lat = latitude + (vb * d - ub * side) / 60; val lon = longitude + (ub * d + vb * side) / (60 * cosLat)
            if (!cover.has(lat, lon)) continue
            val m = Native.groundM(lat, lon)
            if (m.isFinite() && (top.isNaN() || m > top)) top = m
        }
        out[i] = top * 3.28084f
    }
    return out
}

/**
 * The obstacles beside a line from a place: within 0.4 NM either side of it, from 0.2 NM out to its
 * end, the 24 tallest when there are more, as the panel's profile takes them (Terrain.h). Each is
 * (miles along, top in feet above sea level, height in feet). The table is sorted by latitude.
 */
private fun towersAlong(table: ByteBuffer?, latitude: Double, longitude: Double, bearing: Float, rangeNm: Float): FloatArray {
    if (table == null) return FloatArray(0)
    val count = table.capacity() / 12
    val cosLat = cos(Math.toRadians(latitude)).coerceAtLeast(.05)
    val ub = sin(Math.toRadians(bearing.toDouble())).toFloat(); val vb = cos(Math.toRadians(bearing.toDouble())).toFloat()
    val north = vb * rangeNm
    val south = latitude + min(0f, north) / 60.0 - .5 / 60; val top = latitude + max(0f, north) / 60.0 + .5 / 60
    var lo = 0; var hi = count
    while (lo < hi) {
        val mid = (lo + hi) / 2
        if (table.getFloat(mid * 12) < south) lo = mid + 1 else hi = mid
    }
    val most = 24
    val found = FloatArray(3 * most)
    var n = 0
    var i = lo
    while (i < count && table.getFloat(i * 12) <= top) {
        val at = i * 12
        i++
        var east = table.getFloat(at + 4) - longitude
        if (east > 180) east -= 360.0 else if (east < -180) east += 360.0
        val eastNm = (east * 60 * cosLat).toFloat(); val northNm = ((table.getFloat(at) - latitude) * 60).toFloat()
        val along = eastNm * ub + northNm * vb; val side = eastNm * vb - northNm * ub
        if (along < .2f || along > rangeNm || abs(side) > .4f) continue
        val topFt = (table.getShort(at + 8).toInt() and 0x7fff).toFloat(); val heightFt = (table.getShort(at + 10).toInt() and 0xfff).toFloat()
        var slot = n
        if (n == most) {
            // Full: the lowest of them gives way to a taller one.
            slot = 0
            for (j in 1 until most) if (found[3 * j + 1] < found[3 * slot + 1]) slot = j
            if (topFt <= found[3 * slot + 1]) continue
        } else n++
        found[3 * slot] = along; found[3 * slot + 1] = topFt; found[3 * slot + 2] = heightFt
    }
    return found.copyOf(3 * n)
}

/**
 * The airspace a line from a place passes over or under, out to its end: what the panel's reader
 * has in the box about the line, and where the line is over each (AirVolume.passage). At most 40,
 * as on the panel's profile. Empty without a store.
 */
private fun slabsAlong(latitude: Double, longitude: Double, bearing: Float, rangeNm: Float, range: Int): List<Slab> {
    val cosLat = cos(Math.toRadians(latitude)).coerceAtLeast(.05)
    val dy = cos(Math.toRadians(bearing.toDouble())) * rangeNm / 60; val dx = sin(Math.toRadians(bearing.toDouble())) * rangeNm / (60 * cosLat)
    val set = readAirspace(latitude + min(0.0, dy) - .001, longitude + min(0.0, dx) - .001, latitude + max(0.0, dy) + .001, longitude + max(0.0, dx) + .001,
        range, 0, 40) ?: return emptyList()
    return set.volumes.mapNotNull { v -> v.passage(latitude, longitude, bearing, rangeNm).takeIf { it.isNotEmpty() }?.let { Slab(v, it) } }
}

/**
 * The height of the path at a distance ahead, as the panel's profile draws it (MapScreen.h,
 * pathFtAt): toward the director's altitude at its rate and then level, or where the present climb
 * or descent is taking the aircraft, level when that is under 300 fpm. Not a number in a glide and
 * on an approach's glidepath: the panel draws its own path for those, and the link does not carry
 * what it is drawn from.
 */
private fun pathFt(nm: Float, f: Flight, altFt: Float, vsFpm: Float): Float {
    if (Session.haveGlide && has(Session.glide.flags, GlideFlag.Active) && has(Session.glide.flags, GlideFlag.Judged)) return Float.NaN
    val set = verticalSet(f)
    if (set && (f.fdVertical == Vertical.Glidepath || f.fdVertical == Vertical.Glide)) return Float.NaN
    val gs = max(if (has(f.valid, Valid.Gs) && f.gsKt.isFinite()) f.gsKt else 0f, 40f)
    val perNm = 60 / gs
    if (set) {
        val toGo = f.selectedAltitude - altFt
        var rate = f.selectedRate.toFloat()
        if (has(f.fdFlags, Fd.LevelChange)) rate = if (vsFpm * toGo > 0 && abs(vsFpm) > 300) abs(vsFpm) else 500f
        val climb = min(abs(toGo), max(rate, 100f) * perNm * nm)
        return altFt + if (toGo < 0) -climb else climb
    }
    return altFt + if (abs(vsFpm) < 300) 0f else vsFpm * perNm * nm
}

/** The direction over the ground the map turns to and the profile looks along: the track, else the true heading. */
private fun direction(): Float {
    val f = Session.flight
    return if (has(f.valid, Valid.Track)) f.track else if (has(f.valid, Valid.TrueHeading)) f.trueHeading else Float.NaN
}

/**
 * The true direction at the top of the map now. Track up it is the track, or where the map was
 * left; north up it is north; and while the map turns from one to the other (MapMemory.north) it
 * is on the short way between them.
 */
private fun upNow(): Float {
    val m = MapMemory
    val heading = direction()
    if (!havePlace() || !heading.isFinite()) return 0f
    return shortWay(if (m.follow) heading else m.frozenUp) * (1 - m.north)
}

/** The map as it is to be drawn now, in a box of w by h pixels. */
private fun frameNow(w: Float, h: Float, density: Float): MapFrame {
    val m = MapMemory
    val up = upNow()
    // Track up, the aircraft sits low, so more of what is ahead shows; it moves to the middle as the map turns north up.
    val oy = h * (.64f - .14f * m.north)
    val lat = if (m.follow) m.latitude else m.centreLat
    val lon = if (m.follow) m.longitude else m.centreLon
    return MapFrame(w, h, w / 2, oy, m.dpPerNm * density, up, lat, lon)
}

private fun currentFrame(): MapFrame? = if (MapMemory.width > 0) frameNow(MapMemory.width, MapMemory.height, MapMemory.density) else null

/** The profile's reach: the ring's, within reason. */
private fun profileRange(): Float = MapMemory.ringNm.coerceIn(1f, 50f)

/**
 * The map's body on its own, without the page around it: the moving map and what feeds it.
 * It keeps the page's zoom and its choice of track up or north up.
 */
@Composable
fun MapBody(modifier: Modifier = Modifier) {
    MapFeed()
    MapView(modifier, legChip = true)
}

/**
 * Makes what the map draws, off the main thread: the terrain's tiles as the view asks for them,
 * the airports when the view has moved past those read, and the profile about once a second.
 */
/**
 * What the panel tells of airspace, as the panel's own strip (drawAirStrip in firmware/panel/AirspaceMap.h)
 * and the flight display's (Instruments.airStrip): what it is over its name; where and when the path goes
 * into it; its ceiling over its floor; whom to call, or when it is in use. Every word is the panel's. The
 * colour of airspace for what takes a call, amber for what is to be kept out of; within the minute, and
 * inside one to keep out of, its edge is firmer and a bar stands at its left.
 */
@Composable
private fun AirStrip(nav: Nav, modifier: Modifier = Modifier) {
    val out = has(nav.airspace, Airspace.KeepOut)
    val c = if (out) Ink.amber else AirInk
    val firm = has(nav.airspace, Airspace.Close) || (out && has(nav.airspace, Airspace.Inside))
    Row(modifier.height(48.dp).pane(Ink.notice, c.copy(alpha = if (firm) .875f else .44f)), verticalAlignment = Alignment.CenterVertically) {
        if (nav.airspaceTag.isEmpty()) {
            // A panel that sent the sentence alone.
            Say(nav.airspaceText, 15, if (out) Ink.amber else Ink.ink, Numbers, Modifier.padding(horizontal = 13.dp))
            return@Row
        }
        if (firm) Box(Modifier.width(3.dp).fillMaxHeight().background(c))
        @Composable fun divider() = Box(Modifier.padding(vertical = 8.dp).width(1.dp).fillMaxHeight().background(Ink.line))
        Column(Modifier.padding(start = if (firm) 13.dp else 16.dp, end = 13.dp)) {
            Row {
                Label(nav.airspaceTag, color = c, size = 11)
                if (has(nav.airspace, Airspace.Stale)) Label("Data expired", Modifier.padding(start = 9.dp), Ink.amber, 11)
            }
            Say(nav.airspaceName, 15)
        }
        if (nav.airspaceWhen.isNotEmpty()) {
            divider()
            Column(Modifier.padding(horizontal = 13.dp)) {
                Label(nav.airspaceWhenLabel, size = 11)
                Say(nav.airspaceWhen, 18, if (out) Ink.amber else Ink.ink, Numbers)
            }
        }
        divider()
        Column(Modifier.padding(horizontal = 13.dp).width(androidx.compose.foundation.layout.IntrinsicSize.Max), horizontalAlignment = Alignment.CenterHorizontally) {
            Say(nav.airspaceTop, 14, family = Numbers)
            Box(Modifier.fillMaxWidth().height(1.dp).background(c.copy(alpha = .56f)))
            Say(nav.airspaceFloor, 14, family = Numbers)
        }
        if (nav.airspaceLast.isNotEmpty()) {
            divider()
            Column(Modifier.padding(horizontal = 13.dp)) {
                Label(nav.airspaceLastLabel, size = 11)
                Say(nav.airspaceLast, if (out) 13 else 17, family = if (out) Words else Numbers)
            }
        }
    }
}

@Composable
private fun MapFeed() {
    val memory = MapMemory
    LaunchedEffect(Unit) {
        var profileAt = 0L
        while (true) {
            val serial = Session.terrainSerial
            if (memory.coverageSerial != serial) {
                val (cover, lines) = withContext(Dispatchers.Default) { Coverage.read() to runwayLines() }
                // The obstacles come and go with the runways: the same table of the store, or of the panel's.
                val towers = withContext(Dispatchers.Default) { Native.obstacles() }
                memory.obstacles = if (towers.size >= 12) ByteBuffer.wrap(towers).order(ByteOrder.LITTLE_ENDIAN) else null
                memory.coverage = cover; memory.runways = lines; memory.coverageSerial = serial
                memory.query = null
            }
            val cover = memory.coverage
            val f = memory.frame
            // The airspace, when the view has moved past what was read, has come much closer or gone much farther, or
            // another store is in. Without a store there is none, and what was touched in the old one is let go.
            val airSerial = Native.airspaceSerial()
            if (airSerial != memory.airSerial) {
                memory.airSerial = airSerial; memory.airQuery = null; memory.airChosen = null
                memory.airLabels.clear()
                if (airSerial == 0) memory.airspace = null
            }
            if (memory.centred && f != null && airSerial != 0) {
                val b = f.bounds()
                val range = airRange(memory.ringNm)
                val octave = floor(ln(memory.dpPerNm) / ln(2f)).toInt()
                val q = memory.airQuery
                if (q == null || q.range != range || q.octave != octave || b[0] < q.box[0] || b[1] < q.box[1] || b[2] > q.box[2] || b[3] > q.box[3]) {
                    val box = f.bounds(.5f)
                    // Level of detail: an airspace that would be under 12 dp across at this octave's widest view is not
                    // read at all, so a view of a whole country is its large airspace and not a thousand specks.
                    val least = (12.0 / 2f.pow(octave) / 60 * 1e6).toInt()
                    val set = withContext(Dispatchers.Default) { readAirspace(box[0], box[1], box[2], box[3], range, least, 400) }
                    // Null here is a store changed while it was read: asked again on the next turn.
                    if (set != null) { memory.airspace = set; memory.airQuery = AirQuery(box, range, octave) }
                }
            }
            // The flight display's airspace strip was touched (Instruments.airStrip): that airspace's card. It is looked
            // for about the aircraft, wherever the map was left, by its number in the store; and only believed when the
            // airspace at that number has the name the panel sent, so a copy of another cycle shows no card of another's.
            // The touch is answered once, by the map that finishes looking: it is let go only then, so a map that is
            // shut while it looks (a tablet's small one, as the page opens) leaves it for the next. One that found
            // no map with a store and a position within two seconds is let go, and opens no card minutes later.
            val asked = Instruments.Gutters.airspaceAsked
            val stale = android.os.SystemClock.elapsedRealtime() - Instruments.Gutters.airspaceAskedAt > 2000
            if (asked >= 0 && (airSerial == 0 || stale)) Instruments.Gutters.airspaceAsked = -1
            else if (asked >= 0 && havePlace()) {
                val told = Instruments.Gutters.airspaceAskedName
                val top = Instruments.Gutters.airspaceAskedTop; val floor = Instruments.Gutters.airspaceAskedFloor
                val lat = placeLatitude(); val lon = placeLongitude()
                val set = withContext(Dispatchers.Default) { readAirspace(lat - .75, lon - 1.1, lat + .75, lon + 1.1, 0, 0, 600) }
                if (Instruments.Gutters.airspaceAsked == asked) {
                    Instruments.Gutters.airspaceAsked = -1
                    val found = set?.volumes?.firstOrNull { it.record == asked && it.isTold(told, top, floor) }
                    if (set != null && found != null) {
                        memory.chosen = null
                        memory.cardRight = false
                        memory.airChosen = AirPick(found.labelLatitude, found.labelLongitude, listOf(found), set.effective, set.expires)
                    }
                }
            }
            val vs = Session.flight.let { if (ready() && has(it.valid, Valid.Vs) && it.vsFpm.isFinite()) it.vsFpm else 0f }
            memory.vsFpm += (vs - memory.vsFpm) * (.15f / 4f)
            if (memory.centred && f != null) {
                val b = f.bounds()
                val ring = memory.ringNm
                val least = if (ring <= 10) 0 else if (ring <= 20) 20 else 35
                val q = memory.query
                if (q == null || q.serial != serial || q.least != least || b[0] < q.box[0] || b[1] < q.box[1] || b[2] > q.box[2] || b[3] > q.box[3]) {
                    val box = f.bounds(.5f)
                    memory.airfields = withContext(Dispatchers.Default) { airportsIn(box, least) }
                    memory.query = AirportQuery(box, least, serial)
                }
            }
            // The ground ahead, about once a second.
            val t = Session.link.now()
            if (t - profileAt > 1000) {
                profileAt = t
                val nav = Session.nav
                val toLeg = readyNav() && has(nav.leg, Leg.Active) && has(nav.leg, Leg.Valid) && nav.bearing.isFinite()
                val bearing = if (toLeg) nav.bearing else direction()
                val range = profileRange()
                memory.profile = if (havePlace() && bearing.isFinite()) {
                    val lat = placeLatitude(); val lon = placeLongitude()
                    val towers = memory.obstacles; val airRange = airRange(memory.ringNm)
                    withContext(Dispatchers.Default) {
                        Profile(ground(lat, lon, bearing, range, cover), range, bearing, toLeg,
                            slabsAlong(lat, lon, bearing, range, airRange), towersAlong(towers, lat, lon, bearing, range))
                    }
                } else null
            }
            delay(150)
        }
    }
    LaunchedEffect(Unit) {
        while (true) {
            MapTiles.paintWanted(memory.coverage, memory.coverageSerial)
            delay(30)
        }
    }
}

@Composable
fun MapPage() {
    beat()
    val wide = wideScreen()
    val ready = ready()
    val memory = MapMemory
    MapFeed()
    val profile = memory.profileShown ?: wide

    PageFrame("Map", if (ready && wide) linkWords() else "", actions = {
        if (ready) Chip("Profile", profile) { memory.profileShown = !profile }
    }) {
        beat()
        if (!ready) { Waiting(); return@PageFrame }
        if (wide) {
            // The map, the profile under it across one line, and the facts beside them across another.
            Row(Modifier.fillMaxSize()) {
                Column(Modifier.weight(1f).fillMaxHeight()) {
                    MapView(Modifier.weight(1f).fillMaxWidth(), legChip = false, profileShut = !profile) { memory.profileShown = true }
                    if (profile) ProfileView(Modifier.height(176.dp).fillMaxWidth())
                }
                Column(Modifier.width(248.dp).fillMaxHeight().lines(start = true)) { Facts() }
            }
        } else {
            Column(Modifier.fillMaxSize()) {
                MapView(Modifier.weight(1f).fillMaxWidth(), legChip = true, profileShut = !profile) { memory.profileShown = true }
                if (profile) ProfileView(Modifier.height(118.dp).fillMaxWidth())
            }
        }
    }
}

/** Beside the map on a tablet: what the panel says of the flight and of the leg. */
@Composable
private fun Facts() {
    beat()
    val f = Session.flight
    val nav = Session.nav
    Fact("Ring", distanceWords(MapMemory.ringNm))
    Fact("Track", if (has(f.valid, Valid.Track)) bearing(f.track) else DASH)
    Fact("Groundspeed", if (has(f.valid, Valid.Gs)) knots(f.gsKt) else DASH)
    Fact("Altitude", if (has(f.valid, Valid.Altitude)) feet(f.altFt) else DASH)
    if (readyNav() && has(nav.leg, Leg.Active)) {
        val steer = has(nav.leg, Leg.Valid)
        HeadingRow("Flying to", color = Ink.magenta.copy(alpha = .8f))
        Column(Modifier.fillMaxWidth().lines(bottom = true).padding(horizontal = 16.dp, vertical = 8.dp)) {
            Say(nav.toIdent.ifEmpty { "Point" }, 26, Ink.magenta, Numbers)
            if (nav.toName.isNotEmpty()) Say(nav.toName, 14, Ink.dim, Running)
        }
        Fact("Distance", if (steer) miles(nav.nm) else DASH, color = Ink.magenta)
        Fact("Bearing", if (steer) bearing(nav.bearing) else DASH, color = Ink.magenta)
        Fact("ETE", if (steer) duration(nav.eteMin) else DASH, color = Ink.magenta)
    }
}

/** The map's lettering: the pages' own typeface, drawn with a dark edge so it reads over any ground. */
private class Pens(private val density: Float) {
    private val face: Typeface = Typeface.createFromAsset(Session.context.assets, "fonts/BarlowSemiCondensed-SemiBold.ttf")
    private fun pen(sp: Float, colour: Color) = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = face; textSize = sp * density; color = colour.toArgb(); fontFeatureSettings = "tnum"
    }
    val label = pen(13f, Ink.ink)
    val quiet = pen(12f, Ink.dim)
    val flown = pen(14f, Ink.magenta)
    val chosen = pen(14f, Ink.ice)
    /** Airspace: the class letter or the ident, and the limits beside it. */
    val air = pen(14f, AirInk)
    val airLimit = pen(11.5f, AirInk)
    fun tint(pen: Paint, colour: Color) { pen.color = colour.toArgb() }
    private val halo = pen(13f, Ink.map).apply { style = Paint.Style.STROKE; strokeWidth = 3.5f * density; strokeJoin = Paint.Join.ROUND }
    fun size(pen: Paint, sp: Float) { pen.textSize = sp * density }
    fun write(scope: DrawScope, text: String, x: Float, y: Float, pen: Paint, align: Paint.Align = Paint.Align.LEFT) {
        val canvas = scope.drawContext.canvas.nativeCanvas
        halo.textSize = pen.textSize; halo.textAlign = align; pen.textAlign = align
        canvas.drawText(text, x, y, halo)
        canvas.drawText(text, x, y, pen)
    }
}

/** The hands on the map: they move it, zoom it, and pick what is on it. */
private class Hands(private val scope: CoroutineScope) : MapTouch {
    private val m = MapMemory
    private var moving: Job? = null
    private var gathered = Offset.Zero

    private fun move(shift: FloatArray, f: MapFrame) {
        m.centreLat = (m.centreLat + shift[0] / 60.0).coerceIn(-85.0, 85.0)
        m.centreLon = m.centreLon + shift[1] / (60.0 * f.cosLat)
    }

    /** The map stops following the aircraft and stays where it is now. */
    private fun leave(f: MapFrame) {
        m.follow = false
        m.centreLat = f.latitude; m.centreLon = f.longitude; m.frozenUp = f.up
    }

    override fun stop() { moving?.cancel(); moving = null; gathered = Offset.Zero }

    override fun drag(dx: Float, dy: Float, fingers: Int) {
        val f = currentFrame() ?: return
        var x = dx; var y = dy
        if (m.follow) {
            // Two fingers wander a little as they pinch: only a deliberate drag leaves the aircraft.
            if (fingers > 1) {
                gathered += Offset(dx, dy)
                if (gathered.getDistance() < 36 * m.density) return
                x = gathered.x; y = gathered.y; gathered = Offset.Zero
            }
            leave(f)
        }
        move(f.shiftForDrag(x, y), f)
    }

    override fun zoom(factor: Float, x: Float, y: Float) {
        val f = currentFrame() ?: return
        val old = m.dpPerNm
        val new = (old * factor).coerceIn(FARTHEST, CLOSEST)
        if (new == old) return
        m.dpPerNm = new
        // Following, the aircraft stays where it is and the map grows around it; else about the fingers.
        if (!m.follow) move(f.shiftForZoom(new / old, x, y), f)
    }

    override fun fling(vx: Float, vy: Float) {
        moving?.cancel()
        moving = scope.launch {
            var ux = vx; var uy = vy
            var last = withFrameNanos { it }
            while (hypot(ux, uy) > 40 * m.density) {
                val now = withFrameNanos { it }
                val dt = (now - last) / 1e9f; last = now
                drag(ux * dt, uy * dt, 1)
                val keep = exp(-3.2f * dt)
                ux *= keep; uy *= keep
            }
        }
    }

    /** Zooms by `factor` over a fifth of a second, about (x, y). */
    private fun glide(factor: Float, x: Float, y: Float) {
        moving?.cancel()
        moving = scope.launch {
            val start = withFrameNanos { it }
            var done = 1f
            while (true) {
                val t = ((withFrameNanos { it } - start) / (EASE_MS * 1e6f)).coerceAtMost(1f)
                val want = factor.pow(eased(t))
                zoom(want / done, x, y)
                done = want
                if (t >= 1f) break
            }
        }
    }

    /**
     * Back to the aircraft, as a double tap zooms: the map slides and turns to it over the same fifth
     * of a second, and follows it from there. A finger that lands meanwhile stops it where it is.
     */
    fun recentre() {
        moving?.cancel()
        if (m.follow) return
        val lat0 = m.centreLat; val lon0 = m.centreLon; val up0 = m.frozenUp
        moving = scope.launch {
            val start = withFrameNanos { it }
            while (true) {
                val t = ((withFrameNanos { it } - start) / (EASE_MS * 1e6f)).coerceAtMost(1f)
                val k = eased(t)
                // To where the aircraft is now, not where it was when the key was touched.
                var east = m.longitude - lon0
                if (east > 180) east -= 360.0 else if (east < -180) east += 360.0
                m.centreLat = lat0 + (m.latitude - lat0) * k
                m.centreLon = lon0 + east * k
                val heading = direction()
                if (heading.isFinite()) m.frozenUp = up0 + shortWay(heading - up0) * k
                if (t >= 1f) break
            }
            m.follow = true
        }
    }

    override fun doubleTap(x: Float, y: Float) = glide(2f, x, y)
    override fun twoFingerTap() = glide(.5f, m.width / 2, m.height / 2)

    override fun tap(x: Float, y: Float) {
        if (!Session.pageArmed()) return
        val reach = 26 * m.density
        val hit = m.hits.minByOrNull { hypot(it.x - x, it.y - y) }?.takeIf { hypot(it.x - x, it.y - y) <= reach }
        m.cardRight = x < m.width / 2
        // A place taken is felt, as a key is.
        if (hit != null) Session.buzz()
        val hadPlace = m.chosen != null
        val was = m.airChosen
        m.chosen = hit?.place?.invoke()
        m.airChosen = null
        // A touch picks a place before an airspace, as on the panel; and one that puts a place's card away does only that.
        if (hit != null || hadPlace) return
        val f = currentFrame() ?: return
        val set = m.airspace ?: return
        val lat = (f.latitudeAt(x, y) * 1e6).roundToInt(); val lon = (f.longitudeAt(x, y) * 1e6).roundToInt()
        val found = set.at(lat, lon).take(8)
        // The same airspace touched again puts its card away, as a touch on open map does.
        if (found.isEmpty() || (was != null && was.volumes.map { it.record } == found.map { it.record })) return
        Session.buzz()
        m.airChosen = AirPick(lat, lon, found, set.effective, set.expires)
    }

    override fun longPress(x: Float, y: Float) {
        if (!Session.pageArmed()) return
        val f = currentFrame() ?: return
        val lat = f.latitudeAt(x, y); val lon = f.longitudeAt(x, y)
        val cover = m.coverage
        val groundM = if (cover != null && cover.has(lat, lon)) Native.groundM(lat, lon) else Float.NaN
        Session.buzz()
        m.cardRight = x < m.width / 2
        m.airChosen = null
        m.chosen = MapPlace(0, "", "", lat, lon, if (groundM.isFinite()) (groundM * 3.28084f).roundToInt() else null)
    }
}

@Composable
private fun MapView(modifier: Modifier, legChip: Boolean, profileShut: Boolean = true, onProfile: (() -> Unit)? = null) {
    beat()
    val memory = MapMemory
    val nav = Session.nav
    val have = havePlace()
    if (have) {
        memory.latitude = placeLatitude(); memory.longitude = placeLongitude()
        if (!memory.centred) memory.centred = true
    }
    val density = LocalDensity.current.density
    val pens = remember(density) { Pens(density) }
    val scope = rememberCoroutineScope()
    val hands = remember(scope) { Hands(scope) }
    BackHandler(enabled = memory.chosen != null || memory.airChosen != null) { memory.chosen = null; memory.airChosen = null }
    // The turn between track up and north up, eased as the map's other moves are. It is run from here and not
    // from the key, so a turn cut short when the map was put away is finished when it is next shown.
    LaunchedEffect(memory.northUp) {
        val from = memory.north; val to = if (memory.northUp) 1f else 0f
        if (from == to) return@LaunchedEffect
        val start = withFrameNanos { it }
        while (true) {
            val t = ((withFrameNanos { it } - start) / (EASE_MS * 1e6f)).coerceAtMost(1f)
            memory.north = from + (to - from) * eased(t)
            if (t >= 1f) break
        }
    }

    Box(modifier.clipToBounds().background(Ink.map)) {
        if (memory.centred) Canvas(Modifier.fillMaxSize().mapGestures(hands)) {
            Session.tick.hashCode(); MapTiles.version.hashCode()  // Drawn again with each refresh of the messages, and each new tile.
            memory.width = size.width; memory.height = size.height; memory.density = density
            val f = frameNow(size.width, size.height, density)
            memory.frame = f
            drawMap(f, pens, density)
        }

        // How the panel words its position, top left.
        if (Session.haveNav && (nav.positionLine.isNotEmpty() || nav.positionDetail.isNotEmpty())) {
            Column(Modifier.align(Alignment.TopStart).padding(8.dp).clip(Corner).background(Ink.map.copy(alpha = .72f)).padding(horizontal = 10.dp, vertical = 5.dp)) {
                // Anything but a fix is a caution, the last position as much as dead reckoning: amber, as Settings has it.
                val colour = if (Session.flight.placeSource == PlaceSource.Fix) Ink.dim else Ink.amber
                if (nav.positionLine.isNotEmpty()) Say(nav.positionLine, 13, colour, Numbers)
                if (nav.positionDetail.isNotEmpty()) Say(nav.positionDetail, 12, Ink.dim, Numbers)
            }
        }
        // The leg being flown, top middle, in magenta.
        if (legChip && readyNav() && has(nav.leg, Leg.Active)) {
            val steer = has(nav.leg, Leg.Valid)
            // A narrow map, a tablet's beside the flight display, has no room for it beside the position: under it.
            val narrow = memory.width > 0f && memory.width / density < 600f
            Row(Modifier.align(if (narrow) Alignment.TopStart else Alignment.TopCenter).padding(start = if (narrow) 8.dp else 0.dp, top = if (narrow) 56.dp else 8.dp).clip(Corner).background(Ink.map.copy(alpha = .78f)).padding(horizontal = 12.dp, vertical = 5.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
                Say(nav.toIdent.ifEmpty { "Point" }, 17, Ink.magenta, Numbers)
                Say(if (steer) miles(nav.nm) else DASH, 16, Ink.magenta, Numbers)
                Say(if (steer) bearing(nav.bearing) else DASH, 16, Ink.magenta, Numbers)
                if (steer && nav.eteMin.isFinite()) Say("ETE " + duration(nav.eteMin), 16, Ink.magenta, Numbers)
            }
        }
        if (memory.centred) {
            val heading = direction()
            // The needle turns with the map, through the turn between track up and north up.
            MapCompass(upNow(), memory.northUp, Modifier.align(Alignment.TopEnd).padding(top = 8.dp, end = 8.dp)) {
                memory.northUp = !memory.northUp
                if (!memory.northUp) memory.frozenUp = heading.takeIf { it.isFinite() } ?: 0f
            }
            val cardRight = (memory.chosen != null || memory.airChosen != null) && memory.cardRight
            if (!memory.follow && have) MapRecentre(Modifier.align(if (cardRight) Alignment.BottomStart else Alignment.BottomEnd).padding(10.dp)) {
                hands.recentre()
            }
        }
        if (!have) {
            Column(Modifier.align(Alignment.Center).clip(Corner).background(Ink.map.copy(alpha = .85f)).padding(horizontal = 14.dp, vertical = 8.dp),
                horizontalAlignment = Alignment.CenterHorizontally) {
                Say("No position", 22, Ink.ink)
                if (memory.centred) Say("The map is where the aircraft was last", 14, Ink.dim, Running)
            }
        } else {
            val cover = memory.coverage
            val noTerrain = memory.coverageSerial >= 0 && (cover == null || !cover.has(memory.latitude, memory.longitude))
            // No airspace store in the app: said once, quietly, beside the same word about the terrain. The map is then
            // drawn without airspace, as the panel's is without a store on its card.
            val noAirspace = memory.airSerial == 0
            if (noTerrain || noAirspace) Column(Modifier.align(Alignment.BottomCenter).padding(bottom = 12.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                if (noTerrain) Say("No terrain in the app for this place", 14, Ink.dim, Running)
                if (noAirspace) Say("No airspace in the app", 14, Ink.dim, Running)
            }
        }
        // What the panel tells of the airspace ahead, while the profile is shut: its strip at the foot of the map, as on
        // the panel and on the flight display. The panel composes every cell and fades it; a touch opens the profile,
        // which shows where. Over the map's top while a card stands at its foot.
        if (profileShut && readyNav() && has(nav.airspace, Airspace.Visible) && (nav.airspaceTag.isNotEmpty() || nav.airspaceText.isNotEmpty())) {
            val underCard = memory.chosen != null || memory.airChosen != null
            AirStrip(nav, Modifier.align(if (underCard) Alignment.TopCenter else Alignment.BottomCenter)
                .padding(top = if (underCard) 52.dp else 0.dp, bottom = if (underCard) 0.dp else 44.dp).alpha(nav.airspaceFade / 255f)
                .then(if (onProfile != null) Modifier.tap(onTap = onProfile) else Modifier))
        }
        // The card comes and goes as a page does: in over 180 ms, out over 120. The place stays on it while it fades.
        val chosen = memory.chosen
        val carded = remember { mutableStateOf(chosen) }
        if (chosen != null) carded.value = chosen
        AnimatedVisibility(chosen != null, Modifier.align(if (memory.cardRight) Alignment.BottomEnd else Alignment.BottomStart).padding(8.dp),
            enter = fadeIn(tween(180)), exit = fadeOut(tween(120))) {
            carded.value?.let { place -> MapCard(place) { memory.chosen = null } }
        }
        // The airspace over a place touched clear of any place: its card, in the same corner and the same way.
        val air = memory.airChosen
        val airCarded = remember { mutableStateOf(air) }
        if (air != null) airCarded.value = air
        AnimatedVisibility(air != null, Modifier.align(if (memory.cardRight) Alignment.BottomEnd else Alignment.BottomStart).padding(8.dp),
            enter = fadeIn(tween(180)), exit = fadeOut(tween(120))) {
            airCarded.value?.let { pick -> AirspaceCard(pick, today()) { memory.airChosen = null } }
        }
    }
}

/**
 * The part of a line that is on the screen, with `margin` to spare: how far along it that part
 * starts and ends, from 0 to 1, into `out`. False when none of it is.
 */
private fun onScreen(ax: Float, ay: Float, bx: Float, by: Float, w: Float, h: Float, margin: Float, out: FloatArray): Boolean {
    var t0 = 0f; var t1 = 1f
    val dx = bx - ax; val dy = by - ay
    // Each edge of the screen in turn cuts the line shorter.
    fun cut(p: Float, q: Float): Boolean {
        if (p == 0f) return q >= 0
        val r = q / p
        if (p < 0) { if (r > t1) return false; if (r > t0) t0 = r } else { if (r < t0) return false; if (r < t1) t1 = r }
        return true
    }
    if (!cut(-dx, ax + margin) || !cut(dx, w + margin - ax) || !cut(-dy, ay + margin) || !cut(dy, h + margin - ay)) return false
    out[0] = t0; out[1] = t1
    return true
}

/**
 * The airspace on the map, under everything but the ground, as the panel's map draws it
 * (AirspaceMap.h): one colour of its own for all of it, and the kind in the line. Class B a heavy
 * line, Class C a plain one, Class D dashed, a restricted, prohibited or danger area ticked on its
 * inside, and the areas that only ask for care fine dashes. What is in play for this flight (its
 * floor within 1,500 ft above the aircraft or its target, its ceiling no more than 500 ft below) is
 * drawn firmly over a dark edge, with a soft band fading inward from its line, the chart's way of
 * showing which side is in; the rest is faint, drawn first so what is in play lies over it. What
 * the pilot touched is ice.
 *
 * A wide view stays calm three ways: the feed reads nothing that would be a speck at this zoom,
 * outlines are thinned to what the screen can show, and past a 50 NM ring the bands are left out.
 * Each airspace that may carry a label goes into `shown` with the places just inside its longer
 * sides; the labels are placed later, once the map's own have their room.
 */
private fun DrawScope.drawAirspace(f: MapFrame, density: Float, set: AirspaceSet, ringNm: Float, altFt: Float, target: Float, pick: AirPick?,
                                   shown: ArrayList<AirShown>) {
    val m = MapMemory
    val w = f.width; val h = f.height
    val lat0 = (f.latitude * 1e6).roundToInt(); val lon0 = (f.longitude * 1e6).roundToInt()
    // Miles to a millionth of a degree, east and north: single precision on differences from the map's place, as the panel's.
    val kx = (6e-5 * f.cosLat).toFloat(); val ky = 6e-5f
    val path = AirScratch.outline
    val least = 2.5f * density
    val banded = ringNm <= 50f
    val dashes = PathEffect.dashPathEffect(floatArrayOf(8f * density, 5f * density))
    val fine = PathEffect.dashPathEffect(floatArrayOf(3f * density, 4f * density))
    // A tick every 12 dp, leaning back and pointing in: the airspace is on the left of the way round its outline.
    val tick = Path().apply {
        moveTo(-.6f * density, 0f); lineTo(.6f * density, 0f); lineTo(-2.4f * density, -6f * density); lineTo(-3.6f * density, -6f * density); close()
    }
    val ticks = PathEffect.stampedPathEffect(tick, 12f * density, 0f, StampedPathEffectStyle.Rotate)
    val cut = FloatArray(2)
    val inPlayNow = HashSet<Int>()
    for (pass in 0..1) for (v in set.volumes) {
        val chosen = pick != null && pick.volumes.any { it.record == v.record }
        val inPlay = if (pass == 0) v.inPlay(altFt, target, v.record in m.airInPlay).also { if (it) inPlayNow.add(v.record) } else v.record in inPlayNow
        val strong = inPlay || chosen
        if (strong != (pass == 1)) continue
        // Off the screen altogether, by its box.
        val ce = ((v.west / 2 + v.east / 2) - lon0) * kx; val cn = ((v.south / 2 + v.north / 2) - lat0) * ky
        val cx = f.x(ce, cn); val cy = f.y(ce, cn)
        val halfX = (v.east - v.west) * kx * f.ppn / 2; val halfY = (v.north - v.south) * ky * f.ppn / 2
        val radius = hypot(halfX, halfY)
        if (cx < -radius || cx > w + radius || cy < -radius || cy > h + radius) continue
        // A label for what is in play or touched, and close in for anything that takes a clearance or is kept out of.
        val spots = if (strong || (v.matters && ringNm <= 5f)) FloatArray(9) else null
        path.rewind()
        path.fillType = PathFillType.EvenOdd
        var drawn = false
        for (ring in v.rings) {
            val n = ring.size / 2
            if (AirScratch.points.size < 2 * n) AirScratch.points = FloatArray(2 * n)
            val p = AirScratch.points
            for (i in 0 until n) {
                val e = (ring[2 * i + 1] - lon0) * kx; val north = (ring[2 * i] - lat0) * ky
                p[2 * i] = f.x(e, north); p[2 * i + 1] = f.y(e, north)
            }
            val kept = thinRing(p, n, least)
            if (kept < 3) continue
            path.moveTo(p[0], p[1])
            for (i in 1 until kept) path.lineTo(p[2 * i], p[2 * i + 1])
            path.close()
            drawn = true
            if (spots == null) continue
            // A long side well on the screen is somewhere its label could go, a little way in.
            for (i in 0 until kept) {
                val j = (i + 1) % kept
                val ax = p[2 * i]; val ay = p[2 * i + 1]; val dx = p[2 * j] - ax; val dy = p[2 * j + 1] - ay
                val length = hypot(dx, dy)
                if (length < 40 * density || !onScreen(ax, ay, ax + dx, ay + dy, w, h, 0f, cut)) continue
                val on = length * (cut[1] - cut[0])
                val mid = (cut[0] + cut[1]) / 2
                val sx = ax + dx * mid + dy / length * 24 * density; val sy = ay + dy * mid - dx / length * 24 * density
                if (on < 40 * density || sx < 70 * density || sx > w - 40 * density || sy < 60 * density || sy > h - 20 * density) continue
                var worst = 0
                for (k in 1 until 3) if (spots[3 * k + 2] < spots[3 * worst + 2]) worst = k
                if (on > spots[3 * worst + 2]) { spots[3 * worst] = sx; spots[3 * worst + 1] = sy; spots[3 * worst + 2] = on }
            }
        }
        if (!drawn) continue
        val colour = if (chosen) Ink.ice else AirInk
        val line = if (chosen && v.line == AirLine.Fine) AirLine.Dashed else v.line
        val alpha = if (chosen) 1f else if (v.matters) (if (inPlay) .9f else .34f) else (if (inPlay) .5f else .26f)
        val width = (when (line) { AirLine.Heavy -> 2.4f; AirLine.Fine -> 1f; else -> 1.3f }) * density
        if (banded && strong && (v.matters || chosen)) {
            // Four strokes along the line, each narrower than the last and all faint. The outline clips away their
            // outer halves, so the tint is strongest at the line and gone 12 dp inside it: wider for Class B.
            val wide = (if (v.kind == AirKind.ClassB) 1.35f else 1f) * density
            val tint = if (chosen) 1.5f else 1f
            clipPath(path) {
                drawPath(path, colour.copy(alpha = .030f * tint), style = Stroke(24f * wide, join = StrokeJoin.Round))
                drawPath(path, colour.copy(alpha = .038f * tint), style = Stroke(15f * wide, join = StrokeJoin.Round))
                drawPath(path, colour.copy(alpha = .046f * tint), style = Stroke(9f * wide, join = StrokeJoin.Round))
                drawPath(path, colour.copy(alpha = .056f * tint), style = Stroke(4.5f * wide, join = StrokeJoin.Round))
            }
        }
        val effect = when (line) { AirLine.Dashed -> dashes; AirLine.Fine -> fine; else -> null }
        if (chosen) drawPath(path, Ink.ice.copy(alpha = .16f), style = Stroke(width + 6f * density, join = StrokeJoin.Round))
        // The dark edge under a firm line keeps it crisp over bright ground.
        if (strong) drawPath(path, Ink.map.copy(alpha = .5f), style = Stroke(width + 2f * density, pathEffect = effect))
        drawPath(path, colour.copy(alpha = alpha), style = Stroke(width, pathEffect = effect))
        if (line == AirLine.Ticked) drawPath(path, colour.copy(alpha = alpha), style = Stroke(1f, pathEffect = ticks))
        if (spots != null) shown.add(AirShown(v, inPlay, chosen, spots))
    }
    m.airInPlay.clear()
    m.airInPlay.addAll(inPlayNow)
}

/** Everything drawn on the map, back to front. */
private fun DrawScope.drawMap(f: MapFrame, pens: Pens, density: Float) {
    val memory = MapMemory
    val flight = Session.flight
    val nav = Session.nav
    val glide = Session.glide
    val procedure = Session.procedure
    val have = havePlace()
    val heading = direction()
    val w = f.width; val h = f.height; val ppn = f.ppn
    val zoom = memory.dpPerNm
    fun at(latitude: Double, longitude: Double) = Offset(f.x(f.eastNm(longitude), f.northNm(latitude)), f.y(f.eastNm(longitude), f.northNm(latitude)))
    fun at7(latitude: Int, longitude: Int) = at(latitude * 1e-7, longitude * 1e-7)
    fun inside(p: Offset, margin: Float = 0f) = p.x > -margin && p.y > -margin && p.x < w + margin && p.y < h + margin
    val thin = 1.5f * density
    val hits = ArrayList<Hit>()

    // The ground: the tiles of the level that suits the zoom, those of the levels either side under them.
    val cover = memory.coverage
    if (cover != null) {
        val want = tileLevel(ppn, f.cosLat)
        MapTiles.wish = tileWish(cover, want, f.bounds(.15f), f.latitude, f.longitude)
        val canvas = drawContext.canvas.nativeCanvas
        canvas.save()
        canvas.rotate(-f.up, f.ox, f.oy)
        MapTiles.draw(canvas, f, want)
        canvas.restore()
    }

    val craft = at(memory.latitude, memory.longitude)
    // The ring: a round distance from the aircraft, as far as fits above it.
    val fit = (min(f.oy, w / 2) - 26 * density).coerceAtLeast(30 * density)
    val ring = roundDistance(ppn, fit)
    memory.ringNm = ring
    val ringPx = ring * ppn

    // The airspace, over the ground and under all else. Its labels come later, after the airports' names.
    val air = memory.airspace
    val airShown = ArrayList<AirShown>()
    if (air != null) {
        val altFt = if (ready() && has(flight.valid, Valid.Altitude) && flight.altFt.isFinite()) flight.altFt else Float.NaN
        drawAirspace(f, density, air, ring, altFt, targetFt(), memory.airChosen, airShown)
    }
    drawCircle(Ink.map.copy(alpha = .55f), ringPx, craft, style = Stroke(3f * density))
    drawCircle(Ink.ink.copy(alpha = .42f), ringPx, craft, style = Stroke(1.1f * density))
    // Its compass: a tick every 10°, longer every 30°, north marked.
    for (deg in 0 until 360 step 10) {
        val a = Math.toRadians((deg - f.up).toDouble())
        val long = deg % 30 == 0
        val inner = ringPx - (if (long) 7f else 3.5f) * density
        val sa = sin(a).toFloat(); val ca = cos(a).toFloat()
        drawLine(Ink.ink.copy(alpha = if (long) .5f else .3f), Offset(craft.x + inner * sa, craft.y - inner * ca),
            Offset(craft.x + ringPx * sa, craft.y - ringPx * ca), 1.1f * density)
        if (deg == 0) {
            val r = ringPx + 9 * density
            pens.size(pens.quiet, 11f)
            pens.write(this, "N", craft.x + r * sa, craft.y - r * ca + 4 * density, pens.quiet, Paint.Align.CENTER)
        }
    }
    // Where the aircraft is going over the ground: a hairline out to the ring.
    if (have && heading.isFinite()) {
        val t = Math.toRadians((heading - f.up).toDouble())
        drawLine(Ink.ink.copy(alpha = .30f), Offset(craft.x + 16 * density * sin(t).toFloat(), craft.y - 16 * density * cos(t).toFloat()),
            Offset(craft.x + ringPx * sin(t).toFloat(), craft.y - ringPx * cos(t).toFloat()), 1f * density)
    }

    val taken = ArrayList<FloatArray>()
    fun free(box: FloatArray) = box[0] >= 0 && box[2] <= w && taken.none { it[0] < box[2] && it[2] > box[0] && it[1] < box[3] && it[3] > box[1] }
    // The ring's figure, on the ring up and to the left, clear of the track line.
    val ringWords = distanceWords(ring)
    pens.size(pens.quiet, 12f)
    val ringWide = pens.quiet.measureText(ringWords)
    // Up and to the left, unless north's letter is there.
    val northAt = ((((-f.up + 180) % 360) + 360) % 360) - 180
    val la = Math.toRadians(if (abs(northAt + 38) < 22) 38.0 else -38.0)
    val lx = craft.x + ringPx * sin(la).toFloat(); val ly = craft.y - ringPx * cos(la).toFloat()
    taken.add(floatArrayOf(lx - ringWide / 2 - 4 * density, ly - 13 * density, lx + ringWide / 2 + 4 * density, ly + 5 * density))
    // What sits in the corners: the position's words, the compass and wind, the scale, Re-centre.
    taken.add(floatArrayOf(0f, 0f, 200 * density, 52 * density))
    taken.add(floatArrayOf(w - 70 * density, 0f, w, 118 * density))
    taken.add(floatArrayOf(0f, h - 42 * density, 130 * density, h))
    if (!memory.follow) taken.add(floatArrayOf(w - 150 * density, h - 66 * density, w, h))

    // Runways, close in, to scale.
    if (zoom >= 16) {
        val width = (2.5f + (zoom - 16) / 30).coerceAtMost(7f) * density
        for (r in memory.runways) {
            val a = at(r.lat1, r.lon1); val b = at(r.lat2, r.lon2)
            if (inside(a, 300f) || inside(b, 300f)) drawLine(Ink.runway, a, b, width, cap = StrokeCap.Butt)
        }
    }

    // Airports, the longer runways first; a name only where it sits on nothing else. The lettering grows as the map comes closer.
    // What the panel flies is drawn only from messages of this connection, and only while it answers.
    val flying = readyNav()
    val nav0 = flying && has(nav.leg, Leg.Active)
    val flownTo = if (nav0) nav.toIdent else ""
    val labelSp = (12.5f + 1.4f * (ln(zoom / 12f) / ln(2f))).coerceIn(11f, 16f)
    val names = zoom >= 50
    val seen = memory.airfields.map { it to at(it.latitude, it.longitude) }.filter { inside(it.second, 20f) }
    fun mark(a: Airfield) = (if (a.runwayHundredsFt >= 70) 5.5f else if (a.runwayHundredsFt >= 35) 4.5f else 3.5f) * density
    // Two fields so close that their marks would lie on each other (a seaplane base beside its airport) are one
    // mark and one name, the larger field's, until the map is close enough to part them. The smaller one can
    // still be touched.
    val stood = ArrayList<Pair<Offset, Float>>()
    val hidden = HashSet<Airfield>()
    for ((a, p) in seen) {
        val r = mark(a)
        hits.add(Hit(p.x, p.y) { MapPlace(1, a.ident, a.name, a.latitude, a.longitude, a.elevationFt, a.runwayHundredsFt) })
        if (a.ident != flownTo && stood.any { (q, rq) -> hypot(q.x - p.x, q.y - p.y) < rq + r + 2 * density }) { hidden.add(a); continue }
        stood.add(p to r)
        taken.add(floatArrayOf(p.x - r, p.y - r, p.x + r, p.y + r))
    }
    // The names of what is flown are written later, in magenta, wherever they fall: an airport's name keeps clear of them.
    if (flying) {
        pens.size(pens.flown, 14f)
        val count = nav.planCount.coerceIn(0, nav.plan.size)
        for (i in 0 until count) {
            val pt = nav.plan[i]
            if (pt.ident == flownTo) continue
            val p = at7(pt.latitude, pt.longitude)
            if (inside(p, 20f)) taken.add(floatArrayOf(p.x + 6 * density, p.y - 20 * density, p.x + 10 * density + pens.flown.measureText(pt.ident), p.y - 2 * density))
        }
        if (nav0) {
            val to = at7(nav.toLatitude, nav.toLongitude)
            pens.size(pens.flown, max(14f, labelSp + 1))
            if (inside(to, 20f)) taken.add(floatArrayOf(to.x + 9 * density, to.y - 8 * density - pens.flown.textSize, to.x + 13 * density + pens.flown.measureText(nav.toIdent), to.y - 4 * density))
        }
    }
    val named = HashSet<Airfield>()
    // Farther out, only the longer runways are named: a wide view shows the fields a pilot would use.
    val shortest = if (zoom >= 9) 0 else if (zoom >= 5) 35 else if (zoom >= 2.5f) 50 else 70
    if (have) taken.add(floatArrayOf(craft.x - 14 * density, craft.y - 14 * density, craft.x + 14 * density, craft.y + 16 * density))
    for ((a, p) in seen) {
        if (a.ident == flownTo || a in hidden || a.runwayHundredsFt < shortest) continue
        val big = a.runwayHundredsFt >= 70
        pens.size(pens.label, if (big) labelSp + 1 else labelSp)
        pens.size(pens.quiet, labelSp - 2)
        val wide = pens.label.measureText(a.ident)
        val nameWide = if (names && a.name.isNotEmpty()) pens.quiet.measureText(a.name) else 0f
        val tall = pens.label.textSize
        val off = (if (zoom >= 40) 10f else 8f) * density
        // To the right of its mark, else to the left.
        for (side in 0..1) {
            val x = if (side == 0) p.x + off else p.x - off - max(wide, nameWide)
            val box = floatArrayOf(x - 1 * density, p.y - tall * .7f, x + max(wide, nameWide) + 1 * density, p.y + tall * .5f + (if (nameWide > 0) tall else 0f))
            if (!free(box)) continue
            taken.add(box)
            named.add(a)
            pens.write(this, a.ident, x, p.y + tall * .35f, pens.label)
            if (nameWide > 0) pens.write(this, a.name, x, p.y + tall * 1.3f, pens.quiet)
            break
        }
    }

    // Airspace labels, as the panel's: the class letter or the ident, and the ceiling over the floor in hundreds of feet as a
    // chart prints them (C 25 / SFC). They take what room the airports' names and the corners leave, and reserve it. What the
    // pilot touched first, then what is in play (out to a 20 NM ring; the areas that only ask for care out to 5), then
    // close in the rest of what takes a clearance or is kept out of. A label stays where it was put, on the ground, while it
    // fits there; else the point well inside the airspace, just above or below that, or just inside one of its longer sides.
    for (rank in 0..2) for (s in airShown) {
        val v = s.volume
        if ((if (s.chosen) 0 else if (s.inPlay) 1 else 2) != rank) continue
        val wanted = rank == 0 || (rank == 1 && (if (v.matters) ring <= 20f else ring <= 5f)) || (v.matters && ring <= 5f)
        val across = min((v.east - v.west) * 6e-5 * f.cosLat, (v.north - v.south) * 6e-5).toFloat() * ppn
        if (!wanted || across < 52 * density) { memory.airLabels.remove(v.record); continue }
        val big = v.controlled
        pens.size(pens.air, if (big) 16f else 12.5f)
        pens.size(pens.airLimit, 11.5f)
        val tag = v.tag; val ceiling = v.limitHundreds(true); val floorWords = v.limitHundreds(false)
        val tagWide = pens.air.measureText(tag); val limitWide = max(pens.airLimit.measureText(ceiling), pens.airLimit.measureText(floorWords))
        val gap = 5 * density
        val bw = tagWide + gap + limitWide + 4 * density; val bh = 2 * (pens.airLimit.textSize + 4 * density)
        var px = Float.NaN; var py = 0f
        // Tried in order; the first that is inside the airspace, on the map and on nothing else has it.
        fun tryAt(x: Float, y: Float, inside: Boolean): Boolean {
            if (px.isFinite()) return true
            val box = floatArrayOf(x - bw / 2, y - bh / 2, x + bw / 2, y + bh / 2)
            if (box[1] < 0 || box[3] > h || !free(box)) return false
            val lat = (f.latitudeAt(x, y) * 1e6).roundToInt(); val lon = (f.longitudeAt(x, y) * 1e6).roundToInt()
            if (!inside && !v.contains(lat, lon)) return false
            taken.add(box)
            memory.airLabels[v.record] = intArrayOf(lat, lon)
            px = x; py = y
            return true
        }
        memory.airLabels[v.record]?.let { held -> val p = at(held[0] * 1e-6, held[1] * 1e-6); tryAt(p.x, p.y, true) }
        val well = at(v.labelLatitude * 1e-6, v.labelLongitude * 1e-6)
        // An aerodrome often sits at the point well inside it: then just above or below.
        tryAt(well.x, well.y, true) || tryAt(well.x, well.y - 30 * density, false) || tryAt(well.x, well.y + 30 * density, false)
        for (k in 0 until 3) if (s.spots[3 * k + 2] > 0) tryAt(s.spots[3 * k], s.spots[3 * k + 1], false)
        if (!px.isFinite()) { memory.airLabels.remove(v.record); continue }
        val colour = (if (s.chosen) Ink.ice else AirInk).copy(alpha = if (s.chosen || s.inPlay) 1f else .62f)
        pens.tint(pens.air, colour); pens.tint(pens.airLimit, colour)
        val left = px - bw / 2; val lx = left + tagWide + gap; val mid = lx + limitWide / 2
        pens.write(this, tag, left, py + pens.air.textSize * .36f, pens.air)
        pens.write(this, ceiling, mid, py - 3.5f * density, pens.airLimit, Paint.Align.CENTER)
        drawLine(Ink.map.copy(alpha = .7f), Offset(lx - 1 * density, py), Offset(lx + limitWide + 1 * density, py), 3f * density)
        drawLine(colour.copy(alpha = colour.alpha * .75f), Offset(lx, py), Offset(lx + limitWide, py), 1f * density)
        pens.write(this, floorWords, mid, py + 3.5f * density + pens.airLimit.textSize * .72f, pens.airLimit, Paint.Align.CENTER)
    }

    // The marks: a field with its name bright, the others small and faint, so a wide view stays calm. Close in, the runways show them.
    if (zoom < 40) for ((a, p) in seen) {
        if (a in hidden) continue
        val lit = a in named || a.ident == flownTo
        val r = if (lit) mark(a) else mark(a) * .7f
        drawCircle(Ink.map.copy(alpha = if (lit) 1f else .6f), r + 1.2f * density, p)
        drawCircle(Ink.ink.copy(alpha = if (lit) .92f else .42f), r, p, style = Stroke(thin))
    }

    // How far the glide reaches, as the panel worked it out: green. Only a reach the panel holds now:
    // one from before the link was lost is not where the aircraft glides to today.
    if (ready() && Session.haveGlide && has(glide.flags, GlideFlag.Area)) {
        val ce = f.eastNm(glide.centreLongitude * 1e-7); val cn = f.northNm(glide.centreLatitude * 1e-7)
        val edge = Path()
        for (i in 0 until 96) {
            val b = Math.toRadians(i * 3.75); val d = glide.reachNm[i] / 100f
            val e = ce + d * sin(b).toFloat(); val n = cn + d * cos(b).toFloat()
            if (i == 0) edge.moveTo(f.x(e, n), f.y(e, n)) else edge.lineTo(f.x(e, n), f.y(e, n))
        }
        edge.close()
        drawPath(edge, Ink.green.copy(alpha = .06f))
        drawPath(edge, Ink.map.copy(alpha = .6f), style = Stroke(4f * density))
        drawPath(edge, Ink.green, style = Stroke(2f * density))
    }

    // What is being flown: the plan, the leg, the approach. Magenta, and nothing else is; a soft glow under it.
    val glow = Ink.magenta.copy(alpha = .16f)
    if (flying) {
        val count = nav.planCount.coerceIn(0, nav.plan.size)
        for (i in 1 until count) {
            val a = at7(nav.plan[i - 1].latitude, nav.plan[i - 1].longitude); val b = at7(nav.plan[i].latitude, nav.plan[i].longitude)
            drawLine(glow, a, b, 6f * density, cap = StrokeCap.Round)
            drawLine(Ink.magenta.copy(alpha = .6f), a, b, 2f * density)
        }
        pens.size(pens.flown, 14f)
        for (i in 0 until count) {
            val pt = nav.plan[i]
            val p = at7(pt.latitude, pt.longitude)
            if (!inside(p, 20f)) continue
            hits.add(Hit(p.x, p.y) { MapPlace.named(pt.ident, pt.latitude * 1e-7, pt.longitude * 1e-7) })
            if (pt.ident == flownTo) continue
            drawCircle(Ink.map, 5f * density, p)
            drawCircle(Ink.magenta.copy(alpha = .8f), 3.5f * density, p)
            pens.write(this, pt.ident, p.x + 8 * density, p.y - 6 * density, pens.flown)
        }
        if (has(nav.approach, Approach.Flown) && Session.haveProcedure) {
            val steps = procedure.count.coerceIn(0, procedure.steps.size)
            val dashes = PathEffect.dashPathEffect(floatArrayOf(7f * density, 6f * density))
            for (i in 1 until steps) {
                val a = procedure.steps[i - 1]; val b = procedure.steps[i]
                val missed = has(b.flags, ProcedureFlag.Missed)
                val pa = at7(a.latitude, a.longitude); val pb = at7(b.latitude, b.longitude)
                if (!missed) drawLine(glow, pa, pb, 9f * density, cap = StrokeCap.Round)
                drawLine(if (missed) Ink.magenta.copy(alpha = .7f) else Ink.magenta, pa, pb, (if (missed) 2f else 3f) * density, pathEffect = if (missed) dashes else null)
            }
            var last = ""
            for (i in 0 until steps) {
                val s = procedure.steps[i]
                val p = at7(s.latitude, s.longitude)
                if (!inside(p, 20f)) continue
                if (s.name.isNotEmpty()) hits.add(Hit(p.x, p.y) { MapPlace.named(s.name, s.latitude * 1e-7, s.longitude * 1e-7) })
                drawCircle(Ink.map, 5f * density, p)
                drawCircle(Ink.magenta, 3.5f * density, p)
                if (s.name.isNotEmpty() && s.name != last && s.name != flownTo && zoom >= 3) {
                    val box = floatArrayOf(p.x + 7 * density, p.y + 2 * density, p.x + 8 * density + pens.flown.measureText(s.name), p.y + 18 * density)
                    if (free(box)) { taken.add(box); pens.write(this, s.name, p.x + 8 * density, p.y + 14 * density, pens.flown) }
                }
                last = s.name
            }
        }
        if (has(nav.leg, Leg.Active)) {
            val to = at7(nav.toLatitude, nav.toLongitude)
            if (!has(nav.leg, Leg.OriginPending)) {
                val from = at7(nav.fromLatitude, nav.fromLongitude)
                drawLine(glow, from, to, 10f * density, cap = StrokeCap.Round)
                drawLine(Ink.magenta, from, to, 3f * density)
            }
            if (inside(to, 20f)) {
                val toLat = nav.toLatitude * 1e-7; val toLon = nav.toLongitude * 1e-7; val ident = nav.toIdent
                hits.add(Hit(to.x, to.y) { MapPlace.named(ident, toLat, toLon) })
                drawCircle(glow, 11f * density, to)
                drawCircle(Ink.map, 7f * density, to)
                drawCircle(Ink.magenta, 5.5f * density, to)
                pens.size(pens.flown, max(14f, labelSp + 1))
                pens.write(this, nav.toIdent, to.x + 11 * density, to.y - 8 * density, pens.flown)
            }
        }
    }

    // The next minute, as the panel's terrain look-ahead flies it: along the track, turning at the present rate. Ticks at 30 s and 60 s.
    if (have && has(flight.valid, Valid.Track) && has(flight.valid, Valid.Gs) && flight.gsKt.isFinite() && flight.gsKt > 20) {
        val pts = minuteAhead(flight.track, flight.gsKt, if (has(flight.valid, Valid.Turn)) flight.turnRate else 0f)
        val ae = f.eastNm(memory.longitude); val an = f.northNm(memory.latitude)
        val path = Path()
        for (i in 0..60) {
            val x = f.x(ae + pts[2 * i], an + pts[2 * i + 1]); val y = f.y(ae + pts[2 * i], an + pts[2 * i + 1])
            if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        drawPath(path, Ink.map.copy(alpha = .7f), style = Stroke(4.5f * density, cap = StrokeCap.Round))
        drawPath(path, Ink.ink, style = Stroke(2f * density, cap = StrokeCap.Round))
        for (i in intArrayOf(30, 60)) {
            val x = f.x(ae + pts[2 * i], an + pts[2 * i + 1]); val y = f.y(ae + pts[2 * i], an + pts[2 * i + 1])
            val px = f.x(ae + pts[2 * i - 2], an + pts[2 * i - 1]); val py = f.y(ae + pts[2 * i - 2], an + pts[2 * i - 1])
            val dir = atan2(y - py, x - px)
            val nx = -sin(dir) * 5 * density; val ny = cos(dir) * 5 * density
            drawLine(Ink.ink, Offset(x - nx, y - ny), Offset(x + nx, y + ny), 2f * density)
        }
    }

    // The place the pilot touched: ice, as all the pilot chooses.
    memory.chosen?.let { c ->
        val p = at(c.latitude, c.longitude)
        drawCircle(Ink.ice.copy(alpha = .18f), 14f * density, p)
        drawCircle(Ink.ice, 12f * density, p, style = Stroke(2f * density))
        if (c.kind == 0) {
            drawLine(Ink.ice, Offset(p.x - 6 * density, p.y), Offset(p.x + 6 * density, p.y), 1.5f * density)
            drawLine(Ink.ice, Offset(p.x, p.y - 6 * density), Offset(p.x, p.y + 6 * density), 1.5f * density)
        }
    }

    // Where the airspace on the card was touched: a small ice mark, the outlines themselves being ice.
    memory.airChosen?.let { c ->
        val p = at(c.latitude * 1e-6, c.longitude * 1e-6)
        drawCircle(Ink.map, 5f * density, p)
        drawCircle(Ink.ice, 3f * density, p, style = Stroke(1.5f * density))
    }

    // The aircraft, where the panel says it is, pointing along its track. Not drawn without a position.
    if (have) {
        if (flight.placeSource == PlaceSource.DeadReckoning && flight.placeUncertaintyNm.isFinite() && flight.placeUncertaintyNm > 0) {
            drawCircle(Ink.amber, ppn * flight.placeUncertaintyNm, craft, style = Stroke(thin, pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f * density, 6f * density))))
        }
        if (heading.isFinite()) rotate(heading - f.up, craft) {
            val s = 13f * density
            val ox = craft.x; val oy = craft.y
            // A light single seen from above, not an airliner: a slim body, long straight wings set well forward,
            // and a small tailplane. One side is drawn nose to tail, the other is its mirror.
            val side = floatArrayOf(.13f, -.76f, .13f, -.30f, 1.08f, -.20f, 1.08f, .04f, .13f, .16f, .08f, .86f, .40f, .90f, .40f, 1.08f)
            val plane = Path().apply {
                moveTo(ox, oy - s)
                for (i in side.indices step 2) lineTo(ox + side[i] * s, oy + side[i + 1] * s)
                lineTo(ox, oy + 1.04f * s)
                for (i in side.size - 2 downTo 0 step 2) lineTo(ox - side[i] * s, oy + side[i + 1] * s)
                close()
            }
            drawPath(plane, Ink.map, style = Stroke(3.5f * density))
            drawPath(plane, Ink.ink)
        } else {
            drawCircle(Ink.map, 8f * density, craft)
            drawCircle(Ink.ink, 6f * density, craft, style = Stroke(2.5f * density))
        }
    }

    // The wind, as the panel learned it, under the compass: an arrow the way it blows, and its strength.
    if (have && has(flight.valid, Valid.Wind)) {
        val kt = hypot(flight.windNorthKt, flight.windEastKt)
        if (kt.isFinite() && kt >= 2) {
            val c = Offset(w - 32 * density, 96 * density)
            val to = Math.toDegrees(atan2(flight.windEastKt.toDouble(), flight.windNorthKt.toDouble())).toFloat()
            rotate(to - f.up, c) {
                val r = 10f * density
                drawLine(Ink.map, Offset(c.x, c.y + r), Offset(c.x, c.y - r), 4.5f * density)
                drawLine(Ink.ink, Offset(c.x, c.y + r), Offset(c.x, c.y - r + 2 * density), 1.8f * density)
                val head = Path().apply { moveTo(c.x, c.y - r - 1 * density); lineTo(c.x + 4.5f * density, c.y - r + 6 * density); lineTo(c.x - 4.5f * density, c.y - r + 6 * density); close() }
                drawPath(head, Ink.ink)
            }
            pens.size(pens.label, 12f)
            pens.write(this, "${kt.roundToInt()} kt", c.x, c.y + 24 * density, pens.label, Paint.Align.CENTER)
        }
    }

    // The scale, bottom left: a round distance about as long as a thumb is wide.
    val bar = roundDistance(ppn, 110 * density)
    val x0 = 14 * density; val y0 = h - 14 * density
    val x1 = x0 + bar * ppn
    drawLine(Ink.map, Offset(x0, y0), Offset(x1, y0), 5f * density)
    drawLine(Ink.ink, Offset(x0, y0), Offset(x1, y0), 2f * density)
    drawLine(Ink.ink, Offset(x0, y0 - 5 * density), Offset(x0, y0 + 1 * density), 2f * density)
    drawLine(Ink.ink, Offset(x1, y0 - 5 * density), Offset(x1, y0 + 1 * density), 2f * density)
    pens.size(pens.label, 13f)
    pens.write(this, distanceWords(bar), x0, y0 - 9 * density, pens.label)

    // The ring's figure, over all else.
    pens.size(pens.quiet, 12f)
    pens.write(this, ringWords, lx, ly, pens.quiet, Paint.Align.CENTER)

    memory.hits = hits
}

/**
 * The ground along the track, or along the way to the waypoint when a leg is flown, out to the map's
 * ring, and what stands over it, as the panel's profile has it (MapScreen.h, drawProfile): each
 * airspace the line passes as a slab from its floor to its ceiling, the obstacles beside the line,
 * the altitude the director is asked for, the path to it, and the ground that path clears least.
 * The ground, the obstacles and the airspace are the app's copies of the panel's data, so the
 * clearance is worked out here by the panel's rule and not sent by it; the airspace heads-up is the
 * panel's own sentence.
 */
@Composable
private fun ProfileView(modifier: Modifier) {
    beat()
    val flight = Session.flight
    val nav = Session.nav
    val profile = MapMemory.profile
    val density = LocalDensity.current.density
    val pens = remember(density) { Pens(density) }
    val alt = if (has(flight.valid, Valid.Altitude)) flight.altFt else Float.NaN
    val tick = Session.tick
    Box(modifier.clipToBounds().background(Ink.glass).lines(top = true)) {
        if (!havePlace() || profile == null || !alt.isFinite()) {
            Waiting(if (!havePlace()) "The profile needs a position" else if (!alt.isFinite()) "The profile needs an altitude" else "The profile needs a track")
            return@Box
        }
        val toLeg = profile.toLeg && readyNav() && has(nav.leg, Leg.Active)
        Row(Modifier.align(Alignment.TopStart).padding(start = 12.dp, top = 6.dp), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            // Without a track the profile looks along the heading, and says so.
            Heading(if (toLeg) "Ground to" else if (has(Session.flight.valid, Valid.Track)) "Ground along track" else "Ground ahead, on heading")
            if (toLeg) Say(nav.toIdent, 13, Ink.magenta, Numbers) else Say(bearing(profile.bearing), 13, Ink.ink, Numbers)
        }
        Canvas(Modifier.fillMaxSize()) {
            tick.hashCode()
            val w = size.width; val h = size.height
            // The left margin holds an altitude with its unit, "12,500 ft".
            val x0 = 72 * density; val x1 = w - 14 * density; val y0 = 30 * density; val y1 = h - 22 * density
            val ground = profile.groundFt
            val range = profile.rangeNm
            val towers = profile.towers
            // On the ground no path is asked of the ground ahead: every hill is above a level line along the runway.
            val flying = has(flight.state, State.Flying)
            val vs = MapMemory.vsFpm
            val gliding = Session.haveGlide && has(Session.glide.flags, GlideFlag.Active)
            // The altitude asked of the director: not in a glide, whose altitude is the field's.
            val target = if (gliding) Float.NaN else targetFt()
            fun path(nm: Float) = pathFt(nm, flight, alt, vs)
            val pathed = path(0f).isFinite()

            // The scale: from under the lowest ground and the aircraft to over the highest of the ground, the obstacles,
            // the aircraft, its target and where its path ends, with room for an airspace's floor just overhead.
            var top = alt; var low = alt
            for (g in ground) if (g.isFinite()) { top = max(top, g); low = min(low, g) }
            for (i in 0 until towers.size / 3) top = max(top, towers[3 * i + 1])
            if (target.isFinite()) { top = max(top, target); low = min(low, target) }
            if (pathed) top = max(top, path(range))
            val over = if (target.isFinite()) max(alt, target) else alt
            var shelf = Float.NaN
            for (s in profile.slabs) {
                if (!s.volume.matters) continue
                val floorFt = s.volume.floorAt(profile.groundAt(s.stretch[0]))
                if (floorFt > over && floorFt <= over + 2500 && (shelf.isNaN() || floorFt < shelf)) shelf = floorFt
            }
            if (shelf.isFinite()) top = max(top, shelf + 300)
            val lo = floor(min(low, alt - 500) / 500f).coerceAtLeast(-1f) * 500f
            val hi = max(ceil((top + 300) / 500f) * 500f, lo + 2000f)
            fun x(nm: Float) = x0 + nm / range * (x1 - x0)
            fun y(ft: Float) = y1 - (ft - lo) / (hi - lo) * (y1 - y0)
            val ya = y(alt)
            // Altitudes, as many as sit well apart; the miles in halves.
            var step = 10000
            for (each in intArrayOf(500, 1000, 2000, 5000)) if (each / (hi - lo) * (y1 - y0) >= 26 * density) { step = each; break }
            var a = ceil(lo / step).toInt() * step
            while (a <= hi) {
                val yy = y(a.toFloat())
                drawLine(Ink.line, Offset(x0, yy), Offset(x1, yy), 1f * density)
                if (abs(yy - ya) > 16 * density) pens.write(this, feet(a.toFloat()), x0 - 8 * density, yy + 4 * density, pens.quiet, Paint.Align.RIGHT)
                a += step
            }
            for (q in 0..2) {
                val nm = range * q / 2f
                val words = (if (nm == nm.roundToInt().toFloat()) nm.roundToInt().toString() else nm.toString()) + if (q == 2) " NM" else ""
                pens.write(this, words, x(nm), h - 6 * density, pens.quiet, if (q == 0) Paint.Align.LEFT else if (q == 2) Paint.Align.RIGHT else Paint.Align.CENTER)
            }

            // Airspace: each one the line passes, a slab from its floor to its ceiling across the miles it is overhead, drawn
            // before the ground so one that starts at the surface stands on it. A faint wash of the airspace's colour, a
            // crisp line at each limit (dashed for Class D and for the areas that only ask for care, as on the map) with a
            // soft band inside it, and a side where it begins or ends ahead. Under, through or over is seen at a glance.
            val picked = MapMemory.airChosen
            val dashes = PathEffect.dashPathEffect(floatArrayOf(6f * density, 4f * density))
            val yTop = y0 - 6 * density; val yFoot = y1 + 4 * density
            clipRect(x0, y0 - 2 * density, x1, y1 + 1 * density) {
                for (s in profile.slabs) {
                    val v = s.volume
                    val chosen = picked != null && picked.volumes.any { it.record == v.record }
                    val inPlay = v.inPlay(alt, target)
                    val colour = if (chosen) Ink.ice else AirInk
                    val edge = if (chosen) .95f else if (!v.matters) .32f else if (inPlay) .72f else .4f
                    val wash = if (chosen) .16f else if (!v.matters) .03f else if (inPlay) .10f else .05f
                    val effect = if (v.kind == AirKind.ClassD || !v.matters) dashes else null
                    val band = 9 * density
                    for (k in 0 until s.stretch.size / 2) {
                        val from = s.stretch[2 * k]; val to = min(s.stretch[2 * k + 1], range)
                        if (from >= range) break
                        val xa = x(from); val xb = x(to)
                        if (xb - xa < 2 * density) continue
                        if (!v.followsGround) {
                            val yFloor = min(y(v.floorAt(0f)), yFoot); val yCeiling = max(y(v.ceilingAt(0f)), yTop)
                            if (yFloor <= yCeiling || yCeiling > y1 || yFloor < y0) continue
                            drawRect(colour.copy(alpha = wash), Offset(xa, yCeiling), Size(xb - xa, yFloor - yCeiling))
                            if (v.matters || chosen) {
                                val deep = min(band, (yFloor - yCeiling) / 2)
                                drawRect(Brush.verticalGradient(listOf(colour.copy(alpha = wash * 1.4f), colour.copy(alpha = 0f)), yCeiling, yCeiling + deep),
                                    Offset(xa, yCeiling), Size(xb - xa, deep))
                                drawRect(Brush.verticalGradient(listOf(colour.copy(alpha = 0f), colour.copy(alpha = wash * 1.4f)), yFloor - deep, yFloor),
                                    Offset(xa, yFloor - deep), Size(xb - xa, deep))
                            }
                            drawLine(colour.copy(alpha = edge), Offset(xa, yFloor), Offset(xb, yFloor), 1.2f * density, pathEffect = effect)
                            drawLine(colour.copy(alpha = edge), Offset(xa, yCeiling), Offset(xb, yCeiling), 1.2f * density, pathEffect = effect)
                            if (from > 0) drawLine(colour.copy(alpha = edge * .66f), Offset(xa, yCeiling), Offset(xa, yFloor), 1f * density)
                            if (s.stretch[2 * k + 1] < range) drawLine(colour.copy(alpha = edge * .66f), Offset(xb, yCeiling), Offset(xb, yFloor), 1f * density)
                        } else {
                            // Limits given above the ground follow it, a few pixels at a time.
                            val steps = max(2, ((xb - xa) / (3 * density)).toInt())
                            val fill = Path(); val upper = Path(); val lower = Path()
                            val foot = FloatArray(steps + 1)
                            for (i in 0..steps) {
                                val nm = from + (to - from) * i / steps
                                val g = profile.groundAt(nm)
                                val yc = max(y(v.ceilingAt(g)), yTop); val yf = max(min(y(v.floorAt(g)), yFoot), yc)
                                foot[i] = yf
                                if (i == 0) { fill.moveTo(x(nm), yc); upper.moveTo(x(nm), yc); lower.moveTo(x(nm), yf) }
                                else { fill.lineTo(x(nm), yc); upper.lineTo(x(nm), yc); lower.lineTo(x(nm), yf) }
                            }
                            for (i in steps downTo 0) fill.lineTo(x(from + (to - from) * i / steps), foot[i])
                            fill.close()
                            drawPath(fill, colour.copy(alpha = wash))
                            drawPath(upper, colour.copy(alpha = edge), style = Stroke(1.2f * density, pathEffect = effect))
                            drawPath(lower, colour.copy(alpha = edge), style = Stroke(1.2f * density, pathEffect = effect))
                        }
                    }
                }
            }

            // The ground, where the app has terrain; amber where level flight would not clear it by 100 ft, as on the panel's
            // profile. Not while the aircraft is on the ground, as the panel has it: parked, all the ground ahead would be amber.
            val caution = if (flying) y(alt - 100) else -1e6f
            val n = ground.size
            var i = 0
            while (i < n) {
                if (!ground[i].isFinite()) { i++; continue }
                var j = i
                while (j + 1 < n && ground[j + 1].isFinite()) j++
                val fill = Path(); val edge = Path()
                fill.moveTo(x(range * i / (n - 1f)), y1)
                for (k in i..j) {
                    val px = x(range * k / (n - 1f)); val py = min(y(ground[k]), y1)
                    fill.lineTo(px, py)
                    if (k == i) edge.moveTo(px, py) else edge.lineTo(px, py)
                }
                fill.lineTo(x(range * j / (n - 1f)), y1)
                fill.close()
                drawPath(fill, Ink.ground)
                drawPath(edge, Ink.groundEdge.copy(alpha = .85f), style = Stroke(1.5f * density))
                if (caution > y0 - 50 * density) clipRect(top = 0f, bottom = caution.coerceAtMost(h)) {
                    drawPath(fill, Ink.amber.copy(alpha = .55f))
                    drawPath(edge, Ink.amber, style = Stroke(1.5f * density))
                }
                i = j + 1
            }
            if (ground.none { it.isFinite() }) pens.write(this, "No terrain in the app for this place", (x0 + x1) / 2, y1 - 10 * density, pens.quiet, Paint.Align.CENTER)

            // The obstacles beside the line, in the panel's colours: red within 100 ft under the aircraft or above it,
            // amber within 1,000 ft under it, grey below that. A mast from the ground to its top, with a cap.
            for (t in 0 until towers.size / 3) {
                val topFt = towers[3 * t + 1]
                val near = topFt >= alt - 1000; val warn = topFt >= alt - 100
                val colour = if (warn) Ink.red else if (near) Ink.amber else Ink.dim.copy(alpha = .6f)
                val px = x(towers[3 * t]); val yt = y(topFt)
                drawLine(colour, Offset(px, min(y(topFt - towers[3 * t + 2]), y1)), Offset(px, yt), 1.6f * density)
                drawLine(colour, Offset(px - 4 * density, yt + 5 * density), Offset(px, yt), 1.2f * density)
                drawLine(colour, Offset(px, yt), Offset(px + 4 * density, yt + 5 * density), 1.2f * density)
            }

            // The airspace's names, over the ground: on its floor where that shows, else under its ceiling, else at the top
            // of the plot; with its limits when there is room, then the name alone, then its letter; clear of the path, the
            // aircraft and the names before it, and not at all when there is no such place. The areas that only ask for
            // care are named only when touched.
            val placed = ArrayList<FloatArray>()
            pens.size(pens.air, 12f)
            for (s in profile.slabs) {
                val v = s.volume
                val chosen = picked != null && picked.volumes.any { it.record == v.record }
                if (!v.matters && !chosen) continue
                val inPlay = v.inPlay(alt, target)
                for (k in 0 until s.stretch.size / 2) {
                    val from = s.stretch[2 * k]; val to = min(s.stretch[2 * k + 1], range)
                    if (from >= range) break
                    val xa = x(from); val xb = x(to)
                    if (xb - xa < 2 * density) continue
                    val g = if (v.followsGround) profile.groundAt((from + to) / 2) else 0f
                    val yFloor = min(y(v.floorAt(g)), yFoot); val yCeiling = max(y(v.ceilingAt(g)), yTop)
                    if (yFloor <= yCeiling + 14 * density || yCeiling > y1 - 12 * density || yFloor < y0 + 12 * density) continue
                    val left = xa + 6 * density; val room = xb - xa - 12 * density
                    val name = v.spoken.ifEmpty { v.title }
                    val rows = floatArrayOf(if (yFloor <= y1 - 2 * density) yFloor - 5 * density else Float.NaN,
                        if (yCeiling >= y0) yCeiling + 14 * density else Float.NaN, y0 + 12 * density)
                    var done = false
                    for (words in arrayOf(name + "  " + v.limits, name, v.tag)) {
                        if (done) break
                        val wide = pens.air.measureText(words)
                        if (wide > room) continue
                        for (row in rows) {
                            if (!row.isFinite() || row - 10 * density < yCeiling || row > yFloor) continue
                            var clear = true
                            // The path, where the name would be.
                            if (pathed) for (part in floatArrayOf(0f, .5f, 1f)) {
                                val d = (left + wide * part - x0) / (x1 - x0) * range
                                clear = clear && abs(y(path(d)) - (row - 5 * density)) > 11 * density
                            }
                            // And the aircraft.
                            clear = clear && !(left < x0 + 18 * density && abs(ya - (row - 5 * density)) < 16 * density)
                            for (b in placed) clear = clear && !(abs(b[1] - row) < 14 * density && left < b[0] + b[2] + 8 * density && left + wide + 8 * density > b[0])
                            if (!clear) continue
                            pens.tint(pens.air, (if (chosen) Ink.ice else AirInk).copy(alpha = if (chosen || inPlay) 1f else .66f))
                            pens.write(this, words, left, row, pens.air)
                            placed.add(floatArrayOf(left, row, wide))
                            done = true
                            break
                        }
                    }
                }
            }
            pens.tint(pens.air, AirInk)
            drawLine(Ink.line, Offset(x0, y1), Offset(x1, y1), 1f * density)

            // The waypoint, when the profile runs to it and it is within the range.
            if (toLeg && has(nav.leg, Leg.Valid) && nav.nm.isFinite() && nav.nm <= range) {
                drawLine(Ink.magenta, Offset(x(nav.nm), y0), Offset(x(nav.nm), y1), 2f * density)
            }

            // The altitude asked of the director: a faint line across in ice, and its bug on the scale; green once held.
            if (target.isFinite()) {
                val yt = y(target)
                val colour = if (flight.fdVertical == Vertical.Altitude && abs(alt - target) < 100) Ink.green else Ink.ice
                if (yt > y0 - 2 * density && yt < y1) drawLine(colour.copy(alpha = .45f), Offset(x0, yt), Offset(x1, yt), 1f * density,
                    pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f * density, 6f * density)))
                val bug = Path().apply {
                    moveTo(x0 - 6 * density, yt - 5 * density); lineTo(x0 - 2 * density, yt - 5 * density); lineTo(x0 + 3 * density, yt)
                    lineTo(x0 - 2 * density, yt + 5 * density); lineTo(x0 - 6 * density, yt + 5 * density); close()
                }
                drawPath(bug, colour)
            }

            // The path: toward what was asked of the director, in ice with a soft glow, and a ring where the climb or
            // descent levels at its altitude; without a target, where the present climb is taking the aircraft, dashed
            // in white, level when it is under 300 fpm. In a glide and on a glidepath the panel draws a path of its own,
            // which the link does not carry: none is drawn here.
            if (pathed) {
                val line = Path()
                for (k in 0..64) {
                    val d = range * k / 64f
                    if (k == 0) line.moveTo(x(d), y(path(d))) else line.lineTo(x(d), y(path(d)))
                }
                if (target.isFinite()) {
                    drawPath(line, Ink.ice.copy(alpha = .16f), style = Stroke(8f * density, cap = StrokeCap.Round, join = StrokeJoin.Round))
                    drawPath(line, Ink.ice, style = Stroke(2f * density, join = StrokeJoin.Round))
                    if (abs(target - alt) > 100) for (k in 1..96) {
                        val d = range * k / 96f
                        if (abs(path(d) - target) < .5f) {
                            drawCircle(Ink.map, 5f * density, Offset(x(d), y(target)))
                            drawCircle(Ink.ice, 5f * density, Offset(x(d), y(target)), style = Stroke(1.5f * density))
                            break
                        }
                    }
                } else drawPath(line, Ink.ink, style = Stroke(1.5f * density, pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f * density, 6f * density))))
            }

            // The ground or obstacle the path clears least, graded as the panel grades it (MapScreen.h, gradeProfile):
            // above the path, cleared by under 500 ft, by under 1,000 ft, or not in question; a better grade than the one
            // shown takes 100 ft more, so a clearance on a line holds its grade. Nothing within 0.3 NM, and nothing on the
            // ground, in a glide or on a glidepath.
            var grade = 3
            var worstFt = 0f; var worstNm = 0f; var worstBy = 0f; var worstTower = false
            if (flying && pathed && !gliding) {
                var found = false
                fun consider(d: Float, ft: Float, tower: Boolean) {
                    if (d < .3f || !ft.isFinite()) return
                    val by = path(d) - ft
                    if (!found || by < worstBy) { found = true; worstBy = by; worstNm = d; worstFt = ft; worstTower = tower }
                }
                for (k in 0 until n) consider(range * k / (n - 1f), ground[k], false)
                for (t in 0 until towers.size / 3) consider(towers[3 * t], towers[3 * t + 1], true)
                if (found) {
                    grade = 0
                    while (grade < 3 && worstBy >= floatArrayOf(0f, 500f, 1000f)[grade] + (if (grade >= MapMemory.clearance) 100 else 0)) grade++
                }
            }
            MapMemory.clearance = grade

            // One sentence in the header: a caution about the ground first; else the panel's word about the airspace
            // ahead; else what the ground is cleared by. A box over the place it is about, and a line down to it.
            val spoken = readyNav() && has(nav.airspace, Airspace.Visible) && nav.airspaceText.isNotEmpty()
            pens.size(pens.label, 13f)
            fun say(words: String, ink: Color, edge: Color, strength: Float, px: Float, py: Float) {
                val wide = pens.label.measureText(words) + 20 * density
                // Clear of the profile's own heading at the top left, where there is room to be.
                val bx = (px - wide / 2).coerceIn(min(x0 + 196 * density, x1 - wide), x1 - wide)
                val by = 4 * density; val tall = 22 * density
                drawRect(Ink.map.copy(alpha = .95f * strength), Offset(bx, by), Size(wide, tall))
                drawRect(edge.copy(alpha = .6f * strength), Offset(bx, by), Size(wide, tall), style = Stroke(1f * density))
                pens.tint(pens.label, ink.copy(alpha = strength))
                pens.write(this, words, bx + 10 * density, by + 15.5f * density, pens.label)
                pens.tint(pens.label, Ink.ink)
                if (py.isFinite() && py > by + tall + 12 * density) drawLine(edge.copy(alpha = .4f * strength), Offset(px, by + tall), Offset(px, py - 7 * density), 1f * density)
            }
            if (grade <= 1 || (grade == 2 && !spoken)) {
                val tone = if (grade <= 1) Ink.amber else Ink.dim
                val ft = grouped((worstFt / 10).roundToInt() * 10)
                val words = if (grade == 0) "${if (worstTower) "Tower" else "Terrain"} $ft ft in ${miles(worstNm)} · above your path"
                            else "Clears ${if (worstTower) "tower" else "terrain"} $ft ft by ${grouped((max(0f, worstBy) / 10).roundToInt() * 10)} ft"
                drawCircle(tone, 6f * density, Offset(x(worstNm), y(worstFt)), style = Stroke(1.2f * density))
                say(words, if (grade <= 1) Ink.amber else Ink.ink, tone, 1f, x(worstNm), y(worstFt))
            } else if (spoken) {
                val out = has(nav.airspace, Airspace.KeepOut)
                say(nav.airspaceText, if (out) Ink.amber else Ink.ink, if (out) Ink.amber else AirInk, nav.airspaceFade / 255f, x1, Float.NaN)
            }

            // The aircraft, at its altitude on the scale.
            val mark = Path().apply { moveTo(x0 + 9 * density, ya); lineTo(x0, ya - 5 * density); lineTo(x0, ya + 5 * density); close() }
            drawPath(mark, Ink.ink)
            pens.write(this, feet(alt), x0 - 8 * density, ya + 4 * density, pens.label, Paint.Align.RIGHT)
        }
    }
}
