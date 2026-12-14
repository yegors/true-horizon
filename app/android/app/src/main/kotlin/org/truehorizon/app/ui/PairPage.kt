package org.truehorizon.app.ui

import android.Manifest
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.SystemClock
import android.provider.Settings
import android.util.Size
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.Preview
import androidx.camera.core.resolutionselector.ResolutionSelector
import androidx.camera.core.resolutionselector.ResolutionStrategy
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.zIndex
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import org.truehorizon.app.Page
import org.truehorizon.app.Session
import org.truehorizon.app.Source
import org.truehorizon.app.link.LinkState
import org.truehorizon.app.link.Pairing
import org.truehorizon.app.net.PanelWifi
import org.truehorizon.app.net.WifiState
import org.truehorizon.app.scan.CodeReader
import org.truehorizon.app.service.LinkService
import java.util.concurrent.Executors

/**
 * Pairing with a panel, and the paired panel's state.
 *
 *   No panel yet    the camera reads the code on the panel's Phone page, and the phone joins.
 *   By hand         the three things written under the code, typed on the page's own keys.
 *   A panel         its name, one steady line of state, and the keys Connect, Scan a new code
 *                   and Forget this panel, a column of cells at the right.
 *
 * The app has no simulator of its own: it is used linked to a panel.
 *
 * The page says Connected only when the panel is answering (Session.linkState).
 */
@Composable
fun PairPage() {
    val context = LocalContext.current
    Session.tick  // Drawn again four times a second: the pairing and the link's state are read as they are.
    var view by remember { mutableStateOf(View.Main) }
    // What is typed by hand is the page's, not the keyboard's: a password the panel's network refuses comes
    // back as it was typed, to be put right, and not as 52 characters to type again.
    val typed = arrayOf(rememberSaveable { mutableStateOf("") }, rememberSaveable { mutableStateOf("") }, rememberSaveable { mutableStateOf("") })
    val step = rememberSaveable { mutableStateOf(0) }

    // From Android 17 the phone asks its owner before the app may talk to the panel. Asked when a panel is first joined.
    var waiting by remember { mutableStateOf<Pairing?>(null) }
    var waitingTyped by remember { mutableStateOf(false) }
    val askToTalk = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) {
        waiting?.let { PanelWifi.join(it, waitingTyped) }
        waiting = null
    }
    fun join(p: Pairing, byHand: Boolean) {
        view = View.Main
        val permission = PanelWifi.permissionToAsk(context)
        if (permission == null) PanelWifi.join(p, byHand)
        else { waiting = p; waitingTyped = byHand; askToTalk.launch(permission) }
    }

    // When the panel answers, the page has done its work: on to the display. A page opened while
    // already connected stays, to show the panel and its keys. The first time a panel connects,
    // the phone asks whether it may show the line that says the link is being kept.
    val connected = Session.source == Source.Panel && Session.linkState == LinkState.Connected
    val openedConnected = remember { connected }
    val askToNotify = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { Session.open(Page.Flight) }
    if (connected && !openedConnected) LaunchedEffect(Unit) {
        if (LinkService.shouldAskToNotify(context)) {
            LinkService.askedToNotify(context)
            askToNotify.launch(Manifest.permission.POST_NOTIFICATIONS)
        } else Session.open(Page.Flight)
    }

    val pairing = waiting ?: PanelWifi.pairing ?: Session.pairing
    // The panel last shown, kept while its view fades out after it is forgotten.
    val shown = remember { mutableStateOf(pairing) }
    if (pairing != null) shown.value = pairing
    val showing = when {
        view == View.ByHand -> Showing.ByHand
        pairing == null -> Showing.FirstScan
        view == View.Scan -> Showing.NewScan
        else -> Showing.Paired
    }
    // One view takes another's whole place under the finger: the touch guard starts again with each.
    LaunchedEffect(showing) { rearm() }
    // The views change as pages do: in over 180 ms, rising a little, the one before out over 120.
    AnimatedContent(showing, Modifier.fillMaxSize(), transitionSpec = {
        (fadeIn(tween(180)) + slideInVertically(tween(180)) { it / 40 }) togetherWith fadeOut(tween(120))
    }, label = "pair") { which ->
        Column(Modifier.fillMaxSize()) {
            when (which) {
                Showing.ByHand -> ByHand(typed, step, onClose = { view = View.Main }, onDone = { join(it, true) })
                Showing.FirstScan -> Scan("Pair with the panel", PanelWifi.problem, false, onClose = { Session.back() },
                    onPairing = { join(it, false) }, onByHand = { view = View.ByHand })
                Showing.NewScan -> Scan("Scan a new code", null, true, onClose = { view = View.Main },
                    onPairing = { join(it, false) }, onByHand = { view = View.ByHand })
                Showing.Paired -> shown.value?.let { p ->
                    Paired(p, onConnect = { join(p, PanelWifi.typed) }, onScan = { view = View.Scan },
                        // A password typed by hand and refused is put right where it was typed.
                        onByHand = { step.value = PASSWORD; view = View.ByHand },
                        onForget = { Session.forgetPanel(); PanelWifi.leave() })
                }
            }
        }
    }
}

private enum class View { Main, Scan, ByHand }
/** What the page shows: one of these at a time, each a whole page of its own. */
private enum class Showing { ByHand, FirstScan, NewScan, Paired }

// ---- No panel yet: the camera reads the code ----------------------------------------------------------
@Composable
private fun Scan(title: String, problem: String?, inner: Boolean, onClose: () -> Unit, onPairing: (Pairing) -> Unit, onByHand: () -> Unit) {
    if (inner) BackHandler(onBack = onClose)
    PageFrame(title, onClose = onClose) {
        Row(Modifier.fillMaxWidth().weight(1f)) {
            CameraPane(Modifier.weight(1f).fillMaxHeight(), onPairing)
            Column(Modifier.weight(1f).fillMaxHeight().lines(start = true)) {
                // The steps take a second line where a phone is narrow ("Menu, Settings, Pho..." was cut), and
                // scroll if a problem's words leave them too little room: the key keeps its place.
                ScrollColumn(Modifier.weight(1f).fillMaxWidth()) {
                    if (problem != null) Box(Modifier.fillMaxWidth().lines(bottom = true).padding(horizontal = 16.dp, vertical = 10.dp)) {
                        Say(problem, 20, Ink.amber, Words, lines = 2)
                    }
                    Step("1", "On the panel: Menu, Settings, Phone.")
                    Step("2", "Point the camera at the code.")
                    Step("3", "When the phone asks, tap Connect.")
                }
                Stack(frame = false) {
                    Key("Enter by hand", onPress = onByHand)
                }
            }
        }
    }
}

@Composable
private fun Step(number: String, words: String) {
    Row(Modifier.fillMaxWidth().heightIn(min = 48.dp).lines(bottom = true).padding(horizontal = 16.dp, vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Say(number, 20, Ink.dim, Numbers, Modifier.width(30.dp))
        Say(words, 18, Ink.ink, Running, Modifier.weight(1f), lines = 2)
    }
}

/** The left of the page: the camera's picture, or why there is none and the key that asks for it. */
@Composable
private fun CameraPane(modifier: Modifier, onPairing: (Pairing) -> Unit) {
    val context = LocalContext.current
    Session.tick  // The camera may have been allowed in the phone's settings meanwhile.
    val hasCamera = remember { context.packageManager.hasSystemFeature(PackageManager.FEATURE_CAMERA_ANY) }
    val allowed = context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED
    var refused by remember { mutableStateOf(false) }
    var failed by remember { mutableStateOf(false) }
    var askedAt by remember { mutableStateOf(0L) }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        refused = !granted
        // Refused at once: the phone no longer asks. Its settings are where the camera is allowed now.
        if (!granted && SystemClock.elapsedRealtime() - askedAt < 500) {
            try {
                context.startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.packageName, null))
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            } catch (_: Exception) { }
        }
    }
    Box(modifier.clipToBounds(), contentAlignment = Alignment.Center) {
        when {
            !hasCamera -> Reason("This phone has no camera", "Enter the code by hand")
            failed -> Reason("The camera did not start", "Enter the code by hand")
            allowed -> {
                var saidAt by remember { mutableStateOf(0L) }
                var read by remember { mutableStateOf(false) }
                // Where to hold the code: four corners of light over the picture.
                Box(Modifier.fillMaxSize().zIndex(1f).padding(horizontal = 40.dp, vertical = 28.dp).drawBehind {
                    val side = minOf(size.width, size.height)
                    val x0 = (size.width - side) / 2; val y0 = (size.height - side) / 2
                    val arm = side * .16f; val w = 2.5.dp.toPx(); val c = Ink.ink.copy(alpha = .8f)
                    for ((x, y) in listOf(x0 to y0, x0 + side to y0, x0 to y0 + side, x0 + side to y0 + side)) {
                        val dx = if (x > x0) -arm else arm; val dy = if (y > y0) -arm else arm
                        drawLine(c, Offset(x, y), Offset(x + dx, y), w, StrokeCap.Round)
                        drawLine(c, Offset(x, y), Offset(x, y + dy), w, StrokeCap.Round)
                    }
                })
                CodeCamera(Modifier.fillMaxSize(), onFail = { failed = true }) { text ->
                    val p = Pairing.parse(text)
                    if (p != null) {
                        if (!read) { read = true; Session.buzz(); onPairing(p) }
                    } else if (SystemClock.elapsedRealtime() - saidAt > 4000) {
                        saidAt = SystemClock.elapsedRealtime()
                        Session.say("That is not a panel's code")
                    }
                }
            }
            else -> Reason(if (refused) "The camera is not allowed" else "The camera reads the code on the panel",
                if (refused) "Allow it, or enter the code by hand" else "No picture is kept or sent") {
                Key(if (refused) "Allow the camera" else "Use the camera", minWidth = 200.dp) {
                    askedAt = SystemClock.elapsedRealtime()
                    ask.launch(Manifest.permission.CAMERA)
                }
            }
        }
    }
}

@Composable
private fun Reason(words: String, more: String, key: @Composable () -> Unit = {}) {
    Column(Modifier.padding(horizontal = 24.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        Say(words, 20, Ink.ink, Words, lines = 2)
        Spacer(Modifier.height(6.dp))
        Say(more, 16, Ink.dim, Running, lines = 2)
        Spacer(Modifier.height(20.dp))
        key()
    }
}

private fun Context.activity(): ComponentActivity? {
    var c: Context? = this
    while (c is ContextWrapper) {
        if (c is ComponentActivity) return c
        c = c.baseContext
    }
    return null
}

/**
 * The camera's picture, and each of its frames read for a code on a thread of its own. The newest
 * frame is read and the ones that came while it was being read are dropped, so the picture never
 * waits for the reading.
 */
@Composable
private fun CodeCamera(modifier: Modifier, onFail: () -> Unit, onText: (String) -> Unit) {
    val context = LocalContext.current
    val found = rememberUpdatedState(onText)
    val fail = rememberUpdatedState(onFail)
    // A picture drawn with the page (not a surface of its own): it is cut at its cell's edges and stays over the display.
    val view = remember {
        PreviewView(context).apply {
            implementationMode = PreviewView.ImplementationMode.COMPATIBLE
            scaleType = PreviewView.ScaleType.FILL_CENTER
        }
    }
    DisposableEffect(Unit) {
        val owner = context.activity()
        val reading = Executors.newSingleThreadExecutor()
        val main = ContextCompat.getMainExecutor(context)
        val future = ProcessCameraProvider.getInstance(context)
        var provider: ProcessCameraProvider? = null
        var gone = false
        future.addListener({
            if (gone) return@addListener
            try {
                val cameras = future.get()
                provider = cameras
                val camera = if (cameras.hasCamera(CameraSelector.DEFAULT_BACK_CAMERA)) CameraSelector.DEFAULT_BACK_CAMERA else CameraSelector.DEFAULT_FRONT_CAMERA
                val preview = Preview.Builder().build()
                preview.setSurfaceProvider(view.surfaceProvider)
                val frames = ImageAnalysis.Builder()
                    .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                    .setResolutionSelector(ResolutionSelector.Builder()
                        .setResolutionStrategy(ResolutionStrategy(Size(1280, 720), ResolutionStrategy.FALLBACK_RULE_CLOSEST_HIGHER_THEN_LOWER)).build())
                    .build()
                val reader = CodeReader()
                var brightness = ByteArray(0)
                frames.setAnalyzer(reading) { image ->
                    try {
                        // The first plane of a camera frame is its brightness: all a code needs.
                        val plane = image.planes[0]
                        val buffer = plane.buffer
                        val n = buffer.remaining()
                        if (brightness.size < n) brightness = ByteArray(n)
                        buffer.get(brightness, 0, n)
                        val text = if (n >= plane.rowStride * (image.height - 1) + image.width)
                            reader.read(brightness, image.width, image.height, plane.rowStride) else null
                        if (text != null) main.execute { if (!gone) found.value(text) }
                    } catch (_: Exception) {
                    } finally {
                        image.close()
                    }
                }
                cameras.unbindAll()
                cameras.bindToLifecycle(owner!!, camera, preview, frames)
            } catch (_: Exception) {
                fail.value()
            }
        }, main)
        onDispose {
            gone = true
            try { provider?.unbindAll() } catch (_: Exception) { }
            reading.shutdown()
        }
    }
    AndroidView({ view }, modifier)
}

// ---- A panel: its state and its keys -------------------------------------------------------------------
private class Line(val words: String, val colour: Color, val more: String = "")

private fun line(context: Context, p: Pairing): Line {
    val link = Session.linkState
    val before = PanelWifi.joinedBefore(p)
    val looking = PanelWifi.state == WifiState.Joining || PanelWifi.state == WifiState.NotFound || PanelWifi.state == WifiState.Declined
    // A status line is a state, not a sentence: none of them ends in a full stop.
    if (looking && !PanelWifi.wifiOn()) return Line("The phone's Wi-Fi is switched off", Ink.amber, "Switch it on to reach the panel")
    return when (PanelWifi.state) {
        WifiState.Idle ->
            if (Session.source == Source.Panel && link == LinkState.Connected) Line("Connected", Ink.green)
            else Line(NO_PANEL, Ink.dim)
        WifiState.Joining -> Line("Joining ${p.network}", Ink.ink, if (before) "" else "When the phone asks, tap Connect")
        WifiState.Joined -> when {
            Session.source == Source.Panel && link == LinkState.Connected -> Line("Connected", Ink.green)
            link == LinkState.Lost -> Line("Panel not answering", Ink.amber, "Still trying")
            !PanelWifi.mayTalk(context) -> Line("The phone is not allowed to talk to the panel", Ink.amber,
                "In the phone's settings, allow True Horizon to use nearby devices")
            else -> Line("Joined ${p.network}", Ink.ink, "Waiting for the panel")
        }
        WifiState.NotFound -> Line("Panel not found", Ink.amber, if (before) "Is it switched on? Still looking" else "Is it switched on?")
        WifiState.Declined -> Line("The phone did not join ${p.network}", Ink.amber,
            "Check the panel is switched on. When the phone asks, tap Connect")
        WifiState.WrongPassword ->
            if (PanelWifi.typed) Line("The password did not match", Ink.amber, "Check it against the panel and enter it again")
            else Line("The password is no longer the panel's", Ink.amber, "The panel has a new code: scan it")
    }
}

@Composable
private fun Paired(p: Pairing, onConnect: () -> Unit, onScan: () -> Unit, onByHand: () -> Unit, onForget: () -> Unit) {
    val context = LocalContext.current
    val state = line(context, p)
    val id = Session.link.panelId.ifEmpty { p.panelId }
    val busy = PanelWifi.state == WifiState.Joining || PanelWifi.state == WifiState.Joined
    PageFrame("Panel") {
        Row(Modifier.fillMaxWidth().weight(1f)) {
            Column(Modifier.weight(1f).fillMaxHeight()) {
                FactRow {
                    FactCell("Panel", id, Modifier.weight(1f), size = 24, first = true)
                    FactCell("Network", p.network, Modifier.weight(1f), size = 24)
                }
                Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 16.dp)) {
                    Say(state.words, 26, state.colour, Words, lines = 2)
                    if (state.more.isNotEmpty()) {
                        Spacer(Modifier.height(8.dp))
                        Say(state.more, 16, Ink.dim, Running, lines = 2)
                    }
                }
            }
            // The panel's keys: one column of cells, down the page's right side.
            Column(Modifier.width(300.dp).fillMaxHeight().lines(start = true)) {
                Stack(Modifier.lines(bottom = true), frame = false) {
                    Key("Connect", enabled = !busy, minHeight = 60.dp, onPress = onConnect)
                    Key("Scan a new code", minHeight = 60.dp, onPress = onScan)
                    // A pairing typed by hand is put right by hand: what was typed is still there.
                    if (PanelWifi.typed) Key("Enter by hand", minHeight = 60.dp, onPress = onByHand)
                    ConfirmKey("Forget this panel", "Confirm forget", Modifier.defaultMinSize(minHeight = 60.dp), onConfirm = onForget)
                }
            }
        }
    }
}

// ---- By hand ----------------------------------------------------------------------------------------------
/** What is typed by hand: its name, how many characters, how it is grouped, and the keys that type it. */
private class Entry(val name: String, val label: String, val length: Int, val columns: Int, val keys: String)

private val entries = listOf(
    Entry("Network name", "The last four characters of the name", 4, 6, "0123456789ABCDEF"),
    // The panel makes its passwords of these alone: none of them is mistaken for another.
    Entry("Password", "Sixteen characters", 16, 11, "abcdefghjkmnpqrstuvwxyz23456789"),
    Entry("Pairing key", "Thirty-two characters", 32, 6, "0123456789abcdef"),
)
/** The password's place among the entries: where a pairing the network refused is put right. */
private const val PASSWORD = 1

/** The entry line's height. */
private val EntryHeight = 64.dp

/**
 * The three things written under the code on the panel's Phone page, typed on the page's own
 * keys. The keys for each are only the characters it can hold. Join is ready when all three are
 * whole. `typed` and `step` are the page's, so they outlast this view: a pairing that is refused
 * is found here as it was typed. Join is a plain key: it joins a network and flies nothing.
 */
@Composable
private fun ByHand(typed: Array<MutableState<String>>, stepAt: MutableState<Int>, onClose: () -> Unit, onDone: (Pairing) -> Unit) {
    BackHandler(onBack = onClose)
    val step = stepAt.value.coerceIn(0, entries.size - 1)
    val whole = entries.indices.all { typed[it].value.length == entries[it].length }
    val entry = entries[step]
    val value = typed[step].value
    PageFrame("Enter by hand", "Written under the code on the panel", onClose = onClose, actions = {
        Key("Join", enabled = whole, minWidth = 112.dp) {
            val key = typed[2].value
            onDone(Pairing(Pairing.NETWORK_PREFIX + typed[0].value, typed[1].value,
                ByteArray(16) { key.substring(2 * it, 2 * it + 2).toInt(16).toByte() }, typed[0].value))
        }
    }) {
        BoxWithConstraints(Modifier.fillMaxSize()) {
            // The keys are as large as the page allows, as Direct-to's are, and sit at its foot, where the hand rests.
            val rows = entry.keys.chunked(entry.columns)
            val keyHeight = ((maxHeight - EntryHeight) / rows.size).coerceIn(48.dp, 96.dp)
            // Where the keys fill the page, the line over them is the entry line's foot: not drawn twice.
            val filled = keyHeight * rows.size >= maxHeight - EntryHeight - 1.dp
            Column(Modifier.fillMaxSize()) {
                Row(Modifier.fillMaxWidth().height(EntryHeight).lines(bottom = !filled), verticalAlignment = Alignment.CenterVertically) {
                    Cells(Modifier.fillMaxHeight(), frame = false) { Selector(entries.map { it.name }, step) { stepAt.value = it } }
                    Column(Modifier.fillMaxHeight().lines(start = true).padding(horizontal = 16.dp), verticalArrangement = Arrangement.Center) {
                        Label(entry.label)
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            // The groups of four the panel writes; the long key a little smaller, so its eight groups fit a phone.
                            val size = if (entry.length > 16) 21 else 24
                            if (step == 0) Say(Pairing.NETWORK_PREFIX, size, Ink.dim, Numbers)
                            for (from in 0 until entry.length step 4) {
                                if (from > 0) Spacer(Modifier.width(8.dp))
                                val have = value.drop(from).take(4)
                                if (have.isNotEmpty()) Say(have, size, Ink.ink, Numbers)
                                if (have.length < 4) Say("_".repeat(4 - have.length), size, Ink.faint, Numbers)
                            }
                        }
                    }
                }
                Spacer(Modifier.weight(1f))
                Keys(rows, entry.columns, keyHeight, canType = value.length < entry.length, canDelete = value.isNotEmpty(),
                    onType = { c ->
                        // What is typed now, not what the page last drew: two quick taps are two characters.
                        val now = typed[step].value + c
                        if (now.length <= entry.length) {
                            typed[step].value = now
                            // A whole one: on to the next that is not.
                            if (now.length == entry.length) entries.indices.firstOrNull { typed[it].value.length < entries[it].length && it != step }?.let { stepAt.value = it }
                        }
                    },
                    onDelete = { typed[step].value = typed[step].value.dropLast(1) })
            }
        }
    }
}

/**
 * The page's own keys, made of Direct-to's (TypeKey, DeleteKey), so the two keyboards look and
 * behave alike: `rows` of up to `columns` keys, one grid of cells that share their lines, every key
 * the same size, and Delete at the end of the last row, two keys wide.
 */
@Composable
private fun Keys(rows: List<String>, columns: Int, keyHeight: Dp, canType: Boolean, canDelete: Boolean, onType: (Char) -> Unit, onDelete: () -> Unit) {
    Column(Modifier.fillMaxWidth()) {
        rows.forEachIndexed { r, row ->
            Row(Modifier.fillMaxWidth()) {
                for (c in row) TypeKey(c, keyHeight, onType, enabled = canType)
                if (r == rows.size - 1) {
                    DeleteKey(keyHeight, canDelete, onDelete, Modifier.weight(2f))
                    // The rest of a row that ends short of the page's edge: an empty cell, which closes the grid's lines.
                    val rest = columns - row.length - 2
                    if (rest > 0) Box(Modifier.weight(rest.toFloat()).height(keyHeight).lines(start = true, top = true))
                } else if (row.length < columns) Box(Modifier.weight((columns - row.length).toFloat()).height(keyHeight).lines(start = true, top = true))
            }
        }
    }
}
