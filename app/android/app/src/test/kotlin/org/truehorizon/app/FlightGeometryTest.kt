package org.truehorizon.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.truehorizon.app.link.BarRight
import kotlin.math.tan

/**
 * The flight display's places that come from its size alone (FlightGeometry): the bar inside the display's own part
 * on a tablet, the director's box inside the view, the held count clear of a held box, and the bank figure clear of
 * the heading strip. Sizes are the emulators' the docs pictures are taken on: a 2560 x 1600 tablet at density 2 and
 * a 2340 x 1080 phone at 2.625, laid out as Instruments.draw lays them out.
 */
class FlightGeometryTest {
    private val menuW = FlightGeometry.MENU_W; private val directW = FlightGeometry.DIRECT_W

    /** Instruments.draw's unit, from the screen's height and density. */
    private fun unit(h: Float, density: Float): Float {
        val tall = h / density
        return if (tall > 560f) density * minOf(1.25f, tall / 600f) else h / minOf(411f, maxOf(330f, tall))
    }
    /** FlightDisplay's lens: pixels to a degree, and so the panel's pixel in this display's. */
    private fun k(h: Float) = (h / 2) / tan(Math.toRadians(FlightDisplay.FIELD_OF_VIEW / 2)).toFloat() * 0.0174551f / 5f

    @Test
    fun onATabletTheBarEndsWhereTheMapBegins() {
        val screen = 2560f; val d = unit(1600f, 2f)
        val own = FlightGeometry.ownWidth(screen, .4f)
        assertEquals(1536f, own, .01f)
        val left = FlightGeometry.barLeft(d, menuW); val bw = FlightGeometry.barWidth(own, d, menuW, directW)
        val key = FlightGeometry.directKeyLeft(own, d, directW)
        // The Direct-to key is the foot's right-hand cell of the display's own part, 16 units in from the map's edge.
        assertEquals(own - 16 * d, key + directW * d, .01f)
        // The bar ends a gutter before the key begins, and nothing of either is under the map.
        assertEquals(key, left + bw + FlightGeometry.BAR_GAP * d, .01f)
        assertTrue(key + directW * d <= own)
    }

    @Test
    fun onAPhoneTheBarSpansTheScreenUnderTheMapInset() {
        // No map beside it: the display's own part is the whole screen, and the moving map slides out above the bar.
        val screen = 2340f; val d = unit(1080f, 2.625f)
        assertEquals(screen, FlightGeometry.ownWidth(screen, 0f), 0f)
        assertEquals(screen - 16 * d, FlightGeometry.directKeyLeft(screen, d, directW) + directW * d, .01f)
    }

    @Test
    fun aPullUpBoxOnATabletStaysBetweenTheTapes() {
        // The tablet's own part, 1536 px wide; the speed column's right edge and the altitude column's left, as drawn.
        val h = 1600f; val d = unit(h, 2f); val w = 1536f; val k = k(h)
        val cx = w / 2; val cy = h * FlightDisplay.NOSE_AT
        val left = 16 * d + 88 * d + 10 * d; val right = w - 16 * d - 96 * d - 10 * d
        val top = 54 * d; val foot = h - 10 * d - 48 * d - 4 * d
        val reachX = 43f * k + 2 * d; val reachY = 27f * k + 2 * d
        val out = FloatArray(3)
        // The escape asks for far more than the box can show: 60 degrees of bank to the left, 20 of pitch up.
        FlightGeometry.placeBox(cx, cy, -60f * 2.6f, -20f * 5f, k, reachX, reachY, left, right, top, foot, out)
        // Unclamped, 110 of the panel's pixels were 305 units: the box's middle 2 units from the screen's edge, over the tape.
        assertTrue("the panel's limit alone puts it over the speed tape", cx - 110f * k - reachX < left)
        assertTrue(out[0] - reachX >= left - .01f)
        assertTrue(out[1] - reachY >= top - .01f)
        assertEquals("it points on to the left", -1f, out[2], 0f)
    }

    @Test
    fun aPhoneEscapeBoxStaysUnderTheHeadingStrip() {
        val h = 1080f; val d = unit(h, 2.625f); val w = 2340f; val k = k(h)
        val cx = w / 2; val cy = h * FlightDisplay.NOSE_AT
        val top = 54 * d
        val reachY = 27f * k + 2 * d
        val out = FloatArray(3)
        // PULL UP: as much pitch up as the panel shows, the box 62 of its pixels up.
        FlightGeometry.placeBox(cx, cy, 0f, -62f, k, 43f * k + 2 * d, reachY, 114 * d, w - 122 * d, top, h - 62 * d, out)
        assertTrue("the panel's limit alone runs the box into the strip", cy - 62f * k - reachY < top)
        assertEquals(top + reachY, out[1], .01f)
        assertEquals(cx, out[0], .01f)
        assertEquals("nothing to point on to sideways", 0f, out[2], 0f)
    }

    @Test
    fun aSmallCorrectionIsWhereThePanelPutsIt() {
        val k = 3f; val out = FloatArray(3)
        FlightGeometry.placeBox(500f, 300f, 10f * 2.6f, -2f * 5f, k, 140f, 90f, 0f, 1000f, 0f, 700f, out)
        assertEquals(500f + 26f * k, out[0], .001f)
        assertEquals(300f - 10f * k, out[1], .001f)
        assertEquals(0f, out[2], 0f)
        // At the panel's own limit it points on, as before.
        FlightGeometry.placeBox(500f, 300f, 50f * 2.6f, 0f, k, 140f, 90f, 0f, 1000f, 0f, 700f, out)
        assertEquals(500f + 110f * k, out[0], .001f)
        assertEquals(1f, out[2], 0f)
    }

    @Test
    fun aBoxHeldRoundAMarkerJustUnderTheNoseLeavesTheCountClear() {
        // The count's foot is the panel's 19 pixels over the nose, in the box's own scale; a held box (half side 17 of
        // them, and the 4 more the count keeps from it) clears it once the marker is more than 2 of them under the
        // nose, as on the panel: a degree under (5 of them), by 3, on the phone and on the tablet. In the display's
        // own units (the old cy - 27 d, the box's margin 4 d) that box still touched it.
        for ((h, density) in listOf(1080f to 2.625f, 1600f to 2f)) {
            val d = unit(h, density); val k = k(h); val cy = h * FlightDisplay.NOSE_AT
            val half = 6.3f * d  // The figure's cap height (15 units' face) over two, and its halo.
            val countFoot = FlightGeometry.heldCountY(cy, k, half) + half
            val my = cy + 5f * k
            val boxTop = my - 17f * k - 4f * k
            // Screen y grows down: the box's top is 3 of the panel's pixels under the count's foot.
            assertEquals("h=$h", 3f * k, boxTop - countFoot, .01f * k)
            // On the nose, as on the panel, the box takes the place: the count fades rather than move.
            assertTrue(cy - 21f * k < countFoot)
            val oldBoxTop = my - 17f * k - 4 * d
            assertTrue("h=$h: the old place touched it", cy - 19 * d > oldBoxTop)
        }
    }

    @Test
    fun theCountClearsTheSlipBrickOnAPhone() {
        // The phone emulator the pictures are taken on (1080 px high at density 3, 360 units): the roll scale is
        // cy - 68 units, and the count's top stays under the slip brick's foot, 21.5 units in from the arc. With the
        // panel's own 8-unit half height it did not, and the count gave way to the brick for good.
        val h = 1080f; val d = unit(h, 3f); val k = k(h); val cy = h * FlightDisplay.NOSE_AT
        val rollR = minOf(112 * d, cy - 68 * d)
        val half = 6.3f * d
        val top = FlightGeometry.heldCountY(cy, k, half) - half
        assertTrue(top > cy - rollR + 21.5f * d)
        assertTrue(FlightGeometry.heldCountY(cy, k, 8 * d) - 8 * d < cy - rollR + 21.5f * d)
    }

    @Test
    fun theBankFigureIsInsideTheScaleUnderTheStrip() {
        // The phone: its roll scale reaches up to just under the heading strip (rollR = cy - 68 units).
        val h = 1080f; val d = unit(h, 2.625f); val cy = h * FlightDisplay.NOSE_AT
        val rollR = minOf(112 * d, cy - 68 * d)
        val half = 5.3f * d
        val r = FlightGeometry.bankFigureR(rollR, d, half)
        // Under the slip brick's foot (21.5 units in from the arc), with a gap.
        assertTrue(r + half <= rollR - 21.5f * d)
        // And at any bank its top stays well below the rate of turn's line under the heading scale (38 + 11 units),
        // a whole figure's height to spare; the old place, outside the scale, came to within a few units of it at 30
        // degrees, and the figures' own heights did the rest (docs: the 29 over the 5.0 deg/s).
        val rateFoot = (38 + 11) * d + half
        for (bank in 0..60 step 5) {
            val y = cy - r * kotlin.math.cos(Math.toRadians(bank.toDouble())).toFloat()
            assertTrue("bank $bank", y - half > rateFoot + 2 * half)
        }
        val old = rollR + 22 * d
        assertTrue(cy - old * kotlin.math.cos(Math.toRadians(30.0)).toFloat() - half < rateFoot + 2 * half)
    }

    @Test
    fun touchingIsOverlap() {
        assertTrue(FlightGeometry.touches(0f, 0f, 10f, 10f, 9f, 9f, 20f, 20f))
        assertFalse(FlightGeometry.touches(0f, 0f, 10f, 10f, 10f, 0f, 20f, 10f))
    }

    @Test
    fun everyBarLayoutHasAValueOfItsOwn() {
        // Fix and Approach were both 8: an approach flown read as a GPS fix, its name flush right in one column, cut at
        // the left, over the fix's lamp with nothing after it.
        val values = BarRight::class.java.declaredFields.filter { it.type == Int::class.javaPrimitiveType && !it.name.startsWith("$") }
            .associate { it.name to it.getInt(null) }
        assertEquals(values.toString(), values.size, values.values.toSet().size)
        assertTrue(BarRight.Approach != BarRight.Fix)
    }
}
