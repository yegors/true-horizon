package org.truehorizon.app

import android.content.Intent
import android.os.Bundle
import android.view.SurfaceView
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import androidx.activity.ComponentActivity
import androidx.compose.ui.platform.ComposeView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import org.truehorizon.app.device.DeviceWatch
import org.truehorizon.app.gpu.Stage
import org.truehorizon.app.link.Pairing
import org.truehorizon.app.net.PanelWifi
import org.truehorizon.app.service.LinkService
import org.truehorizon.app.ui.Overlay

/**
 * The app's one screen: the flight display, drawn on the GPU, and over it the pages
 * (ui/Overlay.kt). The screen stays on and the system's bars stay away while it shows.
 */
class MainActivity : ComponentActivity() {
    private lateinit var stage: Stage
    private lateinit var display: FlightDisplay

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        android.util.Log.i("TrueHorizon", "start: created")
        Session.begin(this)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
        choose()
        // Back on the flight display puts the app away without closing it, so a stray swipe from the screen's
        // edge costs nothing: the display is there the moment the app is opened again. A page's own Back
        // (ui/Overlay.kt) comes before this one.
        onBackPressedDispatcher.addCallback(this, object : androidx.activity.OnBackPressedCallback(true) {
            override fun handleOnBackPressed() { moveTaskToBack(true) }
        })
        val surface = SurfaceView(this)
        val root = FrameLayout(this)
        root.addView(surface, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        setContentView(root)
        stage = Stage(surface, assets)
        display = FlightDisplay(stage, this)
        surface.setOnTouchListener { _, event -> display.touch(event) }
        // The pages are laid over the flight display. On the flight display there is nothing of theirs to
        // show, and building them holds this thread for a moment, so they are built once the display's
        // first pictures are on the screen: under its starting screen, which does not move and so does
        // not show the hold. The starting screen lifts only when they are in.
        val pages = {
            // The pages follow the phone's text size only a little way (to 1.1): their keys are laid out for a
            // cockpit's reach, and a word cut short on a key is worse than a word a little smaller than asked for.
            val view = ComposeView(this).apply {
                setContent {
                    val density = androidx.compose.ui.platform.LocalDensity.current
                    androidx.compose.runtime.CompositionLocalProvider(
                        androidx.compose.ui.platform.LocalDensity provides androidx.compose.ui.unit.Density(density.density, density.fontScale.coerceAtMost(1.1f)),
                    ) { Overlay() }
                }
            }
            view.viewTreeObserver.addOnPreDrawListener(object : android.view.ViewTreeObserver.OnPreDrawListener {
                override fun onPreDraw(): Boolean {
                    view.viewTreeObserver.removeOnPreDrawListener(this)
                    Session.pagesIn = true
                    android.util.Log.i("TrueHorizon", "start: pages built")
                    return true
                }
            })
            root.addView(view, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        }
        // Android's own starting screen is kept until the display's first pictures have really reached the
        // screen (the GPU takes a moment over its first), so the start is never an empty black screen:
        // the app's mark on the night colour, then the display's starting screen, then the display.
        var kept: android.window.SplashScreenView? = null
        var shown = false
        val lift = {
            shown = true
            kept?.let { v -> v.animate().alpha(0f).setDuration(180).withEndAction { v.remove() }.start() }
            kept = null
        }
        splashScreen.setOnExitAnimationListener { v -> if (shown) v.remove() else kept = v }
        root.postDelayed({ lift() }, 6000)
        if (Session.page == Page.Flight) { Session.pagesIn = false; stage.onFirstFrame = { lift(); root.post { pages() } } }
        else { stage.onFirstFrame = { lift() }; pages() }
    }

    /** What to show at the start. Asked for before anything is drawn, so the link is coming up while the display is built. */
    private fun choose() {
        // For pictures and tests, a start may ask for the timing figures and slow the display's easings:
        // am start ... --ez latency true --ef pace 0.1
        // Only a build made for testing takes them: any other app on the phone could send them too, and the
        // released app must never be pointed at a panel by anything but its owner's own touches.
        val testing = applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0
        if (testing) intent?.let {
            if (it.hasExtra("pace")) Session.pace = it.getFloatExtra("pace", 1f)
            if (it.hasExtra("latency")) Session.showLatency = it.getBooleanExtra("latency", false)
            // --ei words 1..7: the bar and the heads in states the panel's simulator cannot be put in (Session.wordsLook).
            Session.wordsLook = it.getIntExtra("words", 0)
            // A panel at an address of its own, with its pairing code: the replay tool on a computer
            // (tools/phone), reached from an emulator at 10.0.2.2. --es panel "TH1:..." --es address 10.0.2.2
            val code = it.getStringExtra("panel")?.let { text -> Pairing.parse(text) }
            if (code != null) { Session.connectPanel(code, null, it.getStringExtra("address") ?: Session.PANEL_ADDRESS); return }
        }
        // Back to the panel it was showing when it last ran; the first time, the pairing page.
        when (Session.lastSource()) {
            // A panel paired before is joined again, with nothing to touch.
            Source.Panel -> if (Session.pairing == null) Session.open(Page.Pair) else PanelWifi.resume()
            Source.None -> Session.open(Page.Pair)
        }
    }

    /**
     * There is only ever one of this screen (singleTask): opening the app again comes back to it. A test's
     * start that names a panel is acted on here when the app is already running. Like every start option,
     * only a build made for testing takes it.
     */
    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        if (applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE == 0) return
        if (intent.hasExtra("panel")) { setIntent(intent); choose() }
    }

    override fun onStart() { super.onStart(); DeviceWatch.start(this); LinkService.sync(this) }
    override fun onStop() { super.onStop(); DeviceWatch.stop() }
    override fun onResume() { super.onResume(); stage.start() }
    override fun onPause() { super.onPause(); stage.stop() }
    override fun onDestroy() { super.onDestroy(); display.destroy(); stage.destroy() }
}
