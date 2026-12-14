package org.truehorizon.app

import android.content.Context
import android.net.Network
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.truehorizon.app.link.AlertDetail
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.Glide
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.Nav
import org.truehorizon.app.link.Pairing
import org.truehorizon.app.link.GroundStream
import org.truehorizon.app.link.PanelLink
import org.truehorizon.app.link.Procedure
import org.truehorizon.app.link.Result
import org.truehorizon.app.link.Status
import org.truehorizon.app.link.Wire
import org.truehorizon.app.link.Words
import org.truehorizon.app.link.WordsFlag
import org.truehorizon.app.link.BarLeft
import org.truehorizon.app.link.BarRight
import org.truehorizon.app.link.Tone
import org.truehorizon.app.data.Import
import org.truehorizon.app.data.PanelPacks
import org.truehorizon.app.service.LinkService
import java.net.InetAddress
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.Executors

/** The full-screen pages over the flight display. `Flight` is the display itself. */
enum class Page { Flight, Menu, DirectTo, Map, Approaches, Emergency, Settings, Pair }

/**
 * Where the display's data comes from. The app has no simulator of its own: it only ever shows a
 * panel, and when that panel flies its own simulator, the panel says so (SIM on the display).
 */
enum class Source {
    /** Nothing yet: the app is not linked to a panel. */
    None,
    /** A panel, over its Wi-Fi network. */
    Panel,
}

/**
 * The app's one shared state: the link to the panel, what the pages show, and what the pilot has
 * chosen. The pages read `tick` and then the messages below; they are refreshed four times a second
 * on the main thread. The flight display reads the link itself, every frame.
 */
object Session {
    lateinit var context: Context; private set
    val link = PanelLink(Build.MODEL.take(23))

    var page by mutableStateOf(Page.Flight); private set
    /** When the page was opened (ms since start): a page ignores touches for its first 250 ms. */
    var pageOpenedAt = 0L; private set
    var source by mutableStateOf(Source.None); private set
    var linkState by mutableStateOf(LinkState.Off); private set
    /** Goes up each time the messages below are refreshed. Read it in a page to redraw with them. */
    var tick by mutableIntStateOf(0); private set
    /** A short plain sentence to show for a few seconds, such as why the panel refused a command. */
    var notice by mutableStateOf<String?>(null); private set
    private var noticeAt = 0L

    // The newest of each message, for the pages (main thread only).
    val flight = Flight()
    val nav = Nav()
    val glide = Glide()
    val status = Status()
    val alert = AlertDetail()
    val procedure = Procedure()
    /** The panel's own words for its cards, its bar and its start-up, ready to draw. */
    val words = Words()
    var haveWords = false; private set
    /**
     * For looking at the drawing only, and only a build made for testing can set it (MainActivity.choose): the
     * bar's words as the panel writes them in states its simulator cannot be put in. 1 the panel starting,
     * 2 started with something to look at, 3 the plate's words after a missed approach, 4 at the minimums;
     * the targets' heads: 5 all three set, 6 a leg followed and a mode lost, 7 nothing set. The sentences are examples of the kind and length the panel writes, not
     * its exact words.
     */
    var wordsLook = 0
    private fun lookAtWords() {
        val k = words
        when (wordsLook) {
            1, 2 -> {
                val ready = wordsLook == 2
                k.flags = k.flags or WordsFlag.Boot or (if (ready) WordsFlag.BootReady else 0)
                k.bootHeadline = if (ready) "CHECK SYSTEMS" else "ALIGNING ATTITUDE"
                k.bootHint = if (ready) "Pod, Pitot" else "Hold the aircraft still"
                k.bootTone = if (ready) Tone.Amber else Tone.Ice
                val states = if (ready) byteArrayOf(2, 2, 2, 2, 4, 2, 5, 2, 2) else byteArrayOf(2, 2, 1, 3, 1, 0, 0, 0, 0)
                states.copyInto(k.bootChecks)
            }
            3 -> {
                k.barLeft = BarLeft.MissedText; k.barRight = BarRight.Nothing; k.barTitleTone = Tone.Amber
                k.barText = "Climb to 3000 then climbing left turn to 5000 direct SEA VORTAC and hold, continue climb-in-hold to 5000"
            }
            5, 6, 7 -> {
                fun head(h: org.truehorizon.app.link.Head, label: String, value: String, labelTone: Int, valueTone: Int) {
                    h.label = label; h.value = value; h.labelTone = labelTone; h.valueTone = valueTone
                }
                head(k.speedHead[0], "SPD", if (wordsLook == 7) "" else "105", Tone.Dim, Tone.Reaching)
                if (wordsLook == 6) head(k.headingHead[0], "NAV", "221°", Tone.Magenta, Tone.Magenta)
                else head(k.headingHead[0], "HDG", if (wordsLook == 7) "" else "270°", Tone.Dim, Tone.Reaching)
                head(k.altitudeHead[0], "ALT", if (wordsLook == 7) "" else "4,500", if (wordsLook == 6) Tone.Flashing else Tone.Dim, Tone.Reaching)
            }
            4 -> {
                k.barLeft = BarLeft.Step; k.barRight = BarRight.Minimums; k.flags = k.flags or WordsFlag.MinimumsNew
                k.barTitle = "RW14R"; k.barTitleTone = Tone.Magenta; k.barWhere = "0.8 NM · 135°"; k.barWhereTone = Tone.Dim
                k.barHead = "MINIMUMS"; k.barHeadTone = Tone.Amber; k.barLine = "LPV 263 ft · runway in sight, or go around"; k.barLineTone = Tone.Ink
            }
        }
    }
    /**
     * True while a message of each kind is held from the connection that is up now, and is not too
     * old to be what the panel says now. Each is false again when the link leaves Connected, when
     * the panel begins a new session, and when the kind has not come for about three of the
     * periods the panel sends it at (the limits below). `haveFlight` has no limit of age: `ready()`
     * and the flight display hold the Flight message to [FLIGHT_LIMIT_MS] themselves. Set in
     * `refresh()`, four times a second, for the pages. (`haveWords` is with `words`, above.)
     */
    var haveFlight = false; private set
    var haveNav = false; private set
    var haveStatus = false; private set
    var haveGlide = false; private set
    var haveProcedure = false; private set
    /** The AlertDetail message: the alert's second line. */
    var haveAlert = false; private set
    /** The Path message, which the flight display reads from the link itself. */
    var havePath = false; private set

    /**
     * How long ago the newest Flight message arrived, ms; -1 with none held. From any thread, and
     * exact at the moment it is read (not as of the last refresh).
     */
    val flightAgeMs: Long get() = link.flightAgeMs()
    /** True while a Flight message is held and is younger than [FLIGHT_LIMIT_MS]: the readings in it may be shown as now. */
    val flightFresh: Boolean get() = link.flightAgeMs().let { it >= 0 && it < FLIGHT_LIMIT_MS }

    /**
     * How old the panel's last drawn frame is, ms; -1 with no Flight message held. The panel's radio
     * reads bank, pitch, turn rate and load anew for each Flight message; every other reading in it
     * is the copy its drawing loop left at its last frame. From any thread.
     */
    val frameAgeMs: Long get() = link.frameAgeMs()
    /**
     * True when the panel's drawing loop has stalled: its last frame is older than
     * [FRAME_LIMIT_MS]. The attitude in the Flight message is still fresh then, and nothing else in
     * it is. False with no message held.
     */
    val frameStale: Boolean get() = link.frameAgeMs() > FRAME_LIMIT_MS

    /**
     * Goes up each time a command was not carried out: the panel refused it, never answered, or
     * there was no panel to ask. `refusedCommand` is which (a link.Cmd), written before the count
     * moves. Whoever shows a target as asked for, ahead of the panel's word, takes it back when
     * this moves. From any thread.
     */
    val refusedSerial: Int get() = refusedCount.get()
    @Volatile var refusedCommand = 0; private set
    private val refusedCount = java.util.concurrent.atomic.AtomicInteger()

    /**
     * The version of the link's messages the panel speaks, while it is not this app's: the two
     * cannot talk until the older one is updated. 0 when they are the same, when nothing has been
     * heard, and again as soon as a message this app can read arrives.
     */
    var otherVersion by mutableIntStateOf(0); private set

    /** The panel this phone is paired with, if any. Kept between runs. */
    var pairing: Pairing? = null; private set

    // What the pilot has chosen, kept between runs.
    /** The share of the screen's width, at its right, that the map takes beside the flight display. 0 on a phone. */
    @Volatile var mapBeside = 0f
    /** Counts each start of a source: the flight display begins again from its quiet start. */
    @Volatile var starts = 0
    /**
     * Where an open page keeps room for the small flight display, in the screen's pixels; no width, no room.
     * The page only keeps the place: the flight display's own loop draws in it, at its own rate.
     */
    @Volatile var slotX = 0f
    @Volatile var slotY = 0f
    @Volatile var slotW = 0f
    @Volatile var slotH = 0f
    @Volatile var slotOwner: Any? = null
    /** For looking at the display's easings in a test: they run this many times their speed (am start --ef pace 0.1). */
    @Volatile var pace = 1f
    /** False while the pages are still being built at the start; the starting screen waits for them. */
    @Volatile var pagesIn = true
    var showLatency by mutableStateOf(false)
    /** 0 saves the battery, 1 is balanced, 2 is the sharpest. */
    var quality by mutableIntStateOf(2)
    /** Why the picture is drawn lighter than chosen just now: 0 it is not, 1 the phone is hot, 2 its GPU cannot keep up. */
    var pictureHeld by mutableIntStateOf(0)
    var nightDisplay by mutableStateOf(false)
    /** Goes up when the terrain the outside view should draw has changed: a region, another store from the panel, its runways or obstacles. */
    // Bumped from the main thread and the ground's: one bump must never undo another.
    private val terrainCount = java.util.concurrent.atomic.AtomicInteger()
    val terrainSerial: Int get() = terrainCount.get()

    private val main = Handler(Looper.getMainLooper())
    private val scratch = ByteBuffer.allocate(1024).order(ByteOrder.LITTLE_ENDIAN)
    private var seenFlight = 0; private var seenNav = 0; private var seenGlide = 0
    private var seenStatus = 0; private var seenAlert = 0; private var seenProcedure = 0; private var seenWords = 0
    private var vibrator: Vibrator? = null
    const val PANEL_ADDRESS = "192.168.5.1"

    /** A Flight message older than this is not shown: the panel sends 50 a second. The pages and the flight display share it. */
    const val FLIGHT_LIMIT_MS = 1500
    /** The panel's last drawn frame older than this is a stalled drawing loop (`frameStale`). */
    const val FRAME_LIMIT_MS = PanelLink.FRAME_LIMIT_MS
    // The oldest each slower message may be and still be what the panel says: about three of the
    // periods the panel sends it at (firmware/panel/PhoneLink.h, the send schedule). Nav, Path,
    // AlertDetail and Words go every 500 ms, the last three at once on a change as well; Glide and
    // Status every second; Procedure every second while it has steps and every four with none.
    const val NAV_LIMIT_MS = 1500L
    const val PATH_LIMIT_MS = 1500L
    const val ALERT_LIMIT_MS = 1500L
    const val WORDS_LIMIT_MS = 1500L
    const val GLIDE_LIMIT_MS = 3000L
    const val STATUS_LIMIT_MS = 3000L
    const val PROCEDURE_LIMIT_MS = 3000L
    const val PROCEDURE_EMPTY_LIMIT_MS = 12000L

    fun begin(app: Context) {
        if (::context.isInitialized) return
        org.truehorizon.app.diag.ExitLog.begin(app)
        context = app.applicationContext
        vibrator = (context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager)?.defaultVibrator
        val prefs = prefs()
        pairing = prefs.getString("pairing", null)?.let { Pairing.parse(it) }
        showLatency = prefs.getBoolean("latency", false)
        quality = prefs.getInt("quality", 2)
        nightDisplay = prefs.getBoolean("night", false)
        Import.onRegion = { terrainCount.incrementAndGet() }
        // ---- The link helper's block: packs fetched from the panel, and a panel of another version --
        // A panel whose firmware speaks another version of the link cannot be talked to. Said once.
        link.onOtherVersion = { main.post { say("This app and the panel's firmware are different versions. Update the older one.") } }
        // The packs' own commands (data/PanelPacks.kt) are answered on the Data page, in its own words, and not as a notice.
        PanelPacks.begin(context, link)
        // The ground, a chunk at a time from the panel's own store, kept on this phone (link/GroundStream.kt).
        GroundStream.onStore = { terrainCount.incrementAndGet() }
        GroundStream.begin(context, link)
        val groundReader = java.util.concurrent.Executors.newSingleThreadExecutor { Thread(it, "th-ground-read").apply { priority = Thread.NORM_PRIORITY - 1 } }
        org.truehorizon.app.world.GroundHooks.want = GroundStream::want
        org.truehorizon.app.world.GroundHooks.reader = { job -> groundReader.execute(job) }
        link.onOutcome = { o ->
            if (o.result != Result.Done) {
                // Kept, and not only said: the flight display takes back what it showed as asked for.
                refusedCommand = o.command
                refusedCount.incrementAndGet()
            }
            if (!PanelPacks.outcome(o) && o.result != Result.Done) main.post { say(if (o.note.isNotEmpty()) o.note else "The panel did not do that") }
        }
        // ---- End of the link helper's block ------------------------------------------------------
        main.post(object : Runnable {
            override fun run() {
                refresh()
                main.postDelayed(this, 250)
            }
        })
    }

    private fun prefs() = context.getSharedPreferences("true-horizon", Context.MODE_PRIVATE)

    fun keep() {
        prefs().edit().putString("pairing", pairing?.text()).putBoolean("latency", showLatency).putInt("quality", quality)
            .putBoolean("night", nightDisplay)
            .putString("source", source.name).apply()
    }

    /** What the app was showing when it last ran: it returns to it. */
    fun lastSource(): Source = try { Source.valueOf(prefs().getString("source", "None")!!) } catch (_: Exception) { Source.None }

    /** The pages the open one was reached through, the newest last. Empty on the flight display. */
    private val trail = ArrayList<Page>()
    /** Where the open page was opened from: its X and the phone's Back both return there. */
    val cameFrom: Page get() = trail.lastOrNull() ?: Page.Flight
    /** The section of Settings on show, so coming back to Settings from a page it opened (Pair) finds it as it was left. */
    var settingsSection = 0

    /**
     * Opens a page and remembers where from. Opening a page that is already on the way back is
     * going back to it; opening the page that is open only starts its touch guard again, for a
     * page that has swapped its whole body.
     */
    fun open(p: Page) {
        when {
            p == Page.Flight -> trail.clear()
            p == page -> { }
            p in trail -> while (trail.isNotEmpty() && trail.removeAt(trail.size - 1) != p) { }
            else -> {
                trail.add(page)
                // Opened afresh, Settings starts at its first section.
                if (p == Page.Settings) settingsSection = 0
            }
        }
        page = p
        pageOpenedAt = link.now()
    }

    /** Back to where the open page was opened from. */
    fun back() = open(cameFrom)

    /** True once a page has been open long enough for a touch on it to be meant. */
    fun pageArmed(): Boolean = link.now() - pageOpenedAt >= 250

    fun say(words: String) {
        notice = words
        noticeAt = link.now()
    }

    /** A short buzz: a control was touched. */
    fun buzz() {
        try { vibrator?.vibrate(VibrationEffect.createOneShot(12, 120)) } catch (_: Exception) { }
    }

    /** Sends a command (link.Cmd) to the panel, with the touch's buzz. The display changes when the panel has done it. */
    fun send(command: Int, a: Int = 0, b: Int = 0, x: Float = Float.NaN, y: Float = Float.NaN,
             latitude: Double = Double.NaN, longitude: Double = Double.NaN, text: String = "") {
        buzz()
        link.send(command, a, b, x, y, latitude, longitude, text)
    }

    private fun refresh() {
        linkState = link.state
        otherVersion = if (linkState == LinkState.Off) 0 else link.panelVersion
        val now = link.now()
        val up = linkState == LinkState.Connected
        fun take(latest: org.truehorizon.app.link.Latest, seen: Int, read: (ByteBuffer) -> Unit): Int {
            val s = latest.serial
            if (s != seen) { latest.copy(scratch); read(scratch) }
            return s
        }
        // Held: one has arrived since the link last forgot its messages (its `at` is 0 from then until
        // the next) and since this app last changed its source, the link is up, and it is not older than `limit`.
        fun held(latest: org.truehorizon.app.link.Latest, limit: Long): Boolean {
            val at = latest.at
            return up && at != 0L && at > forgotAt && now - at <= limit
        }
        // A message the link has forgotten is read here too, emptied: a page that reads one without
        // asking whether it is held finds nothing in it, and never what the last connection said.
        seenFlight = take(link.flight, seenFlight) { flight.read(it, 0) }
        seenNav = take(link.nav, seenNav) { nav.read(it, 0) }
        seenGlide = take(link.glide, seenGlide) { glide.read(it, 0) }
        seenStatus = take(link.status, seenStatus) { status.read(it, 0) }
        seenAlert = take(link.alert, seenAlert) { alert.read(it, 0) }
        seenProcedure = take(link.procedure, seenProcedure) { procedure.read(it, 0) }
        seenWords = take(link.words, seenWords) { words.read(it, 0) }
        haveFlight = held(link.flight, Long.MAX_VALUE)
        haveNav = held(link.nav, NAV_LIMIT_MS)
        haveGlide = held(link.glide, GLIDE_LIMIT_MS)
        haveStatus = held(link.status, STATUS_LIMIT_MS)
        haveAlert = held(link.alert, ALERT_LIMIT_MS)
        haveProcedure = held(link.procedure, if (procedure.count > 0) PROCEDURE_LIMIT_MS else PROCEDURE_EMPTY_LIMIT_MS)
        haveWords = held(link.words, WORDS_LIMIT_MS)
        havePath = held(link.path, PATH_LIMIT_MS)
        if (wordsLook != 0 && haveWords) lookAtWords()
        if (notice != null && link.now() - noticeAt > 4000) notice = null
        tick++
    }

    // ---- Sources -----------------------------------------------------------------------------
    private fun forgetMessages() {
        haveFlight = false; haveNav = false; haveStatus = false; haveWords = false
        haveGlide = false; haveProcedure = false; haveAlert = false; havePath = false
        // The link is stopped a moment later, on its own thread, and forgets its messages then.
        // Until it has, nothing that arrived before now counts as held.
        forgotAt = link.now()
        starts++
    }
    private var forgotAt = 0L

    /**
     * Changes of source run on one thread, one after another in the order they were asked for.
     * Each first stops the link, then starts what was asked, unless a newer change has been asked
     * for since: a start and a stop asked for quickly never run at once.
     */
    private val sources = Executors.newSingleThreadExecutor { Thread(it, "th-source") }
    @Volatile private var sourceSerial = 0

    private fun change(start: (() -> Unit)?) {
        val serial = ++sourceSerial
        sources.execute {
            link.stop()
            if (start == null || serial != sourceSerial) return@execute
            try {
                start()
            } catch (e: Exception) {
                // A pack or the socket refused: say so, and leave the app running.
                android.util.Log.w("TrueHorizon", "source: could not start", e)
                main.post { say("The link to the panel could not start") }
            }
        }
    }

    /** Leaves the panel. */
    fun stop() {
        change(null)
        source = Source.None
        forgetMessages()
        keep()
        LinkService.sync(context)
    }

    /** Talks to the paired panel over `network` (the panel's own Wi-Fi), or over whatever the phone has when null. */
    fun connectPanel(p: Pairing, network: Network?, address: String = PANEL_ADDRESS) {
        forgetMessages()
        pairing = p
        source = Source.Panel
        keep()
        change {
            // The owner's own data: its terrain for the outside view, and its airspace and approaches
            // for the pages that read them.
            if (Import.loadAll()) terrainCount.incrementAndGet()
            link.start(InetAddress.getByName(address), Wire.PORT, p.secret, network)
        }
        LinkService.sync(context)
    }

    /** Forgets the paired panel. The panel's own Forget key does the other half. */
    fun forgetPanel() {
        if (source == Source.Panel) stop()
        pairing = null
        keep()
    }
}
