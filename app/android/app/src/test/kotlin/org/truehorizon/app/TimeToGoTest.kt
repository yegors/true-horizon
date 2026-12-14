package org.truehorizon.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs
import kotlin.math.sin

/** The time to a selected target: the app's TimeToGo, held to the panel's rules (GuidanceCue.h, GuidanceChecks). */
class TimeToGoTest {
    private val time = TimeToGo()
    private var left = 1500f

    private fun climb(fpm: Float, frames: Int, flown: Boolean = true) {
        repeat(frames) {
            left -= fpm / 60f * .05f
            time.step(flown, left, fpm / 60f, 100f / 60f, 80f / 60f, .05f)
        }
    }

    private fun written(seconds: Int): String {
        val out = CharArray(8)
        return String(out, 0, TimeToGo.clock(seconds, out))
    }

    @Test
    fun aClimbOfThreeMinutesIsWrittenInFiveSecondSteps() {
        climb(500f, 1)
        assertTrue(time.on)
        assertEquals(180, time.shown)
        assertTrue(time.presence > 0f && time.presence < .5f)
        climb(500f, 10)
        assertTrue(time.presence > .99f)
    }

    @Test
    fun aRateThatWobblesNeverMakesItJitter() {
        climb(500f, 20)
        var was = time.shown; var changes = 0; var changedAt = -1000
        for (i in 0 until 1200) {
            climb(500f + 40f * sin(i * .9f) + (if ((i / 7) % 2 == 1) 15f else -15f), 1)
            assertTrue(time.on && time.shown <= was && time.shown % 5 == 0)
            if (time.shown != was) {
                assertTrue("two changes within four seconds", i - changedAt >= 80)
                changedAt = i; changes++
            }
            was = time.shown
        }
        assertTrue(changes in 10..13)
        assertTrue(abs(time.shown - left / 500f * 60f) < 5f)
    }

    @Test
    fun underAMinuteItCountsWholeSeconds() {
        climb(500f, 1)
        climb(500f, ((left / 500f * 60f - 50f) * 20f).toInt())
        assertTrue(time.shown in 49..51)
        val was = time.shown
        climb(500f, 20)
        assertEquals(was - 1, time.shown)
    }

    @Test
    fun aRateOnTheEdgeDoesNotFlickerIt() {
        left = 1000f
        climb(90f, 20); assertFalse(time.on)
        climb(110f, 1); assertTrue(time.on)
        climb(85f, 20); assertTrue(time.on)
        climb(75f, 1); assertFalse(time.on)
    }

    @Test
    fun movingAwayOrNotFlownShowsNone() {
        left = 1000f
        climb(-500f, 20)
        assertFalse(time.on); assertEquals(0f, time.presence, 0f)
        climb(500f, 20)
        assertTrue(time.on && time.presence > .99f)
        climb(500f, 1, flown = false)
        assertTrue(!time.on && time.presence > .8f)
        climb(500f, 6, flown = false)
        assertEquals(0f, time.presence, 0f)
    }

    @Test
    fun nothingAbsurd() {
        left = 5000f
        climb(150f, 20)
        assertFalse("past half an hour", time.on)
        time.reset(); left = 100f
        climb(1000f, 1); assertTrue(time.on); assertEquals(6, time.shown)
        climb(1000f, 59); assertTrue(time.on); assertEquals(3, time.shown)
        climb(1000f, 12); assertFalse("under 2.5 s it goes", time.on)
        time.reset(); left = 60f
        climb(1000f, 2); assertFalse("under four seconds it does not come", time.on)
    }

    @Test
    fun aTurnAndTheClockAsThePanelWritesIt() {
        time.step(true, -60f, -3f, .5f, .5f, .05f)
        assertTrue(time.on); assertEquals(20, time.shown)
        assertEquals("0:20", written(20))
        assertEquals("3:05", written(185))
        assertEquals("12:00", written(720))
        assertEquals(15.4f, TimeToGo.bankLimit(100f), .1f)
        assertEquals(20f, TimeToGo.bankLimit(Float.NaN), 0f)
    }
}
