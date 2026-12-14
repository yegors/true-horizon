package org.truehorizon.app.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.truehorizon.app.Page
import org.truehorizon.app.Session
import org.truehorizon.app.link.Approach
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.Leg
import org.truehorizon.app.link.ProcedureFlag
import org.truehorizon.app.nat.Native
import java.util.Locale

/**
 * One approach of an airport, as the panel's own reader lists it (see th_jni.cpp): what it is
 * called, whether the panel can fly it, its final course, the ways to join it and the usual one,
 * and what the panel's brief says of it: minimums for this aircraft's category, path, final
 * approach fix, touchdown zone, navaid, runway. Each fact is empty when the data has none.
 */
class ApproachChoice(val number: Int, val name: String, val flyable: Boolean, val course: Float, val usualJoin: Int, val joins: List<String>,
                     val minimums: String = "", val height: String = "", val minimumsLine: String = "", val category: String = "",
                     val path: String = "", val finalFix: String = "", val finalFixFt: Int? = null, val tdzeFt: Int? = null,
                     val nav: String = "", val runway: String = "", val runwayFt: Int? = null, val needs: String = "")

/** An airport's approaches. */
class ApproachList(val ident: String, val name: String, val all: List<ApproachChoice>) {
    companion object {
        /** Null when the approach data has none for it. */
        fun read(ident: String): ApproachList? {
            val lines = Native.approaches(ident).lines().filter { it.isNotEmpty() }
            if (lines.isEmpty()) return null
            val all = lines.drop(1).mapNotNull { line ->
                val f = line.split('\t')
                fun at(i: Int) = f.getOrNull(i)?.trim().orEmpty()
                if (f.size < 5) null
                else ApproachChoice(f[0].toIntOrNull() ?: return@mapNotNull null, f[1].trim(), f[2] == "1", f[3].toFloatOrNull() ?: Float.NaN, f[4].toIntOrNull() ?: 0,
                    if (f.size > 5 && f[5].isNotEmpty()) f[5].split('|') else emptyList(),
                    at(6), at(7), at(8), at(9), at(10), at(11), at(12).toIntOrNull(), at(13).toIntOrNull(), at(14), at(15), at(16).toIntOrNull(), at(17))
            }
            return if (all.isEmpty()) null else ApproachList(ident, lines[0].trim(), all)
        }
    }
}

private class ApproachState {
    var airport by mutableStateOf<ApproachList?>(null)
    /** The first look for an airport is done. */
    var looked by mutableStateOf(false)
    /** The app holds no approach pack at all: there is nothing to choose from, at any airport. */
    var noData by mutableStateOf(false)
    var picking by mutableStateOf(false)
    var chosen by mutableStateOf<ApproachChoice?>(null)
    var join by mutableIntStateOf(0)
    val finder = FinderState()

    fun choose(c: ApproachChoice?) {
        chosen = c
        join = c?.usualJoin ?: 0
    }
    fun take(list: ApproachList?) {
        airport = list
        choose(null)
        picking = false
    }
}

/** The approach's final course: magnetic, as printed on its plate. Empty when the data has none. */
private fun courseOf(c: ApproachChoice): String =
    if (c.course.isFinite() && c.course in 0f..360f) String.format(Locale.US, "%03d°", (Math.round(c.course) % 360 + 360) % 360) else ""

/**
 * Approaches. An airport (the leg's destination, else the nearest that has any), its approaches
 * in a list that scrolls, and beside it, across one line, the one touched: what the panel's brief
 * says of it in cells, the ways to join it with the usual one chosen, and Fly. Two touches: the
 * approach, then Fly. While one is flown: what it is, its minimums, the panel's call-out, the
 * fixes with the one being flown to in magenta, and the keys to go around or stop.
 */
@Composable
fun ApproachPage() {
    beat()
    val ready = ready()
    val nav = Session.nav
    val flown = readyNav() && has(nav.approach, Approach.Flown)
    val state = remember { ApproachState() }

    // The airport to open with: where the leg goes, else the nearest with approaches.
    LaunchedEffect(readyNav()) {
        if (state.looked || !readyNav()) return@LaunchedEffect
        // An airport chosen on the map comes first.
        val to = MapAsk.take() ?: if (has(nav.leg, Leg.Active) && nav.toKind == Place.AIRPORT) nav.toIdent else ""
        val have = havePlace(); val lat = placeLatitude(); val lon = placeLongitude()
        val (list, cycle) = withContext(Dispatchers.Default) {
            val first = (if (to.isNotEmpty()) ApproachList.read(to) else null)
                ?: if (have) Place.list(Native.nearest(lat, lon, 40)).firstNotNullOfOrNull { ApproachList.read(it.ident) } else null
            Pair(first, Native.approachCycle())
        }
        // An open approach pack names its cycle: with none, the app has no approaches to offer.
        state.noData = list == null && cycle.isEmpty()
        if (state.airport == null) state.take(list)
        if (list == null) state.picking = true
        state.looked = true
    }

    val airport = state.airport
    // Without the panel the body says why, once; the title line does not say it again.
    val detail = when {
        !ready -> ""
        flown -> if (has(nav.approach, Approach.Missed)) "Flying the missed approach" else "Flying"
        state.looked && state.noData -> ""
        state.picking -> "Choose an airport with an approach"
        airport != null -> "${airport.ident}  ${airport.name}"
        else -> ""
    }
    // The phone's Back steps back inside the page first: out of the choice of an airport to the one kept,
    // then from the approach chosen to the list. Only then does it leave the page.
    val choosing = ready && Session.haveNav && !flown && state.looked && !state.noData
    BackHandler(enabled = choosing && (if (state.picking) airport != null else state.chosen != null)) {
        if (state.picking) state.picking = false else state.choose(null)
        rearm()
    }
    PageFrame("Approaches", detail, actions = {
        if (!choosing) return@PageFrame
        // Each of these two keys puts the other where it was, under the same finger: the page's touch guard
        // starts again with the swap, so the second tap of a double tap does not undo the first.
        if (state.picking) {
            if (airport != null) Key("Keep ${airport.ident}", minWidth = 0.dp) { state.picking = false; rearm() }
        } else Key("Other airport", minWidth = 0.dp) { state.finder.clear(); state.picking = true; rearm() }
    }) {
        beat()
        when {
            !ready || !Session.haveNav -> Waiting()
            flown -> Flown()
            !state.looked -> Waiting("Reading the approaches")
            // Before the choice of an airport: with no approach pack there is none to choose.
            state.noData -> Waiting("No approach data in the app", "Bring an approach pack in under Settings, Data")
            state.picking -> PlaceFinder(state.finder, true, "Nearest with an approach",
                accept = { it.kind == Place.AIRPORT && Native.approaches(it.ident).isNotEmpty() }) { p ->
                val list = ApproachList.read(p.ident)
                if (list != null) { state.take(list); rearm() }
            }
            airport == null -> Waiting("No approach data in the app")
            else -> BoxWithConstraints(Modifier.fillMaxSize()) {
                val listWidth = (maxWidth * .42f).coerceIn(280.dp, 480.dp)
                Row(Modifier.fillMaxSize()) {
                    Choices(state, airport, Modifier.width(listWidth).fillMaxHeight())
                    Brief(state, airport, Modifier.weight(1f).fillMaxHeight().lines(start = true))
                }
            }
        }
    }
}

/** The airport's approaches, one a row: name, final course and minimums. The chosen one is ice blue, with the bar of light at its edge. */
@Composable
private fun Choices(state: ApproachState, airport: ApproachList, modifier: Modifier) {
    val list = rememberLazyListState()
    ScrollList(modifier, list) {
        itemsIndexed(airport.all) { _, c ->
            val on = state.chosen === c
            val words = if (!c.flyable) "No path to fly" else listOf(courseOf(c), c.minimums).filter { it.isNotEmpty() }.joinToString("  ·  ")
            Entry(c.name, words, tone = if (on) Tone.Selected else Tone.Plain, enabled = c.flyable) { state.choose(c) }
        }
    }
}

/**
 * The chosen approach: its name, what the panel's brief says of it as two rows of three cells, the
 * ways to join it as cells of their own row, and Fly across the foot.
 */
@Composable
private fun Brief(state: ApproachState, airport: ApproachList, modifier: Modifier) {
    val c = state.chosen
    if (c == null) {
        Waiting("Choose an approach", "Its minimums, its path and the ways to join it show here, with the key that flies it", modifier)
        return
    }
    Column(modifier) {
        ScrollColumn(Modifier.weight(1f).fillMaxWidth()) {
            Row(Modifier.fillMaxWidth().height(40.dp).lines(bottom = true).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                Say(c.name, 20, Ink.ice, Numbers, Modifier.weight(1f, fill = false))
                if (c.needs.isNotEmpty()) Tag(c.needs, Ink.amber, Modifier.padding(start = 10.dp))
            }
            FactRow {
                FactCell("Final course", courseOf(c), Modifier.weight(1f), c.nav, first = true)
                FactCell(if (c.category.isNotEmpty()) "Minimums · cat ${c.category}" else "Minimums", c.minimums, Modifier.weight(1.6f),
                    listOf(c.height, c.minimumsLine).filter { it.isNotEmpty() }.joinToString(" · "))
                // The angle large and the crossing height under it: on a phone the two in one line were cut.
                FactCell("Path", c.path.substringBefore(" · "), Modifier.weight(1f), c.path.substringAfter(" · ", ""))
            }
            // The fix has the panel's own name for it, whole; its cell is the wider for it, and the runway's stays under the path's.
            FactRow {
                FactCell("Final approach fix", c.finalFix, Modifier.weight(1.5f), c.finalFixFt?.let { feet(it.toFloat()) } ?: "", first = true)
                FactCell("Touchdown zone", c.tdzeFt?.let { feet(it.toFloat()) } ?: "", Modifier.weight(1.1f))
                FactCell("Runway", c.runway, Modifier.weight(1f), c.runwayFt?.let { feet(it.toFloat()) } ?: "")
            }
            if (c.joins.isNotEmpty()) Row(Modifier.fillMaxWidth().lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
                Label("Join", Modifier.padding(horizontal = 16.dp))
                CellFlow(Modifier.weight(1f)) {
                    c.joins.forEachIndexed { i, name -> Chip(name, i == state.join) { state.join = i } }
                }
            }
        }
        val via = c.joins.getOrNull(state.join)
        Key(if (via != null) "Fly  ·  $via" else "Fly", Modifier.fillMaxWidth(), main = true) {
            Session.send(Cmd.FlyApproach, a = c.number, b = state.join, x = if (courseOf(c).isEmpty()) Float.NaN else c.course, text = airport.ident)
            Session.open(Page.Flight)
        }
    }
}

/** The approach being flown, as the panel has it: its figures as cells, the panel's call-out, and the keys to go around or stop across the foot. */
@Composable
private fun Flown() {
    beat()
    val nav = Session.nav
    val guided = has(nav.approach, Approach.Valid)
    val missed = has(nav.approach, Approach.Missed)
    BoxWithConstraints(Modifier.fillMaxSize()) {
        val wide = wideScreen()
        val fixesWidth = if (wide) 380.dp else (maxWidth * .36f).coerceIn(220.dp, 320.dp)
        Row(Modifier.fillMaxSize()) {
            Column(Modifier.weight(1f).fillMaxHeight()) {
                Row(Modifier.fillMaxWidth().height(if (wide) 56.dp else 44.dp).lines(bottom = true).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    Say(nav.approachName.ifEmpty { "Approach" }, if (wide) 30 else 24, Ink.magenta, Numbers, Modifier.weight(1f, fill = false))
                    Say(nav.approachAirport, if (wide) 22 else 18, Ink.ink, Numbers)
                }
                // Both distances are the panel's, along the course: behind the aircraft they read "past".
                fun along(nm: Float) = if (!guided || !nm.isFinite()) DASH else if (nm < 0f) "${miles(-nm)} past" else miles(nm)
                val size = if (wide) 26 else 21
                val high = if (wide) 68.dp else 52.dp
                FactRow(height = high) {
                    FactCell("Minimums", nav.approachMinimums.ifEmpty { DASH }, Modifier.weight(1.3f), size = size, first = true)
                    FactCell("Next fix", along(nav.approachToGoNm), Modifier.weight(1f), size = size)
                    // The miles to the runway are along the final course, so they mean something only on final.
                    FactCell("Runway", if (has(nav.approach, Approach.OnFinal)) along(nav.approachThresholdNm) else DASH, Modifier.weight(1f), size = size)
                }
                FactRow(height = high) {
                    FactCell("Target altitude", if (guided) feet(nav.approachTargetFt) else DASH, Modifier.weight(1.3f), size = size, first = true)
                    FactCell("Path here", if (guided && has(nav.approach, Approach.PathGuided)) feet(nav.approachPathFt) else DASH, Modifier.weight(2f), size = size)
                }
                // The panel's call-out, and what it says of the approach now.
                Row(Modifier.fillMaxWidth().height(if (wide) 64.dp else 46.dp).lines(bottom = true).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                    if (nav.approachCall.isNotEmpty()) Say(nav.approachCall, if (wide) 28 else 22, Ink.ink, Numbers)
                    if (has(nav.approach, Approach.BelowMinimums)) Say("Below minimums", 16, Ink.amber)
                    if (has(nav.approach, Approach.BelowPath)) Say("Below the path", 16, Ink.amber)
                    if (has(nav.approach, Approach.Holding)) Say("Holding", 16, Ink.dim)
                    if (has(nav.approach, Approach.OnFinal)) Say("On final", 16, Ink.dim)
                }
                Spacer(Modifier.weight(1f))
                Cells(Modifier.fillMaxWidth().height(60.dp).lines(top = true), frame = false) {
                    Key("Go around", Modifier.weight(1f), main = true, enabled = !missed) { Session.send(Cmd.GoAround) }
                    ConfirmKey("Stop approach", "Confirm stop", Modifier.weight(1f)) { Session.send(Cmd.StopApproach) }
                }
            }
            // Beside it: the approach's fixes in order, as the panel sent them; the one flown to in magenta.
            Fixes(missed, Modifier.width(fixesWidth).fillMaxHeight().lines(start = true))
        }
    }
}

@Composable
private fun Fixes(missed: Boolean, modifier: Modifier) {
    val procedure = Session.procedure
    val active = procedure.step
    // Only a procedure held in this connection: the steps of one from before the link was lost are not this approach's.
    val steps = (0 until if (Session.haveProcedure) procedure.count.coerceIn(0, procedure.steps.size) else 0)
        .filter { procedure.steps[it].name.isNotEmpty() && has(procedure.steps[it].flags, ProcedureFlag.Missed) == missed }
        .distinctBy { procedure.steps[it].name }
    Column(modifier) {
        HeadingRow(if (missed) "Missed approach fixes" else "Fixes")
        if (steps.isEmpty()) { Say(DASH, 18, Ink.faint, Numbers, Modifier.padding(horizontal = 16.dp, vertical = 8.dp)); return@Column }
        ScrollList(Modifier.weight(1f).fillMaxWidth()) {
            itemsIndexed(steps) { _, i ->
                val s = procedure.steps[i]
                val what = if (has(s.flags, ProcedureFlag.Final)) "Final approach fix" else if (has(s.flags, ProcedureFlag.MissedPoint)) "Missed approach point"
                    else if (has(s.flags, ProcedureFlag.Hold)) "Hold" else ""
                val now = i == active
                val color = if (now) Ink.magenta else if (i < active) Ink.faint else Ink.ink
                Row(Modifier.fillMaxWidth().height(48.dp).rowLook(if (now) Tone.Flown else Tone.Plain).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Say(s.name, 19, color, Numbers)
                        if (what.isNotEmpty()) Say(what, 13, if (i < active) Ink.faint else Ink.dim, Running)
                    }
                    Say(if (s.altitudeFt == -32768) "" else feet(s.altitudeFt.toFloat()), 16, color, Numbers)
                }
            }
        }
    }
}
