package org.truehorizon.app.ui

import androidx.compose.ui.layout.Layout
import androidx.compose.ui.unit.Constraints
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.DisposableEffect
import androidx.compose.ui.draw.clip
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import org.truehorizon.app.link.AlertLevel
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import org.truehorizon.app.Session
import org.truehorizon.app.Source
import org.truehorizon.app.link.Leg
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.State
import org.truehorizon.app.link.Valid
import java.util.Locale
import kotlin.math.abs
import kotlin.math.asin
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * What the menu pages share: the words for the link, the way a figure is written, places read from
 * the panel's own database, and a few parts made of Kit's. Nothing here decides anything about the
 * flight: it only words what the panel sent.
 */

/** A reading that is not there. */
const val DASH = "– –"

/** Read by any part that shows the panel's messages: it is drawn again when they are refreshed. */
@Composable
@ReadOnlyComposable
fun beat(): Int = Session.tick

/** A tablet: room for a list and what it leads to side by side. A phone shows one at a time. */
@Composable
@ReadOnlyComposable
fun wideScreen(): Boolean = LocalConfiguration.current.let { it.screenWidthDp >= 1000 && it.screenHeightDp >= 560 }

// ---- The link, in plain words ---------------------------------------------------------------
/**
 * The panel's stream is arriving and its newest flight message is young enough to show
 * (Session.FLIGHT_LIMIT_MS, the flight display's own limit): readings may be shown and commands sent.
 */
fun ready(): Boolean = Session.linkState == LinkState.Connected && Session.haveFlight && Session.flightFresh
fun readyNav(): Boolean = ready() && Session.haveNav
fun readyStatus(): Boolean = ready() && Session.haveStatus

/** The one way to say that no panel is linked, wherever it is said. */
const val NO_PANEL = "No panel connected"

fun linkWords(): String = when (Session.source) {
    Source.None -> NO_PANEL
    Source.Panel -> when (Session.linkState) {
        LinkState.Connected -> Session.link.panelId.let { if (it.isEmpty()) "Connected to the panel" else "Connected to panel $it" }
        LinkState.Lost -> "Panel not answering"
        else -> "Looking for the panel"
    }
}

/**
 * Why there is nothing to show, when there is nothing. Each state of the link has the words
 * linkWords gives it; the one state more is a panel that answers and has not yet sent its flight.
 */
fun waitingWords(): String = when {
    Session.source == Source.None -> NO_PANEL
    Session.linkState == LinkState.Lost -> "Panel not answering"
    Session.linkState == LinkState.Connected -> "Waiting for the panel"
    else -> "Looking for the panel"
}

/**
 * Fills its room with one calm line, and a quieter one under it: every empty state of every page,
 * so they are all one size and in one place. Both are sentences to be read, so neither is faint.
 */
@Composable
fun Waiting(words: String = waitingWords(), more: String = "", modifier: Modifier = Modifier) {
    Column(modifier.fillMaxSize().padding(horizontal = 16.dp), verticalArrangement = Arrangement.Center, horizontalAlignment = Alignment.CenterHorizontally) {
        Say(words, 22, Ink.dim, lines = 2, centre = true)
        if (more.isNotEmpty()) {
            Spacer(Modifier.height(6.dp))
            Say(more, 16, Ink.dim, Running, lines = 3, centre = true)
        }
    }
}

// ---- Figures --------------------------------------------------------------------------------
fun has(bits: Int, bit: Int): Boolean = bits and bit != 0

fun whole(v: Float): String = String.format(Locale.US, "%,d", v.roundToInt())
fun feet(v: Float): String = if (v.isFinite()) "${whole(v)} ft" else DASH
fun knots(v: Float): String = if (v.isFinite()) "${v.roundToInt()} kt" else DASH
/** "12.3 NM", "104 NM": the panel's own way. */
fun miles(nm: Float): String = if (!nm.isFinite()) DASH else String.format(Locale.US, if (nm < 100) "%.1f NM" else "%.0f NM", nm)
fun milesBare(nm: Float): String = if (!nm.isFinite()) DASH else String.format(Locale.US, if (nm < 100) "%.1f" else "%.0f", nm)

/** A true bearing in the north the display shows: magnetic as the panel has it, or true and marked T. */
fun bearing(trueDegrees: Float): String {
    if (!trueDegrees.isFinite()) return DASH
    val magnetic = Session.haveFlight && Session.haveNav && has(Session.flight.state, State.NorthMagnetic)
    val shown = if (magnetic) trueDegrees - Session.nav.variation else trueDegrees
    val whole = ((shown.roundToInt() % 360) + 360) % 360
    return String.format(Locale.US, if (magnetic) "%03d°" else "%03d° T", whole)
}

/** Time to go in hours and minutes, "0:08", "1:12": as the flight display writes it, so the two never disagree. */
fun duration(minutes: Float): String {
    if (!minutes.isFinite() || minutes < 0 || minutes >= 6000) return DASH
    val m = minutes.roundToInt()
    return String.format(Locale.US, "%d:%02d", m / 60, m % 60)
}

fun inHg(hundredths: Int): String = String.format(Locale.US, "%d.%02d", hundredths / 100, hundredths % 100)

/** A glide's height as the panel writes it: rounded down, to 50 ft under a thousand and 100 ft over. */
fun glideFeet(ft: Float): Int {
    val step = if (abs(ft) >= 1000) 100f else 50f
    return (floor(ft / step) * step).roundToInt()
}

/**
 * The height to spare over a field in a glide, in the panel's rounding, wherever it is written:
 * "1,200 ft" and "to spare", or "350 ft" and "short"; a dash and nothing when the panel has not judged it.
 */
fun glideSpare(spareFt: Float): Pair<String, String> {
    if (!spareFt.isFinite()) return DASH to ""
    val r = glideFeet(spareFt)
    return "${String.format(Locale.US, "%,d", abs(r))} ft" to if (r >= 0) "to spare" else "short"
}

/** A place in degrees and minutes, as a pilot reads it: N47°32.1′ W122°18.6′. */
fun latLon(latitude: Double, longitude: Double): String {
    fun part(v: Double, pos: Char, neg: Char, width: Int): String {
        val a = abs(v); val deg = a.toInt(); val min = (a - deg) * 60
        return String.format(Locale.US, "%c%0${width}d°%04.1f′", if (v >= 0) pos else neg, deg, min)
    }
    return part(latitude, 'N', 'S', 2) + "  " + part(longitude, 'E', 'W', 3)
}

// ---- Where things are -----------------------------------------------------------------------
/** The position everything is measured from, when the panel has one. */
fun havePlace(): Boolean = ready() && has(Session.flight.valid, Valid.Place)
fun placeLatitude(): Double = Session.flight.placeLatitude * 1e-7
fun placeLongitude(): Double = Session.flight.placeLongitude * 1e-7

private const val EARTH_NM = 3440.065

/** Great-circle distance in NM. Only for a list's label: the panel does its own navigation. */
fun distanceNm(lat1: Double, lon1: Double, lat2: Double, lon2: Double): Float {
    val a1 = Math.toRadians(lat1); val a2 = Math.toRadians(lat2)
    val dLat = a2 - a1; val dLon = Math.toRadians(lon2 - lon1)
    val h = sin(dLat / 2) * sin(dLat / 2) + cos(a1) * cos(a2) * sin(dLon / 2) * sin(dLon / 2)
    return (2 * EARTH_NM * asin(sqrt(h.coerceIn(0.0, 1.0)))).toFloat()
}

/** Initial great-circle bearing, degrees true. Only for a list's label. */
fun bearingTrue(lat1: Double, lon1: Double, lat2: Double, lon2: Double): Float {
    val a1 = Math.toRadians(lat1); val a2 = Math.toRadians(lat2)
    val dLon = Math.toRadians(lon2 - lon1)
    val y = sin(dLon) * cos(a2)
    val x = cos(a1) * sin(a2) - sin(a1) * cos(a2) * cos(dLon)
    return ((Math.toDegrees(atan2(y, x)) + 360) % 360).toFloat()
}

/** A place in the panel's database, as its readers list it (see th_jni.cpp). */
class Place(val kind: Int, val ident: String, val name: String, val latitude: Double, val longitude: Double, val elevationFt: Int) {
    /** What to call it under its identifier. */
    val words: String get() = if (name.isNotBlank()) name else when (kind) { 1 -> "Airport"; 2 -> "Navaid"; 3 -> "Waypoint"; else -> "Point" }

    companion object {
        const val AIRPORT = 1

        /** The lines of Native.search and Native.nearest. */
        fun list(lines: String): List<Place> = lines.lineSequence().mapNotNull { line ->
            val f = line.split('\t')
            if (f.size < 6) null else {
                val latitude = f[3].toDoubleOrNull(); val longitude = f[4].toDoubleOrNull()
                if (latitude == null || longitude == null) null
                else Place(f[0].toIntOrNull() ?: 0, f[1], f[2].trim(), latitude, longitude, f[5].toIntOrNull() ?: 0)
            }
        }.toList()
    }
}

/** "4.2 NM" and "152°" from the aircraft's place to a place, for a list; dashes without a position. */
fun fromHere(p: Place): Pair<String, String> {
    if (!havePlace()) return DASH to ""
    val lat = placeLatitude(); val lon = placeLongitude()
    return miles(distanceNm(lat, lon, p.latitude, p.longitude)) to bearing(bearingTrue(lat, lon, p.latitude, p.longitude))
}

// ---- Parts ----------------------------------------------------------------------------------
/** A small label in capitals over a group. */
@Composable
fun Heading(text: String, modifier: Modifier = Modifier, color: Color = Ink.dim) {
    Label(text, modifier, color)
}

/** The row that names a group of cells or a list: its label at the left, a quiet word at the right, the line at its foot. */
@Composable
fun HeadingRow(text: String, modifier: Modifier = Modifier, color: Color = Ink.dim, more: String = "", moreColor: Color = Ink.dim) {
    Row(modifier.fillMaxWidth().height(32.dp).lines(bottom = true).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
        Label(text, Modifier.weight(1f), color)
        if (more.isNotEmpty()) Say(more, 13, moreColor, Running)
    }
}

/** A name on the left and what it is on the right, on one line of a list of facts, with the line at its foot. */
@Composable
fun Fact(name: String, value: String, modifier: Modifier = Modifier, color: Color = Ink.ink) {
    Row(modifier.fillMaxWidth().height(40.dp).lines(bottom = true).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
        Say(name, 15, Ink.dim, Running)
        Spacer(Modifier.width(16.dp))
        Box(Modifier.weight(1f), contentAlignment = Alignment.CenterEnd) { Say(value, 17, if (value == DASH) Ink.faint else color, Numbers) }
    }
}

/**
 * A row of facts side by side: cells of the page's grid, the line at the row's foot and one between
 * each two cells. As high as a setting's row unless told otherwise, so a page of both keeps one rhythm.
 */
@Composable
fun FactRow(modifier: Modifier = Modifier, height: Dp = SettingHeight, content: @Composable RowScope.() -> Unit) {
    Row(modifier.fillMaxWidth().height(height).lines(bottom = true), content = content)
}

/**
 * One fact as a cell: a label in small capitals, the figure under it, and a quiet line under that.
 * `first` is the cell at the row's left end, which has no line at its left. `words` is for a value
 * that is a sentence and not a figure: the running face, smaller, on two lines, so it is read whole
 * where a figure's one line would cut it.
 */
@Composable
fun FactCell(label: String, value: String, modifier: Modifier = Modifier, more: String = "", color: Color = Ink.ink, size: Int = 19, first: Boolean = false,
             labelColor: Color = Ink.dim, pad: Dp = 16.dp, words: Boolean = false) {
    Column(modifier.fillMaxHeight().lines(start = !first).padding(horizontal = pad), verticalArrangement = Arrangement.Center) {
        Label(label, color = labelColor)
        val ink = if (value.isEmpty() || value == DASH) Ink.faint else color
        if (words) Say(value.ifEmpty { DASH }, 15, ink, Running, lines = 2)
        else Say(value.ifEmpty { DASH }, size, ink, Numbers)
        if (more.isNotEmpty()) Say(more, 12, Ink.dim, Running)
    }
}

/**
 * The height of a row of a settings page, a setting's or a fact's: every row is this high, so the
 * pages' lines fall in the same places. It holds the most a row has: a label, a figure and a quiet
 * line, or a name over two lines about it.
 */
val SettingHeight = 64.dp

/** The width of a setting's control: the same on every row, so the line at its left runs straight down the page. */
val ControlWidth = 376.dp

/**
 * A setting: its name and a line about it on the left, its control on the right, with the line at
 * the row's foot. The control is as wide on every row and its keys share that width evenly, the
 * row's own height: a choice of two is two halves, a minus, a figure and a plus are three thirds.
 * So the cells of one row stand under the cells of the row above.
 */
@Composable
fun SettingRow(name: String, about: String = "", modifier: Modifier = Modifier, control: @Composable () -> Unit) {
    Row(modifier.fillMaxWidth().height(SettingHeight).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f).padding(start = 16.dp, end = 12.dp)) {
            Say(name, 17, Ink.ink)
            if (about.isNotEmpty()) Say(about, 13, Ink.dim, Running, lines = 2)
        }
        CompositionLocalProvider(LocalJoined provides Joined.Row) {
            Layout(control, Modifier.width(ControlWidth).fillMaxHeight()) { measurables, constraints ->
                val n = measurables.size.coerceAtLeast(1)
                val w = constraints.maxWidth; val h = constraints.maxHeight
                val each = w / n
                val placed = measurables.mapIndexed { i, m -> m.measure(Constraints.fixed(if (i == n - 1) w - each * (n - 1) else each, h)) }
                layout(w, h) { var x = 0; for (p in placed) { p.placeRelative(x, 0); x += p.width } }
            }
        }
    }
}

/**
 * A row of a list with two lines: a title and what is to its right, and under them a line each.
 * All of it is the key. It fits a narrow column and a long name.
 */
@Composable
fun Entry(title: String, detail: String, modifier: Modifier = Modifier, right: String = "", rightDetail: String = "", tone: Tone = Tone.Plain,
          rightColor: Color? = null, enabled: Boolean = true, onPress: () -> Unit) {
    val colour = if (!enabled) Ink.faint else if (tone == Tone.Flown) Ink.magenta else if (tone == Tone.Selected) Ink.ice else Ink.ink
    val quiet = if (enabled) Ink.dim else Ink.faint
    val held = remember { mutableStateOf(false) }
    Row(
        modifier.fillMaxWidth().height(58.dp).rowLook(tone, enabled, held.value).tap(enabled, held, onTap = onPress).padding(horizontal = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Say(title, 19, colour, Numbers)
            if (detail.isNotEmpty()) Say(detail, 13, quiet, Running)
        }
        if (right.isNotEmpty() || rightDetail.isNotEmpty()) {
            Spacer(Modifier.width(10.dp))
            Column(horizontalAlignment = Alignment.End) {
                Say(right, 18, if (!enabled) Ink.faint else rightColor ?: colour, Numbers)
                if (rightDetail.isNotEmpty()) Say(rightDetail, 13, quiet, Numbers)
            }
        }
    }
}

/** The leg being flown, in magenta: where to, how far, which way, how long. Empty when no leg is flown. */
@Composable
fun LegLine(modifier: Modifier = Modifier, size: Int = 22) {
    beat()
    val nav = Session.nav
    if (!readyNav() || !has(nav.leg, Leg.Active)) return
    val steer = has(nav.leg, Leg.Valid)
    WholeRow(modifier) {
        Say(nav.toIdent.ifEmpty { "Point" }, size, Ink.magenta, Numbers)
        Say(if (steer) miles(nav.nm) else DASH, size - 2, Ink.magenta, Numbers)
        Say(if (steer) bearing(nav.bearing) else DASH, size - 2, Ink.magenta, Numbers)
        // The time to go as the flight display writes it, hours and minutes, so the two never disagree.
        if (steer && nav.eteMin.isFinite() && nav.eteMin < 6000) Say("ETE " + duration(nav.eteMin), size - 2, Ink.magenta, Numbers)
        if (has(nav.leg, Leg.Eta)) Say(String.format(Locale.US, "ETA %02d:%02dZ", nav.etaHour, nav.etaMinute), size - 6, Ink.dim, Numbers)
    }
}

/**
 * A row that shows only what fits whole, in order: a figure cut short reads as another figure, and a
 * label with dots after it says nothing. What does not fit is left out, the last first.
 */
@Composable
fun WholeRow(modifier: Modifier = Modifier, gap: Dp = 14.dp, content: @Composable () -> Unit) {
    Layout(content, modifier) { measurables, constraints ->
        val loose = constraints.copy(minWidth = 0, minHeight = 0, maxWidth = Constraints.Infinity)
        val placeables = measurables.map { it.measure(loose) }
        val g = gap.roundToPx()
        var w = 0; var n = 0
        for (p in placeables) {
            val next = w + (if (n > 0) g else 0) + p.width
            if (next > constraints.maxWidth) break
            w = next; n++
        }
        val h = placeables.take(n).maxOfOrNull { it.height } ?: 0
        layout(w.coerceAtLeast(constraints.minWidth), h.coerceAtLeast(constraints.minHeight)) {
            var x = 0
            for (i in 0 until n) { val q = placeables[i]; q.placeRelative(x, (h - q.height) / 2); x += q.width + g }
        }
    }
}

/**
 * The place on every page for the small flight display: attitude, speed, altitude and heading, where a
 * pilot's eye expects each. It is the first cell of the title line, the line's whole height. The page
 * keeps the room; the flight display's own loop draws in it, so it moves as smoothly as the flight
 * display does and can never show older data than it. False when there is nothing to show in it.
 */
@Composable
fun FlightSlot(): Boolean {
    beat()
    if (Session.source == Source.None) return false
    // One page fades out as the next comes in, so for a moment there are two of these: the place is the
    // newest one's, and the one that goes takes it away only if it is still its own.
    val mine = remember { Any() }
    DisposableEffect(Unit) { onDispose { if (Session.slotOwner === mine) { Session.slotOwner = null; Session.slotW = 0f } } }
    Box(Modifier.size(170.dp, HeaderHeight).padding(bottom = 1.dp).onGloballyPositioned { c ->
        val at = c.positionInRoot()
        Session.slotOwner = mine
        Session.slotX = at.x; Session.slotY = at.y; Session.slotH = c.size.height.toFloat(); Session.slotW = c.size.width.toFloat()
    })
    return true
}

/**
 * The panel's caution or warning, in the panel's words, at the head of whatever page is open: an alert
 * is never hidden by a page. It takes the title's place, so nothing under a finger moves.
 */
fun alertNow(): Boolean = ready() && Session.flight.alertLevel >= AlertLevel.Caution && Session.flight.alertText.isNotEmpty()

@Composable
fun PageAlert(modifier: Modifier = Modifier) {
    beat()
    val f = Session.flight
    if (!alertNow()) return
    val warning = f.alertLevel == AlertLevel.Warning
    val detail = if (Session.alert.serial == f.alertSerial) Session.alert.detail else ""
    val ink = if (warning) Ink.onRed else Ink.night
    Row(modifier.padding(end = 12.dp).height(40.dp).background(if (warning) Ink.red else Ink.amber).padding(horizontal = 14.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Say(f.alertText, 18, ink)
        if (detail.isNotEmpty()) {
            Spacer(Modifier.width(14.dp))
            Say(detail, 15, ink, Running, Modifier.weight(1f, fill = false))
        }
    }
}
