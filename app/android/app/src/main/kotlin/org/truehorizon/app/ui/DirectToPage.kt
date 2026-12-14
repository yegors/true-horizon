package org.truehorizon.app.ui

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import org.truehorizon.app.Page
import org.truehorizon.app.Session
import org.truehorizon.app.link.Cmd
import org.truehorizon.app.link.Leg

/**
 * Direct-to: type an identifier or part of a name, or take one of the nearest airports, and the
 * panel flies straight to it: one touch on the place. The leg being flown stays in the title
 * line, in magenta, a cell of it, with the key that ends it the next. On a phone the title line
 * has no room for the leg and a caution both: the caution takes the leg's cell while it lasts, so
 * it never lies over the search line.
 */
@Composable
fun DirectToPage() {
    beat()
    val finder = remember { FinderState() }
    val ready = ready()
    val leg = readyNav() && has(Session.nav.leg, Leg.Active)
    PageFrame("Direct-to", if (!ready) waitingWords() else "", actions = {
        if (leg) {
            if (wideScreen() || !alertNow()) Box(Modifier.fillMaxHeight().lines(start = true).padding(horizontal = 16.dp), contentAlignment = Alignment.Center) { LegLine(size = 19) }
            ConfirmKey("End route", "Confirm end", minWidth = 0.dp) { Session.send(Cmd.EndRoute) }
        }
    }) {
        PlaceFinder(finder, ready) { p ->
            Session.send(Cmd.DirectTo, a = p.kind, latitude = p.latitude, longitude = p.longitude, text = p.ident)
            Session.open(Page.Flight)
        }
    }
}
