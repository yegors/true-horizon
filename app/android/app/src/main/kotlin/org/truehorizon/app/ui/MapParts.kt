package org.truehorizon.app.ui

import android.graphics.Paint
import android.graphics.Typeface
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
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.truehorizon.app.Page
import org.truehorizon.app.Session
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.GlideFlag
import org.truehorizon.app.link.Valid
import org.truehorizon.app.nat.Native
import kotlin.math.cos
import kotlin.math.sin

/**
 * The parts that sit on the map: its own small controls (the compass that turns it, the key that
 * brings it back to the aircraft), the card of a place touched on it, with the panel's own
 * commands for that place, and the card of the airspace over a place.
 */

/** A place on the map the pilot touched. `kind` is the panel's: 0 a point, 1 an aerodrome, 2 a navaid, 3 a waypoint. */
class MapPlace(val kind: Int, val ident: String, val name: String, val latitude: Double, val longitude: Double,
               val elevationFt: Int?, val runwayHundredsFt: Int = 0) {
    val kindWords: String get() = when (kind) { 1 -> "Airport"; 2 -> "Navaid"; 3 -> "Waypoint"; else -> "Point" }

    companion object {
        /**
         * A point the panel named (a waypoint of the plan, a fix of the approach), as the panel's
         * database has it: the same name within 2 NM, as the panel itself would take it. A plain
         * point when the database has none.
         */
        fun named(ident: String, latitude: Double, longitude: Double): MapPlace {
            for (line in Native.search(ident, true, latitude, longitude).lineSequence()) {
                val f = line.split('\t')
                if (f.size < 6 || f[1] != ident) continue
                val lat = f[3].toDoubleOrNull() ?: continue; val lon = f[4].toDoubleOrNull() ?: continue
                if (distanceNm(lat, lon, latitude, longitude) > 2) continue
                return MapPlace(f[0].toIntOrNull() ?: 0, ident, f[2].trim(), lat, lon, f[5].toIntOrNull())
            }
            return MapPlace(0, ident, "", latitude, longitude, null)
        }
    }
}

/** The map asks the approaches page to open on an airport. Taken once, by the page as it opens. */
object MapAsk {
    var approachesFor: String? = null
    fun take(): String? = approachesFor.also { approachesFor = null }
}

/** The map's own control: a key of the Kit's look, a square cell in its own hairline, on a darker backing so it reads over bright ground. Acts when the finger lifts. */
@Composable
fun MapControl(modifier: Modifier = Modifier, tone: Tone = Tone.Plain, onTap: () -> Unit, content: @Composable () -> Unit) {
    val held = remember { mutableStateOf(false) }
    Box(modifier.background(Ink.map.copy(alpha = .6f), Corner).keyLook(tone, held = held.value).tap(held = held, onTap = onTap),
        contentAlignment = Alignment.Center) { content() }
}

/**
 * The compass: north's arrow, turned as the map is. Touching it turns the map track up or north up;
 * the word under it says which.
 */
@Composable
fun MapCompass(up: Float, northUp: Boolean, modifier: Modifier = Modifier, onTap: () -> Unit) {
    val density = LocalDensity.current.density
    val letter = remember(density) {
        Paint(Paint.ANTI_ALIAS_FLAG).apply {
            typeface = Typeface.createFromAsset(Session.context.assets, "fonts/BarlowSemiCondensed-SemiBold.ttf")
            textSize = 11 * density; color = Ink.ink.toArgb(); textAlign = Paint.Align.CENTER
        }
    }
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        MapControl(Modifier.size(48.dp), onTap = onTap) {
            Canvas(Modifier.fillMaxSize()) {
                val c = center
                // The needle, its north half white, and N beyond its tip, upright.
                rotate(-up, c) {
                    val r = 10.dp.toPx()
                    val north = Path().apply { moveTo(c.x, c.y - r); lineTo(c.x + .42f * r, c.y); lineTo(c.x - .42f * r, c.y); close() }
                    val south = Path().apply { moveTo(c.x, c.y + r); lineTo(c.x + .42f * r, c.y); lineTo(c.x - .42f * r, c.y); close() }
                    drawPath(north, Ink.ink)
                    drawPath(south, Ink.dim, style = Stroke(1.dp.toPx()))
                }
                val a = Math.toRadians(-up.toDouble())
                val d = 16.5f.dp.toPx()
                drawContext.canvas.nativeCanvas.drawText("N", c.x + d * sin(a).toFloat(), c.y - d * cos(a).toFloat() + 4 * density, letter)
            }
        }
        Spacer(Modifier.height(3.dp))
        Box(Modifier.background(Ink.map.copy(alpha = .6f), Corner).padding(horizontal = 4.dp)) {
            Label(if (northUp) "North up" else "Track up", color = Ink.ice)
        }
    }
}

/**
 * Back to the aircraft: shown only while the pilot has moved the map away from it. A plain key: it
 * is something to do, not something chosen, so it is not ice blue.
 */
@Composable
fun MapRecentre(modifier: Modifier = Modifier, onTap: () -> Unit) {
    MapControl(modifier.height(48.dp), onTap = onTap) {
        Row(Modifier.padding(start = 10.dp, end = 14.dp), verticalAlignment = Alignment.CenterVertically) {
            Canvas(Modifier.size(22.dp)) {
                val c = center; val r = size.minDimension / 2
                drawCircle(Ink.ink, r * .62f, c, style = Stroke(1.6f.dp.toPx()))
                drawCircle(Ink.ink, r * .2f, c)
                for (a in 0 until 4) rotate(a * 90f, c) { drawLine(Ink.ink, Offset(c.x, c.y - r), Offset(c.x, c.y - r * .62f), 1.6f.dp.toPx()) }
            }
            Spacer(Modifier.width(8.dp))
            Say("Re-centre", 16, Ink.ink)
        }
    }
}

/**
 * The card of a place touched on the map, a small sheet of cells in an ice-blue line: what it is,
 * how far and which way from the aircraft, how high, and across its foot what the panel can do with it. Direct-to sends the panel's own command, as the
 * Direct-to page does; an airport with approaches in the app opens them; while a glide is declared,
 * an airport can be glided to instead.
 */
@Composable
fun MapCard(place: MapPlace, modifier: Modifier = Modifier, onClose: () -> Unit) {
    beat()
    var approaches by remember(place) { mutableStateOf(false) }
    LaunchedEffect(place) {
        if (place.kind == 1) approaches = withContext(Dispatchers.Default) { Native.approaches(place.ident).isNotEmpty() }
    }
    // A glide the panel holds in this connection: one from before the link was lost offers nothing.
    val gliding = ready() && Session.haveGlide && has(Session.glide.flags, GlideFlag.Active) && place.kind == 1
    Column(modifier.width(352.dp).glow(Ink.ice.copy(alpha = .18f)).pane(Ink.card, Ink.ice.copy(alpha = .45f))) {
        Row(Modifier.fillMaxWidth().height(60.dp).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f).padding(horizontal = 16.dp)) {
                Row(verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    Say(if (place.kind == 0 && place.ident.isEmpty()) "Point" else place.ident, 24, Ink.ice, Numbers)
                    if (place.kind != 0 || place.ident.isNotEmpty()) Tag(place.kindWords, modifier = Modifier.padding(bottom = 5.dp))
                }
                val second = if (place.kind == 0 && place.name.isEmpty()) latLon(place.latitude, place.longitude) else place.name
                if (second.isNotEmpty()) Say(second, 14, Ink.dim, Running)
            }
            Cells(Modifier.fillMaxHeight(), frame = false) { GlyphKey(Glyph.Close, size = 52.dp, onPress = onClose) }
        }
        // What the place is, as cells of one row.
        FactRow(height = 50.dp) {
            var first = true
            @Composable fun cell(label: String, value: String) {
                FactCell(label, value, Modifier.weight(1f).padding(horizontal = 0.dp), size = 17, first = first, pad = 10.dp)
                first = false
            }
            if (havePlace()) {
                val lat = placeLatitude(); val lon = placeLongitude()
                cell("Distance", miles(distanceNm(lat, lon, place.latitude, place.longitude)))
                cell("Bearing", bearing(bearingTrue(lat, lon, place.latitude, place.longitude)))
            }
            val elevation = place.elevationFt
            if (elevation != null) cell(if (place.kind == 0) "Ground" else "Elevation", feet(elevation.toFloat()))
            if (place.kind == 1 && place.runwayHundredsFt > 0) cell("Runway", feet(place.runwayHundredsFt * 100f))
        }
        if (gliding) {
            // The field glided to, the best one and the ones offered: wherever the panel has judged this field,
            // in the figure the Emergency page shows for it (glideSpare).
            val g = Session.glide
            val judged = (listOf(g.to[0], g.best[0]) + g.offers.take(g.offerCount.coerceIn(0, g.offers.size)))
                .firstOrNull { it.ident.isNotEmpty() && it.ident == place.ident && it.spareFt.isFinite() }
            if (judged != null) {
                val (feet, words) = glideSpare(judged.spareFt)
                Box(Modifier.fillMaxWidth().height(34.dp).lines(bottom = true).padding(horizontal = 16.dp), contentAlignment = Alignment.CenterStart) {
                    Say("$feet $words gliding there", 15, if (judged.spareFt >= 0) Ink.green else Ink.amber, Numbers)
                }
            }
        }
        Cells(Modifier.fillMaxWidth().height(56.dp), frame = false) {
            val direct = if (place.kind == 0) "Direct to this point" else "Direct-to"
            if (gliding) Key("Glide to", Modifier.weight(1f), minWidth = 0.dp, main = true) {
                Session.send(Cmd.GlideTo, latitude = place.latitude, longitude = place.longitude, text = place.ident)
                onClose()
            }
            Key(direct, Modifier.weight(1f), minWidth = 0.dp, main = !gliding) {
                Session.send(Cmd.DirectTo, a = place.kind, latitude = place.latitude, longitude = place.longitude, text = place.ident)
                onClose()
            }
            // In a glide the approaches wait: two keys, the glide first.
            if (approaches && !gliding) Key("Approaches", Modifier.weight(1f), minWidth = 0.dp) {
                MapAsk.approachesFor = place.ident
                onClose()
                Session.open(Page.Approaches)
            }
        }
    }
}

/**
 * The airspace over a place the pilot touched, clear of any aerodrome or fix: lowest first, as
 * AirspaceSet.at gives them. With it the store's first day and the day it expires (yyyymmdd).
 */
class AirPick(val latitude: Int, val longitude: Int, val volumes: List<AirVolume>, val effective: Int, val expires: Int)

/** A limit as a card writes it: "2,500 ft", "FL180", "Surface", "Unlimited". */
private fun limitWords(v: AirVolume, ceiling: Boolean): String = v.limitFeet(ceiling).replaceFirstChar { it.uppercase() }

/** Where the aircraft is by an airspace, as one line: "You are 1,200 ft below it", "Its edge 2.3 NM". Empty without a position. */
private fun whereLine(v: AirVolume): String {
    if (!havePlace()) return ""
    val f = Session.flight
    val (name, words) = airspaceWhere(v, (placeLatitude() * 1e6).toInt(), (placeLongitude() * 1e6).toInt(),
        if (has(f.valid, Valid.Altitude)) f.altFt else Float.NaN)
    return name + " " + if (name == "You are") words.replaceFirstChar { it.lowercase() } else words
}

/**
 * The card of the airspace over a place touched on the map, in the look of a place's card: what the
 * panel's own sheet says of an airspace (AirspaceMap.h). One airspace has the whole card: its name
 * and kind, floor, ceiling and frequency as cells, where the aircraft is by it, and its hours when
 * it is part time. Several stacked over the place are a list, lowest first, each with its ceiling
 * over its floor as a chart prints them. Its foot says what the data is and is not: published
 * limits and their date, or in amber that the store has expired (`today` is the GPS date as
 * yyyymmdd, 0 when there is none). There is nothing to command: an airspace is only read.
 */
@Composable
fun AirspaceCard(pick: AirPick, today: Int, modifier: Modifier = Modifier, onClose: () -> Unit) {
    beat()
    val one = pick.volumes.singleOrNull()
    Column(modifier.width(352.dp).glow(Ink.ice.copy(alpha = .18f)).pane(Ink.card, Ink.ice.copy(alpha = .45f))) {
        Row(Modifier.fillMaxWidth().height(56.dp).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f).padding(horizontal = 16.dp)) {
                Row(verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    Say(one?.title ?: "Airspace here", 22, Ink.ice, Numbers, Modifier.weight(1f, fill = false))
                    Tag(if (one != null) one.kindWords else "${pick.volumes.size} · lowest first", modifier = Modifier.padding(bottom = 4.dp))
                }
                val second = if (one == null) "" else listOf(one.partWords, one.second).filter { it.isNotEmpty() }.joinToString(" · ")
                if (second.isNotEmpty()) Say(second, 13, Ink.dim, Running)
            }
            Cells(Modifier.fillMaxHeight(), frame = false) { GlyphKey(Glyph.Close, size = 52.dp, onPress = onClose) }
        }
        if (one != null) {
            FactRow(height = 50.dp) {
                FactCell("Floor", limitWords(one, false), Modifier.weight(1f), size = 17, first = true, pad = 10.dp)
                FactCell("Ceiling", limitWords(one, true), Modifier.weight(1f), size = 17, pad = 10.dp)
                if (one.frequencyKhz != 0) FactCell(one.frequencyWords, megahertz(one.frequencyKhz), Modifier.weight(1f), size = 17, pad = 10.dp)
            }
            val where = whereLine(one)
            val hours = if (one.times.isNotEmpty()) one.times else if (one.partTime) "Part time" else ""
            for (line in listOf(where, hours)) if (line.isNotEmpty()) {
                Box(Modifier.fillMaxWidth().height(30.dp).lines(bottom = true).padding(horizontal = 16.dp), contentAlignment = Alignment.CenterStart) {
                    Say(line, 14, Ink.ink, Running)
                }
            }
        } else {
            // Two rows show and the rest scroll: the card must fit over a phone's map with the profile open under it.
            ScrollColumn(Modifier.fillMaxWidth().heightIn(max = 100.dp)) {
                for (v in pick.volumes) {
                    Row(Modifier.fillMaxWidth().height(50.dp).lines(bottom = true).padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                Say(v.title, 16, Ink.ink, Numbers, Modifier.weight(1f, fill = false))
                                Tag(v.kindWords)
                            }
                            val under = whereLine(v).ifEmpty { v.second }
                            if (under.isNotEmpty()) Say(under, 12, Ink.dim, Running)
                        }
                        Spacer(Modifier.width(12.dp))
                        // Ceiling over floor, as the map's label and a chart have them.
                        Column(horizontalAlignment = Alignment.End) {
                            Say(limitWords(v, true), 14, Ink.ink, Numbers)
                            Spacer(Modifier.width(56.dp).height(1.dp).background(Ink.line))
                            Say(limitWords(v, false), 14, Ink.ink, Numbers)
                        }
                    }
                }
            }
        }
        val expired = airspaceExpired(today, pick.expires)
        // Two short lines: one long one was cut at the card's edge.
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
            Say(if (expired) "Expired ${airspaceDay(pick.expires)}" else "Published limits, ${airspaceDay(pick.effective)}", 12, if (expired) Ink.amber else Ink.dim, Running)
            Say("No NOTAMs or temporary restrictions", 12, Ink.dim, Running)
        }
    }
}
