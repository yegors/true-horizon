package org.truehorizon.app.ui

import android.content.Intent
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import org.truehorizon.app.Session
import org.truehorizon.app.diag.ExitLog

/**
 * How the app last stopped when it was not asked to, in plain words, with a key that hands the
 * whole report to the phone's share sheet (mail, messages, a file). Nothing is sent by itself.
 * For Settings → About.
 */
@Composable
fun DiagnosticsSection(modifier: Modifier = Modifier) {
    var exits by remember { mutableStateOf(ExitLog.exits()) }
    val context = LocalContext.current
    val last = exits.firstOrNull()
    Column(modifier.fillMaxWidth()) {
        HeadingRow("Last time the app stopped")
        if (last == null) {
            Box(Modifier.fillMaxWidth().lines(bottom = true).padding(horizontal = 16.dp, vertical = 10.dp)) {
                Say("It has not stopped on its own on this phone", 16, Ink.dim, Running, lines = 2)
            }
            return@Column
        }
        // The line or two that say most: the signal and the abort message, or the exception.
        val body = last.text.substringAfter("\n\n", "").lineSequence()
            .filter { it.isNotBlank() && !it.startsWith("Thread:") && !it.startsWith("Doing:") }.take(2).joinToString("\n")
        Column(Modifier.fillMaxWidth().lines(bottom = true).padding(horizontal = 16.dp, vertical = 10.dp)) {
            Say(last.headline, 17, Ink.ink, Running, lines = 2)
            if (body.isNotEmpty()) Say(body, 13, Ink.dim, Running, lines = 3)
        }
        SettingRow("The report", if (exits.size > 1) "The last ${exits.size} times, in plain words" else "In plain words, and nothing is sent by itself") {
            Key("Share", minWidth = 120.dp) {
                val text = exits.joinToString("\n\n----------------\n\n") { it.text }.take(200_000)
                val send = Intent(Intent.ACTION_SEND).setType("text/plain")
                    .putExtra(Intent.EXTRA_SUBJECT, "True Horizon: how the app stopped")
                    .putExtra(Intent.EXTRA_TEXT, text)
                try {
                    context.startActivity(Intent.createChooser(send, "Share the report").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                } catch (_: Exception) {
                    Session.say("This phone has nothing to share it with")
                }
            }
            ConfirmKey("Forget", "Confirm forget", minWidth = 120.dp) { ExitLog.clear(); exits = emptyList() }
        }
    }
}
