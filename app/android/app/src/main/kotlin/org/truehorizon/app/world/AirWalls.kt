package org.truehorizon.app.world

import com.google.android.filament.Box
import com.google.android.filament.EntityManager
import com.google.android.filament.IndexBuffer
import com.google.android.filament.MaterialInstance
import com.google.android.filament.RenderableManager
import com.google.android.filament.VertexBuffer
import org.truehorizon.app.gpu.Stage
import org.truehorizon.app.nat.Native
import org.truehorizon.app.ui.AirFlag
import org.truehorizon.app.ui.AirVolume
import org.truehorizon.app.ui.readAirspace
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * The airspace about the aircraft, standing in the outside view as walls of light: each side of its
 * outline from its floor to its ceiling. The rules are the panel's (terrain::addAirspace and
 * terrain::drawAirspace in firmware/panel/Terrain.h), so the two screens stand the same airspace:
 *
 *   what the panel tells of, within 20 NM and at full strength, and its other sectors a little under;
 *   the nearest other airspace that takes a clearance or is to be kept out of, within 10 NM and
 *   with a limit within 3,500 ft of the aircraft, at half; twelve airspaces at most.
 *
 * Heights are the altimeter's: a floor is flown by it, so a wall stands against the aircraft where
 * the altimeter reads, not where the GPS has it. A rail runs along a ceiling and along a floor in
 * the air, a line where a wall stands on the ground, and ribs between them about every mile and at
 * corners. The colour of airspace, amber for what is to be kept out of; all of it fainter with
 * distance. Nothing is filled, as on the panel: the rails of what is told of shed a little light
 * along its walls, and the ground in front of a wall hides it. Not all of it: the
 * walls are drawn with the runways' material (materials/solid.mat), which draws everything a quarter
 * nearer the eye along its line of sight, so ground less than that much in front of a wall does not.
 *
 * It is built around the terrain's anchor, off the drawing thread (the store's reader waits for the
 * panel's code, and a wall on the ground asks the ground's height at every post), and built again
 * when the aircraft has moved on, since a rail's width is set by how far it is from the eye.
 *
 * The store holds published boundaries only: no NOTAMs, no temporary restrictions, and no
 * knowledge of whether a part-time area is active.
 */
class AirWalls(private val stage: Stage, private val terrain: Terrain) {
    /** The material's own instance: the scene sets its sun, light and air as it does the airfield's lights. */
    val light: MaterialInstance = stage.instance("solid")

    private class Part(val entity: Int, val vertices: VertexBuffer, val indices: IndexBuffer)
    private var part: Part? = null
    private var partAnchor = -1
    private val matrix = FloatArray(16)
    private val zero = DoubleArray(3)

    /** What a build is of: where the eye was, what the altimeter read, and what the panel told of. */
    private class Ask(val anchor: Anchor, val anchorSerial: Int, val store: Int, val latitude: Double, val longitude: Double, val altitudeM: Double,
                      val baroFt: Float, val told: Boolean, val record: Int, val name: String, val top: String, val floor: String,
                      val gate: Boolean, val gateLatitude: Double, val gateLongitude: Double, val gateFt: Float) {
        /** From the altimeter's heights to the view's. */
        val lift: Double get() = if (baroFt.isFinite()) altitudeM - baroFt * METRE else 0.0
    }
    private class Built(val ask: Ask, val bytes: ByteBuffer, val index: ByteBuffer, val count: Int)
    @Volatile private var built: Built? = null
    @Volatile private var building = false
    private var last: Ask? = null
    private var askedAt = 0L

    /** How many walls' pieces stand, for the checks. */
    var pieces = 0; private set

    /**
     * Once a frame, after the terrain's. `baroFt` is the altimeter's altitude (not a number: the GPS's
     * stands in). `told` with `record` and `name`: the airspace the panel tells of, by its number in
     * the store and the name and limits the panel sent with it. `gate`: where the path goes into it.
     */
    fun frame(latitude: Double, longitude: Double, altitudeM: Double, baroFt: Float, told: Boolean, record: Int, name: String,
              top: String, floor: String, gate: Boolean, gateLatitude: Double, gateLongitude: Double, gateFt: Float) {
        val store = Native.airspaceSerial()
        if (store == 0) { hide(); return }
        val now = android.os.SystemClock.elapsedRealtime()
        val was = last
        val lift = if (baroFt.isFinite()) altitudeM - baroFt * METRE else 0.0
        val moved = was == null || was.anchorSerial != terrain.anchorSerial || was.store != store || was.told != told ||
            (told && (was.record != record || was.name != name || was.top != top || was.floor != floor)) || was.gate != gate ||
            (gate && (abs(was.gateLatitude - gateLatitude) > 5e-4 || abs(was.gateLongitude - gateLongitude) > 5e-4 || abs(was.gateFt - gateFt) > 50f)) ||
            Geo.distance(was.latitude, was.longitude, latitude, longitude) > 150.0 || abs(was.altitudeM - altitudeM) > 20.0 || abs(was.lift - lift) > 8.0 ||
            was.baroFt.isFinite() != baroFt.isFinite() ||
            // The ground under the aircraft, by which a limit above ground is placed, is asked again now and then.
            now - askedAt > 5000
        if (moved && !building && now - askedAt >= 600) {
            askedAt = now
            val ask = Ask(terrain.anchorNow, terrain.anchorSerial, store, latitude, longitude, altitudeM, baroFt, told, record, name, top, floor, gate,
                gateLatitude, gateLongitude, gateFt)
            last = ask
            building = true
            val job = {
                try {
                    built = build(ask)
                } catch (_: Throwable) {
                    // A store changed while it was read, or no room: what stands stays, and it is asked again.
                } finally {
                    building = false
                }
            }
            GroundHooks.reader?.invoke(job) ?: job()
        }
        // The terrain's anchor has moved: what stands was built around the old one, and comes down until the next is up.
        if (part != null && partAnchor != terrain.anchorSerial) drop()
        built?.let {
            built = null
            // Built around an anchor the terrain has left: not put up. The next one is on its way.
            if (it.ask.anchorSerial == terrain.anchorSerial) put(it)
        }
        val p = part ?: return
        terrain.matrixFor(zero, matrix)
        val tm = stage.engine.transformManager
        tm.setTransform(tm.getInstance(p.entity), matrix)
    }

    /** Nothing stands: the outside view is not shown, the panel has airspace off there, or there is no store. */
    fun hide() {
        drop()
        last = null
        built = null
    }

    fun destroy() = drop()

    private fun drop() {
        val p = part ?: return
        val e = stage.engine
        stage.scene.remove(p.entity)
        e.destroyEntity(p.entity)
        e.destroyVertexBuffer(p.vertices)
        e.destroyIndexBuffer(p.indices)
        EntityManager.get().destroy(p.entity)
        part = null
        pieces = 0
    }

    private fun put(b: Built) {
        drop()
        if (b.count == 0) return
        val e = stage.engine
        val vb = VertexBuffer.Builder().bufferCount(1).vertexCount(b.count)
            .attribute(VertexBuffer.VertexAttribute.POSITION, 0, VertexBuffer.AttributeType.FLOAT3, 0, STRIDE)
            .attribute(VertexBuffer.VertexAttribute.COLOR, 0, VertexBuffer.AttributeType.UBYTE4, 12, STRIDE)
            .normalized(VertexBuffer.VertexAttribute.COLOR)
            .attribute(VertexBuffer.VertexAttribute.CUSTOM0, 0, VertexBuffer.AttributeType.FLOAT4, 16, STRIDE)
            .attribute(VertexBuffer.VertexAttribute.CUSTOM1, 0, VertexBuffer.AttributeType.FLOAT4, 32, STRIDE)
            .build(e)
        vb.setBufferAt(e, 0, b.bytes)
        val n = b.index.remaining() / 4
        val ib = IndexBuffer.Builder().indexCount(n).bufferType(IndexBuffer.Builder.IndexType.UINT).build(e)
        ib.setBuffer(e, b.index)
        val entity = EntityManager.get().create()
        // After the runways and their lights: a wall behind a runway is seen through, not over it.
        RenderableManager.Builder(1).geometry(0, RenderableManager.PrimitiveType.TRIANGLES, vb, ib)
            .material(0, light).boundingBox(Box(0f, 0f, 0f, 200000f, 20000f, 200000f)).culling(false)
            .castShadows(false).receiveShadows(false).priority(7).build(e, entity)
        e.transformManager.create(entity)
        stage.scene.addEntity(entity)
        part = Part(entity, vb, ib)
        partAnchor = b.ask.anchorSerial
        pieces = b.count / 4
    }

    // ---- The build, on the ground's reading thread -------------------------------------------------
    // Written here and copied out when whole: one build at a time, so these are its own.
    private var bytes = ByteBuffer.allocate(MOST * STRIDE).order(ByteOrder.nativeOrder())
    private var index = ByteBuffer.allocate(MOST / 4 * 6 * 4).order(ByteOrder.nativeOrder())
    // The lines' casings, drawn before every line: a casing never lies over another wall's line.
    private var casings = ByteBuffer.allocate(MOST / 4 * 6 * 4).order(ByteOrder.nativeOrder())
    private var count = 0

    private fun vertex(x: Float, y: Float, z: Float, color: Int, alpha: Float) {
        if (bytes.remaining() < STRIDE) return
        val a = (alpha.coerceIn(0f, 1f) * 255f + .5f).toInt()
        bytes.putFloat(x); bytes.putFloat(y); bytes.putFloat(z)
        bytes.put((color ushr 16).toByte()); bytes.put((color ushr 8).toByte()); bytes.put(color.toByte()); bytes.put(a.toByte())
        // The material's own words (materials/solid.mat): it glows, the air does not fade it, and it is no lamp.
        bytes.putFloat(GLOW); bytes.putFloat(1f); bytes.putFloat(0f); bytes.putFloat(0f)
        bytes.putFloat(0f); bytes.putFloat(0f); bytes.putFloat(0f); bytes.putFloat(0f)
        count++
    }

    /** The last four vertices as one four-sided piece. */
    private fun four() {
        if (count < 4 || count % 4 != 0 || index.remaining() < 24) return
        val k = count - 4
        index.putInt(k); index.putInt(k + 1); index.putInt(k + 2); index.putInt(k); index.putInt(k + 2); index.putInt(k + 3)
    }

    /** The last four vertices as a line's casing. */
    private fun cased() {
        if (count < 4 || count % 4 != 0 || casings.remaining() < 24) return
        val k = count - 4
        casings.putInt(k); casings.putInt(k + 1); casings.putInt(k + 2); casings.putInt(k); casings.putInt(k + 2); casings.putInt(k + 3)
    }

    private fun room(pieces: Int) = bytes.remaining() >= pieces * 4 * STRIDE

    /**
     * A post of a wall, in the anchor's frame: its top (0..2), its foot (3..5), how far it is from the
     * eye over the ground in metres (6), and how wide a line is to be seen as one at its top (7) and at
     * its foot (8).
     */
    private class Post {
        val at = FloatArray(9)
        var rib = false
    }
    private val spot = DoubleArray(3)
    private val eyeAt = DoubleArray(3)

    private fun build(ask: Ask): Built? {
        val eyeFt = if (ask.baroFt.isFinite()) ask.baroFt else (ask.altitudeM / METRE).toFloat()
        val lift = ask.lift
        val under = Native.groundM(ask.latitude, ask.longitude)
        val groundFt = if (under.isFinite()) (under / METRE).toFloat() else 0f
        // Degrees to a metre north, and east.
        val perNorth = 1 / (Math.toRadians(1.0) * Geo.RADIUS)
        val perEast = perNorth / max(.05, cos(Math.toRadians(ask.latitude)))
        val reach = SUBJECT_REACH * 1852 * perNorth; val reachEast = SUBJECT_REACH * 1852 * perEast
        val set = readAirspace(ask.latitude - reach, ask.longitude - reachEast, ask.latitude + reach, ask.longitude + reachEast, 0, 0, 400) ?: return null
        // The airspace told of, when the phone's store has at that number what the panel named.
        val subject = if (ask.told) set.volumes.firstOrNull { it.record == ask.record && it.isTold(ask.name, ask.top, ask.floor) } else null

        // What stands: what is told of and its sectors first, then the nearest of the rest.
        val chosen = ArrayList<AirVolume>()
        val ranks = ArrayList<Float>()
        for (v in set.volumes) {
            if (!v.matters) continue
            val ofSubject = subject != null && subject.related(v)
            // To the nearest of its box, as far as the eye is outside it.
            val la = min(max(ask.latitude, v.south * 1e-6), v.north * 1e-6); val lo = min(max(ask.longitude, v.west * 1e-6), v.east * 1e-6)
            val north = (la - ask.latitude) / perNorth; val east = wrap(lo - ask.longitude) / perEast
            val reachNm = if (ofSubject) SUBJECT_REACH else REACH
            if (sqrt(north * north + east * east) / 1852 > reachNm) continue
            // Near the aircraft's height: a shelf a mile overhead is not in the windscreen. What is told of
            // stands whatever its height, and its other sectors from a little farther off.
            val band = if (ofSubject) 6000f else 3500f
            if (v !== subject && (v.floorAt(groundFt) > eyeFt + band || v.ceilingAt(groundFt) < eyeFt - band)) continue
            // The nearest by their outlines, since it is an outline that stands in the view: the airspace told of
            // first, its other sectors as if at half their distance (the panel's rule, terrain::addAirspace).
            val nm = edgeNm(v, ask.latitude, ask.longitude, perNorth, perEast)
            if (nm > reachNm) continue
            val rank = if (v === subject) -1f else if (ofSubject) nm * .5f else nm
            var at = ranks.size
            while (at > 0 && ranks[at - 1] > rank) at--
            ranks.add(at, rank); chosen.add(at, v)
        }

        bytes.clear(); index.clear(); casings.clear(); count = 0
        var subjectStands = false
        ask.anchor.place(ask.latitude, ask.longitude, ask.altitudeM, eyeAt)
        var a = Post(); var b = Post()
        for (k in 0 until min(CHOSEN, chosen.size)) {
            val v = chosen[k]
            val ofSubject = subject != null && subject.related(v)
            val surface = v.fromSurface
            val ceiling = v.flags and AirFlag.NoCeiling == 0
            // Its limits, as heights in the view: a limit over the ground is over the ground under the
            // aircraft, as it is for what is told. One with no ceiling stands 3,000 m high and fades out upward.
            val footM = if (surface) Double.NaN else v.floorAt(groundFt) * METRE + lift
            val topM = if (ceiling) v.ceilingAt(groundFt) * METRE + lift else Double.NaN
            if (ceiling && !surface && topM <= footM) continue
            val reachM = (if (ofSubject) SUBJECT_REACH else REACH) * 1852
            val color = if (v.keepOut) AMBER else AIR
            // What the path goes into at full strength; its other sectors a little under; the rest at half.
            val share = if (v === subject) 1f else if (ofSubject) .7f else .5f
            for (ring in v.rings) {
                val n = ring.size / 2
                if (n < 3) continue
                fun north(i: Int) = ((ring[2 * (i % n)] * 1e-6 - ask.latitude) / perNorth).toFloat()
                fun east(i: Int) = (wrap(ring[2 * (i % n) + 1] * 1e-6 - ask.longitude) / perEast).toFloat()
                /** A post `t` of the way along the side from (an, ae) by (dn, de). */
                fun post(p: Post, an: Float, ae: Float, dn: Float, de: Float, t: Float, rib: Boolean) {
                    val pn = an + dn * t; val pe = ae + de * t
                    val latitude = ask.latitude + pn * perNorth; val longitude = ask.longitude + pe * perEast
                    val lat = Math.toRadians(latitude); val lon = Math.toRadians(longitude)
                    val sinLat = sin(lat); val cosLat = cos(lat); val sinLon = sin(lon); val cosLon = cos(lon)
                    var foot = footM
                    if (surface) {
                        val ground = Native.groundM(latitude, longitude)
                        foot = if (ground.isFinite()) ground.toDouble() else if (under.isFinite()) under.toDouble() else 0.0
                    }
                    var top = if (ceiling) topM else foot + OPEN_TOP
                    if (top < foot + 5) top = foot + 5
                    ask.anchor.place(sinLat, cosLat, sinLon, cosLon, top, spot, 0)
                    p.at[0] = spot[0].toFloat(); p.at[1] = spot[1].toFloat(); p.at[2] = spot[2].toFloat()
                    ask.anchor.place(sinLat, cosLat, sinLon, cosLon, foot, spot, 0)
                    p.at[3] = spot[0].toFloat(); p.at[4] = spot[1].toFloat(); p.at[5] = spot[2].toFloat()
                    val distance = sqrt(pn * pn + pe * pe)
                    p.at[6] = distance
                    p.at[7] = wide(p.at[0], p.at[1], p.at[2]); p.at[8] = wide(p.at[3], p.at[4], p.at[5])
                    p.rib = rib
                }
                // A corner: the outline turns more than 40 degrees there.
                fun turns(n0: Float, e0: Float, n1: Float, e1: Float): Boolean {
                    val l0 = sqrt(n0 * n0 + e0 * e0); val l1 = sqrt(n1 * n1 + e1 * e1)
                    return l0 > 1 && l1 > 1 && n0 * n1 + e0 * e1 < .766f * l0 * l1
                }
                var along = 0f
                var ribAt = -1e9f  // Along the outline: a corner's rib stands only clear of the last one.
                var have = false   // `a` is a post already placed, the start of the next piece.
                var an = north(0); var ae = east(0)
                var cornerA = turns(an - north(n - 1), ae - east(n - 1), north(1) - an, east(1) - ae)
                for (i in 0 until n) {
                    val bn = north(i + 1); val be = east(i + 1)
                    val dn = bn - an; val de = be - ae
                    val length = sqrt(dn * dn + de * de)
                    val corner = cornerA
                    val cornerB = turns(dn, de, north(i + 2) - bn, east(i + 2) - be)
                    cornerA = cornerB
                    if (length < 1) { an = bn; ae = be; continue }
                    // The nearest of the side, for the reach: the foot of the perpendicular, kept on the side.
                    val u = (-(an * dn + ae * de) / (length * length)).coerceIn(0f, 1f)
                    val nearest = sqrt((an + dn * u) * (an + dn * u) + (ae + de * u) * (ae + de * u))
                    if (nearest > reachM || !room(PIECE)) {
                        have = false
                        along += length; an = bn; ae = be
                        continue
                    }
                    // A rib every mile of the outline, every two from 6 NM and every four from 12. A wall on the
                    // ground has a post four times as often, so its foot follows the ground between its ribs.
                    val spacing = if (nearest < 6 * 1852) 1852f else if (nearest < 12 * 1852) 3704f else 7408f
                    val step = if (surface) spacing / 4 else spacing
                    if (!have) {
                        val first = corner && along - ribAt > spacing * .75f
                        if (first) ribAt = along
                        post(a, an, ae, dn, de, 0f, first)
                        have = true
                    }
                    var from = 0f
                    while (from < 1 - 1e-4f && room(PIECE)) {
                        val at = along + from * length
                        val nextRib = (floor(at / spacing + 1e-3f) + 1) * spacing
                        val next = (floor(at / step + 1e-3f) + 1) * step
                        var to = min(1f, (next - along) / length)
                        if (to <= from) to = 1f
                        var rib = to < 1f && abs(next - nextRib) < 1f
                        if (!rib && to >= 1f && cornerB && along + length - ribAt > spacing * .75f) rib = true
                        if (rib) ribAt = along + to * length
                        post(b, an, ae, dn, de, to, rib)
                        piece(a, b, color, share, reachM / 1852, ceiling, surface, v === subject)
                        if (v === subject) subjectStands = true
                        val t = a; a = b; b = t
                        from = to
                    }
                    along += length; an = bn; ae = be
                }
            }
        }
        // Where the path goes into what is told of: the mark the profile has there, facing the eye.
        // The mark stands on a wall of what is told of: with none of them up, as when its outline is out of reach, there is none.
        if (ask.gate && subject != null && subjectStands && room(5)) {
            ask.anchor.place(ask.gateLatitude, ask.gateLongitude, ask.gateFt * METRE + lift, spot)
            mark(spot[0].toFloat(), spot[1].toFloat(), spot[2].toFloat(), if (subject.keepOut) AMBER else AIR)
        }
        bytes.flip(); index.flip(); casings.flip()
        // Copied out at their own size: the engine keeps what it is given until it has taken it.
        val vertices = ByteBuffer.allocateDirect(max(4, bytes.remaining())).order(ByteOrder.nativeOrder())
        vertices.put(bytes.array(), 0, bytes.remaining()); vertices.flip()
        val indices = ByteBuffer.allocateDirect(max(4, casings.remaining() + index.remaining())).order(ByteOrder.nativeOrder())
        indices.put(casings.array(), 0, casings.remaining()); indices.put(index.array(), 0, index.remaining()); indices.flip()
        return Built(ask, vertices, indices, count)
    }

    /** Miles from the eye to the nearest of an airspace's sides. */
    private fun edgeNm(v: AirVolume, latitude: Double, longitude: Double, perNorth: Double, perEast: Double): Float {
        var best = Float.MAX_VALUE
        for (ring in v.rings) {
            val n = ring.size / 2
            for (i in 0 until n) {
                val j = (i + 1) % n
                val an = ((ring[2 * i] * 1e-6 - latitude) / perNorth).toFloat(); val ae = (wrap(ring[2 * i + 1] * 1e-6 - longitude) / perEast).toFloat()
                val dn = ((ring[2 * j] * 1e-6 - latitude) / perNorth).toFloat() - an; val de = (wrap(ring[2 * j + 1] * 1e-6 - longitude) / perEast).toFloat() - ae
                val l2 = dn * dn + de * de
                val t = if (l2 > 0f) (-(an * dn + ae * de) / l2).coerceIn(0f, 1f) else 0f
                val pn = an + dn * t; val pe = ae + de * t
                best = min(best, pn * pn + pe * pe)
            }
        }
        return sqrt(best) / 1852
    }

    /** Full strength to 3 NM, a third of it at the reach. */
    private fun strength(distanceM: Float, reachNm: Float) = (1 - .7f * (distanceM / 1852 - 3) / max(1f, reachNm - 3)).coerceIn(.3f, 1f)

    /**
     * How wide a line is at a point, to be seen as one from the eye: its own distance, so a limit far above
     * a near wall is not a band across the view. Nearer than 200 m it is as wide as at 200: the walls are
     * built again every 150 m flown.
     */
    private fun wide(x: Float, y: Float, z: Float): Float {
        val dx = x - eyeAt[0].toFloat(); val dy = y - eyeAt[1].toFloat(); val dz = z - eyeAt[2].toFloat()
        return max(200f, sqrt(dx * dx + dy * dy + dz * dz)) * LINE
    }

    private fun corner(p: Post, from: Int, lift: Float, color: Int, alpha: Float) = vertex(p.at[from], p.at[from + 1] + lift, p.at[from + 2], color, alpha)

    /** A point `t` of the way up a post from its foot. */
    private fun up(p: Post, t: Float, color: Int, alpha: Float) =
        vertex(p.at[3] + (p.at[0] - p.at[3]) * t, p.at[4] + (p.at[1] - p.at[4]) * t, p.at[5] + (p.at[2] - p.at[5]) * t, color, alpha)

    /**
     * One piece of a wall, between two posts: a rail along the ceiling, and along a floor in the air;
     * a fainter line where it stands on the ground; a rib at a post that has one, brightest at the
     * rails and a third of it half way between; and, for what is told of, the light its rails shed.
     */
    private fun piece(a: Post, b: Post, color: Int, share: Float, reachNm: Float, ceiling: Boolean, surface: Boolean, subject: Boolean) {
        val ka = strength(a.at[6], reachNm) * share; val kb = strength(b.at[6], reachNm) * share
        // The rails of what is told of shed light a little way down its walls, as the panel's do, and nothing
        // else is filled: the ground behind a wall is seen as it was, however many walls stand before it.
        if (subject) {
            val over = if (ceiling) SHED else 0f
            val under = if (surface) 0f else SHED
            if (under > 0f) {
                corner(a, 3, 0f, color, under * ka); corner(b, 3, 0f, color, under * kb); up(b, SHED_REACH, color, 0f); up(a, SHED_REACH, color, 0f)
                four()
            }
            if (over > 0f) {
                up(a, 1 - SHED_REACH, color, 0f); up(b, 1 - SHED_REACH, color, 0f); corner(b, 0, 0f, color, over * kb); corner(a, 0, 0f, color, over * ka)
                four()
            }
        }
        // Each line lies on a wider one of the night. By day the sky behind a wall is as pale as the line,
        // and a pale line alone is lost in it; by night the casing is not seen.
        var wa = a.at[7]; var wb = b.at[7]
        if (ceiling) {
            val c = RAIL * CASING
            corner(a, 0, -wa * (1 + CASE), NIGHT, c * ka); corner(b, 0, -wb * (1 + CASE), NIGHT, c * kb); corner(b, 0, wb * CASE, NIGHT, c * kb); corner(a, 0, wa * CASE, NIGHT, c * ka)
            cased()
            corner(a, 0, -wa, color, RAIL * ka); corner(b, 0, -wb, color, RAIL * kb); corner(b, 0, 0f, color, RAIL * kb); corner(a, 0, 0f, color, RAIL * ka)
            four()
        }
        val foot = if (surface) RAIL * .75f else RAIL
        wa = a.at[8]; wb = b.at[8]
        corner(a, 3, -wa * CASE, NIGHT, foot * CASING * ka); corner(b, 3, -wb * CASE, NIGHT, foot * CASING * kb)
        corner(b, 3, wb * (1 + CASE), NIGHT, foot * CASING * kb); corner(a, 3, wa * (1 + CASE), NIGHT, foot * CASING * ka)
        cased()
        corner(a, 3, 0f, color, foot * ka); corner(b, 3, 0f, color, foot * kb); corner(b, 3, wb, color, foot * kb); corner(a, 3, wa, color, foot * ka)
        four()
        // The ribs: across the wall and along it, so one is seen from beside the wall and from along it.
        val dx = b.at[0] - a.at[0]; val dz = b.at[2] - a.at[2]
        val l = sqrt(dx * dx + dz * dz)
        if (l < 1f) return
        val ux = dx / l; val uz = dz / l
        if (a.rib) { rib(a, ux, uz, color, ka, ceiling); rib(a, -uz, ux, color, ka, ceiling); a.rib = false }
        if (b.rib) { rib(b, ux, uz, color, kb, ceiling); rib(b, -uz, ux, color, kb, ceiling); b.rib = false }
    }

    /**
     * A rib: brightest at the rails and a third of it between them, at the eye's own height when the eye is
     * between the limits, so the least of it crosses the horizon. Each part as wide as its own distance asks.
     */
    private fun rib(p: Post, ux: Float, uz: Float, color: Int, k: Float, ceiling: Boolean) {
        val full = RAIL * .75f * k
        val x0 = p.at[3]; val y0 = p.at[4]; val z0 = p.at[5]
        val rise = p.at[1] - y0
        val level = if (rise > 1f) (eyeAt[1].toFloat() - y0) / rise else .5f
        val middle = if (!ceiling) .22f else if (level > 0f && level < 1f) level.coerceIn(.15f, .85f) else .5f
        val x1 = x0 + (p.at[0] - x0) * middle; val y1 = y0 + rise * middle; val z1 = z0 + (p.at[2] - z0) * middle
        val over = if (ceiling) full else 0f
        val w0 = p.at[8] * .4f; val w1 = wide(x1, y1, z1) * .4f; val w2 = p.at[7] * .4f
        // Its casing, as the rails have.
        val c = 1 + 2 * CASE
        vertex(x0 - ux * w0 * c, y0, z0 - uz * w0 * c, NIGHT, full * CASING); vertex(x0 + ux * w0 * c, y0, z0 + uz * w0 * c, NIGHT, full * CASING)
        vertex(x1 + ux * w1 * c, y1, z1 + uz * w1 * c, NIGHT, full * .3f * CASING); vertex(x1 - ux * w1 * c, y1, z1 - uz * w1 * c, NIGHT, full * .3f * CASING)
        cased()
        vertex(x1 - ux * w1 * c, y1, z1 - uz * w1 * c, NIGHT, full * .3f * CASING); vertex(x1 + ux * w1 * c, y1, z1 + uz * w1 * c, NIGHT, full * .3f * CASING)
        vertex(p.at[0] + ux * w2 * c, p.at[1], p.at[2] + uz * w2 * c, NIGHT, over * CASING); vertex(p.at[0] - ux * w2 * c, p.at[1], p.at[2] - uz * w2 * c, NIGHT, over * CASING)
        cased()
        vertex(x0 - ux * w0, y0, z0 - uz * w0, color, full); vertex(x0 + ux * w0, y0, z0 + uz * w0, color, full)
        vertex(x1 + ux * w1, y1, z1 + uz * w1, color, full * .3f); vertex(x1 - ux * w1, y1, z1 - uz * w1, color, full * .3f)
        four()
        vertex(x1 - ux * w1, y1, z1 - uz * w1, color, full * .3f); vertex(x1 + ux * w1, y1, z1 + uz * w1, color, full * .3f)
        vertex(p.at[0] + ux * w2, p.at[1], p.at[2] + uz * w2, color, over); vertex(p.at[0] - ux * w2, p.at[1], p.at[2] - uz * w2, color, over)
        four()
    }

    /** The gate's mark: a diamond of the night with an edge in the airspace's colour, turned to the eye. */
    private fun mark(x: Float, y: Float, z: Float, color: Int) {
        val ex = x - eyeAt[0].toFloat(); val ey = y - eyeAt[1].toFloat(); val ez = z - eyeAt[2].toFloat()
        val flat = sqrt(ex * ex + ez * ez)
        if (flat < 1f) return
        // To the eye's right, level; and up.
        val rx = -ez / flat; val rz = ex / flat
        val r = max(10f, sqrt(flat * flat + ey * ey) * .011f)
        vertex(x, y + r, z, NIGHT, .75f); vertex(x + rx * r, y, z + rz * r, NIGHT, .75f); vertex(x, y - r, z, NIGHT, .75f); vertex(x - rx * r, y, z - rz * r, NIGHT, .75f)
        four()
        val px = floatArrayOf(0f, rx * r, 0f, -rx * r); val py = floatArrayOf(r, 0f, -r, 0f); val pz = floatArrayOf(0f, rz * r, 0f, -rz * r)
        val inner = .78f
        for (i in 0..3) {
            val j = (i + 1) % 4
            vertex(x + px[i], y + py[i], z + pz[i], color, 1f); vertex(x + px[j], y + py[j], z + pz[j], color, 1f)
            vertex(x + px[j] * inner, y + py[j] * inner, z + pz[j] * inner, color, 1f); vertex(x + px[i] * inner, y + py[i] * inner, z + pz[i] * inner, color, 1f)
            four()
        }
    }

    private fun wrap(degrees: Double) = if (degrees > 180) degrees - 360 else if (degrees < -180) degrees + 360 else degrees

    private companion object {
        const val STRIDE = 48
        const val METRE = .3048
        /** The most vertices one build may have: some 12,000 four-sided pieces, lines and their casings. */
        const val MOST = 48000
        /** The most four-sided pieces one piece of a wall takes: two of shed light, a rail and a foot and four of ribs, each line with its casing. */
        const val PIECE = 24
        /** The panel's own limits (firmware/panel/Terrain.h): miles, and how many airspaces stand at once. */
        const val REACH = 10f
        const val SUBJECT_REACH = 20f
        const val CHOSEN = 12
        /** How high a wall with no ceiling stands, in metres, fading out upward. */
        const val OPEN_TOP = 3000.0
        /** A line's width for each metre it is from the eye: some two pixels of the view. */
        const val LINE = .002f
        /** A line's casing: how far it stands out each side, in line widths, and how dark it is beside the line. */
        const val CASE = .45f
        const val CASING = .6f
        /** How bright a rail is; and the light the rails of what is told of shed, and how far down the wall. */
        const val RAIL = .8f
        const val SHED = .12f
        /** How brightly it glows: under 1, or the view's tone turns the colour of airspace to white. */
        const val GLOW = .8f
        const val SHED_REACH = .18f
        // The instruments' own colours for airspace, as on the panel: pale blue-violet, amber for what is to be
        // kept out of, and the night for the gate's mark.
        const val AIR = 0x93A7FF
        const val AMBER = 0xFFB224
        const val NIGHT = 0x05080E
    }
}
