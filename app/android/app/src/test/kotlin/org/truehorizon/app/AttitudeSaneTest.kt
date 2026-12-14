package org.truehorizon.app

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The flight display draws an attitude only from a bank and a pitch that can be one. */
class AttitudeSaneTest {
    @Test
    fun anAttitudeWithinItsRangeIsOne() {
        assertTrue(attitudeSane(0f, 0f))
        assertTrue(attitudeSane(-35.5f, 12f))
        // Inverted, and straight up and down: the ends of the range are in it.
        assertTrue(attitudeSane(180f, 90f))
        assertTrue(attitudeSane(-180f, -90f))
    }

    @Test
    fun whatIsNoNumberIsNoAttitude() {
        assertFalse(attitudeSane(Float.NaN, 0f))
        assertFalse(attitudeSane(0f, Float.NaN))
        assertFalse(attitudeSane(Float.POSITIVE_INFINITY, 0f))
        assertFalse(attitudeSane(0f, Float.NEGATIVE_INFINITY))
    }

    @Test
    fun outOfItsRangeIsNoAttitude() {
        assertFalse(attitudeSane(180.5f, 0f))
        assertFalse(attitudeSane(-181f, 0f))
        assertFalse(attitudeSane(0f, 90.5f))
        assertFalse(attitudeSane(0f, -91f))
        assertFalse(attitudeSane(1e9f, 0f))
    }
}
