package org.truehorizon.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Flying what was set: the app's reading of the panel's HeldCue (GuidanceCue.h), held to the same rules. */
class HeldReadingsTest {
    private val held = HeldReadings()
    private val heads = IntArray(3)
    private var now = 1000L

    private fun step(speed: Int, heading: Int, altitude: Int, wrong: Boolean = false, moments: Int = 0, linked: Int = 0) {
        heads[0] = speed; heads[1] = heading; heads[2] = altitude
        now += 50
        held.step(heads, wrong, true, moments, linked, now, .05f)
    }

    @Test
    fun aTargetSetWhereTheAircraftIsEarnsNothing() {
        step(0, 0, 0)
        step(255, 0, 0)  // Green at once.
        assertEquals(1f, held.lit(HeldReadings.SPEED), 0f)
        assertEquals(0f, held.settling(HeldReadings.SPEED, now), 0f)
    }

    @Test
    fun aTargetWonSettlesInAndTheGlowFades() {
        step(0, 0, 0)
        step(0, 44, 0)  // Rising from none: won.
        assertTrue(held.settling(HeldReadings.HEADING, now) > .9f)
        for (i in 0 until 10) step(0, 255, 0)
        assertTrue(held.settling(HeldReadings.HEADING, now) < .3f)
        now += 2000
        assertEquals(0f, held.settling(HeldReadings.HEADING, now), 0f)
    }

    @Test
    fun wonBackBeforeItWentIceIsNoNewSettling() {
        step(0, 0, 0)
        step(0, 44, 0)
        for (i in 0 until 40) step(0, 255, 0)
        step(0, 150, 0)  // Slipping, not yet gone.
        step(0, 200, 0)
        assertEquals(0f, held.settling(HeldReadings.HEADING, now), 0f)
    }

    @Test
    fun aFrameOfMissingDataIsNoNewSettling() {
        step(0, 0, 0)
        step(0, 44, 0)
        for (i in 0 until 40) step(0, 255, 0)
        val before = held.settling(HeldReadings.HEADING, now)
        step(0, 0, 0)  // The panel's tracker reset for a frame.
        step(0, 44, 0)
        assertEquals(before, held.settling(HeldReadings.HEADING, now), .001f)
        for (i in 0 until 25) step(0, 0, 0)  // Ice for a second and more: won again.
        step(0, 44, 0)
        assertTrue(held.settling(HeldReadings.HEADING, now) > .9f)
    }

    @Test
    fun nothingIsRewardedWhileSomethingIsWrong() {
        step(0, 0, 0)
        step(0, 44, 0, wrong = true)
        assertEquals(0f, held.settling(HeldReadings.HEADING, now), 0f)
        for (i in 0 until 10) step(0, 255, 0, wrong = true)
        assertEquals(0f, held.lit(HeldReadings.HEADING), 0f)
    }

    @Test
    fun theMomentBloomsWhenThePanelCountsIt() {
        step(255, 255, 255, moments = 7)  // The first count heard is no moment.
        assertEquals(0f, held.bloom(now), 0f)
        step(255, 255, 255, moments = 8, linked = 40)
        for (i in 0 until 3) step(255, 255, 255, moments = 8, linked = 120)
        assertTrue(held.bloom(now) > .9f)
        assertEquals(120 / 255f, held.linked, .001f)
        step(0, 255, 255, moments = 8)  // One lost: gone.
        for (i in 0 until 12) step(0, 255, 255, moments = 8)
        assertEquals(0f, held.bloom(now), 0f)
    }
}
