package org.truehorizon.app

import android.content.Context
import android.os.PowerManager
import org.truehorizon.app.device.DeviceWatch
import android.view.MotionEvent
import org.truehorizon.app.gpu.Pace
import org.truehorizon.app.gpu.Stage
import org.truehorizon.app.link.Airspace
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.PanelLink
import org.truehorizon.app.link.Path
import org.truehorizon.app.link.Setting
import org.truehorizon.app.link.State
import org.truehorizon.app.link.Valid
import org.truehorizon.app.world.AirWalls
import org.truehorizon.app.world.Airfield
import org.truehorizon.app.world.Geo
import org.truehorizon.app.world.Sky
import org.truehorizon.app.world.Terrain
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.tan

/**
 * Where the eye looks: its three directions in the world the outside view is drawn in (east, up,
 * south of the aircraft), and the lens. The outside view and every mark laid over it go through
 * the same numbers, so a mark sits exactly on what it points at.
 */
class Eye {
    val right = FloatArray(3); val up = FloatArray(3); val forward = FloatArray(3)
    /** Pixels from the centre to a point one unit off the axis, one unit away. */
    var focal = 1f
    /** Where the nose points on the screen. */
    var cx = 0f; var cy = 0f
    /** Pixels to one degree, at the centre. */
    val perDegree get() = focal * 0.0174551f
    /**
     * Where the eye is now: the view's place moved on between the panel's fixes (FlightDisplay.place), so the
     * outside view and everything laid over it move at the display's own rate. Above the geoid, in metres;
     * and the altimeter's reading moved on by the vertical speed, for the path, which is set by it.
     */
    var latitude = 0.0; var longitude = 0.0; var altitudeM = 0.0
    var altFt = 0f

    /** How far ahead of the eye a point is (east, up, south of it), along the line of sight. */
    fun depth(x: Float, y: Float, z: Float) = x * forward[0] + y * forward[1] + z * forward[2]

    /** A point (east, up, south of the eye) on the screen. False when it is behind the eye. */
    fun project(x: Float, y: Float, z: Float, out: FloatArray, at: Int = 0): Boolean {
        val depth = x * forward[0] + y * forward[1] + z * forward[2]
        if (depth < .5f) return false
        out[at] = cx + focal * (x * right[0] + y * right[1] + z * right[2]) / depth
        out[at + 1] = cy - focal * (x * up[0] + y * up[1] + z * up[2]) / depth
        return true
    }

    /** A direction: `bearing` degrees true, `elevation` degrees above level. */
    fun direction(bearing: Float, elevation: Float, out: FloatArray, at: Int = 0): Boolean {
        val b = Math.toRadians(bearing.toDouble()); val e = Math.toRadians(elevation.toDouble())
        val c = cos(e)
        return project((sin(b) * c).toFloat(), sin(e).toFloat(), (-cos(b) * c).toFloat(), out, at)
    }
}

/**
 * True when `bank` and `pitch` (degrees) can be an attitude: both are numbers, the bank within a
 * half turn either way and the pitch within straight up and straight down. Anything else is a
 * broken message, and the display shows no attitude for it.
 */
fun attitudeSane(bank: Float, pitch: Float): Boolean =
    bank.isFinite() && pitch.isFinite() && abs(bank) <= 180f && abs(pitch) <= 90f

/**
 * The flight display: the outside view, and the instruments over it (Instruments.kt). It shows
 * what the panel says and nothing else. A reading is drawn only while it is fresh; between two
 * messages the attitude is carried forward by its rates for at most a tenth of a second, and the eye's
 * place along the course from the panel's last fix (place()).
 */
class FlightDisplay(private val stage: Stage, context: Context) {
    private val terrain = Terrain(stage)
    private val sky = Sky(stage)
    private val airfield = Airfield(stage, terrain)
    private val airWalls = AirWalls(stage, terrain)
    private val flight = Flight()
    private val path = Path()
    private val buffer = ByteBuffer.allocate(4096).order(ByteOrder.LITTLE_ENDIAN)
    private var seen = 0
    private var seenPath = 0
    private var terrainSeen = -1
    private val sun = FloatArray(3)
    private val moon = FloatArray(3)
    private val model = FloatArray(16)
    private val projection = DoubleArray(16)
    private val eye = Eye()
    private val instruments = Instruments(stage, context.resources.displayMetrics.density)
    private var sawAttitude = false
    private var qualitySeen = -1
    // Keeping up with the screen (gpu/Pace.kt): the last second judged, and the second judging starts from.
    private val keepingUp = Pace()
    private var paceSecond = 0
    private var paceFrom = 0
    private var paceStarts = -1

    init {
        stage.onFrame = { frame() }
        stage.closers += { destroy() }
    }

    private fun frame() {
        val link = Session.link
        if (link.flight.serial != seen) {
            seen = link.flight.serial
            link.flight.copy(buffer)
            flightAt = link.flight.at
            flight.read(buffer, 0)
        }
        if (link.path.serial != seenPath) {
            seenPath = link.path.serial
            link.path.copy(buffer)
            path.read(buffer, 0)
        }
        // The first pictures are the starting screen alone: the ground is not read in or asked for until they
        // are on the screen, so that heavy work never stands between the tap and the first picture.
        val settled = stage.frames >= 3
        if (settled && Session.terrainSerial != terrainSeen) {
            terrainSeen = Session.terrainSerial
            terrain.reload()
            airfield.reload()
        }
        // A phone that is getting hot is given less to draw, a step at a time, before it slows itself down.
        val heat = DeviceWatch.thermal
        val hot = if (heat >= PowerManager.THERMAL_STATUS_SEVERE) 2 else if (heat >= PowerManager.THERMAL_STATUS_MODERATE) 1 else 0
        // And so is a phone whose GPU cannot keep up with its screen.
        pace()
        val quality = (Session.quality - max(hot, keepingUp.behind)).coerceAtLeast(0)
        Session.pictureHeld = if (quality >= Session.quality) 0 else if (hot >= keepingUp.behind) 1 else 2
        if (quality != qualitySeen) {
            qualitySeen = quality
            // Three steps: the full picture, a lighter one, and the lightest for a hot phone.
            stage.sceneScale = when (qualitySeen) { 2 -> 1f; 1 -> .8f; else -> .62f }
            terrain.detail = when (qualitySeen) { 2 -> 1.5; 1 -> 1.15; else -> .85 }
            stage.blurGlass = qualitySeen > 0
        }
        stage.dim = if (Session.nightDisplay) .55f else 1f

        val f = flight
        // The display's own part of the screen: all of it, or what a tablet's map leaves at its left.
        // And on a phone, what the moving map leaves while it is out (MapInset.kt).
        val full = stage.width.toFloat()
        val own = FlightGeometry.ownWidth(full, Session.mapBeside)
        val w = own - instruments.insetWidth(own); val h = stage.height.toFloat()
        val now = link.now()
        val have = seen != 0 && Session.source != Source.None && link.state != LinkState.Off
        // How old the message is here, and so how old each reading in it is.
        val since = if (have) (now - link.flight.at).coerceIn(0, 60000).toInt() else 60000
        val attitudeAge = since + f.ageAttitude
        // And only an attitude that can be one: a bank or pitch that is no number, or out of its range, is not drawn.
        val sane = attitudeSane(f.bank, f.pitch)
        val attitude = have && f.valid and Valid.Attitude != 0 && attitudeAge <= ATTITUDE_LIMIT_MS && sane
        // The outside view needs the panel's word that its position is good and the app's own terrain for that
        // place. Without either the display is a plain horizon: never ground the app does not have.
        val view = attitude && f.valid and Valid.View != 0 && terrain.covers(f.viewLatitude * 1e-7, f.viewLongitude * 1e-7)
        if (attitude && !sawAttitude) { sawAttitude = true; android.util.Log.i("TrueHorizon", "start: first attitude shown, view=$view, tiles=${terrain.shownCount}") }

        // The attitude now: carried forward by its rates, never further than a tenth of a second.
        val ahead = min(attitudeAge, PREDICT_LIMIT_MS) / 1000f
        // The eye is still pointed somewhere when there is no attitude to show: level, and never by a
        // number that is none, which the camera cannot be given.
        val bankNow = if (sane) f.bank + (if (f.bankRate.isFinite()) f.bankRate * ahead else 0f) else 0f
        val pitchNow = if (sane) f.pitch + (if (f.pitchRate.isFinite()) f.pitchRate * ahead else 0f) else 0f
        val turning = if (f.valid and Valid.Turn != 0 && f.turnRate.isFinite()) f.turnRate * ahead else 0f
        val trueHeading = ((if (f.valid and Valid.TrueHeading != 0) f.trueHeading else f.heading) + turning).let { if (it.isFinite()) it else 0f }

        place(f, now, have)
        val lat = eye.latitude; val lon = eye.longitude
        val alt = eye.altitudeM
        var night = 0f
        // The panel's place is good and the phone has no ground for it (or none drawn yet): the eye is still put
        // there, so the flight director's path stands in the sky over the plain horizon, as on a panel with no card.
        val placed = attitude && f.valid and Valid.View != 0 && lat.isFinite() && lon.isFinite() && alt.isFinite()
        if (placed && !(view && settled)) terrain.eyeOnly(lat, lon, alt)
        if (view && settled) {
            val year = if (f.year > 2000) f.year else 2026; val month = if (f.month in 1..12) f.month else 6; val day0 = if (f.day in 1..31) f.day else 21
            val utc = f.hour * 3600.0 + f.minute * 60.0 + f.second
            val elevation = Geo.sun(year, month, day0, utc, lat, lon, sun)
            val moonUp = Geo.moon(year, month, day0, utc, lat, lon, moon)
            terrain.sun(sun[0], sun[1], sun[2])
            terrain.frame(lat, lon, alt)
            airfield.frame(lat, lon)
            // Airspace stands in the view while it does in the panel's (its setting, sent in Status): what the panel tells
            // of at full strength, by the altimeter's heights, as there.
            if (Session.haveStatus && Session.status.settings and Setting.AirspaceView != 0) {
                val nav = Session.nav
                val told = Session.haveNav && nav.airspace and Airspace.Told != 0
                val gate = told && nav.airspace and Airspace.Gate != 0
                airWalls.frame(lat, lon, alt, if (f.valid and Valid.Altitude != 0 && f.altFt.isFinite()) f.altFt else Float.NaN, told,
                    nav.airspaceRecord.toInt(), nav.airspaceName, nav.airspaceTop, nav.airspaceFloor, gate, nav.airspaceGateLatitude * 1e-7, nav.airspaceGateLongitude * 1e-7, nav.airspaceGateFt)
            } else airWalls.hide()
            night = ((2.0 - elevation) / 10.0).coerceIn(0.0, 1.0).toFloat()
            val day = 1f - night
            // The sun's light, in the colour the air leaves it: white high up, gold low down (materials/sky.glsl, sunThrough).
            val through = 1f / (max(sun[1], 0f) + .075f)
            val red = Math.exp(-.0587 * through)
            val lr = day; val lg = (day * Math.exp(-.1234 * through) / red).toFloat(); val lb = (day * Math.exp(-.2880 * through) / red).toFloat()
            val visibility = 150000f
            val eyeM = alt.toFloat()
            sky.material.setParameter("sun", sun[0], sun[1], sun[2])
            sky.material.setParameter("look", night, 0f, 0f, 0f)
            sky.material.setParameter("moon", moon[0], moon[1], moon[2], if (moonUp > -1.0) 1f else 0f)
            terrain.material.setParameter("sun", sun[0], sun[1], sun[2])
            terrain.material.setParameter("light", lr, lg, lb, night)
            // The ground at or above the aircraft is marked as the panel marks it: amber, and red when the panel warns.
            val marked = f.valid and Valid.GpsAltitude != 0 && f.gpsAltFt.isFinite()
            terrain.material.setParameter("warn", if (marked) f.gpsAltFt * .3048f else 0f, if (marked) 1f else 0f, 1f,
                if (f.state and State.TerrainWarning != 0) 1f else 0f)
            val snowLine = if (lat < 20) 5000f else max(600f, 5000f - 85f * (Math.abs(lat).toFloat() - 20f))
            terrain.material.setParameter("look", visibility, snowLine, .13f, if (terrain.present) 0f else 1f)
            // The 500-foot lines, and the ground's fine grain, which the lowest picture quality goes without.
            terrain.material.setParameter("air", eyeM, .30f, if (qualitySeen <= 0) 0f else 1f, 0f)
            airfield.surfaces.setParameter("air", eyeM, 0f, 0f, 0f)
            airfield.lights.setParameter("air", eyeM, 0f, 0f, 0f)
            airfield.surfaces.setParameter("sun", sun[0], sun[1], sun[2])
            airfield.surfaces.setParameter("light", lr, lg, lb, night)
            airfield.surfaces.setParameter("look", visibility, 1f, 0f, 0f)
            airfield.lights.setParameter("sun", sun[0], sun[1], sun[2])
            airfield.lights.setParameter("light", lr, lg, lb, night)
            airfield.lights.setParameter("look", visibility, .16f + .84f * night, 0f, 0f)
            airWalls.light.setParameter("air", eyeM, 0f, 0f, 0f)
            airWalls.light.setParameter("sun", sun[0], sun[1], sun[2])
            airWalls.light.setParameter("light", lr, lg, lb, night)
            airWalls.light.setParameter("look", visibility, 1f, 0f, 0f)
        } else airWalls.hide()

        // The eye: the nose's direction, then the wings rolled about it.
        val heading = Math.toRadians(trueHeading.toDouble())
        val pitch = Math.toRadians(pitchNow.toDouble()); val bank = Math.toRadians(bankNow.toDouble())
        val fx = sin(heading) * cos(pitch); val fy = sin(pitch); val fz = -cos(heading) * cos(pitch)
        val rx0 = cos(heading); val rz0 = sin(heading)
        val ux0 = -rz0 * fy; val uy0 = rz0 * fx - rx0 * fz; val uz0 = rx0 * fy
        val rx = rx0 * cos(bank) - ux0 * sin(bank); val ry = -uy0 * sin(bank); val rz = rz0 * cos(bank) - uz0 * sin(bank)
        val ux = ux0 * cos(bank) + rx0 * sin(bank); val uy = uy0 * cos(bank); val uz = uz0 * cos(bank) + rz0 * sin(bank)
        model[0] = rx.toFloat(); model[1] = ry.toFloat(); model[2] = rz.toFloat(); model[3] = 0f
        model[4] = ux.toFloat(); model[5] = uy.toFloat(); model[6] = uz.toFloat(); model[7] = 0f
        model[8] = (-fx).toFloat(); model[9] = (-fy).toFloat(); model[10] = (-fz).toFloat(); model[11] = 0f
        model[12] = 0f; model[13] = 0f; model[14] = 0f; model[15] = 1f
        stage.camera.setModelMatrix(model)
        eye.right[0] = model[0]; eye.right[1] = model[1]; eye.right[2] = model[2]
        eye.up[0] = model[4]; eye.up[1] = model[5]; eye.up[2] = model[6]
        eye.forward[0] = fx.toFloat(); eye.forward[1] = fy.toFloat(); eye.forward[2] = fz.toFloat()
        // The lens: the nose sits where the panel's does, a third of the way down, in the middle of the tapes.
        eye.focal = (h / 2) / tan(Math.toRadians(FIELD_OF_VIEW / 2)).toFloat()
        eye.cx = w / 2; eye.cy = h * NOSE_AT
        val near = 4.0; val far = 900000.0
        java.util.Arrays.fill(projection, 0.0)
        projection[0] = eye.focal / (full / 2.0)
        projection[5] = eye.focal / (h / 2.0)
        projection[8] = -(eye.cx - full / 2.0) / (full / 2.0)
        projection[9] = -(h / 2.0 - eye.cy) / (h / 2.0)
        projection[10] = -(far + near) / (far - near)
        projection[11] = -1.0
        projection[14] = -2 * far * near / (far - near)
        stage.camera.setCustomProjection(projection, near, far)

        instruments.draw(w, own, f, path, eye, terrain, have, since, attitude, view, placed, bankNow, pitchNow, trueHeading, night)
    }

    /**
     * Where the eye is now. The panel's view position is its GPS fix, five a second, and between fixes it stands
     * still while the aircraft flies on 10 m or more: the near ground and the path ahead would move in steps.
     * So the fix is moved on along the course for the time since it was taken (the message says how old it was),
     * as the attitude is carried forward by its rates. When the next fix comes, what the last one's carrying-on
     * was off by is taken out over a quarter of a second rather than at once. The altimeter's reading is moved
     * on the same way, by the vertical speed, from the panel frame it was read in.
     */
    private fun place(f: Flight, now: Long, have: Boolean) {
        val lat = f.viewLatitude; val lon = f.viewLongitude
        val frameDt = if (placedAt == 0L) 0f else ((now - placedAt).coerceIn(0, 200)) / 1000f
        placedAt = now
        val fix = f.valid and Valid.Position != 0
        if (have && seen != placeSeen) {
            placeSeen = seen
            // A fix's age is the GPS message's; a place worked out each frame (the last position, dead reckoning), the frame's.
            val age = if (fix) f.ageGps.toLong() else frameAgeMs(f.panelMs, f.frameMs, 0)
            val takenAt = flightAt - min(age, 2000L)
            if (lat != fixLat || lon != fixLon || f.viewAltitudeM != fixAltM) {
                val was = fixLat != 0 || fixLon != 0
                // Where the eye was being drawn, from the old fix; and where the new one puts it, both from the old fix.
                carry(now, eyeAt)
                val oldE = eyeAt[0] + offE; val oldN = eyeAt[1] + offN; val oldU = eyeAt[2] + offU
                val perDegree = Geo.RADIUS * PI / 180
                val movedN = (lat - fixLat) * 1e-7 * perDegree
                val movedE = (lon - fixLon) * 1e-7 * perDegree * cos(Math.toRadians(lat * 1e-7))
                val movedU = (f.viewAltitudeM - fixAltM).toDouble()
                fixLat = lat; fixLon = lon; fixAltM = f.viewAltitudeM; fixAt = takenAt
                carry(now, eyeAt)
                val de = oldE - (movedE + eyeAt[0]); val dn = oldN - (movedN + eyeAt[1]); val du = oldU - (movedU + eyeAt[2])
                // What the carrying-on was off by is taken out smoothly; a jump (a new place, a fix after none) at once.
                if (was && de * de + dn * dn < 40.0 * 40.0 && du.isFinite() && abs(du) < 20.0) { offE = de; offN = dn; offU = du }
                else { offE = 0.0; offN = 0.0; offU = 0.0 }
            }
            altFtAt = flightAt - min(frameAgeMs(f.panelMs, f.frameMs, 0), 1000L)
        }
        val keep = exp(-frameDt / .25f).toDouble()
        offE *= keep; offN *= keep; offU *= keep
        carry(now, eyeAt)
        val e = eyeAt[0] + offE; val n = eyeAt[1] + offN
        val perDegree = Geo.RADIUS * PI / 180
        val latitude = lat * 1e-7 + n / perDegree
        eye.latitude = latitude
        eye.longitude = lon * 1e-7 + e / (perDegree * cos(Math.toRadians(latitude)))
        eye.altitudeM = if (f.viewAltitudeM.isFinite()) f.viewAltitudeM + eyeAt[2] + offU else f.viewAltitudeM.toDouble()
        val climb = if (f.valid and Valid.Vs != 0 && f.vsFpm.isFinite()) f.vsFpm / 60f else 0f
        eye.altFt = f.altFt + climb * ((now - altFtAt).coerceIn(0, 300) / 1000f)
    }

    /** How far the last fix has been carried on by now along the course and up by the vertical speed: east, north, up, metres. */
    private fun carry(now: Long, out: DoubleArray) {
        val f = flight
        val t = ((now - fixAt).coerceIn(0, MOVE_LIMIT_MS)) / 1000.0
        val moving = f.valid and Valid.Course != 0 && f.courseKt.isFinite() && f.courseTrue.isFinite()
        val m = if (moving) f.courseKt * .514444 * t else 0.0
        val c = Math.toRadians(if (moving) f.courseTrue.toDouble() else 0.0)
        out[0] = m * sin(c); out[1] = m * cos(c)
        out[2] = if (f.valid and Valid.Vs != 0 && f.vsFpm.isFinite()) f.vsFpm * .3048 / 60 * t else 0.0
    }
    private var placeSeen = 0; private var placedAt = 0L; private var flightAt = 0L
    private var fixLat = 0; private var fixLon = 0; private var fixAltM = Float.NaN; private var fixAt = 0L; private var altFtAt = 0L
    private var offE = 0.0; private var offN = 0.0; private var offU = 0.0
    private val eyeAt = DoubleArray(3)

    /** Once a second: is the GPU keeping up with the screen (gpu/Pace.kt)? The first seconds after a start, while the ground is read in, do not count. */
    private fun pace() {
        if (stage.seconds == paceSecond) return
        paceSecond = stage.seconds
        if (Session.starts != paceStarts) { paceStarts = Session.starts; paceFrom = paceSecond + 15 }
        // Twice a minute, beside the stage's own line: how much ground is held. It stops growing at the tiles' limit.
        if (paceSecond % 30 == 0) android.util.Log.i("TrueHorizon", "ground: ${terrain.held} tiles held")
        if (paceSecond < paceFrom || !stage.drawScene) { keepingUp.pause(); return }
        when (keepingUp.second(stage.askedPerSecond, stage.drawnPerSecond)) {
            1 -> android.util.Log.i("TrueHorizon", "picture: down a step to keep up (${stage.drawnPerSecond.toInt()} drawn a second of ${stage.askedPerSecond.toInt()} asked)")
            -1 -> android.util.Log.i("TrueHorizon", "picture: back up a step")
        }
    }

    /**
     * A finger on the flight display. A key, a scale or an open list takes it as it lands; a finger holding a
     * bug or a key that steps on by itself is followed until it lifts. The outside view itself takes no touch:
     * the flight director has no switch.
     */
    fun touch(event: MotionEvent): Boolean {
        if (Session.page != Page.Flight) { instruments.release(); return true }
        // A finger holding a bug (the heading strip, a tape, a sheet's ribbon) drags it until it lifts.
        if (instruments.dragging) {
            when (event.actionMasked) {
                MotionEvent.ACTION_MOVE -> instruments.drag(event.x, event.y)
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> instruments.release()
            }
            return true
        }
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> instruments.touch(event.x, event.y)
            MotionEvent.ACTION_POINTER_DOWN -> { val i = event.actionIndex; instruments.touch(event.getX(i), event.getY(i)) }
        }
        return true
    }

    /**
     * The display is going away with its screen: the ground's worker stops, and everything drawn
     * in the outside view is let go of before the stage destroys the materials it is drawn with.
     */
    fun destroy() {
        if (gone) return  // Once: the screen asks, and so does the stage as it closes.
        gone = true
        terrain.destroy()
        airfield.destroy()
        airWalls.destroy()
        sky.destroy()
    }
    private var gone = false

    companion object {
        /** Attitude older than this is not shown. */
        const val ATTITUDE_LIMIT_MS = 250

        /**
         * How old the panel's last drawn frame is, ms: `panelMs - frameMs` of a Flight message and
         * the time since it arrived, with the panel's 32-bit clock going round (PanelLink.frameAgeMs
         * does the sum). For the frame of the newest message, now: Session.frameAgeMs and
         * Session.frameStale.
         */
        fun frameAgeMs(panelMs: Long, frameMs: Long, sinceArrivalMs: Long): Long = PanelLink.frameAgeMs(panelMs, frameMs, sinceArrivalMs)
        /** The furthest the attitude is carried forward by its rates. */
        const val PREDICT_LIMIT_MS = 100
        /** The furthest the eye is carried on from the panel's last fix: a little over two missed fixes. */
        const val MOVE_LIMIT_MS = 700L
        /** Top to bottom, in degrees. */
        const val FIELD_OF_VIEW = 44.0
        const val NOSE_AT = .37f
    }
}
