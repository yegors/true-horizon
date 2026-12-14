package org.truehorizon.app.data

import android.content.Context
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.truehorizon.app.link.Chunk
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.Outcome
import org.truehorizon.app.link.PackFetch
import org.truehorizon.app.link.PackKind
import org.truehorizon.app.link.PackState
import org.truehorizon.app.link.PanelLink
import org.truehorizon.app.link.Result
import java.io.File
import java.nio.ByteBuffer
import java.security.SecureRandom
import java.text.SimpleDateFormat
import java.util.Locale
import java.util.concurrent.Executors
import org.truehorizon.app.link.Pack as PackMessage

/**
 * Fetching the small packs from the paired panel: the airspace store, the approach pack and the
 * terrain store's runways and obstacles, from the panel's card to this phone over the panel's own
 * network (docs/systems/phone-link.md, "Packs"). On the ground they are fetched by themselves
 * when the panel's differ from the ones the app last fetched (`autoSync`), one at a time; the Data
 * page fetches one on its key too. They go from the owner's panel to the owner's phone and nowhere else: the licences of
 * what they are built from allow the owner's own use and no passing on.
 *
 * The panel decides. The app asks it to open a pack with a signed command, and the panel refuses
 * in flight. The panel signs for the file it then offers: its length and SHA-256, with a number
 * this app put in its request, so the offer is known to be the panel's and to be the answer to
 * this request. The file then comes in pieces, each checked as it arrives. When all have come the
 * whole file is read once more against the signed SHA-256, then looked at as any pack brought in
 * by hand is, and only then put in the place of the one the app had. A fetch that is broken off
 * keeps what came, and goes on from there the next time.
 *
 * Three threads meet here, and the disk belongs to one of them. The link's receiving thread, on
 * which the Flight messages arrive too, checks each piece and notes it in memory. The main thread
 * takes the keys. Neither reads or writes a file: every bit of that is sent to the one writer
 * thread (`worker`), in order, and done outside this object's lock.
 */
object PanelPacks {
    /** What the page draws. Made and changed on the main thread only. */
    private object Shown {
        var active by mutableStateOf<Pack?>(null)
        var progress by mutableStateOf<String?>(null)
        /** How much of a fetch broken off is waiting on this phone, in bytes, by pack: read from the disk by the writer thread, kept here for the page. */
        val waiting = mutableStateMapOf<Pack, Long>()
    }

    /** The pack being fetched, or null. */
    val active: Pack? get() = Shown.active
    /** The fetch under way, in plain words. */
    val progress: String? get() = Shown.progress

    /** Starting: the panel's offer is taken, and the writer thread is opening the file the pieces go into. */
    private enum class Phase { Idle, Opening, Preparing, Starting, Fetching, Checking }

    private val main = Handler(Looper.getMainLooper())
    /** The one thread that reads and writes the files of a fetch. What it is given, it does in order. */
    private val worker = Executors.newSingleThreadExecutor { Thread(it, "th-fetch") }
    private val random = SecureRandom()
    private lateinit var link: PanelLink
    private lateinit var context: Context

    // Everything below is guarded by `this`: the link's receiving thread, the main thread and the
    // writer thread all come here, and none of them touches a file while it holds the lock.
    private var phase = Phase.Idle
    private var pack: Pack? = null
    private var kind = -1
    private var fetch: PackFetch? = null
    /** Goes up each time a fetch starts or ends: what the writer thread was sent for an earlier one knows itself to be late. */
    private var run = 0
    /** The number in the last PackOpen (its `b`). The panel's signed offer must carry it back. */
    private var opener = 0
    private val message = PackMessage()
    private val chunk = Chunk()
    private val want = ByteArray(16)
    private var askedAt = 0L
    private var pieceAt = 0L
    private var openedAt = 0L
    /** The panel has answered the last PackOpen: what its Pack messages say from here on is about this fetch, not one before it. */
    private var answered = false
    private var saidAt = 0L
    private var again = 0
    // What it cost, for the log.
    private var startedAt = 0L
    private var requests = 0
    private var flightsAtStart = 0L
    private var kept = 0L
    private var quietSince = 0L
    private var unsigned = 0

    fun begin(app: Context, panelLink: PanelLink) {
        context = app.applicationContext
        link = panelLink
        link.onPack = ::onPack
        link.onChunk = ::onChunk
        link.onPass = ::onPass
        link.onStop = ::pause
        worker.execute { for (p in Pack.entries) if (fetched(p)) look(p) }
    }

    private fun kindOf(p: Pack): Int = when (p) {
        Pack.Airspace -> PackKind.Airspace
        Pack.Approaches -> PackKind.Approaches
        Pack.Runways -> PackKind.Runways
        Pack.Obstacles -> PackKind.Obstacles
        Pack.Terrain -> -1
    }

    /** What a pack is called in a sentence: "The approach pack was not fetched." */
    private fun named(p: Pack): String = when (p) {
        Pack.Airspace -> "airspace store"
        Pack.Approaches -> "approach pack"
        Pack.Runways -> "runway table"
        Pack.Obstacles -> "obstacle table"
        Pack.Terrain -> "terrain"
    }

    /** What a pack is, as a file is said to be one: "What the panel sent is not an approach pack." */
    private fun aNamed(p: Pack): String = (if (p == Pack.Airspace || p == Pack.Approaches || p == Pack.Obstacles) "an " else "a ") + named(p)

    /** True for the packs fetched whole from the panel. Its terrain is far larger: it comes a chunk at a time (link/GroundStream.kt). */
    fun fetched(p: Pack): Boolean = kindOf(p) >= 0

    private fun part(p: Pack) = File(Import.root(context), "fetch/${p.word}.part")
    private fun notes(p: Pack) = File(Import.root(context), "fetch/${p.word}.notes")

    /** How much of a fetch broken off is waiting on this phone, in bytes. 0 when there is none. Read while the page is drawn: it is what the writer thread last found, not a look at the disk. */
    fun waiting(p: Pack): Long = Shown.waiting[p] ?: 0L

    /** The writer thread: looks at what a fetch broken off left on the disk, for `waiting`. */
    private fun look(p: Pack) {
        val n = PackFetch.waiting(part(p), notes(p))
        main.post { Shown.waiting[p] = n }
    }

    // ---- What the panel has ----------------------------------------------------------------------
    /** The panel's newest word on one of its packs, or null when it has said nothing in the last ten seconds. */
    fun panelHas(p: Pack, into: PackMessage, scratch: ByteBuffer): Boolean {
        val k = kindOf(p)
        if (k < 0 || link.state != LinkState.Connected) return false
        val latest = link.packs[k]
        if (latest.at == 0L || link.now() - latest.at > 10000) return false
        latest.copy(scratch)
        into.read(scratch, 0)
        return true
    }

    /** The panel's pack in plain words: "1 MB, from 26 November 2026" (the day it takes effect), "13 MB, cycle 2612". */
    fun describe(m: PackMessage): String? {
        if (m.state == PackState.Absent || m.bytes == 0L) return null
        val size = PackFormat.amount(m.bytes)
        if (m.kind == PackKind.Airspace) {
            val from = day(m.effective) ?: return size
            return "$size, from $from"
        }
        if (m.kind == PackKind.Runways || m.kind == PackKind.Obstacles) return if (m.built.isNotEmpty()) "$size, built ${m.built}" else size
        return when {
            m.cycle.isNotEmpty() && m.edition.isNotEmpty() -> "$size, cycles ${m.cycle} and ${m.edition}"
            m.cycle.isNotEmpty() -> "$size, cycle ${m.cycle}"
            m.edition.isNotEmpty() -> "$size, edition ${m.edition}"
            else -> size
        }
    }

    /** A day the panel gives as the number yyyymmdd, as a person says it. */
    private fun day(yyyymmdd: Long): String? {
        if (yyyymmdd < 19000101) return null
        return try {
            val parsed = SimpleDateFormat("yyyyMMdd", Locale.US).apply { isLenient = false }.parse(yyyymmdd.toString()) ?: return null
            SimpleDateFormat("d MMMM yyyy", Locale.US).format(parsed)
        } catch (_: Exception) {
            null
        }
    }

    /** How far through: "600 of 1,397 KB", "3.4 of 12.0 MB". Finer than a pack's size is said, so it is seen to move. */
    private fun soFar(got: Long, whole: Long): String =
        if (whole < (4L shl 20)) String.format(Locale.US, "%,d of %,d KB", got shr 10, (whole + 1023) shr 10)
        else String.format(Locale.US, "%.1f of %.1f MB", got / 1048576.0, whole / 1048576.0)

    // ---- Fetched by themselves ----------------------------------------------------------------------
    /** The packs are fetched by themselves when the panel's differ from those the app last fetched. The Data page's switch. */
    var auto: Boolean
        get() = prefs().getBoolean(AUTO, true)
        set(v) { prefs().edit().putBoolean(AUTO, v).apply() }
    /** The fetch under way was started by `autoSync`: a refusal or a failure is noted in the log and not said. */
    private var autoRun = false
    /** The panel's description of the pack being fetched (`stamp`): kept when it is in place, so the same is not fetched again. */
    private var offered: String? = null
    private val triedAt = HashMap<Pack, Long>()
    private var autoAt = 0L
    private val autoMessage = PackMessage()
    private val autoScratch = ByteBuffer.allocate(PackMessage.SIZE).order(java.nio.ByteOrder.LITTLE_ENDIAN)

    private fun prefs() = context.getSharedPreferences("panel-packs", Context.MODE_PRIVATE)
    /** What the panel says of a pack, as one line: a file of the same length, cycles and dates is taken to be the same. */
    private fun stamp(m: PackMessage) = "${m.bytes}|${m.cycle}|${m.edition}|${m.built}|${m.effective}"

    /**
     * The receiving thread, when no fetch is under way: the first pack the panel has that differs
     * from the one last fetched, fetched. Not in the first seconds of a connection, not more than
     * once in two minutes for each pack (the panel refuses in flight, and the next try comes in
     * time), and never while the owner is bringing a pack in by hand.
     */
    private fun autoSync(t: Long) {
        if (!auto || link.state != LinkState.Connected || t - link.connectedAt < 4000 || t - autoAt < 2000) return
        autoAt = t
        val store = prefs()
        for (p in AUTO_ORDER) {
            if (!panelHas(p, autoMessage, autoScratch)) continue
            val m = autoMessage
            if (m.state != PackState.Present || m.bytes == 0L) continue
            if (store.getString(p.word, null) == stamp(m)) continue
            if (t - (triedAt[p] ?: -AUTO_AGAIN_MS) < AUTO_AGAIN_MS) continue
            triedAt[p] = t
            main.post { if (Shown.active == null && !Import.busy) start(p, true) }
            return
        }
    }

    // ---- The keys (main thread) ------------------------------------------------------------------
    fun start(p: Pack, automatic: Boolean = false) {
        val k = kindOf(p)
        if (k < 0 || Shown.active != null || Import.busy) return
        if (link.state != LinkState.Connected) {
            if (!automatic) Import.said("No panel connected.", true)
            return
        }
        synchronized(this) {
            autoRun = automatic
            // Buffers of its own: autoSync reads the panel's offers on the receiving thread with the others.
            val m = PackMessage()
            offered = if (panelHas(p, m, ByteBuffer.allocate(PackMessage.SIZE).order(java.nio.ByteOrder.LITTLE_ENDIAN))) stamp(m) else null
            run++
            pack = p
            kind = k
            fetch = null
            phase = Phase.Opening
            again = 0
            requests = 0
            unsigned = 0
            startedAt = link.now()
            flightsAtStart = link.flightCount
            // What the stream was like with no fetch, to set beside what it is like with one.
            val quiet = (startedAt - maxOf(quietSince, link.connectedAt)) / 1000
            android.util.Log.i("TrueHorizon", "fetch: ${p.word} asked for. Before it: ${link.flightsPerSecond} flight messages a second, longest wait ${link.worstFlightGapMs} ms in $quiet s")
            link.worstFlightGapMs = 0
            open(false)
        }
        Import.said(null, false)
        Shown.active = p
        Shown.progress = "Asking the panel for the ${named(p)}."
    }

    /** The Stop key. What has come is kept. */
    fun stop() {
        val p: Pack
        val have: Long
        synchronized(this) {
            p = pack ?: return
            if (phase == Phase.Checking) return  // All of it is here: let the check finish.
            have = fetch?.got ?: waiting(p)
            link.send(Cmd.PackClose, a = kind)
            idle()
        }
        over(if (have > 0) "Stopped. ${PackFormat.amount(have)} of the ${named(p)} is kept: Go on fetches the rest." else "Stopped.", false)
    }

    /**
     * Throws away what a fetch broken off left on this phone (the Remove key, when no fetch is
     * under way). With `say`, says so: when the pack itself was removed too, that is what is said.
     */
    fun forget(p: Pack, say: Boolean) {
        if (!fetched(p) || Shown.active != null) return
        val had = waiting(p) > 0
        Shown.waiting[p] = 0L
        worker.execute {
            part(p).delete()
            notes(p).delete()
            look(p)
        }
        if (had && say) Import.said("What was fetched of the ${named(p)} was thrown away.", false)
    }

    /** The link was stopped (the panel left): the fetch stops with it, and keeps what came. */
    private fun pause() {
        synchronized(this) {
            if (phase == Phase.Idle || phase == Phase.Checking) return
            idle()
        }
        over("The fetch stopped with the link. What came is kept.", true)
    }

    /**
     * The fetch is over, for now or for good. What it had open is closed by the writer thread,
     * after whatever pieces are still waiting to be written: nothing is written or synced here.
     */
    private fun idle() {
        val f = fetch
        val p = pack
        run++
        phase = Phase.Idle
        pack = null
        kind = -1
        fetch = null
        link.worstFlightGapMs = 0
        quietSince = link.now()
        if (p != null) worker.execute {
            f?.close()
            look(p)
        }
    }

    private fun over(words: String, failed: Boolean) {
        val quiet = failed && autoRun
        if (quiet) android.util.Log.i("TrueHorizon", "fetch: by itself, not done: $words")
        main.post {
            Shown.active = null
            Shown.progress = null
            if (!quiet) Import.said(words, failed)
        }
    }

    private fun say(words: String) {
        main.post { if (Shown.active != null) Shown.progress = words }
    }

    /**
     * Asks the panel to open the pack. With it goes a number made for this one request, which the
     * panel's signed offer must carry back: an offer recorded at another time carries another.
     * Its lowest bit asks the panel to read its file through afresh.
     */
    private fun open(afresh: Boolean) {
        answered = false
        openedAt = link.now()
        var number = random.nextInt() and -2
        if (number == 0) number = 2
        opener = number or (if (afresh) 1 else 0)
        link.send(Cmd.PackOpen, a = kind, b = opener)
    }

    private fun fail(words: String) {
        if (link.state == LinkState.Connected) link.send(Cmd.PackClose, a = kind)
        idle()
        over(words, true)
    }

    /**
     * What became of a command. True when it was one of this object's own, so nothing else need
     * say it. A refusal by the panel ends the fetch with the panel's own words; an answer that
     * never came does not, for the link asks again when it is back.
     */
    fun outcome(o: Outcome): Boolean {
        if (o.command != Cmd.PackOpen && o.command != Cmd.PackClose) return false
        synchronized(this) {
            if (o.command != Cmd.PackOpen || phase == Phase.Idle || phase == Phase.Checking) return true
            if (o.result == Result.Done) answered = true
            if (o.result == Result.Done || !o.heard || o.result == Result.BadSession) return true
            val p = pack ?: return true
            fail(when {
                o.result == Result.Unknown -> "This panel's firmware does not send packs."
                o.note.isNotEmpty() -> "The panel said: ${o.note}. The ${named(p)} was not fetched."
                else -> "The panel would not send the ${named(p)}."
            })
        }
        return true
    }

    // ---- The link's receiving thread ---------------------------------------------------------------
    // The Flight messages arrive on it: what is done here is done in memory and at once.
    private fun onPack(buffer: ByteBuffer, t: Long): Unit = synchronized(this) {
        if (phase == Phase.Idle || phase == Phase.Checking) return
        if ((buffer.get(12).toInt() and 0xff) != kind) return
        val m = message
        m.read(buffer, 0)
        val p = pack ?: return
        when (m.state) {
            PackState.Ready -> {
                if (phase == Phase.Starting) return
                // The offer: this file, of this length, with this hash. It is taken only when the
                // panel signed it, and signed it in answer to the request this app last made.
                if (m.tag == 0L || m.opener != (opener.toLong() and 0xffffffffL)) return
                if (!link.signedByPanel(buffer.array(), PackMessage.SIZE)) {
                    if (unsigned++ == 0) android.util.Log.i("TrueHorizon", "fetch: an offer of the ${p.word} that the panel did not sign was not taken")
                    return
                }
                val f = fetch
                if (f != null && f.tag == m.tag && f.bytes == m.bytes && m.hash.contentEquals(f.hash) && !f.failed) {
                    // The file this fetch is already on: it goes on.
                    if (phase != Phase.Fetching) {
                        phase = Phase.Fetching
                        pieceAt = t
                        ask(t)
                    }
                    return
                }
                // The writer thread opens the file the pieces go into, and reads what a fetch broken off left.
                phase = Phase.Starting
                fetch = null
                val mine = run
                val hash = m.hash.copyOf()
                val bytes = m.bytes
                val pieceBytes = m.chunkBytes
                worker.execute { take(p, f, hash, bytes, pieceBytes, mine) }
            }
            PackState.Preparing -> {
                if (phase != Phase.Starting) phase = Phase.Preparing
                if (t - saidAt >= 250) {
                    saidAt = t
                    say("The panel is getting the ${named(p)} ready. ${soFar(m.prepared, m.bytes)}")
                }
            }
            PackState.Stopped -> if (answered) fail(if (m.note.isNotEmpty()) "The panel stopped the fetch: ${m.note}. What came is kept." else "The panel stopped the fetch. What came is kept.")
            // Not open: the panel shut it while this phone was out of reach, or has started again. Opened again, it goes on.
            else -> if (phase != Phase.Starting && t - openedAt > REOPEN_MS) {
                phase = Phase.Opening
                open(false)
            }
        }
    }

    /** The writer thread: starts on the file the panel offered, or goes on with what was kept of it. */
    private fun take(p: Pack, before: PackFetch?, hash: ByteArray, bytes: Long, pieceBytes: Int, mine: Int) {
        before?.close()  // Another file's, or one that could not be written.
        val next = PackFetch(part(p), notes(p))
        var words: String? = null
        var resumed = false
        try {
            resumed = next.begin(hash, bytes, pieceBytes)
        } catch (e: PackFetch.NoRoom) {
            words = "Not enough room on this phone. The pack is ${PackFormat.amount(e.bytes)}."
        } catch (_: Exception) {
            words = "The ${named(p)} could not be kept on this phone."
        }
        val late = synchronized(this) {
            if (run != mine || phase != Phase.Starting) return@synchronized true
            if (words != null) {
                fail(words)
                return@synchronized true
            }
            val t = link.now()
            kept = next.got
            fetch = next
            phase = Phase.Fetching
            pieceAt = t
            if (resumed && kept > 0) android.util.Log.i("TrueHorizon", "fetch: ${p.word} goes on from $kept of $bytes bytes")
            if (next.complete) finish() else ask(t)
            false
        }
        if (late) next.close()
        look(p)
    }

    private fun onChunk(buffer: ByteBuffer, t: Long): Unit = synchronized(this) {
        if (phase != Phase.Fetching) return
        val f = fetch ?: return
        if ((buffer.get(8).toInt() and 0xff) != kind) return
        chunk.read(buffer, 0)
        if (f.take(chunk.tag, chunk.index, chunk.bytes, chunk.crc, chunk.data, 0) == PackFetch.Took.New) write(f)
        pieceAt = t
        if (f.complete) finish()
        else if (f.answered(chunk.index)) ask(t)
    }

    /** Sees to it that the writer thread writes what `f` has waiting. One errand at a time, however many pieces arrive meanwhile. */
    private fun write(f: PackFetch) {
        if (!f.writing.compareAndSet(false, true)) return
        worker.execute {
            try { f.write() } finally { f.writing.set(false) }
            if (f.pending) write(f)  // One came in as the last was being written.
        }
    }

    private fun onPass(t: Long): Unit = synchronized(this) {
        val p = pack ?: return autoSync(t)
        if (phase == Phase.Idle || phase == Phase.Checking) return
        if (link.state != LinkState.Connected) {
            if (t - saidAt >= 500) {
                saidAt = t
                say("The panel went quiet. The fetch goes on when it is back.")
            }
            return
        }
        val f = fetch
        if (f != null && f.failed) {
            fail("The ${named(p)} could not be written on this phone. What came before is kept.")
            return
        }
        if (phase == Phase.Fetching && f != null) {
            // Pieces lost on the way are asked for again; a panel that has stopped sending is asked to open the pack again.
            if (t - pieceAt >= ASK_AGAIN_MS && t - askedAt >= ASK_AGAIN_MS) ask(t)
            if (t - pieceAt >= REOPEN_MS && t - openedAt >= REOPEN_MS) open(false)
            if (t - saidAt >= 250) {
                saidAt = t
                say("Fetching the ${named(p)} from the panel. ${soFar(f.got, f.bytes)}")
            }
        } else if (phase == Phase.Opening && t - openedAt >= 3 * REOPEN_MS) open(false)
    }

    private fun ask(t: Long) {
        val f = fetch ?: return
        val first = f.request(want)
        if (first < 0) return
        link.fetch(kind, f.tag, first, want)
        askedAt = t
        requests++
    }

    // ---- The whole file, checked and put in place (the writer thread) -------------------------------
    private fun finish() {
        val f = fetch ?: return
        val p = pack ?: return
        val k = kind
        phase = Phase.Checking
        say("Checking the ${named(p)}.")
        // The longest wait for a Flight message while pieces came, apart from the wait while the file is checked.
        val whilePieces = link.worstFlightGapMs
        val described = offered
        worker.execute {
            val took = link.now() - startedAt
            var failed = false
            val words = try {
                check(f, p)
            } catch (e: NotUsed) {
                failed = true
                e.words
            } catch (_: Exception) {
                f.discard()
                failed = true
                "The ${named(p)} could not be put in place. Nothing was changed."
            }
            look(p)
            val onceMore = synchronized(this) {
                if (words == null && again++ == 0) {
                    // The pieces were each right and the whole is not the panel's file: the file changed
                    // under the fetch. Once more from the start, with the panel reading it afresh.
                    android.util.Log.i("TrueHorizon", "fetch: ${p.word} did not match the panel's hash; fetching it again")
                    phase = Phase.Opening
                    fetch = null
                    say("The ${named(p)} changed on the panel. Fetching it again.")
                    open(true)
                    return@synchronized true
                }
                link.send(Cmd.PackClose, a = k)
                val flights = link.flightCount - flightsAtStart
                android.util.Log.i("TrueHorizon", "fetch: ${p.word} ${f.bytes} bytes in $took ms, ${f.taken} pieces taken (${kept} bytes kept from before), " +
                    "${f.repeated} came twice, ${f.bad} failed their check, $requests requests; flight messages ${if (took > 0) flights * 1000 / took else 0} a second, " +
                    "longest wait $whilePieces ms while pieces came and ${link.worstFlightGapMs} ms to the end of the check, slowest write ${f.slowestWriteMs} ms and slowest save ${f.slowestSaveMs} ms, " +
                    "both off the receiving thread; ${words ?: "did not match twice"}")
                fetch = null  // Closed by its check: nothing is left for idle() to close.
                idle()
                false
            }
            if (onceMore) return@execute
            if (words != null && !failed && described != null) prefs().edit().putString(p.word, described).apply()
            if (words == null) over("The ${named(p)} did not match the panel's file. Nothing was changed.", true)
            else if (failed) over(words, true)
            else Import.took(words) { Shown.active = null; Shown.progress = null }
        }
    }

    private class NotUsed(val words: String) : Exception()

    /** The words for a pack now in place, or null when the file was not the one the panel described. Throws when it is that file and still cannot be used. */
    private fun check(f: PackFetch, p: Pack): String? {
        val from = part(p)
        val size = f.bytes
        if (!f.finish()) return null
        // The panel's own file, whole. It is still looked at as a file brought in by hand is.
        if (from.inputStream().use { PackFormat.kindOf(it) }.pack != p) {
            from.delete()
            throw NotUsed("What the panel sent is not ${aNamed(p)}. Nothing was changed.")
        }
        // And an airspace store to its own checksum, as the panel's reader holds it.
        if (p == Pack.Airspace && PackFormat.airspaceSeal(from) == PackFormat.Seal.Broken) {
            from.delete()
            throw NotUsed("The airspace store the panel sent does not match its own checksum. Nothing was changed.")
        }
        val to = Import.file(context, p)
        to.parentFile?.mkdirs()
        if (!from.renameTo(to)) {
            from.delete()
            throw IllegalStateException("could not be put in place")
        }
        return "${p.title} fetched from the panel: ${PackFormat.amount(size)}."
    }

    private const val AUTO = "auto"
    private const val AUTO_AGAIN_MS = 120_000L
    /** The order they are fetched in by themselves: what the pages read first, the larger last. */
    private val AUTO_ORDER = arrayOf(Pack.Runways, Pack.Airspace, Pack.Obstacles, Pack.Approaches)
    private const val ASK_AGAIN_MS = 250L
    private const val REOPEN_MS = 1500L
}
