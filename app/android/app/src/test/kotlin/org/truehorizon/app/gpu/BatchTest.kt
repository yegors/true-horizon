package org.truehorizon.app.gpu

import org.junit.Assert.assertEquals
import org.junit.Test

/** The batch's count of what it has written must be what it has written: every range is drawn by that count. */
class BatchTest {
    private fun check(name: String, draw: (Batch) -> Unit) {
        val b = Batch()
        b.begin(1000, 500)
        draw(b)
        assertEquals("$name: indices counted and written", b.triangleCount * 3, b.indices.position() / 4)
        assertEquals("$name: vertices counted and written", b.vertexCount, b.vertices.position() / Batch.STRIDE)
    }

    @Test
    fun everyShapeCountsWhatItWrites() {
        val p = floatArrayOf(10f, 10f, 90f, 10f, 90f, 30f, 100f, 40f, 90f, 50f, 90f, 80f, 10f, 80f)
        check("box") { it.box(1f, 2f, 30f, 40f, 4f, -1) }
        check("soft box") { it.box(1f, 2f, 30f, 40f, 4f, -1, feather = 6f) }
        check("glass") { it.glass(1f, 2f, 30f, 40f, 4f, -1, 4f, 5f) }
        check("scene") { it.scene(0f, 0f, 100f, 50f, 0f, 0f, 1f, 1f) }
        check("shade") { it.shade(0f, 0f, 100f, 50f, -1, 0) }
        check("line") { it.line(0f, 0f, 100f, 50f, 2f, -1, glow = 3f) }
        check("fading line") { it.fadeLine(0f, 0f, 100f, 50f, 2f, -1, 0) }
        check("open path") { it.path(p, 7, 2f, -1) }
        check("closed path") { it.path(p, 7, 2f, -1, closed = true) }
        check("arc") { it.arc(50f, 50f, 40f, -60f, 120f, 2f, -1) }
        check("fill") { it.fill(p, 4, -1) }
        check("triangle") { it.triangle(0f, 0f, 10f, 0f, 5f, 8f, -1) }
        check("quad") { it.quad(0f, 0f, 10f, 0f, 10f, 8f, 0f, 8f, -1) }
    }
}
