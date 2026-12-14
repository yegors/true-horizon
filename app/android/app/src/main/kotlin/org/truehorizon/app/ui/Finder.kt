package org.truehorizon.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.requiredSize
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.min
import androidx.compose.ui.zIndex
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.truehorizon.app.nat.Native
import kotlin.math.roundToInt

/**
 * Finding a place in the panel's database: a search line, the places found as a list that scrolls,
 * and the page's own keyboard. With nothing typed the list is the nearest airports, so one touch
 * chooses one nearby.
 *
 * The keyboard is the page's, not the phone's. Held landscape, a phone's own keyboard either
 * covers the whole page with its full-screen entry (Samsung's does) or takes half the height and
 * leaves a strip of list; its keys are small, it brings the system bars back, and it offers
 * corrections and lower case that an identifier has no use for. These keys are the letters,
 * digits and a space, as large as the page allows, in the same place every time.
 */
class FinderState {
    var query by mutableStateOf("")
    /** The kind of place the list keeps (Place.kind), 0 for every kind. */
    var kind by mutableIntStateOf(0)
    var found by mutableStateOf<List<Place>>(emptyList())
    /** The query `found` answers; null until the first answer. */
    var answered by mutableStateOf<String?>(null)
    val list = LazyListState()

    // Each reads the query as it is now, not as a page last drew it, so two quick taps are two letters.
    fun type(c: Char) {
        if (query.length >= MOST_LETTERS || (c == ' ' && (query.isEmpty() || query.endsWith(' ')))) return
        query += c
    }
    fun delete() { if (query.isNotEmpty()) query = query.dropLast(1) }
    fun clear() { query = "" }
}

private const val MOST_LETTERS = 12

// The panel's own words for the kinds of place.
private val KIND_NAMES = listOf("All", "Airports", "Navaids", "Waypoints")
private fun kindWord(kind: Int) = when (kind) { 1 -> "Airport"; 2 -> "Navaid"; 3 -> "Waypoint"; else -> "" }

/** The row over the list, its heading or the kinds of place: one height for both, a touch's 48 dp, so the list does not move when the first letter is typed. */
private val OverList = 48.dp

/**
 * The keyboard: digits, the letters as on any keyboard, a space, and Delete, which goes on
 * deleting while it is held. One grid: the keys lie against each other and share their lines. A
 * key shows its letter large above the finger while it is down, and types when the finger lifts,
 * even if the finger slid a little on it.
 */
@Composable
fun Keyboard(modifier: Modifier = Modifier, keyHeight: Dp = 64.dp, canDelete: Boolean = true,
             onType: (Char) -> Unit, onDelete: () -> Unit) {
    Column(modifier) {
        for (row in listOf("1234567890", "QWERTYUIOP")) {
            Row(Modifier.fillMaxWidth()) { for (c in row) TypeKey(c, keyHeight, onType) }
        }
        Row(Modifier.fillMaxWidth()) {
            Box(Modifier.weight(.5f).height(keyHeight).lines(start = true, top = true))
            for (c in "ASDFGHJKL") TypeKey(c, keyHeight, onType)
            Box(Modifier.weight(.5f).height(keyHeight).lines(start = true, top = true))
        }
        Row(Modifier.fillMaxWidth()) {
            for (c in "ZXCVBNM") TypeKey(c, keyHeight, onType)
            TypeKey(' ', keyHeight, onType, Modifier.weight(1.5f))
            DeleteKey(keyHeight, canDelete, onDelete, Modifier.weight(1.5f))
        }
    }
}

/** Delete, a cell of a keyboard's grid: it goes on deleting while it is held. */
@Composable
fun RowScope.DeleteKey(height: Dp, enabled: Boolean, onDelete: () -> Unit, modifier: Modifier = Modifier.weight(1f)) {
    val held = remember { mutableStateOf(false) }
    Box(modifier.height(height).drawBehind {
        if (enabled) drawRect(Ink.key)
        if (held.value && enabled) drawRect(Ink.held)
        hair(start = true, top = true)
    }.repeating(enabled, held, onDelete), contentAlignment = Alignment.Center) {
        Box(Modifier.size(26.dp).drawBehind { glyph(Glyph.Delete, if (enabled) Ink.ink else Ink.faint, size.minDimension * .8f) })
    }
}

/**
 * One key of a keyboard: a cell of its grid, with the line at its left and the one over it, and its
 * letter shown large above it while the finger is down. Every keyboard of the app is made of these
 * (Direct-to's, and the one that types a pairing by hand), so they all behave alike. A key that is
 * not `enabled` keeps its place and its lines and takes no touch: the entry is full.
 */
@Composable
fun RowScope.TypeKey(c: Char, height: Dp, onType: (Char) -> Unit, modifier: Modifier = Modifier.weight(1f), enabled: Boolean = true) {
    val held = remember { mutableStateOf(false) }
    val down = held.value && enabled
    Box(modifier.height(height).zIndex(if (down) 1f else 0f), contentAlignment = Alignment.TopCenter) {
        Box(Modifier.fillMaxSize().drawBehind {
            if (enabled) drawRect(Ink.key)
            if (down) drawRect(Ink.held)
            hair(start = true, top = true)
        }.tap(enabled, held, loose = true) { onType(c) }, contentAlignment = Alignment.Center) {
            if (c == ' ') Label("Space", color = Ink.ink, size = 13) else Say(c.toString(), 21, if (enabled) Ink.ink else Ink.faint, Numbers)
        }
        if (down && c != ' ') {
            // Above the finger, where it can be read: the letter that the key will type.
            Box(Modifier.offset(y = -(54.dp + 6.dp)).requiredSize(58.dp, 54.dp).glow(Ink.held, 8.dp)
                .pane(Ink.night.copy(alpha = .94f), Ink.ink.copy(alpha = .5f)), contentAlignment = Alignment.Center) {
                Say(c.toString(), 32, Ink.ink, Numbers)
            }
        }
    }
}

/**
 * The line being typed, a row of the page with its line at its foot: a mark, the letters, where
 * the next one goes, how many places match, and Clear as the cell at its right.
 */
@Composable
private fun SearchLine(state: FinderState, count: Int?, modifier: Modifier = Modifier) {
    val query = state.query
    // A long entry shows its end, where the typing is: it kept its first letters and cut the last ("CFCOQW2...").
    val along = rememberScrollState()
    LaunchedEffect(Unit) { snapshotFlow { along.maxValue }.collect { along.scrollTo(it) } }
    Row(modifier.height(52.dp).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
        Spacer(Modifier.width(16.dp))
        Box(Modifier.size(22.dp).drawBehind { glyph(Glyph.Search, Ink.dim, size.minDimension * .85f) })
        Spacer(Modifier.width(10.dp))
        Row(Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
            if (query.isNotEmpty()) Box(Modifier.weight(1f, fill = false).horizontalScroll(along, enabled = false)) {
                Say(query, 24, Ink.ink, Numbers, track = 1.5f)
            }
            // Where the next letter goes: the entry is the pilot's, so its mark is ice blue.
            Box(Modifier.padding(start = 2.dp).width(2.dp).height(24.dp).glow(Ink.ice.copy(alpha = .5f), 5.dp).background(Ink.ice))
            if (query.isEmpty()) Say("Ident or name", 16, Ink.dim, Running, Modifier.padding(start = 8.dp))
        }
        if (query.isNotEmpty()) {
            if (count != null) Say(if (count == 0) "None" else "$count", 15, Ink.dim, Numbers, Modifier.padding(horizontal = 10.dp))
            Cells(Modifier.fillMaxHeight(), frame = false) { GlyphKey(Glyph.Close, size = 52.dp) { state.clear() } }
        }
    }
}

/** One place found, a row of the list: its identifier and what kind it is, its name; how far and which way. All of it is the key. */
@Composable
private fun Hit(p: Place, showKind: Boolean, enabled: Boolean, onPick: (Place) -> Unit) {
    val held = remember { mutableStateOf(false) }
    val (far, way) = fromHere(p)
    Row(
        Modifier.fillMaxWidth().height(58.dp).rowLook(enabled = enabled, held = held.value).tap(enabled, held) { onPick(p) }
            .padding(horizontal = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Say(p.ident, 19, if (enabled) Ink.ink else Ink.faint, Numbers)
                if (showKind) Tag(kindWord(p.kind), Ink.dim, Modifier.padding(start = 8.dp))
            }
            // A waypoint has no name: its tag says what it is.
            Say(if (showKind && p.name.isBlank()) "" else p.words, 13, Ink.dim, Running)
        }
        Spacer(Modifier.width(8.dp))
        Column(horizontalAlignment = Alignment.End) {
            Say(far, 18, if (enabled) Ink.ink else Ink.faint, Numbers)
            if (way.isNotEmpty()) Say(way, 13, Ink.dim, Numbers)
        }
    }
}

/**
 * The search line, the list and the keyboard. The list is at the left, the keyboard at the right
 * across one line from it, as large as the page allows. `accept` leaves out what the page cannot use (run off the main
 * thread); with it the kinds of place are not offered as filters. `onPick` takes the place touched.
 */
@Composable
fun PlaceFinder(state: FinderState, enabled: Boolean, nearestWords: String = "Nearest airports",
                accept: ((Place) -> Boolean)? = null, onPick: (Place) -> Unit) {
    beat()
    val have = havePlace()
    // The nearest list is made again when the aircraft has moved a few miles, not under the finger.
    val cell = if (have) (placeLatitude() * 20).roundToInt() * 100000 + (placeLongitude() * 20).roundToInt() else Int.MIN_VALUE
    val query = state.query.trim()
    LaunchedEffect(query, if (query.isEmpty()) cell else 0, have) {
        val lat = placeLatitude(); val lon = placeLongitude()
        val list = withContext(Dispatchers.Default) {
            val all = when {
                query.isNotEmpty() -> Place.list(Native.search(query, have, lat, lon))
                have -> Place.list(Native.nearest(lat, lon, 40))
                else -> emptyList()
            }
            if (accept == null) all else all.filter(accept)
        }
        val fresh = state.answered != query
        state.found = list
        state.answered = query
        if (fresh) state.list.scrollToItem(0)
    }
    val settled = state.answered == query
    val searching = query.isNotEmpty()
    val kinds = accept == null && searching
    val counts = IntArray(4).also { n -> for (p in state.found) { n[0]++; if (p.kind in 1..3) n[p.kind]++ } }
    val kind = if (kinds && counts[state.kind.coerceIn(0, 3)] > 0) state.kind.coerceIn(0, 3) else 0
    val shown = if (kind == 0) state.found else state.found.filter { it.kind == kind }

    BoxWithConstraints(Modifier.fillMaxSize()) {
        val keysWidth = (maxWidth * .6f).coerceIn(min(maxWidth, 420.dp), 680.dp)
        val keyHeight = (maxHeight / 4).coerceAtMost(96.dp)
        Row(Modifier.fillMaxSize()) {
            Column(Modifier.weight(1f).fillMaxHeight()) {
                SearchLine(state, if (settled && searching) shown.size else null, Modifier.fillMaxWidth())
                // What the list is, or the kinds of place it can be kept to: cells of one row.
                if (kinds) Row(Modifier.fillMaxWidth().height(OverList).lines(bottom = true).horizontalScroll(rememberScrollState())) {
                    CompositionLocalProvider(LocalJoined provides Joined.Row) {
                        for (k in 0..3) Chip(KIND_NAMES[k], k == kind, count = if (k == 0) null else counts[k], enabled = k == 0 || counts[k] > 0) { state.kind = k }
                        Box(Modifier.width(1.dp).fillMaxHeight().lines(start = true))
                    }
                } else HeadingRow(if (searching) "Found" else nearestWords, Modifier.height(OverList), more = if (!searching && have) "or type to search" else "")
                Box(Modifier.weight(1f).fillMaxWidth()) {
                    // Every way the list can be empty says which it is: no position, no answer yet, nothing found, nothing near.
                    when {
                        !searching && !have -> Waiting("No position yet", "Type to search")
                        state.answered == null -> Waiting("Searching")
                        settled && searching && shown.isEmpty() -> Waiting("Nothing matches $query")
                        settled && !searching && shown.isEmpty() -> Waiting("None within reach", "Type to search")
                        else -> ScrollList(Modifier.fillMaxSize(), state.list) {
                            items(shown) { p -> Hit(p, kinds && kind == 0, enabled, onPick) }
                        }
                    }
                }
            }
            // On a tall screen the keys sit at the foot, where the hand rests.
            Column(Modifier.width(keysWidth).fillMaxHeight().lines(start = true), verticalArrangement = Arrangement.Bottom) {
                Keyboard(Modifier.fillMaxWidth(), keyHeight, state.query.isNotEmpty(),
                    onType = { state.type(it) }, onDelete = { state.delete() })
            }
        }
    }
}
