package org.truehorizon.app

import org.truehorizon.app.device.DeviceWatch
import org.truehorizon.app.gpu.Batch
import org.truehorizon.app.gpu.Glyphs
import org.truehorizon.app.gpu.Stage
import org.truehorizon.app.link.AirTemp
import org.truehorizon.app.link.AlertCue
import org.truehorizon.app.link.AlertLevel
import org.truehorizon.app.link.BarLeft
import org.truehorizon.app.link.BarRight
import org.truehorizon.app.link.CheckState
import org.truehorizon.app.link.Airspace
import org.truehorizon.app.link.Approach
import org.truehorizon.app.link.Chip
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.Escape
import org.truehorizon.app.link.Fd
import org.truehorizon.app.link.GpsFlag
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.GlideFlag
import org.truehorizon.app.link.HeadingSource
import org.truehorizon.app.link.HeightSource
import org.truehorizon.app.link.Lateral
import org.truehorizon.app.link.Leg
import org.truehorizon.app.link.LoadRange
import org.truehorizon.app.link.Nav
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.Head
import org.truehorizon.app.link.HeadGlow
import org.truehorizon.app.link.Ring
import org.truehorizon.app.link.Path
import org.truehorizon.app.link.PathShape
import org.truehorizon.app.link.Pick
import org.truehorizon.app.link.PlaceSource
import org.truehorizon.app.link.Setting
import org.truehorizon.app.link.State
import org.truehorizon.app.link.Tone
import org.truehorizon.app.link.TurnFlag
import org.truehorizon.app.link.TurnZone
import org.truehorizon.app.link.Valid
import org.truehorizon.app.link.Vertical
import org.truehorizon.app.link.Words
import org.truehorizon.app.link.WordsFlag
import org.truehorizon.app.nat.Native
import org.truehorizon.app.world.Geo
import org.truehorizon.app.world.PathHold
import org.truehorizon.app.world.Terrain
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.atan
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/** The panel's chips over the outside view (flightChips in its FlightScreen.h), as the Flight message's bits carry them. */
internal object PanelChips {
    /** Top to bottom in the panel's order: the attitude's, the heading's, the position's, the terrain's, then the pilot's own choices. */
    val BITS = intArrayOf(Chip.AttDisagree, Chip.HdgDisagree, Chip.HdgGps, Chip.HdgCompass, Chip.DeadReckoning, Chip.NoPosition,
        Chip.GpsInterference, Chip.Driving, Chip.SimPaused, Chip.Sim, Chip.TerrainFail, Chip.TerrainNotAvailable, Chip.TerrainInhibit,
        Chip.LandingHere)
    /** The panel's words for each. */
    val WORDS = arrayOf("ATT DISAGREE", "HDG DISAGREE", "HDG GPS", "HDG COMPASS", "DR", "NO POSITION",
        "GPS INTERFERENCE", "DRIVING", "SIM PAUSED", "SIM", "TERRAIN FAIL", "TERRAIN N/A", "TERRAIN INHIBIT", "LANDING HERE")
    /** In ice: a mode chosen, not a fault. The rest are amber. */
    const val CHOSEN = Chip.Driving or Chip.Sim or Chip.SimPaused or Chip.TerrainInhibit or Chip.LandingHere
    /**
     * What the whole panel is fed by, at the top right (drawModeChips): a car, the simulator. The rest are the alert
     * list's, at the top left, each with how long it has been up (drawAlertList).
     */
    const val MODES = Chip.Driving or Chip.Sim or Chip.SimPaused
}

/**
 * The instruments over the outside view, and the controls on them. Everything here is drawn
 * from the panel's messages as they are: the app works nothing out that the panel has not said.
 *
 * The colours each mean one thing (ui/Kit.kt has the same list): white a reading, grey its label,
 * ice blue what the pilot selected, magenta what is being flown, green reached or in reach,
 * amber caution, red warning, gold the reference speeds.
 */
class Instruments(private val stage: Stage, private val density: Float) {
    /** Where the last frame put the tapes and the nose, in pixels. */
    object Gutters {
        @Volatile var speedRight = 0f
        @Volatile var altLeft = 0f
        @Volatile var cy = 0f
        @Volatile var unit = 0f
        /** A pick list is open: it lies across the view, and what Compose lays there steps aside for it. */
        @Volatile var sheet = false
        /** The GPS chip was touched: Settings opens on its GPS section (ui/SettingsPage.kt takes it). */
        @Volatile var gpsAsked = false
        /** The airspace strip was touched: the map opens with that airspace's card (ui/MapPage.kt takes it). Its number in the store, -1 when none is asked, and its name as the panel sent it. */
        @Volatile var airspaceAsked = -1
        @Volatile var airspaceAskedName = ""
        @Volatile var airspaceAskedTop = ""
        @Volatile var airspaceAskedFloor = ""
        /** When it was asked, on the system's running clock: a touch that found no map to answer it is let go. */
        @Volatile var airspaceAskedAt = 0L
    }
    private val b get() = stage.batch
    private var d = 0f
    private var w = 0f; private var h = 0f
    private var builtFor = 0f
    private lateinit var numBig: Glyphs.Face
    private lateinit var numMid: Glyphs.Face
    private lateinit var numSmall: Glyphs.Face
    private lateinit var numRow: Glyphs.Face
    private lateinit var numTape: Glyphs.Face
    private lateinit var word: Glyphs.Face
    private lateinit var wordBig: Glyphs.Face
    private lateinit var tiny: Glyphs.Face
    private lateinit var prose: Glyphs.Face
    private val chars = CharArray(40)
    private val p = FloatArray(24)
    private val outline = FloatArray(24)

    // Places worked out once a frame. The layout is the panel's (FlightScreen.h), on a phone's screen: the speed
    // column down the left with the outside air under it, the altitude column down the right with the height above
    // the ground under it, the heading strip across the top between them, and the shelf between the outside air and
    // the height, over the bar at the foot, where the data line is written and the GPS chip stands.
    private var cx = 0f; private var cy = 0f
    private var speedX = 0f; private var altX = 0f
    private val speedW get() = 88 * d
    private val altW get() = 96 * d
    private var colTop = 0f          // The two columns' top edge, and the top of the row of heads: SPD, HDG, ALT.
    private var tapeTop = 0f         // Both tapes' top, under the heads.
    private var tapeFoot = 0f        // Both tapes' foot: the rule over true airspeed and the altimeter setting.
    private var speedFoot = 0f       // The speed column's foot: groundspeed is its last row.
    private var altFoot = 0f         // The altitude column's foot: the altimeter setting is its last row.
    private var airY = 0f            // The outside air's cell, under the speed column.
    private var shelfY = 0f; private var shelfH = 0f  // The shelf: the line between the outside air and the height above the ground.
    private var navTop = 0f          // The bar at the foot.
    private var shelfX = 0f; private var shelfW = 0f
    private var shelfLine = false    // The data line is written on the shelf this frame.
    private var rollR = 0f

    // What a touch can do: boxes laid down as the frame is drawn, the last on top.
    private val hitBox = FloatArray(4 * 48)
    private val hitAct = IntArray(48)
    private var hits = 0
    private var sheet = 0
    private var sheetAt = 0L          // Last touched: an open sheet closes after a few seconds untouched (SHEET_IDLE_MS).
    private var sheetOpened = 0L
    /**
     * The flight display's own part of the screen (FlightGeometry.ownWidth): all of it on a phone, what a tablet's map
     * beside it leaves. The bar at the foot spans it. On a phone the moving map slides out over its right above the bar,
     * and the instruments (`w`) narrow with it.
     */
    private var fullW = 0f
    /** The moving map at the right (MapInset.kt), slid out by its handle. */
    val map = MapInset()
    private var mapFrom = 0f
    private var vsShowing = false
    private var pressed = 0
    private var pressedAt = 0L
    // The quiet rewards for flying it right. Each is drawn from the panel's own word that it is right
    // (the box is locked, the path is lit, a bug is reached), eased, and never louder than a hairline.
    private var dtNow = 0f
    // The start: nothing half-made is shown. A dark screen and one line say what is happening until the
    // panel's data and the ground are both there, then the display comes up once, whole.
    private var veil = 0f
    private var veilFor = -1
    private var veilAt = 0L
    private var warmFrom = 0L
    private var dataAt = 0L
    private var warningWas = false
    private var escapingWas = false; private var warningSerial = -1
    private var lockWas = false
    private var ripple = 9f          // Seconds since a gate was flown through while the path was lit.
    // Flying what was set: each reading green while its target is held, and all three at once (HeldReadings).
    private val held = HeldReadings()
    // The time to the selected altitude and heading, beside their rates (TimeToGo).
    private val altitudeToGo = TimeToGo()
    private val headingToGo = TimeToGo()
    private val heldHeads = IntArray(3)
    // The turn's zone as the panel last gave it, and the bloom of the standard-rate gate when the turn has just
    // reached it.
    private var turnZone = 0; private var turnBloom = 0f
    private var vsUp = true
    private var baroAsked = 0
    /** In flight: the setting stepped to on the sheet and not yet sent (0: none). It goes when Set is touched. */
    private var baroPending = 0
    private var baroAskedAt = 0L
    private var lastFrame = 0L

    private fun faces() {
        val g = stage.glyphs
        numBig = g.face(Glyphs.FIGURES, 32 * d)
        numMid = g.face(Glyphs.FIGURES, 20.5f * d)
        numSmall = g.face(Glyphs.NUMBERS, 15 * d)
        numRow = g.face(Glyphs.FIGURES, 17.5f * d)
        numTape = g.face(Glyphs.NUMBERS, 16.5f * d)
        word = g.face(Glyphs.WORDS, 12.5f * d)
        wordBig = g.face(Glyphs.WORDS, 17 * d)
        tiny = g.face(Glyphs.WORDS, 10.5f * d)
        prose = g.face(Glyphs.TEXT, 12.5f * d)
    }

    // ---- Small tools -----------------------------------------------------------------------------
    private fun fade(color: Int, a: Float): Int {
        val alpha = (((color ushr 24) and 0xff) * a.coerceIn(0f, 1f)).toInt()
        return (alpha shl 24) or (color and 0xffffff)
    }

    private fun blend(c0: Int, c1: Int, t: Float): Int {
        val k = t.coerceIn(0f, 1f)
        fun ch(s: Int) = (((c0 ushr s) and 0xff) + (((c1 ushr s) and 0xff) - ((c0 ushr s) and 0xff)) * k).toInt() and 0xff
        return (ch(24) shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
    }

    /** Writes a whole number into `chars` from `at`. Returns where it ends. */
    private fun put(value: Int, at: Int = 0, pad: Int = 1): Int {
        var n = at
        var v = value
        if (v < 0) { chars[n++] = '−'; v = -v }  // A minus sign, not a hyphen, as the panel writes it.
        var digits = 1
        var t = v
        while (t >= 10) { t /= 10; digits++ }
        digits = max(digits, pad)
        for (i in digits - 1 downTo 0) { chars[n + i] = '0' + v % 10; v /= 10 }
        return n + digits
    }

    private fun put(s: String, at: Int): Int {
        for (i in s.indices) chars[at + i] = s[i]
        return at + s.length
    }

    /** Text with its middle, not its baseline, at `y`. */
    private fun mid(f: Glyphs.Face, s: CharSequence, x: Float, y: Float, color: Int, align: Int = Batch.LEFT) =
        b.text(f, s, x, y + f.capHeight / 2, color, align)

    private fun midChars(f: Glyphs.Face, n: Int, x: Float, y: Float, color: Int, align: Int = Batch.LEFT) =
        b.text(f, chars, n, x, y + f.capHeight / 2, color, align)

    private fun alphaOf(color: Int) = ((color ushr 24) and 0xff) / 255f

    /** A line that stays readable over snow and over night: a soft shadow under, colour over. */
    private fun stroke(x0: Float, y0: Float, x1: Float, y1: Float, width: Float, color: Int) {
        b.line(x0, y0, x1, y1, width, fade(NIGHT, .42f * alphaOf(color)), glow = 3f * d)
        b.line(x0, y0, x1, y1, width, color)
    }

    /** The same for what is lit in a colour of its own: the colour spreads a little around the line. */
    private fun lit(x0: Float, y0: Float, x1: Float, y1: Float, width: Float, color: Int) {
        b.line(x0, y0, x1, y1, width, fade(NIGHT, .36f * alphaOf(color)), glow = 3f * d)
        b.line(x0, y0, x1, y1, width, fade(color, .30f), glow = 5f * d)
        b.line(x0, y0, x1, y1, width, color)
    }

    /** A soft patch of darkened, out-of-focus view with no edge: what figures are read against. */
    private fun scrim(x: Float, y: Float, w: Float, h: Float, soft: Float = 24f, tint: Int = SCRIM) =
        b.glass(x, y, w, h, soft * 1.2f * d, tint, 4.5f, soft * d)

    /** A hairline's width: the pages' own, one dp in whole pixels, so it is crisp and the same on both. */
    private fun hair() = max(1f, density.toInt().toFloat())

    /**
     * The hairlines of a cell, inside its bounds: `edges` says which (L, T, R, B). Cells side by side each
     * draw only the lines the one before has not, so the line between two is one line.
     */
    private fun edges(x: Float, y: Float, w: Float, h: Float, edges: Int, color: Int = LINE) {
        val t = hair()
        if (edges and T != 0) b.rect(x, y, w, t, color)
        if (edges and B != 0) b.rect(x, y + h - t, w, t, color)
        val top = if (edges and T != 0) y + t else y
        val foot = if (edges and B != 0) y + h - t else y + h
        if (edges and L != 0) b.rect(x, top, t, foot - top, color)
        if (edges and R != 0) b.rect(x + w - t, top, t, foot - top, color)
    }

    /** Glass with a hairline round it, square: a cell of the display's own grid, a bar a finger can land on. */
    private fun panel(x: Float, y: Float, w: Float, h: Float, edges: Int = ALL) {
        b.glass(x, y, w, h, 0f, GLASS, 4.5f)
        edges(x, y, w, h, edges)
    }

    /** A small label in spaced capitals, its middle at `y`. Returns its width. */
    private fun label(s: String, x: Float, y: Float, color: Int = DIM, align: Int = Batch.LEFT) =
        b.text(tiny, s, x, y + tiny.capHeight / 2, color, align, 1.1f * d)

    /**
     * The box a reading stands in: dark, hairlined, with a point toward its scale.
     * `side`: -1 the point is on the left, 1 on the right, 2 underneath, 0 none.
     */
    /**
     * A reading's dark box, pointing at its scale (`side`: 1 right, -1 left, 2 down). Its target held (`held`, 0..1),
     * edged in green, a heavier line; `ring` (0..1) a soft green light around it as it settles in, `wide` the
     * wider bloom when all three are won together. The figures inside stay white, to be read.
     */
    private fun readout(x: Float, y: Float, w: Float, h: Float, side: Int, held: Float = 0f, ring: Float = 0f, wide: Boolean = false) {
        readoutHalo(x, y, w, h, side, ring, wide)
        val reach = 7 * d
        val my = y + h / 2; val mx = x + w / 2
        b.rect(x, y, w, h, READOUT)
        val q = outline
        var n = 0
        q[n++] = x; q[n++] = y
        q[n++] = x + w; q[n++] = y
        if (side == 1) {
            b.triangle(x + w - d, my - 7 * d, x + w + reach, my, x + w - d, my + 7 * d, READOUT)
            q[n++] = x + w; q[n++] = my - 7 * d
            q[n++] = x + w + reach; q[n++] = my
            q[n++] = x + w; q[n++] = my + 7 * d
        }
        q[n++] = x + w; q[n++] = y + h
        if (side == 2) {
            b.triangle(mx - 7 * d, y + h - d, mx + 7 * d, y + h - d, mx, y + h + reach - d, READOUT)
            q[n++] = mx + 7 * d; q[n++] = y + h
            q[n++] = mx; q[n++] = y + h + reach - d
            q[n++] = mx - 7 * d; q[n++] = y + h
        }
        q[n++] = x; q[n++] = y + h
        if (side == -1) {
            b.triangle(x + d, my - 7 * d, x - reach, my, x + d, my + 7 * d, READOUT)
            q[n++] = x; q[n++] = my + 7 * d
            q[n++] = x - reach; q[n++] = my
            q[n++] = x; q[n++] = my - 7 * d
        }
        b.path(q, n / 2, (1.3f + .9f * held) * d, blend(fade(INK, .82f), GREEN, held), closed = true)
    }
    /** A reading's box with its target's green, its settling and the moment all three were won (HeldReadings). */
    private fun heldReadout(x: Float, y: Float, w: Float, h: Float, side: Int, axis: Int) {
        val now = Session.link.now()
        val settle = held.settling(axis, now) * .75f; val bloom = held.bloom(now)
        readout(x, y, w, h, side, held.lit(axis), max(settle, bloom), bloom > settle)
    }
    /** The light around a reading's box and its pointer, drawn under the box so that only its outer half shows. */
    private fun readoutHalo(x: Float, y: Float, w: Float, h: Float, side: Int, ring: Float, wide: Boolean) {
        if (ring <= .02f) return
        val q = outline
        var n = 0
        val my = y + h / 2; val mx = x + w / 2; val reach = 7 * d
        q[n++] = x; q[n++] = y; q[n++] = x + w; q[n++] = y
        if (side == 1) { q[n++] = x + w; q[n++] = my - 7 * d; q[n++] = x + w + reach; q[n++] = my; q[n++] = x + w; q[n++] = my + 7 * d }
        q[n++] = x + w; q[n++] = y + h
        if (side == 2) { q[n++] = mx + 7 * d; q[n++] = y + h; q[n++] = mx; q[n++] = y + h + reach - d; q[n++] = mx - 7 * d; q[n++] = y + h }
        q[n++] = x; q[n++] = y + h
        if (side == -1) { q[n++] = x; q[n++] = my + 7 * d; q[n++] = x - reach; q[n++] = my; q[n++] = x; q[n++] = my - 7 * d }
        b.path(q, n / 2, 5 * d, fade(GREEN, .42f * ring), closed = true)
        b.path(q, n / 2, 10 * d, fade(GREEN, .16f * ring), closed = true)
        if (wide) b.path(q, n / 2, 16 * d, fade(GREEN, .07f * ring), closed = true)
    }

    private fun hit(x: Float, y: Float, w: Float, h: Float, action: Int) {
        if (hits >= hitAct.size) return
        hitBox[4 * hits] = x; hitBox[4 * hits + 1] = y; hitBox[4 * hits + 2] = x + w; hitBox[4 * hits + 3] = y + h
        hitAct[hits++] = action
    }

    /**
     * A key: a flat square cell of glass, a word, and the place a finger lands, which may reach `reach` beyond
     * what is drawn. `edges` are the hairlines it draws itself: keys side by side share the line between them.
     * Under the finger it lightens; lit (the pilot's choice) it has a line of ice-blue light along its foot.
     */
    private fun key(x: Float, y: Float, w: Float, h: Float, label: String, action: Int, tone: Int = INK, lit: Boolean = false, small: String? = null, reach: Float = 0f,
                    edges: Int = ALL) {
        val down = pressed == action && Session.link.now() - pressedAt < 140
        b.glass(x, y, w, h, 0f, if (down) KEY_DOWN else if (lit) KEY_LIT else KEY, 4.5f)
        edges(x, y, w, h, edges)
        if (lit) {
            b.shade(x, y + h - 12 * d, w, 12 * d, ICE and 0xffffff, fade(ICE, .26f))
            b.rect(x, y + h - 2 * d, w, 2 * d, ICE)
        }
        if (small == null) mid(wordBig, label, x + w / 2, y + h / 2, tone, Batch.CENTRE)
        else {
            mid(wordBig, label, x + w / 2, y + h / 2 - 8 * d, tone, Batch.CENTRE)
            b.text(tiny, small, x + w / 2, y + h / 2 + 12 * d + tiny.capHeight / 2, DIM, Batch.CENTRE, 1.1f * d)
        }
        hit(x - reach, y - reach, w + 2 * reach, h + 2 * reach, action)
    }

    // ---- The frame ---------------------------------------------------------------------------------
    fun draw(width: Float, own: Float, f: Flight, path: Path, eye: Eye, terrain: Terrain, have: Boolean, since: Int, attitude: Boolean, view: Boolean, placed: Boolean,
             bank: Float, pitch: Float, trueHeading: Float, night: Float) {
        w = width; h = stage.height.toFloat()
        val full = stage.width.toFloat()
        fullW = own
        // One unit of the layout: a density-independent pixel on a phone, a little more on a tablet.
        val tall = h / density
        d = if (tall > 560f) density * min(1.25f, tall / 600f) else h / min(411f, max(330f, tall))
        if (d != builtFor) { builtFor = d; faces() }
        val now = Session.link.now()
        val dt = (if (lastFrame == 0L) 0f else min(.1f, (now - lastFrame) / 1000f)) * Session.pace
        lastFrame = now
        dtNow = dt
        stage.drawScene = true
        ripple += dt
        corridor += dt
        // Flying what was set: how green each head is, as the panel feeds its HeldCue. A head the panel writes in
        // another tone than Reaching (a mode lost, PATH) gives none; before its words have come, its target set.
        val fd = have && since < LINK_LIMIT_MS
        val told = fd && Session.haveWords
        val k = Session.words
        fun reaching(h: Head, set: Boolean, lit: Int) =
            if (!fd) 0 else if (told) (if (h.value.isNotEmpty() && h.valueTone == Tone.Reaching) lit and 0xff else 0) else if (set) lit and 0xff else 0
        heldHeads[HeldReadings.SPEED] = reaching(k.speedHead[0], speedSet(f), f.speedLit)
        heldHeads[HeldReadings.HEADING] = reaching(k.headingHead[0], headingSet(f), f.headingLit)
        heldHeads[HeldReadings.ALTITUDE] = reaching(k.altitudeHead[0], altitudeSet(f), f.altitudeLit)
        val wrong = fd && (f.alertLevel >= AlertLevel.Caution || f.fdFlags and Fd.Escaping != 0)
        held.step(heldHeads, wrong, fd, f.heldMoments, f.heldLinked, now, dt)
        // The time to each selected target, as the panel keeps it (TimeToGo): stepping back with the rewards while
        // anything is wrong. The altitude's only while it is climbed or descended to by V/S or FLC, gone at the
        // capture; the heading's only with the rate written, while the bars still ask for the whole bank.
        val directing = fd && !wrong && f.fdFlags and Fd.On != 0
        val climbing = directing && (f.fdVertical == Vertical.VerticalSpeed || f.fdVertical == Vertical.LevelChange) &&
            !gliding() && f.valid and Valid.Altitude != 0 && f.valid and Valid.Vs != 0
        altitudeToGo.step(climbing, f.selectedAltitude - f.altFt, f.vsFpm / 60f, 100f / 60f, 80f / 60f, dt)
        val off = if (f.valid and Valid.Heading != 0) Geo.wrap180(f.selectedHeading - f.heading) else Float.NaN
        val knots = if (f.valid and Valid.Tas != 0) f.tasKt else if (f.valid and Valid.Gs != 0) f.gsKt else Float.NaN
        val rollOut = TimeToGo.bankLimit(knots) + if (headingToGo.on) 0f else 2f
        val turning = directing && f.fdLateral == Lateral.Heading && f.turnFlags and TurnFlag.Written != 0 && abs(off) > rollOut
        headingToGo.step(turning, off, f.turnCueRate, .5f, .5f, dt)
        // A warning brings the flight display back from any page, and so does the flight director's terrain
        // escape the frame it begins, as on the panel: the box that flies the way out is on this display only.
        // A level this app does not know is taken for a warning. Each new warning does it again, so a page
        // opened under one warning is closed by the next; and whatever is being set gives way with the page.
        val live = have && since < LINK_LIMIT_MS && !Session.frameStale
        val warning = live && f.alertLevel >= AlertLevel.Warning
        val escaping = live && f.fdFlags and Fd.Escaping != 0
        val taken = (warning && (!warningWas || f.alertSerial != warningSerial)) || (escaping && !escapingWas)
        if (taken) {
            if (Session.page != Page.Flight && Session.page != Page.Pair) Session.open(Page.Flight)
            sheet = 0
            dragKind = 0; dragMoved = false
        }
        warningWas = warning; escapingWas = escaping; warningSerial = f.alertSerial
        // Reaching standard rate blooms its gate.
        val zone = if (have && since < LINK_LIMIT_MS) f.turnZone else TurnZone.Below
        if (zone != turnZone) {
            turnZone = zone
            if (zone == TurnZone.Standard) turnBloom = 1f
        }
        turnBloom *= exp(-dt / .38f)
        hits = 0
        cx = eye.cx; cy = eye.cy
        // The panel's layout, bottom up: the bar, the shelf over it, the columns down to the shelf.
        navTop = h - 10 * d - 48 * d
        shelfH = 50 * d
        shelfY = navTop - 8 * d - shelfH
        colTop = 8 * d
        airY = shelfY + shelfH - 24 * d
        speedFoot = airY - 6 * d
        tapeFoot = speedFoot - 50 * d
        tapeTop = colTop + 30 * d
        altFoot = shelfY - 6 * d
        speedX = 16 * d
        altX = w - 16 * d - altW
        shelfX = speedX + speedW + 8 * d
        shelfW = altX - 8 * d - shelfX
        rollR = min(min(112 * d, cy - 68 * d), (altX - speedX - speedW - 28 * d) / 1.74f)
        Gutters.speedRight = speedX + speedW; Gutters.altLeft = altX; Gutters.cy = cy; Gutters.unit = d
        Gutters.sheet = sheet != 0
        // The panel's radio goes on sending the attitude while its drawing loop is held up, and every other reading
        // in the message is then the last frame's: old, with nothing in it to say so. Past a second those all go,
        // as if nothing had come, and the attitude, which is still the sensor's own, stays.
        val stalled = have && since < LINK_LIMIT_MS && Session.frameStale
        val fresh = have && since < LINK_LIMIT_MS && !stalled
        // A target the panel refused, or never answered for, is not shown as if it were set.
        if (Session.refusedSerial != refusedSeen) {
            refusedSeen = Session.refusedSerial
            askedHeadingAt = 0L; askedAltitudeAt = 0L; askedSpeedAt = 0L; baroAskedAt = 0L
        }
        val nav = Session.nav
        // The shelf carries the data line when the panel's setting shows it (Settings, Flight display on the panel).
        shelfLine = fresh && Session.haveStatus && Session.status.settings and Setting.Telemetry != 0
        // What the log keeps, and the wind, once a frame whatever page is open.
        stepAlertLog(f, fresh)
        stepWind(f, fresh, dt)

        // The outside view, or what stands in for it.
        if (view) b.scene(0f, 0f, full, h, 0f, 0f, 1f, 1f, edge = .34f)
        else if (attitude) plainHorizon(eye)
        else b.rect(0f, 0f, full, h, NIGHT)

        // Under a page the world goes on, out of focus and dimmed: the page is glass over it, and the
        // instruments wait until the page is closed.
        if (Session.page == Page.Menu) {
            // Under the menu the flight stays in view: the world dimmed a little, the horizon, and the aircraft on it.
            b.glass(0f, 0f, full, h, 0f, UNDER_MENU, 2f)
            b.shade(0f, 0f, full, 110 * d, SHADE, SHADE and 0xffffff)
            b.shade(0f, h * .40f, full, h * .60f, 0x0004070C, 0xEB04070C.toInt())
            if (attitude) {
                if (eye.direction(trueHeading - 50f, 0f, p, 0) && eye.direction(trueHeading + 50f, 0f, p, 2)) lit(p[0], p[1], p[2], p[3], 1.5f * d, fade(INK, .85f))
                aircraft()
            }
            small(f, fresh, attitude, have && f.valid and Valid.Attitude != 0, bank, pitch)
            return
        }
        if (Session.page != Page.Flight) {
            b.glass(0f, 0f, full, h, 0f, if (stage.blurGlass) BACKDROP else BACKDROP_PLAIN, 5.5f)
            small(f, fresh, attitude, have && f.valid and Valid.Attitude != 0, bank, pitch)
            return
        }

        // The top and the foot of the picture are shaded a little, so what is written there reads over a bright sky or snow.
        b.shade(0f, 0f, w, 104 * d, SHADE, SHADE and 0xffffff)
        b.shade(0f, h - 104 * d, w, 104 * d, SHADE and 0xffffff, SHADE)

        if (attitude) {
            val left = speedX + speedW + 10 * d; val right = altX - 10 * d
            // The path under the heading strip, and over the shelf's line while one is written there (the panel's
            // tunnelTop and dataLineTop): it is in the view, never on an instrument.
            val pathFoot = if (shelfLine) shelfY else viewFoot()
            b.clip(left, 54 * d, right - left, pathFoot - 54 * d)
            // Wherever the eye is placed, with ground drawn under it or not: the panel draws its path over a bare grid too.
            if (view || placed) pathAhead(f, path, eye, terrain)
            b.clip(cx - 168 * d, cy - rollR + 10 * d, 336 * d, rollR - 10 * d + 98 * d)
            ladder(eye, pitch, bank, trueHeading)
            b.unclip()
            rollScale(f, bank, fresh)
            aircraft()
            windUnderWings(f)
            marker(f, eye, trueHeading, fresh, dt)
            attitudeFigures(bank, pitch, dt)
        } else {
            bankLit = 0f; pitchLit = 0f; bankOn = false; pitchOn = false
            noAttitude(f, fresh, f.valid and Valid.Attitude != 0, have && f.state and State.Booting != 0)
        }

        if (startVeil(f, terrain, have, attitude, now, dt, full)) return
        speedTape(f, fresh)
        loadPill(f, fresh)
        outsideAir(f, fresh)
        altitudeTape(f, fresh)
        heightAbove(f, fresh)
        headingStrip(f, fresh, nav.leg and Leg.Active != 0)
        heads(f, fresh)
        gpsChip(f, fresh)
        shelf(f, fresh, attitude)
        modeChips(f, fresh)
        alertList(f, fresh)
        // The foot of the display is one bar of three cells: Menu, the nav bar, and Direct-to in the corner a
        // right thumb reaches. The flight director has no key and no switch: it shows whatever target is set.
        navBar(f, fresh)
        key(16 * d, h - 10 * d - 48 * d, MENU_W * d, 48 * d, "Menu", A_MENU, reach = 10 * d)
        directKey()
        mapInset(f, fresh, trueHeading, now, dt)
        // The panel's recorder has something to say: the same amber dot as on the panel's own Menu key.
        if (fresh && Session.haveWords && Session.words.flags and WordsFlag.Recorder != 0) b.circle((16 + MENU_W - 11) * d, h - (10 + 48 - 11) * d, 3.5f * d, AMBER)
        link(have, since)
        if (Session.showLatency) latency(f, since)
        sheets(f, fresh, now)
        // An alert over a sheet, as on the panel: nothing the pilot is setting may cover it.
        alert(f, fresh)
        if (veil > 0f) b.rect(0f, 0f, full, h, fade(NIGHT, veil * veil * (3f - 2f * veil)))
    }

    /**
     * The small flight display at the head of every page: the attitude in the middle, speed on its left,
     * altitude on its right and heading over it, where each is on the flight display. A pilot in a page
     * still has the aircraft in the corner of the eye.
     */
    private fun small(f: Flight, fresh: Boolean, attitude: Boolean, stale: Boolean, bank: Float, pitch: Float) {
        val sw = Session.slotW
        if (sw <= 0f) return
        val x = Session.slotX; val y = Session.slotY; val sh = Session.slotH
        val u = sh / 56f
        // The figures are the same size whatever the place's height, so their boxes keep their share of its width.
        val lw = sw * 44f / 156f; val rw = sw * 58f / 156f
        val ax = x + lw; val aw = sw - lw - rw; val mx = ax + aw / 2; val my = y + sh / 2
        b.clip(ax, y, aw, sh)
        if (attitude) {
            val per = sh / 34f
            val line = my + pitch * per
            val far = 4 * sw
            b.push()
            b.rotate(-bank, mx, my)
            b.shade(mx - far, line - far, 2 * far, far, SKY_HIGH, SKY_LOW)
            b.shade(mx - far, line, 2 * far, far, GROUND_HIGH, GROUND_LOW)
            b.line(mx - far, line, mx + far, line, 1.3f * u, INK)
            b.pop()
            b.box(mx - 21 * u, my - 1.4f * u, 13 * u, 2.8f * u, u, INK)
            b.box(mx + 8 * u, my - 1.4f * u, 13 * u, 2.8f * u, u, INK)
            b.box(mx - 1.7f * u, my - 1.7f * u, 3.4f * u, 3.4f * u, u, INK)
        } else {
            b.rect(ax, y, aw, sh, NIGHT)
            if (fresh || stale) {
                b.line(ax + 8 * u, y + 8 * u, ax + aw - 8 * u, y + sh - 8 * u, 2 * u, RED)
                b.line(ax + 8 * u, y + sh - 8 * u, ax + aw - 8 * u, y + 8 * u, 2 * u, RED)
            }
        }
        b.unclip()
        b.rect(x, y, lw, sh, READOUT)
        b.rect(x + sw - rw, y, rw, sh, READOUT)
        val base = my + numSmall.capHeight / 2
        if (fresh && f.valid and Valid.Ias != 0 && f.iasKt.isFinite()) b.text(numSmall, chars, put(f.iasKt.roundToInt()), x + lw - 7 * u, base, INK, Batch.RIGHT)
        else b.text(numSmall, "---", x + lw - 7 * u, base, DIM, Batch.RIGHT)
        if (fresh && f.valid and Valid.Altitude != 0 && f.altFt.isFinite()) b.text(numSmall, chars, put((f.altFt / 10f).roundToInt() * 10), x + sw - 7 * u, base, INK, Batch.RIGHT)
        else b.text(numSmall, "-----", x + sw - 7 * u, base, DIM, Batch.RIGHT)
        if (fresh && f.valid and Valid.Heading != 0) {
            var n = put(((f.headingLegend % 360) + 360) % 360, 0, 3)
            chars[n++] = '°'
            val tw = tiny.width(chars, n)
            b.box(mx - tw / 2 - 4 * u, y + 2 * u, tw + 8 * u, 14 * u, 0f, fade(NIGHT, .62f))
            b.text(tiny, chars, n, mx, y + 9 * u + tiny.capHeight / 2, INK, Batch.CENTRE)
        }
        // No frame of its own: it is the first cell of the page's title line, and the page draws that cell's lines.
    }

    /**
     * The quiet start. True while the screen is still dark: nothing else is drawn or can be touched but
     * the Menu key. It lifts when the panel's attitude and the ground under it are both there. It never
     * waits long: with no data for six seconds, or data but no attitude for two and a half, it lifts
     * anyway and the display says so itself, in red if it must.
     */
    private fun startVeil(f: Flight, terrain: Terrain, have: Boolean, attitude: Boolean, now: Long, dt: Float, full: Float): Boolean {
        if (Session.starts != veilFor) {
            veilFor = Session.starts
            veil = if (Session.source == Source.None) 0f else 1f
            veilAt = now; dataAt = 0L
        }
        if (veil <= 0f) return false
        if (have && dataAt == 0L) dataAt = now
        // The ground is ready when the panel has a place to look from and the app's terrain for it is drawn.
        // A panel with no position yet is not waited for: its attitude is shown at once, on a plain horizon.
        val placed = f.valid and Valid.View != 0
        val covered = placed && terrain.covers(f.viewLatitude * 1e-7, f.viewLongitude * 1e-7)
        val drawn = covered && terrain.shownCount > 0
        val ground = !covered || drawn
        val ready = (Session.pagesIn || now - veilAt > 8000) &&
            (if (!have) now - veilAt > 6000 else (attitude || now - dataAt > 2500) && (ground || now - dataAt > 4000))
        // The outside view is not drawn behind the dark screen until it is wanted: the first picture is the
        // name, at once. Then the view is drawn a few times unseen, which is when the GPU builds its
        // programs and stalls; only then does the screen lift, on a view that is already running.
        if (!ready) { stage.drawScene = false; warmFrom = stage.sceneFrames }
        else {
            stage.drawScene = true
            if (stage.sceneFrames - warmFrom >= 4 || now - dataAt > 9000 || !have) veil = max(0f, veil - dt / .7f)
        }
        if (veil <= 0f) android.util.Log.i("TrueHorizon", "start: display shown")
        if (veil < 1f) return false
        b.rect(0f, 0f, full, h, NIGHT)
        val mx = fullW / 2; val my = h * .46f  // In the display's own part: a tablet's map covers the rest.
        b.text(wordBig, "TRUE HORIZON", mx, my, INK, Batch.CENTRE, 5.5f * d)
        // A hairline under the name, brightest at its middle.
        b.fadeLine(mx - 110 * d, my + 14 * d, mx, my + 14 * d, max(1f, d), fade(INK, 0f), fade(INK, .55f))
        b.fadeLine(mx, my + 14 * d, mx + 110 * d, my + 14 * d, max(1f, d), fade(INK, .55f), fade(INK, 0f))
        val words = when {
            Session.linkState == LinkState.Searching -> "Looking for the panel"
            !have -> "Waiting for the panel"
            !attitude -> "Waiting for the panel's attitude"
            else -> "Loading the ground"
        }
        mid(word, words, mx, my + 36 * d, DIM, Batch.CENTRE)
        key(16 * d, h - 10 * d - 48 * d, MENU_W * d, 48 * d, "Menu", A_MENU, reach = 10 * d)
        return true
    }

    // ---- The outside view's stand-ins ----------------------------------------------------------------
    /** No ground to draw: a plain sky and ground, level with the horizon, each deepening away from it. */
    private fun plainHorizon(eye: Eye) {
        val up = eye.up; val fw = eye.forward
        val a = atan2(eye.right[1].toDouble(), up[1].toDouble())
        val pitch = Math.asin(fw[1].toDouble().coerceIn(-1.0, 1.0))
        val line = cy + (eye.focal * Math.tan(pitch)).toFloat()
        val far = 3 * (stage.width + h)
        b.push()
        b.rotate(Math.toDegrees(-a).toFloat(), cx, cy)
        b.rect(cx - far, line - far, 2 * far, far - h + 1f, SKY_HIGH)
        b.shade(cx - far, line - h, 2 * far, h, SKY_HIGH, SKY_LOW)
        b.shade(cx - far, line, 2 * far, .8f * h, GROUND_HIGH, GROUND_LOW)
        b.rect(cx - far, line + .8f * h - 1f, 2 * far, far, GROUND_LOW)
        b.pop()
    }

    /**
     * No attitude to draw the view from: the panel's own state of it, in its words (viewWords in the panel's
     * FlightScreen.h, sent in Words). Starting, the view waits, dark, and says ATTITUDE ALIGNING only once the
     * attitude is late. Restarted in a turn, the attitude is there and still being found: ATTITUDE ALIGNING in
     * ice, and what to fly meanwhile. Neither is a failure, so neither is amber. Failed, the ATTITUDE caution in
     * amber, which gives way while the ATTITUDE FAIL alert says it: the panel sends no line then.
     */
    private fun noAttitude(f: Flight, have: Boolean, stale: Boolean, starting: Boolean) {
        val k = Session.words
        val told = have && Session.haveWords
        if (stale) {
            // The panel has an attitude, and it is too old to show here: the link's failing, not the panel's.
            // With nothing arriving at all, the link's own line under the flag says so, and one line is enough there.
            attitudeFlag("ATTITUDE", if (have) "The panel's attitude is too old to show" else "")
            return
        }
        if (!told) {
            // Nothing from the panel's words yet. Starting, nothing has failed; else the panel's caution.
            if (have && !starting) attitudeFlag("ATTITUDE", "The panel has no attitude to show")
            return
        }
        if (k.viewLine.isEmpty()) return
        val c = tone(k.viewTone, f)
        if (k.flags and (WordsFlag.ViewWaiting or WordsFlag.ViewAligning) != 0) {
            // The panel's working mark, then its line in spaced capitals; under it, aligning, what to fly meanwhile.
            val y = cy + 54 * d
            val lw = tiny.width(k.viewLine) + 1.1f * d * (k.viewLine.length - 1)
            val left = cx - lw / 2
            val spin = (Session.link.now() % 1000) * .36f
            b.circle(left - 14 * d, y, 6 * d, fade(c, .19f), d)
            b.arc(left - 14 * d, y, 6 * d, spin, 110f, d, c)
            label(k.viewLine, left, y, c)
            if (k.flags and WordsFlag.ViewAligning != 0 && k.viewDetail.isNotEmpty()) mid(word, k.viewDetail, cx, y + 24 * d, DIM, Batch.CENTRE)
            return
        }
        attitudeFlag(k.viewLine, k.viewDetail, c)
    }

    /** The panel's caution flag over the view: dark, an amber edge and the word in amber, the line under it. */
    private fun attitudeFlag(line: String, detail: String, c: Int = AMBER) {
        val tw = wordBig.width(line) + 2.6f * d * (line.length - 1) + 44 * d; val bh = 39 * d
        val y = cy - bh / 2
        b.box(cx - tw / 2, y, tw, bh, 0f, fade(NIGHT, .85f))
        b.box(cx - tw / 2, y, tw, bh, 0f, c, 2 * d)
        b.text(wordBig, line, cx, cy + wordBig.capHeight / 2, c, Batch.CENTRE, 2.6f * d)
        if (detail.isNotEmpty()) mid(word, detail, cx, cy + 43 * d, DIM, Batch.CENTRE)
    }

    // ---- Attitude --------------------------------------------------------------------------------------
    private fun ladder(eye: Eye, pitch: Float, bank: Float, heading: Float) {
        val per = eye.perDegree
        // The horizon: level, all the way across, and the brightest line of the ladder.
        if (eye.direction(heading - 50f, 0f, p, 0) && eye.direction(heading + 50f, 0f, p, 2)) {
            b.unclip()
            b.clip(speedX + speedW + 4 * d, 54 * d, altX - speedX - speedW - 8 * d, viewFoot() - 54 * d)
            lit(p[0], p[1], p[2], p[3], 1.5f * d, fade(INK, .92f))
            b.clip(cx - 168 * d, cy - rollR + 10 * d, 336 * d, rollR - 10 * d + 98 * d)
        }
        val first = (floor((pitch - 22f) / 5f).toInt()) * 5
        var deg = first
        while (deg <= pitch + 22f) {
            if (deg != 0 && deg in -90..90) {
                val ten = deg % 10 == 0
                val reach = (if (ten) 52f else 26f) * d / per / max(.2f, cos(Math.toRadians(deg.toDouble())).toFloat())
                // Each rung's ends turn toward the horizon, so which way is level shows at a glance.
                val tip = deg - (if (deg > 0) 1f else -1f) * 7f * d / per
                // A rung the wind's figures under the wings would cut is left out whole, as on the panel (windCovers).
                if (eye.direction(heading - reach, deg.toFloat(), p, 0) && eye.direction(heading + reach, deg.toFloat(), p, 2) &&
                    eye.direction(heading - reach, tip, p, 4) && eye.direction(heading + reach, tip, p, 6) &&
                    !windCovers(min(p[0], p[2]), min(p[1], p[3]) - 8 * d, max(p[0], p[2]), max(p[1], p[3]) + 8 * d)) {
                    val color = fade(INK, if (ten) .92f else .7f)
                    if (deg > 0) stroke(p[0], p[1], p[2], p[3], 1.4f * d, color)
                    else {
                        // Below the horizon the rungs are broken, as a pilot expects.
                        val mx = (p[0] + p[2]) / 2; val my = (p[1] + p[3]) / 2
                        stroke(p[0], p[1], p[0] + (mx - p[0]) * .72f, p[1] + (my - p[1]) * .72f, 1.4f * d, color)
                        stroke(p[2], p[3], p[2] + (mx - p[2]) * .72f, p[3] + (my - p[3]) * .72f, 1.4f * d, color)
                    }
                    if (ten) {
                        stroke(p[0], p[1], p[4], p[5], 1.4f * d, color)
                        stroke(p[2], p[3], p[6], p[7], 1.4f * d, color)
                        val n = put(abs(deg))
                        val dx = p[2] - p[0]; val dy = p[3] - p[1]
                        val len = max(1f, hypot(dx, dy))
                        for (side in 0..1) {
                            val lx = if (side == 0) p[0] - dx / len * 16 * d else p[2] + dx / len * 16 * d
                            val ly = if (side == 0) p[1] - dy / len * 16 * d else p[3] + dy / len * 16 * d
                            b.push()
                            b.rotate(-bank, lx, ly)
                            b.box(lx - 13 * d, ly - 10 * d, 26 * d, 20 * d, 10 * d, fade(NIGHT, .5f), feather = 9 * d)
                            midChars(numSmall, n, lx, ly, color, Batch.CENTRE)
                            b.pop()
                        }
                    }
                }
            }
            deg += 5
        }
    }

    private fun rollScale(f: Flight, bank: Float, fresh: Boolean) {
        val r = rollR
        b.push()
        b.rotate(-bank, cx, cy)
        b.arc(cx, cy, r, -60f, 120f, 1.1f * d, fade(INK, .7f))
        for (t in ROLL_TICKS) {
            val a = Math.toRadians(t.toDouble())
            val long = t % 30 == 0
            val r1 = r + (if (long) 12f else 7f) * d
            val sx = sin(a).toFloat(); val cs = cos(a).toFloat()
            if (t != 0) stroke(cx + r * sx, cy - r * cs, cx + r1 * sx, cy - r1 * cs, 1.3f * d, fade(INK, .9f))
        }
        // Wings level: a mark of its own.
        b.triangle(cx, cy - r - d, cx - 7 * d, cy - r - 13 * d, cx + 7 * d, cy - r - 13 * d, INK)
        // The bank the flight director asks for.
        if (fresh && f.fdFlags and Fd.On != 0 && f.fdFlags and Fd.Valid != 0 && f.bankTarget.isFinite()) {
            val a = Math.toRadians(f.bankTarget.coerceIn(-60f, 60f).toDouble())
            b.circle(cx + (r - 9 * d) * sin(a).toFloat(), cy - (r - 9 * d) * cos(a).toFloat(), 3.6f * d, fade(directorInk(f), directorShown(f)))
        }
        b.pop()
        // The pointer stays with the aircraft, and the slip under it slides.
        b.triangle(cx, cy - r + 2 * d, cx - 7 * d, cy - r + 14 * d, cx + 7 * d, cy - r + 14 * d, INK)
        if (fresh && f.valid and Valid.Slip != 0 && f.slipDeg.isFinite()) {
            val off = (f.slipDeg * 2.6f * d).coerceIn(-22 * d, 22 * d)
            b.box(cx - 8 * d + off, cy - r + 17 * d, 16 * d, 4.5f * d, 1.5f * d, INK)
        }
    }

    /**
     * Bank and pitch as small quiet figures, as the panel writes them, only while the aircraft is not straight
     * and level: the bank under the roll pointer, inside the scale, the pitch off the right wing. In past 5 degrees,
     * out under 3 (pitch 4); they fade, and a figure changes only once the angle has moved 0.8 of a degree.
     */
    private fun attitudeFigures(bank: Float, pitch: Float, dt: Float) {
        bankOn = bank.isFinite() && abs(bank) > (if (bankOn) 3f else 5f)
        if (bankOn && (bankLit <= 0f || abs(bank - bankValue) > .8f)) bankValue = bank.roundToInt()
        bankLit = (bankLit + (if (bankOn) dt else -dt) / .4f).coerceIn(0f, 1f)
        pitchOn = pitch.isFinite() && abs(pitch) > (if (pitchOn) 4f else 5f)
        if (pitchOn && (pitchLit <= 0f || abs(pitch - pitchValue) > .8f)) pitchValue = pitch.roundToInt()
        pitchLit = (pitchLit + (if (pitchOn) dt else -dt) / .4f).coerceIn(0f, 1f)
        if (bankLit > 0f && bank.isFinite()) {
            // Inside the scale, under the pointer and the slip, as the panel's (drawAttitudeFigures): outside it, past
            // 20 degrees or so of bank, it came down onto the rate of turn beside the heading's box, and at a little bank
            // it lay in the heading strip on a phone, whose scale reaches up to the strip.
            val half = numSmall.capHeight / 2
            val r = FlightGeometry.bankFigureR(rollR, d, half); val a = Math.toRadians(bank.toDouble())
            var n = put(abs(bankValue)); chars[n++] = '°'
            val x = cx - r * sin(a).toFloat(); val y = cy - r * cos(a).toFloat()
            val hw = numSmall.width(chars, n) / 2
            // A phone's roll scale is small against the director's box, which an escape's climb brings up under the
            // pointer: there the figure gives way to the box, the thing to fly, as the held count does. The pitch too.
            val meets = FlightGeometry.touches(x - hw - d, y - half - d, x + hw + d, y + half + d, boxRect[0], boxRect[1], boxRect[2], boxRect[3])
            bankRoom = (bankRoom + (if (meets) -dt else dt) / .15f).coerceIn(0f, 1f)
            val a2 = bankLit * bankLit * (3f - 2f * bankLit) * bankRoom
            if (a2 > 0f) quiet(n, x, y, Batch.CENTRE, a2)
            if (a2 > .01f) { bankBox[0] = x - hw - d; bankBox[1] = y - half - d; bankBox[2] = x + hw + d; bankBox[3] = y + half + d }
            else bankBox.fill(Float.NaN)
        }
        if (pitchLit > 0f) {
            var n = 0
            if (pitchValue > 0) chars[n++] = '+' else if (pitchValue < 0) chars[n++] = '−'
            n = put(abs(pitchValue), n); chars[n++] = '°'
            val x = cx + 74 * d + 9 * d; val half = numSmall.capHeight / 2
            val meets = FlightGeometry.touches(x - d, cy - half - d, x + numSmall.width(chars, n) + d, cy + half + d, boxRect[0], boxRect[1], boxRect[2], boxRect[3])
            pitchRoom = (pitchRoom + (if (meets) -dt else dt) / .15f).coerceIn(0f, 1f)
            val a2 = pitchLit * pitchLit * (3f - 2f * pitchLit) * pitchRoom
            if (a2 > 0f) quiet(n, x, cy, Batch.LEFT, a2)
        }
    }
    private fun quiet(n: Int, x: Float, y: Float, align: Int, a: Float) {
        midChars(numSmall, n, x + d, y + d, fade(NIGHT, .5f * a), align)
        midChars(numSmall, n, x, y, fade(INK, .78f * a), align)
    }
    private var bankOn = false; private var bankLit = 0f; private var bankValue = 0
    private val bankBox = FloatArray(4)  // Where the bank figure was written last: left, top, right, bottom.
    private var bankRoom = 1f; private var pitchRoom = 1f  // 0 while the bank or pitch figure would be on the director's box.
    private val boxRect = FloatArray(4) { Float.NaN }  // The director's box this frame, with its pointer; NaN when not drawn.
    private var pitchOn = false; private var pitchLit = 0f; private var pitchValue = 0

    /**
     * The aircraft itself: fixed, at the nose. Two wings, and a dot between them for the nose ([noseDot]),
     * which is drawn later, over the path marker.
     */
    private fun aircraft() {
        for (s in intArrayOf(-1, 1)) {
            val x0 = cx + s * 26 * d; val x1 = cx + s * 74 * d
            val left = min(x0, x1)
            b.box(left - 4 * d, cy - 5.6f * d, 48 * d + 8 * d, 11.2f * d, 5 * d, fade(NIGHT, .42f), feather = 4 * d)
            b.box(x0 - 5.6f * d, cy - 4 * d, 11.2f * d, 16 * d, 5 * d, fade(NIGHT, .42f), feather = 4 * d)
            b.box(left, cy - 1.6f * d, 48 * d, 3.2f * d, 1.2f * d, INK)
            b.box(x0 - 1.6f * d, cy - 1.6f * d, 3.2f * d, 10 * d, 1.2f * d, INK)
        }
    }

    /**
     * The nose: the point that is put on the horizon, on a pitch line or in the director's box when there
     * is no path marker to fly there. The dot and its dark halo are small enough to sit inside the marker's
     * ring when the two agree. It is drawn last but for the box, over the marker, whose tick crosses it a
     * few degrees nose-up (the panel's drawNoseDot, at the same proportions).
     */
    private fun noseDot() {
        b.circle(cx, cy, 4.3f * d, fade(NIGHT, .65f), feather = .8f * d)
        b.circle(cx, cy, 2.4f * d, INK)
    }

    private var heldShown = 0f; private var heldLast = 0f
    private val boxAt = FloatArray(3)
    private var lockAt = 0L          // When the panel last said the box locked, by this clock: its snap and bloom.

    /**
     * Where the aircraft is going, and the box the flight director wants that put in. The marker is drawn
     * when the panel says it draws its own (ground speed and vertical speed known, 20 kt or more), with
     * no drift when the panel has none to give. With no marker the box hangs off the nose dot. The order is
     * the panel's: the wings are drawn already, then the marker, the nose dot over it, and the box last.
     *
     * The box is the panel's own (drawBox in FdTunnel.h), at the panel's size for each degree: it sits off the
     * marker by the bank and pitch still to make, and its half side is 17 of the panel's pixels, 27 while the
     * marker is far (`boxNear`), a degree being 5 of them. Held, it snaps a little smaller, turns green
     * (`boxLit`) and blooms once. It is gone in a recovery (`boxUpset`), and in an escape it is the alert's
     * colour (`boxEscape`, `boxUrgent`). The panel decides each; only the drawing is here.
     */
    private fun marker(f: Flight, eye: Eye, heading: Float, fresh: Boolean, dt: Float) {
        var mx = cx; var my = cy
        boxRect.fill(Float.NaN)
        val shown = fresh && f.valid and Valid.Marker != 0 && f.gsKt >= 20f && f.vsFpm.isFinite()
        if (shown) {
            val climb = Math.toDegrees(atan((f.vsFpm / (f.gsKt * 101.269f)).toDouble())).toFloat()
            val drift = if (f.valid and Valid.Drift != 0 && f.drift.isFinite()) f.drift.coerceIn(-25f, 25f) else 0f
            if (eye.direction(heading + drift, climb, p, 0)) {
                mx = p[0].coerceIn(cx - 150 * d, cx + 150 * d); my = p[1].coerceIn(cy - rollR + 30 * d, cy + 90 * d)
            }
        }
        val on = fresh && f.fdFlags and Fd.On != 0 && f.fdFlags and Fd.Valid != 0
        val locked = on && f.fdFlags and Fd.BoxLock != 0
        val now = Session.link.now()
        if (locked && !lockWas) lockAt = now
        lockWas = locked
        val lit = if (on) f.boxLit / 255f else 0f
        if (shown) {
            // The panel's marker (drawPathMarker), half way to green as the box is held.
            val color = if (on) blend(INK, GREEN, lit * .5f) else INK
            // A dark surround wide enough to part it from the horizon line: in still air and level flight it
            // lies on that line, between the wings, white on white, and was not seen at all. The panel's own
            // shapes (drawPathMarker): a ring, a whisker each side and a tick on top, the surround under them.
            val ring = 7.4f * d; val line = 2.4f * d; val halo = 6.4f * d
            val reach = 20 * d; val tick = 15 * d; val from = ring + line / 2
            val dark = fade(NIGHT, .85f)
            b.circle(mx, my, ring + halo / 2, dark, halo)
            b.line(mx - reach - 2 * d, my, mx - from, my, halo, dark)
            b.line(mx + from, my, mx + reach + 2 * d, my, halo, dark)
            b.line(mx, my - from, mx, my - tick - 2 * d, halo, dark)
            b.circle(mx, my, ring + line / 2, color, line)
            b.line(mx - reach, my, mx - from, my, line, color)
            b.line(mx + from, my, mx + reach, my, line, color)
            b.line(mx, my - from, mx, my - tick, line, color)
        }
        noseDot()
        // Gone in a recovery: the warning's chevrons are the one thing to follow (ALR-115).
        val presence = directorShown(f)
        if (on && presence > 0f && f.dockBank.isFinite() && f.dockPitch.isFinite()) {
            val per = eye.perDegree
            val k = per / 5f                       // The panel's pixels, in this display's: 5 of them to a degree.
            val e = f.boxNear / 255f
            // Off the marker by the panel's own reckoning (BoxCue::step), and kept in the view as the panel's limits keep
            // it on its screen: a degree is larger here than on the panel, so 110 of its pixels could be past the speed
            // tape, and 62 up into the heading strip. Its reach: its widest half side and the point beyond it.
            val reachX = (27f + 16f) * k + 2 * d; val reachY = 27f * k + 2 * d
            FlightGeometry.placeBox(mx, my, f.dockBank * 2.6f, -f.dockPitch * 5f, k, reachX, reachY,
                speedX + speedW + 10 * d, altX - 10 * d, stripBase + 16 * d, if (shelfLine) shelfY else viewFoot(), boxAt)
            val bx = boxAt[0]; val by = boxAt[1]
            val escape = f.boxEscape / 255f; val urgent = f.boxUrgent / 255f
            val outInk = blend(blend(MAGENTA, AMBER, escape), RED, urgent)
            val inInk = blend(blend(GREEN, AMBER, escape), RED, urgent)
            val core = blend(RED, WHITE, .75f)
            val h = (17f + 10f * (1f - e)) * k
            val m = h + 4 * k; val sd0 = boxAt[2]
            boxRect[0] = bx - m - (if (sd0 < 0f) 16 * k else 0f); boxRect[1] = by - m
            boxRect[2] = bx + m + (if (sd0 > 0f) 16 * k else 0f); boxRect[3] = by + m
            // Pushed to its limit, it points on, so a big correction still says which way.
            if (boxAt[2] != 0f) {
                val sd = boxAt[2]
                b.triangle(bx + sd * (h + 16 * k), by, bx + sd * (h + 8 * k), by - 6 * k, bx + sd * (h + 8 * k), by + 6 * k, fade(outInk, presence))
            }
            if (!locked && e > 0f) b.box(bx - h, by - h, 2 * h, 2 * h, 4 * k, fade(outInk, .07f * e * e * presence))
            val since = if (lockAt == 0L) 9f else (now - lockAt) / 1000f
            val snap = if (locked) overshoot(since / .22f) else lit
            val w = h * (1f - .16f * snap); val arm = w * (.42f + .2f * e)
            val bloom = if (locked) exp(-since / .45f) else 0f
            var color = blend(outInk, inInk, lit)
            if (bloom > .02f) color = blend(color, blend(blend(0xFFE6FFF2.toInt(), AMBER, escape), core, urgent), bloom * .6f)
            val strength = (presence * (.7f + .3f * e + .3f * urgent)).coerceAtMost(1f)
            val lw = (1.9f + .5f * e) / 2
            if (lit > 0f) b.box(bx - w, by - w, 2 * w, 2 * w, 6 * k, fade(inInk, (.07f * lit + .2f * bloom) * presence))
            // Dark under it, the bloom, the box, and in an escape under PULL UP a bright core.
            for (pass in 0..3) {
                if ((pass == 1 && bloom <= .02f) || (pass == 3 && urgent <= 0f)) continue
                val hw = when (pass) { 0 -> lw + 1.3f + urgent; 1 -> lw + 3 * bloom; 2 -> lw + .8f * urgent; else -> .6f }
                val c = when (pass) {
                    0 -> fade(NIGHT, ((.55f + .35f * urgent) * strength).coerceAtMost(1f)); 1 -> fade(inInk, .3f * bloom * strength)
                    2 -> fade(color, strength); else -> fade(core, urgent * strength)
                }
                for (sx in intArrayOf(-1, 1)) for (sy in intArrayOf(-1, 1)) {
                    val x = bx + sx * w; val y = by + sy * w
                    b.line(x - sx * arm, y, x, y, 2 * hw * k, c)
                    b.line(x, y, x, y - sy * arm, 2 * hw * k, c)
                }
            }
            val s = h
            escapeChevrons(f, mx, my, bx, by, s)
            // The panel's rings from the box (BoxCue in its FdTunnel.h), at its moments and its sizes: one in the
            // escape's colour as the way out appears and again every 1.3 s while the marker is outside the box,
            // and a green one as a target is taken or the escape ends. Here each has a soft light round it.
            if (f.ringKind != Ring.NoRing && f.ringAge != 65535) {
                val green = f.ringKind == Ring.Green
                val t = f.ringAge / (if (green) 750f else 700f)
                if (t < 1f) {
                    val grow = 1f - (1f - t) * (1f - t) * (1f - t)
                    val r = if (green) 17f * (1f + 1.1f * grow) * k else h + 17f * 1.3f * grow * k
                    val a = if (green) (1f - t) * .8f * presence else (1f - t) * f.ringShow / 255f * escape * presence
                    val ink = if (green) GREEN else blend(AMBER, RED, urgent)
                    val corner = min(r * .35f, (if (green) 10f else 12f) * k)
                    val stroke = (if (green) 2f else 3f) * k
                    b.box(bx - r, by - r, 2 * r, 2 * r, corner, fade(ink, .16f * a), stroke * 2.2f, stroke * 1.2f)
                    b.box(bx - r, by - r, 2 * r, 2 * r, corner, fade(blend(ink, WHITE, .35f), a), stroke)
                }
            }
            // The seconds the marker has been held in the box, as the panel counts them, once three have passed:
            // green while held; let go, the count stays a moment, grey, and fades. In the panel's one place
            // (drawHeldCount): over the nose, where a held box never is, fading out rather than moving wherever
            // the box, the marker or the horizon would touch it.
            val held = if (f.heldSeconds.isFinite()) f.heldSeconds else 0f
            if (held >= 3f) heldLast = held  // A short hold after a long one leaves the long one's count, as the panel's.
            // Quiet where the panel's is (PanelActions: lowOrFinal): on an approach's final, and within 1,000 ft of the
            // ground. The panel still counts there, and sends the count; it only does not show it.
            val nav = Session.nav
            val quiet = (nav.approach and Approach.Flown != 0 && nav.approach and Approach.OnFinal != 0) ||
                (f.heightFt.isFinite() && f.heightFt < 1000f)
            heldShown = (heldShown + (if (held >= 3f && !quiet) dt / .4f else -dt / (if (quiet) .5f else 1.5f))).coerceIn(0f, 1f)
            // Its place is the panel's, in the panel's pixels as the box is (k): its foot two over a near box's half
            // side above the nose. In this display's own units it was placed nearer the nose than the box is large,
            // and a box held round a marker within about 1.7 degrees of the nose (a fast cruise, the simulator's
            // pilot) always touched it, so it never showed.
            // Its height is the figure's own with its one-unit halo; its width the panel's room for "0:00".
            val half = numSmall.capHeight / 2 + d
            val ty = FlightGeometry.heldCountY(cy, k, half)
            val l = cx - 18 * d; val r = cx + 18 * d; val t = ty - half; val bt = ty + half
            // The box with the panel's 4 pixels round it, in its pixels as the box is drawn (its half side + 4).
            val near = s + 4 * k
            val boxIn = bx - near < r && bx + near > l && by - near < bt && by + near > t
            val markerIn = shown && mx - 23 * d < r && mx + 23 * d > l && my - 18 * d < bt && my + 9 * d > t
            var clear = !boxIn && !markerIn
            // The bank figure, where the last frame wrote it: inside the roll scale, as the panel's, which on a phone's
            // smaller scale can come down to the count's place in a turn.
            if (bankLit > .01f && FlightGeometry.touches(l, t, r, bt, bankBox[0], bankBox[1], bankBox[2], bankBox[3])) clear = false
            // And the roll pointer with the slip brick under it (rollScale), which a small phone's scale brings down to it.
            if (FlightGeometry.touches(l, t, r, bt, cx - 30 * d, cy - rollR, cx + 30 * d, cy - rollR + 21.5f * d)) clear = false
            if (eye.direction(heading - 50f, 0f, p, 0) && eye.direction(heading + 50f, 0f, p, 2)) {
                // The horizon: the count's corners all on one side of it, with two pixels to spare.
                val hx = p[2] - p[0]; val hy = p[3] - p[1]; val len = max(1f, hypot(hx, hy))
                val cl = hx * (t - p[1]) - hy * (l - p[0]); val cr = hx * (t - p[1]) - hy * (r - p[0])
                val fl = hx * (bt - p[1]) - hy * (l - p[0]); val fr = hx * (bt - p[1]) - hy * (r - p[0])
                val lo = min(min(cl, cr), min(fl, fr)) / len; val hi = max(max(cl, cr), max(fl, fr)) / len
                clear = clear && (lo > 2 * d || hi < -2 * d)
            }
            heldRoom = (heldRoom + (if (clear) dt else -dt) / .15f).coerceIn(0f, 1f)
            val a = heldShown * heldRoom * presence
            if (a > .01f) {
                val live = held > 0f
                val secs = (if (live) held else heldLast).toInt()
                var n: Int
                if (secs < 60) { n = put(secs); chars[n++] = 's' } else { n = put(secs / 60); chars[n++] = ':'; n = put(secs % 60, n, 2) }
                for (ox in -1..1) for (oy in -1..1) if (ox != 0 || oy != 0)
                    midChars(numSmall, n, cx + ox * d, ty + oy * d, fade(NIGHT, a * .7f), Batch.CENTRE)
                midChars(numSmall, n, cx, ty, fade(if (live) GREEN else DIM, a * (if (live) .95f else .7f)), Batch.CENTRE)
            }
        } else heldShown = 0f
    }
    private var heldRoom = 1f

    /**
     * How strongly the director's commands are drawn (the box, its count, the magenta notches and bugs): its
     * presence, and gone in a recovery from the attitude or the speed, as the panel draws them (ALR-115).
     */
    private fun directorShown(f: Flight) = f.fdPresence / 255f * (1f - f.boxUpset / 255f)

    /** The panel's snap: past 1 and back, over t from 0 to 1. */
    private fun overshoot(t: Float): Float {
        val u = t.coerceIn(0f, 1f) - 1f
        return 1f + 2.70158f * u * u * u + 1.70158f * u * u
    }

    /**
     * The path to fly, as the panel built it, in the shape the panel says by what is set (Path.shape): with a
     * heading and an altitude, a tunnel of gates; with only the way to go, a curtain of two light walls standing
     * on the ground; with only an altitude, a level line to be at. The same points, the same colours.
     *
     * It is fixed in the world and flown through. The panel sends it twice a second from where the aircraft is
     * then; the display holds the last one it was sent and puts it in the eye's frame each frame from where the
     * eye is now, so it moves exactly as the ground does. Every frame of it (a gate, a post, a rung) is at a whole
     * number of `gapM` along the path, so a message sent again, with its first point farther on, puts each
     * where the last put it; what the half-metre steps of the link still move it by is taken out over a moment.
     * A path built again fades out where it was while the new one grows in, as on the panel.
     */
    private fun pathAhead(f: Flight, path: Path, eye: Eye, terrain: Terrain) {
        val origin = { it: Path, out: FloatArray ->
            terrain.toEye(terrain.anchorNow, it.originLatitude * 1e-7, it.originLongitude * 1e-7, eye.altitudeM, out, 0)
        }
        if (!eye.altitudeM.isFinite()) { gatePassed = Float.NaN; return }
        hold.frame(path, eye.altFt, dtNow, origin)
        if (!pathShown(f)) { gatePassed = Float.NaN; return }
        // A path built again measures its gates from a new start: the wave of light for a gate passed is not set
        // off by the count beginning again.
        if (hold.held.path.bornMs != pathBorn) { pathBorn = hold.held.path.bornMs; gatePassed = Float.NaN }
        if (hold.goneFade > 0f && hold.place(hold.gone, eye.altFt, origin)) drawPath(hold.gone, f, eye, ease(hold.goneFade), false)
        if (hold.place(hold.held, eye.altFt, origin)) drawPath(hold.held, f, eye, ease(hold.grow), true) else gatePassed = Float.NaN
    }
    private val hold = PathHold()

    private fun drawPath(h: PathHold.Held, f: Flight, eye: Eye, alpha: Float, now: Boolean) {
        when (h.path.shape) {
            PathShape.Curtain -> curtain(h, f, eye, alpha)
            PathShape.Level -> levelLine(h, f, eye, alpha)
            else -> gates(h, f, eye, alpha, now)
        }
        if (now && h.path.shape != PathShape.Tunnel) gatePassed = Float.NaN
    }

    // The director's path, or with nothing set the curtain along a course to a waypoint (the panel's courseOnly): the
    // panel says either by TunnelShown, with or without the director on.
    private fun pathShown(f: Flight) = f.fdFlags and Fd.TunnelShown != 0 && f.tunnelShow != 0

    private fun ease(t: Float) = t * t * (3f - 2f * t)
    private fun ramp(t: Float) = t.coerceIn(0f, 1f).let { it * it * (3f - 2f * it) }
    private val r = FloatArray(4)

    /**
     * As much of a line between two points in the eye's frame as is in front of the eye: its ends on the screen
     * in seg, and how far along the line they are in cut0 and cut1. False when none of it is.
     */
    private fun eyeLine(eye: Eye, x0: Float, y0: Float, z0: Float, x1: Float, y1: Float, z1: Float): Boolean {
        val d0 = eye.depth(x0, y0, z0); val d1 = eye.depth(x1, y1, z1)
        if (d0 < NEAR_M && d1 < NEAR_M) return false
        cut0 = if (d0 < NEAR_M) (NEAR_M - d0) / (d1 - d0) else 0f
        cut1 = if (d1 < NEAR_M) (NEAR_M - d0) / (d1 - d0) else 1f
        return eye.project(x0 + (x1 - x0) * cut0, y0 + (y1 - y0) * cut0, z0 + (z1 - z0) * cut0, seg, 0) &&
            eye.project(x0 + (x1 - x0) * cut1, y0 + (y1 - y0) * cut1, z0 + (z1 - z0) * cut1, seg, 2)
    }
    private val seg = FloatArray(4); private var cut0 = 0f; private var cut1 = 1f

    /** A rail from one point to another in the eye's frame, its strength running from a0 to a1, cut at the eye. */
    private fun rail(eye: Eye, x0: Float, y0: Float, z0: Float, x1: Float, y1: Float, z1: Float, a0: Float, a1: Float,
                     color: Int, width: Float, glow: Float) {
        if (max(a0, a1) <= .004f || !eyeLine(eye, x0, y0, z0, x1, y1, z1)) return
        val b0 = a0 + (a1 - a0) * cut0; val b1 = a0 + (a1 - a0) * cut1
        if (glow > 0f) b.fadeLine(seg[0], seg[1], seg[2], seg[3], width * 4f, fade(color, glow * b0), fade(color, glow * b1))
        b.fadeLine(seg[0], seg[1], seg[2], seg[3], width, fade(color, b0), fade(color, b1))
    }

    /**
     * Magenta, the way to go while it is not being followed; all of it green while the aircraft is inside, in every
     * shape alike, as on the panel (tunnelColour in its FdTunnel.h). Once only the nearest stretch turned green, and
     * inside the curtain the rest stayed magenta, as if not followed (17 December 2026). `dist` is kept for the
     * callers' fades.
     */
    @Suppress("UNUSED_PARAMETER")
    private fun pathColor(f: Flight, dist: Float) = blend(MAGENTA, GREEN, f.tunnelLit / 255f)

    /** How strongly a part of the path `d` metres along ahead of the eye is drawn: dimmer far off, coming in softly at the end of its reach. */
    private fun pathFar(d: Float) = (1f - .7f * ramp(d / REACH_M)) * ramp((REACH_M - d) / 450f)

    /**
     * The curtain: only the way to go is set, so no height is drawn. Two walls of light along the path, its
     * half-width either side, standing on the ground under each point (the terrain store's, else the ground under
     * the aircraft) and rising out of sight: bright at the foot, gone well above the aircraft. At each frame of the
     * path a light line runs up each wall, and a soft line of light runs along each wall's foot. No floor, no roof.
     * All of it in the path's colour (pathColor), the posts too: green all along while inside.
     */
    private fun curtain(h: PathHold.Held, f: Flight, eye: Eye, alpha: Float) {
        val n = h.n
        groundUnder(f, h, eye)
        val strength = f.tunnelShow / 255f * alpha
        val hm = max(8f, h.path.halfM)
        val gap = if (h.path.gapM > 1f) h.path.gapM else 370f
        val eyeM = eye.altitudeM.toFloat()
        // The top: well above the aircraft whatever its height, so the walls are never seen to end near it.
        var lowest = 0f
        for (i in 0 until n) lowest = min(lowest, min(wallFoot[2 * i], wallFoot[2 * i + 1]) - eyeM)
        val top = h.oy + max(150f, -lowest * .5f)
        for (i in 0 until n) {
            val rx = cos(h.track[i]) * hm; val rz = sin(h.track[i]) * hm
            val dAlong = h.s[i] - h.here
            val a = if (dAlong < -200f || dAlong > REACH_M) 0f else strength * pathFar(max(0f, dAlong))
            for (side in 0..1) {
                val j = 2 * i + side
                val sx = if (side == 0) h.x[i] - rx else h.x[i] + rx; val sz = if (side == 0) h.z[i] - rz else h.z[i] + rz
                val foot = h.oy + wallFoot[j] - eyeM
                wallX[j] = sx; wallZ[j] = sz; wallY[j] = foot; wallTop[j] = max(top, foot + 60f)
                // Close by, the wall's light thins out, so its edge never sweeps across the view.
                wallLight[j] = a * ramp((hypot(sx, sz) - 30f) / 170f)
            }
        }
        // The walls' faint light, between each point and the next: bright at the foot, gone at the top.
        for (i in 0 until n - 1) for (side in 0..1) {
            val j = 2 * i + side; val l = 2 * (i + 1) + side
            if (wallLight[j] <= .004f && wallLight[l] <= .004f) continue
            if (eye.depth(wallX[j], wallY[j], wallZ[j]) < NEAR_M || eye.depth(wallX[l], wallY[l], wallZ[l]) < NEAR_M ||
                eye.depth(wallX[j], wallTop[j], wallZ[j]) < NEAR_M || eye.depth(wallX[l], wallTop[l], wallZ[l]) < NEAR_M) continue
            eye.project(wallX[j], wallY[j], wallZ[j], q, 0); eye.project(wallX[l], wallY[l], wallZ[l], q, 2)
            eye.project(wallX[l], wallTop[l], wallZ[l], q, 4); eye.project(wallX[j], wallTop[j], wallZ[j], q, 6)
            val c0 = pathColor(f, h.s[i] - h.here); val c1 = pathColor(f, h.s[i + 1] - h.here)
            b.shade(q, fade(c0, .2f * wallLight[j]), fade(c1, .2f * wallLight[l]), c1 and 0xffffff, c0 and 0xffffff)
        }
        // The line of light where each wall meets the ground, cut where it passes the eye.
        for (i in 0 until n - 1) for (side in 0..1) {
            val j = 2 * i + side; val l = 2 * (i + 1) + side
            val color = pathColor(f, h.s[i] - h.here)
            rail(eye, wallX[j], wallY[j], wallZ[j], wallX[l], wallY[l], wallZ[l], .85f * wallLight[j], .85f * wallLight[l], color,
                max(1f, 1.3f * d), .26f)
        }
        // At each frame, a light line up each wall, brightest at the ground: at whole numbers of the gap along the
        // path, fixed in the world, each going only as it comes past the eye.
        var at = h.firstFrame(gap)
        while (at <= h.here + REACH_M && h.along(at, r)) {
            val dAlong = at - h.here
            val gj = h.alongJ; val gu = h.alongU
            val ahead = r[0] * sin(r[3]) - r[2] * cos(r[3])
            val a = strength * pathFar(max(0f, dAlong)) * ramp((ahead - 20f) / 90f)
            at += gap
            if (a <= .01f) continue
            val rx = cos(r[3]) * hm; val rz = sin(r[3]) * hm
            for (side in 0..1) {
                val ground = wallFoot[2 * (gj - 1) + side] + (wallFoot[2 * gj + side] - wallFoot[2 * (gj - 1) + side]) * gu
                val sx = if (side == 0) r[0] - rx else r[0] + rx; val sz = if (side == 0) r[2] - rz else r[2] + rz
                val foot = h.oy + ground - eyeM
                if (!eye.project(sx, foot, sz, q, 0) || !eye.project(sx, max(top, foot + 60f), sz, q, 2)) continue
                val x0 = q[0]; val y0 = q[1]; val x1 = q[2]; val y1 = q[3]
                val post = pathColor(f, dAlong)
                b.fadeLine(x0, y0, x1, y1, 5 * d, fade(post, .10f * a), post and 0xffffff)
                b.fadeLine(x0, y0, x0 + (x1 - x0) * .7f, y0 + (y1 - y0) * .7f, max(1f, 1.1f * d), fade(post, .75f * a), post and 0xffffff)
                b.circle(x0, y0, 2.2f * d, fade(post, .5f * a), feather = 3 * d)
            }
        }
    }

    /**
     * The ground under each wall's foot, in metres above the geoid, worked out once for each set of points the panel
     * sends (and again while some of it is still to come from the terrain store): the store's height there, else
     * the ground under the aircraft, from its height above it.
     */
    private fun groundUnder(f: Flight, h: PathHold.Held, eye: Eye) {
        val path = h.path
        val now = Session.link.now()
        val n = h.n
        if (path.bornMs == groundFor && path.startM == groundFrom && n == groundCount && (groundWhole || now - groundAt < 2000)) return
        groundFor = path.bornMs; groundFrom = path.startM; groundCount = n; groundAt = now; groundWhole = true
        val under = if (f.heightFt.isFinite() && f.heightSource != HeightSource.NoHeight) eye.altitudeM.toFloat() - f.heightFt * .3048f else 0f
        val lat0 = path.originLatitude * 1e-7; val lon0 = path.originLongitude * 1e-7
        val perLon = 111320.0 * cos(Math.toRadians(lat0))
        val hm = max(8f, path.halfM)
        for (i in 0 until n) {
            val g = path.points[i]
            val t = Math.toRadians(g.track * .01)
            val rx = cos(t) * hm; val rn = -sin(t) * hm      // Right of the track: east by cos, north by -sin.
            for (side in 0..1) {
                val e = g.east * .5 + (if (side == 0) -rx else rx); val nn = g.north * .5 + (if (side == 0) -rn else rn)
                val m = Native.groundM(lat0 + nn / 111320.0, lon0 + e / perLon)
                if (m.isFinite()) wallFoot[2 * i + side] = m else { wallFoot[2 * i + side] = under; groundWhole = false }
            }
        }
    }
    private var groundFor = -1L; private var groundFrom = Float.NaN; private var groundCount = 0; private var groundAt = 0L
    private var groundWhole = false
    private val wallFoot = FloatArray(2 * 64)
    private val wallX = FloatArray(2 * 64); private val wallY = FloatArray(2 * 64); private val wallZ = FloatArray(2 * 64)
    private val wallTop = FloatArray(2 * 64); private val wallLight = FloatArray(2 * 64)

    /**
     * The level line: only the altitude is set, so nothing lateral is drawn but the way the aircraft is going.
     * The director's climb or descent is a thin magenta line up or down to it; then a luminous line at the altitude,
     * with a short rung across it at each frame of the path, its half-width either side: be at this height. The lane
     * is ice, the altitude asked for, and goes green all along only once the aircraft is in the lane, as on the panel.
     */
    private fun levelLine(h: PathHold.Held, f: Flight, eye: Eye, alpha: Float) {
        val n = h.n
        val strength = f.tunnelShow / 255f * alpha
        val hm = max(8f, h.path.halfM)
        val gap = if (h.path.gapM > 1f) h.path.gapM else 370f
        // The level is the altitude selected, where one is being climbed or descended to: the path is sent only a
        // little way ahead, so on a long climb its last point is still on the slope, and is no level at all.
        val toSelected = f.selectedAltitude in ALT_LOW..ALT_HIGH && h.path.originAltFt.isFinite() &&
            (f.fdVertical == Vertical.Altitude || f.fdVertical == Vertical.VerticalSpeed || f.fdVertical == Vertical.LevelChange)
        val level = if (toSelected) f.selectedAltitude - h.path.originAltFt else h.path.points[n - 1].up.toFloat()
        val halfFt = hm / .3048f
        val inLane = f.tunnelLit / 255f *
            ((1.15f * halfFt - abs(h.path.originAltFt + level - eye.altFt)) / (.15f * halfFt)).coerceIn(0f, 1f)
        @Suppress("UNUSED_PARAMETER")
        fun color(flat: Boolean, dist: Float) = if (flat) blend(ICE, GREEN, inLane) else MAGENTA
        fun light(i: Int): Float {
            val dAlong = h.s[i] - h.here
            if (dAlong < -200f || dAlong > REACH_M) return 0f
            // Close by the line thins out, as on the panel: under the aircraft it would only run down through the ladder.
            return strength * pathFar(max(0f, dAlong)) * ramp((hypot(h.x[i], h.z[i]) - 40f) / 220f)
        }
        for (i in 0 until n - 1) {
            val flat = abs(h.path.points[i].up - level) <= 20 && abs(h.path.points[i + 1].up - level) <= 20
            val a0 = light(i); val a1 = light(i + 1)
            val c = color(flat, h.s[i] - h.here)
            if (flat) rail(eye, h.x[i], h.y[i], h.z[i], h.x[i + 1], h.y[i + 1], h.z[i + 1], .95f * a0, .95f * a1, c, max(1f, 1.6f * d), .26f)
            else rail(eye, h.x[i], h.y[i], h.z[i], h.x[i + 1], h.y[i + 1], h.z[i + 1], .5f * a0, .5f * a1, c, max(1f, d), 0f)
        }
        // The rungs, at whole numbers of the gap along the path: fixed in the world, each going only as it comes past.
        var at = h.firstFrame(gap)
        while (at <= h.here + REACH_M && h.along(at, r)) {
            val dAlong = at - h.here
            val gj = h.alongJ
            at += gap
            val ahead = r[0] * sin(r[3]) - r[2] * cos(r[3])
            val a = strength * pathFar(max(0f, dAlong)) * ramp((ahead - 10f) / 70f)
            if (a <= .01f) continue
            val flat = abs(h.path.points[gj].up - level) <= 20 && abs(h.path.points[gj - 1].up - level) <= 20
            // Rungs on the level only, as on the panel: a climb or a descent is its one line.
            if (!flat) continue
            val rx = cos(r[3]) * hm; val rz = sin(r[3]) * hm
            val c = color(flat, dAlong)
            val k = .8f
            rail(eye, r[0] - rx, r[1], r[2] - rz, r[0] + rx, r[1], r[2] + rz, k * a, k * a, c, max(1f, 1.1f * d), .18f)
        }
    }

    /**
     * The tunnel: a row of gates in the sky to fly through, fixed in the world at every `gapM` along the path, out
     * to the end of its reach, joined by rails along their corners and a faint floor. Each is a thin whole frame,
     * as a pathway box is: no pane and no corners, which are the director's box's shape. Far ones are dimmer; a new
     * one comes in softly at the far end; each stays until it is flown
     * through, going only in its last few tens of metres, by which time its frame is past the edges of the view.
     */
    private fun gates(h: PathHold.Held, f: Flight, eye: Eye, alpha: Float, now: Boolean) {
        val n = h.n
        val strength = f.tunnelShow / 255f * alpha
        val lit = f.tunnelLit / 255f
        val hm = max(8f, h.path.halfM)
        val gap = if (h.path.gapM > 1f) h.path.gapM else 370f
        // A slow light runs down the corridor, away from the aircraft, once every two and a half seconds:
        // the path reads as one thing going somewhere, not frames hung in the air.
        val runAt = (corridor % 2.5f) / 2.5f * (REACH_M + 800f) - 400f
        fun run(dAlong: Float) = .22f * exp(-((dAlong - runAt) / 420f).let { it * it })

        // The gates: where each is, and how strongly it is drawn.
        var count = 0
        var firstAhead = Float.NaN
        var at = h.firstFrame(gap)
        while (at <= h.here + REACH_M && count < GATES && h.along(at, r)) {
            val s = at
            at += gap
            val dAlong = s - h.here
            val ahead = r[0] * sin(r[3]) - r[2] * cos(r[3])
            val near = ramp((ahead - 10f) / 55f)
            if (near <= 0f) continue
            if (firstAhead.isNaN()) firstAhead = s
            val k = count
            val rx = cos(r[3]) * hm; val rz = sin(r[3]) * hm
            // Top left, top right, bottom right, bottom left.
            gateEye[12 * k] = r[0] - rx; gateEye[12 * k + 1] = r[1] + hm; gateEye[12 * k + 2] = r[2] - rz
            gateEye[12 * k + 3] = r[0] + rx; gateEye[12 * k + 4] = r[1] + hm; gateEye[12 * k + 5] = r[2] + rz
            gateEye[12 * k + 6] = r[0] + rx; gateEye[12 * k + 7] = r[1] - hm; gateEye[12 * k + 8] = r[2] + rz
            gateEye[12 * k + 9] = r[0] - rx; gateEye[12 * k + 10] = r[1] - hm; gateEye[12 * k + 11] = r[2] - rz
            val order = ((s - firstAhead) / gap).roundToInt()
            // The brightening after a gate flown through reaches each gate a little after the one before it.
            val wave = ((ripple - order * .085f) / .42f).let { if (it <= 0f || it >= 1f) 0f else sin(it * PI.toFloat()) }
            gateLight[k] = strength * near * pathFar(max(0f, dAlong)) * min(1f, .95f + .55f * wave + run(dAlong))
            gateWave[k] = wave
            gateDist[k] = sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2])
            gateAlong[k] = dAlong
            count++
        }
        if (now) {
            // The nearest gate ahead is suddenly the next one: the last was flown through. If the panel had the
            // path lit, a soft brightening runs away down the gates ahead, once.
            if (!gatePassed.isNaN() && !firstAhead.isNaN() && firstAhead > gatePassed + gap * .5f && lit > .6f) ripple = 0f
            gatePassed = firstAhead
        }

        // The rails along the corners and the floor between them, a piece between each two points, so they follow
        // the path round a turn. Close by they thin out, so they never cross the attitude in a large X.
        for (i in 0 until n - 1) {
            val d0 = h.s[i] - h.here; val d1 = h.s[i + 1] - h.here
            if (d1 < -100f || d0 > REACH_M) continue
            for (e in 0..1) {
                val j = i + e
                val rx = cos(h.track[j]) * hm; val rz = sin(h.track[j]) * hm
                val o = 12 * e
                railEye[o] = h.x[j] - rx; railEye[o + 1] = h.y[j] + hm; railEye[o + 2] = h.z[j] - rz
                railEye[o + 3] = h.x[j] + rx; railEye[o + 4] = h.y[j] + hm; railEye[o + 5] = h.z[j] + rz
                railEye[o + 6] = h.x[j] + rx; railEye[o + 7] = h.y[j] - hm; railEye[o + 8] = h.z[j] + rz
                railEye[o + 9] = h.x[j] - rx; railEye[o + 10] = h.y[j] - hm; railEye[o + 11] = h.z[j] - rz
                val dist = hypot(h.x[j], h.z[j])
                val dj = if (e == 0) d0 else d1
                railLight[e] = strength * pathFar(max(0f, dj)) * (1f + run(dj)) * ramp((dist - 70f) / 280f)
            }
            if (railLight[0] <= .004f && railLight[1] <= .004f) continue
            val color = pathColor(f, d0)
            // The floor: bottom right and bottom left here, then there.
            var whole = true
            for (c in intArrayOf(6, 9, 18, 21)) if (eye.depth(railEye[c], railEye[c + 1], railEye[c + 2]) < NEAR_M) whole = false
            if (whole) {
                eye.project(railEye[9], railEye[10], railEye[11], q, 0); eye.project(railEye[6], railEye[7], railEye[8], q, 2)
                eye.project(railEye[18], railEye[19], railEye[20], q, 4); eye.project(railEye[21], railEye[22], railEye[23], q, 6)
                val c0 = fade(color, .07f * railLight[0]); val c1 = fade(color, .07f * railLight[1])
                b.shade(q, c0, c0, c1, c1)
            }
            for (c in 0..3) {
                val floor = c >= 2
                val k = if (floor) .55f else .2f
                rail(eye, railEye[3 * c], railEye[3 * c + 1], railEye[3 * c + 2], railEye[12 + 3 * c], railEye[12 + 3 * c + 1], railEye[12 + 3 * c + 2],
                    k * railLight[0], k * railLight[1], color, (if (floor) 1.4f else 1f) * d, .07f / k)
            }
        }

        // The gates, far to near.
        for (k in count - 1 downTo 0) {
            val a0 = min(1f, gateLight[k])
            if (a0 <= .004f) continue
            val dist = gateDist[k]; val wave = gateWave[k]
            val color = pathColor(f, gateAlong[k])
            val o = 12 * k
            var whole = true
            for (c in 0..3) if (eye.depth(gateEye[o + 3 * c], gateEye[o + 3 * c + 1], gateEye[o + 3 * c + 2]) < NEAR_M) whole = false
            if (!whole) {
                // Partly behind the eye (crabbing past one close by): its frame alone, cut where it passes.
                for (c in 0..3) {
                    val m = (c + 1) % 4
                    rail(eye, gateEye[o + 3 * c], gateEye[o + 3 * c + 1], gateEye[o + 3 * c + 2], gateEye[o + 3 * m], gateEye[o + 3 * m + 1],
                        gateEye[o + 3 * m + 2], .5f * a0, .5f * a0, color, max(1f, .8f * d), .2f)
                }
                continue
            }
            for (c in 0..3) eye.project(gateEye[o + 3 * c], gateEye[o + 3 * c + 1], gateEye[o + 3 * c + 2], q, 2 * c)
            // The farthest, seen small round the box, thin out: the rails carry the path on to the end of its reach,
            // and a stack of little squares would only crowd the box.
            val small = ramp((hypot(q[4] - q[0], q[5] - q[1]) / 2 - 12 * d) / (16 * d))
            if (small <= 0f) continue
            val a = a0 * small
            // A whole thin frame, as a pathway box is drawn, and as the panel's (drawTunnel): corners are the
            // director's box's shape and nothing else's. A little thicker as it comes close, and brighter as it
            // is flown through.
            val width = max(1f, (380f * d / dist).coerceIn(.9f * d, 1.8f * d) * (1f + .35f * wave))
            for (c in 0..3) {
                val x0 = q[2 * c]; val y0 = q[2 * c + 1]
                val nx = q[2 * ((c + 1) % 4)]; val ny = q[2 * ((c + 1) % 4) + 1]
                b.line(x0, y0, nx, ny, width, fade(color, .75f * a))
            }
        }
    }
    private val gateEye = FloatArray(12 * GATES); private val railEye = FloatArray(24); private val railLight = FloatArray(2)
    private val gateLight = FloatArray(GATES); private val gateWave = FloatArray(GATES)
    private val gateDist = FloatArray(GATES); private val gateAlong = FloatArray(GATES)
    private val q = FloatArray(8)
    private var pathBorn = 0L
    private var gatePassed = Float.NaN   // How far along the path the nearest gate ahead was last frame.
    private var corridor = 0f        // Seconds, for the light that runs down the gates.

    /**
     * The way out of an alert, as the panel draws it (drawAlerts): chevrons pointing it, beside the banner on both
     * sides, level with its words. A caution with a way out shows one steady amber chevron each side; a warning three
     * red ones each side that light in turn the way to go (none, one, two, three, three), timed from when the panel
     * raised it. `left` and `right` are the banner's edges, `my` the middle of its words.
     */
    private fun cues(f: Flight, left: Float, right: Float, my: Float) {
        if (f.alertCue == AlertCue.NoCue || f.alertLevel < AlertLevel.Caution) return
        val warning = f.alertLevel == AlertLevel.Warning
        val ax = when (f.alertCue) { AlertCue.Left -> -1f; AlertCue.Right -> 1f; else -> 0f }
        val ay = when (f.alertCue) { AlertCue.Up -> -1f; AlertCue.Down -> 1f; else -> 0f }
        val now = Session.link.now()
        if (f.alertSerial != cueSerial) { cueSerial = f.alertSerial; cueBorn = now - f.alertAge }
        if (!warning) {
            chevron(left - 22 * d, my, ax, ay, 7f, 11f, 4f, AMBER)
            chevron(right + 22 * d, my, ax, ay, 7f, 11f, 4f, AMBER)
            return
        }
        val lit = ((now - cueBorn) / 130 % 5).toInt()
        val sideways = ax != 0f
        val pitch = 13 * d
        for (side in intArrayOf(-1, 1)) {
            val groupX = if (side < 0) left - (if (sideways) 34 else 30) * d else right + (if (sideways) 34 else 30) * d
            for (i in 0..2) {
                // i counts in the direction of travel.
                chevron(groupX + ax * (i - 1) * pitch, my + ay * (i - 1) * pitch * .85f, ax, ay,
                    if (sideways) 9f else 7f, if (sideways) 13f else 12f, 5f, if (i < lit) RED else fade(RED, 9 / 32f))
            }
        }
    }

    /** One chevron centred on (x, y), pointing along (ax, ay): `reach` tail to tip, `spread` to each side, `weight` thick (the panel's chevron). */
    private fun chevron(x: Float, y: Float, ax: Float, ay: Float, reach: Float, spread: Float, weight: Float, c: Int) {
        val back = -(reach + weight) / 2 * d; val tip = back + reach * d; val wt = weight * d; val sp = spread * d
        fun px(along: Float, across: Float) = x + ax * along - ay * across
        fun py(along: Float, across: Float) = y + ay * along + ax * across
        for (side in intArrayOf(-1, 1)) {
            val s = side * sp
            b.quad(px(back, s), py(back, s), px(back + wt, s), py(back + wt, s), px(tip + wt, 0f), py(tip + wt, 0f), px(tip, 0f), py(tip, 0f), c)
        }
    }
    private var cueSerial = -1; private var cueBorn = 0L

    /**
     * In an escape from the ground ahead, as on the panel (FdTunnel.h, BoxCue::arrow): from the path marker toward
     * the box, three chevrons in the escape's colour that light in turn, timed from when the escape began. Each
     * needs room between the marker and the box, so they are swallowed one by one as the marker closes, and none
     * is left once it is in.
     */
    private fun escapeChevrons(f: Flight, mx: Float, my: Float, bx: Float, by: Float, half: Float) {
        val escaping = f.fdFlags and Fd.Escaping != 0
        val now = Session.link.now()
        if (escaping && !escapeWas) escapeBorn = now
        escapeWas = escaping
        val strength = f.boxEscape / 255f * directorShown(f)  // Gone in a recovery, as the box is.
        val dist = hypot(bx - mx, by - my)
        if (strength <= 0f || f.fdFlags and Fd.BoxLock != 0 || dist < 1f) return
        val ux = (bx - mx) / dist; val uy = (by - my) / dist
        val ink = blend(AMBER, RED, f.boxUrgent / 255f)
        val beat = ((now - escapeBorn) / 130 % 5).toInt()  // None, one, two, three, three.
        val sz = 9 * d
        for (i in 0..2) {
            val at = (32 + 15 * i) * d
            val room = dist - half - 4 * d - (at + 8 * d)
            if (room <= 0f) break
            val shown = min(1f, room / (7 * d)) * strength
            val x = mx + ux * at; val y = my + uy * at
            val c = fade(if (i < beat) blend(ink, WHITE, .75f) else ink, shown)
            // A dark chevron under each, so it reads over snow and over a bright sky.
            val under = fade(NIGHT, .7f * shown)
            stroke(x - ux * sz - uy * sz, y - uy * sz + ux * sz, x, y, 6 * d, under)
            stroke(x - ux * sz + uy * sz, y - uy * sz - ux * sz, x, y, 6 * d, under)
            stroke(x - ux * sz - uy * sz, y - uy * sz + ux * sz, x, y, 3 * d, c)
            stroke(x - ux * sz + uy * sz, y - uy * sz - ux * sz, x, y, 3 * d, c)
        }
    }
    private var escapeWas = false; private var escapeBorn = 0L

    // ---- The panel's glass ---------------------------------------------------------------------------
    /**
     * One of the panel's sheets (FlightScreen.h's sheet()): dark glass with rounded corners over the outside
     * view, a hairline round it and a faint light along its top edge. The view goes on behind it, out of focus.
     */
    private fun sheetGlass(x: Float, y: Float, sw: Float, sh: Float) {
        val r = 10 * d
        b.glass(x, y, sw, sh, r, SHEET, 4.5f)
        b.box(x, y, sw, sh, r, SHEET_EDGE, hair())
        b.rect(x + r, y, sw - 2 * r, hair(), SHEET_TOP)
    }

    /** Where the outside view ends at the foot: over the bar. */
    private fun viewFoot() = navTop - 4 * d

    /** The lowest a word laid over the view may reach: over the shelf while a line is written on it, else over the bar. */
    private fun wordsFoot() = (if (shelfLine) shelfY else navTop) - 4 * d

    /** The director's colour: magenta, the escape's amber while it flies one, red when the escape is urgent. */
    private fun directorInk(f: Flight) = blend(blend(MAGENTA, AMBER, f.boxEscape / 255f), RED, f.boxUrgent / 255f)

    /** Which of the director's three targets are set: each may be unset on its own. */
    private fun headingSet(f: Flight) = f.fdFlags and Fd.On != 0 && f.fdLateral == Lateral.Heading
    private fun altitudeSet(f: Flight) = f.fdFlags and Fd.On != 0 && f.selectedAltitude in ALT_LOW..ALT_HIGH &&
        f.fdVertical != Vertical.Unset && f.fdVertical != Vertical.Glide
    private fun speedSet(f: Flight) = f.selectedSpeed > 0

    // ---- Speed -----------------------------------------------------------------------------------------
    /**
     * The speed column, as the panel's: the selected speed in its head (heads()), the airspeed tape, and under a
     * rule true airspeed and groundspeed. The scale is along the column's inner edge, its coloured ranges at the
     * edge itself. A tap on the tape opens the speed's sheet; a drag sets the speed where the finger takes the bug.
     */
    private fun speedTape(f: Flight, fresh: Boolean) {
        val x = speedX; val tw = speedW
        sheetGlass(x, colTop, tw, speedFoot - colTop)
        b.rect(x + 10 * d, tapeTop, tw - 20 * d, hair(), LINE)
        if (fresh) hit(x - 6 * d, tapeTop, tw + 12 * d, tapeFoot - tapeTop, A_SPEED_TAPE)
        // The pod's SHT41 gone: what the true airspeed takes its temperature from instead, at the foot of the tape,
        // where the altitude side says CABIN STATIC (the panel's AirTempFeed decides; this only names it).
        val footWord = fresh && f.airTemp and AirTemp.StandIn != 0
        val bottom = if (footWord) tapeFoot - 20 * d else tapeFoot
        if (footWord) label(airTempWord(f.airTemp), x + tw / 2, tapeFoot - 10 * d, AMBER, Batch.CENTRE)
        b.rect(x + 10 * d, tapeFoot, tw - 20 * d, hair(), LINE)
        val rowA = tapeFoot + 13 * d; val rowB = tapeFoot + 37 * d
        label("TAS", x + 10 * d, rowA)
        if (fresh && f.valid and Valid.Tas != 0 && f.tasKt.isFinite()) midChars(numRow, put(f.tasKt.roundToInt()), x + tw - 10 * d, rowA, INK, Batch.RIGHT)
        else mid(numRow, "– –", x + tw - 10 * d, rowA, FAINT, Batch.RIGHT)
        label("GS", x + 10 * d, rowB)
        if (fresh && f.valid and Valid.Gs != 0 && f.gsKt.isFinite()) midChars(numRow, put(f.gsKt.roundToInt()), x + tw - 10 * d, rowB, INK, Batch.RIGHT)
        else mid(numRow, "– –", x + tw - 10 * d, rowB, FAINT, Batch.RIGHT)

        val bx = x + 5 * d; val bw = tw - 25 * d; val bh = 42 * d
        val ok = fresh && f.valid and Valid.Ias != 0 && f.iasKt.isFinite()
        if (!ok) {
            // Why there is none, in the panel's own word.
            val why = if (!fresh) "NO DATA" else if (f.iasWord.isNotEmpty() && f.iasWord != "LIVE") f.iasWord else "INOP"
            readout(bx, cy - bh / 2, bw, bh, 1)
            mid(numBig, "– –", bx + bw / 2, cy, FAINT, Batch.CENTRE)
            label(why, x + tw / 2, cy + bh / 2 + 16 * d, AMBER, Batch.CENTRE)
            return
        }
        val v = max(0f, f.iasKt)
        val per = 2.6f * d
        val xs = x + tw - 10 * d                // Where the ticks end: the coloured ranges are outside them.
        val reach = min(cy - tapeTop, bottom - cy)
        b.clip(x, tapeTop, tw, bottom - tapeTop)
        // The aircraft's own speeds, from the panel's aircraft profile: a lit bar along the column's edge.
        if (Session.haveStatus) {
            val a = Session.status.profile
            val stall = a[0]; val caution = a[1]; val never = a[2]
            if (stall > 0f && caution > stall && never > caution) {
                band(x + tw - 5 * d, 3 * d, stall, caution, v, per, GREEN)
                band(x + tw - 5 * d, 3 * d, caution, never, v, per, AMBER)
                band(x + tw - 5 * d, 3 * d, never, never + 400f, v, per, RED)
                if (a[11] > a[10] && a[10] > 0f) band(x + tw - 9 * d, 2f * d, a[10], a[11], v, per, fade(WHITE, .8f))
                reference(x + 6 * d, xs, a[12], v, per, "R", f.refRotate, reach)
                reference(x + 6 * d, xs, a[13], v, per, "Y", f.refClimb, reach)
                reference(x + 6 * d, xs, a[9], v, per, "REF", f.refApproach, reach)
                // Best glide, the speed to hold with the engine out: always marked.
                reference(x + 6 * d, xs, a[3], v, per, "G", 255, reach)
            }
        }
        val span = max(cy - tapeTop, bottom - cy) / per
        var t = max(0, (floor((v - span) / 5f).toInt()) * 5)
        while (t <= v + span + 5) {
            val y = cy - (t - v) * per
            val a = edgeFade(y, tapeTop, bottom)
            if (t % 10 == 0) {
                b.rect(xs - 11 * d, y - .65f * d, 11 * d, 1.3f * d, fade(INK, .7f * a * near(y)))
                midChars(numTape, put(t), xs - 16 * d, y, fade(INK, near(y) * a), Batch.RIGHT)
            } else b.rect(xs - 6 * d, y - .5f * d, 6 * d, d, fade(DIM, a * near(y)))
            t += 5
        }
        // The speed the flight director holds on its own (FLC at the profile's speed, a glide, an escape's climb): a
        // magenta notch at the column's edge, held at the tape's end off the scale. Holding the selected speed, the
        // bug says it, and the notch is not drawn over it.
        val selected = if (dragAxis() == AXIS_SPEED) dragValue else if (askedSpeedFresh()) askedSpeed.toFloat() else if (speedSet(f)) f.selectedSpeed.toFloat() else Float.NaN
        if (f.fdFlags and Fd.On != 0 && f.speedTarget.isFinite() && !(selected.isFinite() && abs(f.speedTarget - selected) < 1f)) {
            val y = (cy - (f.speedTarget - v) * per).coerceIn(tapeTop + 10 * d, bottom - 10 * d)
            val r = x + tw - d; val c = fade(directorInk(f), directorShown(f))
            b.quad(r, y - 9 * d, r, y, r - 5 * d, y, r - 7 * d, y - 9 * d, c)
            b.quad(r, y + 9 * d, r, y, r - 5 * d, y, r - 7 * d, y + 9 * d, c)
        }
        // The selected speed's bug, the altitude bug's twin on this column's edge: ice on the way, green once held.
        if (selected.isFinite()) {
            val y = (cy - (selected - v) * per).coerceIn(tapeTop + 10 * d, bottom - 10 * d)
            tapeBug(x + tw - d, -1f, y, blend(ICE, GREEN, f.speedLit / 255f))
        }
        b.unclip()
        speedTrend(f, x + tw, per)

        // The reading: the panel's, whole knots in a dark box that points at the scale.
        heldReadout(bx, cy - bh / 2, bw, bh, 1, HeldReadings.SPEED)
        // At or past the never-exceed speed of the panel's aircraft profile the figure itself is red.
        val never = if (Session.haveStatus) Session.status.profile[2] else 0f
        val ink = if (never > 0f && f.iasKt >= never) RED else INK
        midChars(numBig, put(v.roundToInt()), bx + bw / 2, cy, ink, Batch.CENTRE)
    }

    private fun airTempWord(bits: Int) = when {
        bits and AirTemp.StandardDay != 0 -> "OAT ISA"
        bits and AirTemp.PodBox != 0 -> "OAT POD BOX"
        else -> "OAT CABIN"
    }

    /**
     * The outside air's temperature, in its cell under the speed column, as the panel's (drawOutsideAir): the air the
     * true airspeed above is worked from, and the first figure looked at for ice. Dashes with no temperature measured
     * (the standard day the true airspeed then takes is not a reading); in amber from a stand-in, which the foot of
     * the tape names. The panel decides both (Flight's `airTemp`). Whole degrees, moved only once three quarters of a
     * degree from what is written.
     */
    private fun outsideAir(f: Flight, fresh: Boolean) {
        val x = speedX; val tw = speedW; val ch = 24 * d; val my = airY + ch / 2
        sheetGlass(x, airY, tw, ch)
        label("OAT", x + 10 * d, my)
        val right = x + tw - 10 * d
        if (!fresh || f.airTemp and AirTemp.Measured == 0 || f.valid and Valid.OutsideAir == 0) {
            mid(numRow, "– –", right, my, FAINT, Batch.RIGHT)
            return
        }
        airKept = steady(airKept, f.outsideAirC10 / 10f)
        val unitW = mid(word, "°C", right, my, DIM, Batch.RIGHT)
        midChars(numRow, put(airKept.toInt()), right - unitW - 3 * d, my, if (f.airTemp and AirTemp.Amber != 0) AMBER else INK, Batch.RIGHT)
    }
    private var airKept = Float.NaN

    /**
     * A figure rounded to whole units and steady, as the panel's steadyFigure: it moves only once the value is more
     * than three quarters of a unit from the one written, so noise never flickers it between two. `kept` is the one
     * last written, not a number before the first.
     */
    private fun steady(kept: Float, value: Float): Float =
        if (!kept.isFinite() || abs(value - kept) > .75f) (if (value < 0f) -floor(-value + .5f) else floor(value + .5f)) else kept

    // ---- The wind ------------------------------------------------------------------------------------
    /**
     * The wind, as the panel shows it (FlightScreen.h: stepWind, drawWindUnderWings, drawStripWind). Under the left
     * wing the headwind, its arrow down, or the tailwind, its arrow up; under the right wing the crosswind, its arrow
     * the way the air goes across; on the heading strip the whole wind's speed at the bearing it comes from. In
     * flight, from a learned wind of 3 kt until it is under 2 kt; they fade in and out, never blink. What fades out
     * is the last wind shown. Once a frame, before anything that draws it.
     */
    private fun stepWind(f: Flight, fresh: Boolean, dt: Float) {
        // Not in a car (DRIVING): its airspeed against the GPS is no wind aloft.
        val known = fresh && f.state and State.Flying != 0 && f.state and State.Booting == 0 && f.chips and Chip.Driving == 0 &&
            f.valid and Valid.Wind != 0 &&
            f.valid and Valid.TrueHeading != 0 && f.windNorthKt.isFinite() && f.windEastKt.isFinite() && f.trueHeading.isFinite()
        val kt = if (known) hypot(f.windNorthKt, f.windEastKt) else 0f
        windOn = known && kt >= (if (windOn) 2f else 3f)
        windLit = (windLit + (if (windOn) dt / .6f else -dt / .4f)).coerceIn(0f, 1f)
        if (windOn) {
            windShownKt = kt
            // The way it blows, against the nose: 0 straight ahead (a tailwind), right positive.
            windShownAngle = Geo.wrap180(Math.toDegrees(atan2(f.windEastKt.toDouble(), f.windNorthKt.toDouble())).toFloat() - f.trueHeading)
        }
        // Whole knots, each moved only once it is three quarters of a knot from what is written: the headwind positive, the crosswind
        // positive blowing to the right.
        val a = Math.toRadians(windShownAngle.toDouble())
        windHeadKept = steady(windHeadKept, -windShownKt * cos(a).toFloat())
        windCrossKept = steady(windCrossKept, windShownKt * sin(a).toFloat())
        windShown = ramp(windLit) * (1f - (if (fresh) f.boxUpset / 255f else 0f))
        // Where each figure is, for the ladder to leave out a rung it would cut (windCovers).
        for (side in 0..1) {
            val value = abs((if (side == 0) windHeadKept else windCrossKept).toInt())
            val w = (if (value != 0) (WIND_ARROW_W + 4) * d else 0f) + numSmall.width(chars, put(value))
            windAt[2 * side] = if (side == 0) cx - WIND_IN * d - w else cx + WIND_IN * d
            windAt[2 * side + 1] = w
        }
    }
    private var windOn = false; private var windLit = 0f; private var windShown = 0f
    private var windShownKt = 0f; private var windShownAngle = 0f
    private var windHeadKept = Float.NaN; private var windCrossKept = Float.NaN
    private val windAt = FloatArray(4)  // Each figure's left and width: the headwind's, then the crosswind's.
    private fun windY() = cy + 13 * d    // In the groove under each wing, its middle just below the wing's drop.

    /** Whether the figures, while they show, cover any of a box: the pitch ladder leaves out a rung they would cut. */
    private fun windCovers(x0: Float, y0: Float, x1: Float, y1: Float): Boolean {
        if (windShown <= .3f || y1 < windY() - 9 * d || y0 > windY() + 9 * d) return false
        for (side in 0..1) if (x1 >= windAt[2 * side] - 4 * d && x0 <= windAt[2 * side] + windAt[2 * side + 1] + 4 * d) return true
        return false
    }

    /**
     * The headwind and the crosswind under the wings, in quiet figures as the pitch beside the right wing is: whole
     * knots, under a knot 0 with no arrow. The two never trade places. Only a recovery fades them, as it does the
     * director's box; the path marker and the box are drawn over them.
     */
    private fun windUnderWings(f: Flight) {
        if (windShown <= .01f) return
        val y = windY()
        val a = windShown * .875f
        for (side in 0..1) {
            val signed = (if (side == 0) windHeadKept else windCrossKept).toInt()
            val value = abs(signed)
            var fx = windAt[2 * side]
            if (value != 0) {
                val ax = fx + WIND_ARROW_W * d / 2
                // Down, coming at the aircraft: a headwind. Across, the way the air goes.
                if (side == 0) windArrow(ax, y, 0f, if (signed > 0) 1f else -1f, a) else windArrow(ax, y, if (signed > 0) 1f else -1f, 0f, a)
                fx += (WIND_ARROW_W + 4) * d
            }
            val n = put(value)
            midChars(numSmall, n, fx + d, y + d, fade(NIGHT, .5f * windShown))
            midChars(numSmall, n, fx, y, fade(INK, a))
        }
    }

    /** An arrow the way the air goes, `dx`, `dy` its direction on the screen: a line with a dark halo, as the wings are. */
    private fun windArrow(x: Float, y: Float, dx: Float, dy: Float, a: Float) {
        val reach = 5.5f * d; val head = 3.6f * d
        val tx = x - dx * reach; val ty = y - dy * reach; val hx = x + dx * reach; val hy = y + dy * reach
        for (pass in 0..1) {
            val w = (if (pass == 0) 5.2f else 2.2f) * d
            val c = if (pass == 0) fade(NIGHT, a * .6f) else fade(INK, a)
            b.line(tx, ty, hx, hy, w, c)
            b.line(hx, hy, hx - dx * head - dy * head, hy - dy * head + dx * head, w, c)
            b.line(hx, hy, hx - dx * head + dy * head, hy - dy * head - dx * head, w, c)
        }
    }

    /**
     * The whole wind on the heading strip, as the panel's (drawStripWind): its speed at the bearing it comes from, in
     * the bugs' row, moving with the scale as they do, so where it stands says where the wind is from; no arrow. Past
     * the scale's end it is held there with the strip's arrow beyond it, as a bug is, its speed inward of it. Under the
     * heading box's pointer it fades, and where the rate of turn or the time to the heading is written. Drawn under
     * the bugs.
     */
    private fun stripWind(x: Float, sw: Float, base: Float, per: Float) {
        if (windLit <= .01f) return
        val from = Geo.wrap180(windShownAngle + 180f)
        val raw = cx + from * per
        val px = raw.coerceIn(x + 9 * d, x + sw - 9 * d)
        val pegged = raw != px
        val y = base + 5.5f * d
        val n = put(windShownKt.roundToInt())
        val numW = numSmall.width(chars, n); val w = numW + 3 * d + labelWidth("KT")
        val at = if (!pegged) px - numW / 2 else if (raw > px) px - 7 * d - w else px + 7 * d
        val half = numSmall.capHeight / 2 + d
        val meets = FlightGeometry.touches(at - 2 * d, y - half, at + w + 2 * d, y + half, rateBox[0], rateBox[1], rateBox[2], rateBox[3])
        stripWindRoom = (stripWindRoom + (if (meets) -dtNow else dtNow) / .15f).coerceIn(0f, 1f)
        val a = ramp(windLit) * ((abs(px - cx) - 8 * d) / (12 * d)).coerceIn(0f, 1f) * stripWindRoom
        if (a <= 0f) return
        if (pegged) {
            val way = if (raw > px) 1f else -1f
            b.triangle(px + way * 8 * d, base + 8 * d, px - way * 5 * d, base + d, px - way * 5 * d, base + 15 * d, fade(DIM, a))
        }
        val end = at + midChars(numSmall, n, at, y, fade(INK, a))
        label("KT", end + 3 * d, y + d, fade(DIM, a))
    }
    private var stripWindRoom = 1f
    private val rateBox = FloatArray(4) { Float.NaN }  // Where the rate of turn and the time to the heading were written last.

    /**
     * A satellite, for what comes from the GPS, as the panel draws it (satelliteGlyph): a body between two solar
     * panels laid along the diagonal, and a short antenna off the body. About 11 units across at `size` 1. Filled, so
     * it reads at that size.
     */
    private fun satelliteGlyph(x: Float, y: Float, c: Int, size: Float = 1f) {
        val r = .70710678f * size * d
        fun quad(u0: Float, u1: Float, v0: Float, v1: Float) = b.quad(
            x + (u0 + v0) * r, y + (-u0 + v0) * r, x + (u1 + v0) * r, y + (-u1 + v0) * r,
            x + (u1 + v1) * r, y + (-u1 + v1) * r, x + (u0 + v1) * r, y + (-u0 + v1) * r, c)
        quad(-2f, 2f, -2.4f, 2.4f)          // The body.
        quad(3.1f, 7.4f, -2.3f, 2.3f)       // The panels, a gap from it.
        quad(-7.4f, -3.1f, -2.3f, 2.3f)
        b.line(x - 2 * r, y + 2 * r, x - 3.1f * r, y + 3.1f * r, 1.2f * size * d, c)  // Their struts.
        b.line(x + 2 * r, y - 2 * r, x + 3.1f * r, y - 3.1f * r, 1.2f * size * d, c)
        b.line(x + 2.4f * r, y + 2.4f * r, x + 4.6f * r, y + 4.6f * r, 1.4f * size * d, c)  // The antenna.
        b.circle(x + 5.4f * r, y + 5.4f * r, 1.1f * size * d, c)
    }

    /** A tape's figures fade as they pass behind the reading, so half a figure is never left showing. */
    private fun near(y: Float) = ((abs(y - cy) - 26 * d) / (8 * d)).coerceIn(0f, 1f)

    /** And they fade out toward the tape's ends, so the scale has no hard end. */
    private fun edgeFade(y: Float, top: Float, bottom: Float) = ((min(y - top, bottom - y) - 9 * d) / (20 * d)).coerceIn(0f, 1f)

    /**
     * A selected value's bug on a tape's scale edge: a block from `outer`, `inward` (1 to the right, -1 to the left)
     * toward the ticks, notched where it marks. The altitude's on the left of its column, the speed's on the right.
     */
    private fun tapeBug(outer: Float, inward: Float, y: Float, c: Int) {
        val l = outer; val r = outer + inward * 7 * d; val notch = r - inward * 2 * d
        b.quad(l, y - 9 * d, r, y - 9 * d, r, y - 4 * d, l, y - 4 * d, c)
        b.quad(l, y - 4 * d, r, y - 4 * d, notch, y, l, y, c)
        b.quad(l, y + 9 * d, r, y + 9 * d, r, y + 4 * d, l, y + 4 * d, c)
        b.quad(l, y + 4 * d, r, y + 4 * d, notch, y, l, y, c)
    }

    /** The engine is out and a glide is flown: the altitude's head and tape open the emergency page. */
    private fun gliding() = Session.haveWords && Session.words.flags and WordsFlag.Gliding != 0

    private fun band(x: Float, bw: Float, from: Float, to: Float, v: Float, per: Float, color: Int) {
        val y0 = cy - (to - v) * per; val y1 = cy - (from - v) * per
        if (y1 > y0) b.rect(x, y0, bw, y1 - y0, color)
    }

    private fun reference(x: Float, xs: Float, speed: Float, v: Float, per: Float, name: String, strength: Int, reach: Float) {
        if (strength == 0 || speed <= 0f) return
        val y = cy - (speed - v) * per
        // It fades out toward the tape's ends with the scale's own figures, so a letter is never cut by the edge.
        // And toward the reading's box, as on the panel: a letter is never left half under it.
        val clear = ((abs(y - cy) - 28 * d) / (6 * d)).coerceIn(0f, 1f)
        if (clear <= 0f) return
        val c = fade(GOLD, strength / 255f * ((reach - abs(y - cy) - 8 * d) / (24 * d)).coerceIn(0f, 1f) * clear)
        val end = x + label(name, x, y, c)
        b.rect(end + 3 * d, y - .75f * d, max(6 * d, x + 30 * d - end - 3 * d), 1.5f * d, c)
    }

    // ---- Altitude ----------------------------------------------------------------------------------------
    /**
     * The altitude column, as the panel's: the tape the whole height of the column, the altimeter setting at its
     * foot under a rule, and the vertical speed floating beside the reading. The scale is along the inner edge.
     */
    private fun altitudeTape(f: Flight, fresh: Boolean) {
        val x = altX; val tw = altW
        sheetGlass(x, colTop, tw, altFoot - colTop)
        val on = fresh && f.fdFlags and Fd.On != 0
        // The setting GPS altitude suggests, when it says the setting is off: over the foot of the tape, in ice,
        // and the setting itself in ice. A tap on either opens the altimeter's steps, where one more takes it.
        val advised = fresh && f.state and State.BaroAdvised != 0 && f.baroSuggested > 0
        val footWord = fresh && (f.state and State.AltDisagree != 0 || f.state and State.CabinStatic != 0)
        val hintY = if (footWord) tapeFoot - 50 * d else tapeFoot - 28 * d
        val bottom = if (advised) hintY - 3 * d else if (footWord) tapeFoot - 20 * d else tapeFoot
        val top = tapeTop
        b.rect(x + 10 * d, tapeTop, tw - 20 * d, hair(), LINE)
        if (footWord) label(if (f.state and State.AltDisagree != 0) "ALT DISAGREE" else "CABIN STATIC", x + tw / 2, tapeFoot - 10 * d, AMBER, Batch.CENTRE)
        if (advised) {
            b.box(x + 6 * d, hintY, tw - 12 * d, 22 * d, 4 * d, fade(0xFF0A1A24.toInt(), .95f))
            b.box(x + 6 * d, hintY, tw - 12 * d, 22 * d, 4 * d, fade(ICE, .6f), hair())
            var n = put(f.baroSuggested / 100); chars[n++] = '.'; n = put(f.baroSuggested % 100, n, 2)
            val gw = tiny.width("GPS") + 2.2f * d
            val total = gw + 6 * d + numSmall.width(chars, n)
            val left = x + (tw - total) / 2
            label("GPS", left, hintY + 11 * d, ICE)
            midChars(numSmall, n, left + gw + 6 * d, hintY + 11 * d, ICE)
        }
        // The altimeter setting, at the foot: where the speed column has true airspeed.
        b.rect(x + 10 * d, tapeFoot, tw - 20 * d, hair(), LINE)
        val baroY = (tapeFoot + altFoot) / 2
        if (fresh && f.baro > 0) {
            var n = put(f.baro / 100)
            chars[n++] = '.'
            n = put(f.baro % 100, n, 2)
            val vw = numRow.width(chars, n); val uw = tiny.width("IN") + 1.1f * d
            val left = x + (tw - vw - 5 * d - uw) / 2
            midChars(numRow, n, left, baroY, if (advised) ICE else INK)
            label("IN", left + vw + 5 * d, baroY, if (advised) ICE else DIM)
        } else mid(numRow, "– –.– –", x + tw / 2, baroY, FAINT, Batch.CENTRE)
        // Both are keys: a tap on the tape opens the altitude's sheet and a drag sets the altitude where the finger
        // takes the bug; the foot opens the altimeter's steps. Gliding, the tape opens the emergency page instead.
        val baroFrom = if (advised) hintY - 4 * d else tapeFoot - 2 * d
        hit(x - 6 * d, baroFrom, tw + 12 * d, altFoot + 4 * d - baroFrom, A_BARO)
        if (fresh) hit(x - 6 * d, tapeTop, tw + 12 * d, baroFrom - tapeTop, if (gliding()) A_GLIDE else A_TAPE)

        val bx = x + 15 * d; val bw = tw - 19 * d; val bh = 42 * d
        val ok = fresh && f.valid and Valid.Altitude != 0 && f.altFt.isFinite()
        if (!ok) {
            val why = if (!fresh) "NO DATA" else if (f.state and State.WaitingAltitude != 0) "WAIT" else "INOP"
            readout(bx, cy - bh / 2, bw, bh, -1)
            mid(numBig, "– –", bx + bw / 2, cy, FAINT, Batch.CENTRE)
            label(why, x + tw / 2, cy + bh / 2 + 16 * d, if (why == "WAIT") DIM else AMBER, Batch.CENTRE)
            verticalSpeed(f, fresh)
            return
        }
        val v = f.altFt
        val per = .25f * d
        val xs = x + 8 * d                     // The scale's own edge: the ticks run inward from it.
        b.clip(x, top, tw, bottom - top)
        val span = max(cy - top, bottom - cy) / per
        var t = (floor((v - span) / 50f).toInt()) * 50
        while (t <= v + span + 50) {
            val y = cy - (t - v) * per
            val a = edgeFade(y, top, bottom)
            if (t % 100 == 0) {
                b.rect(xs, y - .65f * d, 11 * d, 1.3f * d, fade(INK, .7f * a * near(y)))
                midChars(numTape, put(t), xs + 18 * d, y, fade(INK, near(y) * a))
            } else b.rect(xs, y - .5f * d, 6 * d, d, fade(DIM, a * near(y)))
            t += 50
        }
        // Where the altitude will be in six seconds at this vertical speed: a bar from the reading's middle.
        if (f.valid and Valid.Vs != 0 && f.vsFpm.isFinite()) {
            val trend = (f.vsFpm * .025f * d).coerceIn(-100 * d, 100 * d)
            if (abs(trend) > d) b.rect(x + 2 * d, if (trend > 0) cy - trend else cy, 3 * d, abs(trend), fade(INK, .85f))
        }
        if (on) {
            val presence = directorShown(f)
            // The rate the bars are flying for: a magenta notch on the trend's scale. Put the trend's end in it.
            if (f.fdFlags and Fd.Valid != 0 && f.rateTarget.isFinite() && f.fdVertical != Vertical.Pitch && f.fdVertical != Vertical.Unset) {
                val show = ((abs(f.rateTarget) - 60f) / 80f).coerceIn(0f, 1f) * presence
                if (show > 0f) {
                    val y = cy - (f.rateTarget * .025f * d).coerceIn(-100 * d, 100 * d)
                    val ink = directorInk(f); val c = fade(ink, show)
                    if (f.valid and Valid.Vs != 0 && abs(f.vsFpm - f.rateTarget) < 90f) b.box(x + d, y - 4 * d, 7 * d, 8 * d, 2 * d, fade(ink, show * .5f))
                    b.rect(x + d, y - 6 * d, 9 * d, 2 * d, c); b.rect(x + 8 * d, y - 6 * d, 2 * d, 4 * d, c)
                    b.rect(x + d, y + 4 * d, 9 * d, 2 * d, c); b.rect(x + 8 * d, y + 2 * d, 2 * d, 4 * d, c)
                }
            }
        }
        // The selected altitude's bug, notched toward the scale and held at the tape's end when it is off it:
        // ice on the way, green once there. None while no altitude is set, but under a finger that is setting one.
        val selected = if (dragAxis() == AXIS_ALTITUDE) dragValue else if (askedAltitudeFresh()) askedAltitude.toFloat()
                       else if (altitudeSet(f)) f.selectedAltitude.toFloat() else Float.NaN
        if (selected.isFinite()) {
            val y = (cy - (selected - v) * per).coerceIn(top + 10 * d, bottom - 10 * d)
            tapeBug(x + d, 1f, y, blend(ICE, GREEN, f.altitudeLit / 255f))
        }
        b.unclip()

        // The reading, as the panel writes it: to ten feet, the last two figures smaller.
        heldReadout(bx, cy - bh / 2, bw, bh, -1, HeldReadings.ALTITUDE)
        val tens = (v / 10f).roundToInt() * 10
        val whole = abs(tens)
        var n = 0
        if (tens < 0) chars[n++] = '−'
        n = put(whole / 100, n)
        val hiW = numBig.width(chars, n)
        val loW = numMid.digit * 2
        val left = bx + 3 * d + (bw - hiW - loW - d) / 2
        val base = cy + numBig.capHeight / 2
        b.text(numBig, chars, n, left, base, INK)
        b.text(numMid, chars, put(whole % 100, 0, 2), left + hiW + d, base, INK)
        verticalSpeed(f, fresh)
    }

    /**
     * The vertical speed, as on the panel: a small dark pill floating beside the altitude's reading, the rate
     * signed in feet a minute, + up and − down, with an arrowhead the way it goes. Level, it rests at a quiet 0.
     * Amber when the panel says the rate is part of a caution.
     */
    /**
     * The vertical speed, a dark pill floating beside the altitude's box, as on the panel (drawVerticalSpeed): the
     * rate to 50 fpm, signed, with an arrowhead the way it goes. Level flight shows none: it comes at 50 fpm
     * either way and stays down to 40. Amber when the panel says the descent is part of an alert.
     */
    private fun verticalSpeed(f: Flight, fresh: Boolean) {
        val ok = fresh && f.valid and Valid.Vs != 0 && f.vsFpm.isFinite()
        vsShowing = ok && abs(f.vsFpm) >= (if (vsShowing) 40f else 50f)
        if (!vsShowing) return
        val rate = (f.vsFpm / 50f).roundToInt() * 50
        val c = if (f.state and State.VsCaution != 0) AMBER else INK
        val pw = pillWidth(rate, "FPM")
        // The time to the selected altitude (TimeToGo), when there is one, opens the pill on its outer side, as on
        // the panel, so the rate stays where it was: the time in ice in a slot of its own, a hairline after it. The
        // slot stands still: as wide as the time's widest figures, and placed as if the rate were its widest (any to
        // 1,950 fpm either way). Opening and closing, the pill slides.
        val p = altitudeToGo.presence
        val slot = if (p > 0f) numSmall.width(if (altitudeToGo.shown >= 600) "00:00" else "0:00") else 0f
        val lead = if (p > 0f) p * p * (3f - 2f * p) * (max(0f, widestPill() - pw) + slot + 16 * d) else 0f
        val x = altX - 5 * d - pw
        pill(x, rate, "FPM", c, lead)
        if (lead <= 0f) return
        val left = x - lead + 9 * d
        b.rect(left + slot + 7 * d, cy - 6 * d, hair(), 12 * d, fade(INK, p * .22f))
        midChars(numSmall, TimeToGo.clock(altitudeToGo.shown, chars), left + slot / 2, cy, fade(ICE, p * p), Batch.CENTRE)
    }

    /**
     * The airspeed's trend, as the panel's speed tape draws it (drawSpeedTrend): a bar from the pointer's tip to where
     * the speed will be in six seconds, right of the coloured ranges, the altitude tape's trend bar's twin. The panel
     * works it out, decides when it shows and in which tone (ink, amber heading under 1.2 times the stall or over
     * never-exceed), and sends it: nothing of it is worked out here.
     */
    private fun speedTrend(f: Flight, x: Float, per: Float) {
        if (f.valid and Valid.SpeedTrend == 0 || !f.speedTrendKt.isFinite()) return
        val length = (f.speedTrendKt.coerceIn(-40f, 40f)) * per
        val top = if (length > 0) cy - length else cy
        // Over the outside view, not the tape's glass: a dark edge each side keeps it read over a bright sky.
        b.rect(x - d, top, 5 * d, abs(length), fade(NIGHT, .44f))
        b.rect(x, top, 3 * d, abs(length), fade(tone(f.speedTrendTone, f), .85f))
    }

    /** The widest the vertical speed's pill is for any rate to 1,950 fpm either way, for the time's fixed slot. */
    private fun widestPill(): Float {
        if (widestFor != d) {
            widestFor = d; widest = 0f
            for (r in -1950..1950 step 50) widest = max(widest, pillWidth(r, "FPM"))
        }
        return widest
    }
    private var widestFor = 0f; private var widest = 0f

    private fun pillWidth(value: Int, unit: String): Float {
        val n = signed(value)
        return 9 * d + 13 * d + numRow.width(chars, n) + 4 * d + tiny.width(unit) + 2.2f * d + 8 * d
    }

    private fun signed(value: Int): Int {
        var n = 0
        chars[n++] = if (value >= 0) '+' else '−'
        return put(abs(value), n)
    }

    /** A trend's pill at `x`: dark glass, an arrowhead the way it goes, the signed figure and its unit. `lead` more glass on its left. */
    private fun pill(x: Float, value: Int, unit: String, c: Int, lead: Float = 0f) {
        val pw = pillWidth(value, unit)
        val ph = 24 * d; val y = cy - ph / 2
        pillGlass(x - lead, y, pw + lead, ph)
        val at = x + 9 * d
        val tip = if (value > 0) cy - 4.5f * d else cy + 4.5f * d; val foot = if (value > 0) cy + 3 * d else cy - 3 * d
        b.triangle(at, foot, at + 10 * d, foot, at + 5 * d, tip, c)
        val n = signed(value)
        val fw = numRow.width(chars, n)
        midChars(numRow, n, at + 13 * d, cy, c)
        label(unit, at + 13 * d + fw + 4 * d, cy, DIM)
    }

    private fun pillGlass(x: Float, y: Float, pw: Float, ph: Float) {
        b.glass(x, y, pw, ph, 5 * d, fade(READOUT, .72f), 4f)
        b.box(x, y, pw, ph, 5 * d, fade(INK, .16f), hair())
    }

    /**
     * The load factor, beside the airspeed's reading in a place of its own under the trend's, so the trend never
     * moves, as on the panel: only when it says something, from 1.3 G (gone under 1.25) and at 0.5 G or less (gone
     * over 0.55). The figure is ink, amber in the caution range, and the whole pill a red plate with a white figure
     * when critical: which range is the panel's call (loadRange). It fades in and out.
     */
    private fun loadPill(f: Flight, fresh: Boolean) {
        val ok = fresh && f.valid and Valid.Load != 0 && f.load.isFinite()
        val g = if (ok) f.load else 1f
        loadOn = ok && (if (loadOn) g >= 1.25f || g <= .55f else g >= 1.3f || g <= .5f)
        if (loadOn) { loadTenths = (g * 10).roundToInt(); loadRange = f.loadRange }
        loadLit = (loadLit + (if (loadOn) dtNow / .2f else -dtNow / .35f)).coerceIn(0f, 1f)
        if (loadLit <= 0f) return
        var n = 0
        if (loadTenths < 0) chars[n++] = '−'
        val t = abs(loadTenths)
        n = put(t / 10, n); chars[n++] = '.'; chars[n++] = '0' + t % 10
        val critical = loadRange == LoadRange.Critical
        val c = if (critical) WHITE else if (loadRange == LoadRange.Caution) AMBER else INK
        val fw = numRow.width(chars, n); val uw = tiny.width("G")
        val pw = 10 * d + fw + 4 * d + uw + 10 * d; val ph = 24 * d
        val x = speedX + speedW + 5 * d; val y = cy + ph / 2 + 6 * d; val my = y + ph / 2
        val keep = b.alpha
        b.alpha = keep * loadLit
        if (critical) b.box(x, y, pw, ph, 5 * d, RED) else pillGlass(x, y, pw, ph)
        midChars(numRow, n, x + 10 * d, my, c)
        label("G", x + 10 * d + fw + 4 * d, my, if (critical) WHITE else if (loadRange == LoadRange.Caution) AMBER else DIM)
        b.alpha = keep
    }
    private var loadOn = false; private var loadLit = 0f; private var loadTenths = 10; private var loadRange = 0

    /**
     * Height above the ground, in its cell under the altitude column as on the panel. The source's name is also
     * its lamp: green, the laser measuring the ground below; white, the laser measuring, but tilted or over a
     * slope, its range well over the height shown (HeightMarked); amber, GPS standing in where the laser should
     * see; faint, GPS above its reach. A laser figure is amber when something is closer than the ground below.
     * With no height, the panel's word for why.
     */
    private fun heightAbove(f: Flight, fresh: Boolean) {
        val x = altX; val tw = altW; val y = shelfY
        sheetGlass(x, y, tw, shelfH)
        label("AGL", x + 10 * d, y + 12 * d)
        if (!fresh) { mid(numMid, "– –", x + 10 * d, y + 33 * d, FAINT); return }
        val laser = f.heightSource == HeightSource.Laser; val gps = f.heightSource == HeightSource.Gps
        val known = (laser || gps) && f.heightFt.isFinite()
        val why = f.heightWord
        val waiting = why == "WAIT" || why == "LINKING" || why == "NO POD" || why == "NO SENSOR" || why == "SEEK POD"
        val lamp = if (laser) (if (f.state and State.HeightMarked != 0) INK else GREEN) else if (gps) (if (f.state and State.LaserExpected != 0) AMBER else FAINT) else if (waiting) FAINT else AMBER
        label(if (gps) "GPS" else "LASER", x + tw - 10 * d, y + 12 * d, lamp, Batch.RIGHT)
        if (known) {
            val feet = f.heightFt
            // The laser's is a measurement, written to the foot; GPS over the terrain store is not that fine.
            val shownFeet = if (laser) feet.roundToInt() else if (feet < 300f) (feet / 10f).roundToInt() * 10 else (feet / 50f).roundToInt() * 50
            val n = put(shownFeet)
            val used = midChars(numMid, n, x + 10 * d, y + 33 * d, if (laser && f.state and State.HeightCloser != 0) AMBER else INK)
            if (shownFeet < 10000) label("FT", x + 10 * d + used + 4 * d, y + 34 * d)
        } else if (why.isNotEmpty()) mid(word, why, x + 10 * d, y + 33 * d, if (waiting) DIM else AMBER)
        heightLeft = x; heightTop = y
    }

    // ---- Heading ---------------------------------------------------------------------------------------
    /**
     * The heading strip runs across the top between the two columns, as on the panel, after the HDG head at its
     * left end. Its scale starts clear of the head and ends as far right of the nose as it starts left of it, so
     * it stays balanced; with little room (the map out on a phone) it keeps what room it has on the right.
     */
    private fun stripLeft() = speedX + speedW + 12 * d
    private fun stripRight() = altX - 12 * d
    private fun hdgHeadW() = min(speedW, cx - 47 * d - stripLeft())
    /** The TRK head, the HDG head's twin at the strip's right end, while the scale still has its room beside it. */
    private fun trackHeadFits() = hdgHeadW() >= 30 * d && stripRight() - hdgHeadW() - 10 * d >= cx + 110 * d
    private fun scaleLeft() = if (hdgHeadW() >= 30 * d) stripLeft() + hdgHeadW() + 10 * d else stripLeft()
    private fun scaleRight(): Float {
        val end = if (trackHeadFits()) stripRight() - hdgHeadW() - 10 * d else stripRight()
        return max(min(end, 2 * cx - scaleLeft()), min(end, cx + 110 * d))
    }
    private val stripPer get() = 6f * d       // Pixels a degree.
    private val stripBase get() = 38 * d      // The scale's own line, where its ticks end.

    private fun headingStrip(f: Flight, fresh: Boolean, legActive: Boolean) {
        val x = scaleLeft(); val sw = scaleRight() - x
        val base = stripBase
        val on = fresh && f.fdFlags and Fd.On != 0
        // A tap on the strip or its box opens the heading's sheet; a drag puts the heading bug under the finger.
        if (fresh) hit(x, 0f, sw, base + 16 * d, A_STRIP)
        val ok = fresh && f.valid and Valid.Heading != 0 && f.heading.isFinite()
        // The figure's box, as the panel's: small, in the strip's row of figures, with a point toward the scale.
        val bw = 70 * d; val bh = 27 * d; val by = 2 * d
        b.fadeLine(cx, base, x, base, 1.2f * d, fade(INK, .5f), fade(INK, 0f))
        b.fadeLine(cx, base, x + sw, base, 1.2f * d, fade(INK, .5f), fade(INK, 0f))
        if (ok) {
            val per = stripPer
            val hd = f.heading
            b.clip(x, 0f, sw, base + d)
            val span = sw / 2 / per
            var t = (floor((hd - span) / 5f).toInt()) * 5
            while (t <= hd + span + 5) {
                val px = cx + (t - hd) * per
                val deg = ((t % 360) + 360) % 360
                // Gone by the time a figure's own half width would reach the strip's end: a figure is never cut.
                val a = ((min(px - x, x + sw - px) - 18 * d) / (40 * d)).coerceIn(0f, 1f)
                if (deg % 10 == 0) {
                    b.rect(px - .65f * d, base - 9 * d, 1.3f * d, 9 * d, fade(INK, .85f * a))
                    // Every ten degrees named, three figures, the four points by their letters, as on the panel.
                    if (abs(px - cx) > bw / 2 + 14 * d) {
                        val name = when (deg) { 0 -> "N"; 90 -> "E"; 180 -> "S"; 270 -> "W"; else -> null }
                        if (name != null) mid(wordBig, name, px, 14 * d, fade(INK, a), Batch.CENTRE)
                        else midChars(numSmall, put(deg, 0, 3), px, 14 * d, fade(INK, a * (if (deg % 30 == 0) 1f else .75f)), Batch.CENTRE)
                    }
                } else b.rect(px - .5f * d, base - 5 * d, d, 5 * d, fade(DIM, a))
                t += 5
            }
            b.unclip()
            turn(f, 2 * min(cx - x, x + sw - cx), base, per)
            trackMark(f, x, sw, base, per)
            stripWind(x, sw, base, per)
            // Turning away from the ground ahead, the selected heading is not where the director goes: its bug is
            // left out, and the bug is the reversed heading's, in the escape's colour (its alert's: amber, red under PULL UP).
            // It waits at the strip's end on the side of the turn until that heading comes onto the scale.
            val turningAway = on && f.fdFlags and Fd.Escaping != 0 && f.fdEscape == Escape.Turn
            if (turningAway) {
                if (f.escapeHeading.isFinite() && f.fdEscapeSide != 0) {
                    val side = if (f.fdEscapeSide > 0) 1f else -1f
                    val toGo = ((side * Geo.wrap180(f.escapeHeading - hd)) % 360f + 360f) % 360f   // Round the way the turn goes.
                    val off = if (toGo < 330f) side * toGo else -side * (360f - toGo)
                    val raw = cx + off * per
                    val px = raw.coerceIn(x + 9 * d, x + sw - 9 * d)
                    val c = blend(AMBER, RED, f.boxUrgent / 255f)
                    if (raw == px) bug(px, base, c)
                    else {
                        // Off the scale: an arrow at its end that says which way to turn.
                        val way = if (raw < px) -1f else 1f
                        b.triangle(px + way * 8 * d, base + 8 * d, px - way * 5 * d, base + d, px - way * 5 * d, base + 15 * d, c)
                    }
                }
            } else if (dragAxis() == AXIS_HEADING || askedHeadingFresh() || (headingSet(f) && f.selectedHeading.isFinite())) {
                val selected = if (dragAxis() == AXIS_HEADING) dragValue else if (askedHeadingFresh()) askedHeading else f.selectedHeading
                val off = Geo.wrap180(selected - hd)
                val raw = cx + off * per
                val px = raw.coerceIn(x + 9 * d, x + sw - 9 * d)
                val c = blend(ICE, GREEN, f.headingLit / 255f)
                // The turn still to go: a faint ice corridor from the nose to the bug, gone once there.
                val strength = (if (headingSet(f)) f.fdPresence / 255f else 1f) * (1f - f.headingLit / 255f)
                if (abs(off) > 3f && strength > 0f)
                    b.fadeLine(cx, base + 5.5f * d, px, base + 5.5f * d, 2 * d, fade(ICE, 0f), fade(ICE, .56f * strength))
                if (raw == px) bug(px, base, c)
                else {
                    // Off the scale: an arrow at its end that says which way to turn. A bug held there would read
                    // as the heading selected.
                    val way = if (raw < px) -1f else 1f
                    b.triangle(px + way * 8 * d, base + 8 * d, px - way * 5 * d, base + d, px - way * 5 * d, base + 15 * d, c)
                }
            }
            if (legActive && f.valid and Valid.BearingView != 0 && f.bearingView.isFinite()) {
                val raw = cx + f.bearingView * per
                val px = raw.coerceIn(x + 9 * d, x + sw - 9 * d)
                bearingX = px
                if (raw == px) b.triangle(px, base + 2 * d, px - 7 * d, base + 12 * d, px + 7 * d, base + 12 * d, MAGENTA)
                else {
                    // Off the scale: an arrow at its end that says which way to turn.
                    val s = if (raw < px) -1f else 1f
                    b.triangle(px + s * 6 * d, base + 8 * d, px - s * 4 * d, base + 2 * d, px - s * 4 * d, base + 14 * d, MAGENTA)
                }
            } else bearingX = Float.NaN
        }
        // The figure.
        heldReadout(cx - bw / 2, by, bw, bh, 2, HeldReadings.HEADING)
        if (ok) {
            var n = put(((f.headingLegend % 360) + 360) % 360, 0, 3); chars[n++] = '°'
            // What the heading is from when it is not the compass, after the figure in amber, as on the panel: GPS when it
            // is the GPS track's alone, EST and REL.
            val source = when (f.headingSource) {
                HeadingSource.Gps -> "GPS"; HeadingSource.Estimate -> "EST"; HeadingSource.Relative -> "REL"; else -> null
            }
            if (source != null) {
                val fw = numMid.width(chars, n); val tw = tiny.width(source) + 2.2f * d
                val left = cx - (fw + 5 * d + tw) / 2
                midChars(numMid, n, left, by + bh / 2, INK)
                label(source, left + fw + 5 * d, by + bh / 2 + d, AMBER)
            } else midChars(numMid, n, cx + 2 * d, by + bh / 2, INK, Batch.CENTRE)
            // True north, when the display is not on magnetic: said once, beside the box.
            if (f.state and State.NorthMagnetic == 0) label("TRUE", cx + bw / 2 + 12 * d, by + bh / 2, DIM)
            // The rate of turn itself, beside the box on the side away from the turn, where the bar never reaches:
            // it stays in one place, so it can be read while the bar moves. The panel says when it is worth writing.
            rateBox.fill(Float.NaN)
            if (f.turnFlags and TurnFlag.Written != 0 && f.turnFigure.isFinite() && f.turnCueRate.isFinite()) {
                val tenths = (abs(f.turnFigure) * 10).roundToInt()
                var k = put(tenths / 10)
                chars[k++] = '.'; chars[k++] = '0' + tenths % 10
                val tone = INK
                val unit = "°/s"
                val y = base + 11 * d
                // Beyond the rate, away from the box, the time to the selected heading (TimeToGo), in ice as the bug is.
                val p = headingToGo.presence
                // Turning against the director, its notch is on the rate's side: the rate and time step out past it.
                val want = f.turnWanted
                val nx = if (f.turnWantedShow > 0 && want.isFinite() && (want > 0) != (f.turnCueRate > 0))
                    cx + turnReach(want, stripPer, min(cx - x, x + sw - cx) * .91f) else Float.NaN
                if (f.turnCueRate > 0) {
                    val right = if (nx.isFinite()) min(cx - bw / 2 - 6 * d, nx - 12 * d) else cx - bw / 2 - 6 * d
                    val uw = label(unit, right, y, DIM, Batch.RIGHT)
                    val nw = max(midChars(numSmall, k, right - uw - 3 * d, y, tone, Batch.RIGHT), numSmall.width("00.0"))
                    if (p > 0f) midChars(numSmall, TimeToGo.clock(headingToGo.shown, chars), right - uw - 3 * d - nw - 12 * d, y, fade(ICE, p * p), Batch.RIGHT)
                    val timeW = if (p > 0f) 12 * d + numSmall.width("0:00") else 0f
                    rateBox[0] = right - uw - 3 * d - nw - timeW; rateBox[1] = y - 7 * d; rateBox[2] = right; rateBox[3] = y + 7 * d
                } else {
                    val left = if (nx.isFinite()) max(cx + bw / 2 + 6 * d, nx + 12 * d) else cx + bw / 2 + 6 * d
                    val nw = midChars(numSmall, k, left, y, tone)
                    val uw = label(unit, left + nw + 3 * d, y, DIM)
                    // Placed as if the rate were its widest, so a rate going from 9.5 to 10 does not move it.
                    val room = max(nw, numSmall.width("00.0"))
                    if (p > 0f) midChars(numSmall, TimeToGo.clock(headingToGo.shown, chars), left + room + 3 * d + uw + 12 * d, y, fade(ICE, p * p))
                    val timeW = if (p > 0f) 12 * d + numSmall.width("0:00") else 0f
                    rateBox[0] = left; rateBox[1] = y - 7 * d; rateBox[2] = left + room + 3 * d + uw + timeW; rateBox[3] = y + 7 * d
                }
            }
        } else {
            // No heading: amber, as on the panel. Faint while the panel is still starting, or there is no panel.
            mid(numMid, "– – –", cx, by + bh / 2, if (fresh && f.state and State.Booting == 0) AMBER else FAINT, Batch.CENTRE)
        }
    }
    private var bearingX = Float.NaN

    /**
     * The track over the ground, on the scale where the aircraft is going, as the panel's: the path marker's twin at
     * half its size, in the ticks' band, so the gap between it and the pointer is the drift. Only against a compass
     * heading, the box with no tag, and from 20 kt, as the marker is drawn: against another heading the gap would
     * mean nothing. Its figure is the TRK head at the strip's right end.
     */
    private fun trackMark(f: Flight, x: Float, sw: Float, base: Float, per: Float) {
        if (f.valid and Valid.Track == 0 || f.valid and Valid.Gs == 0 || f.valid and Valid.TrueHeading == 0 || f.gsKt < 20f) return
        if (f.state and State.HeadingMagnetic == 0 || f.headingSource != HeadingSource.Magnetic || !f.track.isFinite()) return
        val drift = Geo.wrap180(f.track - f.trueHeading)
        val px = cx + drift * per
        if (px < x || px > x + sw) return
        val a = ((min(px - x, x + sw - px) - 18 * d) / (40 * d)).coerceIn(0f, 1f)
        if (a <= 0f) return
        val y = base - 4.5f * d
        val ring = 3.6f * d; val wing = 9 * d; val fin = 4 * d
        for (pass in 0..1) {
            val w = (if (pass == 0) 4.4f else 1.6f) * d
            val c = if (pass == 0) fade(NIGHT, .75f * a) else fade(INK, a)
            b.circle(px, y, ring + w / 2, c, w)  // The stroke inside its radius: centred on the ring.
            b.line(px - wing, y, px - ring - .5f * d, y, w, c)
            b.line(px + ring + .5f * d, y, px + wing, y, w, c)
            b.line(px, y - ring - .5f * d, px, y - ring - fin, w, c)
        }
    }

    /** The selected heading's bug: a block under the scale's line, notched where it marks. */
    private fun bug(px: Float, base: Float, c: Int) {
        b.quad(px - 9 * d, base + 2 * d, px - 5 * d, base + 2 * d, px - 5 * d, base + 9 * d, px - 9 * d, base + 9 * d, c)
        b.quad(px + 5 * d, base + 2 * d, px + 9 * d, base + 2 * d, px + 9 * d, base + 9 * d, px + 5 * d, base + 9 * d, c)
        b.quad(px - 5 * d, base + 2 * d, px, base + 8 * d, px, base + 9 * d, px - 5 * d, base + 9 * d, c)
        b.quad(px, base + 8 * d, px + 5 * d, base + 2 * d, px + 5 * d, base + 9 * d, px, base + 9 * d, c)
    }

    // ---- The turn ------------------------------------------------------------------------------------
    /**
     * A rate of turn as a distance along the heading scale, as the panel draws it: up to standard rate the bar
     * ends where the nose will be in six seconds; past it a degree a second is a third as long, so a turn four
     * times as fast still ends on the scale.
     */
    private fun turnReach(rate: Float, per: Float, limit: Float): Float {
        val size = abs(rate)
        val reach = min(if (size <= 3f) size * 6f * per else 18f * per + (size - 3f) * 2f * per, limit)
        return if (rate < 0) -reach else reach
    }


    /**
     * The turn, on the heading scale's own line: a bar from the nose to where it will be in six seconds, and on
     * each side a gate at standard rate. Hold the bar's end in the gate and the gate lights green. The rate,
     * its strength, its zone and the gate's light all come from the panel (its TurnCue); only the drawing is here.
     */
    private fun turn(f: Flight, sw: Float, base: Float, per: Float) {
        val rate = f.turnCueRate
        if (!rate.isFinite()) return
        val limit = sw / 2 * .91f
        val presence = f.turnPresence / 255f
        val standard = f.turnStandardLit / 255f
        for (side in -1..1 step 2) {
            val a = cx + turnReach(side * 2.5f, per, limit); val e = cx + turnReach(side * 3.5f, per, limit)
            val l = min(a, e); val r = max(a, e)
            val lit = if ((rate > 0) == (side > 0)) standard * presence else 0f
            // Unlit, a faint groove under the line; lit, a capsule of light round the bar's end.
            b.rect(l, base + 2 * d, r - l, 2 * d, fade(blend(DIM, GREEN, lit), .38f + .62f * lit))
            if (lit > 0f) {
                val bloom = .4f + .6f * turnBloom
                b.box(l - 9 * d, base - 9 * d, r - l + 18 * d, 18 * d, 9 * d, fade(GREEN, lit * bloom * .5f), feather = 7 * d)
                b.box(l, base - 3.5f * d, r - l, 7 * d, 3.5f * d, fade(GREEN, lit * (.12f + .7f * bloom)))
            }
        }
        // The director's turn: a notch on the same scale, in the director's colour. Fly the bar's end into it;
        // the panel says when it is there, and the notch fills.
        val show = f.turnWantedShow / 255f
        if (show > 0f && f.turnWanted.isFinite()) {
            val nx = cx + turnReach(f.turnWanted, per, limit)
            val ink = directorInk(f)
            val c = fade(ink, show); val t = 1.6f * d
            if (f.turnFlags and TurnFlag.Met != 0) b.box(nx - 5 * d, base - 6 * d, 10 * d, 12 * d, 2 * d, fade(ink, show * .5f))
            for (side in -1..1 step 2) {
                val edge = nx + side * 6 * d
                b.rect(min(edge, edge - side * t), base - 7 * d, t, 14 * d, c)
                b.rect(min(edge, edge - side * 4 * d), base - 7 * d, 4 * d, t, c)
                b.rect(min(edge, edge - side * 4 * d), base + 7 * d - t, 4 * d, t, c)
            }
        }
        if (presence <= 0f) return
        val reach = turnReach(rate, per, limit)
        if (abs(reach) <= 3 * d) return
        // In ink, as on the panel: a rate of turn is not a limit. Only the standard rate's gate lights, green.
        val tone = INK
        b.rect(if (reach > 0) cx else cx + reach, base - 1.5f * d, abs(reach), 3 * d, fade(tone, presence))
        val end = cx + reach
        if (abs(reach) >= limit) {
            // Off the scale: the end becomes an arrowhead.
            val way = if (reach > 0) 1f else -1f
            b.triangle(end + 8 * d * way, base, end - 2 * d * way, base - 6 * d, end - 2 * d * way, base + 6 * d, fade(tone, presence))
        } else {
            // The end, a little taller, to be read against the lit gate.
            b.rect(end - 1.5f * d, base - 5 * d, 3 * d, 10 * d, fade(tone, presence))
        }
    }

    // ---- Words around the edge ---------------------------------------------------------------------
    /** One of the panel's tones as a colour. Three are not one colour; they are mixed here as the panel mixes them. */
    private fun tone(t: Int, f: Flight, lit: Int = 0): Int = when (t) {
        Tone.Dim -> DIM; Tone.Faint -> FAINT; Tone.Ice -> ICE; Tone.Magenta -> MAGENTA; Tone.Green -> GREEN
        Tone.Amber -> AMBER; Tone.Red -> RED; Tone.Gold -> GOLD
        Tone.Reaching -> blend(ICE, GREEN, lit / 255f)
        Tone.Escape -> blend(AMBER, RED, f.boxUrgent / 255f)
        Tone.Flashing -> if ((Session.link.now() / 350) and 1L == 1L) AMBER else FAINT
        else -> INK
    }

    /**
     * The three targets' heads, one row across the top as on the panel: SPD in the speed column's head, HDG at the
     * heading strip's left end, ALT in the altitude column's head. Each is the panel's own words (Words' heads):
     * a small label and what is set, or faint dashes while nothing is. Lit in ice while its sheet is open. A tap
     * on one opens its sheet; gliding, the altitude's opens the emergency page, where the glide is.
     */
    private fun heads(f: Flight, fresh: Boolean) {
        val told = fresh && Session.haveWords
        val k = Session.words
        val y = colTop; val hh = tapeTop - colTop
        head(if (told) k.speedHead[0] else null, "SPD", speedX, speedW, y, hh, f, f.speedLit, A_SPEED, fresh)
        val hw = hdgHeadW()
        if (hw >= 30 * d) {
            sheetGlass(stripLeft(), y, hw, hh)
            head(if (told) k.headingHead[0] else null, "HDG", stripLeft(), hw, y, hh, f, f.headingLit, A_HEADING, fresh)
        }
        head(if (told) k.altitudeHead[0] else null, "ALT", altX, altW, y, hh, f, f.altitudeLit, if (gliding()) A_GLIDE else A_ALT, fresh)
        // The track over the ground at the strip's right end, the HDG head's twin, as the panel writes it (Words'
        // trackHead): a satellite before TRK, the track being the GPS's where the heading is the compass's. Not while
        // the heading box is itself the GPS track, nor before the panel has said. No tap.
        val t = if (told) k.trackHead[0] else null
        if (t != null && t.label.isNotEmpty() && trackHeadFits()) {
            sheetGlass(stripRight() - hw, y, hw, hh)
            head(t, "TRK", stripRight() - hw, hw, y, hh, f, 0, 0, fresh, satellite = true)
        }
    }

    private fun head(h: Head?, name: String, x: Float, hw: Float, y: Float, hh: Float, f: Flight, lit: Int, action: Int, fresh: Boolean,
                     satellite: Boolean = false) {
        val my = y + hh / 2
        val now = Session.link.now()
        val open = action != 0 && sheet == action
        val down = action != 0 && pressed == action && now - pressedAt < 140
        // Under the finger it lightens; while its sheet is open, a line of ice light along its foot.
        if (down) b.box(x + 2 * d, y + 2 * d, hw - 4 * d, hh - 4 * d, 8 * d, KEY_DOWN)
        // The panel's glow on a head whose target was just set there (drawHead): ice light that dies away.
        val glowing = when (action) { A_HEADING -> HeadGlow.Heading; A_SPEED -> HeadGlow.Speed; A_ALT, A_GLIDE -> HeadGlow.Altitude; else -> -1 }
        if (fresh && f.headGlow == glowing && f.headGlowAge != 65535) {
            val g = exp(-f.headGlowAge / 500f)
            if (g > .03f) {
                b.box(x + 2 * d, y + 2 * d, hw - 4 * d, hh - 4 * d, 8 * d, fade(ICE, .22f * g))
                b.box(x + 2 * d, y + 2 * d, hw - 4 * d, hh - 4 * d, 8 * d, fade(ICE, .7f * g), hair(), 3 * d * g)
            }
        }
        if (open) {
            b.shade(x + 10 * d, y + hh - 10 * d, hw - 20 * d, 10 * d, ICE and 0xffffff, fade(ICE, .18f))
            b.rect(x + 10 * d, y + hh - 1.5f * d, hw - 20 * d, 1.5f * d, ICE)
        }
        // The panel's label and its tone; until the panel has said, the head's own name, dim.
        val said = h != null && h.label.isNotEmpty()
        // All three held: the labels green with their values, linked; their moment blooms on them as on the boxes.
        val bloom = held.bloom(now)
        if (bloom > .02f && action != 0) b.box(x + 2 * d, y + 2 * d, hw - 4 * d, hh - 4 * d, 0f, fade(GREEN, .2f * bloom))
        val linkable = said && h!!.labelTone == Tone.Dim && h.valueTone == Tone.Reaching && h.value.isNotEmpty()
        val labelTone = if (!said) (if (fresh) DIM else FAINT) else if (linkable) blend(DIM, GREEN, held.linked) else tone(h!!.labelTone, f, lit)
        val lx = if (satellite) x + 23 * d else x + 10 * d
        if (satellite) satelliteGlyph(x + 15 * d, my, labelTone, .85f)
        val tw = label(if (said) h!!.label else name, lx, my, labelTone)
        val right = x + hw - 10 * d
        val room = right - (lx + tw + 8 * d)
        if (h != null && h.value.isNotEmpty()) {
            // A long value never runs into its label, as on the panel (headFit): a size down, then without its
            // thousands' comma (PATH over 13,500).
            val face = if (numRow.width(h.value) <= room) numRow else numSmall
            val value = if (face == numSmall && numSmall.width(h.value) > room) h.value.replace(",", "") else h.value
            mid(face, value, right, my, tone(h.valueTone, f, lit), Batch.RIGHT)
        } else if (room >= numRow.width("– – –")) mid(numRow, "– – –", right, my, FAINT, Batch.RIGHT)
        else mid(numRow, "– –", right, my, FAINT, Batch.RIGHT)
        // The finger's place is taller than the head: from the screen's top edge to under the head's rule.
        if (fresh && action != 0) hit(x - 4 * d, 0f, hw + 8 * d, max(y + hh + 6 * d, 52 * d), action)
    }

    /**
     * The shelf's one line, between the outside air and the GPS chip: the data line, while the panel's
     * setting shows it. The panel's figures for checking the sensors against the picture, those the link carries:
     * roll, pitch and slip. Each figure keeps a place as wide as its widest, so the line holds still.
     */
    private fun shelf(f: Flight, fresh: Boolean, attitude: Boolean) {
        if (!shelfLine) return
        val my = shelfY + shelfH - 12 * d
        val mx = shelfX + shelfW / 2
        val att = attitude && f.valid and Valid.Attitude != 0
        val slip = fresh && f.valid and Valid.Slip != 0 && f.slipDeg.isFinite()
        var count = if (slip) 3 else 2
        fun widthOf(c: Int): Float {
            var total = 0f
            for (i in 0 until c) total += tiny.width(DATA_NAMES[i]) + 1.1f * d * (DATA_NAMES[i].length - 1) + 5 * d + word.width(DATA_WIDEST[i]) + (if (i > 0) 16 * d else 0f)
            return total
        }
        // Left of the GPS chip, which shares its row, as on the panel: the slip goes first when the line is full.
        val room = (if (gpsLeft.isFinite()) gpsLeft - 8 * d else shelfX + shelfW) - shelfX
        while (count > 1 && widthOf(count) > room - 32 * d) count--
        val width = widthOf(count)
        var x = if (gpsLeft.isFinite()) shelfX + (room - width) / 2 else mx - width / 2
        b.box(x - 14 * d, my - 10 * d, width + 28 * d, 20 * d, 10 * d, fade(NIGHT, .62f), feather = 2 * d)
        for (i in 0 until count) {
            if (i > 0) { b.rect(x + 7 * d, my - d, 2 * d, 2 * d, FAINT); x += 16 * d }
            var n: Int
            when (i) {
                0 -> n = if (!att) put("– –", 0) else if (abs(f.bank) < .05f) put("0.0°", 0) else {
                    var m = tenths(abs(f.bank), 0); chars[m++] = '°'; chars[m++] = ' '; chars[m++] = if (f.bank < 0) 'L' else 'R'; m }
                1 -> n = if (!att) put("– –", 0) else { var m = 0; chars[m++] = if (f.pitch < -.05f) '−' else '+'; m = tenths(abs(f.pitch), m); chars[m++] = '°'; m }
                else -> n = if (abs(f.slipDeg) < .05f) put("0.0°", 0) else {
                    var m = tenths(abs(f.slipDeg), 0); chars[m++] = '°'; chars[m++] = ' '; chars[m++] = if (f.slipDeg < 0) 'L' else 'R'; m }
            }
            // A figure narrower than its place sits in the middle of it, so the dots stay evenly spaced.
            val roomW = word.width(DATA_WIDEST[i]); val slack = max(0f, (roomW - word.width(chars, n)) / 2)
            val nameW = label(DATA_NAMES[i], x + slack, my, FAINT)
            midChars(word, n, x + slack + nameW + 5 * d, my, DIM)
            x += nameW + 5 * d + roomW
        }
    }

    /** Writes `v` to a tenth into `chars` from `at`: 12.3. Returns where it ends. */
    private fun tenths(v: Float, at: Int): Int {
        val t = (v * 10).roundToInt()
        var n = put(t / 10, at); chars[n++] = '.'; chars[n++] = '0' + t % 10
        return n
    }

    /**
     * The chips at the top right of the outside view, as on the panel (drawModeChips): what the whole panel is fed by,
     * a car or the simulator, in ice, square, dark glass with a hairline and the words in its colour. First the phone's own
     * battery when it runs low. The phone's heat is not the pilot's business: the picture steps down by itself
     * (gpu/Pace.kt) and says so in Settings. The faults and the pilot's modes are the alert list's (alertList).
     */
    private fun modeChips(f: Flight, fresh: Boolean) {
        val right = altX - 12 * d
        var y = 60 * d
        val battery = DeviceWatch.batteryPercent
        if (battery in 0..15 && !DeviceWatch.charging) {
            var n = put("PHONE ", 0); n = put(battery, n); n = put(" %", n)
            val c = if (battery <= 7) RED else AMBER
            val tw = tiny.width(chars, n) + 16 * d
            chipGlass(right - tw, y, tw, c)
            midChars(tiny, n, right - tw / 2, y + 10 * d, c, Batch.CENTRE)
            y += 24 * d
        }
        if (!fresh || f.chips and PanelChips.MODES == 0) return
        for (i in PanelChips.BITS.indices) {
            if (f.chips and PanelChips.BITS[i] and PanelChips.MODES == 0) continue
            val words = PanelChips.WORDS[i]
            val tw = labelWidth(words) + 16 * d
            chipGlass(right - tw, y, tw, ICE)
            label(words, right - tw / 2, y + 10 * d, ICE, Batch.CENTRE)
            y += 24 * d
        }
    }

    /**
     * The alert list, at the top left of the outside view under the heading strip, as the panel's (drawAlertList):
     * each fault and mode up now, one row each, with how long it has been up, so the time in a condition (dead
     * reckoning, a compass out) is read off. One flat panel, rows sharing hairlines, a bar of the row's colour at its
     * left: amber for a fault, ice for a mode the pilot chose. A row whose words are the banner's is left out while
     * the banner says them, and comes back, still timed from when it came, when the banner goes. A small key with a
     * clock face at its head opens the log whatever is up, faint while nothing is. A tap on a row opens the log too:
     * on the panel a mode's row ends the mode, which no command of the link does.
     */
    private fun alertList(f: Flight, fresh: Boolean) {
        val x = stripLeft() + 8 * d; val y = LIST_Y * d
        var n = 0
        if (fresh) for (i in PanelChips.BITS.indices) {
            val bit = PanelChips.BITS[i]
            if (f.chips and bit == 0 || bit and PanelChips.MODES != 0) continue
            if (f.alertLevel != AlertLevel.NoAlert && f.alertText == PanelChips.WORDS[i]) continue
            listRows[n++] = i
        }
        // The log's key, always at the list's head, as on the panel: as quiet as anything on the view while nothing is
        // up, there for whoever looks for it; with rows beside it, of a piece with them.
        val key = LIST_ROW * d
        b.rect(x, y, key, key, fade(NIGHT, if (n == 0) .44f else .75f))
        edges(x, y, key, key, ALL, fade(WHITE, if (n == 0) .12f else .19f))
        historyGlyph(x + key / 2, y + key / 2, if (n == 0) FAINT else DIM)
        hit(x - 8 * d, y - 6 * d, key + 7 * d + (if (n == 0) 8 * d else 0f), key + 12 * d, A_ALERT_LOG)
        if (n == 0) return
        // The rows, sharing the key's right edge, as wide as the longest words and the longest time need: an hour in a
        // condition takes more room than minutes.
        val lx = x + key - hair()
        val now = Session.link.panelNow()
        var wordsW = 0f; var timeW = numSmall.width("00:00")
        for (r in 0 until n) {
            val words = PanelChips.WORDS[listRows[r]]
            wordsW = max(wordsW, labelWidth(words))
            val e = alertLog.openOne(words, false)
            if (e != null) timeW = max(timeW, numSmall.width(chars, AlertLog.duration(now - e.onAt, chars, 0)))
        }
        val w = 12 * d + wordsW + 14 * d + timeW + 10 * d
        val rowH = LIST_ROW * d; val h = n * rowH
        b.rect(lx, y, w, h, fade(NIGHT, .75f))
        edges(lx, y, w, h, ALL, fade(WHITE, .19f))
        for (r in 0 until n) {
            val i = listRows[r]
            val words = PanelChips.WORDS[i]
            val c = if (PanelChips.BITS[i] and PanelChips.CHOSEN != 0) ICE else AMBER
            val ry = y + r * rowH; val my = ry + rowH / 2
            if (r > 0) b.rect(lx + hair(), ry, w - 2 * hair(), hair(), fade(WHITE, .16f))
            b.rect(lx + hair(), ry + hair(), 2 * d, rowH - hair() * (if (r == n - 1) 2 else 1), c)
            label(words, lx + 12 * d, my, c)
            val e = alertLog.openOne(words, false)
            if (e != null) midChars(numSmall, AlertLog.duration(now - e.onAt, chars, 0), lx + w - 10 * d, my, DIM, Batch.RIGHT)
            // Each row's touch is its height, and more above the first and below the last, as on the panel.
            val above = if (r == 0) 6 * d else 0f; val below = if (r == n - 1) 8 * d else 0f
            hit(lx, ry - above, w + 8 * d, rowH + above + below, A_ALERT_LOG)
        }
    }
    private val listRows = IntArray(16)

    /** A clock face with a hand turned back: the log. */
    private fun historyGlyph(x: Float, y: Float, c: Int) {
        b.circle(x, y, 6.5f * d + .8f * d, c, 1.6f * d)
        b.line(x, y, x, y - 4 * d, 1.6f * d, c)
        b.line(x, y, x + 3 * d, y + 1.5f * d, 1.6f * d, c)
    }

    /**
     * What the log keeps, once a frame while the panel's data is fresh: the alert on the banner, in its level's
     * colour, and each row of the alert list, as the panel's own log does (AlertLog in its FlightScreen.h). Each is
     * timed from when the panel says it came (the banner's `alertAge`, the list's `chipSince`), else from when the app
     * first saw it. The data gone, what was up is closed where it was last seen: the app no longer sees it.
     */
    private fun stepAlertLog(f: Flight, fresh: Boolean) {
        if (!fresh) {
            if (logLive) alertLog.closeAll(logNow, logClock)
            logLive = false
            return
        }
        val now = Session.link.panelNow()
        // The panel's UTC clock while it has one, else carried on from the last it read, as the panel's log does: a
        // lost fix takes the clock with it, and the log would switch to the time since the panel started mid-flight.
        val read = if (f.valid and Valid.Clock != 0) f.hour * 3600 + f.minute * 60 + f.second else -1
        if (read >= 0) { clockRead = read; clockReadAt = now }
        val clock = if (read >= 0) read else if (clockRead >= 0) ((clockRead + (now - clockReadAt) / 1000) % 86400).toInt() else -1
        alertLog.begin()
        if (f.alertLevel != AlertLevel.NoAlert && f.alertText.isNotEmpty()) {
            val tone = if (f.alertLevel >= AlertLevel.Warning) Tone.Red else if (f.alertLevel == AlertLevel.Caution) Tone.Amber else Tone.Ice
            alertLog.up(f.alertText, tone, true, if (f.alertAge != 65535) now - f.alertAge else 0L)
        }
        val k = Session.words
        for (i in PanelChips.BITS.indices) {
            val bit = PanelChips.BITS[i]
            if (f.chips and bit == 0 || bit and PanelChips.MODES != 0) continue
            val since = if (Session.haveWords) k.chipSince[bit.countTrailingZeroBits()] else 0L
            alertLog.up(PanelChips.WORDS[i], if (bit and PanelChips.CHOSEN != 0) Tone.Ice else Tone.Amber, false, since)
        }
        alertLog.end(now, clock)
        logLive = true; logNow = now; logClock = clock
    }
    private val alertLog = AlertLog()
    private var logLive = false; private var logNow = 0L; private var logClock = -1
    private var clockRead = -1; private var clockReadAt = 0L
    private var logPage = 0

    /**
     * The log's sheet, over the outside view from the top left, as the panel's (drawAlertLog): a title, a row of
     * column heads, a page of events, newest first, and its keys. Times on the panel's UTC clock, or with a plus after
     * the panel's power-on when it had none. An event still up reads NOW and its length runs; one gone is written
     * fainter. It holds what this app saw since it started (app/android/README.md). A touch off it shuts it.
     */
    private fun alertLogSheet() {
        val x = stripLeft(); val y = 56 * d
        val sw = min(400 * d, altX - 8 * d - x)
        val rowH = LIST_ROW * d; val keyH = 36 * d
        val rows = ((navTop - 8 * d - y - 106 * d) / rowH).toInt().coerceIn(3, 8)
        val sh = 106 * d + rows * rowH
        val log = alertLog
        val pages = if (log.count > 0) (log.count + rows - 1) / rows else 1
        logPage = logPage.coerceIn(0, pages - 1)
        b.rect(x, y, sw, sh, SHEET_SOLID)
        edges(x, y, sw, sh, ALL, SHEET_EDGE)
        hit(x, y, sw, sh, A_SHEET)
        val headY = y + 32 * d; val rowY = headY + 22 * d
        val onX = x + sw * .49f; val offX = x + sw * .67f
        label("ALERT LOG", x + 14 * d, y + 16 * d)
        // UTC once the panel's clock has read; before that, the times after its power-on, with a plus.
        val clockWord = if (clockRead >= 0) "UTC" else "+ SINCE POWER-ON"
        if (pages > 1) {
            var n = put(clockWord, 0); n = put(" · ", n); n = put(logPage + 1, n); n = put(" / ", n); n = put(pages, n)
            label(String(chars, 0, n), x + sw - 14 * d, y + 16 * d, FAINT, Batch.RIGHT)
        } else label(clockWord, x + sw - 14 * d, y + 16 * d, FAINT, Batch.RIGHT)
        b.rect(x + hair(), headY, sw - 2 * hair(), hair(), fade(WHITE, .16f))
        label("ALERT", x + 14 * d, headY + 11 * d, FAINT)
        label("ON", onX, headY + 11 * d, FAINT)
        label("OFF", offX, headY + 11 * d, FAINT)
        label("FOR", x + sw - 14 * d, headY + 11 * d, FAINT, Batch.RIGHT)
        if (log.count == 0) mid(prose, "Nothing has been told since the app started", x + sw / 2, rowY + rows * rowH / 2, FAINT, Batch.CENTRE)
        val now = Session.link.panelNow()
        for (r in 0 until rows) {
            val i = logPage * rows + r
            if (i >= log.count) break
            val e = log.newest(i)
            val ry = rowY + r * rowH; val my = ry + rowH / 2
            b.rect(x + hair(), ry, sw - 2 * hair(), hair(), fade(WHITE, .12f))
            val a = if (e.open) 1f else .69f
            val c = when (e.tone) { Tone.Red -> RED; Tone.Amber -> AMBER; else -> ICE }
            b.clip(x + 14 * d, ry, onX - 10 * d - x - 14 * d, rowH)
            mid(word, e.text, x + 14 * d, my, fade(c, a))
            b.unclip()
            midChars(numSmall, AlertLog.time(e.onClock, e.onAt, chars, 0), onX, my, fade(INK, a))
            if (e.open) label("NOW", offX, my, c)
            else midChars(numSmall, AlertLog.time(e.offClock, e.offAt, chars, 0), offX, my, fade(INK, a))
            midChars(numSmall, AlertLog.duration((if (e.open) now else e.offAt) - e.onAt, chars, 0), x + sw - 14 * d, my, fade(INK, a), Batch.RIGHT)
        }
        val keyY = y + sh - 8 * d - keyH
        val kw = (sw - 16 * d) / 3
        key(x + 8 * d, keyY, kw + hair(), keyH, "Newer", if (logPage > 0) A_LOG_NEWER else A_SHEET, if (logPage > 0) INK else FAINT)
        key(x + 8 * d + kw, keyY, kw + hair(), keyH, "Older", if (logPage + 1 < pages) A_LOG_OLDER else A_SHEET, if (logPage + 1 < pages) INK else FAINT)
        key(x + 8 * d + 2 * kw, keyY, sw - 16 * d - 2 * kw, keyH, "Close", A_LOG_CLOSE, lit = true)
    }

    /**
     * The GPS chip, on the shelf against the height's cell and level with the outside air's, as the panel's
     * (drawGpsChip), whatever the bar is showing: a satellite in the state's colour, then what is not as it should
     * be in the same colour, the satellites used, and SBAS while its corrections are applied. A good fix is the
     * satellite in ink and the count, no colour at all. Every word and tone is the panel's (Words' gps fields). A tap
     * opens Settings at the GPS, as the panel's opens what its receiver is doing.
     */
    private fun gpsChip(f: Flight, fresh: Boolean) {
        gpsLeft = Float.NaN
        if (!fresh || !Session.haveWords) return
        val k = Session.words
        if (k.gpsFlags and GpsFlag.Shown == 0 || k.flags and WordsFlag.Boot != 0) return
        var w = 8 * d + 13 * d
        if (k.gpsWords.isNotEmpty()) w += 6 * d + labelWidth(k.gpsWords)
        val count = k.gpsFlags and GpsFlag.Count != 0
        val countW = if (count) numSmall.width(chars, put(k.gpsCount)) else 0f
        if (count) w += 6 * d + countW
        if (k.gpsFlags and GpsFlag.Sbas != 0) w += 5 * d + labelWidth("SBAS")
        w += 9 * d
        val ch = 20 * d; val my = airY + 12 * d
        val x = altX - 8 * d - w; val y = my - ch / 2
        gpsLeft = x
        val c = tone(k.gpsTone, f)
        b.rect(x, y, w, ch, fade(NIGHT, .75f))
        edges(x, y, w, ch, ALL, if (k.gpsTone == Tone.Ink) fade(WHITE, .19f) else fade(c, .62f))
        var at = x + 8 * d
        satelliteGlyph(at + 6 * d, my, c)
        at += 13 * d
        if (k.gpsWords.isNotEmpty()) at += 6 * d + label(k.gpsWords, at + 6 * d, my, c)
        if (count) { midChars(numSmall, put(k.gpsCount), at + 6 * d, my, INK); at += 6 * d + countW }
        if (k.gpsFlags and GpsFlag.Sbas != 0) label("SBAS", at + 5 * d, my, DIM)
        hit(x - 6 * d, y - 8 * d, w + 12 * d, ch + 12 * d, A_GPS)
    }
    private var gpsLeft = Float.NaN   // Where the GPS chip begins this frame: the data line keeps left of it.

    private fun chipGlass(x: Float, y: Float, tw: Float, c: Int) {
        b.box(x, y, tw, 20 * d, 0f, fade(NIGHT, .75f))
        b.box(x, y, tw, 20 * d, 0f, fade(c, .62f), hair())
    }

    /**
     * What the glide last said (the panel's engine-out sentences: a field chosen, in reach, no longer in reach),
     * where an alert would be and only while there is none. Said once: it fades in, stays eight seconds from when
     * the panel said it, and fades out. Green-edged for news, amber for a caution, as the panel marks it.
     */
    private fun glideNotice() {
        val g = Session.glide
        if (!Session.haveGlide || g.notice.isEmpty() || g.noticeAge >= 65535) return
        val now = Session.link.now()
        if (g.panelMs != noticeStamp) { noticeStamp = g.panelMs; noticeBorn = now - g.noticeAge }
        val age = now - noticeBorn
        if (age < 0 || age >= 8000) return
        val a = min(1f, min(age / 200f, (8000 - age) / 600f))
        val caution = g.flags and GlideFlag.NoticeCaution != 0
        val tw = word.width(g.notice) + 40 * d; val bh = 34 * d
        val y = min(cy + 104 * d, wordsFoot() - 6 * d - bh)
        val x = clearOfHeight(cx - tw / 2, tw, y, bh, -1 - (g.notice.hashCode() and 0xffff)); val mx = x + tw / 2
        b.box(x, y, tw, bh, 0f, fade(NIGHT, a * .875f))
        b.box(x, y, tw, bh, 0f, fade(if (caution) AMBER else GREEN, a * (if (caution) 1f else .56f)), (if (caution) 2f else 1f) * d)
        mid(word, g.notice, mx, y + bh / 2, fade(if (caution) AMBER else INK, a), Batch.CENTRE)
    }
    private var noticeStamp = -1L; private var noticeBorn = 0L

    /**
     * Where a box in the middle starts so that it leaves the height above the ground whole. On a phone the two
     * share a band, and a wide caution covered the start of a long height. The box only ever moves left, and
     * only while the same thing is being said: a figure growing a digit must not make an alert shake.
     */
    private fun clearOfHeight(x: Float, tw: Float, y: Float, bh: Float, said: Int): Float {
        if (said != clearFor) { clearFor = said; clearBy = 0f }
        val left = heightLeft
        if (left.isFinite() && y < heightTop + 28 * d && y + bh > heightTop)
            clearBy = max(clearBy, min(x + tw + 6 * d - left, x - (Gutters.speedRight + 30 * d)))
        return x - max(0f, clearBy)
    }
    private var heightLeft = Float.NaN; private var heightTop = 0f
    private var clearFor = 0; private var clearBy = 0f

    /** An alert, in the panel's words. It appears at once: an alert is the one thing that may. */
    private fun alert(f: Flight, fresh: Boolean) {
        if (!fresh) return
        if (f.alertLevel == AlertLevel.NoAlert || f.alertText.isEmpty()) { glideNotice(); return }
        val detail = if (Session.alert.serial == f.alertSerial) Session.alert.detail else ""
        val tw = max(wordBig.width(f.alertText), word.width(detail)) + 44 * d
        val bh = if (detail.isEmpty()) 40 * d else 54 * d
        val y = min(cy + 104 * d, wordsFoot() - 6 * d - bh)
        val x = clearOfHeight(cx - tw / 2, tw, y, bh, f.alertSerial); val mx = x + tw / 2
        // A level above the ones this app knows is drawn as a warning: never as less than it is.
        val level = if (f.alertLevel > AlertLevel.Warning) AlertLevel.Warning else f.alertLevel
        when (level) {
            AlertLevel.Warning -> { b.box(x - 10 * d, y - 10 * d, tw + 20 * d, bh + 20 * d, 16 * d, fade(RED, .35f), feather = 10 * d); b.box(x, y, tw, bh, 0f, RED) }
            AlertLevel.Caution -> { b.box(x - 10 * d, y - 10 * d, tw + 20 * d, bh + 20 * d, 16 * d, fade(AMBER, .30f), feather = 10 * d); b.box(x, y, tw, bh, 0f, AMBER) }
            else -> panel(x, y, tw, bh)
        }
        val ink = when (level) { AlertLevel.Warning -> WHITE; AlertLevel.Caution -> NIGHT; else -> INK }
        val words = if (detail.isEmpty()) y + bh / 2 else y + 18 * d
        mid(wordBig, f.alertText, mx, words, ink, Batch.CENTRE)
        if (detail.isNotEmpty()) mid(word, detail, mx, y + 39 * d, if (level == AlertLevel.Advisory) DIM else ink, Batch.CENTRE)
        cues(f, x, x + tw, words)
    }

    private fun arrow(x: Float, y: Float, color: Int) {
        b.line(x, y, x + 13 * d, y, 2 * d, color)
        b.triangle(x + 19 * d, y, x + 10 * d, y - 5.5f * d, x + 10 * d, y + 5.5f * d, color)
    }

    /** Words over two lines, broken at a space where the first would run past `right`. Worked out once per sentence. */
    private fun wrapped(s: String, x: Float, right: Float, y0: Float, y1: Float) {
        val room = right - x
        if (s != wrapOf || room != wrapRoom) {
            wrapOf = s; wrapRoom = room
            var cut = s.length
            while (cut > 0 && word.width(s.substring(0, cut).trimEnd()) > room) cut = s.lastIndexOf(' ', cut - 2) + 1
            if (cut == 0) cut = s.length
            wrapA = s.substring(0, cut).trimEnd(); wrapB = s.substring(cut)
        }
        if (wrapB.isEmpty()) { mid(word, wrapA, x, (y0 + y1) / 2, INK); return }
        mid(word, wrapA, x, y0, INK)
        b.clip(x, y1 - 10 * d, room, 20 * d)
        mid(word, wrapB, x, y1, INK)
        b.unclip()
    }
    private var wrapOf = ""; private var wrapRoom = 0f; private var wrapA = ""; private var wrapB = ""

    /**
     * Where the aircraft is going, or where it is: bottom centre. A touch opens Direct-to, as the key beside it does. Every word and tone in
     * it is the panel's own (navBarWords, approachBarWords and the start-up's headline, sent in Words): the app
     * only lays them out, as the panel's own bar does.
     */
    private fun navBar(f: Flight, fresh: Boolean) {
        val nav = Session.nav
        val k = Session.words
        // Its own sheet, a gutter from the Menu key and from the Direct-to key. A touch in a gutter is the bar's.
        val x = FlightGeometry.barLeft(d, MENU_W)
        val bw = FlightGeometry.barWidth(fullW, d, MENU_W, DIRECT_W)
        val bh = 48 * d
        val y = h - 10 * d - bh
        panel(x, y, bw, bh)
        val gap = FlightGeometry.BAR_GAP * d / 2
        hit(x - gap, h - 68 * d, bw + 2 * gap, 68 * d, A_DIRECT)
        // With nothing from the panel to say, the bar is empty: the key beside it says what a touch here opens.
        if (!fresh || !Session.haveWords) Unit
        else if (k.flags and WordsFlag.Boot != 0) bootBar(k, f, x, y, bw)
        else barWords(k, f, x, y, bw)
        // Above it, when there is something to say: the approach's callout in a line, or the airspace ahead in its strip.
        // Over the shelf while a line is written on it, as on the panel.
        if (nav.approach and Approach.Flown != 0 && nav.approachCall.isNotEmpty()) {
            val line = nav.approachCall
            val ly = wordsFoot() + 4 * d - 34 * d
            val tw = word.width(line) + 28 * d
            b.glass(cx - tw / 2, ly, tw, 26 * d, 5 * d, GLASS, 4.5f)
            mid(word, line, cx, ly + 13 * d, MAGENTA, Batch.CENTRE)
        } else if (fresh && Session.haveNav) airStrip(nav)
    }

    /** A label's width as [label] writes it. */
    private fun labelWidth(s: String) = tiny.width(s) + 1.1f * d * max(0, s.length - 1)

    /**
     * What the panel tells of the airspace ahead, or the one the aircraft is in: the panel's own strip
     * (drawAirStrip in firmware/panel/AirspaceMap.h), cell for cell. What it is over its name; where and
     * when the path goes into it; its ceiling over its floor, as a chart prints them; whom to call, or when
     * it is in use. Every word in it is the panel's, sent cell by cell in Nav: the app lays them out. The
     * colour of airspace for what takes a call, amber for what is to be kept out of; within the minute, and
     * inside one to keep out of, its edge is firmer and a bar stands at its left. A touch opens the map with
     * that airspace's card.
     */
    private fun airStrip(nav: Nav) {
        val strength = nav.airspaceFade / 255f
        if (nav.airspace and Airspace.Visible == 0 || strength <= 0f) return
        val out = nav.airspace and Airspace.KeepOut != 0
        val c = if (out) AMBER else AIR
        val sh = 46 * d
        val y = floor(wordsFoot() - 4 * d - sh)
        val keep = b.alpha
        b.alpha = keep * strength
        if (nav.airspaceTag.isEmpty()) {
            // A panel that sent the sentence alone: the sentence, in the same place.
            if (nav.airspaceText.isNotEmpty()) {
                val tw = word.width(nav.airspaceText) + 28 * d
                val x = floor(cx - tw / 2)
                b.glass(x, y + sh - 26 * d, tw, 26 * d, 0f, GLASS_DEEP, 4.5f)
                edges(x, y + sh - 26 * d, tw, 26 * d, ALL, fade(c, .44f))
                mid(word, nav.airspaceText, cx, y + sh - 13 * d, if (out) AMBER else INK, Batch.CENTRE)
            }
            b.alpha = keep
            return
        }
        val firm = nav.airspace and Airspace.Close != 0 || (out && nav.airspace and Airspace.Inside != 0)
        val stale = nav.airspace and Airspace.Stale != 0
        val pad = 13 * d
        val gap = 9 * d  // Between what it is and DATA EXPIRED: the two spaces the panel writes there.
        val lastFace = if (out) word else numRow
        val tagW = labelWidth(nav.airspaceTag) + if (stale) gap + labelWidth(EXPIRED) else 0f
        val c0 = max(tagW, word.width(nav.airspaceName)) + 2 * pad + 3 * d
        val c1 = if (nav.airspaceWhen.isEmpty()) 0f else max(labelWidth(nav.airspaceWhenLabel), numRow.width(nav.airspaceWhen)) + 2 * pad
        val c2 = max(numSmall.width(nav.airspaceTop), numSmall.width(nav.airspaceFloor)) + 2 * pad
        val c3 = if (nav.airspaceLast.isEmpty()) 0f else max(labelWidth(nav.airspaceLastLabel), lastFace.width(nav.airspaceLast)) + 2 * pad
        val sw = floor(c0 + c1 + c2 + c3)
        val x = floor(cx - sw / 2)
        b.glass(x, y, sw, sh, 0f, GLASS_DEEP, 4.5f)
        edges(x, y, sw, sh, ALL, fade(c, if (firm) .875f else .44f))
        if (firm) b.rect(x, y, 3 * d, sh, c)
        val top = y + 14 * d; val foot = y + 31.5f * d
        // What it is, and its name.
        var at = x
        val end = at + pad + 3 * d + label(nav.airspaceTag, at + pad + 3 * d, top, c)
        if (stale) label(EXPIRED, end + gap, top, AMBER)
        mid(word, nav.airspaceName, at + pad + 3 * d, foot, INK)
        at += c0
        // Where and when.
        if (c1 > 0f) {
            b.rect(floor(at), y + 8 * d, hair(), sh - 16 * d, LINE)
            label(nav.airspaceWhenLabel, at + pad, top)
            mid(numRow, nav.airspaceWhen, at + pad, foot, if (out) AMBER else INK)
            at += c1
        }
        // Its ceiling over its floor.
        b.rect(floor(at), y + 8 * d, hair(), sh - 16 * d, LINE)
        mid(numSmall, nav.airspaceTop, at + c2 / 2, y + 13.5f * d, INK, Batch.CENTRE)
        b.rect(at + pad - 2 * d, floor(y + sh / 2), c2 - 2 * pad + 4 * d, hair(), fade(c, .56f))
        mid(numSmall, nav.airspaceFloor, at + c2 / 2, y + sh - 13 * d, INK, Batch.CENTRE)
        at += c2
        // Whom to call, or when it is in use.
        if (c3 > 0f) {
            b.rect(floor(at), y + 8 * d, hair(), sh - 16 * d, LINE)
            label(nav.airspaceLastLabel, at + pad, top)
            mid(lastFace, nav.airspaceLast, at + pad, foot, INK)
        }
        b.alpha = keep
        // The map, with this airspace's card: which one, by its number in the store and its name (ui/MapPage.kt takes it).
        if (nav.airspace and Airspace.Told != 0) hit(x, y, sw, sh, A_AIRSPACE)
    }

    /**
     * Direct-to's own key, the right-hand cell of the foot: the D with an arrow through it, in the navigation's
     * magenta, as on the panel. A sheet of its own, a gutter from the nav bar. The finger may land a little
     * beyond what is drawn, out to the display's edge.
     */
    private fun directKey() {
        val kw = DIRECT_W * d; val bh = 48 * d
        val x = FlightGeometry.directKeyLeft(fullW, d, DIRECT_W); val y = h - 10 * d - bh
        val down = pressed == A_DIRECT && Session.link.now() - pressedAt < 140
        b.glass(x, y, kw, bh, 0f, if (down) KEY_DOWN else KEY, 4.5f)
        edges(x, y, kw, bh, ALL)
        val mx = x + kw / 2 - d; val my = y + bh / 2
        val k = 1.1f * d; val t = 1.7f * d
        b.line(mx - 8 * k, my - 9 * k, mx - 8 * k, my + 9 * k, t, MAGENTA)
        b.line(mx - 8 * k, my - 9 * k, mx - 3 * k, my - 9 * k, t, MAGENTA)
        b.line(mx - 8 * k, my + 9 * k, mx - 3 * k, my + 9 * k, t, MAGENTA)
        b.arc(mx - 3 * k, my, 9 * k, 0f, 180f, t, MAGENTA)
        b.line(mx - 13 * k, my, mx + 12 * k, my, t, MAGENTA)
        b.triangle(mx + 16 * k, my, mx + 9 * k, my - 5 * k, mx + 9 * k, my + 5 * k, MAGENTA)
        hit(x, y - 10 * d, kw + 16 * d, bh + 20 * d, A_DIRECT)
    }

    // The nav bar is ruled in equal columns: five where the bar has the room, fewer on a narrow phone. (The panel's,
    // narrower beside its clock, is in two halves with a leg and four columns without: FlightScreen.h, navSplit.) With nothing flown the nearest aerodromes take one each from the left and the GPS
    // block the last (two when its words need them); a leg takes two fifths for the waypoint, the rest for its
    // progress. Words keep BAR_PAD off a column's lines. Three baselines, 13 and 14 apart: a label's, the upper
    // line's and the lower line's.
    private val barLabel get() = 11.5f * d
    private val barUpper get() = 24.5f * d
    private val barLower get() = 38.5f * d

    /** The figures' block of a nearest column, as wide as the widest it holds: 0.0 NM, or the arrow and 000°. */
    private fun nearFiguresW(): Float = max(word.width("0.0") + 3 * d + tiny.width("NM") + 1.1f * d, 16 * d + prose.width("000°"))

    /** How many columns the bar has: as many as hold a four-letter ident beside its figures, three to five. */
    private fun barColumns(bw: Float): Int {
        val least = 2 * BAR_PAD * d + wordBig.width("CYYZ") + 8 * d + nearFiguresW()
        return (bw / least).toInt().coerceIn(3, 5)
    }

    /**
     * The nearest aerodromes the panel sends, nearest first, one to a column, as on the panel (drawNearby): the ident
     * large on the lower line at the column's left; flush to its right, the miles over the arrow turned to it and its
     * bearing. NEAREST heads the first column, in the label's tone; GLIDE in green stands over the figures of any the
     * glide model reaches.
     */
    private fun nearby(k: Words, f: Flight, x: Float, y: Float, column: Float, columns: Int) {
        val figuresW = nearFiguresW()
        val pad = BAR_PAD * d
        var labelEnd = x + pad
        if (k.barLabel.isNotEmpty()) labelEnd += b.text(tiny, k.barLabel, labelEnd, y + barLabel, tone(k.barLabelTone, f), Batch.LEFT, 1.1f * d) + 8 * d
        val glideW = tiny.width("GLIDE") + 4 * 1.1f * d
        val nmW = tiny.width("NM") + 1.1f * d
        for (i in 0 until min(min(k.barNearCount, 4), columns)) {
            val a = k.barNear[i]
            val left = x + i * column; val right = left + column - pad; val figures = right - figuresW
            if (i > 0) b.rect(left, y + barUpper - 10 * d, max(1f, .8f * d), barLower - barUpper + 11 * d, RULE)
            if (a.glide != 0) {
                val gx = max(right - glideW, labelEnd)
                labelEnd = gx + b.text(tiny, "GLIDE", gx, y + barLabel, GREEN, Batch.LEFT, 1.1f * d) + 8 * d
            }
            // The ident in the bar's large face; a wide one steps down rather than run into its figures.
            val ix = left + pad; val room = figures - 8 * d - ix
            val face = if (wordBig.width(a.ident) <= room) wordBig else if (word.width(a.ident) <= room) word else tiny
            b.clip(ix, y, room, 48 * d)
            b.text(face, a.ident, ix, y + barLower, if (i == 0) tone(k.barTitleTone, f) else INK)
            b.unclip()
            b.text(tiny, "NM", right, y + barUpper, DIM, Batch.RIGHT, 1.1f * d)
            b.text(word, a.miles, right - nmW - 3 * d, y + barUpper, INK, Batch.RIGHT)
            pointer(figures + 6 * d, y + barLower - prose.capHeight / 2, a.relative, INK)
            b.text(prose, a.bearing, right, y + barLower, DIM, Batch.RIGHT)
        }
    }

    /** A small arrow turned `relative` degrees right of the way the aircraft goes, up for ahead; a dot without one. 12 long, as on the panel. */
    private fun pointer(x: Float, y: Float, relative: Int, c: Int) {
        if (relative == 32767) { b.circle(x, y, 2.2f * d, c); return }
        val a = Math.toRadians(relative.toDouble()); val sn = sin(a).toFloat(); val cs = cos(a).toFloat()
        fun px(along: Float, across: Float) = x + (along * sn + across * cs) * d
        fun py(along: Float, across: Float) = y + (-along * cs + across * sn) * d
        b.line(px(-6f, 0f), py(-6f, 0f), px(1f, 0f), py(1f, 0f), 1.5f * d, c)
        b.triangle(px(6f, 0f), py(6f, 0f), px(0f, -4f), py(0f, -4f), px(0f, 4f), py(0f, 4f), c)
    }

    private fun barWords(k: Words, f: Flight, x: Float, y: Float, bw: Float) {
        val pad = BAR_PAD * d
        val x0 = x + pad; val right = x + bw - pad
        val top = y + 14 * d; val foot = y + 33 * d
        val columns = barColumns(bw); val column = bw / columns
        val split = x + bw * 2 / 5
        val title = tone(k.barTitleTone, f)
        when (k.barLeft) {
            BarLeft.MissedText -> { arrow(x0, top, title); wrapped(k.barText, x0 + 26 * d, right, top, foot); return }
            BarLeft.Nearest -> {
                if (k.barNearCount == 0) {
                    label(k.barLabel, x0, y + 12 * d, tone(k.barLabelTone, f))
                    var end = x0 + mid(wordBig, k.barTitle, x0, foot - d, title) + 9 * d
                    end += mid(prose, k.barWhere, end, foot, tone(k.barWhereTone, f))
                    if (k.barMark.isNotEmpty()) label(k.barMark, end + 11 * d, foot, GREEN)
                } else nearby(k, f, x, y, column, columns)
            }
            BarLeft.NoNearest -> {
                b.text(word, k.barTitle, x0, y + barUpper, title)
                b.text(prose, k.barWhere, x0, y + barLower, tone(k.barWhereTone, f))
            }
            BarLeft.Leg, BarLeft.LegWaiting, BarLeft.Step -> {
                arrow(x0, y + barUpper - wordBig.capHeight / 2, title)
                val tx = x0 + 26 * d
                b.clip(tx, y, split - pad - tx, 48 * d)
                b.text(wordBig, k.barTitle, tx, y + barUpper, title)
                if (k.barLeft == BarLeft.LegWaiting) b.text(word, k.barWhere, tx, y + barLower, tone(k.barWhereTone, f))
                else {
                    var end = tx + b.text(prose, k.barWhere, tx, y + barLower, tone(k.barWhereTone, f))
                    if (k.barWhen.isNotEmpty()) { end += b.text(prose, " · ", end, y + barLower, FAINT); b.text(word, k.barWhen, end, y + barLower, INK) }
                }
                b.unclip()
            }
        }
        val line = tone(k.barLineTone, f); val detail = tone(k.barDetailTone, f)
        val head = tone(k.barHeadTone, f); val side = tone(k.barSideTone, f)
        // The panel no longer sends Position or Fix (retired in version 7: the GPS is the chip on the shelf).
        if (k.barRight == BarRight.Nothing || k.barRight == BarRight.Position || k.barRight == BarRight.Fix) return
        b.rect(split, y + barUpper - 10 * d, max(1f, .8f * d), barLower - barUpper + 11 * d, RULE)
        val from = split + pad; val to = right - 18 * d
        when (k.barRight) {
            BarRight.Lines -> { b.text(word, k.barLine, from, y + barUpper, line); b.text(prose, k.barDetail, from, y + barLower, detail) }
            BarRight.Glide -> {
                if (k.barFigure.isNotEmpty()) {
                    val c = tone(k.barFigureTone, f)
                    val end = from + mid(numMid, k.barFigure, from, y + 17 * d, c)
                    label(k.barUnit, end + 7 * d, y + 19 * d, c)
                } else mid(word, k.barLine, from, y + 17 * d, line)
                b.clip(from, y + 26 * d, right - from, 22 * d)
                mid(prose, k.barDetail, from, y + 37 * d, detail)
                b.unclip()
            }
            BarRight.Progress -> {
                // The leg as a line: flown behind the aircraft's chevron, still to fly from it to the waypoint's dot.
                if (k.barHead.isNotEmpty()) b.text(tiny, k.barHead, from, y + barLabel, head, Batch.LEFT, 1.1f * d)
                val ly = y + barUpper - word.capHeight / 2
                val own = from + k.barProgress / 255f * (to - from - 18 * d)
                b.rect(from, ly - d, own - from, 2 * d, fade(WHITE, .16f))
                b.rect(own + 8 * d, ly - d, to - own - 8 * d, 2 * d, title)
                b.triangle(own - 7 * d, ly - 7 * d, own + 8 * d, ly, own - 3 * d, ly, INK)
                b.triangle(own - 3 * d, ly, own + 8 * d, ly, own - 7 * d, ly + 7 * d, INK)
                b.circle(to, ly, 4.5f * d, title)
                b.text(tiny, k.barSideHead, to, y + barLabel, DIM, Batch.CENTRE, 1.1f * d)
                b.text(word, k.barSide, to, y + barLower, side, Batch.CENTRE)
                if (k.barThen.isNotEmpty()) b.text(prose, k.barThen, from, y + barLower, DIM)
            }
            else -> {
                // An approach: its head over its line, in the panel's tones (MINIMUMS in ice, as its banner).
                label(k.barHead, from, y + 12 * d, head)
                var room = right - from
                if (k.barRight == BarRight.OnPath) {
                    label(k.barSideHead, right, y + 12 * d, DIM, Batch.RIGHT)
                    room -= mid(word, k.barSide, right, foot, side, Batch.RIGHT) + 10 * d
                } else if (k.barRight == BarRight.Approach && k.barSide.isNotEmpty()) mid(word, k.barSide, right, y + 12 * d, side, Batch.RIGHT)
                b.clip(from, y + 22 * d, room, 26 * d)
                mid(word, k.barLine, from, foot, line)
                b.unclip()
            }
        }
    }

    /**
     * Start-up, reported where navigation will be: what the panel is waiting for, in its words, and one segment
     * for each of its nine systems as it reports them.
     */
    private fun bootBar(k: Words, f: Flight, x: Float, y: Float, bw: Float) {
        val x0 = x + 18 * d; val right = x + bw - 16 * d
        val top = y + 14 * d; val foot = y + 33 * d
        val now = Session.link.now()
        val ready = k.flags and WordsFlag.BootReady != 0
        val trouble = ready && k.bootTone != Tone.Green
        val ix = x0 + 7 * d
        if (!ready) {
            // At work: eight points round a ring, the bright one going round.
            val at = (now % 1200) / 1200f
            for (i in 0 until 8) {
                val a = i / 8f * 2f * PI.toFloat()
                val lag = (((at - i / 8f) % 1f) + 1f) % 1f
                b.circle(ix + sin(a) * 6 * d, top - cos(a) * 6 * d, 1.3f * d, fade(ICE, .18f + .82f * (1f - lag)))
            }
        } else if (trouble) {
            b.triangle(ix, top - 7.5f * d, ix - 8 * d, top + 6 * d, ix + 8 * d, top + 6 * d, AMBER)
            b.rect(ix - .9f * d, top - 3 * d, 1.8f * d, 5 * d, NIGHT)
            b.rect(ix - .9f * d, top + 3.2f * d, 1.8f * d, 1.8f * d, NIGHT)
        } else {
            stroke(ix - 6 * d, top, ix - 2 * d, top + 4 * d, 1.8f * d, GREEN)
            stroke(ix - 2 * d, top + 4 * d, ix + 6 * d, top - 5 * d, 1.8f * d, GREEN)
        }
        mid(wordBig, k.bootHeadline, x0 + 26 * d, top, tone(k.bootTone, f))
        val seg = 14 * d; val gap = 4 * d
        val sx = right - (9 * seg + 8 * gap)
        b.clip(x0 + 26 * d, y + 22 * d, sx - 16 * d - (x0 + 26 * d), 26 * d)
        mid(prose, k.bootHint, x0 + 26 * d, foot, DIM)
        b.unclip()
        var done = 0
        for (i in 0 until 9) if (k.bootChecks[i] >= CheckState.Passed) done++
        label("SYSTEMS", sx, y + 12 * d, if (trouble) AMBER else DIM)
        var n = put(done); chars[n++] = '/'; n = put(9, n)
        midChars(numSmall, n, right, y + 12 * d, DIM, Batch.RIGHT)
        for (i in 0 until 9) {
            val color = when (k.bootChecks[i].toInt()) {
                CheckState.Pending -> fade(WHITE, .13f)
                // A slow pulse: this one is being worked on.
                CheckState.Working, CheckState.Acquiring -> { val phase = ((now / 40 + i * 5) % 32).toInt(); fade(ICE, (10 + (if (phase < 16) phase else 31 - phase)) / 32f) }
                CheckState.Passed -> fade(INK, .81f)
                CheckState.Attention -> AMBER
                else -> RED
            }
            b.box(sx + i * (seg + gap), y + 30 * d, seg, 4 * d, 0f, color)
        }
    }

    /** The link's state, when it is not simply working. Calm: one line, no colour until it matters. */
    private fun link(have: Boolean, since: Int) {
        val state = Session.linkState
        val words = when {
            Session.source == Source.None -> "Not connected to a panel"
            state == LinkState.Searching && !have -> "Looking for the panel"
            // A panel of another version is heard and cannot be read: said for as long as it is so.
            Session.otherVersion != 0 && !(have && since < LINK_LIMIT_MS) -> "The app and the panel are different versions"
            state == LinkState.Lost || (have && since >= LINK_LIMIT_MS) -> "No data from the panel"
            have && Session.frameStale -> "The panel has stopped updating"
            !have -> "Waiting for the panel"
            else -> return
        }
        val tw = wordBig.width(words) + 40 * d
        val y = cy + 40 * d
        b.glass(cx - tw / 2, y, tw, 40 * d, 0f, 0xD804070C.toInt(), 4.5f)
        edges(cx - tw / 2, y, tw, 40 * d, ALL, if (have) fade(AMBER, .9f) else LINE)
        mid(wordBig, words, cx, y + 20 * d, if (have) AMBER else INK, Batch.CENTRE)
    }

    /** How fresh the picture is, for testing: message age, link round trip, messages a second, the frame's cost. */
    private fun latency(f: Flight, since: Int) {
        val l = Session.link
        val x = speedX + speedW + 30 * d
        var y = wordsFoot() - 64 * d
        var n = put("age ", 0)
        // With the clocks matched, the true age: the panel's clock now less the clock it stamped the message with.
        val age = if (l.clockKnown) (l.panelNow() - f.panelMs).coerceIn(0, 9999).toInt() else since
        n = put(age, n); n = put(if (l.clockKnown) " ms" else " ms since arrival", n)
        midChars(tiny, n, x, y, INK); y += 14 * d
        n = put("link ", 0); n = put(l.bestRttMs, n); n = put(" ms  ", n); n = put(l.flightsPerSecond, n); n = put("/s  lost ", n); n = put(l.lostInLastMinute, n)
        midChars(tiny, n, x, y, INK); y += 14 * d
        n = put("frame ", 0); n = put((stage.workMs * 10).toInt() / 10, n); chars[n++] = '.'; n = put((stage.workMs * 10).toInt() % 10, n); n = put(" ms  gap ", n); n = put(l.longestGapMs, n)
        midChars(tiny, n, x, y, INK); y += 14 * d
        n = put("drawn ", 0); n = put(stage.drawnPerSecond.roundToInt(), n); n = put("/s of ", n); n = put(stage.askedPerSecond.roundToInt(), n)
        midChars(tiny, n, x, y, INK)
    }

    // ---- The moving map at the right ---------------------------------------------------------------
    private fun mapSide() = h - 74 * d

    /** Room for the map beside a flight display still wide enough for its two cards; never beside a tablet's own map. */
    private fun mapRoom(full: Float) = Session.mapBeside == 0f && d > 0f && full - mapSide() - 8 * d >= 430 * d

    /** How much of the screen's width the map takes now, for the flight display to leave it (FlightDisplay.kt). */
    fun insetWidth(full: Float): Float = if (!mapRoom(full)) 0f else map.shown * (mapSide() + 8 * d)

    /**
     * The map, square, at the right from the top of the screen to the bar, and its handle: a small grip on the
     * edge of the screen while it is away, on the map's own edge while it is out. A tap on the handle puts it out
     * or away, and a drag slides it as far as the finger goes; the flight display narrows with it.
     */
    private fun mapInset(f: Flight, fresh: Boolean, heading: Float, now: Long, dt: Float) {
        if (!mapRoom(fullW)) { map.shown = 0f; map.wanted = false; if (dragKind == A_MAP) dragKind = 0; return }
        val held = dragKind == A_MAP
        map.step(dt, held)
        val side = mapSide()
        val mx = w - 8 * d
        if (map.shown > .002f)
            map.draw(b, d, mx, 8 * d, side, f, Session.nav, if (Session.haveWords) Session.words else null, fresh, heading,
                word, tiny, prose, now) { x, y, ww, hh, a -> hit(x, y, ww, hh, a) }
        val hx = w - 8 * d; val hy = 8 * d + side * .5f
        val tw = 16 * d; val th = 66 * d
        b.glass(hx - tw / 2, hy - th / 2, tw, th, tw / 2, if (held) KEY_DOWN else SHEET, 4f)
        b.box(hx - tw / 2, hy - th / 2, tw, th, tw / 2, if (held) fade(ICE, .5f) else SHEET_EDGE, hair())
        // The grip, and a chevron each end the way it will go.
        val grip = fade(INK, if (held) .9f else .55f)
        b.rect(hx - 2.6f * d, hy - 8 * d, 1.5f * d, 16 * d, grip)
        b.rect(hx + 1.1f * d, hy - 8 * d, 1.5f * d, 16 * d, grip)
        val way = if (map.wanted) 1f else -1f
        for (end in -1..1 step 2) {
            val cy0 = hy + end * 21 * d
            b.line(hx - 2 * d * way, cy0 - 4 * d, hx + 2 * d * way, cy0, 1.4f * d, fade(ICE, .8f))
            b.line(hx + 2 * d * way, cy0, hx - 2 * d * way, cy0 + 4 * d, 1.4f * d, fade(ICE, .8f))
        }
        hit(hx - 22 * d, hy - 52 * d, 44 * d, 104 * d, A_MAP)
    }

    // ---- The targets' sheets ---------------------------------------------------------------------
    /**
     * The sheet a head, a tape or the strip opens, as on the panel: one at a time, closed by a touch anywhere else
     * or after a few seconds untouched. The heading's lies across the lower view: − and + either side of a ribbon,
     * its picks under them, and Clear. The altitude's and the speed's are twins standing beside their columns,
     * the altitude's left of its column and the speed's right of its own: a ribbon laid out like the tape with +
     * over it and − under it, the picks beside it, and Clear at the foot. Any touch on a sheet sets its target at
     * once; one opened for a target not set starts at the present value, marked as not set, and sets nothing until
     * touched. A pick does its job and closes the sheet; the altitude's rate does not. The altimeter's card and the
     * alert log are sheets too, one at a time with the rest.
     */
    private fun sheets(f: Flight, fresh: Boolean, now: Long) {
        // A setting stepped to and not sent goes with its sheet: nothing is left waiting to be sent unseen.
        if (sheet != A_BARO) baroPending = 0
        if (sheet == 0) return
        // The log is read, not set: it waits for its Close, or a touch off it, as the panel's does, and stays open when
        // the panel is no longer heard, when what was up before is worth a look. It sends nothing.
        val log = sheet == A_ALERT_LOG
        val idle = when (sheet) { A_BARO -> BARO_IDLE_MS; A_ALERT_LOG -> Long.MAX_VALUE; else -> SHEET_IDLE_MS }
        if ((!fresh && !log) || (now - sheetAt > idle && dragKind == 0)) { sheet = 0; return }
        if (dragKind == A_HOLD) holdRepeat(f, now)
        // A touch anywhere else closes it; the heads, the tapes and the strip stay keys over a target's sheet, so one
        // opens its own sheet in this one's place, or closes it, and a drag on a tape still sets it. Off the log a
        // touch shuts it and does nothing else, as on the panel.
        hit(0f, 0f, w, h, A_CLOSE)
        if (!log) for (a in KEEP_OVER_SHEETS) rehit(a)
        val slide = min(1f, (now - sheetOpened) / 160f).let { it * it * (3f - 2f * it) }
        val keep = b.alpha
        b.alpha = keep * slide
        when (sheet) {
            A_BARO -> baroSheet(f, slide)
            A_ALERT_LOG -> alertLogSheet()
            A_HEADING -> headingSheet(f, slide)
            else -> columnSheet(f, sheet == A_SPEED, slide)
        }
        b.alpha = keep
    }

    /** The last place laid down this frame for `action`, laid down again on top. */
    private fun rehit(action: Int) {
        for (i in hits - 1 downTo 0) if (hitAct[i] == action) {
            hit(hitBox[4 * i], hitBox[4 * i + 1], hitBox[4 * i + 2] - hitBox[4 * i], hitBox[4 * i + 3] - hitBox[4 * i + 1], action)
            return
        }
    }

    /** The heading's sheet, over the lower view as on the panel: − and + either side of the ribbon, its picks and Clear under them. */
    private fun headingSheet(f: Flight, slide: Float) {
        val x = shelfX; val sw = shelfW
        val rh = 34 * d; val ph = 40 * d; val gap = 6 * d
        val sh = gap + rh + gap + ph + gap
        val y = navTop - 6 * d - sh + (1f - slide) * 14 * d
        sheetFrame(x, y, sw, sh)
        val ry = y + gap
        // − and +: a degree a tap, faster held.
        val kw = 56 * d
        sheetKey(x + 8 * d, ry, kw, rh, "−", A_STEP_DOWN)
        sheetKey(x + sw - 8 * d - kw, ry, kw, rh, "+", A_STEP_UP)
        // The ribbon: the scale slides under the value. The gold mark is where the aircraft is now.
        val rx = x + 8 * d + kw + 8 * d; val rw = sw - 2 * (16 * d + kw); val mx = rx + rw / 2
        val unit = 3f * d
        val value = sheetValue(f)
        val set = targetSet(f, AXIS_HEADING)
        b.box(rx, ry, rw, rh, 5 * d, CARD)
        b.clip(rx, ry, rw, rh)
        val span = rw / 2 / unit
        val n = put(((value.roundToInt() % 360) + 360) % 360, 0, 3).let { chars[it] = '°'; it + 1 }
        val vw = numMid.width(chars, n) + 24 * d
        val clear = vw / 2 + (if (set) 18 else 70) * d
        var t = floor((value - span) / 5).toInt() * 5
        while (t <= value + span) {
            val tx = mx + (t - value) * unit
            val a = (min(tx - rx, rx + rw - tx) / (60 * d)).coerceIn(0f, 1f)
            val big = ((t % 10) + 10) % 10 == 0
            b.rect(tx - .6f * d, ry + rh - (if (big) 10f else 6f) * d, 1.2f * d, (if (big) 10f else 6f) * d, fade(INK, .5f * a))
            // Every 30 degrees named: closer, they crowd.
            if (((t % 30) + 30) % 30 == 0 && abs(tx - mx) > clear) midChars(numSmall, put(((t % 360) + 360) % 360, 0, 3), tx, ry + 12 * d, fade(DIM, a), Batch.CENTRE)
            t += 5
        }
        if (f.valid and Valid.Heading != 0 && f.heading.isFinite()) {
            val nx = mx + Geo.wrap180(f.heading - value) * unit
            b.triangle(nx - 5 * d, ry + rh, nx + 5 * d, ry + rh, nx, ry + rh - 7 * d, fade(GOLD, .9f))
        }
        b.unclip()
        put(((value.roundToInt() % 360) + 360) % 360, 0, 3); chars[n - 1] = '°'
        valueBox(mx - vw / 2, ry + 3 * d, vw, rh - 6 * d, n, numMid, set)
        hit(rx, ry - 4 * d, rw, rh + 8 * d, A_RIBBON)

        // Picks, then Clear: one row of keys that share their edges.
        val py = ry + rh + gap
        val count = headingPicks(f)
        val pw = (sw - 16 * d) / (count + 1)
        for (i in 0 until count)
            cellKey(x + 8 * d + i * pw, py, pw + hair(), ph, pickWords[i], pickFig[i], A_PICK + pickActs[i], if (pickNav[i]) MAGENTA else INK, pickNow[i])
        clearKey(x + 8 * d + count * pw, py, pw, ph, set || f.fdLateral == Lateral.Nav)
    }

    /**
     * The altitude's sheet left of its column, or the speed's right of its own: twins, the same size, rows and keys.
     * Next to the column a ribbon laid out like the tape, + over it and − under it; beside that the picks, and
     * Clear at the foot. The altitude's also chooses how to get there: FLC at the profile's speeds, or a rate.
     */
    private fun columnSheet(f: Flight, speed: Boolean, slide: Float) {
        val sw = COLUMN_SHEET_W * d
        val top = stripBase + 18 * d; val foot = navTop - 8 * d
        val x = (if (speed) speedX + speedW + 8 * d else altX - 8 * d - sw) + (1f - slide) * (if (speed) -14f else 14f) * d
        val sh = foot - top
        sheetFrame(x, top, sw, sh)
        val pad = 6 * d
        val rw = 76 * d
        val kh = ((sh - 2 * pad - 14 * d - 2 * pad) / 7f).coerceAtMost(40 * d)
        // The ribbon's column, next to the tape: + at the top, the ribbon, − at the foot.
        val rx = if (speed) x + pad else x + sw - pad - rw
        sheetKey(rx, top + pad, rw, kh, "+", A_STEP_UP)
        sheetKey(rx, foot - pad - kh, rw, kh, "−", A_STEP_DOWN)
        vRibbon(f, rx, top + pad + kh + pad, rw, sh - 2 * kh - 4 * pad, if (speed) AXIS_SPEED else AXIS_ALTITUDE)
        // The picks' column: rows of one height that share their edges.
        val px = if (speed) rx + rw + pad else x + pad
        val pw = sw - rw - 3 * pad
        var y = top + pad
        val axis = if (speed) AXIS_SPEED else AXIS_ALTITUDE
        val profile = if (Session.haveStatus) Session.status.profile else null
        if (speed) {
            val ias = f.valid and Valid.Ias != 0 && f.iasKt.isFinite() && f.iasKt >= 20f
            if (ias) { rowKey(px, y, pw, kh, "Current", figure(0, f.iasKt.roundToInt()), A_PICK + Pick.SpeedHere, now = true); y += kh - hair() }
            if (profile != null) {
                // The profile's own speeds, as the panel's sheet has them (never constants here), fastest first as
                // the tape runs: descent, cruise climb, best glide, best rate (VY), approach (VREF).
                ownKt[0] = profile[6]; ownKt[1] = profile[5]; ownKt[2] = profile[3]; ownKt[3] = profile[13]; ownKt[4] = profile[9]
                for (i in 0 until 5) ownOrder[i] = i
                for (i in 1 until 5) {
                    var j = i
                    while (j > 0 && ownKt[ownOrder[j]] > ownKt[ownOrder[j - 1]]) { val t = ownOrder[j]; ownOrder[j] = ownOrder[j - 1]; ownOrder[j - 1] = t; j-- }
                }
                for (i in 0 until 5) {
                    val k = ownOrder[i]
                    if (ownKt[k].isFinite() && ownKt[k] > 0f) { rowKey(px, y, pw, kh, ownNames[k], figure(1 + k, ownKt[k].roundToInt()), A_PICK + ownPicks[k]); y += kh - hair() }
                }
            }
        } else {
            val half = (pw + hair()) / 2
            sheetKey(px, y, half, kh, "+500", A_PICK + Pick.Up500)
            sheetKey(px + half - hair(), y, pw - half + hair(), kh, "+1,000", A_PICK + Pick.Up1000)
            y += kh - hair()
            if (f.valid and Valid.Altitude != 0 && f.altFt.isFinite())
                rowKey(px, y, pw, kh, "Level", figure(8, (f.altFt / 100f).roundToInt() * 100, 1), A_PICK + Pick.Level, now = true)
            y += kh - hair()
            sheetKey(px, y, half, kh, "−500", A_PICK + Pick.Down500)
            sheetKey(px + half - hair(), y, pw - half + hair(), kh, "−1,000", A_PICK + Pick.Down1000)
            y += kh - hair()
            val vfr = vfrAltitude(f, sheetValue(f).roundToInt())
            if (vfr > 0) rowKey(px, y, pw, kh, "VFR cruise", figure(9, vfr, 1), A_PICK + Pick.Vfr)
            y += kh + pad
            // How it climbs or descends, as the panel's: the mode first, VS (a vertical speed) or FLC (flight level
            // change, holding a speed), the chosen one in ice; under it that mode's one setting. VS: the rate, − and +
            // stepping through the rates. FLC: the speed it holds now: the one selected, else the profile's climb or
            // descent speed, by which way the altitude set is.
            label("CLIMB / DESCENT", px + 4 * d, y + 5 * d)
            y += 14 * d
            val flc = f.fdFlags and Fd.LevelChange != 0
            val ias = f.valid and Valid.Ias != 0
            for (i in 0..1) {
                val isFlc = i == 1; val chosen = isFlc == flc; val usable = !isFlc || ias
                val n = put(if (isFlc) "FLC" else "VS", 0)
                modeKey(px + i * (half - hair()), y, if (i == 0) half else pw - half + hair(), kh, n,
                    if (usable && !chosen) A_RATE + (if (isFlc) 0 else rateChoice(f.selectedRate, 0)) else 0, chosen, usable)
            }
            y += kh + 4 * d
            if (flc) {
                val kt = when {
                    speedSet(f) -> f.selectedSpeed
                    profile == null -> 0
                    altitudeSet(f) && f.selectedAltitude < f.altFt - 50f -> profile[6].roundToInt()
                    else -> profile[5].roundToInt()
                }
                mid(word, "Holds", px + 4 * d, y + kh / 2, DIM)
                if (kt > 0) {
                    val uw = tiny.width(" KT")
                    mid(numSmall, figure(10, kt), px + pw - 4 * d - uw, y + kh / 2, INK, Batch.RIGHT)
                    mid(tiny, " KT", px + pw - 4 * d, y + kh / 2 + d, DIM, Batch.RIGHT)
                }
            } else {
                val sw = 40 * d
                val down = rateChoice(f.selectedRate, -1); val up = rateChoice(f.selectedRate, 1)
                rateStep(px, y, sw, kh, "−", down)
                rateStep(px + pw - sw, y, sw, kh, "+", up)
                midChars(numSmall, thousands(f.selectedRate, 0), px + pw / 2, y + kh / 2 - 6 * d, INK, Batch.CENTRE)
                mid(tiny, "FPM", px + pw / 2, y + kh / 2 + 9 * d, DIM, Batch.CENTRE)
            }
        }
        clearKey(px, foot - pad - kh, pw, kh, targetSet(f, axis))
    }

    /**
     * A sheet's ribbon standing up beside its tape: the scale laid out as the tape's, higher up, sliding under
     * the value as the finger drags it. The gold mark is where the aircraft is now.
     */
    private fun vRibbon(f: Flight, rx: Float, ry: Float, rw: Float, rh: Float, axis: Int) {
        val speed = axis == AXIS_SPEED
        val value = sheetValue(f)
        val set = targetSet(f, axis)
        val unit = if (speed) SPEED_RIBBON * d else ALT_RIBBON * d
        val step = if (speed) 5 else 100; val major = if (speed) 10 else 500
        // The value's box is level with the tape's own reading, so the two are read across, side by side.
        val bh = 26 * d
        val my = cy.coerceIn(ry + bh / 2 + 30 * d, ry + rh - bh / 2 - 12 * d)
        b.box(rx, ry, rw, rh, 5 * d, CARD)
        // The scale's figures are kept clear of the value's box and of the words over it.
        val n = if (speed) put(value.roundToInt()) else thousands(value.roundToInt(), 0)
        val clearUp = bh / 2 + (if (set) 10 else 24) * d; val clearDown = bh / 2 + 10 * d
        b.clip(rx, ry, rw, rh)
        val inner = if (speed) rx else rx + rw    // The edge toward the tape: the ticks run from it.
        val way = if (speed) 1f else -1f
        val span = rh / unit
        var t = floor((value - span) / step).toInt() * step
        while (t <= value + span + step) {
            val ty = my - (t - value) * unit
            if (ty < ry - 10 * d || ty > ry + rh + 10 * d) { t += step; continue }
            val a = (min(ty - ry, ry + rh - ty) / (24 * d)).coerceIn(0f, 1f)
            val big = ((t % major) + major) % major == 0
            val len = (if (big) 9f else 5f) * d
            b.rect(min(inner, inner + way * len), ty - .6f * d, len, 1.2f * d, fade(INK, .5f * a))
            val off = ty - my
            if (big && t >= 0 && (off < -clearUp || off > clearDown))
                midChars(numSmall, if (speed) put(t) else thousands(t, 0), inner + way * 14 * d, ty, fade(DIM, a), if (speed) Batch.LEFT else Batch.RIGHT)
            t += step
        }
        val now = if (speed) (if (f.valid and Valid.Ias != 0 && f.iasKt.isFinite()) f.iasKt else Float.NaN)
                  else (if (f.valid and Valid.Altitude != 0 && f.altFt.isFinite()) f.altFt else Float.NaN)
        if (now.isFinite()) {
            val ny = (my - (now - value) * unit).coerceIn(ry + 4 * d, ry + rh - 4 * d)
            val outer = if (speed) rx + rw else rx
            b.triangle(outer, ny - 5 * d, outer, ny + 5 * d, outer - way * 7 * d, ny, fade(GOLD, .9f))
        }
        b.unclip()
        if (speed) put(value.roundToInt()) else thousands(value.roundToInt(), 0)
        valueBox(rx + 4 * d, my - bh / 2, rw - 8 * d, bh, n, numRow, set)
        hit(rx, ry, rw, rh, A_RIBBON)
    }

    /** The value a ribbon sets, in its box: ice on the selected wash while set; while not, plain, dim and quiet. */
    private fun valueBox(x: Float, y: Float, vw: Float, vh: Float, n: Int, face: Glyphs.Face, set: Boolean) {
        b.box(x, y, vw, vh, 4 * d, if (set) SELECTED else READOUT)
        b.box(x, y, vw, vh, 4 * d, if (set) fade(ICE, .5f) else fade(WHITE, .12f), hair())
        midChars(face, n, x + vw / 2, y + vh / 2, if (set) ICE else DIM, Batch.CENTRE)
    }

    /** A sheet's glass, as the panel's: dark, rounded, a hairline round it, and the place a touch on it keeps it open. */
    private fun sheetFrame(x: Float, y: Float, sw: Float, sh: Float) {
        b.glass(x, y, sw, sh, 10 * d, SHEET_OPEN, 5.5f)
        b.box(x, y, sw, sh, 10 * d, SHEET_EDGE, hair())
        hit(x, y, sw, sh, A_SHEET)
    }

    /**
     * The altimeter setting's card, as the panel's (drawBaroEditor): against the altitude column, so the nose and the
     * left wing stay in sight, opaque, so nothing behind reads through its figures. In three groups, top to bottom:
     * what the altimeter and GPS read, side by side, with how far apart they are in words; the setting being dialled,
     * large, in ice while it is not the one in use, with its steps and the two settings a pilot dials whole, standard
     * pressure and the one GPS gives (SNS-165); and what to do with it. Nothing is sent until Set, on the ground as in
     * the air: a touch that was not meant, or one step too many, never moves the altitude flown by. The indicated
     * altitude is the draft's: it moves as the setting is dialled. On a short screen the rows are a little lower.
     */
    private fun baroSheet(f: Flight, slide: Float) {
        val now = Session.link.now()
        val cw = min(256 * d, altX - 8 * d - stripLeft())
        val x = altX - 8 * d - cw; val y = 56 * d + (1f - slide) * 14 * d
        val q = ((navTop - 8 * d - 56 * d) / (276 * d)).coerceIn(.78f, 1f)
        val ch = 276 * d * q
        val pad = 8 * d; val ix = x + pad; val iw = cw - 2 * pad; val half = floor(iw / 2)
        b.rect(x, y, cw, ch, SHEET_SOLID)
        edges(x, y, cw, ch, ALL, SHEET_EDGE)
        hit(x, y, cw, ch, A_SHEET)
        label("ALTIMETER SETTING", ix + 2 * d, y + 14 * d * q, FAINT)
        val draft = baroDraft(f, now)
        // What the altimeter and GPS read.
        val altY = y + 26 * d * q; val altH = 46 * d * q
        b.rect(ix, altY, iw, altH, CARD)
        edges(ix, altY, iw, altH, ALL)
        b.rect(ix + half, altY + hair(), hair(), altH - 2 * hair(), LINE)
        val known = f.valid and Valid.Altitude != 0 && f.altFt.isFinite() && f.baro > 0
        val indicated = if (known) f.altFt - altitudeOffset(f.baro) + altitudeOffset(draft) else Float.NaN
        val gpsKnown = f.valid and Valid.GpsAltitude != 0 && f.gpsAltFt.isFinite()
        baroAltitude(ix, altY, half, altH, "INDICATED", known, indicated)
        baroAltitude(ix + half, altY, iw - half, altH, "GPS", gpsKnown, f.gpsAltFt)
        // Between the two, in words: how far apart they read. Amber past 300 ft, where a setting is worth a look.
        val wordsY = altY + altH + 11 * d * q
        if (known && gpsKnown) {
            val apart = ((f.gpsAltFt - indicated) / 10f).roundToInt() * 10
            val said = if (abs(apart) < 20) "Indicated agrees with GPS"
                else "Indicated " + thousands(abs(apart)) + " ft " + (if (apart > 0) "below" else "above") + " GPS"
            mid(prose, said, ix + iw / 2, wordsY, if (abs(apart) > 300) AMBER else DIM, Batch.CENTRE)
        } else mid(prose, if (known) "No GPS altitude" else "No altitude source", ix + iw / 2, wordsY, FAINT, Batch.CENTRE)
        // The setting being dialled: ice once it is not the one in use, as a target set is, until Set.
        val valueY = altY + altH + 22 * d * q; val valueH = 44 * d * q
        run {
            var n = put(draft / 100); chars[n++] = '.'; n = put(draft % 100, n, 2)
            val unitW = word.width("inHg"); val fw = numBig.width(chars, n)
            val left = ix + (iw - fw - 8 * d - unitW) / 2
            midChars(numBig, n, left, valueY + valueH / 2, if (draft != f.baro) ICE else INK)
            mid(word, "inHg", left + fw + 8 * d, valueY + valueH / 2 + 2 * d, DIM)
        }
        // Steps, then the two settings a pilot dials whole: standard pressure and the one GPS gives.
        val stepY = valueY + valueH + 2 * d * q; val stepH = 36 * d * q
        val steps = arrayOf("−0.10", "−0.01", "+0.01", "+0.10")
        val stepActs = intArrayOf(A_BARO_MINUS10, A_BARO_MINUS, A_BARO_PLUS, A_BARO_PLUS10)
        for (i in 0..3) {
            val kx = ix + i * iw / 4; val kw = ix + (i + 1) * iw / 4 - kx + (if (i < 3) hair() else 0f)
            key(kx, stepY, kw, stepH, steps[i], stepActs[i])
        }
        val presetY = stepY + stepH - hair(); val presetH = 44 * d * q
        val k = Session.words; val told = Session.haveWords
        val gps = if (told && k.baroGps in 2500..3500) k.baroGps else 0
        val offered = f.state and State.BaroAdvised != 0 && f.baroSuggested > 0
        baroPreset(ix, presetY, half + hair(), presetH, q, "STD", 2992, "", FAINT, INK, draft, A_BARO_STD)
        baroPreset(ix + half, presetY, iw - half, presetH, q, "GPS", gps, if (told) k.baroGpsWord else "", tone(k.baroGpsTone, f),
            if (offered) ICE else INK, draft, A_BARO_USE)
        // What to do with it.
        val actionH = 40 * d * q; val actionY = y + ch - pad - actionH
        key(ix, actionY, half + hair(), actionH, "Cancel", A_BARO_CANCEL)
        key(ix + half, actionY, iw - half, actionH, "Set", A_BARO_SET, lit = true)
    }

    /** The setting being dialled: the one stepped to, else the one asked for and not yet seen, else the one in use. */
    private fun baroDraft(f: Flight, now: Long) =
        if (baroPending != 0) baroPending else if (baroAsked != 0 && now - baroAskedAt < ASKED_MS) baroAsked else f.baro

    /** The altimeter's offset from the standard pressure datum at a setting in hundredths of inHg, as the panel's altitudeOffset. */
    private fun altitudeOffset(hundredths: Int) = 145442.2f * ((hundredths / 2992f).toDouble().pow(.190263).toFloat() - 1f)

    /** A whole number with its thousands' comma and a minus sign, as the panel's thousands(). */
    private fun thousands(v: Int): String {
        val a = abs(v)
        val whole = if (a < 1000) a.toString() else (a / 1000).toString() + "," + (a % 1000).toString().padStart(3, '0')
        return if (v < 0) "−$whole" else whole
    }

    /** An altitude in the card's head: its label over the figure and FT, to the nearest 10 ft. Dashes when there is none. */
    private fun baroAltitude(x: Float, y: Float, w: Float, h: Float, name: String, known: Boolean, feet: Float) {
        label(name, x + 10 * d, y + 11 * d)
        val fy = y + h - 15 * d
        if (!known || !feet.isFinite()) { mid(numRow, "– – –", x + w - 10 * d, fy, FAINT, Batch.RIGHT); return }
        val unit = label("FT", x + w - 10 * d, fy + d, DIM, Batch.RIGHT)
        mid(numMid, thousands((feet / 10f).roundToInt() * 10), x + w - 10 * d - unit - 5 * d, fy, INK, Batch.RIGHT)
    }

    /**
     * A preset of the card: a cell with its name at the top left, what qualifies it at the top right and the setting
     * under them. Lit in ice, as anything chosen is, while it is the setting being dialled. With no setting, dashes,
     * and no key.
     */
    private fun baroPreset(x: Float, y: Float, w: Float, h: Float, q: Float, name: String, hundredths: Int, qualifier: String, qualifierTone: Int,
                           figureTone: Int, draft: Int, action: Int) {
        val lit = hundredths != 0 && hundredths == draft
        val down = pressed == action && Session.link.now() - pressedAt < 140
        b.rect(x, y, w, h, if (down) KEY_DOWN else if (lit) SELECTED else KEY)
        edges(x, y, w, h, ALL)
        if (lit) b.rect(x + hair(), y + h - 3 * d, w - 2 * hair(), 2 * d, ICE)
        label(name, x + 10 * d, y + 12 * d * q, if (lit) ICE else DIM)
        if (qualifier.isNotEmpty()) label(qualifier, x + w - 10 * d, y + 12 * d * q, qualifierTone, Batch.RIGHT)
        val fy = y + h - 14 * d * q
        if (hundredths == 0) { mid(numRow, "– –", x + w / 2, fy, FAINT, Batch.CENTRE); return }
        var n = put(hundredths / 100); chars[n++] = '.'; n = put(hundredths % 100, n, 2)
        midChars(numRow, n, x + w / 2, fy, if (lit) ICE else figureTone, Batch.CENTRE)
        hit(x, y, w, h, action)
    }

    /** A key of a sheet, as the panel's: a dark cell with a hairline, its words in the middle. Under the finger it lightens. */
    private fun sheetKey(x: Float, y: Float, kw: Float, kh: Float, words: String, action: Int, tone: Int = INK, small: String? = null) {
        val down = pressed == action && Session.link.now() - pressedAt < 140
        b.box(x, y, kw, kh, 4 * d, if (down) KEY_DOWN else KEY)
        // − and +, the steps, have the brightest edge on a sheet: what moves the target is seen first.
        val step = words == "−" || words == "+"
        b.box(x, y, kw, kh, 4 * d, if (tone == INK) fade(WHITE, if (step) .22f else .1f) else fade(tone, .5f), hair())
        val mx = x + kw / 2; val my = y + kh / 2
        // − and + are drawn, crisp at any size: the typeface's are a hyphen's width.
        if (words == "−" || words == "+") {
            b.rect(mx - 8 * d, my - d, 16 * d, 2 * d, tone)
            if (words == "+") b.rect(mx - d, my - 8 * d, 2 * d, 16 * d, tone)
        } else if (small == null) mid(word, words, mx, my, tone, Batch.CENTRE)
        else {
            val ww = numSmall.width(words); val sw = tiny.width(small) + 1.1f * d * (small.length - 1)
            val left = x + kw / 2 - (ww + 5 * d + sw) / 2
            mid(numSmall, words, left, y + kh / 2, tone)
            label(small, left + ww + 5 * d, y + kh / 2 + d, DIM)
        }
        hit(x, y, kw, kh, action)
    }

    /**
     * A row of a column sheet's picks, as the panel's: what it does at the left, dim, and the figure it sets at the
     * right, in ink. `now`: it takes what the aircraft is doing, and has the gold mark the ribbon has for the
     * aircraft.
     */
    private fun rowKey(x: Float, y: Float, kw: Float, kh: Float, words: String, figure: String?, action: Int, now: Boolean = false) {
        val down = pressed == action && Session.link.now() - pressedAt < 140
        b.box(x, y, kw, kh, 4 * d, if (down) KEY_DOWN else KEY)
        b.box(x, y, kw, kh, 4 * d, fade(WHITE, .1f), hair())
        var wx = x + 10 * d
        if (now) { nowMark(wx, y + kh / 2); wx += 11 * d }
        mid(word, words, wx, y + kh / 2, DIM)
        if (figure != null) mid(numSmall, figure, x + kw - 10 * d, y + kh / 2, INK, Batch.RIGHT)
        hit(x, y, kw, kh, action)
    }

    /** The gold mark of the aircraft now, pointing at what follows it: the ribbon's, small. */
    private fun nowMark(x: Float, cy: Float) = b.triangle(x, cy - 4 * d, x, cy + 4 * d, x + 6 * d, cy, fade(GOLD, .9f))

    /**
     * Clear, as the panel's: while there is a target to clear, a key with its word in ink; with none it is not a
     * key at all, no box, only "Not set" in faint.
     */
    private fun clearKey(x: Float, y: Float, kw: Float, kh: Float, usable: Boolean) {
        if (!usable) { mid(word, "Not set", x + kw / 2, y + kh / 2, FAINT, Batch.CENTRE); return }
        val down = pressed == A_CLEAR && Session.link.now() - pressedAt < 140
        b.box(x, y, kw, kh, 4 * d, if (down) KEY_DOWN else KEY)
        b.box(x, y, kw, kh, 4 * d, fade(WHITE, .16f), hair())
        mid(word, "Clear", x + kw / 2, y + kh / 2, INK, Batch.CENTRE)
        hit(x, y, kw, kh, A_CLEAR)
    }

    /** One of the heading's picks: what it does over the figure it sets, or its words alone. */
    private fun cellKey(x: Float, y: Float, kw: Float, kh: Float, words: String, figure: String?, action: Int, tone: Int, now: Boolean) {
        val down = pressed == action && Session.link.now() - pressedAt < 140
        b.box(x, y, kw, kh, 4 * d, if (down) KEY_DOWN else KEY)
        b.box(x, y, kw, kh, 4 * d, if (tone == INK) fade(WHITE, .1f) else fade(tone, .5f), hair())
        val mx = x + kw / 2
        if (figure == null) mid(word, words, mx, y + kh / 2, tone, Batch.CENTRE)
        else {
            val ww = tiny.width(words) + (if (now) 10 * d else 0f)
            var lx = mx - ww / 2
            if (now) { nowMark(lx, y + 11 * d); lx += 10 * d }
            mid(tiny, words, lx, y + 11 * d, if (tone == INK) DIM else tone)
            mid(numSmall, figure, mx, y + kh - 12 * d, tone, Batch.CENTRE)
        }
        hit(x, y, kw, kh, action)
    }

    /** One of the climb's two modes, VS or FLC: the one in use lit in ice with a line along its foot. */
    private fun modeKey(x: Float, y: Float, kw: Float, kh: Float, n: Int, action: Int, chosen: Boolean, usable: Boolean) {
        val down = action != 0 && pressed == action && Session.link.now() - pressedAt < 140
        b.box(x, y, kw, kh, 4 * d, if (down) KEY_DOWN else if (chosen) KEY_LIT else KEY)
        b.box(x, y, kw, kh, 4 * d, if (chosen) fade(ICE, .5f) else fade(WHITE, .12f), hair())
        if (chosen) b.rect(x + 6 * d, y + kh - 3 * d, kw - 12 * d, 1.5f * d, ICE)
        midChars(numSmall, n, x + kw / 2, y + kh / 2, if (!usable) FAINT else if (chosen) ICE else INK, Batch.CENTRE)
        if (action != 0) hit(x, y, kw, kh, action)
    }

    /** − or + by the vertical speed: the next rate down or up, `choice`; faint and untouchable at the rates' ends. */
    private fun rateStep(x: Float, y: Float, kw: Float, kh: Float, sign: String, choice: Int) {
        val action = if (choice > 0) A_RATE + choice else 0
        val down = action != 0 && pressed == action && Session.link.now() - pressedAt < 140
        b.box(x, y, kw, kh, 4 * d, if (down) KEY_DOWN else KEY)
        b.box(x, y, kw, kh, 4 * d, fade(WHITE, if (choice > 0) .16f else .06f), hair())
        val tone = if (choice > 0) INK else FAINT
        val mx = x + kw / 2; val my = y + kh / 2
        b.rect(mx - 6 * d, my - .8f * d, 12 * d, 1.6f * d, tone)
        if (sign == "+") b.rect(mx - .8f * d, my - 6 * d, 1.6f * d, 12 * d, tone)
        if (action != 0) hit(x, y, kw, kh, action)
    }

    /** The choice (1 on) of a rate in RATES: the nearest to `fpm` with way 0, else the next below or above; 0 for none. */
    private fun rateChoice(fpm: Int, way: Int): Int {
        var best = 0
        for (i in 1..RATES.size) {
            val r = RATES[i - 1]
            if (if (way < 0) r < fpm else if (way > 0) r > fpm && best == 0 else best == 0 || abs(r - fpm) < abs(RATES[best - 1] - fpm)) best = i
        }
        return best
    }

    /**
     * The picks the panel offers on the heading's sheet (directorPicks in its FlightScreen.h), in its order and
     * words. Worked out into the fields below; returns how many.
     */
    private fun headingPicks(f: Flight): Int {
        var n = 0
        fun add(words: String, act: Int, nav: Boolean = false, fig: String? = null, now: Boolean = false) {
            pickWords[n] = words; pickActs[n] = act; pickNav[n] = nav; pickFig[n] = fig; pickNow[n] = now; n++
        }
        val nav = Session.nav
        val leg = nav.leg and Leg.Active != 0 && nav.leg and Leg.Valid != 0
        val flyingNav = f.fdLateral == Lateral.Nav
        // Each with the heading it sets, from the one set or, unset, the one flown.
        val base = sheetValue(f).roundToInt()
        add("Left 90°", Pick.Left90, fig = figure(4, base - 90, 2))
        add("Right 90°", Pick.Right90, fig = figure(5, base + 90, 2))
        add("Reverse", Pick.Reverse, fig = figure(6, base + 180, 2))
        if (leg && nav.toIdent.isNotEmpty()) add("Direct", Pick.Waypoint, true, nav.toIdent)
        // Off a heading (on the leg, or nothing set): the one the aircraft is on, as the panel offers it.
        if (!headingSet(f) && f.valid and Valid.Heading != 0 && f.heading.isFinite())
            add("Hold", Pick.Hold, fig = figure(7, f.headingLegend, 2), now = true)
        if (leg && (!flyingNav || (nav.leg and Leg.Direct != 0 && nav.planIndex >= 1))) add("Follow leg", Pick.FollowLeg, true)
        return n
    }
    private val pickWords = Array(6) { "" }
    private val pickFig = arrayOfNulls<String>(6); private val pickNow = BooleanArray(6)
    private val pickActs = IntArray(6); private val pickNav = BooleanArray(6)
    // The profile's own speeds on the speed's sheet, in the order they are read from it, then put fastest first.
    private val ownNames = arrayOf("Descent", "Cruise climb", "Best glide", "Best rate", "Approach")
    private val ownPicks = intArrayOf(Pick.SpeedDescent, Pick.SpeedClimb, Pick.SpeedGlide, Pick.SpeedBestRate, Pick.SpeedApproach)
    private val ownKt = FloatArray(5); private val ownOrder = IntArray(5)
    private val cacheKey = arrayOfNulls<String>(8); private val cacheText = arrayOfNulls<String>(8)
    /** `head` + `tail`, made once for as long as they stay the same: the sheet is drawn every frame. */
    private fun cached(slot: Int, head: String, tail: String): String {
        if (cacheKey[slot] != tail || cacheText[slot]?.startsWith(head) != true) { cacheKey[slot] = tail; cacheText[slot] = head + tail }
        return cacheText[slot]!!
    }

    /**
     * The next VFR cruising altitude above, by the hemispheric rule on the magnetic track: odd thousands and 500
     * eastbound, even westbound, as the panel's vfrAltitude. 0 when there is none.
     */
    private fun vfrAltitude(f: Flight, from: Int): Int {
        var track = if (f.valid and Valid.Track != 0 && f.track.isFinite()) f.track else if (f.valid and Valid.Heading != 0) f.heading else Float.NaN
        if (!track.isFinite()) return 0
        if (f.valid and Valid.Track != 0 && f.state and State.NorthMagnetic != 0 && Session.haveNav) track -= Session.nav.variation
        val east = Geo.wrap360(track) < 180f
        for (i in 1..17) {
            val feet = i * 1000 + 500
            if ((i % 2 == 1) == east && feet > from + 50) return feet
        }
        return 0
    }

    /** Writes a whole number with its thousands marked into `chars` from `at`: 3,500. Returns where it ends. */
    private fun thousands(value: Int, at: Int): Int {
        var n = at
        var v = value
        if (v < 0) { chars[n++] = '−'; v = -v }
        if (v >= 1000) { n = put(v / 1000, n); chars[n++] = ','; n = put(v % 1000, n, 3) } else n = put(v, n)
        return n
    }

    /**
     * A figure as text, kept for as long as it stays the same: the sheets are drawn every frame. `kind`: 0 as it is,
     * 1 with its thousands marked, 2 a heading's three figures and degree sign, 3 a speed in knots.
     */
    private fun figure(slot: Int, value: Int, kind: Int = 0): String {
        val key = value * 4 + kind
        if (figureFor[slot] != key || figureText[slot] == null) {
            figureFor[slot] = key
            figureText[slot] = when (kind) {
                1 -> String(chars, 0, thousands(value, 0))
                2 -> { val n = put(((value % 360) + 360) % 360, 0, 3); chars[n] = '°'; String(chars, 0, n + 1) }
                3 -> "$value KT"
                else -> value.toString()
            }
        }
        return figureText[slot]!!
    }
    private val figureFor = IntArray(16); private val figureText = arrayOfNulls<String>(16)

    // ---- The targets: what is set, what was just asked for, and where a sheet starts -----------------------
    /** Which target a sheet sets. */
    private fun sheetAxis() = when (sheet) { A_HEADING -> AXIS_HEADING; A_SPEED -> AXIS_SPEED; else -> AXIS_ALTITUDE }

    /** The target a finger is moving now, once it has moved: -1 when none. */
    private fun dragAxis(): Int = if (!dragMoved) -1 else when (dragKind) {
        A_STRIP -> AXIS_HEADING; A_TAPE -> AXIS_ALTITUDE; A_SPEED_TAPE -> AXIS_SPEED
        A_RIBBON -> sheetAxis()
        else -> -1
    }

    /** Whether a target is set, as the panel has it or as just asked for. */
    private fun targetSet(f: Flight, axis: Int): Boolean = when (axis) {
        AXIS_HEADING -> askedHeadingFresh() || headingSet(f)
        AXIS_SPEED -> askedSpeedFresh() || speedSet(f)
        else -> askedAltitudeFresh() || altitudeSet(f)
    }

    /**
     * Where a target stands: as just asked for, as the panel has it, or, while it is not set, the present value,
     * from which a touch sets it.
     */
    private fun targetFrom(f: Flight, axis: Int): Float = when (axis) {
        AXIS_HEADING -> when {
            askedHeadingFresh() -> askedHeading
            headingSet(f) && f.selectedHeading.isFinite() -> f.selectedHeading
            f.valid and Valid.Heading != 0 && f.heading.isFinite() -> f.headingLegend.toFloat()
            f.selectedHeading.isFinite() -> f.selectedHeading
            else -> 0f
        }
        AXIS_SPEED -> when {
            askedSpeedFresh() -> askedSpeed.toFloat()
            speedSet(f) -> f.selectedSpeed.toFloat()
            f.valid and Valid.Ias != 0 && f.iasKt.isFinite() && f.iasKt >= 20f -> f.iasKt.roundToInt().toFloat()
            Session.haveStatus && Session.status.profile[5] > 0f -> Session.status.profile[5].roundToInt().toFloat()
            else -> 100f
        }
        else -> when {
            askedAltitudeFresh() -> askedAltitude.toFloat()
            altitudeSet(f) -> f.selectedAltitude.toFloat()
            f.valid and Valid.Altitude != 0 && f.altFt.isFinite() -> (f.altFt / 100f).roundToInt() * 100f
            else -> f.selectedAltitude.toFloat().coerceIn(ALT_LOW.toFloat(), ALT_HIGH.toFloat())
        }
    }

    /** What the sheet's ribbon shows: the value as the finger has it, or where the target stands. */
    private fun sheetValue(f: Flight): Float = if (dragKind == A_RIBBON) dragValue else targetFrom(f, sheetAxis())

    private fun askedHeadingFresh() = askedHeadingAt != 0L && Session.link.now() - askedHeadingAt < ASKED_MS
    private fun askedAltitudeFresh() = askedAltitudeAt != 0L && Session.link.now() - askedAltitudeAt < ASKED_MS
    private fun askedSpeedFresh() = askedSpeedAt != 0L && Session.link.now() - askedSpeedAt < ASKED_MS
    private var refusedSeen = 0
    private var askedHeading = 0f; private var askedHeadingAt = 0L
    private var askedAltitude = 0; private var askedAltitudeAt = 0L
    private var askedSpeed = 0; private var askedSpeedAt = 0L

    /** Asks the panel for a target, and keeps what was asked until the panel's stream shows it. */
    private fun ask(axis: Int, value: Float, now: Long) {
        when (axis) {
            AXIS_HEADING -> { askedHeading = Geo.wrap360(value.roundToInt().toFloat()); askedHeadingAt = now; Session.link.send(Cmd.SetHeading, x = askedHeading) }
            AXIS_SPEED -> { askedSpeed = value.roundToInt().coerceIn(SPEED_LOW, SPEED_HIGH); askedSpeedAt = now; Session.link.send(Cmd.SetSpeed, a = askedSpeed) }
            else -> { askedAltitude = ((value / 100f).roundToInt() * 100).coerceIn(ALT_LOW, ALT_HIGH); askedAltitudeAt = now; Session.link.send(Cmd.SetAltitude, a = askedAltitude) }
        }
    }

    /** − or + on a sheet: a degree, a hundred feet or a knot, from what was last asked for. Held, it steps on, faster. */
    private fun step(f: Flight, up: Boolean, now: Long) {
        val axis = sheetAxis()
        val unit = if (axis == AXIS_ALTITUDE) 100f else 1f
        ask(axis, targetFrom(f, axis) + if (up) unit else -unit, now)
        sheetAt = now
    }

    private fun holdRepeat(f: Flight, now: Long) {
        if (now < holdNext) return
        val held = now - holdFrom
        step(f, holdKey == A_STEP_UP, now)
        holdNext = now + if (held > 1500) 55 else 110
    }
    private var holdKey = 0; private var holdFrom = 0L; private var holdNext = 0L

    // ---- Touch ---------------------------------------------------------------------------------------
    /** A finger has come down at (x, y). True when a key, a scale or an open list took it, or nothing may be touched yet. */
    fun touch(x: Float, y: Float): Boolean {
        // Just back from a page, perhaps brought back by a warning: a finger already on its way lands on nothing.
        if (!Session.pageArmed()) return true
        for (i in hits - 1 downTo 0) {
            if (x >= hitBox[4 * i] && x < hitBox[4 * i + 2] && y >= hitBox[4 * i + 1] && y < hitBox[4 * i + 3]) {
                downX = x; downY = y
                act(hitAct[i])
                return true
            }
        }
        return false
    }
    private var downX = 0f; private var downY = 0f

    /**
     * A finger is held on the heading strip, a tape, a sheet's ribbon or a sheet's − or +. On the strip and the
     * tapes it moves the bug under the finger, as on the panel; a ribbon's scale follows the finger the other way;
     * small moves are fine, big ones go faster. A press that never moves and lifts within 0.6 s is a tap, taken
     * when the finger lifts: it opens the target's sheet.
     */
    val dragging get() = dragKind != 0

    fun drag(x: Float, y: Float) {
        if (dragKind == 0 || dragKind == A_HOLD) return
        val dx = (x - downX) / d; val dy = (y - downY) / d
        if (!dragMoved && dx * dx + dy * dy < TAP_SLOP_DP * TAP_SLOP_DP) return
        dragMoved = true
        if (dragKind == A_MAP) { map.shown = (mapFrom + (downX - x) / (mapSide() + 8 * d)).coerceIn(0f, 1f); return }
        if (sheet != 0) sheetAt = Session.link.now()
        val axis = dragAxis()
        dragValue = when (dragKind) {
            A_STRIP -> snapHeading(dragFrom + accelerated(dx, stripPer / d))
            A_TAPE -> dragFrom + accelerated(-dy, .25f)
            A_SPEED_TAPE -> dragFrom + accelerated(-dy, 2.6f)
            else -> when (axis) {
                AXIS_HEADING -> snapHeading(dragFrom - accelerated(dx, 3f))
                AXIS_SPEED -> dragFrom + accelerated(dy, SPEED_RIBBON)
                else -> dragFrom + accelerated(dy, ALT_RIBBON)
            }
        }
        dragValue = when (axis) {
            AXIS_HEADING -> Geo.wrap360(dragValue)
            AXIS_SPEED -> snapFive(dragValue).coerceIn(SPEED_LOW.toFloat(), SPEED_HIGH.toFloat())
            else -> ((dragValue / 100f).roundToInt() * 100f).coerceIn(ALT_LOW.toFloat(), ALT_HIGH.toFloat())
        }
        sendDrag(axis, false)
    }

    fun release() {
        if (dragKind == 0) return
        if (dragKind == A_HOLD) { dragKind = 0; return }
        if (dragKind == A_MAP) {
            // A tap puts it out or away; a drag leaves it whichever way it was taken past halfway.
            map.wanted = if (!dragMoved) !map.wanted else map.shown > .5f
            Session.buzz()
            dragKind = 0
            return
        }
        val now = Session.link.now()
        if (!dragMoved) {
            // A tap on the strip or a tape opens its target's sheet (or closes it, when it is the one open).
            if (now - dragAt <= TAP_MS) when (dragKind) {
                A_STRIP -> openSheet(A_HEADING, now)
                A_TAPE -> openSheet(A_ALT, now)
                A_SPEED_TAPE -> openSheet(A_SPEED, now)
            }
        } else sendDrag(dragAxis(), true)
        dragKind = 0
        dragMoved = false
    }

    private fun openSheet(which: Int, now: Long) {
        sheet = if (sheet == which) 0 else which
        sheetAt = now; sheetOpened = now
        Session.buzz()
    }

    /** Tell the panel where the bug is, no more than every 80 ms while the finger moves, and always at its end. */
    private fun sendDrag(axis: Int, last: Boolean) {
        if (axis < 0) return
        val now = Session.link.now()
        val v = dragValue.roundToInt()
        if (!last && (v == dragSent || now - dragSentAt < 80)) return
        if (last && v == dragSent) return
        dragSent = v; dragSentAt = now
        ask(axis, dragValue, now)
        // A buzz at each detent: five degrees, a hundred feet, five knots.
        val detent = if (axis == AXIS_ALTITUDE) v / 100 else v / 5
        if (detent != dragDetent) { dragDetent = detent; Session.buzz() }
    }

    private fun accelerated(px: Float, unit: Float): Float {
        val a = abs(px); var v = a / unit
        if (a > 58f) v += (a - 58f) / unit * 1.6f
        return if (px < 0) -v else v
    }
    /** Tens are sticky. */
    private fun snapHeading(v: Float): Float {
        val tens = (v / 10f).roundToInt() * 10f
        return if (abs(v - tens) <= 1.5f) tens else v.roundToInt().toFloat()
    }
    /** Fives are sticky: speeds are flown in fives. */
    private fun snapFive(v: Float): Float {
        val fives = (v / 5f).roundToInt() * 5f
        return if (abs(v - fives) <= 1f) fives else v.roundToInt().toFloat()
    }
    private var dragKind = 0; private var dragMoved = false; private var dragAt = 0L
    private var dragFrom = 0f; private var dragValue = 0f
    private var dragSent = Int.MIN_VALUE; private var dragSentAt = 0L; private var dragDetent = 0

    private fun act(action: Int) {
        val now = Session.link.now()
        val f = Session.flight
        // A sheet that has only just opened does not take the touch that opened it, or a slip after it.
        val onSheet = action >= A_RATE || action in A_STEP_DOWN..A_CLEAR || action == A_RIBBON || action == A_SHEET ||
            action in A_BARO_SET..A_BARO_CANCEL || action in A_LOG_NEWER..A_LOG_CLOSE
        if (onSheet && now - sheetOpened < 250) return
        if (action == A_SHEET) { sheetAt = now; return }
        pressed = action; pressedAt = now
        when (action) {
            A_CLOSE -> { sheet = 0; return }
            A_MENU -> { sheet = 0; Session.open(Page.Menu) }
            A_DIRECT -> { sheet = 0; Session.open(Page.DirectTo) }
            A_GLIDE -> { sheet = 0; Session.open(Page.Emergency) }
            A_GPS -> { sheet = 0; Gutters.gpsAsked = true; Session.open(Page.Settings) }
            A_AIRSPACE -> {
                sheet = 0
                Gutters.airspaceAskedName = Session.nav.airspaceName
                Gutters.airspaceAskedTop = Session.nav.airspaceTop
                Gutters.airspaceAskedFloor = Session.nav.airspaceFloor
                Gutters.airspaceAskedAt = android.os.SystemClock.elapsedRealtime()
                Gutters.airspaceAsked = Session.nav.airspaceRecord.toInt()
                Session.open(Page.Map)
            }
            A_HEADING, A_ALT, A_SPEED, A_BARO -> { openSheet(action, now); return }
            A_MAP -> { dragKind = A_MAP; dragMoved = false; mapFrom = map.shown; return }
            MapInset.BODY -> return
            MapInset.ZOOM_IN -> { map.zoomIn(); Session.buzz(); return }
            MapInset.ZOOM_OUT -> { map.zoomOut(); Session.buzz(); return }
            A_STRIP, A_TAPE, A_SPEED_TAPE, A_RIBBON -> {
                // The finger moves the bug from where it stands: the strip's, a tape's, or the ribbon's.
                val axis = when (action) { A_STRIP -> AXIS_HEADING; A_TAPE -> AXIS_ALTITUDE; A_SPEED_TAPE -> AXIS_SPEED; else -> sheetAxis() }
                dragFrom = targetFrom(f, axis)
                dragValue = dragFrom
                dragKind = action; dragMoved = false; dragAt = now; dragSent = Int.MIN_VALUE
                dragDetent = if (axis == AXIS_ALTITUDE) dragFrom.roundToInt() / 100 else dragFrom.roundToInt() / 5
                if (sheet != 0) sheetAt = now
                return
            }
            A_STEP_DOWN, A_STEP_UP -> {
                // Taps faster than the panel answers each count; held, the key steps on by itself.
                step(f, action == A_STEP_UP, now)
                Session.buzz()
                dragKind = A_HOLD; dragMoved = false; holdKey = action; holdFrom = now; holdNext = now + 450
                return
            }
            A_CLEAR -> {
                val axis = sheetAxis()
                Session.send(Cmd.Clear, a = when (axis) { AXIS_HEADING -> 0; AXIS_ALTITUDE -> 1; else -> 2 })
                when (axis) { AXIS_HEADING -> askedHeadingAt = 0L; AXIS_ALTITUDE -> askedAltitudeAt = 0L; else -> askedSpeedAt = 0L }
                sheet = 0
                return
            }
            A_BARO_MINUS, A_BARO_PLUS, A_BARO_MINUS10, A_BARO_PLUS10 -> {
                // Each step moves the draft only, as the panel's card does (BaroStep): nothing is sent until Set.
                val delta = when (action) { A_BARO_MINUS -> -1; A_BARO_PLUS -> 1; A_BARO_MINUS10 -> -10; else -> 10 }
                baroPending = (baroDraft(f, now) + delta).coerceIn(2500, 3500)
                sheetAt = now
                return
            }
            A_BARO_STD -> { baroPending = 2992; sheetAt = now; return }
            A_BARO_USE -> {
                // The setting GPS gives, as the panel's card has it (gpsCardSetting): dialled in, not sent.
                val gps = if (Session.haveWords) Session.words.baroGps else 0
                if (gps in 2500..3500) baroPending = gps
                sheetAt = now
                return
            }
            A_BARO_SET -> {
                val to = baroDraft(f, now)
                if (baroPending != 0 && to != f.baro) { baroAsked = to; baroAskedAt = now; Session.send(Cmd.SetBaro, a = to) }
                baroPending = 0; sheet = 0; return
            }
            A_BARO_CANCEL -> { baroPending = 0; sheet = 0; return }
            A_ALERT_LOG -> { logPage = 0; openSheet(A_ALERT_LOG, now); return }
            A_LOG_NEWER -> { logPage--; return }
            A_LOG_OLDER -> { logPage++; return }
            A_LOG_CLOSE -> { sheet = 0; return }
            else -> when {
                action >= A_PICK -> {
                    Session.send(Cmd.Pick, a = action - A_PICK)
                    askedHeadingAt = 0L; askedAltitudeAt = 0L; askedSpeedAt = 0L
                    sheet = 0
                    return
                }
                action >= A_RATE -> { val i = action - A_RATE; Session.send(Cmd.SetRate, a = if (i == 0) 0 else RATES[i - 1]); sheetAt = now; return }
            }
        }
        Session.buzz()
    }

    private companion object {
        /** Older than this, nothing from the message is shown as a reading. */
        /** The world under a page: its tint, and how much of it covers the view (the alpha). */
        const val BACKDROP = 0xB804070C.toInt()
        const val BACKDROP_PLAIN = 0xE004070C.toInt()
        const val UNDER_MENU = 0x6604070C
        /** With no Flight message for this long every reading goes: the one limit, the pages' too. */
        const val LINK_LIMIT_MS = Session.FLIGHT_LIMIT_MS
        val INK = 0xFFF2F6FA.toInt()
        val WHITE = 0xFFFFFFFF.toInt()
        val DIM = 0xFF93A5B8.toInt()
        val FAINT = 0xFF5B6B7C.toInt()
        val MAGENTA = 0xFFFF5CD2.toInt()
        val GOLD = 0xFFFFC53D.toInt()
        val GREEN = 0xFF4ADE9B.toInt()
        val AMBER = 0xFFFFB224.toInt()
        /** Airspace: its own pale blue-violet, as on the panel (airInk) and the maps. */
        val AIR = 0xFF93A7FF.toInt()
        val RED = 0xFFE5484D.toInt()
        val ICE = 0xFF9BE3FF.toInt()
        val NIGHT = 0xFF04070C.toInt()
        /** Glass: the tint, and how much of it covers the view behind (the alpha). */
        val GLASS = 0x9E0A121D.toInt()
        /** Glass under a reading that must hold over the sun's glitter on water: darker, so a grey label still reads. */
        val GLASS_DEEP = 0xD60A121D.toInt()
        val SCRIM = 0x98050911.toInt()
        val SHADE = 0x8A04070C.toInt()
        val KEY = 0xC80A121D.toInt()
        val KEY_LIT = 0xB8123040.toInt()
        val KEY_DOWN = 0xD01C4A60.toInt()
        val READOUT = 0xEE04070C.toInt()
        /** The panel's sheets: dark glass over the view, its hairline, and the light along its top. */
        val SHEET = 0xB00A121D.toInt()
        val SHEET_OPEN = 0xE8060B12.toInt()
        /** A sheet nothing reads through, as the panel's altimeter card and alert log are. */
        val SHEET_SOLID = 0xFF060B12.toInt()
        val SHEET_EDGE = 0x1CFFFFFF
        val SHEET_TOP = 0x14FFFFFF
        /** A card on the shelf, and the ice wash of what is chosen. */
        val CARD = 0xB80E1824.toInt()
        val SELECTED = 0xF016303F.toInt()
        val LINE = 0x30FFFFFF
        /** The fainter rule between two parts of the nav bar: its nearest aerodromes, the leg and its progress. */
        val RULE = 0x18FFFFFF
        val SKY_HIGH = 0xFF091528.toInt()
        val SKY_LOW = 0xFF2B4E7E.toInt()
        val GROUND_HIGH = 0xFF3B3128.toInt()
        val GROUND_LOW = 0xFF15110D.toInt()
        val ROLL_TICKS = intArrayOf(-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60)

        /** The most gates drawn: the path's reach, 2.2 NM, at its gap of 0.2 NM. */
        const val GATES = 12
        /** How far ahead along it the path is drawn: the reach the panel sends, less a little. */
        const val REACH_M = 3950f
        /** The nearest a line of the path is drawn: what is closer is cut off. */
        const val NEAR_M = 2f

        const val A_CLOSE = 1
        const val A_MENU = 2
        const val A_DIRECT = 3
        const val MENU_W = FlightGeometry.MENU_W
        const val DIRECT_W = FlightGeometry.DIRECT_W
        /** How far the nav bar's words keep off its columns' lines, in dp (barColumns). */
        const val BAR_PAD = 12f
        /** How long the note of a tap on the view stays. */
        // The hairlines of a cell (edges()).
        const val L = 1; const val T = 2; const val R = 4; const val B = 8; const val ALL = 15
        const val A_HEADING = 5
        const val A_ALT = 6
        const val A_BARO = 7
        const val A_GLIDE = 8
        const val A_SPEED = 9
        const val A_STRIP = 20
        const val A_TAPE = 21
        const val A_RIBBON = 22
        const val A_SHEET = 23
        const val A_SPEED_TAPE = 24
        /** A sheet's − or + held down: it steps on by itself until the finger lifts. */
        const val A_HOLD = 29
        const val A_CLEAR = 18
        /** The GPS chip: Settings, at its GPS section. */
        const val A_GPS = 19
        /** The airspace strip: the map, with that airspace's card. */
        const val A_AIRSPACE = 32
        /** The alert list's rows and its key: the log. Then the log's own keys. */
        const val A_ALERT_LOG = 33
        const val A_LOG_NEWER = 34
        const val A_LOG_OLDER = 35
        const val A_LOG_CLOSE = 36
        /** The alert list's top, and its rows' height, in dp. */
        const val LIST_Y = 60f
        const val LIST_ROW = 22f
        /** The wind's figures under the wings: from this far each side of the middle, outward, and their arrows' width, in dp. */
        const val WIND_IN = 30f
        const val WIND_ARROW_W = 10f
        /** After what the airspace is, when the store's cycle is over: the panel's words. */
        const val EXPIRED = "DATA EXPIRED"
        /** What stays a key over an open sheet: the heads, the tapes and the strip. */
        val KEEP_OVER_SHEETS = intArrayOf(A_STRIP, A_TAPE, A_SPEED_TAPE, A_GLIDE, A_SPEED, A_HEADING, A_ALT)
        const val AXIS_HEADING = 0
        const val AXIS_ALTITUDE = 1
        const val AXIS_SPEED = 2
        /** A target's sheet closes after this long untouched; the altimeter's after the longer time. */
        const val SHEET_IDLE_MS = 5000L
        const val BARO_IDLE_MS = 12000L
        /** What was just asked for is shown until the panel's stream has had time to show it. */
        const val ASKED_MS = 1500L
        /** A tap: down and up within this, moving less than this (the panel's own rule for a tap). */
        const val TAP_MS = 600L
        const val TAP_SLOP_DP = 8f
        /** The column sheets' width, in dp, and their ribbons' scales: dp a knot, dp a foot. */
        const val COLUMN_SHEET_W = 214f
        const val SPEED_RIBBON = 3f
        const val ALT_RIBBON = .13f
        /** What a drag or a step may ask for. */
        const val SPEED_LOW = 30; const val SPEED_HIGH = 300
        const val ALT_LOW = -1000; const val ALT_HIGH = 30000
        /** The data line's figures, those the link carries, and the widest each may be. */
        val DATA_NAMES = arrayOf("ROLL", "PITCH", "SLIP")
        val DATA_WIDEST = arrayOf("88.8° R", "+88.8°", "8.8° R")
        /** The map's handle (MapInset.kt has its own keys' actions, 26 to 28). */
        const val A_MAP = 25
        const val A_STEP_DOWN = 10
        const val A_STEP_UP = 11
        const val A_BARO_MINUS = 12
        const val A_BARO_PLUS = 13
        const val A_BARO_STD = 14
        const val A_BARO_USE = 15
        const val A_BARO_MINUS10 = 16
        const val A_BARO_PLUS10 = 17
        const val A_BARO_SET = 30
        const val A_BARO_CANCEL = 31
        const val A_RATE = 60
        const val A_PICK = 100
        /** The director's rates, as the panel's sheet offers them (directorRates in its FlightScreen.h), after FLC. */
        val RATES = intArrayOf(300, 500, 700, 1000, 1500)
    }
}

/**
 * Flying what was set, as the panel's HeldCue (GuidanceCue.h) has it. Each target's reading turns green while
 * it is held and settles in with a soft light the moment it is won: its head's green rising after a second or
 * more of none, the frame the panel captures it. One set where the aircraft already is goes green at once and
 * earns nothing, nor does one won back after a moment's slip or a frame of missing data. All three held at once, the panel says (Flight's
 * `heldLinked`, and `heldMoments` going up for the moment they were won together). Nothing while anything is
 * wrong: a caution, a warning, an escape.
 */
internal class HeldReadings {
    private val was = IntArray(3)
    private val iceFor = FloatArray(3) { 10f }
    private val settledAt = LongArray(3)
    private val green = FloatArray(3)
    private var seen = -1
    private var momentAt = 0L
    private var together = false
    /** 0..1, the rewards stepping back while something is wrong. */
    var quiet = 0f; private set
    /** 0..1, all three held, nothing wrong: the panel's. */
    var linked = 0f; private set

    /** `heads`: how green each head is, 0..255, 0 for one not turning green. `moments`: Flight's `heldMoments`. */
    fun step(heads: IntArray, wrong: Boolean, fresh: Boolean, moments: Int, linkedNow: Int, now: Long, dt: Float) {
        quiet = (quiet + if (wrong) dt / .2f else -dt / .6f).coerceIn(0f, 1f)
        var all = true
        for (i in 0..2) {
            val l = heads[i]
            if (was[i] <= 0 && iceFor[i] >= 1f && l in 1 until HELD && !wrong) settledAt[i] = now
            iceFor[i] = if (l <= 0) min(10f, iceFor[i] + dt) else 0f
            was[i] = l
            green[i] = l / 255f * (1f - quiet)
            all = all && l >= HELD
        }
        together = all
        linked = if (fresh) linkedNow / 255f else 0f
        // A moment the panel counted while this phone was not listening is not bloomed when it comes back.
        if (fresh && seen >= 0 && moments != seen) momentAt = now
        seen = if (fresh) moments else -1
    }

    fun lit(axis: Int) = green[axis]
    /** 0..1: a reading settling in, gone in about a second. */
    fun settling(axis: Int, now: Long): Float {
        val t = now - settledAt[axis]
        return if (settledAt[axis] == 0L || t >= 1500) 0f else exp(-t / 380f) * (1f - quiet)
    }
    /** 0..1: the moment all three were won, one bloom across the three readings and their heads; gone at once if one is lost. */
    fun bloom(now: Long): Float {
        val t = now - momentAt
        if (momentAt == 0L || t >= 2600 || (!together && t > 600)) return 0f
        return (if (t < 150) t / 150f else exp(-(t - 150) / 700f)) * (1f - quiet)
    }

    companion object {
        const val SPEED = 0; const val HEADING = 1; const val ALTITUDE = 2
        /** A head this green is held: the panel's 0.8. */
        const val HELD = 204
    }
}

/**
 * The time to a selected target being closed on, as the panel's TimeToGo (GuidanceCue.h) keeps it, from the same
 * readings: the altitude at the vertical speed, the heading at the rate of turn. Only while it is a time worth
 * reading: the rate real and toward the target, the target flown to at a held rate rather than eased onto (the
 * caller says), nothing wrong. Under 2.5 s or past half an hour it goes. It never jitters: the estimate runs down
 * with the clock and is drawn toward each reading over a second and a half, and what is written changes only
 * when the estimate leaves it by three quarters of a step, whole seconds under a minute, five above.
 */
internal class TimeToGo {
    /** The estimate in seconds, NaN while there is none. */
    var seconds = Float.NaN; private set
    /** What is written, in seconds. */
    var shown = 0; private set
    var on = false; private set
    /** 0..1, fading in and out. */
    var presence = 0f; private set

    fun reset() { seconds = Float.NaN; shown = 0; on = false; presence = 0f }

    /**
     * `toGo` what is left and `rate` how fast it changes a second, the same sign when closing. A rate under `start`
     * does not bring the time, one under `keep` takes it away. `flown`: flown to at a held rate, nothing wrong.
     */
    fun step(flown: Boolean, toGo: Float, rate: Float, start: Float, keep: Float, dt: Float) {
        val closing = flown && toGo.isFinite() && rate.isFinite() && toGo * rate > 0f && abs(rate) >= (if (on) keep else start)
        if (!closing) {
            on = false; seconds = Float.NaN
        } else {
            val raw = toGo / rate
            seconds = if (seconds.isFinite()) (seconds - dt).let { it + (raw - it) * min(1f, dt / 1.5f) } else raw
            val was = on
            on = if (on) seconds >= LAST && seconds <= LAST_MOST else seconds >= FIRST && seconds <= FIRST_MOST
            if (on) {
                val step = if (seconds < 59.5f) 1 else 5
                if (!was || abs(seconds - shown) > step * .75f) shown = (seconds / step).roundToInt() * step
            }
        }
        presence = (presence + (if (on) dt else -dt) / .3f).coerceIn(0f, 1f)
    }

    companion object {
        const val FIRST = 4f; const val LAST = 2.5f; const val FIRST_MOST = 1800f; const val LAST_MOST = 1980f

        /** The bank the panel's director turns at, standard rate kept inside 12..25 degrees (FlightDirector::bankLimit). */
        fun bankLimit(tasKt: Float): Float {
            if (!tasKt.isFinite() || tasKt < 40f) return 20f
            return Math.toDegrees(atan(tasKt * .514444f * .0523599f / 9.80665f).toDouble()).toFloat().coerceIn(12f, 25f)
        }

        /** m:ss, as the panel's clockText writes it. */
        fun clock(seconds: Int, out: CharArray): Int {
            var n = 0
            val m = seconds / 60
            if (m >= 10) out[n++] = '0' + m / 10
            out[n++] = '0' + m % 10
            out[n++] = ':'
            out[n++] = '0' + seconds % 60 / 10
            out[n++] = '0' + seconds % 10
            return n
        }
    }
}

/**
 * The alert log, as the panel keeps its own (AlertLog in its FlightScreen.h): each alert that was on the banner and
 * each row of the alert list, with when it came, when it went and for how long, the newest first, the last 64. The
 * app's holds what the app saw since it started: what came and went while it was not connected is not in it, and
 * one up when it connected is timed from when the panel says it came, where the panel says (the banner's
 * `alertAge`, the list's `chipSince`). Times are the panel's clock, and its UTC clock while it has one, so the two
 * logs agree. Kept in memory only.
 */
internal class AlertLog {
    class Event {
        var text = ""
        var tone = Tone.Ice           // Red, Amber or Ice: the banner's level, a fault, a mode chosen.
        var banner = false            // Off the banner, or the list's.
        var open = false              // Still up.
        var told = false              // Its onset is the panel's, not when the app first saw it.
        var onAt = 0L; var offAt = 0L // The panel's clock, ms.
        var onClock = -1; var offClock = -1  // UTC seconds into the day; -1 without a clock.
    }
    private val events = Array(CAPACITY) { Event() }
    var count = 0; private set
    private var head = 0  // The newest is at head - 1.
    fun newest(i: Int): Event = events[(head - 1 - i + 2 * CAPACITY) % CAPACITY]
    fun openOne(text: String, banner: Boolean): Event? {
        for (i in 0 until count) { val e = newest(i); if (e.open && e.banner == banner && e.text == text) return e }
        return null
    }

    // What is up this frame: begin(), an up() for each, then end().
    private val upText = arrayOfNulls<String>(16); private val upTone = IntArray(16)
    private val upBanner = BooleanArray(16); private val upSince = LongArray(16)
    private var ups = 0
    fun begin() { ups = 0 }
    /** `since`: when the panel says it came, on its clock; 0 when it does not say. */
    fun up(text: String, tone: Int, banner: Boolean, since: Long) {
        if (ups == upText.size) return
        upText[ups] = text; upTone[ups] = tone; upBanner[ups] = banner; upSince[ups] = since; ups++
    }
    /** Closes what has gone and opens what has come. `now`: the panel's clock; `clock`: its UTC seconds into the day, -1 without one. */
    fun end(now: Long, clock: Int) {
        for (i in 0 until count) {
            val e = newest(i)
            if (!e.open) continue
            var still = -1
            for (k in 0 until ups) if (upBanner[k] == e.banner && upText[k] == e.text) { still = k; break }
            if (still < 0) { e.open = false; e.offAt = now; e.offClock = clock; continue }
            // The panel's onset, once it comes: a row's comes with the Words message, which may be a frame behind.
            if (!e.told && upSince[still] in 1..now) {
                e.onAt = upSince[still]; e.told = true
                if (clock >= 0) e.onClock = ((clock - ((now - e.onAt) / 1000).toInt()) % DAY + DAY) % DAY
            }
        }
        for (k in 0 until ups) {
            val text = upText[k] ?: continue
            if (openOne(text, upBanner[k]) != null) continue
            val e = events[head]
            e.told = upSince[k] in 1..now
            val since = if (e.told) upSince[k] else now
            e.text = text; e.tone = upTone[k]; e.banner = upBanner[k]; e.open = true
            e.onAt = since; e.offAt = 0L; e.offClock = -1
            e.onClock = if (clock < 0) -1 else ((clock - ((now - since) / 1000).toInt()) % DAY + DAY) % DAY
            head = (head + 1) % CAPACITY
            if (count < CAPACITY) count++
        }
    }
    /** The panel no longer heard: what was up is closed where it was last seen. */
    fun closeAll(now: Long, clock: Int) {
        for (i in 0 until count) { val e = newest(i); if (e.open) { e.open = false; e.offAt = now; e.offClock = clock } }
    }

    companion object {
        const val CAPACITY = 64
        private const val DAY = 86400
        /** A length of time as a clock reads it, into `out` from `at`: 0:42, 12:05, 1:02:33. Returns where it ends. */
        fun duration(ms: Long, out: CharArray, at: Int): Int {
            val t = (max(0L, ms) / 1000).toInt()
            var n = at
            if (t >= 3600) { n = digits(t / 3600, 1, out, n); out[n++] = ':'; n = digits(t / 60 % 60, 2, out, n) } else n = digits(t / 60, 1, out, n)
            out[n++] = ':'
            return digits(t % 60, 2, out, n)
        }
        /** When an event came or went, into `out` from `at`: on the UTC clock while there was one, else after the panel's power-on, with a plus. */
        fun time(clock: Int, panelMs: Long, out: CharArray, at: Int): Int {
            var n = at
            val t = if (clock >= 0) clock else (max(0L, panelMs) / 1000).toInt()
            if (clock < 0) out[n++] = '+'
            n = digits(t / 3600, if (clock >= 0) 2 else 1, out, n); out[n++] = ':'
            n = digits(t / 60 % 60, 2, out, n); out[n++] = ':'
            return digits(t % 60, 2, out, n)
        }
        private fun digits(v: Int, pad: Int, out: CharArray, at: Int): Int {
            var count = 1; var t = v
            while (t >= 10) { t /= 10; count++ }
            count = max(count, pad)
            var r = v
            for (i in count - 1 downTo 0) { out[at + i] = '0' + r % 10; r /= 10 }
            return at + count
        }
        fun durationText(ms: Long) = CharArray(12).let { String(it, 0, duration(ms, it, 0)) }
        fun timeText(clock: Int, panelMs: Long) = CharArray(12).let { String(it, 0, time(clock, panelMs, it, 0)) }
    }
}
