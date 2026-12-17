package org.truehorizon.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.truehorizon.app.link.AirTemp
import org.truehorizon.app.link.Chip
import org.truehorizon.app.link.Flight
import org.truehorizon.app.link.GpsFlag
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
 * green and its nearness, the speed tape's trend bar, the chips and the heading's source, the attitude's three
 * states, the outside air's cell, the GPS chip, the TRK head, the altimeter card's GPS setting and the alert list's
 * times. The panel's own example packets (tests/data/phone) with these fields set where the tables in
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
        // Ice for what was chosen, amber for every fault. DRIVING, sent since version 7, is chosen, in ice on the panel.
        val chosen = PanelChips.BITS.filter { it and PanelChips.CHOSEN != 0 }.map { PanelChips.WORDS[PanelChips.BITS.indexOf(it)] }
        assertEquals(listOf("DRIVING", "SIM PAUSED", "SIM", "TERRAIN INHIBIT", "LANDING HERE"), chosen)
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

    @Test
    fun theWordsCarryTheGpsChipTheTrackAndTheCardsGpsSetting() {
        val w = Words().apply { read(packet("words"), 0) }
        // A 3D fix with SBAS in the panel's simulator: the satellite in ink, the count and SBAS, and no words.
        assertEquals(GpsFlag.Shown or GpsFlag.Count or GpsFlag.Sbas, w.gpsFlags)
        assertEquals(Tone.Ink, w.gpsTone)
        assertEquals("", w.gpsWords)
        assertEquals(12, w.gpsCount)
        // The track at the strip's right end, as the panel writes its TRK head.
        assertEquals("TRK", w.trackHead[0].label)
        assertTrue(w.trackHead[0].value.endsWith("°"))
        assertEquals(Tone.Ink, w.trackHead[0].valueTone)
        // The card's GPS key (SNS-165): the setting it dials in, and how far it may be out, faint.
        assertEquals(2992, w.baroGps)
        assertEquals("±0.20", w.baroGpsWord)
        assertEquals(Tone.Faint, w.baroGpsTone)
        // TERRAIN N/A is up in the simulator, which has no terrain store, and timed from when it came; SIM is the
        // top right's, and not timed.
        val f = Flight().apply { read(packet("flight"), 0) }
        assertTrue(f.chips and Chip.TerrainNotAvailable != 0 && f.chips and Chip.Sim != 0)
        assertTrue(w.chipSince[Chip.TerrainNotAvailable.countTrailingZeroBits()] in 1..w.panelMs)
        assertEquals(0L, w.chipSince[Chip.Sim.countTrailingZeroBits()])
    }

    @Test
    fun theOutsideAirCellIsWhatThePanelWrites() {
        val f = Flight().apply { read(packet("flight"), 0) }
        // From the SHT41: a figure, in ink.
        assertEquals(AirTemp.Sht41 or AirTemp.Measured, f.airTemp)
        assertTrue(f.valid and Valid.OutsideAir != 0)
        assertEquals(1 shl 6, AirTemp.Measured)
        assertEquals(1 shl 7, AirTemp.Amber)
    }

    @Test
    fun theSimulatorIsAtTheTopRightAndTheRestAreTheAlertList() {
        assertEquals(Chip.Driving or Chip.Sim or Chip.SimPaused, PanelChips.MODES)
        assertEquals(1 shl 13, Chip.Driving)
        val list = PanelChips.BITS.filter { it and PanelChips.MODES == 0 }.map { PanelChips.WORDS[PanelChips.BITS.indexOf(it)] }
        // The panel's order (alertListRows): the attitude's, the heading's, the position's, the terrain's, then the modes.
        assertEquals(listOf("ATT DISAGREE", "HDG DISAGREE", "HDG GPS", "HDG COMPASS", "DR", "NO POSITION", "GPS INTERFERENCE",
            "TERRAIN FAIL", "TERRAIN N/A", "TERRAIN INHIBIT", "LANDING HERE"), list)
    }
}
