package org.truehorizon.app

import kotlin.math.max
import kotlin.math.min

/**
 * Places on the flight display that are worked out from its size alone, kept apart from the drawing
 * (Instruments.kt) so they can be checked without a screen. Lengths are in pixels; `unit` is the
 * layout's unit (Instruments' `d`) and `k` the panel's pixel in this display's, as the box is drawn
 * (Instruments.marker: 5 of the panel's pixels to a degree).
 */
internal object FlightGeometry {
    /** The Menu key's width, in units: the nav bar starts where it ends. */
    const val MENU_W = 76f
    /** The Direct-to key's width, in units: the nav bar ends a gutter before it starts. */
    const val DIRECT_W = 76f
    /** The gutter between the bar's three glass sheets, in units: they float apart, as the panel's do (FlightScreen.h: navSheet). */
    const val BAR_GAP = 8f

    /**
     * The flight display's own part of the screen's width: all of it on a phone, what a tablet's map beside it
     * leaves (Session.mapBeside, the map's share). A phone's moving map slides out over this part, above the
     * bar, so it is not taken off here: the bar runs under it.
     */
    fun ownWidth(screen: Float, mapBeside: Float): Float = screen * (1f - mapBeside.coerceIn(0f, 1f))

    /** The nav bar's left edge: a gutter past the Menu key's right edge. */
    fun barLeft(unit: Float, menuW: Float): Float = (16 + menuW + BAR_GAP) * unit

    /** The nav bar's width, from the Menu key to the Direct-to key, across the display's own part only. */
    fun barWidth(own: Float, unit: Float, menuW: Float, directW: Float): Float = own - (16 + directW + BAR_GAP) * unit - barLeft(unit, menuW)

    /** The Direct-to key's left edge: the right-hand cell of the foot, 16 units in from the display's own edge. */
    fun directKeyLeft(own: Float, unit: Float, directW: Float): Float = own - (16 + directW) * unit

    /**
     * The director's box: off the path marker (`mx`, `my`) by what the panel asks, in its pixels (BoxCue::step:
     * `dx` 2.6 a degree of bank to make, at most 110; `dy` 5 a degree of pitch, at most 62), scaled by `k`; and,
     * as the panel's limits keep it on its own screen, kept inside the view between the tapes, under the heading
     * strip and over the foot (`left`, `right`, `top`, `foot`), with `reachX` and `reachY` of it beyond its middle.
     * Returns the box's middle in `out` (x, y) and in `out[2]` the side it is held at, -1 or 1, when the advice is
     * more than it can show (at the panel's limit, or at the view's edge), else 0: then it points on.
     */
    fun placeBox(mx: Float, my: Float, dx: Float, dy: Float, k: Float, reachX: Float, reachY: Float,
                 left: Float, right: Float, top: Float, foot: Float, out: FloatArray) {
        val px = dx.coerceIn(-110f, 110f); val py = dy.coerceIn(-62f, 62f)
        val wantX = mx + px * k; val wantY = my + py * k
        val x = within(wantX, left + reachX, right - reachX)
        val y = within(wantY, top + reachY, foot - reachY)
        out[0] = x; out[1] = y
        val side = if (px > 0f) 1f else -1f
        out[2] = if (kotlin.math.abs(px) >= 109f || (x != wantX && (x - mx) * side < (wantX - mx) * side)) side else 0f
    }

    /** `v` kept between `lo` and `hi`; their middle when there is no room between them. */
    private fun within(v: Float, lo: Float, hi: Float): Float = if (lo > hi) (lo + hi) / 2 else min(max(v, lo), hi)

    /**
     * The held-seconds count's middle, over the nose (the panel's heldCountY, FdTunnel.h drawHeldCount): its foot
     * as far over the nose as the panel's is in its pixels, 19, two more than a near box's half side, so a box held
     * round a marker more than 2 of them under the nose never touches it; its height, `halfH` either side, the
     * figure's own with its halo.
     */
    fun heldCountY(cy: Float, k: Float, halfH: Float): Float = cy - 19 * k - halfH

    /**
     * How far from the nose the bank figure is written, as on the panel (drawAttitudeFigures): inside the roll
     * scale, under its pointer and the slip brick (which reach 21.5 units in from the arc), a small gap, then the
     * figure, `halfH` from its middle to its top. Inside the scale it is clear of the heading strip and of the rate
     * of turn written beside the heading's box, whatever the bank.
     */
    fun bankFigureR(rollR: Float, unit: Float, halfH: Float): Float = rollR - 23.5f * unit - halfH

    /** True when two boxes (left, top, right, bottom) overlap. */
    fun touches(l0: Float, t0: Float, r0: Float, b0: Float, l1: Float, t1: Float, r1: Float, b1: Float): Boolean =
        l0 < r1 && r0 > l1 && t0 < b1 && b0 > t1
}
