package org.truehorizon.app.link

import android.content.Context
import android.content.SharedPreferences
import android.os.Handler
import android.os.HandlerThread
import android.os.SystemClock
import org.truehorizon.app.nat.Native
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest
import java.util.zip.CRC32
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sqrt

/**
 * What the panel signs of a chunk of its ground (PhoneLink.h, ground::signChunk): its description
 * and the SHA-256 of its packed bytes, 60 bytes in all. The signature is the HMAC of these under
 * the pairing secret, cut to 8 bytes, as every signature of the link is.
 */
fun groundSigned(level: Int, kind: Int, row: Int, col: Int, store: Long, total: Long, sum: Long, packed: ByteArray): ByteArray {
    val text = ByteArray(60)
    val b = ByteBuffer.wrap(text).order(ByteOrder.LITTLE_ENDIAN)
    b.put('T'.code.toByte()).put('H'.code.toByte()).put('G'.code.toByte()).put('1'.code.toByte())
    b.put(level.toByte()).put(kind.toByte()).put(0).put(0)
    b.putShort(row.toShort()).putShort(col.toShort())
    b.putInt(store.toInt()).putInt(total.toInt()).putInt(sum.toInt())
    b.put(MessageDigest.getInstance("SHA-256").digest(packed))
    return text
}

/**
 * The ground from the panel's own terrain store, a chunk at a time, kept on the phone
 * (docs/systems/phone-link.md, "Ground"; tools/phone/GroundCache.h keeps it). The phone never
 * needs the whole store at once, and never goes without: what it has is drawn, the levels above
 * stand in for what it has not, and it asks for what it lacks, in this order:
 *
 *  1. What the outside view, the map and the runways are waiting for now, nearest first (`want`,
 *     and the cache's own misses).
 *  2. Around the aircraft, the coarse levels far and the fine ones near: each chunk's distance in
 *     widths of its own level decides, so every level reaches out as far as the others in its own
 *     terms. A chunk is asked for only where the level above has land: open sea costs nothing. In
 *     flight it is the ground ahead that is near. It goes on until the phone holds what the owner
 *     allowed it (`budget`), and the store is then kept within it, the farthest finest chunks going
 *     first.
 *
 * The panel sends the chunks packed, about four times smaller than its card holds them, and signs
 * each. A chunk is kept only when all its pieces came, each with its CRC, the whole with the
 * panel's signature, and it unpacks to the heights' own CRC: anything else is asked for again.
 *
 * Threads: the link's receiving thread takes the pieces and puts them together in memory, and
 * does nothing else. Everything that touches the disk or the native cache, the planning and the
 * asking, is done on this object's own thread, in order.
 */
object GroundStream {
    /** What the owner allows the ground on this phone, in bytes: 0 for all of the store. */
    var budget: Long
        get() = prefs.getLong(BUDGET, DEFAULT_BUDGET)
        set(v) { prefs.edit().putLong(BUDGET, v).apply(); handler.post { setHorizon(Double.POSITIVE_INFINITY); trimNow(); plannedAt = 0 } }

    /** Called on this object's thread when the phone has turned to another store, or let go of all it had: the ground is built again. */
    @Volatile var onStore: (() -> Unit)? = null

    // ---- What the settings page shows ----------------------------------------------------------------
    class Report(
        val storeTag: Long, val panelState: Int, val panelFlags: Int, val panelBuilt: String,
        val chunks: LongArray, val water: Long, val bytes: Long, val perMinute: Int, val waiting: Int, val bad: Int,
    )
    @Volatile var report: Report? = null; private set

    private lateinit var link: PanelLink
    private lateinit var root: File
    private lateinit var prefs: SharedPreferences
    private val thread = HandlerThread("th-ground").apply { start() }
    private val handler = Handler(thread.looper)

    // ---- The receiving thread's (and this object's lock) ------------------------------------------------
    private class Assembly(
        val key: Long, val level: Int, val row: Int, val col: Int, val kind: Int, val store: Long,
        val total: Int, val pieces: Int, val sum: Long, val mac: ByteArray,
    ) {
        val data = ByteArray(total)
        val have = BooleanArray(pieces)
        var count = 0
        var lastAt = 0L
    }
    private val assembling = HashMap<Long, Assembly>()
    private val piece = GroundPiece()
    private val crc = CRC32()
    private val store = GroundStore()
    /** The panel's store as it last said: its tag, state, flags. */
    @Volatile private var panelTag = 0L
    @Volatile private var panelState = -1
    @Volatile private var panelFlags = 0
    @Volatile private var panelBuilt = ""
    /** The store the phone's cache has open. 0: none. */
    @Volatile private var openTag = 0L
    /**
     * The open store is only named so far: the GroundStore message that named it is not signed, and
     * anyone on the panel's network could send one. The other stores' folders are kept, and the
     * store is not remembered as the phone's, until a chunk of it passes the panel's signature.
     */
    private var unproven = false
    private val bad = java.util.concurrent.atomic.AtomicInteger()  // Pieces and chunks that failed a check: from two threads.

    // ---- Wanted: each chunk's key and its distance in metres, and when it was last wanted ----------------
    private class Wish(var distance: Double, var at: Long)
    private val urgent = HashMap<Long, Wish>()
    /** Keys that came back Failed (the card could not read them), and until when they are not asked for. */
    private val resting = HashMap<Long, Long>()

    // ---- This object's thread's -----------------------------------------------------------------------
    private var background = LongArray(0)
    private var reach = 2.0
    // For each level, the plan's centre chunk and the first ring around it with anything to ask:
    // the rings inside it are not looked at again until the centre moves or they may have changed.
    private val ringFrom = IntArray(8)
    private val ringCentre = LongArray(8) { -1 }
    private var ringWide = 1.0
    // How far in the last trim reached (Native.groundHorizon): while the phone is full, nothing
    // farther is asked for.
    private var horizon = Double.POSITIVE_INFINITY
    private var plannedAt = 0L
    private var describedAt = 0L
    private var trimmedAt = 0L
    private var putsSinceTrim = 0
    private var sent = LongArray(0)
    private var sentAt = 0L
    private val wanted = Array(16) { Wanted() }
    private val arrivals = LongArray(64)
    private var arrivalAt = 0
    private val scratch = LongArray(4096)

    fun begin(context: Context, panelLink: PanelLink) {
        link = panelLink
        root = File(context.filesDir, "ground")
        prefs = context.getSharedPreferences("ground", Context.MODE_PRIVATE)
        link.onGround = ::onPiece
        link.onGroundStore = ::onStore
        // The ground kept from before: drawn at once, before any panel is heard.
        handler.post {
            val tag = prefs.getLong(TAG, 0L)
            if (tag != 0L && Native.groundOpen(root.path, tag.toInt(), false)) {
                openTag = tag
                // How far the last trim had to reach, kept: a full phone does not ask again at each
                // start for the ground it let go.
                if (prefs.getLong(HORIZON_TAG, 0L) == tag) horizon = prefs.getFloat(HORIZON, Float.POSITIVE_INFINITY).toDouble()
                onStore?.invoke()
            }
            tick()
        }
    }

    /**
     * The outside view wants this chunk (Native.key) and the phone does not have it: `distance` is
     * how far it is from the eye, in metres. Any thread; cheap, for it is called every frame.
     */
    fun want(key: Long, distance: Double) {
        val now = SystemClock.elapsedRealtime()
        synchronized(urgent) {
            val w = urgent[key]
            if (w == null) {
                if (urgent.size < MOST_URGENT) urgent[key] = Wish(distance, now)
            } else {
                // The nearest it was wanted at lately: a chunk the eye has left behind slips down the list.
                if (distance < w.distance || now - w.at > 2000) w.distance = distance
                w.at = now
            }
        }
    }

    /** Lets go of all the ground on this phone. It is asked for again as it is needed. */
    fun clear() = handler.post {
        Native.groundClear()
        reach = 2.0
        setHorizon(Double.POSITIVE_INFINITY)
        replan()
        background = LongArray(0)
        onStore?.invoke()
    }

    // ---- The receiving thread --------------------------------------------------------------------------
    private fun onStore(buffer: ByteBuffer, t: Long) {
        store.read(buffer, 0)
        panelState = store.state
        panelFlags = store.flags
        panelBuilt = store.built
        panelTag = if (store.state == StoreState.Ready) store.tag else 0L
        val tag = panelTag
        if (tag != 0L && tag != openTag) handler.post { open(tag) }
    }

    private fun onPiece(buffer: ByteBuffer, t: Long) {
        val p = piece
        p.read(buffer, 0)
        if (p.store != panelTag || p.store != openTag || p.store == 0L) return
        if (p.bytes > p.data.size) { bad.incrementAndGet(); return }
        crc.reset()
        crc.update(p.data, 0, p.bytes)
        if (crc.value != p.crc) { bad.incrementAndGet(); return }
        val key = Native.key(p.level, p.row, p.col)
        if (p.kind == GroundKind.Failed) {
            synchronized(urgent) { resting[key] = t + REST_MS }
            synchronized(assembling) { assembling.remove(key) }
            return
        }
        val heights = p.kind == GroundKind.Heights
        val total = p.total.toInt()
        val pieces = if (heights) (total + PIECE - 1) / PIECE else 1
        if (p.level >= 8 || (heights && (total <= 0 || total > MOST_PACKED)) || (!heights && total != 0) || p.pieces != pieces || p.index >= pieces) { bad.incrementAndGet(); return }
        val at = p.index * PIECE
        val length = if (heights) min(PIECE, total - at) else 0
        if (p.bytes != length) { bad.incrementAndGet(); return }
        val done: Assembly
        synchronized(assembling) {
            var a = assembling[key]
            // Another description of the chunk than the pieces before it: they were of another chunk, or spoilt.
            if (a == null || a.kind != p.kind || a.total != total || a.sum != p.sum || !a.mac.contentEquals(p.mac) || a.store != p.store) {
                if (assembling.size >= MOST_ASSEMBLING && a == null) dropOldest()
                a = Assembly(key, p.level, p.row, p.col, p.kind, p.store, total, pieces, p.sum, p.mac.copyOf())
                assembling[key] = a
            }
            a.lastAt = t
            if (a.have[p.index]) return
            System.arraycopy(p.data, 0, a.data, at, length)
            a.have[p.index] = true
            a.count++
            if (a.count < a.pieces) return
            assembling.remove(key)
            done = a
        }
        handler.post { keep(done) }
    }

    private fun dropOldest() {
        var oldest: Assembly? = null
        for (a in assembling.values) if (oldest == null || a.lastAt < oldest.lastAt) oldest = a
        oldest?.let { assembling.remove(it.key) }
    }

    // ---- This object's thread ---------------------------------------------------------------------------
    private fun open(tag: Long) {
        if (tag == openTag || tag == 0L) return
        // The others are kept until this one is proven (unproven): a forged name costs nothing kept.
        if (!Native.groundOpen(root.path, tag.toInt(), false)) return
        openTag = tag
        unproven = true
        synchronized(assembling) { assembling.clear() }
        synchronized(urgent) { urgent.clear(); resting.clear() }
        background = LongArray(0)
        reach = 2.0
        // Its own horizon when it was this phone's store before; another's is not wiped by a name.
        horizon = if (prefs.getLong(HORIZON_TAG, 0L) == tag) prefs.getFloat(HORIZON, Float.POSITIVE_INFINITY).toDouble() else Double.POSITIVE_INFINITY
        replan()
        sent = LongArray(0)
        android.util.Log.i("TrueHorizon", "ground: the panel's store ${"%08x".format(tag)}" + if (panelBuilt.isNotEmpty()) ", built $panelBuilt" else "")
        onStore?.invoke()
    }

    /** A chunk whose pieces have all come: its signature checked, then kept. */
    private fun keep(a: Assembly) {
        if (a.store != openTag) return
        // Sent twice (its pieces were asked again while the first sending was on its way): kept already.
        if (Native.groundKind(a.level, a.row, a.col) != Native.MISSING) {
            if (a.key in sent) ask(SystemClock.elapsedRealtime(), true)
            return
        }
        val mac = link.panelSignature(groundSigned(a.level, a.kind, a.row, a.col, a.store, a.total.toLong(), a.sum, a.data))
        if (mac == null || !MessageDigest.isEqual(mac, a.mac)) { bad.incrementAndGet(); return }
        if (unproven) {
            // Signed by the panel, store tag and all: this is the panel's store. The ones before it go.
            unproven = false
            prefs.edit().putLong(TAG, a.store).apply()
            Native.groundDropOthers()
        }
        if (Native.groundPut(a.level, a.row, a.col, a.kind, a.data, a.total, a.sum.toInt())) {
            arrivals[arrivalAt++ % arrivals.size] = SystemClock.elapsedRealtime()
            // Land under the level below: its rings from about here out are looked at again.
            if (a.level > 0 && a.kind == GroundKind.Heights) {
                val k = a.level - 1
                if (ringCentre[k] >= 0) {
                    val dr = abs(2 * a.row - Native.rowOf(ringCentre[k]))
                    val across = Math.ceil(360 / (3.0 * 256 * (1 shl k) / 3600)).toInt()
                    var dc = abs(2 * a.col - Native.colOf(ringCentre[k])) % across
                    dc = min(dc, across - dc)
                    val near = max(0, max(dr, (dc / ringWide).toInt()) - 2)
                    ringFrom[k] = min(ringFrom[k], near)
                }
            }
            putsSinceTrim++
            // The list is asked again at once: what came is off it, and the next is wanted.
            if (a.key in sent) ask(SystemClock.elapsedRealtime(), true)
        } else {
            bad.incrementAndGet()
        }
    }

    /** Four times a second: the list asked of the panel, the planning, the budget, and the report. */
    private fun tick() {
        val now = SystemClock.elapsedRealtime()
        try {
            if (now - plannedAt >= PLAN_MS) { plannedAt = now; plan() }
            if (budget > 0 && (putsSinceTrim >= 200 || (putsSinceTrim > 0 && now - trimmedAt > 60_000))) trimNow()
            ask(now, false)
            if (now - describedAt >= 2000) { describedAt = now; describe(now) }
        } catch (e: Exception) {
            android.util.Log.w("TrueHorizon", "ground: $e")
        }
        handler.postDelayed(::tick, TICK_MS)
    }

    private fun connected() = ::link.isInitialized && link.state == LinkState.Connected && panelTag != 0L && panelTag == openTag

    /** Where the ground is wanted most: the aircraft, or in flight where it will be in two minutes. Null with no place. */
    private fun centre(): DoubleArray? {
        val f = org.truehorizon.app.Session.flight
        if (f.valid and Valid.Place == 0) {
            val lat = prefs.getFloat(LAT, Float.NaN); val lon = prefs.getFloat(LON, Float.NaN)
            return if (lat.isNaN()) null else doubleArrayOf(lat.toDouble(), lon.toDouble())
        }
        var lat = f.placeLatitude * 1e-7; var lon = f.placeLongitude * 1e-7
        if (abs(lat - prefs.getFloat(LAT, 0f)) > .05 || abs(lon - prefs.getFloat(LON, 0f)) > .05)
            prefs.edit().putFloat(LAT, lat.toFloat()).putFloat(LON, lon.toFloat()).apply()
        if (f.valid and Valid.Track != 0 && f.gsKt > 40f && f.track.isFinite()) {
            val nm = f.gsKt * 120 / 3600.0
            val t = Math.toRadians(f.track.toDouble())
            lat += nm / 60 * Math.cos(t)
            lon += nm / 60 * Math.sin(t) / max(.2, cos(Math.toRadians(lat)))
        }
        return doubleArrayOf(lat, lon)
    }

    /** The background's list: the chunks nearest in widths of their own level, where the level above has land. */
    private fun plan() {
        if (openTag == 0L) return
        // The cache's own misses (the map, the runways) join the outside view's.
        val c = centre()
        val n = Native.groundMisses(scratch)
        for (i in 0 until n) want(scratch[i], if (c == null) 0.0 else metresTo(c, scratch[i]))
        if (c == null) { background = LongArray(0); return }
        // Full: only what is nearer than the last trim had to let go, so that nothing asked for is
        // let go again at once. As the aircraft goes on, the ground behind goes and the ground ahead comes.
        val limit = budget
        val full = limit > 0 && stats()[10] >= limit * 9 / 10
        // Room again (a larger budget): nothing is too far until a trim says so.
        if (!full && horizon.isFinite()) setHorizon(Double.POSITIVE_INFINITY)
        val within = if (full) horizon * .9 else Double.POSITIVE_INFINITY
        class Pick(val key: Long, val score: Double)
        val picks = ArrayList<Pick>()
        val r = ceil(min(reach, MOST_REACH.toDouble())).toInt()
        val wide = 1 / max(.15, cos(Math.toRadians(c[0])))
        ringWide = wide
        for (k in 7 downTo 0) {
            val span = 3.0 * 256 * (1 shl k) / 3600  // Degrees a chunk.
            val row = floor((90 - c[0]) / span).toInt()
            val col = floor((c[1] + 180) / span).toInt()
            val here = Native.key(k, row, col)
            if (ringCentre[k] != here) { ringCentre[k] = here; ringFrom[k] = 0 }
            if (ringFrom[k] > r) continue
            // Nearest first, ring by ring, and only where the level above has land: under open
            // water, or under what has not come, there is nothing finer to ask for.
            val found = Native.groundNearestMissing(k, row, col, ringFrom[k], r, wide, k < 7, scratch, PLAN_EACH)
            ringFrom[k] = (found ushr 32).toInt()  // The rings inside the first found have nothing to ask.
            for (i in 0 until (found and 0xffffffffL).toInt()) {
                val score = chunksAway(scratch[i], c)
                if (score < within) picks.add(Pick(scratch[i], score))
            }
        }
        picks.sortBy { it.score }
        background = LongArray(min(picks.size, PLAN_EACH)) { picks[it].key }
        // Nothing left within reach: reach farther, and plan again at once. Not when full: what
        // is farther would not be kept.
        if (picks.isEmpty() && !full && reach < MOST_REACH) {
            reach = min(MOST_REACH.toDouble(), reach * 1.4 + 1)
            plannedAt = 0
        }
    }

    /** The plan's rings start again from the middle: what was done inside them may not be now. */
    private fun replan() {
        ringFrom.fill(0)
        ringCentre.fill(-1)
    }

    /**
     * How far a chunk's middle is from a place, in widths of a chunk of its own level: as the
     * cache's trim reckons it (GroundCache.h, chunksAway), so the plan and the trim agree on what is near.
     */
    private fun chunksAway(key: Long, c: DoubleArray): Double {
        val span = 3.0 * 256 * (1 shl Native.levelOf(key)) / 3600
        val lat = 90 - (Native.rowOf(key) + .5) * span
        val lon = -180 + (Native.colOf(key) + .5) * span
        var dLon = abs(lon - c[1]) % 360
        if (dLon > 180) dLon = 360 - dLon
        dLon *= cos(Math.toRadians((lat + c[0]) / 2))
        val dLat = lat - c[0]
        return sqrt(dLat * dLat + dLon * dLon) / span
    }

    private fun metresTo(c: DoubleArray, key: Long): Double {
        val span = 3.0 * 256 * (1 shl Native.levelOf(key)) / 3600
        val lat = 90 - (Native.rowOf(key) + .5) * span
        val lon = -180 + (Native.colOf(key) + .5) * span
        val dLat = lat - c[0]
        var dLon = abs(lon - c[1]) % 360
        if (dLon > 180) dLon = 360 - dLon
        dLon *= cos(Math.toRadians((lat + c[0]) / 2))
        // From the chunk's nearest edge, not its middle: the eye can be inside it.
        return max(0.0, sqrt(dLat * dLat + dLon * dLon) * 111_320 - span * 111_320 * .7)
    }

    /**
     * The list asked of the panel: what is wanted now first, then the background, 16 at most, each
     * with the pieces still missing of it. Sent when it changes, and every second while it has any,
     * for the panel takes each list as said once and pieces are lost on the air.
     */
    private fun ask(now: Long, soon: Boolean) {
        if (!connected()) return
        // What is wanted now, nearest first, taken under the lock; whether each is here already is
        // asked of the cache after it, so the drawing's want() never waits for the cache.
        val candidates: LongArray
        synchronized(urgent) {
            resting.entries.removeAll { it.value < now }
            val it = urgent.entries.iterator()
            val order = ArrayList<Map.Entry<Long, Wish>>()
            while (it.hasNext()) {
                val e = it.next()
                if (now - e.value.at > URGENT_MS) { it.remove(); continue }
                if (e.key !in resting) order.add(e)
            }
            order.sortBy { it.value.distance }
            candidates = LongArray(order.size) { order[it].key }
        }
        val list = ArrayList<Long>(16)
        var here: ArrayList<Long>? = null
        for (key in candidates) {
            if (list.size >= 16) break
            if (Native.groundKind(Native.levelOf(key), Native.rowOf(key), Native.colOf(key)) != Native.MISSING) {
                (here ?: ArrayList<Long>().also { here = it }).add(key)
                continue
            }
            list.add(key)
        }
        here?.let { done -> synchronized(urgent) { for (key in done) urgent.remove(key) } }
        val restingNow = synchronized(urgent) { HashSet(resting.keys) }
        for (key in background) {
            if (list.size >= 16) break
            if (key in restingNow || key in list) continue
            if (Native.groundKind(Native.levelOf(key), Native.rowOf(key), Native.colOf(key)) != Native.MISSING) continue
            list.add(key)
        }
        val keys = list.toLongArray()
        val same = keys.contentEquals(sent)
        if (keys.isEmpty() || (same && now - sentAt < RESEND_MS) || (!same && !soon && now - sentAt < LEAST_MS)) {
            if (keys.isEmpty()) sent = keys
            return
        }
        synchronized(assembling) {
            for (i in keys.indices) {
                val w = wanted[i]
                val key = keys[i]
                w.level = Native.levelOf(key); w.row = Native.rowOf(key); w.col = Native.colOf(key)
                w.first = 0
                w.mask.fill(0)
                // Part of it here: only what is missing, the first 64 of those at most.
                val a = assembling[key] ?: continue
                var first = 0
                while (first < a.pieces && a.have[first]) first++
                var last = a.pieces - 1
                while (last > first && a.have[last]) last--
                if (first > 255) continue
                w.first = first
                if (last - first < 64) for (n in first..last) if (!a.have[n]) w.mask[(n - first) shr 3] = (w.mask[(n - first) shr 3].toInt() or (1 shl ((n - first) and 7))).toByte()
            }
        }
        if (link.want(openTag, wanted, keys.size)) {
            sent = keys
            sentAt = now
        }
    }

    /** The horizon (how far the last trim reached), kept with the store it is of. */
    private fun setHorizon(v: Double) {
        horizon = v
        if (!::prefs.isInitialized) return
        if (v.isFinite()) prefs.edit().putFloat(HORIZON, v.toFloat()).putLong(HORIZON_TAG, openTag).apply()
        else prefs.edit().remove(HORIZON).remove(HORIZON_TAG).apply()
    }

    private fun trimNow() {
        val limit = budget
        trimmedAt = SystemClock.elapsedRealtime()
        putsSinceTrim = 0
        if (limit <= 0 || openTag == 0L) return
        val c = centre() ?: return
        val freed = Native.groundTrim(limit, c[0], c[1], KEEP_FROM)
        // Only a trim that let something go says how far the budget reaches: one that freed nothing
        // must not lift the limit, or the ground just let go is asked for again.
        if (freed > 0) setHorizon(Native.groundHorizon())
        if (freed > 0) replan()
        if (freed > 0) android.util.Log.i("TrueHorizon", "ground: ${freed shr 20} MB let go, to stay within ${limit shr 20} MB")
    }

    private val statsOut = LongArray(13)
    private fun stats(): LongArray { Native.groundStats(statsOut); return statsOut }

    private fun describe(now: Long) {
        val s = stats()
        var perMinute = 0
        for (t in arrivals) if (t != 0L && now - t < 60_000) perMinute++
        if (perMinute == arrivals.size) perMinute = (arrivals.size * 60_000L / max(1L, now - arrivals.minOf { it })).toInt()
        val waiting = synchronized(urgent) { urgent.size } + background.size
        report = Report(openTag, panelState, panelFlags, panelBuilt, s.copyOf(8), s[8], s[10], perMinute, if (connected()) waiting else 0, bad.get())
    }

    private const val PIECE = 1024
    private const val MOST_PACKED = 131073
    private const val MOST_ASSEMBLING = 48
    private const val MOST_URGENT = 512
    private const val TICK_MS = 250L
    private const val PLAN_MS = 3000L
    private const val PLAN_EACH = 48
    private const val MOST_REACH = 200
    private const val URGENT_MS = 20_000L
    private const val REST_MS = 15_000L
    private const val RESEND_MS = 1000L
    private const val LEAST_MS = 250L
    /** Levels from this one up are never let go: all of North America's is some 60 MB. */
    private const val KEEP_FROM = 4
    const val DEFAULT_BUDGET = 2L shl 30
    private const val BUDGET = "budget"
    private const val TAG = "tag"
    private const val HORIZON = "horizon"
    private const val HORIZON_TAG = "horizonTag"
    private const val LAT = "lat"
    private const val LON = "lon"
}
