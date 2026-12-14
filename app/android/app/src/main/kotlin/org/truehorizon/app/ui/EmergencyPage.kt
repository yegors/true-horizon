package org.truehorizon.app.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.items
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import org.truehorizon.app.Page
import org.truehorizon.app.Session
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.GlideField
import org.truehorizon.app.link.GlideFlag
import org.truehorizon.app.link.Valid
import java.util.Locale
import kotlin.math.roundToInt

/**
 * Engine out. At the left the speed to fly, from the aircraft's profile on the panel, over its
 * facts; across one line from it the fields the panel's glide reaches, a row each with the height
 * to spare over it as the panel worked it out, and first the field being glided to, with the
 * magenta bar. Touching a field tells the panel to glide to it.
 */
@Composable
fun EmergencyPage() {
    beat()
    val wide = wideScreen()
    val ready = ready()
    val g = Session.glide
    // Only a glide message held in this connection counts: one from before the link was lost is not shown as now.
    val have = ready && Session.haveGlide
    val active = have && has(g.flags, GlideFlag.Active)
    // The fields to offer: the best first, then the others, without the one being flown to.
    val fields = ArrayList<GlideField>()
    if (have && has(g.flags, GlideFlag.Known)) {
        val flownTo = if (active) g.to[0].ident else ""
        if (has(g.flags, GlideFlag.AnyField) && g.best[0].ident.isNotEmpty() && g.best[0].ident != flownTo) fields.add(g.best[0])
        for (i in 0 until g.offerCount.coerceAtMost(g.offers.size)) {
            val f = g.offers[i]
            if (f.ident.isNotEmpty() && f.ident != flownTo && fields.none { it.ident == f.ident }) fields.add(f)
        }
    }

    PageFrame("Emergency", if (ready) "Engine out" else "", actions = {
        if (active) ConfirmKey("End glide", "Confirm end") { Session.send(Cmd.EndGlide) }
    }) {
        beat()
        if (!ready) { Waiting(); return@PageFrame }
        Row(Modifier.fillMaxSize()) {
            ScrollColumn(Modifier.width(if (wide) 340.dp else 236.dp).fillMaxHeight()) { Speeds(wide) }
            Column(Modifier.weight(1f).fillMaxHeight().lines(start = true)) { Fields(fields, have, active) }
        }
    }
}

/** The speed to fly and the glide it gives: only what the panel's aircraft profile says. */
@Composable
private fun ColumnScope.Speeds(wide: Boolean) {
    beat()
    val flight = Session.flight
    val g = Session.glide
    val profile = Session.status.profile
    val have = readyStatus()
    val glideKt = if (have && profile[3] > 0) profile[3] else Float.NaN
    val ratio = if (have && profile[4] > 0) profile[4] else Float.NaN
    Column(Modifier.fillMaxWidth().lines(bottom = true).padding(start = 16.dp, end = 16.dp, top = 8.dp)) {
        Heading("Best glide")
        Row(verticalAlignment = Alignment.Bottom) {
            Say(if (glideKt.isFinite()) glideKt.roundToInt().toString() else DASH, if (wide) 56 else 48, if (glideKt.isFinite()) Ink.gold else Ink.faint, Numbers)
            Spacer(Modifier.width(8.dp))
            Say("kt", 19, Ink.dim, Numbers, Modifier.padding(bottom = 8.dp))
        }
    }
    val onSpeed = Session.haveGlide && has(g.flags, GlideFlag.OnSpeed)
    Fact("Indicated", if (has(flight.valid, Valid.Ias)) knots(flight.iasKt) + (if (onSpeed) " · on speed" else "") else DASH, color = if (onSpeed) Ink.green else Ink.ink)
    Fact("Glide ratio", if (ratio.isFinite()) String.format(Locale.US, "%.1f : 1", ratio) else DASH)
    Fact("Squawk", "7700")
    Fact("Guard", "121.5 MHz")
}

private fun where(f: GlideField): String = "${miles(f.nm)} · ${bearing(f.bearing)}"

@Composable
private fun ColumnScope.Fields(fields: List<GlideField>, have: Boolean, active: Boolean) {
    beat()
    val g = Session.glide
    val known = have && has(g.flags, GlideFlag.Known)
    val reach = known && has(g.flags, GlideFlag.InReach)
    val any = known && has(g.flags, GlideFlag.AnyField)
    HeadingRow(when {
        !known -> "Fields"
        active -> "Gliding to"
        reach -> "Fields in reach"
        any -> "No field in reach · glide toward"
        // With no field at all the body says so, once.
        else -> "Fields"
    }, color = if (known && !active && !reach && any) Ink.amber else Ink.dim, more = if (!active && fields.isNotEmpty()) "Touch one to glide to it" else "")
    if (!known) {
        Waiting("A glide needs a position and an altitude", "The panel has not worked one out yet")
        return
    }
    if (active) {
        // The field being glided to: in magenta, as the display has it, with the panel's word on it.
        val to = g.to[0]
        val (feet, words) = glideSpare(to.spareFt)
        val judged = has(g.flags, GlideFlag.Judged) && to.spareFt.isFinite()
        Row(Modifier.fillMaxWidth().height(62.dp).rowLook(Tone.Flown).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Say(to.ident.ifEmpty { DASH }, 22, Ink.magenta, Numbers)
                Say(where(to), 13, Ink.ink, Numbers)
            }
            Column(horizontalAlignment = Alignment.End) {
                Say(if (judged) feet else DASH, 20, if (!judged) Ink.faint else if (to.spareFt >= 0) Ink.green else Ink.amber, Numbers)
                if (judged) Say(words, 13, if (to.spareFt >= 0) Ink.dim else Ink.amber, Numbers)
            }
        }
        if (g.notice.isNotEmpty() && g.noticeAge < 65535) {
            Row(Modifier.fillMaxWidth().height(36.dp).lines(bottom = true).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                Say(g.notice, 15, if (has(g.flags, GlideFlag.NoticeCaution)) Ink.amber else Ink.ink, Running)
            }
        }
        if (fields.isNotEmpty()) HeadingRow("Or another")
    }
    if (!active && fields.isEmpty()) { Waiting("No field near"); return }
    ScrollList(Modifier.weight(1f).fillMaxWidth()) {
        items(fields) { f ->
            val (feet, words) = glideSpare(f.spareFt)
            val best = !active && f.ident == g.best[0].ident
            Entry(f.ident, (if (best) "Best field · " else "") + where(f), right = feet, rightDetail = words,
                rightColor = if (!f.spareFt.isFinite()) Ink.faint else if (f.spareFt >= 0) Ink.green else Ink.amber) {
                Session.send(Cmd.GlideTo, latitude = f.latitude * 1e-7, longitude = f.longitude * 1e-7, text = f.ident)
                Session.open(Page.Flight)
            }
        }
    }
}
