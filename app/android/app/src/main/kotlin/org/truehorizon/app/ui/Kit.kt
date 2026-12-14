package org.truehorizon.app.ui

import android.graphics.BlurMaskFilter
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicText
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.RectangleShape
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.addOutline
import androidx.compose.ui.graphics.asAndroidPath
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.input.pointer.PointerInputChange
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import android.os.SystemClock
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.truehorizon.app.Session
import kotlin.math.max
import kotlin.math.min

/**
 * The pages' one set of parts. Every page is made of these and nothing else, so a control looks
 * and behaves the same wherever it is, here and on the panel:
 *
 *   PageFrame   the page itself: a title line with the small flight display, the page's own keys
 *               and Close (an X) at the right, the one way out besides the phone's back gesture.
 *   Key         a control. It shows the finger at once, with a short buzz, and acts when the finger
 *               lifts. A finger that moves is a scroll, not a touch.
 *   ConfirmKey  a key for what cannot be undone: the first touch turns it amber "Confirm ...".
 *   Selector    a choice among a few, side by side. The chosen one is ice blue.
 *   Rail        a choice among a few, one above the other: the sections of a page.
 *   Chip        a small on-and-off filter over a list.
 *   ScrollList, ScrollColumn
 *               a long list. It scrolls with a fling; its edges fade where there is more, and a thin
 *               bar at its right says where in it the view is.
 *
 * A page is one sheet of glass over the outside view, which goes on under it out of focus and
 * dimmed (the flight display draws that). The sheet is divided into cells by hairlines and by
 * nothing else: no boxes, no panes, no corners. A key is a cell; keys side by side share the line
 * between them. A line belongs to the cell under it or to the right of it: a row draws the line at
 * its foot, a cell the line at its left, so no line is ever drawn twice. What the pilot chose is
 * written in ice blue over a line of ice-blue light.
 *
 * Colours each mean one thing (see Ink). None is used for decoration: the light of a hairline is white.
 */
object Ink {
    /** Readings and words. */
    val ink = Color(0xFFF2F6FA)
    /** Labels and units. */
    val dim = Color(0xFF9FB0C2)
    /** What is not available. */
    val faint = Color(0xFF64748A)
    /** What is being flown: the active leg, the flight director's targets, and the key that starts flying something. Nothing else. */
    val magenta = Color(0xFFFF5CD2)
    /** Reference speeds. */
    val gold = Color(0xFFFFC53D)
    /** In reach, normal, receiving. */
    val green = Color(0xFF4ADE9B)
    /** Caution, and a key waiting to be confirmed. */
    val amber = Color(0xFFFFB224)
    /** Warning. */
    val red = Color(0xFFE5484D)
    /** Selected by the pilot. */
    val ice = Color(0xFF9BE3FF)
    /** The dark of the display, where something must be solid: the letters on an amber or a magenta key. */
    val night = Color(0xFF04070C)
    /** Something that must stand over the map or the flight display: a darker pane of the same glass. */
    val glass = Color(0xE6070D16)
    /** A card of words laid over the instruments themselves: nearly opaque, so what is under it never crosses a word. */
    val card = Color(0xEB070D16)
    /** A key: a cell a finger lands on, a little lighter than the sheet. */
    val key = Color(0x0FFFFFFF)
    /** Laid over a key or a part of a selector: the pilot chose this. */
    val selected = Color(0x249BE3FF)
    /** Laid over a key while the finger is on it. */
    val held = Color(0x2EFFFFFF)
    /** A hairline: between two cells, round a key that stands alone. */
    val line = Color(0x24FFFFFF)
    /** The words on a warning's red, where the night's dark would not read. */
    val onRed = Color(0xFFFFFFFF)
    /** The bar at a list's right edge that says where in it the view is. */
    val scroll = Color(0x55FFFFFF)
    /** A notice's pane: the glass, a little more solid, so its sentence reads over anything. */
    val notice = Color(0xF0070D16)
    /** Under the menu's two rows of words: the flight shows through them, dimmed enough that the horizon's line never crosses a word at full strength. */
    val under = Color(0xA6070D16)
    /** Laid over a whole page for the night display: every colour dimmed alike, so each keeps its meaning. */
    val nightDim = Color(0x73000000)
    /** The map where there is no terrain to draw, and the dark edge round what is drawn or written on it. */
    val map = Color(0xFF05090F)
    /** A runway on the map. */
    val runway = Color(0xFFDDE3EA)
    /** The ground in the profile under the map, and the line along its top. */
    val ground = Color(0xFF27343B)
    val groundEdge = Color(0xFFB9C7D3)
}

/** The one corner: square. Kept as a name for what must be clipped or framed as a whole. */
val Corner: Shape = RectangleShape

/** Figures and labels: Barlow Semi Condensed. Tabular figures always. */
val Numbers by lazy { FontFamily(Font("fonts/BarlowSemiCondensed-SemiBold.ttf", Session.context.assets)) }
/** Small capitals over a group or a value. */
val Labels by lazy { FontFamily(Font("fonts/BarlowSemiCondensed-Medium.ttf", Session.context.assets)) }
/** Words: Barlow. */
val Words by lazy { FontFamily(Font("fonts/Barlow-SemiBold.ttf", Session.context.assets)) }
val Running by lazy { FontFamily(Font("fonts/Barlow-Medium.ttf", Session.context.assets)) }

/** `track` spaces the letters out, in sp. `centre` sets each line in the middle of the width, for words that may take two lines in a cell. */
@Composable
fun Say(text: String, size: Int = 18, color: Color = Ink.ink, family: FontFamily = Words, modifier: Modifier = Modifier, lines: Int = 1, track: Float = 0f,
        centre: Boolean = false) {
    BasicText(text, modifier, TextStyle(color = color, fontSize = size.sp, fontFamily = family, fontFeatureSettings = "tnum", lineHeight = (size * 1.25f).sp,
        letterSpacing = track.sp, textAlign = if (centre) TextAlign.Center else TextAlign.Unspecified), maxLines = lines, overflow = TextOverflow.Ellipsis)
}

/** A label: small spaced capitals, over a group or a value. */
@Composable
fun Label(text: String, modifier: Modifier = Modifier, color: Color = Ink.dim, size: Int = 12) {
    Say(text.uppercase(), size, color, Labels, modifier, track = size * .13f)
}

/** A small label in capitals over a value. */
@Composable
fun Field(label: String, value: String, modifier: Modifier = Modifier, color: Color = Ink.ink, size: Int = 26) {
    Column(modifier) {
        Label(label)
        Say(value, size, color, Numbers)
    }
}

// ---- Lines ----------------------------------------------------------------------------------------
/**
 * Hairlines along the chosen edges, inside the bounds. A line replaces what is under it instead of
 * adding to it, so two lines that cross or lie on each other are no brighter than one.
 */
fun DrawScope.hair(start: Boolean = false, top: Boolean = false, end: Boolean = false, bottom: Boolean = false, color: Color = Ink.line) {
    val t = max(1f, 1.dp.toPx().toInt().toFloat())
    if (top) drawRect(color, Offset.Zero, Size(size.width, t), blendMode = BlendMode.Src)
    if (bottom) drawRect(color, Offset(0f, size.height - t), Size(size.width, t), blendMode = BlendMode.Src)
    if (start) drawRect(color, Offset.Zero, Size(t, size.height), blendMode = BlendMode.Src)
    if (end) drawRect(color, Offset(size.width - t, 0f), Size(t, size.height), blendMode = BlendMode.Src)
}

/** The lines of a cell. By the page's rule a row has the one at its foot, a cell the one at its left. */
fun Modifier.lines(start: Boolean = false, top: Boolean = false, end: Boolean = false, bottom: Boolean = false, color: Color = Ink.line): Modifier =
    drawBehind { hair(start, top, end, bottom, color) }

/** The light under what is chosen or flown: a line along the foot, and a little of its colour rising from it. */
fun DrawScope.accent(color: Color) {
    if (color.alpha == 0f) return
    val t = 2.dp.toPx(); val rise = 12.dp.toPx()
    drawRect(Brush.verticalGradient(listOf(Color.Transparent, color.copy(alpha = .26f)), size.height - rise, size.height), Offset(0f, size.height - rise), Size(size.width, rise))
    drawRect(color, Offset(0f, size.height - t), Size(size.width, t))
}

/** The same for a row of a list or a rail: a bar at its left edge, and a little of its colour beside it. */
fun DrawScope.bar(color: Color) {
    if (color.alpha == 0f) return
    val t = 3.dp.toPx(); val reach = 12.dp.toPx()
    drawRect(Brush.horizontalGradient(listOf(color.copy(alpha = .26f), Color.Transparent), 0f, reach), Offset.Zero, Size(reach, size.height))
    drawRect(color, Offset.Zero, Size(t, size.height))
}

/** Something that must stand whole over the map or the flight display: its fill, and a hairline round it. What is in it is cut at its edge. */
fun Modifier.pane(fill: Color = Ink.glass, edge: Color = Ink.line): Modifier = clip(RectangleShape).background(fill).border(1.dp, edge)

/**
 * A soft light round a shape, outside it: a lamp that is lit, a notice. Drawn behind, so put it before
 * the fill in the chain. Nothing is drawn when `color` is transparent.
 */
fun Modifier.glow(color: Color, radius: Dp = 9.dp, shape: Shape = Corner): Modifier = drawWithCache {
    val path = Path().apply { addOutline(shape.createOutline(size, layoutDirection, this@drawWithCache)) }
    val paint = android.graphics.Paint().apply {
        isAntiAlias = true
        this.color = color.toArgb()
        maskFilter = BlurMaskFilter(max(1f, radius.toPx()), BlurMaskFilter.Blur.OUTER)
    }
    onDrawBehind { if (color.alpha > 0f) drawIntoCanvas { it.nativeCanvas.drawPath(path.asAndroidPath(), paint) } }
}

/**
 * Where a key stands: alone, with its own outline; in a row or a column of cells that share their
 * lines; or in a grid of cells, where it has the line at its left and the one at its foot.
 */
enum class Joined { Alone, Row, Column, Grid }
val LocalJoined = staticCompositionLocalOf { Joined.Alone }

enum class Tone { Plain, Selected, Flown, Caution, Warning }

/** Set inside the scrolling lists: a key there shows the finger a moment later, so a scroll does not flash and buzz each key it starts on. */
val LocalInList = staticCompositionLocalOf { false }

/** How long a key in a list waits before it shows the finger: long enough to see a scroll begin. */
private const val SHOW_IN_LIST_MS = 70L

/**
 * A touch: acts when the finger lifts, if it stayed where it landed. `held` is true while the
 * finger is down, from the same frame (in a list, 70 ms later), and the buzz comes with it, so a
 * key shows at once that it was felt. A finger that moves past the touch slop, or that a list
 * takes for a scroll, does nothing; `loose` (a keyboard's keys) lets it wander on the key, so a
 * letter typed in turbulence is not lost. A page takes no touch that lands in its first quarter
 * second (Session.pageArmed): the second of a double tap that opened it.
 */
fun Modifier.tap(enabled: Boolean = true, held: MutableState<Boolean>? = null, loose: Boolean = false, onTap: () -> Unit): Modifier = composed {
    val act = rememberUpdatedState(onTap)
    val inList = LocalInList.current
    pointerInput(enabled, inList) {
        awaitEachGesture {
            val down = awaitFirstDown()
            if (!enabled || !Session.pageArmed()) return@awaitEachGesture
            down.consume()
            var shown = false
            fun show() { if (!shown) { shown = true; held?.value = true; Session.buzz() } }
            if (!inList) show()
            val slop = viewConfiguration.touchSlop
            var lifted: PointerInputChange? = null
            val showAt = down.uptimeMillis + SHOW_IN_LIST_MS
            try {
                while (true) {
                    val event = if (shown) awaitPointerEvent()
                        else withTimeoutOrNull(max(1L, showAt - SystemClock.uptimeMillis())) { awaitPointerEvent() }
                    if (event == null) { show(); continue }
                    val c = event.changes.firstOrNull { it.id == down.id } ?: break
                    if (!c.pressed) { lifted = c; break }
                    if (!shown && c.uptimeMillis >= showAt) show()
                    if (c.isConsumed) break
                    val moved = c.position - down.position
                    if (moved.getDistance() > slop && !loose) break
                    if (c.position.x < -slop || c.position.y < -slop || c.position.x > size.width + slop || c.position.y > size.height + slop) break
                }
            } finally {
                held?.value = false
            }
            if (lifted != null) {
                lifted.consume()
                if (!shown) Session.buzz()
                act.value()
            }
        }
    }
}

/**
 * Starts the open page's quarter second without touch again. For a page that swaps its whole body
 * under the finger: the second of a double tap must not land on what has just appeared.
 */
fun rearm() = Session.open(Session.page)

/**
 * A key that steps while it is held: once as the finger lands, then after 400 ms again and again,
 * faster the longer it is held. Delete on a keyboard, a setting's minus and plus.
 */
fun Modifier.repeating(enabled: Boolean = true, held: MutableState<Boolean>? = null, onStep: () -> Unit): Modifier = composed {
    val step = rememberUpdatedState(onStep)
    pointerInput(enabled) {
        coroutineScope {
            awaitEachGesture {
                val down = awaitFirstDown()
                if (!enabled || !Session.pageArmed()) return@awaitEachGesture
                down.consume()
                held?.value = true
                Session.buzz()
                step.value()
                // The steps go by the clock, not by the finger's small movements.
                val steps = launch {
                    delay(400)
                    var n = 0
                    while (true) {
                        step.value(); n++
                        delay(if (n < 6) 90L else 45L)
                    }
                }
                try {
                    while (true) {
                        val c = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                        if (!c.pressed) { c.consume(); break }
                    }
                } finally {
                    steps.cancel()
                    held?.value = false
                }
            }
        }
    }
}

/** Takes every touch that lands on it and does nothing: what is under a page is not touched through it. */
fun Modifier.swallow(): Modifier = pointerInput(Unit) {
    awaitEachGesture { awaitFirstDown(requireUnconsumed = false) }
}

/** The small drawings on keys, in lines of light. */
enum class Glyph { Close, Back, Delete, Search, Plus, Minus, Up, Down, Check }

/** Draws a glyph in the middle of the space, `s` across. */
fun DrawScope.glyph(g: Glyph, color: Color, s: Float = min(size.width, size.height) * .42f, at: Offset = center) {
    val w = max(1.6f, s * .085f)
    val st = Stroke(w, cap = StrokeCap.Round)
    val h = s / 2
    fun l(x0: Float, y0: Float, x1: Float, y1: Float) = drawLine(color, Offset(at.x + x0 * h, at.y + y0 * h), Offset(at.x + x1 * h, at.y + y1 * h), w, StrokeCap.Round)
    when (g) {
        Glyph.Close -> { l(-.7f, -.7f, .7f, .7f); l(-.7f, .7f, .7f, -.7f) }
        Glyph.Back -> { l(.3f, -.8f, -.5f, 0f); l(-.5f, 0f, .3f, .8f) }
        Glyph.Up -> { l(-.8f, .35f, 0f, -.45f); l(0f, -.45f, .8f, .35f) }
        Glyph.Down -> { l(-.8f, -.35f, 0f, .45f); l(0f, .45f, .8f, -.35f) }
        Glyph.Plus -> { l(-.75f, 0f, .75f, 0f); l(0f, -.75f, 0f, .75f) }
        Glyph.Minus -> l(-.75f, 0f, .75f, 0f)
        Glyph.Check -> { l(-.75f, 0f, -.2f, .55f); l(-.2f, .55f, .8f, -.55f) }
        Glyph.Search -> {
            drawCircle(color, h * .55f, Offset(at.x - h * .18f, at.y - h * .18f), style = st)
            l(.22f, .22f, .8f, .8f)
        }
        Glyph.Delete -> {
            // A key's backspace: a tag pointing left, with an X in it.
            val p = Path().apply {
                moveTo(at.x - h, at.y); lineTo(at.x - .45f * h, at.y - .65f * h); lineTo(at.x + h, at.y - .65f * h)
                lineTo(at.x + h, at.y + .65f * h); lineTo(at.x - .45f * h, at.y + .65f * h); close()
            }
            drawPath(p, color, style = st)
            l(-.05f, -.3f, .55f, .3f); l(-.05f, .3f, .55f, -.3f)
        }
    }
}

/** What a key's look is made of, from its tone and state. */
class Look(val text: Color, val fill: Color, val accent: Color, val solid: Boolean, val quiet: Color)

/**
 * A key that starts flying something (`main`) is solid magenta; one waiting to be confirmed is solid
 * amber. Every other key is a cell of the sheet: a little lighter, its words in light.
 */
fun look(tone: Tone, enabled: Boolean, main: Boolean): Look {
    val solid = enabled && (main || tone == Tone.Caution || tone == Tone.Warning)
    val text = when {
        !enabled -> Ink.faint
        tone == Tone.Warning -> Ink.onRed
        solid -> Ink.night
        tone == Tone.Selected -> Ink.ice
        tone == Tone.Flown -> Ink.magenta
        else -> Ink.ink
    }
    val fill = when {
        !enabled -> Color.Transparent
        tone == Tone.Caution -> Ink.amber
        tone == Tone.Warning -> Ink.red
        main -> Ink.magenta
        tone == Tone.Selected -> Ink.selected
        else -> Ink.key
    }
    val accent = when {
        solid || !enabled -> Color.Transparent
        tone == Tone.Selected -> Ink.ice
        tone == Tone.Flown -> Ink.magenta
        else -> Color.Transparent
    }
    return Look(text, fill, accent, solid, if (solid) Ink.night.copy(alpha = .75f) else if (enabled) Ink.dim else Ink.faint)
}

/** Draws a key as a cell: its fill, the finger's light, its lines as it stands (alone, or joined to its neighbours), and its accent. */
fun DrawScope.cell(lk: Look, joined: Joined, held: Boolean) {
    if (lk.fill.alpha > 0f) drawRect(lk.fill)
    if (held) drawRect(Ink.held)
    if (!lk.solid) when (joined) {
        Joined.Alone -> hair(start = true, top = true, end = true, bottom = true)
        Joined.Row -> hair(start = true)
        Joined.Column -> hair(top = true)
        Joined.Grid -> hair(start = true, bottom = true)
    }
    accent(lk.accent)
}

/**
 * The look of a key, for a part made elsewhere that must look like one (a tile, a key on the flight
 * display): its cell, from its tone and whether the finger is on it.
 */
fun Modifier.keyLook(tone: Tone = Tone.Plain, enabled: Boolean = true, held: Boolean = false, main: Boolean = false, joined: Joined = Joined.Alone): Modifier {
    val lk = look(tone, enabled, main)
    return drawBehind { cell(lk, joined, held && enabled) }
}

/**
 * The look of a row of a list: a hairline at its foot, the finger's light, and at its left edge a
 * bar of ice blue when it is the pilot's choice or of magenta when it is what is being flown.
 */
fun Modifier.rowLook(tone: Tone = Tone.Plain, enabled: Boolean = true, held: Boolean = false): Modifier = drawBehind {
    if (tone == Tone.Selected) drawRect(Ink.selected)
    if (held && enabled) drawRect(Ink.held)
    hair(bottom = true)
    bar(if (tone == Tone.Selected) Ink.ice else if (tone == Tone.Flown) Ink.magenta else Color.Transparent)
}

/**
 * Keys side by side as one row of cells: they share the lines between them, and the row has the
 * line over them, under them and at its right. Without `frame` only the lines between are drawn:
 * for a row that already lies between two lines of the page.
 */
@Composable
fun Cells(modifier: Modifier = Modifier, frame: Boolean = true, content: @Composable RowScope.() -> Unit) {
    CompositionLocalProvider(LocalJoined provides Joined.Row) {
        Row(if (frame) modifier.lines(top = true, end = true, bottom = true) else modifier, content = content)
    }
}

/** Keys one above the other as one column of cells. */
@Composable
fun Stack(modifier: Modifier = Modifier, frame: Boolean = true, content: @Composable ColumnScope.() -> Unit) {
    CompositionLocalProvider(LocalJoined provides Joined.Column) {
        Column(if (frame) modifier.lines(start = true, end = true, bottom = true) else modifier, content = content)
    }
}

/**
 * A key. `main` marks the key that starts flying something (Fly, Go around, Direct-to): solid magenta.
 * `glyph` draws a small mark before the label; with an empty label the key is the mark alone.
 * `repeat` makes it step while held instead of acting once when the finger lifts. In a row of cells
 * it takes the row's height, in a column the column's width. `lines` lets a long label in a narrow
 * cell take a second line instead of losing its end.
 */
@Composable
fun Key(label: String, modifier: Modifier = Modifier, tone: Tone = Tone.Plain, enabled: Boolean = true, detail: String? = null,
        minWidth: Dp = 96.dp, main: Boolean = false, glyph: Glyph? = null, repeat: Boolean = false, minHeight: Dp = if (main) 60.dp else 56.dp,
        lines: Int = 1, onPress: () -> Unit) {
    val held = remember { mutableStateOf(false) }
    val joined = LocalJoined.current
    val lk = look(tone, enabled, main)
    val touch = if (repeat) Modifier.repeating(enabled, held, onPress) else Modifier.tap(enabled, held, onTap = onPress)
    val room = when (joined) {
        Joined.Row -> Modifier.fillMaxHeight().defaultMinSize(minWidth = minWidth)
        Joined.Column -> Modifier.fillMaxWidth().defaultMinSize(minHeight = minHeight)
        else -> Modifier.defaultMinSize(minWidth = minWidth, minHeight = minHeight)
    }
    Row(
        modifier.then(room).drawBehind { cell(lk, joined, held.value && enabled) }
            .then(touch).padding(horizontal = if (label.isEmpty()) 8.dp else 16.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.Center,
    ) {
        if (glyph != null) {
            Box(Modifier.size(if (label.isEmpty()) 28.dp else 22.dp).drawBehind { glyph(glyph, lk.text, size.minDimension * .8f) })
            if (label.isNotEmpty()) Spacer(Modifier.width(10.dp))
        }
        if (label.isNotEmpty()) Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Say(label, if (main) 19 else 17, lk.text, lines = lines, centre = lines > 1)
            if (detail != null) Label(detail, color = lk.quiet)
        }
    }
}

/** A key that is only a mark: Close, a step up or down. Square, 48 dp unless told otherwise; in a row of cells, that wide and the row's height. */
@Composable
fun GlyphKey(glyph: Glyph, modifier: Modifier = Modifier, tone: Tone = Tone.Plain, enabled: Boolean = true, size: Dp = 48.dp,
             repeat: Boolean = false, onPress: () -> Unit) {
    val place = when (LocalJoined.current) {
        Joined.Row -> modifier.width(size)
        Joined.Column -> modifier.height(size)
        else -> modifier.size(size)
    }
    Key("", place, tone, enabled, minWidth = size, glyph = glyph, repeat = repeat, minHeight = size, onPress = onPress)
}

/** How long after it starts asking a ConfirmKey takes no second touch: a double tap is one touch, not the question and its answer. */
private const val CONFIRM_GUARD_MS = 400L

/**
 * For what cannot be undone. The first touch turns it amber and asks ("Confirm" and the verb, which
 * take a line each in a narrow cell); the second, within five seconds, does it. A second touch in
 * the first 400 ms is the same double tap and does nothing.
 */
@Composable
fun ConfirmKey(label: String, confirm: String, modifier: Modifier = Modifier, enabled: Boolean = true, minWidth: Dp = 96.dp, onConfirm: () -> Unit) {
    var asking by remember { mutableStateOf(false) }
    val askedAt = remember { longArrayOf(0L) }
    if (asking) LaunchedEffect(Unit) { delay(5000); asking = false }
    Key(if (asking) confirm else label, modifier, if (asking) Tone.Caution else Tone.Plain, enabled, minWidth = minWidth, lines = 2) {
        if (!asking) { asking = true; askedAt[0] = SystemClock.uptimeMillis() }
        else if (SystemClock.uptimeMillis() - askedAt[0] >= CONFIRM_GUARD_MS) { asking = false; onConfirm() }
    }
}

/** A value among the cells of a row: a figure between its minus and its plus. */
@Composable
fun ValueCell(text: String, modifier: Modifier = Modifier, size: Int = 22, color: Color = Ink.ink, minWidth: Dp = 84.dp) {
    Box(modifier.fillMaxHeight().defaultMinSize(minWidth = minWidth).lines(start = true).padding(horizontal = 12.dp), contentAlignment = Alignment.Center) {
        Say(text, size, color, Numbers)
    }
}

/**
 * A choice among a few, side by side: cells of one width, the chosen one in ice blue over a line of
 * ice-blue light. Alone it is `height` high inside its own lines; in a row of cells it takes the row's height.
 */
@Composable
fun Selector(options: List<String>, selected: Int, modifier: Modifier = Modifier, height: Dp = 52.dp, cell: Dp = 64.dp, onSelect: (Int) -> Unit) {
    val joined = LocalJoined.current
    val place = if (joined == Joined.Row) modifier.fillMaxHeight() else modifier.height(height).lines(top = true, end = true, bottom = true)
    Layout({
        options.forEachIndexed { i, option ->
            val on = i == selected
            val held = remember { mutableStateOf(false) }
            Box(
                Modifier.drawBehind {
                    if (on) drawRect(Ink.selected) else drawRect(Ink.key)
                    if (held.value) drawRect(Ink.held)
                    hair(start = true)
                    if (on) accent(Ink.ice)
                }.tap(true, held) { if (i != selected) onSelect(i) }.padding(horizontal = 8.dp),
                contentAlignment = Alignment.Center,
            // Two words in a narrow cell take a line each ("Finger / Lakes") rather than lose their end.
            ) { Say(option, 16, if (on) Ink.ice else Ink.ink, lines = 2, centre = true) }
        }
    }, place) { measurables, constraints ->
        val n = measurables.size.coerceAtLeast(1)
        val h = if (constraints.hasBoundedHeight) constraints.maxHeight else height.roundToPx()
        var each = max(cell.roundToPx(), (measurables.maxOfOrNull { it.maxIntrinsicWidth(h) } ?: 0) + 12.dp.roundToPx())
        if (constraints.hasBoundedWidth) each = min(each, constraints.maxWidth / n)
        if (constraints.minWidth > each * n) each = constraints.minWidth / n
        val placed = measurables.map { it.measure(Constraints.fixed(each, h)) }
        layout(each * n, h) { placed.forEachIndexed { i, p -> p.placeRelative(i * each, 0) } }
    }
}

/**
 * The sections of a page, one above the other at its left: rows of 48 dp divided by hairlines, the
 * chosen one in ice blue with a bar of light at its edge. The line between the rail and the section
 * is the section's, at its left, the whole height of the page.
 */
@Composable
fun Rail(options: List<String>, selected: Int, modifier: Modifier = Modifier, onSelect: (Int) -> Unit) {
    Column(modifier) {
        options.forEachIndexed { i, option ->
            val on = i == selected
            val held = remember { mutableStateOf(false) }
            Box(
                Modifier.fillMaxWidth().height(48.dp).rowLook(if (on) Tone.Selected else Tone.Plain, held = held.value)
                    .tap(true, held) { if (!on) onSelect(i) }.padding(start = 16.dp, end = 10.dp),
                contentAlignment = Alignment.CenterStart,
            ) { Say(option, 16, if (on) Ink.ice else Ink.ink) }
        }
    }
}

/** A filter over a list: its word, and how many it would show. A cell 48 dp high, in ice blue when on. */
@Composable
fun Chip(label: String, on: Boolean, modifier: Modifier = Modifier, count: Int? = null, enabled: Boolean = true, onTap: () -> Unit) {
    val held = remember { mutableStateOf(false) }
    val joined = LocalJoined.current
    val lk = look(if (on) Tone.Selected else Tone.Plain, enabled, false)
    Row(
        modifier.then(if (joined == Joined.Row) Modifier.fillMaxHeight() else Modifier.height(48.dp))
            .drawBehind { cell(lk, joined, held.value && enabled) }
            .tap(enabled, held, onTap = onTap).padding(horizontal = 14.dp),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.Center,
    ) {
        Say(label, 15, lk.text)
        if (count != null && count > 0) {
            Spacer(Modifier.width(7.dp))
            Say(count.toString(), 14, if (!enabled) Ink.faint else Ink.dim, Numbers)
        }
    }
}

/**
 * Chips as one grid of cells: as many to a row as fit whole, and each row's cells widened in
 * proportion until the row is full, so the grid has no ragged edge. Each cell has the line at its
 * left and the one at its foot.
 */
@Composable
fun CellFlow(modifier: Modifier = Modifier, rowHeight: Dp = 48.dp, content: @Composable () -> Unit) {
    CompositionLocalProvider(LocalJoined provides Joined.Grid) {
        Layout(content, modifier) { measurables, constraints ->
            val full = constraints.maxWidth
            val h = rowHeight.roundToPx()
            val want = measurables.map { min(full, it.maxIntrinsicWidth(h)) }
            val rows = ArrayList<IntRange>()
            var from = 0; var sum = 0
            for (i in want.indices) {
                if (i > from && sum + want[i] > full) { rows.add(from until i); from = i; sum = 0 }
                sum += want[i]
            }
            if (want.isNotEmpty()) rows.add(from until want.size)
            val xs = IntArray(want.size); val ys = IntArray(want.size)
            val placed = arrayOfNulls<androidx.compose.ui.layout.Placeable>(want.size)
            rows.forEachIndexed { r, row ->
                val total = row.sumOf { want[it] }.coerceAtLeast(1)
                var x = 0
                for (i in row) {
                    val w = if (i == row.last) full - x else want[i] * full / total
                    placed[i] = measurables[i].measure(Constraints.fixed(w, h))
                    xs[i] = x; ys[i] = r * h; x += w
                }
            }
            layout(full, rows.size * h) { for (i in placed.indices) placed[i]?.placeRelative(xs[i], ys[i]) }
        }
    }
}

/** A small word in a frame, beside a name: what kind it is, or its state. Never a key. */
@Composable
fun Tag(text: String, color: Color = Ink.dim, modifier: Modifier = Modifier) {
    Box(modifier.border(1.dp, color.copy(alpha = .55f)).padding(horizontal = 6.dp, vertical = 1.dp)) {
        Label(text, color = color)
    }
}

// ---- Scrolling ------------------------------------------------------------------------------------
/** Fades the content out at an edge where there is more of it to scroll to. */
private fun Modifier.fadeEdges(top: () -> Boolean, bottom: () -> Boolean, depth: Dp = 18.dp): Modifier =
    graphicsLayer(compositingStrategy = CompositingStrategy.Offscreen).drawWithContent {
        drawContent()
        val f = depth.toPx()
        if (top()) drawRect(Brush.verticalGradient(listOf(Color.Transparent, Color.Black), 0f, f), Offset.Zero, Size(size.width, f), blendMode = BlendMode.DstIn)
        if (bottom()) drawRect(Brush.verticalGradient(listOf(Color.Black, Color.Transparent), size.height - f, size.height),
            Offset(0f, size.height - f), Size(size.width, f), blendMode = BlendMode.DstIn)
    }

/** A thin bar of light at the right edge: how much of the list is in view, and where. `at` and `share` are from 0 to 1. */
private fun DrawScope.scrollBar(at: Float, share: Float) {
    if (share >= .999f || !at.isFinite() || !share.isFinite()) return
    val track = size.height
    val len = max(24.dp.toPx(), track * share)
    val y = (track - len) * at.coerceIn(0f, 1f)
    drawRect(Ink.scroll, Offset(size.width - 3.dp.toPx(), y), Size(2.dp.toPx(), len))
}

/** A list that scrolls: a LazyColumn with faded edges and a bar, its keys aware they are in a list. Its rows lie against each other, each with the line at its foot. */
@Composable
fun ScrollList(modifier: Modifier = Modifier, state: LazyListState = rememberLazyListState(), gap: Dp = 0.dp, content: LazyListScope.() -> Unit) {
    CompositionLocalProvider(LocalInList provides true) {
        LazyColumn(
            modifier.fadeEdges({ state.canScrollBackward }, { state.canScrollForward }).drawWithContent {
                drawContent()
                val info = state.layoutInfo
                val seen = info.visibleItemsInfo
                if (seen.isNotEmpty() && info.totalItemsCount > 0 && (state.canScrollBackward || state.canScrollForward)) {
                    val each = seen.sumOf { it.size + info.mainAxisItemSpacing }.toFloat() / seen.size
                    val whole = each * info.totalItemsCount
                    val view = (info.viewportEndOffset - info.viewportStartOffset).toFloat()
                    val done = state.firstVisibleItemIndex * each + state.firstVisibleItemScrollOffset
                    scrollBar(done / max(1f, whole - view), view / whole)
                }
            },
            state = state, verticalArrangement = Arrangement.spacedBy(gap), content = content,
        )
    }
}

/** A column that scrolls when it is taller than its room: for settings and facts. */
@Composable
fun ScrollColumn(modifier: Modifier = Modifier, gap: Dp = 0.dp, content: @Composable ColumnScope.() -> Unit) {
    val scroll = rememberScrollState()
    CompositionLocalProvider(LocalInList provides true) {
        Column(
            modifier.fadeEdges({ scroll.canScrollBackward }, { scroll.canScrollForward }).drawWithContent {
                drawContent()
                if (scroll.maxValue > 0) {
                    val view = size.height
                    scrollBar(scroll.value / scroll.maxValue.toFloat(), view / (view + scroll.maxValue))
                }
            }.verticalScroll(scroll),
            verticalArrangement = Arrangement.spacedBy(gap), content = content,
        )
    }
}

// ---- The page -------------------------------------------------------------------------------------
/** The title line's height. */
val HeaderHeight = 50.dp

/**
 * A page over the flight display. Its title line is one row of cells: the small flight display at
 * the left, the page's name with a line of what it is about (in `detailColor` when it is a state), then the page's own keys (`actions`)
 * and Close (an X) at the right, the one way out: back to where the page was opened from, as the
 * phone's back gesture goes. One
 * hairline runs under it from edge to edge, and the page's own cells hang from that line. The
 * title line is 50 dp, so a phone held landscape (360 dp) keeps 310 dp for the page.
 */
@Composable
fun PageFrame(title: String, detail: String = "", onClose: () -> Unit = { Session.back() }, detailColor: Color = Ink.dim,
              actions: @Composable () -> Unit = {}, content: @Composable ColumnScope.() -> Unit) {
    var room by remember { mutableIntStateOf(10000) }
    beat()
    val alert = alertNow()
    val tight = with(LocalDensity.current) { room < 190.dp.roundToPx() }
    val crowded = with(LocalDensity.current) { room < 84.dp.roundToPx() }
    Column(Modifier.fillMaxSize().swallow().windowInsetsPadding(WindowInsets.displayCutout)) {
        Row(Modifier.fillMaxWidth().height(HeaderHeight).lines(bottom = true), verticalAlignment = Alignment.CenterVertically) {
            // First, on every page and in the same place: the small flight display. Then an alert if the
            // panel has one, or the page's name.
            val slot = FlightSlot()
            Box(Modifier.weight(1f).fillMaxHeight().lines(start = slot).padding(start = 16.dp, end = 10.dp).onSizeChanged { room = it.width }, contentAlignment = Alignment.CenterStart) {
                if (alert && !tight) PageAlert()
                // Where the header's keys leave the name no room (a phone's Settings), the keys say what the page is.
                else if (!alert && !crowded) Column {
                    Say(title.uppercase(), 16, Ink.ink, Running, track = 3.6f)
                    if (detail.isNotEmpty()) Say(detail, 14, detailColor, Running)
                }
            }
            Cells(Modifier.fillMaxHeight(), frame = false) {
                actions()
                GlyphKey(Glyph.Close, size = 56.dp, onPress = onClose)
            }
        }
        Box(Modifier.fillMaxSize()) {
            Column(Modifier.fillMaxSize(), content = content)
            // A header with no room for the alert's words (a phone's Settings): they go just under it, over the page.
            if (alert && tight) PageAlert(Modifier.padding(start = 16.dp, top = 6.dp).widthIn(max = 460.dp))
        }
    }
}

/**
 * A short plain sentence for a few seconds: why the panel refused, what went wrong. It stands under
 * the title line, clear of the keys the finger has just used, and comes and goes as a page does: in
 * over 180 ms, out over 120. `dimmed` lays the night display's dark over it where no page does.
 */
@Composable
fun BoxScope.Notice(dimmed: Boolean = false) {
    val words = Session.notice
    // The sentence stays while it fades out, after the session has let go of it.
    val last = remember { mutableStateOf("") }
    if (words != null) last.value = words
    AnimatedVisibility(words != null,
        Modifier.align(Alignment.TopCenter).windowInsetsPadding(WindowInsets.displayCutout).padding(start = 16.dp, top = HeaderHeight + 8.dp, end = 16.dp),
        enter = fadeIn(tween(180)), exit = fadeOut(tween(120))) {
        Box(Modifier.glow(Ink.amber.copy(alpha = .35f), 10.dp).pane(Ink.notice, Ink.amber.copy(alpha = .8f))
            .drawWithContent { drawContent(); if (dimmed) drawRect(Ink.nightDim) }.padding(horizontal = 20.dp, vertical = 10.dp)) {
            Say(last.value, 17, Ink.ink, lines = 2)
        }
    }
}
