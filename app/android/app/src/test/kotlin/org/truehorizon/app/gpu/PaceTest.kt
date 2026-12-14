package org.truehorizon.app.gpu

import org.junit.Assert.assertEquals
import org.junit.Test

/** The picture's steps down and back up when the GPU falls behind the screen (Pace.kt). */
class PaceTest {
    private fun run(p: Pace, seconds: Int, asked: Float, drawn: Float): Int {
        var changes = 0
        repeat(seconds) { if (p.second(asked, drawn) != 0) changes++ }
        return changes
    }

    @Test fun keepingUpChangesNothing() {
        val p = Pace()
        assertEquals(0, run(p, 600, 60f, 60f))
        assertEquals(0, run(p, 600, 120f, 114f))
        assertEquals(0, p.behind)
    }

    @Test fun fiveSlowSecondsTakeOneStep() {
        val p = Pace()
        assertEquals(0, run(p, 4, 60f, 40f))
        assertEquals(0, p.behind)
        assertEquals(1, p.second(60f, 40f))
        assertEquals(1, p.behind)
    }

    @Test fun aShortStumbleIsForgiven() {
        val p = Pace()
        repeat(20) { run(p, 4, 60f, 30f); run(p, 1, 60f, 60f) }
        assertEquals(0, p.behind)
    }

    @Test fun neverBelowTheLastStep() {
        val p = Pace()
        run(p, 100, 60f, 20f)
        assertEquals(2, p.behind)
    }

    @Test fun backUpOnceThenHeld() {
        val p = Pace()
        run(p, 5, 60f, 40f)
        assertEquals(1, p.behind)
        assertEquals(0, run(p, 59, 60f, 60f))
        assertEquals(-1, p.second(60f, 60f))
        assertEquals(0, p.behind)
        // Behind again after being let back up: down, and it stays there however long it then keeps up.
        run(p, 5, 60f, 40f)
        assertEquals(1, p.behind)
        assertEquals(0, run(p, 3600, 60f, 60f))
        assertEquals(1, p.behind)
    }

    @Test fun aScreenNotAskingIsNotJudged() {
        val p = Pace()
        assertEquals(0, run(p, 100, 2f, 0f))
        assertEquals(0, p.behind)
    }

    @Test fun aPauseStartsTheCountAgain() {
        val p = Pace()
        run(p, 4, 60f, 40f)
        p.pause()
        assertEquals(0, run(p, 4, 60f, 40f))
        assertEquals(0, p.behind)
    }
}
