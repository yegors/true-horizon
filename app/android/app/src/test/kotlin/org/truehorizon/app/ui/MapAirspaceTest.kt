package org.truehorizon.app.ui

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Airspace as the map reads it from the panel's reader: which side of an outline a place is, how a
 * limit is written for each way a limit can be given, where a leg is over an airspace, and what is
 * made of the reader's numbers. The airspace here is written by hand, east of Seattle.
 */
class MapAirspaceTest {
    private fun millionths(degrees: Double) = Math.round(degrees * 1e6).toInt()

    /** A ring of (latitude, longitude) corners in degrees, as the store has one. */
    private fun ring(vararg corners: Double) = IntArray(corners.size) { millionths(corners[it]) }

    /** A box of airspace, turned with the airspace on its left: south-west, south-east, north-east, north-west. */
    private fun box(south: Double, west: Double, north: Double, east: Double) = ring(south, west, south, east, north, east, north, west)

    private fun volume(kind: Int = AirKind.ClassC, flags: Int = 0, floorFt: Int = 0, ceilingFt: Int = 4000, record: Int = 0,
                       rings: Array<IntArray> = arrayOf(box(47.0, -122.0, 48.0, -121.0))): AirVolume {
        var south = Int.MAX_VALUE; var west = Int.MAX_VALUE; var north = Int.MIN_VALUE; var east = Int.MIN_VALUE
        for (r in rings) for (i in 0 until r.size / 2) {
            south = minOf(south, r[2 * i]); north = maxOf(north, r[2 * i]); west = minOf(west, r[2 * i + 1]); east = maxOf(east, r[2 * i + 1])
        }
        return AirVolume(record, kind, flags, floorFt, ceilingFt, 0, south, west, north, east, (south + north) / 2, (west + east) / 2, rings)
    }

    @Test
    fun aPlaceIsInsideItsOutlineAndOutsideItsHole() {
        // A degree square with a hole in its middle, the hole turned the other way.
        val hole = ring(47.4, -121.6, 47.6, -121.6, 47.6, -121.4, 47.4, -121.4)
        val v = volume(rings = arrayOf(box(47.0, -122.0, 48.0, -121.0), hole))
        assertTrue(v.contains(millionths(47.2), millionths(-121.8)))
        assertTrue(v.contains(millionths(47.9), millionths(-121.1)))
        assertFalse("in the hole", v.contains(millionths(47.5), millionths(-121.5)))
        assertFalse("west of it", v.contains(millionths(47.5), millionths(-122.1)))
        assertFalse("north of it", v.contains(millionths(48.1), millionths(-121.5)))
        // Outside its box, but level with a corner: no side is counted twice.
        assertFalse(v.contains(millionths(47.0), millionths(-122.5)))
    }

    @Test
    fun aPlaceInsideANotchIsOutside() {
        // An L: the north-east quarter of the square is not airspace.
        val v = volume(rings = arrayOf(ring(47.0, -122.0, 47.0, -121.0, 47.5, -121.0, 47.5, -121.5, 48.0, -121.5, 48.0, -122.0)))
        assertTrue(v.contains(millionths(47.25), millionths(-121.25)))
        assertTrue(v.contains(millionths(47.75), millionths(-121.75)))
        assertFalse(v.contains(millionths(47.75), millionths(-121.25)))
    }

    @Test
    fun theEdgeIsMeasuredInMiles() {
        val v = volume()
        // A tenth of a degree of latitude south of its south side: six miles.
        assertEquals(6f, v.edgeNm(millionths(46.9), millionths(-121.5)), .05f)
        // From its middle the nearest sides are those east and west, half a degree of longitude at 47.5 N.
        assertEquals(30 * Math.cos(Math.toRadians(47.5)).toFloat(), v.edgeNm(millionths(47.5), millionths(-121.5)), .1f)
    }

    @Test
    fun aLimitIsWrittenForEachWayItIsGiven() {
        // Above sea level.
        val msl = volume(floorFt = 3000, ceilingFt = 10000)
        assertEquals("3,000 ft", msl.limitFeet(false)); assertEquals("10,000 ft", msl.limitFeet(true))
        assertEquals("30", msl.limitHundreds(false)); assertEquals("100", msl.limitHundreds(true))
        assertEquals("3,000", msl.limitBare(false)); assertEquals("3,000–10,000", msl.limits)
        // From the surface.
        val surface = volume(flags = AirFlag.FloorAgl, floorFt = 0, ceilingFt = 2500)
        assertEquals("surface", surface.limitFeet(false)); assertEquals("SFC", surface.limitHundreds(false)); assertEquals("SFC", surface.limitBare(false))
        assertEquals("25", surface.limitHundreds(true)); assertEquals("SFC–2,500", surface.limits)
        assertTrue(surface.fromSurface)
        // Above the ground.
        val agl = volume(flags = AirFlag.FloorAgl or AirFlag.CeilingAgl, floorFt = 1200, ceilingFt = 2949)
        assertEquals("1,200 ft AGL", agl.limitFeet(false)); assertEquals("12 AGL", agl.limitHundreds(false)); assertEquals("1,200 AGL", agl.limitBare(false))
        assertEquals("29 AGL", agl.limitHundreds(true))
        assertFalse(agl.fromSurface); assertTrue(agl.followsGround)
        // A flight level, given in feet.
        val level = volume(flags = AirFlag.FloorLevel or AirFlag.CeilingLevel, floorFt = 6000, ceilingFt = 18000)
        assertEquals("FL060", level.limitFeet(false)); assertEquals("FL180", level.limitHundreds(true)); assertEquals("FL060–FL180", level.limits)
        // No ceiling: only a ceiling can be unlimited.
        val open = volume(flags = AirFlag.NoCeiling, floorFt = 500, ceilingFt = 0)
        assertEquals("unlimited", open.limitFeet(true)); assertEquals("UNL", open.limitHundreds(true)); assertEquals("UNL", open.limitBare(true))
        assertEquals("500 ft", open.limitFeet(false)); assertEquals("5", open.limitHundreds(false))
        // Hundreds are rounded, as the panel's.
        assertEquals("25", volume(ceilingFt = 2549).limitHundreds(true)); assertEquals("26", volume(ceilingFt = 2550).limitHundreds(true))
    }

    @Test
    fun limitsStandOverTheGroundTheyAreGivenAbove() {
        val agl = volume(flags = AirFlag.FloorAgl or AirFlag.CeilingAgl, floorFt = 1200, ceilingFt = 3000)
        assertEquals(1700f, agl.floorAt(500f), 0f); assertEquals(3500f, agl.ceilingAt(500f), 0f)
        val msl = volume(floorFt = 3000, ceilingFt = 10000)
        assertEquals(3000f, msl.floorAt(500f), 0f); assertEquals(10000f, msl.ceilingAt(500f), 0f)
        // From the surface is under any ground, and no ceiling over any height.
        assertTrue(volume(flags = AirFlag.FloorAgl).floorAt(14000f) < -1e5f)
        assertTrue(volume(flags = AirFlag.NoCeiling).ceilingAt(0f) > 1e5f)
    }

    @Test
    fun theKindSetsTheLineAndTheWords() {
        assertEquals(AirLine.Heavy, volume(AirKind.ClassB).line)
        assertEquals(AirLine.Solid, volume(AirKind.ClassC).line)
        assertEquals(AirLine.Dashed, volume(AirKind.ClassD).line)
        for (kind in intArrayOf(AirKind.Restricted, AirKind.Prohibited, AirKind.Danger)) {
            assertEquals(AirLine.Ticked, volume(kind).line); assertTrue(volume(kind).keepOut); assertTrue(volume(kind).matters)
        }
        for (kind in intArrayOf(AirKind.Warning, AirKind.Alert, AirKind.Advisory, AirKind.Moa)) {
            assertEquals(AirLine.Fine, volume(kind).line); assertFalse(volume(kind).matters)
        }
        val zone = volume(AirKind.ClassD, flags = AirFlag.ControlZone).apply { ident = "KRNT"; name = "Renton"; detail = "Tower" }
        assertEquals("D", zone.tag); assertEquals("Renton", zone.title); assertEquals("Class D", zone.kindWords); assertEquals("Control zone", zone.partWords)
        val area = volume(AirKind.Restricted).apply { ident = "R-6714A"; name = "Yakima"; detail = "US Army" }
        assertEquals("R-6714A", area.tag); assertEquals("R-6714A", area.title); assertEquals("Yakima · US Army", area.second); assertEquals("", area.partWords)
    }

    @Test
    fun aFrequencyIsWrittenAsThePanelWritesIt() {
        assertEquals("126.30", megahertz(26300))
        assertEquals("118.275", megahertz(18275))
        assertEquals("120.00", megahertz(20000))
        // The store's own frequency first; else the tower's from the navigation database, and it is called the tower's.
        val own = volume().apply { detail = "Seattle Approach" }
        assertEquals(0, own.frequencyKhz)
        own.towerKhz = 24700
        assertEquals(24700, own.frequencyKhz); assertEquals("Tower", own.frequencyWords)
        val approach = AirVolume(0, AirKind.ClassB, 0, 3000, 10000, 26300, 0, 0, 1, 1, 0, 0, arrayOf(box(0.0, 0.0, 1e-6, 1e-6))).apply { detail = "Seattle Approach" }
        assertEquals(26300, approach.frequencyKhz); assertEquals("Approach", approach.frequencyWords)
    }

    @Test
    fun aLegCrossesASlabWhereItIsOverIt() {
        val v = volume()
        // Northward from a tenth of a degree south of it, up its middle: over it from 6 NM to 66 NM.
        val through = v.passage(46.9, -121.5, 0f, 100f)
        assertEquals(2, through.size)
        assertEquals(6f, through[0], .05f); assertEquals(66f, through[1], .05f)
        // The same leg cut short inside it ends over it.
        val into = v.passage(46.9, -121.5, 0f, 20f)
        assertArrayEquals(floatArrayOf(6f, 20f), into, .05f)
        // Starting inside, it is over it from the start.
        val from = v.passage(47.5, -121.5, 0f, 100f)
        assertEquals(2, from.size)
        assertEquals(0f, from[0], 0f); assertEquals(30f, from[1], .05f)
        // Away from it, or past it to one side, never.
        assertEquals(0, v.passage(46.9, -121.5, 180f, 100f).size)
        assertEquals(0, v.passage(46.9, -122.5, 0f, 100f).size)
        // Short of it, not yet.
        assertEquals(0, v.passage(46.9, -121.5, 0f, 5f).size)
    }

    @Test
    fun aLegCrossesAHoleInTwoStretches() {
        val hole = ring(47.4, -121.6, 47.6, -121.6, 47.6, -121.4, 47.4, -121.4)
        val v = volume(rings = arrayOf(box(47.0, -122.0, 48.0, -121.0), hole))
        val s = v.passage(46.9, -121.5, 0f, 100f)
        assertEquals(4, s.size)
        assertEquals(6f, s[0], .05f); assertEquals(30f, s[1], .05f); assertEquals(42f, s[2], .05f); assertEquals(66f, s[3], .05f)
    }

    @Test
    fun aLegEastwardIsMeasuredAlongItself() {
        val v = volume()
        // Eastward along 47.5 N from a degree west of its west side: a degree of longitude there is 60 cos(47.5) miles.
        val mile = 60 * Math.cos(Math.toRadians(47.5)).toFloat()
        val s = v.passage(47.5, -123.0, 90f, 200f)
        assertEquals(2, s.size)
        assertEquals(mile, s[0], .1f); assertEquals(2 * mile, s[1], .1f)
    }

    @Test
    fun inPlayIsWhereTheFlightIsOrIsGoing() {
        val shelf = volume(floorFt = 3000, ceilingFt = 10000)
        // Its floor no more than 1,500 ft above the aircraft.
        assertTrue(shelf.inPlay(1500f, Float.NaN)); assertFalse(shelf.inPlay(1400f, Float.NaN))
        // Or above the altitude asked of the director.
        assertTrue(shelf.inPlay(1000f, 2500f))
        // Its ceiling no more than 500 ft below.
        assertTrue(shelf.inPlay(10500f, Float.NaN)); assertFalse(shelf.inPlay(10600f, Float.NaN))
        // Once in play it is held by 200 ft.
        assertTrue(shelf.inPlay(1400f, Float.NaN, was = true)); assertFalse(shelf.inPlay(1200f, Float.NaN, was = true))
        // Without an altitude everything is.
        assertTrue(shelf.inPlay(Float.NaN, Float.NaN))
    }

    @Test
    fun theAirspaceOverAPlaceIsListedLowestFirst() {
        val zone = volume(AirKind.ClassD, flags = AirFlag.FloorAgl, floorFt = 0, ceilingFt = 2500, record = 7)
        val low = volume(AirKind.ClassB, floorFt = 3000, ceilingFt = 10000, record = 3)
        val high = volume(AirKind.ClassB, floorFt = 6000, ceilingFt = 10000, record = 5)
        val elsewhere = volume(AirKind.ClassC, record = 9, rings = arrayOf(box(40.0, -100.0, 41.0, -99.0)))
        val set = AirspaceSet(1, 20261029, 20261224, listOf(high, elsewhere, low, zone))
        assertEquals(listOf(7, 3, 5), set.at(millionths(47.5), millionths(-121.5)).map { it.record })
        assertTrue(set.at(millionths(45.0), millionths(-121.5)).isEmpty())
    }

    @Test
    fun theReadersNumbersBecomeAirspace() {
        val a = box(47.0, -122.0, 48.0, -121.0)
        val hole = ring(47.4, -121.6, 47.6, -121.6, 47.6, -121.4, 47.4, -121.4)
        val numbers = intArrayOf(3, 20261029, 20261224, 2,
            // Its number in the store, kind, flags, floor, ceiling, kHz, box, the point inside, rings.
            41, AirKind.ClassB, AirFlag.TerminalArea, 3000, 10000, 26300, 47000000, -122000000, 48000000, -121000000, 47500000, -121800000, 2,
            4, *a, 4, *hole,
            12, AirKind.Restricted, AirFlag.FloorAgl, 0, 5000, 0, 46000000, -121000000, 47000000, -120000000, 46500000, -120500000, 1,
            4, *box(46.0, -121.0, 47.0, -120.0))
        val set = airspaceSet(numbers)!!
        assertEquals(3, set.serial); assertEquals(20261029, set.effective); assertEquals(20261224, set.expires)
        assertEquals(2, set.volumes.size)
        assertArrayEquals(intArrayOf(41, 12), set.records())
        val b = set.volumes[0]
        assertEquals(2, b.rings.size); assertArrayEquals(hole, b.rings[1]); assertEquals(26300, b.khz); assertEquals(-121800000, b.labelLongitude)
        assertFalse(b.contains(47500000, -121500000)); assertTrue(b.contains(47200000, -121800000))
        set.name("SEA\tSeattle\tSeattle Approach\t\tSeattle Class B\t0\nR-6714A\tYakima\tUS Army\tBy NOTAM\tRestricted area R-6714A\t0\n")
        assertEquals("Seattle", b.title); assertEquals("Seattle Class B", b.spoken); assertEquals("Terminal area", b.partWords)
        assertEquals("By NOTAM", set.volumes[1].times); assertEquals("R-6714A", set.volumes[1].tag)
        // Numbers cut short are no airspace at all, not half of one.
        assertNull(airspaceSet(numbers.copyOf(numbers.size - 3)))
        assertNull(airspaceSet(intArrayOf(1, 2)))
        assertTrue(airspaceSet(intArrayOf(1, 20261029, 20261224, 0))!!.volumes.isEmpty())
    }

    @Test
    fun anOldStoreIsExpiredByTheGpsDate() {
        assertFalse(airspaceExpired(20261223, 20261224))
        assertTrue(airspaceExpired(20261224, 20261224))
        assertTrue(airspaceExpired(20270101, 20261224))
        // Without a date nothing is said to be expired.
        assertFalse(airspaceExpired(0, 20261224))
        assertEquals("2026-10-29", airspaceDay(20261029))
    }

    @Test
    fun whereTheAircraftIsByAnAirspace() {
        val shelf = volume(floorFt = 3000, ceilingFt = 10000)
        val inside = millionths(47.5) to millionths(-121.5)
        assertEquals("You are" to "1,200 ft below it", airspaceWhere(shelf, inside.first, inside.second, 1800f))
        assertEquals("You are" to "Inside it", airspaceWhere(shelf, inside.first, inside.second, 4500f))
        assertEquals("You are" to "500 ft above it", airspaceWhere(shelf, inside.first, inside.second, 10500f))
        assertEquals("You are" to "Over or under it", airspaceWhere(shelf, inside.first, inside.second, Float.NaN))
        assertEquals("Its edge" to "6.0 NM", airspaceWhere(shelf, millionths(46.9), millionths(-121.5), 4500f))
        assertEquals("12,500", grouped(12500)); assertEquals("950", grouped(950)); assertEquals("1,000,000", grouped(1000000)); assertEquals("-1,500", grouped(-1500))
    }

    /** The sectors of one airspace are one to the pilot, as on the panel (airspace::related); and the one the panel told of is known by its name. */
    @Test
    fun theSectorsOfOneAirspaceAreKnownAsOne() {
        fun named(kind: Int, record: Int, name: String, ident: String) = volume(kind = kind, record = record).also { it.name = name; it.ident = ident }
        val zone = named(AirKind.ClassC, 1, "Pitt Meadows", "CYPK")
        val over = named(AirKind.ClassC, 2, "Pitt Meadows", "CYPK")
        val other = named(AirKind.ClassC, 3, "Abbotsford", "CYXX")
        val sameNameOtherClass = named(AirKind.ClassD, 4, "Pitt Meadows", "CYPK")
        assertTrue(zone.related(zone)); assertTrue(zone.related(over)); assertTrue(over.related(zone))
        assertFalse(zone.related(other)); assertFalse(zone.related(sameNameOtherClass))
        // Tacoma Narrows' zone and McChord's are both Class D "Tacoma": two airspaces. A sector with no ident is its zone's.
        val narrows = named(AirKind.ClassD, 20, "Tacoma", "TIW")
        assertFalse(narrows.related(named(AirKind.ClassD, 21, "Tacoma", "TCM")))
        assertTrue(narrows.related(named(AirKind.ClassD, 22, "Tacoma", "")))
        // A restricted area's lettered parts, by its number without its last letter.
        val a = named(AirKind.Restricted, 5, "Yakima", "R-6714A")
        val b = named(AirKind.Restricted, 6, "Yakima", "R-6714B")
        val next = named(AirKind.Restricted, 7, "Yakima", "R-6715A")
        val danger = named(AirKind.Danger, 8, "", "R-6714C")
        val alert = named(AirKind.Alert, 9, "", "R-6714D")
        assertTrue(a.related(b)); assertTrue(a.related(danger))
        assertFalse(a.related(next)); assertFalse("an alert area is not one to keep out of", a.related(alert)); assertFalse(a.related(zone))
        // The area with no letter and its lettered part are one; a last letter that follows no figure is part of the ident.
        assertTrue(named(AirKind.Prohibited, 10, "", "P-51").related(named(AirKind.Prohibited, 11, "", "P-51A")))
        assertFalse(named(AirKind.Danger, 12, "", "CYD-A").related(named(AirKind.Danger, 13, "", "CYD-B")))
        // The panel's name for it, which its strip may have cut short; never some other airspace at that number.
        assertTrue(zone.isTold("Pitt Meadows")); assertTrue(zone.isTold("Pitt Mead"))
        assertFalse(zone.isTold("Abbotsford")); assertFalse(zone.isTold("")); assertFalse(zone.isTold("Pi"))
        assertTrue(a.isTold("R-6714A")); assertFalse(a.isTold("Yakima"))
        // A terminal area's shelves share its name and lie together in the store: at the panel's number in another
        // cycle's copy stands another shelf, and only the limits the panel sent tell them apart.
        val shelf = volume(AirKind.ClassB, floorFt = 2000, ceilingFt = 10000, record = 37).also { it.name = "Seattle" }
        val lower = volume(AirKind.ClassB, floorFt = 1800, ceilingFt = 10000, record = 37).also { it.name = "Seattle" }
        assertTrue(shelf.isTold("Seattle", "10,000", "2,000")); assertTrue(shelf.isTold("Seattle"))
        assertFalse("another shelf of the same name at that number", lower.isTold("Seattle", "10,000", "2,000"))
        val surface = volume(AirKind.ClassD, flags = AirFlag.FloorAgl, floorFt = 0, ceilingFt = 2500, record = 7).also { it.name = "Boeing" }
        assertTrue(surface.isTold("Boeing", "2,500", "SFC")); assertFalse(surface.isTold("Boeing", "3,000", "SFC"))
    }

    @Test
    fun anOutlineIsThinnedToWhatTheScreenShows() {
        // A square of 100 pixels with a crowd of points along its first side and one just short of its first corner.
        val p = floatArrayOf(0f, 0f, 1f, 0f, 2f, 0f, 50f, 0f, 100f, 0f, 100f, 100f, 0f, 100f, 0f, 1f)
        val kept = thinRing(p, 8, 2.5f)
        assertEquals(5, kept)
        assertArrayEquals(floatArrayOf(0f, 0f, 50f, 0f, 100f, 0f, 100f, 100f, 0f, 100f), p.copyOf(10), 0f)
        // A speck is nothing to draw.
        assertTrue(thinRing(floatArrayOf(0f, 0f, 1f, 0f, 1f, 1f, 0f, 1f), 4, 2.5f) < 3)
    }
}
