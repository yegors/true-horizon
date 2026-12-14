package org.truehorizon.app.ui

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
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.dp
import org.truehorizon.app.Page
import org.truehorizon.app.Session
import org.truehorizon.app.Source
import org.truehorizon.app.link.Airspace
import org.truehorizon.app.link.Approach
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.GlideFlag
import org.truehorizon.app.link.Leg
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.State
import org.truehorizon.app.link.WordsFlag
import org.truehorizon.app.link.Valid
import java.util.Locale
import kotlin.math.roundToInt

/**
 * The menu: the hub. Across its top the readings a pilot must not lose (speed, altitude, heading,
 * as the panel sends them); in the middle the flight goes on through the glass; under it, between
 * two hairlines, what is being flown, with the key that ends it and the flight director;
 * and at the foot one row of four cells, a tile for each page (Map, Approaches, Emergency,
 * Settings), each saying what is behind it now in the panel's words and colours. Direct-to is not
 * among them: it has its own key on the flight display. The panel's own menu is laid out the same.
 */
@Composable
fun MenuPage() {
    beat()
    PageFrame("Menu", "") {
        val wide = wideScreen()
        LinkLine()
        Spacer(Modifier.weight(1f))
        Flying(wide)
        Row(Modifier.fillMaxWidth().height(if (wide) 150.dp else 112.dp).background(Ink.under)) { Tiles(Modifier.weight(1f).fillMaxHeight()) }
    }
}

/** The link in a line, under the title: a light that is green when the panel answers, and its words. */
@Composable
private fun LinkLine() {
    val up = Session.linkState == LinkState.Connected
    val lost = Session.linkState == LinkState.Lost
    Row(Modifier.padding(start = 16.dp, top = 10.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(8.dp).glow(if (up) Ink.green.copy(alpha = .6f) else Color.Transparent, 5.dp, CircleShape).clip(CircleShape)
            .background(if (up) Ink.green else if (lost) Ink.amber else Ink.faint))
        Spacer(Modifier.width(8.dp))
        Say(linkWords(), 14, if (lost) Ink.amber else Ink.dim, Running)
        if (ready() && has(Session.flight.state, State.Sim)) Tag("Sim", Ink.dim, Modifier.padding(start = 10.dp))
    }
}

/** What is being flown, and the key for it as a cell of the same row: End route, which asks first, as every key that ends something does. */
@Composable
private fun Flying(wide: Boolean) {
    beat()
    val ready = ready()
    val nav = Session.nav
    val glide = Session.glide
    val leg = readyNav() && has(nav.leg, Leg.Active)
    val flown = readyNav() && has(nav.approach, Approach.Flown)
    // A glide from before the link was lost is not a glide now: only a message held in this connection counts.
    val gliding = ready && Session.haveGlide && has(glide.flags, GlideFlag.Active)
    Row(Modifier.fillMaxWidth().height(if (wide) 76.dp else 64.dp).background(Ink.under).lines(top = true, bottom = true), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f).padding(horizontal = 16.dp)) {
            Label(when { gliding -> "Gliding"; flown -> "Flying the approach"; leg -> "Flying direct"; else -> "Route" },
                color = if (gliding || flown || leg) Ink.magenta.copy(alpha = .8f) else Ink.dim)
            when {
                !ready -> Say(waitingWords(), 20, Ink.dim, Running)
                leg || flown -> {
                    if (flown && nav.approachName.isNotEmpty()) Say("${nav.approachName}  ${nav.approachAirport}", 14, Ink.magenta, Numbers)
                    LegLine(size = if (wide) 28 else if (flown) 20 else 23)
                }
                gliding -> Say("To ${glide.to[0].ident.ifEmpty { DASH }}", 23, Ink.magenta, Numbers)
                else -> Say("No route", 20, Ink.dim, Running)
            }
        }
        // The flight director has no switch: it shows whatever target is set, from the flight display's heads.
        if (leg) Cells(Modifier.fillMaxHeight(), frame = false) {
            ConfirmKey("End route", "Confirm end", minWidth = 0.dp) { Session.send(Cmd.EndRoute) }
        }
    }
}

/** The four tiles: each page, a drawing of it, and a line of what is behind it now. */
@Composable
private fun Tiles(rest: Modifier) {
    beat()
    val ready = ready()
    val nav = Session.nav
    val glide = Session.glide
    val leg = readyNav() && has(nav.leg, Leg.Active)
    val flown = readyNav() && has(nav.approach, Approach.Flown)
    val gliding = ready && Session.haveGlide && has(glide.flags, GlideFlag.Active)

    val each = rest
    val airspace = readyNav() && has(nav.airspace, Airspace.Visible) && nav.airspaceText.isNotEmpty()
    if (airspace) Tile("Map", Pictogram.Map, nav.airspaceText, each, if (has(nav.airspace, Airspace.KeepOut)) Ink.amber else Ink.ink, first = true) { Session.open(Page.Map) }
    else Tile("Map", Pictogram.Map, "Terrain and the route", each, first = true) { Session.open(Page.Map) }

    if (flown) Tile("Approaches", Pictogram.Approach, nav.approachName.ifEmpty { "Flying an approach" }, each, Ink.magenta, Tone.Flown) { Session.open(Page.Approaches) }
    else Tile("Approaches", Pictogram.Approach, if (leg && nav.toKind == Place.AIRPORT && nav.toIdent.isNotEmpty()) "Into ${nav.toIdent}" else "Choose one and fly it", each) {
        Session.open(Page.Approaches)
    }

    val known = ready && Session.haveGlide && has(glide.flags, GlideFlag.Known)
    val best = glide.best[0].ident
    when {
        gliding -> Tile("Emergency", Pictogram.Glide, "Gliding to ${glide.to[0].ident.ifEmpty { DASH }}", each, Ink.magenta, Tone.Flown) { Session.open(Page.Emergency) }
        known && has(glide.flags, GlideFlag.InReach) && best.isNotEmpty() -> Tile("Emergency", Pictogram.Glide, "$best in reach", each, Ink.green) { Session.open(Page.Emergency) }
        known -> Tile("Emergency", Pictogram.Glide, "No field in reach", each, Ink.amber) { Session.open(Page.Emergency) }
        else -> Tile("Emergency", Pictogram.Glide, "Best glide and fields", each) { Session.open(Page.Emergency) }
    }

    val settingsWords = if (Session.source == Source.Panel && readyStatus()) "Panel, link ${Session.link.rttMs} ms" else "Display, panel, data"
    // The amber dot on the Menu key leads here: the panel's recorder has something to say.
    if (ready && Session.haveWords && has(Session.words.flags, WordsFlag.Recorder))
        Tile("Settings", Pictogram.Settings, "The panel's recorder needs a look", each, Ink.amber) { Session.open(Page.Settings) }
    else Tile("Settings", Pictogram.Settings, settingsWords, each) { Session.open(Page.Settings) }
}

private enum class Pictogram { Map, Approach, Glide, Settings }

/** The tiles' small drawings: lines of light, a little brighter than a label. */
private fun DrawScope.pictogram(p: Pictogram, c: Color) {
    val w = size.width; val h = size.height
    val s = 1.6.dp.toPx()
    val st = Stroke(s, cap = StrokeCap.Round)
    fun l(x0: Float, y0: Float, x1: Float, y1: Float) = drawLine(c, Offset(x0 * w, y0 * h), Offset(x1 * w, y1 * h), s, StrokeCap.Round)
    when (p) {
        Pictogram.Map -> {
            drawCircle(c, .42f * w, Offset(.5f * w, .5f * h), style = st)
            l(.5f, .02f, .5f, .2f); l(.5f, .8f, .5f, .98f); l(.02f, .5f, .2f, .5f); l(.8f, .5f, .98f, .5f)
            l(.5f, .3f, .62f, .62f); l(.62f, .62f, .5f, .55f); l(.5f, .55f, .38f, .62f); l(.38f, .62f, .5f, .3f)
        }
        Pictogram.Approach -> {
            // A runway seen from the final: its sides closing to the horizon, a dashed centre line.
            l(.38f, .1f, .08f, .95f); l(.62f, .1f, .92f, .95f); l(.38f, .1f, .62f, .1f)
            drawLine(c, Offset(.5f * w, .18f * h), Offset(.5f * w, .9f * h), s, StrokeCap.Butt, PathEffect.dashPathEffect(floatArrayOf(.1f * h, .08f * h)))
        }
        Pictogram.Glide -> {
            // A dashed glide down to a field.
            drawLine(c, Offset(.04f * w, .12f * h), Offset(.72f * w, .78f * h), s, StrokeCap.Round, PathEffect.dashPathEffect(floatArrayOf(.09f * w, .07f * w)))
            l(.55f, .88f, 1f, .88f); l(.0f, .97f, 1f, .97f)
        }
        Pictogram.Settings -> {
            for ((i, at) in listOf(.3f, .65f, .45f).withIndex()) {
                val y = .2f + i * .3f
                l(.02f, y, .98f, y)
                drawCircle(Ink.night, .11f * w, Offset(at * w, y * h)); drawCircle(c, .11f * w, Offset(at * w, y * h), style = st)
            }
        }
    }
}

/** A tile of the menu: one cell of its row. A drawing, the page's name, and under it a line of what is behind it now. */
@Composable
private fun Tile(name: String, picture: Pictogram, words: String, modifier: Modifier, wordsColour: Color = Ink.dim, tone: Tone = Tone.Plain, first: Boolean = false,
                 onPress: () -> Unit) {
    val held = remember { mutableStateOf(false) }
    Column(
        modifier.drawBehind {
            drawRect(Ink.key)
            if (held.value) drawRect(Ink.held)
            // The first cell has the screen's edge at its left; each of the others has the line between it and the one before.
            if (!first) hair(start = true)
            if (tone == Tone.Flown) accent(Ink.magenta)
        }.tap(true, held, onTap = onPress).padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.SpaceBetween,
    ) {
        Box(Modifier.size(30.dp, 26.dp).drawBehind { pictogram(picture, if (tone == Tone.Flown) Ink.magenta else Ink.ink.copy(alpha = .85f)) })
        Column {
            Say(name, 19, Ink.ink)
            // Two lines' room, so the names line up whether the words take one or two.
            Box(Modifier.height(33.dp)) { Say(words, 13, wordsColour, Running, lines = 2) }
        }
    }
}
