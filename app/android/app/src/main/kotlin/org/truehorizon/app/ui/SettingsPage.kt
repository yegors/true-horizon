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
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import android.app.Activity
import org.truehorizon.app.device.Pinning
import org.truehorizon.app.Instruments
import org.truehorizon.app.Page
import org.truehorizon.app.Session
import org.truehorizon.app.link.AirTemp
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.PlaceSource
import org.truehorizon.app.link.Setting
import org.truehorizon.app.link.State
import org.truehorizon.app.link.Valid
import org.truehorizon.app.link.WordsFlag
import java.util.Locale
import kotlin.math.abs

private val sections = listOf("Display", "Panel", "GPS", "Link", "Data", "About")
/** The GPS section: the bar's GPS block on the flight display opens Settings here. */
private const val GPS = 2

/**
 * Settings. Display is the app's own; Panel changes the panel's settings through its commands and
 * shows what it reports about itself; GPS is the panel's position and how it has it; Link is how well the two are talking; Data is the owner's
 * packs; About says what this is and whose work it stands on. The sections are a rail at the left, with one line between it and the
 * section; a section is rows of one height, each with its line, a setting's keys the cells at the
 * row's right, in a column as wide on every row. Each section scrolls on its own.
 */
@Composable
fun SettingsPage() {
    val wide = wideScreen()
    // Opened from the GPS block on the flight display's bar: at GPS, as the panel's opens its Systems page at the GPS.
    // Else where it was left: Session keeps the section while a page opened from here (Pair, from Link) is on
    // top, and starts it at the first again when Settings is opened afresh.
    var section by remember { mutableIntStateOf(if (Instruments.Gutters.gpsAsked) GPS else Session.settingsSection.coerceIn(0, sections.size - 1)) }
    SideEffect { Instruments.Gutters.gpsAsked = false; Session.settingsSection = section }
    PageFrame("Settings") {
        Row(Modifier.fillMaxSize()) {
            Rail(sections, section, Modifier.width(if (wide) 200.dp else 150.dp).fillMaxHeight()) { section = it }
            Column(Modifier.weight(1f).fillMaxHeight().lines(start = true)) {
                when (section) {
                    0 -> Display()
                    1 -> Panel(wide)
                    GPS -> Gps()
                    3 -> Link()
                    4 -> ScrollColumn(Modifier.fillMaxSize()) { ImportSection() }
                    else -> About(wide)
                }
            }
        }
    }
}

// ---- Display --------------------------------------------------------------------------------
@Composable
private fun ColumnScope.Display() {
    ScrollColumn(Modifier.fillMaxSize()) {
        SettingRow("Night display", "Dimmer, for a dark cockpit") {
            Selector(listOf("Off", "On"), if (Session.nightDisplay) 1 else 0) { Session.nightDisplay = it == 1; Session.keep() }
        }
        SettingRow("Picture", when (Session.pictureHeld) { 1 -> "Lighter for now: the phone is hot"; 2 -> "Lighter for now, to keep the display smooth"; else -> "Low saves the battery" }) {
            Selector(listOf("Low", "Balanced", "Sharp"), Session.quality.coerceIn(0, 2)) { Session.quality = it; Session.keep() }
        }
        SettingRow("Delay from the panel", "Shown on the flight display") {
            Selector(listOf("Off", "On"), if (Session.showLatency) 1 else 0) { Session.showLatency = it == 1; Session.keep() }
        }
        // Pinning keeps a stray touch from leaving the app in flight. The phone asks before it pins.
        val activity = LocalContext.current as? Activity
        beat()
        val pinned = activity != null && Pinning.active(activity)
        SettingRow("Keep the app on screen", if (pinned) "Pinned: the phone says how to let go" else "Pins it, so a touch cannot leave it") {
            Selector(listOf("Off", "On"), if (pinned) 1 else 0) { if (activity != null) { if (it == 1) Pinning.offer(activity) else Pinning.stop(activity) } }
        }
    }
}

// ---- Panel ----------------------------------------------------------------------------------
@Composable
private fun ColumnScope.Panel(wide: Boolean) {
    beat()
    if (!readyStatus()) { Waiting(); return }
    val status = Session.status
    val flight = Session.flight
    // Taps faster than the panel's answers still each move the setting one step.
    var asked by remember { mutableIntStateOf(0) }
    var askedAt by remember { mutableLongStateOf(0L) }
    // In the air the keys only step the figure and a row under them sends it, as on the flight display's sheet: a
    // touch that was not meant never moves the altitude being flown by. Leaving the page drops what was not sent.
    var pending by remember { mutableIntStateOf(0) }
    val flying = has(flight.state, State.Flying)
    if (!flying && pending != 0) pending = 0
    fun baro(step: Int) {
        if (flying) { pending = ((if (pending != 0) pending else flight.baro) + step).coerceIn(2500, 3500); return }
        val from = if (asked != 0 && Session.link.now() - askedAt < 1500) asked else flight.baro
        asked = from + step
        askedAt = Session.link.now()
        Session.send(Cmd.SetBaro, a = asked)
    }
    val settings: @Composable () -> Unit = {
        val auto = has(status.settings, Setting.AutoBrightness)
        SettingRow("Brightness", "${status.brightness} %" + if (auto) " · auto" else "") {
            Key("Auto", tone = if (auto) Tone.Selected else Tone.Plain, minWidth = 0.dp) { Session.send(Cmd.Brightness, a = 0) }
            GlyphKey(Glyph.Minus, size = 64.dp) { Session.send(Cmd.Brightness, a = -1) }
            GlyphKey(Glyph.Plus, size = 64.dp) { Session.send(Cmd.Brightness, a = 1) }
        }
        SettingRow("Alert volume") {  // The panel's words for it (Settings, Flight).
            Selector(listOf("Off", "Low", "Mid", "High"), status.soundLevel.coerceIn(0, 3)) { Session.send(Cmd.Sound, a = it) }
        }
        SettingRow("Altimeter setting", "inHg · hold a key to step on") {
            GlyphKey(Glyph.Minus, size = 64.dp, repeat = true) { baro(-1) }
            ValueCell(inHg(if (pending != 0) pending else if (asked != 0 && Session.link.now() - askedAt < 1500) asked else flight.baro),
                color = if (pending != 0) Ink.amber else Ink.ink)
            GlyphKey(Glyph.Plus, size = 64.dp, repeat = true) { baro(1) }
        }
        if (pending != 0) SettingRow("Not set yet", "The panel still has ${inHg(flight.baro)}") {
            Key("Cancel") { pending = 0 }
            Key("Set ${inHg(pending)}", tone = Tone.Caution) { asked = pending; askedAt = Session.link.now(); Session.send(Cmd.SetBaro, a = pending); pending = 0 }
        }
        // The panel's own advice, when its GPS altitude and its altimeter disagree: a row of its own, so the keys above never move.
        if (has(flight.state, State.BaroAdvised) && flight.baroSuggested != 0) SettingRow("From GPS altitude", "The panel suggests ${inHg(flight.baroSuggested)}") {
            if (flying) ConfirmKey("Set ${inHg(flight.baroSuggested)}", "Confirm set") { asked = 0; pending = 0; Session.send(Cmd.SetBaro, a = flight.baroSuggested) }
            else Key("Set ${inHg(flight.baroSuggested)}") { asked = 0; Session.send(Cmd.SetBaro, a = flight.baroSuggested) }
        }
    }
    // What the panel says of itself: cells two to a row.
    val facts: @Composable () -> Unit = {
        val fresh = has(status.settings, Setting.PodFresh)
        val paired = has(status.settings, Setting.PodPaired)
        val half = Modifier.weight(1f)
        FactRow {
            FactCell("Panel", status.panelId.ifEmpty { DASH }, half, first = true)
            FactCell("Aircraft", status.aircraftName.ifEmpty { DASH }, half)
        }
        FactRow {
            FactCell("Software built", status.firmware.trim().replace(Regex("\\s+"), " ").ifEmpty { DASH }, half, first = true)
            FactCell("Pod", status.podWord.ifEmpty { DASH } + if (paired && status.podId.isNotEmpty()) " · ${status.podId}" else "", half,
                color = if (fresh) Ink.green else if (paired) Ink.amber else Ink.ink)
        }
        // The outside air, from the pod's SHT41 or, in amber, what stands in for it (the panel's AirTempFeed).
        FactRow {
            val air = flight.airTemp
            val known = has(flight.valid, Valid.OutsideAir)
            val standIn = known && air and AirTemp.Sht41 == 0
            FactCell("Outside air", if (known) celsius(flight.outsideAirC10) + " · " + airTempFrom(air) else DASH, half,
                color = if (standIn) Ink.amber else Ink.ink, first = true)
            FactCell("Humidity", if (has(flight.valid, Valid.Humidity)) "${flight.humidity} %" else DASH, half)
        }
        FactRow {
            FactCell("Airports as of", status.navdataDate.ifEmpty { DASH }, half, first = true)
            FactCell("Approaches, cycle", if (has(status.settings, Setting.Approaches)) status.approachCycle.ifEmpty { DASH } else "None on the card", half)
        }
        // What it has to say is on the panel's own Blackbox page; the link carries only that there is something.
        if (Session.haveWords && has(Session.words.flags, WordsFlag.Recorder)) FactRow {
            FactCell("Blackbox", "Needs a look: Settings, Blackbox on the panel", half, color = Ink.amber, first = true, words = true)
        }
    }
    if (wide) Row(Modifier.fillMaxSize()) {
        ScrollColumn(Modifier.weight(1.2f).fillMaxHeight()) { settings() }
        ScrollColumn(Modifier.weight(1f).fillMaxHeight().lines(start = true)) { facts() }
    } else ScrollColumn(Modifier.fillMaxSize()) {
        settings()
        HeadingRow("The panel")
        facts()
    }
}

/** A temperature in tenths of a degree, to a tenth, with a true minus. */
private fun celsius(tenths: Int): String =
    (if (tenths < 0) "−" else "") + String.format(Locale.US, "%.1f °C", abs(tenths) / 10f)

/** Where the panel's outside air is from, as its Sensor pod page says it, capitals and all. */
private fun airTempFrom(bits: Int): String {
    val corrected = if (bits and AirTemp.Corrected != 0) ", corrected" else ""
    return when {
        bits and AirTemp.Sht41 != 0 -> "SHT41"
        bits and AirTemp.PodBox != 0 -> "Pod box$corrected"
        bits and AirTemp.Cabin != 0 -> "Cabin$corrected"
        else -> "Nothing"
    }
}

// ---- GPS ------------------------------------------------------------------------------------
/**
 * The panel's position and how it has it, from what the link carries: the panel's own words for it, the fix
 * and its satellites, where the position is from, where it is, and the track, groundspeed and height the
 * receiver gives. The sky plot is on the panel's own Systems page; the link does not carry it.
 */
@Composable
private fun ColumnScope.Gps() {
    beat()
    if (!ready()) { Waiting(); return }
    val f = Session.flight
    val nav = Session.nav
    val half = Modifier.weight(1f)
    val fix = has(f.valid, Valid.Position)
    val place = has(f.valid, Valid.Place)
    ScrollColumn(Modifier.fillMaxSize()) {
        val words = if (Session.haveNav) nav.positionLine else ""
        val detail = if (Session.haveNav) nav.positionDetail else ""
        FactRow {
            FactCell("Position", words.ifEmpty { if (fix) "GPS" else DASH }, half, more = detail, first = true,
                color = if (f.placeSource == PlaceSource.Fix) Ink.ink else Ink.amber)
            // Less than a 3D fix is a caution, no fix as much as a 2D one.
            FactCell("Fix", when (f.fixType) { 3 -> "3D"; 2 -> "2D"; else -> "None" } + " · ${f.satellites} satellites", half,
                color = if (f.fixType >= 3) Ink.green else Ink.amber)
        }
        FactRow {
            FactCell("From", when (f.placeSource) {
                PlaceSource.Fix -> "A GPS fix"
                PlaceSource.Last -> "The last position"
                PlaceSource.DeadReckoning -> "Dead reckoning" + if (f.placeUncertaintyNm.isFinite()) " · ±" + String.format(Locale.US, "%.1f NM", f.placeUncertaintyNm) else ""
                else -> "Nowhere yet"
            }, half, first = true, words = true)
            FactCell("Where", if (place) latLon(f.placeLatitude * 1e-7, f.placeLongitude * 1e-7) else DASH, half)
        }
        FactRow {
            // The same figure in the same north as the position's own line and the map: one rule for a bearing (bearing()).
            FactCell("Track", if (has(f.valid, Valid.Track)) bearing(f.track) else DASH, half, first = true)
            FactCell("Groundspeed", if (has(f.valid, Valid.Gs) && f.gsKt.isFinite()) knots(f.gsKt) else DASH, half)
        }
        FactRow {
            FactCell("GPS altitude", if (has(f.valid, Valid.GpsAltitude) && f.gpsAltFt.isFinite()) feet(f.gpsAltFt) else DASH, half, first = true)
            FactCell("Last message", if (f.ageGps == 65535) "Never" else if (f.ageGps < 1000) "Now" else String.format(Locale.US, "%.0f s ago", f.ageGps / 1000f), half,
                color = if (f.ageGps in 3000..65534) Ink.amber else Ink.ink)
        }
        FactRow {
            FactCell("Time", if (has(f.valid, Valid.Clock)) String.format(Locale.US, "%04d-%02d-%02d  %02d:%02d:%02dZ", f.year, f.month, f.day, f.hour, f.minute, f.second) else DASH, half, first = true)
            FactCell("Variation", if (Session.haveNav && nav.variation.isFinite()) String.format(Locale.US, "%.1f° %s", abs(nav.variation), if (nav.variation >= 0) "E" else "W") else DASH, half)
        }
    }
}

// ---- Link -----------------------------------------------------------------------------------
@Composable
private fun ColumnScope.Link() {
    beat()
    val link = Session.link
    val up = ready()
    val status = Session.status
    val half = Modifier.weight(1f)
    ScrollColumn(Modifier.fillMaxSize()) {
        FactRow {
            FactCell("Link", linkWords(), half, color = if (up) Ink.green else Ink.ink, first = true)
            FactCell("Round trip", if (up) "${link.rttMs} ms · best ${link.bestRttMs} ms" else DASH, half)
        }
        FactRow {
            FactCell("Messages a second", if (up) link.flightsPerSecond.toString() else DASH, half, first = true)
            FactCell("Lost in the last minute", if (up) link.lostInLastMinute.toString() else DASH, half)
        }
        FactRow {
            FactCell("Longest gap, last ten seconds", if (up) "${link.longestGapMs} ms" else DASH, half, first = true)
            FactCell("Panel draws", if (readyStatus() && status.frameRate10 > 0) String.format(Locale.US, "%.1f frames a second", status.frameRate10 / 10f) else DASH, half)
        }
        FactRow {
            FactCell("Panel free memory", if (readyStatus() && status.internalFreeKb > 0) String.format(Locale.US, "%,d KB", status.internalFreeKb) else DASH, half, first = true)
            FactCell("Paired with", Session.pairing?.panelId?.let { "Panel $it" } ?: "None", half)
        }
        // What came in and was not believed: amber, because on the owner's own network there should be none.
        FactRow {
            FactCell("Not signed by the panel", link.badTags.toString(), half, color = if (link.badTags > 0) Ink.amber else Ink.ink, first = true)
            FactCell("Late or repeated", link.outOfTurn.toString(), half)
        }
        // One line, so this row is as high as the others.
        SettingRow("Pairing", "Scan the code on the panel") {
            Key("Pair with a panel", minWidth = 200.dp) { Session.open(Page.Pair) }
        }
    }
}

// ---- About ----------------------------------------------------------------------------------
/** Whose work the app stands on, in the words docs/reference/attributions.md asks for. */
private val credits = listOf(
    "Terrain" to "Copernicus DEM GLO-90 © DLR e.V. 2010–2014 and © Airbus Defence and Space GmbH 2014–2018, provided under COPERNICUS by the European Union and ESA.",
    "Airports and runways" to "OurAirports, public domain.",
    "Approaches, fixes, obstacles and airspace" to "FAA CIFP and other data of the US Federal Aviation Administration, public domain. Airspace data: FAA Aeronautical Information Services.",
    "Your own packs" to "Where a pack you brought in holds them: airspace data from openAIP (www.openaip.net), CC BY-NC 4.0; Canadian plates and airspace © NAV CANADA. For your own use, not to be passed on.",
    "Magnetic model" to "World Magnetic Model, NOAA NCEI and the British Geological Survey, public domain.",
    "Drawing" to "Filament, Google. Apache License 2.0.",
    "Reading the pairing code" to "ZXing, Apache License 2.0. AndroidX and CameraX, Apache License 2.0.",
    "Typeface" to "Barlow and Barlow Semi Condensed, Jeremy Tribby and the Barlow Project Authors. SIL Open Font License 1.1.",
)

@Composable
private fun ColumnScope.About(wide: Boolean) {
    val version = remember {
        try { Session.context.packageManager.getPackageInfo(Session.context.packageName, 0).versionName ?: "" } catch (_: Exception) { "" }
    }
    val intro: @Composable () -> Unit = {
        HeadingRow("True Horizon for Android", more = if (version.isEmpty()) "" else "Version $version", moreColor = Ink.dim)
        Box(Modifier.fillMaxWidth().lines(bottom = true).padding(horizontal = 16.dp, vertical = 10.dp)) {
            Say("This app shows the panel's flight display on a phone or tablet, larger and sharper, and sends your touches back to the panel. " +
                "The panel stays the instrument: everything shown here is worked out on the panel.", 16, Ink.ink, Running, lines = 6)
        }
        DiagnosticsSection()
    }
    val credit: @Composable (Pair<String, String>) -> Unit = { (what, who) ->
        Column(Modifier.fillMaxWidth().lines(bottom = true).padding(horizontal = 16.dp, vertical = 8.dp)) {
            Heading(what)
            Spacer(Modifier.height(2.dp))
            Say(who, 15, Ink.ink, Running, lines = 3)
        }
    }
    if (wide) {
        Row(Modifier.fillMaxSize()) {
            ScrollColumn(Modifier.weight(1f).fillMaxHeight()) { intro() }
            ScrollColumn(Modifier.weight(1.3f).fillMaxHeight().lines(start = true)) { for (c in credits) credit(c) }
        }
    } else {
        ScrollColumn(Modifier.fillMaxSize()) {
            intro()
            HeadingRow("Whose work it stands on")
            for (c in credits) credit(c)
        }
    }
}
