// The app's shared state (app/android/.../Session.kt), as much of it as the flight display reads,
// for a page. On a page the app has one source: the panel beside it, over the phone link. The
// app's other pages are Android's (Compose) and are not here: a key that would open one says so.
package org.truehorizon.app

import org.truehorizon.app.link.AlertDetail
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.Glide
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.Nav
import org.truehorizon.app.link.PanelLink
import org.truehorizon.app.link.Procedure
import org.truehorizon.app.link.Status
import org.truehorizon.app.link.Words
import java.nio.ByteBuffer
import java.nio.ByteOrder

enum class Page { Flight, Menu, DirectTo, Map, Approaches, Emergency, Settings, Pair }

enum class Source { None, Panel }

object Session {
    val link = PanelLink("Browser")
    var page = Page.Flight; private set
    private var pageOpenedAt = 0L
    var source = Source.None; private set
    var linkState = LinkState.Off; private set

    val flight = Flight()
    val nav = Nav()
    val glide = Glide()
    val status = Status()
    val alert = AlertDetail()
    val procedure = Procedure()
    val words = Words()
    var haveWords = false; private set
    var haveFlight = false; private set
    var haveNav = false; private set
    var haveGlide = false; private set
    // The page's panel is in the page: it draws every step, refuses nothing unheard and is this app's own version.
    const val FLIGHT_LIMIT_MS = 1500
    val frameStale get() = false
    val refusedSerial get() = 0
    val otherVersion get() = 0
    var haveStatus = false; private set

    var mapBeside = 0f
    var starts = 0
    var slotX = 0f
    var slotY = 0f
    var slotW = 0f
    var slotH = 0f
    var pace = 1f
    var pagesIn = true
    var showLatency = false
    var quality = 2
    var pictureHeld = 0
    var nightDisplay = false
    var terrainSerial = 0; private set

    /** Told when a key would open one of the app's own pages, which are Android's and not on the page. */
    var onAppPage: ((Page) -> Unit)? = null

    private val scratch = ByteBuffer.allocate(1024).order(ByteOrder.LITTLE_ENDIAN)
    private var seenFlight = 0; private var seenNav = 0; private var seenGlide = 0
    private var seenStatus = 0; private var seenAlert = 0; private var seenProcedure = 0; private var seenWords = 0

    /** Talks to the panel beside it, paired with `secret` (the panel's pairing code). */
    fun connect(secret: ByteArray) {
        haveFlight = false; haveNav = false; haveStatus = false; haveWords = false; haveGlide = false
        starts++
        source = Source.Panel
        link.start(secret)
    }

    /** The panel's terrain region changed: the outside view reads it again. */
    fun terrainChanged() { terrainSerial++ }

    fun open(p: Page) {
        if (p != Page.Flight) { onAppPage?.invoke(p); return }
        page = p
        pageOpenedAt = link.now()
    }

    fun pageArmed(): Boolean = link.now() - pageOpenedAt >= 250

    fun buzz() {}

    fun send(command: Int, a: Int = 0, b: Int = 0, x: Float = Float.NaN, y: Float = Float.NaN,
             latitude: Double = Double.NaN, longitude: Double = Double.NaN, text: String = "") {
        link.send(command, a, b, x, y, latitude, longitude, text)
    }

    /** The pages' copies of the messages, four times a second as on the phone. */
    fun refresh() {
        linkState = link.state
        fun take(latest: org.truehorizon.app.link.Latest, seen: Int, read: (ByteBuffer) -> Unit): Int {
            val s = latest.serial
            if (s != seen) { latest.copy(scratch); read(scratch) }
            return s
        }
        seenFlight = take(link.flight, seenFlight) { flight.read(it, 0); haveFlight = true }
        seenNav = take(link.nav, seenNav) { nav.read(it, 0); haveNav = true }
        seenGlide = take(link.glide, seenGlide) { glide.read(it, 0); haveGlide = true }
        seenStatus = take(link.status, seenStatus) { status.read(it, 0); haveStatus = true }
        seenAlert = take(link.alert, seenAlert) { alert.read(it, 0) }
        seenProcedure = take(link.procedure, seenProcedure) { procedure.read(it, 0) }
        seenWords = take(link.words, seenWords) { words.read(it, 0); haveWords = true }
    }
}
