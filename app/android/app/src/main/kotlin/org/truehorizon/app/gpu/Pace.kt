package org.truehorizon.app.gpu

/**
 * Keeping up with the screen. Fewer pictures drawn than the screen asks for means the GPU is behind (Stage
 * leaves a frame out whole when it is). Five such seconds on end and the picture goes down a step, as it does
 * for a hot phone: a smooth display matters more than a sharp outside view. After a full minute of keeping up
 * it is let back up, once; if it falls behind again it stays down for this run, so the picture never hunts
 * up and down.
 */
class Pace(private val most: Int = 2) {
    /** How many steps the picture is held down: 0 to `most`. */
    var behind = 0; private set
    private var slow = 0
    private var good = 0
    private var raisedOnce = false
    private var held = false

    /** A stretch that does not count has begun (a start, the ground being read in, the view hidden). */
    fun pause() { slow = 0 }

    /** One second's figures. Returns 1 when the picture goes down a step, -1 when it comes back up, else 0. */
    fun second(asked: Float, drawn: Float): Int {
        // A screen asking for next to nothing is one that is not being drawn to: nothing to judge.
        if (asked < 20f) { slow = 0; return 0 }
        if (drawn < asked * .8f) { slow++; good = 0 } else { good++; if (drawn > asked * .93f) slow = 0 }
        if (slow >= 5 && behind < most) {
            behind++; slow = 0; good = 0
            if (raisedOnce) held = true
            return 1
        }
        if (good >= 60 && behind > 0 && !held) {
            behind--; good = 0; raisedOnce = true
            return -1
        }
        return 0
    }
}
