// The app's flight display on a page, beside the panel's program. The page calls
// trueHorizonApp.start(host) once the panel's program and Filament are loaded; see web/README.md.
package org.truehorizon.web

import android.content.Context
import android.content.res.AssetManager
import android.content.res.Resources
import android.util.DisplayMetrics
import android.view.Choreographer
import android.view.MotionEvent
import android.view.SurfaceView
import com.google.android.filament.Filament
import kotlinx.browser.window
import org.khronos.webgl.Int8Array
import org.khronos.webgl.Uint8Array
import org.khronos.webgl.get
import org.truehorizon.app.FlightDisplay
import org.truehorizon.app.Session
import org.truehorizon.app.gpu.Stage
import org.truehorizon.app.link.Datagrams
import org.truehorizon.app.link.Pairing
import org.truehorizon.app.nat.Native
import org.truehorizon.web.jvm.Threads

fun main() {
    val api: dynamic = js("({})")
    api.start = { host: dynamic -> start(host) }
    window.asDynamic().trueHorizonApp = api
}

/**
 * `host`: `program` the panel's program (site/runtime.js), `canvas` the app's canvas, `assets` the
 * app's assets the display reads (name to Uint8Array), `density` pixels to one of the app's dp,
 * and `onAppPage(name)`, told when a key would open one of the app's own pages.
 */
private fun start(host: dynamic): dynamic {
    Filament.canvas = host.canvas
    val files = HashMap<String, ByteArray>()
    for (name in js("Object").keys(host.assets) as Array<String>) {
        val u = host.assets[name].unsafeCast<Uint8Array>()
        files[name] = Int8Array(u.buffer, u.byteOffset, u.length).unsafeCast<ByteArray>()
    }
    val density = (host.density as Number).toFloat()
    val context = Context(Resources(DisplayMetrics(density)), AssetManager(files))
    val surface = SurfaceView(context)
    surface.resize(host.canvas.width as Int, host.canvas.height as Int)

    // The phone link: what the app sends goes into the panel's program as a datagram from the phone, and
    // what the panel answers or has due comes back the same way.
    Native.program = host.program
    val panel: dynamic = host.program.panel
    val inbox = ArrayDeque<ByteArray>()
    fun memory(): Uint8Array = Uint8Array(host.program.memory.buffer.unsafeCast<org.khronos.webgl.ArrayBuffer>())
    fun fromPanel(n: Int): ByteArray {
        val at = panel.phoneOutBuffer() as Int
        val out = ByteArray(n)
        out.unsafeCast<Int8Array>().set(Int8Array(host.program.memory.buffer, at, n))
        return out
    }
    Session.link.wire = object : Datagrams {
        override fun send(bytes: ByteArray, n: Int) {
            val at = panel.phoneInBuffer() as Int
            val from = bytes.unsafeCast<Int8Array>()
            memory().set(Uint8Array(from.buffer, from.byteOffset, n).unsafeCast<Array<Byte>>(), at)
            val reply = panel.phoneReceive(n) as Int
            if (reply > 0) inbox.addLast(fromPanel(reply))
        }
        override fun receive(into: ByteArray): Int {
            val waiting = inbox.removeFirstOrNull()
            val bytes = waiting ?: run {
                val n = panel.phoneNext() as Int
                if (n <= 0) return 0
                fromPanel(n)
            }
            bytes.copyInto(into)
            return bytes.size
        }
    }
    val code = run {
        val at = panel.phonePairing() as Int
        val m = memory()
        var end = at
        while (m[end].toInt() != 0) end++
        Int8Array(m.buffer, at, end - at).unsafeCast<ByteArray>().decodeToString()
    }
    Session.onAppPage = { page -> host.onAppPage(page.name) }
    Session.connect(Pairing.parse(code)?.secret ?: ByteArray(16))

    val stage = Stage(surface, context.assets)
    val display = FlightDisplay(stage, context)

    // Each frame, before the stage's: the link, the pages' copies four times a second, and a few
    // milliseconds for the terrain's workers.
    var refreshedAt = 0L
    val chores = object : Choreographer.FrameCallback {
        override fun doFrame(frameTimeNanos: Long) {
            Choreographer.getInstance().postFrameCallback(this)
            Session.link.pump()
            val now = Session.link.now()
            if (now - refreshedAt >= 250) { refreshedAt = now; Session.refresh() }
            Threads.pump(5.0)
        }
    }
    Choreographer.getInstance().postFrameCallback(chores)
    stage.start()

    val app: dynamic = js("({})")
    app.resize = { w: Int, h: Int -> surface.resize(w, h) }
    app.terrainChanged = { Session.terrainChanged() }
    // A finger: `action` as Android's (0 down, 1 up, 2 move, 5 another down, 6 another up), the
    // pointers' ids and places in the canvas's pixels, and which pointer the action is of.
    app.touch = { action: Int, ids: Array<Int>, xs: Array<Double>, ys: Array<Double>, index: Int ->
        val e = MotionEvent(action, FloatArray(xs.size) { xs[it].toFloat() }, FloatArray(ys.size) { ys[it].toFloat() },
            IntArray(ids.size) { ids[it] }, index, Session.link.now())
        display.touch(e)
    }
    app.state = { Session.link.state.name }
    // Off the screen the app draws nothing; the link goes on.
    app.pause = { paused: Boolean -> if (paused) stage.stop() else stage.start() }
    // For the page's checks (web/smoke.js and the stills): how the link stands.
    app.link = {
        val l = Session.link
        val o: dynamic = js("({})")
        o.state = l.state.name; o.flights = l.flight.serial; o.perSecond = l.flightsPerSecond; o.words = l.words.serial
        o.refused = l.refused; o.page = Session.linkState.name; o.haveWords = Session.haveWords
        o.frames = stage.frames.toDouble(); o.skipped = stage.skipped.toDouble(); o.scenes = stage.sceneFrames.toDouble(); o.workMs = stage.workMs
        o
    }
    return app
}
