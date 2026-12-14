package org.truehorizon.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.truehorizon.app.link.Chip
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.HeadingSource
import org.truehorizon.app.link.Tone
import org.truehorizon.app.link.Valid
import org.truehorizon.app.link.Words
import org.truehorizon.app.link.WordsFlag
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * What the flight display draws as the panel does, from what the panel tells it: the box's recovery fade, its
 * green and its nearness, the speed tape's trend bar, the chips and the heading's source, and the attitude's
 * three states. The panel's own example packets (tests/data/phone) with these fields set where the tables in
 * docs/systems/phone-link.md put them, read by the app's reader.
 */
class PanelParityTest {
    private val folder = File("../../../tests/data/phone")
    private fun packet(name: String) = ByteBuffer.wrap(File(folder, "$name.bin").readBytes()).order(ByteOrder.LITTLE_ENDIAN)

    @Test
    fun theFlightMessageCarriesTheBoxTheTrendAndTheChips() {
        val b = packet("flight")
        // Offsets from the start of the datagram, the 8-byte header first (phone-link.md, Flight).
        b.putInt(16, b.getInt(16) or Valid.SpeedTrend)
        b.putShort(20, (Chip.HdgGps or Chip.TerrainInhibit or Chip.LandingHere).toShort())
        b.put(74, HeadingSource.Gps.toByte())
        b.put(327, 128.toByte())     // boxUpset
        b.putFloat(328, -7.5f)       // speedTrendKt
        b.put(332, Tone.Amber.toByte())
        b.put(333, 64.toByte())      // boxLit
        b.put(334, 255.toByte())     // boxNear
        val f = Flight().apply { read(b, 0) }
        assertTrue(f.valid and Valid.SpeedTrend != 0)
        assertEquals(-7.5f, f.speedTrendKt)
        assertEquals(Tone.Amber, f.speedTrendTone)
        assertEquals(128, f.boxUpset)
        assertEquals(64, f.boxLit)
        assertEquals(255, f.boxNear)
        assertEquals(HeadingSource.Gps, f.headingSource)
        assertEquals(Chip.HdgGps or Chip.TerrainInhibit or Chip.LandingHere, f.chips)
    }

    @Test
    fun theExampleFlightHasNoTrendAndAWholeBox() {
        // The panel's example, flown with no recovery and a steady speed: nothing of the new fields is set.
        val f = Flight().apply { read(packet("flight"), 0) }
        assertEquals(0, f.valid and Valid.SpeedTrend)
        assertEquals(0, f.boxUpset)
        assertEquals(356, Flight.SIZE)
    }

    @Test
    fun everyChipThePanelSendsHasItsWordsAndColour() {
        val bits = Chip::class.java.declaredFields.filter { it.type == Int::class.javaPrimitiveType && !it.name.startsWith("$") }.map { it.getInt(null) }
        assertEquals("one place in the stack for each chip", bits.sorted(), PanelChips.BITS.sorted())
        assertEquals(PanelChips.BITS.size, PanelChips.WORDS.size)
        for (w in PanelChips.WORDS) assertFalse("$w: the panel's chips have no colon", w.contains(':'))
        assertTrue(PanelChips.WORDS.contains("HDG GPS") && PanelChips.WORDS.contains("HDG COMPASS"))
        // Ice for what was chosen, amber for every fault.
        val chosen = PanelChips.BITS.filter { it and PanelChips.CHOSEN != 0 }.map { PanelChips.WORDS[PanelChips.BITS.indexOf(it)] }
        assertEquals(listOf("SIM PAUSED", "SIM", "TERRAIN INHIBIT", "LANDING HERE"), chosen)
        // The panel's order: the heading's chip under the attitude's, the pilot's own last.
        assertEquals(Chip.AttDisagree, PanelChips.BITS.first())
        assertEquals(Chip.LandingHere, PanelChips.BITS.last())
    }

    @Test
    fun theWordsTellAligningApartFromWaitingAndFailed() {
        val w = Words().apply { read(packet("words"), 0) }
        // The example has an attitude: no line, and neither state.
        assertEquals("", w.viewLine)
        assertEquals(0, w.flags and (WordsFlag.ViewWaiting or WordsFlag.ViewAligning))
        assertTrue("room for the aligning line", Words.SIZE >= 856)
        assertEquals(1 shl 7, WordsFlag.ViewAligning)
    }
}
