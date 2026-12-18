package org.truehorizon.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.truehorizon.app.link.Tone

/**
 * The app's alert log, kept as the panel keeps its own (AlertLog in firmware/panel/FlightScreen.h): what came, when,
 * when it went and for how long, newest first, the last 64, with the times written as the panel writes them.
 */
class AlertLogTest {
    private fun AlertLog.frame(now: Long, clock: Int = -1, vararg up: Triple<String, Boolean, Long>) {
        begin()
        for ((text, banner, since) in up) up(text, Tone.Amber, banner, since)
        end(now, clock)
    }

    @Test
    fun aRowIsOpenedOnceAndClosedWhenItGoes() {
        val log = AlertLog()
        log.frame(10_000, -1, Triple("DR", false, 0L))
        log.frame(11_000, -1, Triple("DR", false, 0L))
        assertEquals(1, log.count)
        val e = log.newest(0)
        assertTrue(e.open)
        assertEquals(10_000L, e.onAt)
        log.frame(15_000)
        assertFalse(e.open)
        assertEquals(15_000L, e.offAt)
        // Up again: another event, the newest first.
        log.frame(20_000, -1, Triple("DR", false, 0L))
        assertEquals(2, log.count)
        assertTrue(log.newest(0).open)
        assertFalse(log.newest(1).open)
    }

    @Test
    fun eachIsTimedFromWhenThePanelSaysItCame() {
        val log = AlertLog()
        log.frame(10_000, 3600, Triple("HDG GPS", false, 4_000L), Triple("TERRAIN", true, 9_500L))
        val row = log.openOne("HDG GPS", false)!!
        assertEquals(4_000L, row.onAt)
        assertEquals(3594, row.onClock)
        assertEquals(9_500L, log.openOne("TERRAIN", true)!!.onAt)
        // The banner's words and a row's are two events, as on the panel.
        assertNull(log.openOne("TERRAIN", false))
        // A time after now is not taken: it is from before the panel started again.
        log.frame(10_000, 3600, Triple("HDG GPS", false, 4_000L), Triple("TERRAIN", true, 9_500L), Triple("DR", false, 99_000L))
        assertEquals(10_000L, log.openOne("DR", false)!!.onAt)
        // Seen before the panel said when it came (its Words a frame behind): the panel's time is taken once it comes,
        // and kept.
        log.frame(10_500, 3600, Triple("HDG COMPASS", false, 0L))
        assertEquals(10_500L, log.openOne("HDG COMPASS", false)!!.onAt)
        log.frame(11_000, 3600, Triple("HDG COMPASS", false, 10_200L))
        assertEquals(10_200L, log.openOne("HDG COMPASS", false)!!.onAt)
        log.frame(11_500, 3600, Triple("HDG COMPASS", false, 10_300L))
        assertEquals(10_200L, log.openOne("HDG COMPASS", false)!!.onAt)
        // Came before midnight, seen after: the clock goes back into the day before.
        log.frame(30_000, 10, Triple("NO POSITION", false, 10_000L))
        assertEquals(86_400 - 10, log.openOne("NO POSITION", false)!!.onClock)
    }

    @Test
    fun whatWasUpIsClosedWhenThePanelIsNoLongerHeard() {
        val log = AlertLog()
        log.frame(10_000, -1, Triple("DR", false, 0L), Triple("PULL UP", true, 0L))
        log.closeAll(12_000, 7)
        for (i in 0 until log.count) {
            assertFalse(log.newest(i).open)
            assertEquals(12_000L, log.newest(i).offAt)
            assertEquals(7, log.newest(i).offClock)
        }
    }

    @Test
    fun itKeepsTheLast64() {
        val log = AlertLog()
        for (i in 0 until 70) log.frame(1_000L * (i + 1), -1, Triple("ALERT $i", true, 0L))
        assertEquals(AlertLog.CAPACITY, log.count)
        assertEquals("ALERT 69", log.newest(0).text)
        assertEquals("ALERT 6", log.newest(63).text)
    }

    @Test
    fun timesAreWrittenAsThePanelWritesThem() {
        assertEquals("0:42", AlertLog.durationText(42_400))
        assertEquals("12:05", AlertLog.durationText(725_000))
        assertEquals("1:02:33", AlertLog.durationText(3_753_000))
        assertEquals("0:00", AlertLog.durationText(-5))
        assertEquals("14:22:07", AlertLog.timeText(14 * 3600 + 22 * 60 + 7, 0))
        assertEquals("00:00:09", AlertLog.timeText(9, 123_456))
        assertEquals("+0:01:05", AlertLog.timeText(-1, 65_000))
        assertEquals("+12:00:00", AlertLog.timeText(-1, 43_200_000))
    }
}
