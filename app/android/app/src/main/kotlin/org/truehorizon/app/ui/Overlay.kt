package org.truehorizon.app.ui

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.togetherWith
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.unit.dp
import androidx.compose.ui.Modifier
import org.truehorizon.app.Page
import org.truehorizon.app.Session

/** How much of a tablet's width the map takes beside the flight display. */
private const val MAP_SHARE = .4f

/**
 * The pages over the flight display. On the display itself nothing is drawn here but a notice.
 * The phone's Back does what a page's X does: back to where the page was opened from (Session.cameFrom).
 */
@Composable
fun Overlay() {
    Box(Modifier.fillMaxSize()) {
        if (Session.page != Page.Flight) BackHandler { Session.back() }
        // On a tablet the map stands beside the flight display, in the part the display leaves for it. It is laid
        // first, so a notice on the display is over it.
        val beside = wideScreen()
        SideEffect { Session.mapBeside = if (beside) MAP_SHARE else 0f }
        if (beside && Session.page == Page.Flight) {
            // Edge to edge in its part, with one hairline between it and the flight display.
            Box(Modifier.align(Alignment.CenterEnd).fillMaxHeight().fillMaxWidth(MAP_SHARE).background(Ink.night).lines(start = true).padding(start = 1.dp)) {
                MapBody(Modifier.fillMaxSize())
            }
            if (Session.nightDisplay) Box(Modifier.align(Alignment.CenterEnd).fillMaxHeight().fillMaxWidth(MAP_SHARE).background(Ink.nightDim))
        }
        // A page comes in quickly: it fades in and rises a little, 180 ms; the one it replaces fades out in 120.
        // What is on it is not animated: its figures are live from the first frame.
        AnimatedContent(Session.page, Modifier.fillMaxSize(), transitionSpec = {
            (fadeIn(tween(180)) + slideInVertically(tween(180)) { it / 40 }) togetherWith fadeOut(tween(120))
        }, label = "page") { page ->
            Box(Modifier.fillMaxSize()) {
                when (page) {
                    Page.Menu -> MenuPage()
                    Page.DirectTo -> DirectToPage()
                    Page.Map -> MapPage()
                    Page.Approaches -> ApproachPage()
                    Page.Emergency -> EmergencyPage()
                    Page.Settings -> SettingsPage()
                    Page.Pair -> PairPage()
                    Page.Flight -> {}
                }
                // A notice is part of the page it is said on: it fades with it, and is under the night's dim with it.
                Notice(dimmed = page == Page.Flight && Session.nightDisplay)
                // The night display: the pages are dimmed whole, so each colour keeps its meaning.
                if (page != Page.Flight && Session.nightDisplay) Box(Modifier.fillMaxSize().background(Ink.nightDim))
            }
        }
    }
}
