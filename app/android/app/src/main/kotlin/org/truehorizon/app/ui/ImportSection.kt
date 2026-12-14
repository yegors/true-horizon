package org.truehorizon.app.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import org.truehorizon.app.link.StoreState
import org.truehorizon.app.link.StoreFlag
import org.truehorizon.app.link.GroundStream
import androidx.compose.runtime.setValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import org.truehorizon.app.Session
import org.truehorizon.app.Source
import org.truehorizon.app.data.Import
import org.truehorizon.app.data.Pack
import org.truehorizon.app.data.PackFormat
import org.truehorizon.app.data.PanelPacks
import org.truehorizon.app.link.LinkState
import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.truehorizon.app.link.Pack as PackMessage

/**
 * The owner's data packs, for the Settings page: what is in the app, the keys that bring a pack
 * in from a file or a folder or take one out, and, with a panel connected, what the panel's card
 * has and a key to fetch each of the small packs from it (data/PanelPacks.kt); then the ground the
 * phone keeps of the panel's terrain store (link/GroundStream.kt). Rows of a settings page's one
 * height (SettingHeight), each with its line, the keys the cells at their right. The packs come from the owner's own computer or the owner's own panel: the app
 * downloads nothing from the internet (see data/Import.kt).
 */
@Composable
fun ImportSection(modifier: Modifier = Modifier) {
    val context = LocalContext.current
    val file = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri -> if (uri != null) Import.addFile(context, uri) }
    val folder = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri -> if (uri != null) Import.addFolder(context, uri) }
    Import.serial  // Drawn again when a pack is added or removed.
    Session.tick   // And four times a second, for what the panel says it has.
    val fetching = PanelPacks.active
    val busy = Import.busy || fetching != null
    val panel = Session.source == Source.Panel
    val message = remember { PackMessage() }
    val scratch = remember { ByteBuffer.allocate(PackMessage.SIZE).order(ByteOrder.LITTLE_ENDIAN) }
    Column(modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth().height(SettingHeight).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
            val progress = PanelPacks.progress ?: Import.progress
            val outcome = Import.outcome
            val words = Modifier.weight(1f).padding(horizontal = 16.dp)
            when {
                progress != null -> Say(progress, 17, Ink.ink, Running, words, lines = 2)
                Import.busy -> Say("Copying", 17, Ink.ink, Running, words)
                // One sentence stands as a status line, with no full stop; more than one keeps theirs.
                outcome != null -> Say(if (". " in outcome) outcome else outcome.trimEnd('.'), 17, if (Import.failed) Ink.amber else Ink.ink, Running, words, lines = 2)
                panel -> Say("Packs you built on your computer. They come from the panel by themselves, or by cable or card.", 15, Ink.dim, Running, words, lines = 2)
                else -> Say("Packs you built on your computer. Bring them over by cable or card.", 15, Ink.dim, Running, words, lines = 2)
            }
            Cells(Modifier.fillMaxHeight(), frame = false) {
                Key("Add a file", Modifier.width(128.dp), enabled = !busy, minWidth = 0.dp) {
                    try { file.launch(arrayOf("*/*")) } catch (_: Exception) { Session.say("This phone has no file chooser") }
                }
                Key("Add a folder", Modifier.width(128.dp), enabled = !busy, minWidth = 0.dp) {
                    try { folder.launch(null) } catch (_: Exception) { Session.say("This phone has no file chooser") }
                }
            }
        }
        // A pack to a row: what the app has of it, what the panel has, and the keys, each in the same place on every row.
        for (pack in Pack.entries) {
            val words = Import.describe(context, pack)
            Row(Modifier.fillMaxWidth().height(SettingHeight).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
                FactCell(if (panel) "${pack.title} in the app" else pack.title, words ?: "None", Modifier.weight(1f), color = if (words != null) Ink.ink else Ink.faint, size = 18, first = true)
                Cells(Modifier.fillMaxHeight().then(if (panel) Modifier.weight(1.3f) else Modifier), frame = false) {
                    if (panel) {
                        if (PanelPacks.fetched(pack)) {
                            // What the panel's card has, as the panel last said it, and the key that fetches it.
                            val connected = Session.linkState == LinkState.Connected
                            val heard = PanelPacks.panelHas(pack, message, scratch)
                            val has = if (heard) PanelPacks.describe(message) else null
                            val waiting = if (fetching == null) PanelPacks.waiting(pack) else 0
                            FactCell("On the panel", when {
                                !connected -> NO_PANEL
                                !heard -> if (Session.link.now() - Session.link.connectedAt > 8000) "This panel does not say" else "Asking"
                                has == null -> "None"
                                else -> has
                            }, Modifier.weight(1f), color = if (has != null) Ink.ink else Ink.dim, size = 18, words = true)
                            if (fetching == pack) Key("Stop", Modifier.width(104.dp), minWidth = 0.dp) { PanelPacks.stop() }
                            else Key(if (waiting > 0) "Go on" else "Fetch", Modifier.width(104.dp), enabled = has != null && !busy, minWidth = 0.dp,
                                detail = if (waiting > 0) "${PackFormat.amount(waiting)} kept" else null) { PanelPacks.start(pack) }
                        } else {
                            FactCell("On the panel", "Comes by itself", Modifier.weight(1f), color = Ink.dim, words = true)
                            Spacer(Modifier.width(104.dp))
                        }
                    }
                    // Remove takes out the pack, and what a fetch broken off left behind.
                    val kept = panel && fetching == null && PanelPacks.waiting(pack) > 0
                    ConfirmKey("Remove", "Confirm remove", Modifier.width(128.dp), enabled = (words != null || kept) && !busy, minWidth = 0.dp) {
                        if (words != null) Import.remove(context, pack)
                        PanelPacks.forget(pack, say = words == null)
                    }
                }
            }
        }
        if (panel) Row(Modifier.fillMaxWidth().height(SettingHeight).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
            val on = PanelPacks.auto
            FactCell("From the panel", if (on) "Fetched on the ground when the panel has new ones" else "Only when you fetch them",
                Modifier.weight(1f), color = Ink.ink, first = true, words = true)
            Cells(Modifier.fillMaxHeight(), frame = false) {
                Key(if (on) "By themselves" else "By hand", Modifier.width(160.dp), minWidth = 0.dp) { PanelPacks.auto = !on; Import.said(null, false) }
            }
        }
        GroundRow()
    }
}

/**
 * The ground the phone keeps of the panel's terrain store: how much, whether more is coming, how
 * much the owner lets it keep, and a key that lets go of it all.
 */
@Composable
private fun GroundRow() {
    Session.tick
    val r = GroundStream.report
    val connected = Session.linkState == LinkState.Connected && Session.source == Source.Panel
    var budget by remember { mutableLongStateOf(GroundStream.budget) }
    Row(Modifier.fillMaxWidth().height(SettingHeight).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
        val here = if (r == null || r.storeTag == 0L) "None yet" else {
            // Squares of land, each about 21 km across at the finest level and 2,700 km at the coarsest.
            "${PackFormat.amount(r.bytes)}, ${String.format(java.util.Locale.US, "%,d", r.chunks.sum())} squares of land"
        }
        FactCell("Ground on this phone", here, Modifier.weight(1f), color = if (r != null && r.bytes > 0) Ink.ink else Ink.faint, size = 18, first = true)
        val state = when {
            !connected -> "$NO_PANEL: what is here is drawn"
            r == null || r.panelState < 0 -> "Asking the panel"
            r.panelState == StoreState.NoStore -> "The panel has no terrain store"
            r.panelState == StoreState.Starting -> "The panel is reading its card"
            r.panelState == StoreState.Faulty -> "The panel's store failed its checks"
            r.waiting > 0 && r.panelFlags and StoreFlag.Sparing != 0 -> "Coming in slowly: the panel's own ground comes first in flight"
            r.waiting > 0 -> "Coming in, ${r.perMinute} a minute"
            else -> "All it needs around you"
        }
        FactCell("From the panel", state, Modifier.weight(1.3f), color = if (connected) Ink.ink else Ink.dim, words = true)
        Cells(Modifier.fillMaxHeight(), frame = false) {
            // How much it may keep: the next of these each press. All: the whole store, some 4 GB.
            Key("Keep ${if (budget == 0L) "all" else PackFormat.amount(budget)}", Modifier.width(128.dp), minWidth = 0.dp) {
                val i = BUDGETS.indexOf(budget)
                budget = BUDGETS[(i + 1) % BUDGETS.size]
                GroundStream.budget = budget
            }
            ConfirmKey("Clear", "Confirm clear", Modifier.width(104.dp), enabled = r != null && r.bytes > 0, minWidth = 0.dp) { GroundStream.clear() }
        }
    }
}

private val BUDGETS = longArrayOf(512L shl 20, 1L shl 30, 2L shl 30, 4L shl 30, 0L)
