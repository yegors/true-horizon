"""The phone link's messages, written once.

This file is the single description of every message the panel and the phone app exchange
(docs/systems/phone-link.md). From it come:

  firmware/panel/PhoneWire.h                                    the panel's structures (C++)
  app/android/app/src/main/kotlin/org/truehorizon/app/link/Wire.kt   the app's readers (Kotlin)
  the field tables in docs/systems/phone-link.md, between its two marker comments

Run after changing a message:  python tools/phonelink.py
Check that nothing is stale:   python tools/phonelink.py --check

Every multi-byte value is little-endian. A message is one UDP datagram: the 8-byte header, then
the fields in the order given here, with no padding other than the `pad` fields written out.
Changing the size or meaning of a field means a new VERSION.

A field named `mac` is the message's last, and is its signature: PhoneLink.h and the app's
PanelLink.kt sign and check the bytes before it, and find it by the message's size.
"""
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent

VERSION = 7
PORT = 42086
MAGIC = 0x4854  # "TH" as the bytes arrive

SCALAR = {
    "u8": (1, "uint8_t", "Int"), "i8": (1, "int8_t", "Int"), "u16": (2, "uint16_t", "Int"),
    "i16": (2, "int16_t", "Int"), "u32": (4, "uint32_t", "Long"), "i32": (4, "int32_t", "Int"),
    "f32": (4, "float", "Float"), "f64": (8, "double", "Double"),
}

# ---- Sets of named values ---------------------------------------------------------------------
# name: (kind, [(member, value, meaning)]). `bits` values are bit numbers.
ENUMS = {
    "Type": ("enum", [
        ("Flight", 1, "Panel to app, 50 a second: everything the flight display reads"),
        ("Nav", 2, "Panel to app, 2 a second: the leg, the plan, the approach, airspace ahead"),
        ("Path", 3, "Panel to app, 2 a second and on change: the flight director's path to fly"),
        ("Glide", 5, "Panel to app, 1 a second: the engine-out picture"),
        ("Status", 6, "Panel to app, 1 a second: aircraft profile, settings, pod, data on the card"),
        ("AlertDetail", 7, "Panel to app, 2 a second and on change: the alert and its second line"),
        ("Procedure", 8, "Panel to app, 1 a second while an approach is flown: its fixes"),
        ("Pack", 9, "Panel to app, every 4 seconds for each pack and twice a second for one being fetched: a file on the card the phone may fetch"),
        ("Chunk", 10, "Panel to app, while a pack is fetched: one piece of it"),
        ("Words", 11, "Panel to app, 2 a second and on change: what the panel writes on its flight display, ready to draw"),
        ("GroundPiece", 12, "Panel to app, while the phone wants terrain: one piece of a chunk of the terrain store, packed (TerrainCodec.h)"),
        ("GroundStore", 13, "Panel to app, every 2 seconds: the terrain store on the card, and how the panel is serving it to the phone"),
        ("Ack", 16, "Panel to app: the answer to one command"),
        ("Pong", 17, "Panel to app: the answer to a ping, for matching the two clocks"),
        ("Welcome", 18, "Panel to app: the answer to a hello"),
        ("Hello", 128, "App to panel, signed: start streaming to me"),
        ("Ping", 129, "App to panel, 4 a second: keep streaming, and tell me your clock"),
        ("Command", 130, "App to panel, signed: do one thing"),
        ("Fetch", 131, "App to panel, signed: send these pieces of a pack"),
        ("Want", 132, "App to panel, signed: send these chunks of the terrain store, in this order"),
    ]),
    "Valid": ("bits", [
        ("Attitude", 0, "Bank and pitch are real"),
        ("Heading", 1, "Heading is real"),
        ("Ias", 2, "Indicated airspeed"),
        ("Tas", 3, "True airspeed"),
        ("Gs", 4, "Groundspeed (a GPS fix now)"),
        ("Track", 5, "GPS track"),
        ("Altitude", 6, "Altitude tape"),
        ("Vs", 7, "Vertical speed"),
        ("Load", 8, "Load factor"),
        ("Slip", 9, "Slip angle"),
        ("Turn", 10, "Turn rate"),
        ("Position", 11, "A GPS fix now"),
        ("Place", 12, "Somewhere to measure from: a fix, the last one, or dead reckoning"),
        ("GpsAltitude", 13, "GPS altitude"),
        ("Wind", 14, "A learned wind"),
        ("Clock", 15, "UTC date and time"),
        ("Course", 16, "A direction over the ground to steer by"),
        ("Drift", 17, "Track against heading"),
        ("View", 18, "The outside view may be drawn from viewLatitude, viewLongitude, viewAltitudeM"),
        ("TrueHeading", 19, "trueHeading"),
        ("Marker", 20, "The flight path marker is shown"),
        ("BearingView", 21, "bearingView: where the waypoint is from the nose"),
        ("OutsideAir", 22, "outsideAirC10: the outside air's temperature, from airTemp's source"),
        ("Humidity", 23, "humidity: the SHT41's relative humidity"),
        ("SpeedTrend", 24, "speedTrendKt: the airspeed's trend is shown on the speed tape"),
    ]),
    "AirTemp": ("bits", [
        ("Sht41", 0, "The outside air is from the pod's SHT41"),
        ("PodBox", 1, "From the pod's BMP585, inside the pod: a stand-in"),
        ("Cabin", 2, "From the cabin's pressure sensor: a stand-in"),
        ("Corrected", 3, "The stand-in is corrected by what it read beside the SHT41"),
        ("StandIn", 4, "Say the stand-in at the foot of the airspeed tape: OAT POD BOX, OAT CABIN or OAT ISA"),
        ("StandardDay", 5, "True airspeed is the standard day's, not from a temperature measured"),
        ("Measured", 6, "The OAT cell under the speed column writes `outsideAirC10`: from the SHT41, or from a stand-in once it was compared beside the SHT41, and not the standard day's. Clear: dashes"),
        ("Amber", 7, "The OAT cell's figure is in amber: a stand-in's, as the foot of the airspeed tape says"),
    ]),
    "Chip": ("bits", [
        ("AttDisagree", 0, "ATT DISAGREE"),
        ("DeadReckoning", 1, "DR"),
        ("NoPosition", 2, "NO POSITION"),
        ("GpsInterference", 3, "GPS INTERFERENCE"),
        ("Sim", 4, "SIM"),
        ("SimPaused", 5, "SIM PAUSED"),
        ("TerrainFail", 6, "TERRAIN FAIL"),
        ("TerrainNotAvailable", 7, "TERRAIN N/A"),
        ("HdgDisagree", 8, "HDG DISAGREE"),
        ("HdgGps", 9, "HDG GPS: the compass is left out of the heading"),
        ("HdgCompass", 10, "HDG COMPASS: the GPS is left out of the heading"),
        ("TerrainInhibit", 11, "TERRAIN INHIBIT, in ice: the pilot's inhibit, a mode chosen"),
        ("LandingHere", 12, "LANDING HERE, in ice: the pilot's forced landing, a mode chosen"),
        ("Driving", 13, "DRIVING, in ice, at the top right with SIM: the panel is in a car (drivingMode), and shows no wind. Since version 7"),
    ]),
    "State": ("bits", [
        ("Sim", 0, "The simulator is flying, not the aircraft"),
        ("Paused", 1, "The simulator is paused"),
        ("Booting", 2, "The panel is still starting"),
        ("Flying", 3, "In the air, as the position keeper judges it"),
        ("TerrainWarning", 4, "Ground near the aircraft's height is red, not amber"),
        ("LaserExpected", 5, "Low enough that the laser should be measuring"),
        ("HeightMarked", 6, "The laser's range is over 50 ft more than the height shown"),
        ("HeightCloser", 7, "Something is closer than the ground below"),
        ("TiltLimited", 8, "Banked or pitched too far for the laser"),
        ("CabinStatic", 9, "The cabin sensor stands in for the static port"),
        ("AltDisagree", 10, "The two static sensors disagree"),
        ("HeadingMagnetic", 11, "A calibrated compass heading"),
        ("NorthMagnetic", 12, "Courses and headings are shown magnetic"),
        ("VsCaution", 13, "The vertical speed figure is amber"),
        ("BaroAdvised", 14, "The panel suggests baroSuggested"),
        ("WaitingAltitude", 15, "No altitude yet, still starting (WAIT, not INOP)"),
    ]),
    "HeadingSource": ("enum", [("NoHeading", 0, "None"), ("Magnetic", 1, "Compass"), ("Estimate", 2, "EST"), ("Relative", 3, "REL"),
                               ("Gps", 4, "GPS: magnetic from the GPS track alone, the compass left out or absent")]),
    "LoadRange": ("enum", [("Normal", 0, ""), ("Caution", 1, ""), ("Critical", 2, "")]),
    "TurnZone": ("enum", [("Below", 0, ""), ("Standard", 1, ""), ("Brisk", 2, ""), ("Steep", 3, ""), ("Critical", 4, "")]),
    "TurnFlag": ("bits", [("Bar", 0, "The trend bar is wanted"), ("Written", 1, "The figure is written"), ("Met", 2, "The turn is on the director's notch")]),
    "AltitudeSource": ("enum", [("NoAltitude", 0, ""), ("Static", 1, "The pod's static port"), ("Cabin", 2, "The cabin sensor")]),
    "HeightSource": ("enum", [("NoHeight", 0, ""), ("Laser", 1, ""), ("Gps", 2, "GPS over the terrain store")]),
    "PlaceSource": ("enum", [("NoPlace", 0, ""), ("Fix", 1, "GPS"), ("Last", 2, "The last position"), ("DeadReckoning", 3, "")]),
    "Ring": ("enum", [
        ("NoRing", 0, "No ring is being drawn"),
        ("Escape", 1, "A terrain escape calls: a ring in the escape's colour (boxEscape, boxUrgent) that grows from the box for 700 ms, as the escape begins and every 1.3 s while the marker is out of the box"),
        ("Green", 2, "One green ring that grows from the box for 750 ms: a target captured, or an escape flown and over"),
    ]),
    "HeadGlow": ("enum", [("NoGlow", 0, ""), ("Heading", 1, "The heading strip's head"), ("Altitude", 2, "The altitude column's head"), ("Speed", 3, "The speed column's head")]),
    "AlertLevel": ("enum", [("NoAlert", 0, ""), ("Advisory", 1, ""), ("Caution", 2, ""), ("Warning", 3, "")]),
    "AlertTerrain": ("enum", [("Clear", 0, ""), ("Sink", 1, ""), ("Closing", 2, ""), ("Pull", 3, "")]),
    "AlertCue": ("enum", [("NoCue", 0, ""), ("Left", 1, ""), ("Right", 2, ""), ("Up", 3, ""), ("Down", 4, "")]),
    "Fd": ("bits", [
        ("On", 0, "The flight director is on"),
        ("Valid", 1, "It has an attitude to steer from"),
        ("Capturing", 2, "A climb or descent is under way"),
        ("LevelChange", 3, "FLC is chosen over a rate"),
        ("TunnelShown", 4, "The path to fly is shown"),
        ("TunnelInside", 5, "The aircraft is inside it"),
        ("BoxLock", 6, "The path marker is in the box"),
        ("HeadingLocked", 7, "On the selected heading"),
        ("AltitudeLocked", 8, "On the selected altitude"),
        ("NavLocked", 9, "On course"),
        ("LateralFlashing", 10, "The lateral mode was just lost"),
        ("VerticalFlashing", 11, "The vertical mode was just lost"),
        ("Escaping", 12, "A terrain escape is commanded"),
        ("AltitudeActive", 13, "An altitude change is being tracked"),
        ("HeadingActive", 14, "A heading change is being tracked"),
        ("SpeedLocked", 15, "On the selected speed"),
    ]),
    "Lateral": ("enum", [("Roll", 0, "ROL"), ("Heading", 1, "HDG"), ("Nav", 2, "NAV"), ("Unset", 3, "Nothing set: no bank asked for")]),
    "Vertical": ("enum", [("Pitch", 0, "PIT"), ("VerticalSpeed", 1, "VS"), ("Altitude", 2, "ALT"), ("LevelChange", 3, "FLC"), ("Glide", 4, "GLD"), ("Glidepath", 5, "PATH"),
                          ("Unset", 6, "Nothing set: no climb or descent asked for")]),
    "PathShape": ("enum", [
        ("Tunnel", 0, "Heading and altitude both set: the square tunnel, `halfM` from its middle to each wall"),
        ("Curtain", 1, "Only the way to go is set: two walls along the track, standing on the ground and rising out of sight, with no floor or roof. `up` is unused"),
        ("Level", 2, "Only the altitude is set: one line at that altitude, straight ahead along the track, `halfM` either side of it. `up` is the altitude, as for the tunnel"),
    ]),
    "Escape": ("enum", [("NoEscape", 0, ""), ("Climb", 1, ""), ("Turn", 2, "")]),
    "Power": ("enum", [("Right", 0, ""), ("Add", 1, "Add power"), ("Reduce", 2, "Reduce power")]),
    "Leg": ("bits", [
        ("Active", 0, "A leg is selected"), ("Direct", 1, "It is a direct-to"), ("OriginPending", 2, "Waiting for a position to start from"),
        ("Valid", 3, "There is a position to steer from"), ("Stale", 4, "That is not a fix now"), ("Reckoned", 5, "Dead reckoning"),
        ("NearestKnown", 6, "The nearest aerodrome is known"), ("Eta", 7, "etaHour and etaMinute are set"),
    ]),
    "Approach": ("bits", [
        ("Flown", 0, "An approach is being flown"), ("Valid", 1, ""), ("OnFinal", 2, ""), ("Missed", 3, "Flying the missed approach"),
        ("BelowMinimums", 4, ""), ("Holding", 5, ""), ("PathGuided", 6, "Flown with a vertical path"), ("BelowPath", 7, ""),
    ]),
    "Airspace": ("bits", [
        ("Visible", 0, "What is told of airspace is shown: the strip, or the line"),
        ("KeepOut", 1, "It is airspace to stay out of: amber"),
        ("Close", 2, "The path goes into it within the minute: its edge is firmer, and a bar stands at its left"),
        ("Inside", 3, "The aircraft is in it"),
        ("Stale", 4, "The airspace store's cycle is over: DATA EXPIRED after `airspaceTag`, in amber"),
        ("Gate", 5, "The path goes into it at `airspaceGateLatitude`, `airspaceGateLongitude`, `airspaceGateFt`"),
        ("Told", 6, "`airspaceRecord` is the airspace told of. Set while it fades too, and whatever hides the strip"),
    ]),
    "GlideFlag": ("bits", [
        ("Known", 0, "The glide has been worked out"), ("AnyField", 1, "There is a field to offer"), ("InReach", 2, "The best field is in reach"),
        ("Area", 3, "reachNm is set"), ("Active", 4, "A glide is declared"), ("Judged", 5, "The field glided to has been judged"),
        ("OnSpeed", 6, "At best glide speed"), ("NoticeCaution", 7, "The notice is a caution"),
    ]),
    "Setting": ("bits", [
        ("AutoBrightness", 0, ""), ("Telemetry", 1, "The data line"), ("Ribbon", 2, "Retired: was the course ribbon, gone on 12 December 2026. Never set; not to be used again"), ("Live", 3, "The aircraft's sensors, not the simulator"),
        ("Paused", 4, ""), ("TiltSteering", 5, "The simulator is flown by tilting the panel"), ("Terrain", 6, "The terrain store is in"),
        ("Approaches", 7, "The approach pack is in"), ("AirspaceStore", 8, "The airspace store is in"), ("PodPaired", 9, ""),
        ("PodFresh", 10, "The pod is answering"), ("Booting", 11, ""), ("SimCrashed", 12, ""),
        ("AirspaceView", 13, "Airspace stands in the panel's outside view, and so in the phone's"),
    ]),
    "Tone": ("enum", [
        ("Ink", 0, "White: what is so"), ("Dim", 1, "Grey: a label, or a quiet figure"), ("Faint", 2, "Dark grey: nothing to say"),
        ("Ice", 3, "Pale blue: what the pilot asked for, or the panel at work"), ("Magenta", 4, "Navigation: where to go"),
        ("Green", 5, "Achieved, or well"), ("Amber", 6, "A caution"), ("Red", 7, "A warning"), ("Gold", 8, "This aircraft"),
        ("Reaching", 9, "Ice turning green as the target is reached: mixed by Flight's `speedLit`, `headingLit` or `altitudeLit`, the head's own"),
        ("Escape", 10, "A terrain escape in its alert's colour, amber for the caution and red for the warning: mixed by Flight's `boxUrgent`"),
        ("Flashing", 11, "Amber and Faint in turn, 350 ms each: a mode that was just lost"),
    ]),
    "BarLeft": ("enum", [
        ("Blank", 0, "Nothing: the panel is starting (`Boot`), or no Words yet"),
        ("Nearest", 1, "No leg. `barLabel` above; the aerodromes of `barNear`, nearest first, as many as fit: each its ident large, with an arrow turned to it beside its miles over its bearing, and GLIDE over it in green when within a glide. `barTitle`, `barWhere` and `barMark` are the first of them as one line"),
        ("NoNearest", 2, "No leg and no position yet: `barTitle` over `barWhere`"),
        ("Leg", 3, "An arrow in the title's tone, `barTitle` (the waypoint) large beside it; under it `barWhere`, then a dot and `barWhen` when there is one"),
        ("LegWaiting", 4, "The arrow and `barTitle`; under it `barWhere` in semibold: no position to measure from"),
        ("Step", 5, "An approach: the arrow and `barTitle` (the step flown now) in the title's tone; under it `barWhere`"),
        ("MissedText", 6, "The coded missed approach is done: an amber arrow and `barText`, the plate's words, on two lines across the whole bar"),
    ]),
    "BarRight": ("enum", [
        ("Nothing", 0, "Nothing right of the left part"),
        ("Position", 1, "Retired in version 7 (17 December 2026): was where the position comes from, against the right edge, now the GPS chip (`gpsWords`). Never sent; not to be used again"),
        ("Lines", 2, "After a divider, `barLine` in semibold over `barDetail`"),
        ("Glide", 3, "After a divider, `barFigure` large with `barUnit` after it, or `barLine` when there is no figure; under it `barDetail`, small"),
        ("Progress", 4, "After a divider: `barHead` above; a line from the aircraft's chevron, `barProgress` of the way along, to the waypoint's dot; over the dot `barSideHead`, under it `barSide`; `barThen` under the line's start"),
        ("Minimums", 5, "After a divider, `barHead` over `barLine` in ice, as the MINIMUMS banner is: at the minimums"),
        ("Missed", 6, "After a divider, `barHead` over `barLine`"),
        ("OnPath", 7, "After a divider, `barHead` over `barLine`; against the right edge `barSideHead` over `barSide`"),
        ("Fix", 8, "Retired in version 7 (17 December 2026): was a GPS fix against the right edge, now the GPS chip and the TRK head. Never sent; not to be used again"),
        ("Approach", 9, "After a divider, `barHead` over `barLine`; against the right edge, level with the head, `barSide`"),
    ]),
    "CheckState": ("enum", [
        ("Pending", 0, "Not begun"), ("Working", 1, "Being worked on: pulses"), ("Passed", 2, ""), ("Acquiring", 3, "Well, and still settling: pulses"),
        ("Attention", 4, "Amber"), ("Failed", 5, "Red"),
    ]),
    "WordsFlag": ("bits", [
        ("Boot", 1, "The panel is starting: the bar shows `bootHeadline`, `bootHint` and `bootChecks` in place of navigation"),
        ("BootReady", 2, "Every start-up check has settled"),
        ("ViewWaiting", 3, "No attitude, and the panel has just started: the outside view is dark and waits, with no caution. `viewLine` is written once the attitude is late"),
        ("MinimumsNew", 4, "The minimums were reached in the last 5 s. Still sent; neither screen draws it since the minimums' flashing amber box went"),
        ("Recorder", 5, "The recorder has something to say: an amber dot on the Menu key"),
        ("Gliding", 6, "The engine is out: a tap on the altitude head opens the emergency page"),
        ("ViewAligning", 7, "The attitude is there and still being found, after a restart in a turn: no horizon, `viewLine` in its tone with the working mark, `viewDetail` under it in Dim. Not a failure: no caution"),
    ]),
    "GpsFlag": ("bits", [
        ("Shown", 0, "The GPS chip is drawn, over the bar and left of the height's cell. Not while the panel starts"),
        ("Count", 1, "`gpsCount` is written after the words, in Ink"),
        ("Sbas", 2, "SBAS after the count, in Dim: the fix is corrected"),
    ]),
    "ProcedureFlag": ("bits", [("Final", 0, "The final approach fix"), ("MissedPoint", 1, ""), ("Missed", 2, "Part of the missed approach"), ("Hold", 3, "")]),
    "Result": ("enum", [
        ("Done", 0, "Carried out"), ("BadSignature", 1, "Not signed with this panel's pairing secret"), ("Stale", 2, "Older than a command already taken"),
        ("Unknown", 3, "No such command"), ("Refused", 4, "Understood, and not possible now: see note"), ("BadSession", 5, "Say hello again"),
        ("Challenge", 6, "A hello: say it again with the welcome's `challenge` in it"),
        ("BadVersion", 7, "A hello: the app speaks another version of these messages than the panel"),
    ]),
    "Cmd": ("enum", [
        ("SetBaro", 1, "a: altimeter setting in hundredths of inHg"),
        ("SetHeading", 3, "x: degrees, in the north the display shows. Selects HDG"),
        ("SetAltitude", 4, "a: feet"),
        ("SetRate", 5, "a: 0 for FLC, else feet a minute"),
        ("Pick", 6, "a: one of Pick"),
        ("SetSpeed", 7, "a: knots, indicated"),
        ("Clear", 8, "a: 0 the heading (the leg itself is kept), 1 the altitude, 2 the speed. That target is unset"),
        ("DirectTo", 10, "a: waypoint kind (0 point, 1 aerodrome, 2 navaid, 3 fix); text: identifier; latitude, longitude: where it is"),
        ("EndRoute", 11, "Stop flying the leg"),
        ("FlyApproach", 20, "text: aerodrome; a: approach number in its block; b: join choice, -1 for the usual one; x: the approach's final course, as a check"),
        ("GoAround", 21, ""),
        ("StopApproach", 22, ""),
        ("GlideTo", 30, "text: aerodrome identifier; latitude, longitude: where it is"),
        ("EndGlide", 31, ""),
        ("Simulator", 40, "a: 1 simulator, 0 the aircraft's sensors"),
        ("SimPause", 41, "a: 1 paused, 0 running"),
        ("SimReset", 42, "a: 0 low, 1 high"),
        ("SimThrottle", 43, "x: 0 to 1"),
        ("SimSteer", 44, "x: bank asked for, y: pitch asked for, degrees"),
        ("SimFault", 45, "a: fault number, b: 1 set, 0 clear"),
        ("SimPlace", 46, "Move the simulator. a: 0 jump there, 1 start on the way in to it (aerodromes); b: waypoint kind; text, latitude, longitude: as DirectTo"),
        ("Brightness", 50, "a: -1 dimmer, 1 brighter, 0 toggle automatic"),
        ("Sound", 51, "a: level 0 to 3"),
        ("ShowTelemetry", 52, "a: 1 or 0"),
        ("ShowRibbon", 53, "Retired: was the course ribbon's switch, gone on 12 December 2026. Ignored; not to be used again"),
        ("MarkLog", 60, "Put a mark in the blackbox"),
        ("PackOpen", 70, "a: one of PackKind. b: a number of the phone's own choosing, new for each PackOpen, which the panel's signed Pack carries back in `opener`; its lowest bit set asks for the file to be read through again though its hash is known. Get that file of the card ready to fetch. Sent again for a pack that is open, it changes `opener` and nothing else. Refused while flying"),
        ("PackClose", 71, "a: one of PackKind. The fetch is over"),
    ]),
    "PackKind": ("enum", [
        ("Airspace", 0, "The airspace store, airspace/airspace.bin"),
        ("Approaches", 1, "The approach pack, approach/approaches.bin"),
        ("Runways", 2, "The card's runways, navdata/runways.bin (terrain/ on older cards)"),
        ("Obstacles", 3, "The card's obstacles, obstacles/obstacles.bin (terrain/ on older cards)"),
    ]),
    "GroundKind": ("enum", [
        ("Heights", 0, "The chunk's heights follow, packed, in `pieces` pieces"),
        ("Water", 1, "The store has none there: open water at sea level, as the panel takes it. One piece, no data"),
        ("Failed", 2, "The card could not give it now. Ask again later. One piece, no data"),
        ("Refused", 3, "Not a chunk of this store (a level or place it cannot have). One piece, no data"),
    ]),
    "StoreState": ("enum", [
        ("NoStore", 0, "No card, or no terrain store on it: there is no ground to send"),
        ("Starting", 1, "The card is not read yet"),
        ("Ready", 2, "Chunks may be asked for"),
        ("Faulty", 3, "The store failed its checks (TERRAIN FAIL): nothing is sent from it"),
    ]),
    "StoreFlag": ("bits", [
        ("Sealed", 0, "Every chunk carries the store's own CRC-32, which `sum` is"),
        ("Sparing", 1, "In flight, or perhaps in flight: the card is read for the phone at most once every `everyMs`, and only while the flight display needs nothing from it"),
    ]),
    "PackState": ("enum", [
        ("Absent", 0, "The card has no such file"),
        ("Present", 1, "On the card, and not open"),
        ("Preparing", 2, "Open: the panel is reading it through for its length and hash"),
        ("Ready", 3, "Open: pieces may be asked for"),
        ("Stopped", 4, "The panel closed it: see note"),
    ]),
    "Pick": ("enum", [
        ("Left90", 0, ""), ("Right90", 1, ""), ("Reverse", 2, ""), ("Waypoint", 3, "Direct to the leg's waypoint"), ("FollowLeg", 4, ""), ("Hold", 5, "Hold this heading"),
        ("Level", 6, "Level here"), ("Down1000", 7, ""), ("Down500", 8, ""), ("Up500", 9, ""), ("Up1000", 10, ""), ("Vfr", 11, "The next VFR cruising altitude"),
        ("SpeedHere", 12, "The present airspeed"), ("SpeedClimb", 13, "The profile's cruise climb speed, FLC's going up"), ("SpeedGlide", 14, "Best glide"),
        ("SpeedApproach", 15, "The final approach speed"),
        ("SpeedDescent", 16, "The profile's descent speed, FLC's going down"), ("SpeedBestRate", 17, "VY, best rate of climb"),
    ]),
}

# ---- Structures that repeat inside a message --------------------------------------------------
STRUCTS = {
    "PlanPoint": [
        ("ident", "char[8]", "", "Identifier"),
        ("latitude", "i32", "1e-7 deg", ""),
        ("longitude", "i32", "1e-7 deg", ""),
    ],
    "PathPoint": [
        ("east", "i16", "0.5 m", "East of the origin"),
        ("north", "i16", "0.5 m", "North of the origin (true)"),
        ("up", "i16", "ft", "Above the origin's altitude"),
        ("track", "u16", "0.01 deg", "The path's direction here, true"),
    ],
    "Head": [
        ("label", "char[8]", "", "The small title: SPD, HDG, NAV, ALT, PATH, GLIDE"),
        ("value", "char[10]", "", "What is set: 105, 270°, 2,300. Empty when nothing is: the head writes dashes in Faint"),
        ("labelTone", "u8", "Tone", ""),
        ("valueTone", "u8", "Tone", ""),
    ],
    "GlideField": [
        ("ident", "char[8]", "", "Empty when there is none"),
        ("latitude", "i32", "1e-7 deg", ""),
        ("longitude", "i32", "1e-7 deg", ""),
        ("nm", "f32", "NM", "Distance"),
        ("bearing", "f32", "deg true", ""),
        ("spareFt", "f32", "ft", "Height to spare over it. Not a number when not judged"),
    ],
    "Nearby": [
        ("ident", "char[8]", "", "The aerodrome. Empty past `barNearCount`"),
        ("miles", "char[8]", "", "9.6, 14: the distance in NM, without the unit"),
        ("bearing", "char[8]", "", "298° or 298°T"),
        ("relative", "i16", "deg", "The bearing less the track, right positive, -180..180; 32767 when there is no track"),
        ("glide", "u8", "", "1 when the glide model reaches it"),
        ("pad0", "u8", "", ""),
        ("latitude", "i32", "1e-7 deg", "Where it is, for the app's map"),
        ("longitude", "i32", "1e-7 deg", ""),
    ],
    "Wanted": [
        ("level", "u8", "", "0 to 7: level k has a sample every 3 * 2^k arc-seconds"),
        ("first", "u8", "", "The first piece wanted. 0 for the whole chunk"),
        ("row", "u16", "", "The chunk's row of the level: 256 samples a row, counted from 90° north"),
        ("col", "u16", "", "Its column: 256 samples, counted east from 180° west"),
        ("pad0", "u16", "", ""),
        ("mask", "u8[8]", "", "64 bits, lowest first: bit n set means piece first + n is wanted. All 0 for every piece from `first`"),
    ],
    "ProcedureStep": [
        ("latitude", "i32", "1e-7 deg", ""),
        ("longitude", "i32", "1e-7 deg", ""),
        ("altitudeFt", "i16", "ft", "-32768 when the step has none"),
        ("flags", "u8", "ProcedureFlag", ""),
        ("pad", "u8", "", ""),
        ("name", "char[8]", "", "The fix"),
    ],
}

# ---- The messages -----------------------------------------------------------------------------
# name: (rate, validity rule, [(field, type, unit, meaning)])
MESSAGES = {
    "Flight": ("50 a second", "Signed. Each reading has a bit in `valid`; a reading whose bit is clear must not be shown.", [
        ("panelMs", "u32", "ms", "The panel's clock when this was sent"),
        ("frameMs", "u32", "ms", "The panel's clock when the slow readings were settled (its last frame)"),
        ("valid", "u32", "Valid", "Which readings are real. The panel's own decisions for its dashes"),
        ("chips", "u16", "Chip", "The small notices on the outside view, top to bottom in the order of their bits: amber for a fault, ice for SIM and for a mode the pilot chose"),
        ("state", "u16", "State", ""),
        ("ageAttitude", "u16", "ms", "Age of the attitude when sent. 65535: never"),
        ("ageAir", "u16", "ms", "Age of the pod's last reply (airspeed)"),
        ("ageAltitude", "u16", "ms", "Age of the pressure the altitude is from"),
        ("ageGps", "u16", "ms", "Age of the GPS message"),
        ("ageHeight", "u16", "ms", "Age of the height above ground"),
        ("ageLoad", "u16", "ms", "Age of the accelerometer sample"),
        ("bank", "f32", "deg", "Right wing down positive"),
        ("pitch", "f32", "deg", "Nose up positive"),
        ("bankRate", "f32", "deg/s", "For drawing between messages. Not a number when not known"),
        ("pitchRate", "f32", "deg/s", "For drawing between messages. Not a number when not known"),
        ("turnRate", "f32", "deg/s", "Heading rate, right positive"),
        ("slipDeg", "f32", "deg", "Positive: the brick sits right of the pointer"),
        ("load", "f32", "g", "Load factor"),
        ("heading", "f32", "deg", "In the north the display shows"),
        ("trueHeading", "f32", "deg true", "For the outside view. The GPS track stands in for an uncalibrated compass"),
        ("headingLegend", "i16", "deg", "The whole number written in the heading box"),
        ("headingSource", "u8", "HeadingSource", ""),
        ("loadRange", "u8", "LoadRange", ""),
        ("turnCueRate", "f32", "deg/s", "The filtered rate the turn cue shows"),
        ("turnFigure", "f32", "deg/s", "The figure written beside it"),
        ("turnWanted", "f32", "deg/s", "The rate of turn the director asks for. Not a number when it asks for none"),
        ("turnPresence", "u8", "0..255", "The trend bar's strength"),
        ("turnStandardLit", "u8", "0..255", "The standard-rate gate's strength"),
        ("turnZone", "u8", "TurnZone", ""),
        ("turnFlags", "u8", "TurnFlag", ""),
        ("turnWantedShow", "u8", "0..255", "The notch's strength"),
        ("airTemp", "u8", "AirTemp", "Where the outside air's temperature, and so tasKt, is from. 0 from a panel before it was sent"),
        ("outsideAirC10", "i16", "0.1 C", "The outside air's temperature, still air"),
        ("iasKt", "f32", "kt", "Indicated airspeed, as the panel's tape reads it: the pod's, eased over half a second"),
        ("tasKt", "f32", "kt", "True airspeed"),
        ("altFt", "f32", "ft", "Indicated altitude, at the altimeter setting"),
        ("vsFpm", "f32", "ft/min", "Vertical speed"),
        ("baro", "u16", "0.01 inHg", "The altimeter setting"),
        ("baroSuggested", "u16", "0.01 inHg", "What GPS altitude suggests. 0 when none"),
        ("altitudeSource", "u8", "AltitudeSource", ""),
        ("heightSource", "u8", "HeightSource", "What the height above ground is from"),
        ("refRotate", "u8", "0..255", "Strength of the R mark on the speed tape"),
        ("refClimb", "u8", "0..255", "Strength of the Y mark"),
        ("refApproach", "u8", "0..255", "Strength of the REF mark"),
        ("fixType", "u8", "", "0 none, 2 2D, 3 3D"),
        ("satellites", "u8", "", "Satellites used"),
        ("placeSource", "u8", "PlaceSource", ""),
        ("heightFt", "f32", "ft", "Height above ground"),
        ("iasWord", "char[10]", "", "Why there is no airspeed (WAIT, POD LOST, INOP ...). LIVE when there is"),
        ("heightWord", "char[10]", "", "Why there is no height (WAIT, NO ECHO, TILT LIM ...)"),
        ("latitude", "i32", "1e-7 deg", "The GPS fix"),
        ("longitude", "i32", "1e-7 deg", "The GPS fix"),
        ("placeLatitude", "i32", "1e-7 deg", "The position everything measures from"),
        ("placeLongitude", "i32", "1e-7 deg", ""),
        ("placeUncertaintyNm", "f32", "NM", "How far off a dead-reckoned position may be"),
        ("gpsAltFt", "f32", "ft", "GPS altitude above the geoid"),
        ("gsKt", "f32", "kt", "Groundspeed"),
        ("track", "f32", "deg true", "GPS track"),
        ("courseTrue", "f32", "deg true", "The direction over the ground to steer by"),
        ("courseKt", "f32", "kt", "Groundspeed to go with it"),
        ("year", "u16", "", "UTC"),
        ("month", "u8", "", ""),
        ("day", "u8", "", ""),
        ("hour", "u8", "", ""),
        ("minute", "u8", "", ""),
        ("second", "u8", "", ""),
        ("humidity", "u8", "%", "Relative humidity"),
        ("viewLatitude", "i32", "1e-7 deg", "Where the outside view is drawn from"),
        ("viewLongitude", "i32", "1e-7 deg", ""),
        ("viewAltitudeM", "f32", "m", "Above the geoid. Never barometric"),
        ("windNorthKt", "f32", "kt", "The way the wind blows, north part"),
        ("windEastKt", "f32", "kt", "East part"),
        ("drift", "f32", "deg", "Track minus heading"),
        ("bearingView", "f32", "deg", "Where the waypoint is from the nose, right positive"),
        ("alertLevel", "u8", "AlertLevel", ""),
        ("alertTerrain", "u8", "AlertTerrain", ""),
        ("alertCue", "u8", "AlertCue", "The way out the chevrons point"),
        ("alertSerial", "u8", "", "Goes up by one each time the alert changes"),
        ("alertAge", "u16", "ms", "How long this alert has been up. 65535: longer"),
        ("fdFlags", "u16", "Fd", ""),
        ("alertText", "char[24]", "", "The alert's words. Empty when there is none"),
        ("fdLateral", "u8", "Lateral", ""),
        ("fdVertical", "u8", "Vertical", ""),
        ("fdEscape", "u8", "Escape", ""),
        ("fdEscapeSide", "i8", "", "-1 left, 1 right"),
        ("fdPower", "u8", "Power", ""),
        ("fdPresence", "u8", "0..255", "How strongly the director's marks are drawn"),
        ("boxEscape", "u8", "0..255", "How far the box has turned to an escape's colour"),
        ("boxUrgent", "u8", "0..255", "How far that colour has turned red: the escape under PULL UP, not TERRAIN"),
        ("headingLit", "u8", "0..255", "The heading bug turning green as it is reached"),
        ("altitudeLit", "u8", "0..255", "The altitude bug turning green as it is reached"),
        ("tunnelLit", "u8", "0..255", "The path turning green while inside"),
        ("tunnelShow", "u8", "0..255", "The path's strength"),
        ("selectedHeading", "f32", "deg", "In the north the display shows"),
        ("selectedAltitude", "i32", "ft", ""),
        ("selectedRate", "u16", "ft/min", ""),
        ("selectedSpeed", "u16", "kt", "Indicated. 0: none selected"),
        ("bankTarget", "f32", "deg", "The bank the director asks for"),
        ("pitchTarget", "f32", "deg", "The pitch it asks for"),
        ("rateTarget", "f32", "ft/min", "Signed"),
        ("speedTarget", "f32", "kt", "FLC or glide speed. Not a number otherwise"),
        ("headingCorrection", "f32", "deg", ""),
        ("escapeHeading", "f32", "deg", ""),
        ("dockBank", "f32", "deg", "Bank still to make, eased: where the box sits sideways"),
        ("dockPitch", "f32", "deg", "Pitch still to make, eased: where the box sits up and down"),
        ("heldSeconds", "f32", "s", "How long the marker has been held in the box"),
        ("tunnelRightM", "f32", "m", "Right of the path"),
        ("tunnelAboveM", "f32", "m", "Above the path"),
        ("speedLit", "u8", "0..255", "The speed bug turning green as it is reached"),
        ("heldLinked", "u8", "0..255", "All three targets held at once, nothing wrong: the three heads' labels green with their values. 0 from a panel before it was sent"),
        ("heldMoments", "u8", "", "Goes up by one each time all three are won together: one bloom across the three readings and their heads"),
        ("boxUpset", "u8", "0..255", "How far the box, its count of seconds and the director's notches on the heading strip and the altitude tape have gone for a recovery from the attitude or the speed (ROLL, PITCH, STALL, OVERSPEED, UNUSUAL ATTITUDE): each is drawn at (1 - boxUpset) of its strength. `turnWantedShow` has it already"),
        ("speedTrendKt", "f32", "kt", "Where the airspeed will be in six seconds, less where it is: the speed tape's trend bar, from the pointer to there. Only with Valid.SpeedTrend"),
        ("speedTrendTone", "u8", "Tone", "The trend bar's: Ink, or Amber when it heads under 1.2 times the stall or over never-exceed"),
        ("boxLit", "u8", "0..255", "The box turning green as the marker is held in it (BoxLock): its colour, and its snap smaller while Fd.BoxLock is clear"),
        ("boxNear", "u8", "0..255", "How near the marker is to the box: the box draws in from 27 to 17 panel pixels across its half, its arms lengthen and it brightens as this rises. 255 while locked"),
        ("pad4", "u8", "", ""),
        ("escapeAge", "u32", "ms", "How long the terrain escape has been flown: since it began, or since it became the half turn. Its rings and its chevrons' beat keep time by it (five steps of 130 ms: none, one, two, three, three lit). 4294967295: no escape"),
        ("ringAge", "u16", "ms", "How long ago the newest ring left the box. 65535: none"),
        ("headGlowAge", "u16", "ms", "How long ago the head named by `headGlow` began to glow: its strength is e^(-age / 500 ms), drawn while over 0.03. 65535: none"),
        ("ringKind", "u8", "Ring", "The newest ring from the box. NoRing when none is being drawn"),
        ("ringShow", "u8", "0..255", "The ring's strength, before it fades with its age. Escape: full for the first 1.3 s of the escape, whatever else, then 1 - boxLit, so the rings stop as the marker is held in the box. Green: full"),
        ("headGlow", "u8", "HeadGlow", "The head whose target was just set on the panel: by one of its keys, or by an escape that ended and left what was flown selected. A command from the phone starts none"),
        ("pad5", "u8", "", ""),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Nav": ("2 a second", "Signed. Bits in `leg` and `approach` say what is set. Text fields are empty when they do not apply.", [
        ("panelMs", "u32", "ms", ""),
        ("leg", "u8", "Leg", ""),
        ("approach", "u8", "Approach", ""),
        ("airspace", "u8", "Airspace", ""),
        ("planCount", "u8", "", "Points in the plan"),
        ("planIndex", "i8", "", "The plan point being flown to, -1 when off the plan"),
        ("toKind", "u8", "", "0 point, 1 aerodrome, 2 navaid, 3 fix"),
        ("approachStep", "u8", "", "The step of the approach being flown"),
        ("airspaceFade", "u8", "0..255", "The strength of what is told of airspace"),
        ("variation", "f32", "deg", "Magnetic variation here, east positive"),
        ("toIdent", "char[8]", "", "The waypoint flown to"),
        ("toName", "char[28]", "", ""),
        ("toLatitude", "i32", "1e-7 deg", ""),
        ("toLongitude", "i32", "1e-7 deg", ""),
        ("fromLatitude", "i32", "1e-7 deg", "Where the leg starts"),
        ("fromLongitude", "i32", "1e-7 deg", ""),
        ("lengthNm", "f32", "NM", "The leg's length"),
        ("nm", "f32", "NM", "Distance to go"),
        ("bearing", "f32", "deg true", ""),
        ("turn", "f32", "deg", "Bearing minus track, right positive"),
        ("eteMin", "f32", "min", "Not a number below 20 kt"),
        ("desiredTrack", "f32", "deg true", ""),
        ("crossTrackNm", "f32", "NM", "Right of course positive"),
        ("alongNm", "f32", "NM", "Miles to run"),
        ("etaHour", "u8", "", "UTC"),
        ("etaMinute", "u8", "", ""),
        ("pad0", "u16", "", ""),
        ("nextIdent", "char[8]", "", "The waypoint after this one"),
        ("plan", "PlanPoint[12]", "", "The flight plan"),
        ("nearestIdent", "char[8]", "", "The nearest aerodrome"),
        ("nearestNm", "f32", "NM", ""),
        ("nearestBearing", "f32", "deg true", ""),
        ("nearestGlideFt", "f32", "ft", "Height to spare gliding there. Not a number when not judged"),
        ("approachAirport", "char[8]", "", ""),
        ("approachName", "char[48]", "", ""),
        ("approachMinimums", "char[28]", "", ""),
        ("approachCall", "char[24]", "", "The callout showing now"),
        ("approachToGoNm", "f32", "NM", ""),
        ("approachTargetFt", "f32", "ft", "The altitude to be at"),
        ("approachPathFt", "f32", "ft", "The path's altitude here"),
        ("approachPathFpm", "f32", "ft/min", ""),
        ("approachThresholdNm", "f32", "NM", ""),
        ("airspaceText", "char[120]", "", "What is told of airspace, as one sentence: the map's profile, and anything with no room for the strip"),
        ("airspaceTag", "char[32]", "", "The strip, cell by cell, as the panel draws it (AirspaceMap.h). First cell, above: CLASS C, RESTRICTED, INSIDE · RESTRICTED. In the airspace's colour, amber with KeepOut"),
        ("airspaceName", "char[44]", "", "First cell, below: its name, or the ident of one to keep out of. Ink"),
        ("airspaceWhenLabel", "char[28]", "", "Second cell, above: AHEAD · 2.9 NM, CLIMBING · 0.8 NM, DESCENDING · 4.0 NM, NEAREST EDGE. Dim"),
        ("airspaceWhen", "char[20]", "", "Second cell, below: the time to it, 1:30, or the nearest edge, 1.2 NM 045°. Empty: there is no second cell. Ink, amber with KeepOut"),
        ("airspaceTop", "char[16]", "", "Third cell: its ceiling, over a rule. Ink"),
        ("airspaceFloor", "char[16]", "", "Third cell: its floor, under the rule. Ink"),
        ("airspaceLastLabel", "char[12]", "", "Fourth cell, above: TOWER, APPROACH, FREQUENCY, IN USE. Dim"),
        ("airspaceLast", "char[40]", "", "Fourth cell, below: the frequency, or when one to keep out of is in use. Empty: there is no fourth cell. Ink"),
        ("airspaceRecord", "u32", "", "The airspace told of, by its number in the panel's airspace store, which the phone has a copy of. Only with Airspace.Told; the phone checks it against `airspaceName` before it believes its own copy is the same store"),
        ("airspaceGateLatitude", "i32", "1e-7 deg", "Where the path goes into it. Only with Airspace.Gate"),
        ("airspaceGateLongitude", "i32", "1e-7 deg", ""),
        ("airspaceGateFt", "f32", "ft", "The path's indicated altitude there"),
        ("positionLine", "char[40]", "", "How the panel words its position, first line"),
        ("positionDetail", "char[40]", "", "Second line"),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Path": ("2 a second, and at once when it is rebuilt", "Signed. `count` is 0 when there is no path. Points are metres from the origin, which is where the aircraft was at `panelMs`.", [
        ("panelMs", "u32", "ms", ""),
        ("bornMs", "u32", "ms", "Changes when the path is rebuilt"),
        ("originLatitude", "i32", "1e-7 deg", ""),
        ("originLongitude", "i32", "1e-7 deg", ""),
        ("originAltFt", "f32", "ft", "The indicated altitude at the origin"),
        ("halfM", "f32", "m", "Half the side of the square to fly through"),
        ("gapM", "f32", "m", "Distance between frames"),
        ("startM", "f32", "m", "Distance along the path of the first point"),
        ("count", "u8", "", ""),
        ("shape", "u8", "PathShape", "What the path is drawn as"),
        ("pad1", "u16", "", ""),
        ("points", "PathPoint[64]", "", ""),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Glide": ("1 a second", "Signed. Bits in `flags` say what is set.", [
        ("panelMs", "u32", "ms", ""),
        ("flags", "u8", "GlideFlag", ""),
        ("offerCount", "u8", "", "Fields offered"),
        ("noticeAge", "u16", "ms", "How long ago the notice was said. 65535: long ago"),
        ("centreLatitude", "i32", "1e-7 deg", "What reachNm is measured from"),
        ("centreLongitude", "i32", "1e-7 deg", ""),
        ("best", "GlideField[1]", "", "The best field"),
        ("to", "GlideField[1]", "", "The field glided to"),
        ("notice", "char[56]", "", "The last line said"),
        ("offers", "GlideField[4]", "", "The fields the Emergency page offers"),
        ("reachNm", "u16[96]", "0.01 NM", "How far the glide reaches along each bearing, every 3.75 degrees from true north"),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Status": ("1 a second", "Signed. Bits in `settings` say what is in.", [
        ("panelMs", "u32", "ms", ""),
        ("settings", "u16", "Setting", ""),
        ("simFaults", "u16", "", "One bit for each of the first 16 simulator faults, by its number (AirFeed.h, simFaultNames)"),
        ("profile", "f32[14]", "", "The aircraft profile, in AircraftProfile's order: stall, caution, never exceed, glide, glide ratio, climb, descent, arrive ft, landing ft, approach, flaps stall, flaps limit, rotate, Vy"),
        ("brightness", "u8", "%", ""),
        ("soundLevel", "u8", "", "0 off to 3"),
        ("podSensors", "u8", "", "1 static, 2 laser, 4 airspeed: reporting now"),
        ("checksDone", "u8", "", "Start-up checks settled, of 9"),
        ("podRttMs", "u16", "ms", ""),
        ("frameRate10", "u16", "0.1 fps", "The panel's own frame rate"),
        ("simThrottle", "f32", "0..1", ""),
        ("uptimeS", "u32", "s", ""),
        ("airspaceEffective", "u32", "yyyymmdd", "0 when there is no airspace store"),
        ("airspaceExpires", "u32", "yyyymmdd", ""),
        ("internalFreeKb", "u16", "KB", "The panel's free internal memory"),
        ("streamHz", "u8", "", "Flight messages a second being sent"),
        ("pad0", "u8", "", ""),
        ("panelId", "char[8]", "", ""),
        ("firmware", "char[24]", "", "When the firmware was built"),
        ("aircraftName", "char[20]", "", ""),
        ("navdataDate", "char[12]", "", ""),
        ("approachCycle", "char[8]", "", ""),
        ("podId", "char[16]", "", ""),
        ("podWord", "char[20]", "", "The pod link in a word"),
        ("phoneName", "char[24]", "", "The phone the panel is paired with"),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "AlertDetail": ("2 a second, and at once when it changes", "Signed. `level` 0 means no alert.", [
        ("panelMs", "u32", "ms", ""),
        ("level", "u8", "AlertLevel", ""),
        ("serial", "u8", "", "Matches Flight.alertSerial"),
        ("pad0", "u16", "", ""),
        ("text", "char[24]", "", ""),
        ("detail", "char[96]", "", "The second line under a caution or an advisory"),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Procedure": ("1 a second while an approach is flown", "Signed. `count` is 0 when no approach is flown.", [
        ("panelMs", "u32", "ms", ""),
        ("count", "u8", "", ""),
        ("step", "u8", "", "The step being flown"),
        ("pad0", "u16", "", ""),
        ("steps", "ProcedureStep[40]", "", ""),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Words": ("2 a second, and at once when anything in it changes (at most 5 a second)", "Signed. What the panel writes on its flight display beyond the figures, composed by the panel as it draws them itself: the app writes the words in the tones given and composes none. A text is empty when the panel writes nothing there. The special characters are UTF-8: ° · ± and the en dash.", [
        ("panelMs", "u32", "ms", ""),
        ("flags", "u16", "WordsFlag", ""),
        ("serial", "u8", "", "Goes up by one each time anything after it changes"),
        ("barLeft", "u8", "BarLeft", "How the left of the navigation bar is laid out"),
        ("barRight", "u8", "BarRight", "And its right"),
        ("barProgress", "u8", "0..255", "Progress: how far along the leg the aircraft is"),
        ("barLabelTone", "u8", "Tone", ""),
        ("barTitleTone", "u8", "Tone", "The arrow's tone too"),
        ("barWhereTone", "u8", "Tone", ""),
        ("barHeadTone", "u8", "Tone", ""),
        ("barLineTone", "u8", "Tone", ""),
        ("barDetailTone", "u8", "Tone", ""),
        ("barFigureTone", "u8", "Tone", "`barFigure` and `barUnit`"),
        ("barSideTone", "u8", "Tone", "`barSide`. `barSideHead` is Dim"),
        ("bootTone", "u8", "Tone", "`bootHeadline`. Ice while starting, Green when ready, Amber when something needs a look"),
        ("viewTone", "u8", "Tone", "`viewLine`. `viewDetail` is Dim"),
        ("speedHead", "Head[1]", "", "The speed column's head: the selected speed. A tap opens the speed sheet"),
        ("headingHead", "Head[1]", "", "The heading strip's left end: the selected heading, or the course of the leg flown. A tap opens the heading sheet"),
        ("altitudeHead", "Head[1]", "", "The altitude column's head: the selected altitude. A tap opens the altitude sheet"),
        ("trackHead", "Head[1]", "", "The heading strip's right end, the heading head's twin: TRK and the GPS track, with a satellite before TRK. No tap. Empty while the panel starts, and while the heading box is itself the GPS track (its GPS tag)"),
        ("pad2", "u16", "", ""),
        ("pad3", "u16", "", ""),
        ("barLabel", "char[28]", "", "NEAREST, NEAREST · DR, NEAREST TO LAST POSITION"),
        ("barTitle", "char[24]", "", "The waypoint flown to, the nearest aerodrome, or the approach's step"),
        ("barWhere", "char[56]", "", "12.4 NM · 152°, WAITING FOR A POSITION, NO POSITION"),
        ("barWhen", "char[16]", "", "ETA 14:32Z, or without a clock TURN 12° L. Ink"),
        ("barMark", "char[8]", "", "GLIDE when the nearest aerodrome is within a glide. Green"),
        ("barText", "char[120]", "", "MissedText: the plate's words for after the coded missed approach. Ink"),
        ("barHead", "char[20]", "", "FROM LAST POSITION, MINIMUMS, MISSED APPROACH, PATH, PATH · ADVISORY, APPROACH"),
        ("barLine", "char[56]", "", "NO POSITION, PAST KBFI, GLIDING, On path, 120 ft high, Climb to 3,000, the minimums, the approach's name"),
        ("barDetail", "char[40]", "", "Figures from the last position, On along its course, 152°, BEST GLIDE 65 KT · 3:20"),
        ("barFigure", "char[8]", "", "Glide: the feet to spare or short"),
        ("barUnit", "char[12]", "", "FT TO SPARE or FT SHORT"),
        ("barSideHead", "char[12]", "", "ETE, MINIMUMS"),
        ("barSide", "char[28]", "", "The time to the waypoint, the minimums, the altitude to be at"),
        ("barThen", "char[16]", "", "THEN and the waypoint after this one. Dim"),
        ("bootHeadline", "char[24]", "", "Boot: ALIGNING ATTITUDE, STARTING GPS, READY, CHECK SYSTEMS"),
        ("bootHint", "char[64]", "", "Under it, a sentence. Dim"),
        ("bootChecks", "u8[9]", "CheckState", "One for each start-up check, in the Systems page's order"),
        ("viewLine", "char[20]", "", "With no attitude: ATTITUDE ALIGNING while the panel starts or while ViewAligning, else the caution ATTITUDE, which is empty while the ATTITUDE FAIL alert says it. Empty while there is an attitude"),
        ("viewDetail", "char[56]", "", "Under the line: No data from the cabin attitude sensor; aligning, Turning · fly the standby until the horizon returns"),
        ("barNearCount", "u8", "", "How many of `barNear` are set. 0 unless `barLeft` is Nearest"),
        ("pad1", "u16", "", ""),
        ("barNear", "Nearby[4]", "", "The nearest aerodromes with a runway long enough, nearest first"),
        ("gpsTone", "u8", "Tone", "The GPS chip's satellite and `gpsWords`: Ink for a fix, Amber when something is wrong, Dim while a receiver on the ground is still searching. Its edge is a faint white hairline for Ink, else this tone's"),
        ("gpsFlags", "u8", "GpsFlag", ""),
        ("gpsCount", "u8", "", "Satellites used, as the chip writes them"),
        ("baroGpsTone", "u8", "Tone", "`baroGpsWord`'s"),
        ("baroGps", "u16", "0.01 inHg", "The altimeter card's GPS setting (SNS-166): the setting check's offer while it makes one (State.BaroAdvised, and then the figure is in ice), else the card's own, steadied. 0 with no GPS altitude"),
        ("pad4", "u16", "", ""),
        ("gpsWords", "char[16]", "", "After the satellite: 2D, DR ±0.4 NM, SEARCHING, NO POSITION, NO RECEIVER, NO DATA, SPOOFING, JAMMING. Empty for a 3D fix: the satellite and the count say it"),
        ("baroGpsWord", "char[16]", "", "What qualifies `baroGps`, at its key's top right: DOUBTED or INTERFERENCE, SETTLING, ABOVE 18,000, or how far it may be out (±0.03). Empty while the check offers it"),
        ("chipSince", "u32[16]", "ms", "For each bit of the Flight message's `chips`, by its number: the panel's clock when that row of the alert list came up, which the list counts its time from. 0 when it is not up, and for SIM, SIM PAUSED and DRIVING, which are not timed"),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Pack": ("every 4 seconds for each pack, and twice a second for one that is open", "Signed, as every message of the stream is. `hash`, `tag` and `opener` are set once `state` is Ready: the app fetches only on a Ready Pack that carries the number of its own PackOpen.", [
        ("panelMs", "u32", "ms", ""),
        ("kind", "u8", "PackKind", ""),
        ("state", "u8", "PackState", ""),
        ("chunkBytes", "u16", "bytes", "The size of every piece but the last"),
        ("bytes", "u32", "bytes", "The file's length. 0 when there is none"),
        ("prepared", "u32", "bytes", "How much of it has been read through, while Preparing"),
        ("effective", "u32", "yyyymmdd", "Airspace: the day it takes effect. 0 otherwise"),
        ("expires", "u32", "yyyymmdd", "Airspace: the day it runs out. 0 otherwise"),
        ("tag", "u32", "", "The first four bytes of `hash`: every piece and every Fetch names the file by it"),
        ("cycle", "char[8]", "", "Approaches: the FAA cycle"),
        ("edition", "char[8]", "", "Approaches: the NAV CANADA edition"),
        ("built", "char[16]", "", "Approaches: when the pack was built"),
        ("hash", "u8[32]", "", "SHA-256 of the whole file"),
        ("note", "char[40]", "", "Why it was stopped, in plain words"),
        ("opener", "u32", "", "Ready: the `b` of the PackOpen that opened it, so a Ready recorded earlier is not taken for the answer to this one. 0 otherwise"),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Chunk": ("up to 250 a second while pieces are wanted, after every other message", "Not signed: the whole file is held to the hash in the signed Pack. A piece whose `crc` does not match its bytes is thrown away and asked for again.", [
        ("kind", "u8", "PackKind", ""),
        ("pad0", "u8", "", ""),
        ("bytes", "u16", "bytes", "How many bytes of `data` are the file's"),
        ("tag", "u32", "", "Pack.tag: which file this is a piece of"),
        ("index", "u32", "", "The piece's number: it starts at index times Pack.chunkBytes"),
        ("crc", "u32", "", "CRC-32 (the zip one) of those bytes"),
        ("data", "u8[1024]", "", ""),
    ]),
    "GroundPiece": ("up to 250 a second with pack pieces, while the phone wants chunks, after every other message", "Not signed piece by piece: `mac` signs the whole chunk. A piece whose `crc` does not match its bytes is thrown away. A chunk is used only when its pieces are all there, `mac` is the panel's, it unpacks, and its heights give `sum`.", [
        ("level", "u8", "", "As Wanted"),
        ("kind", "u8", "GroundKind", ""),
        ("index", "u8", "", "This piece's number: it starts at index times 1024 of the packed chunk"),
        ("pieces", "u8", "", "How many pieces the chunk is in. 1 for all but Heights"),
        ("row", "u16", "", ""),
        ("col", "u16", "", ""),
        ("store", "u32", "", "GroundStore.tag of the store it is from"),
        ("total", "u32", "bytes", "The packed chunk's length. 0 but for Heights"),
        ("sum", "u32", "", "CRC-32 (the zip one) of the chunk's 131,072 bytes of heights, as the store holds them"),
        ("bytes", "u16", "bytes", "How many bytes of `data` are the chunk's"),
        ("pad0", "u16", "", ""),
        ("crc", "u32", "", "CRC-32 of those bytes"),
        ("mac", "u8[8]", "", "The chunk's signature, the same in each of its pieces: the HMAC under the pairing secret of its description and the SHA-256 of the packed chunk (phone-link.md, Ground)"),
        ("data", "u8[1024]", "", ""),
    ]),
    "GroundStore": ("every 2 seconds while streaming", "Signed.", [
        ("panelMs", "u32", "ms", ""),
        ("tag", "u32", "", "Which store: changes when another store is on the card. 0 with none"),
        ("state", "u8", "StoreState", ""),
        ("levels", "u8", "", "How many levels the store has"),
        ("flags", "u8", "StoreFlag", ""),
        ("pad0", "u8", "", ""),
        ("base", "f32", "arcsec", "Between level 0's samples"),
        ("tiles", "u32", "", "The DEM tiles it was built from"),
        ("built", "char[16]", "", "When it was built"),
        ("everyMs", "u16", "ms", "While Sparing, the least time between two chunks read from the card for the phone"),
        ("waiting", "u16", "", "Chunks the phone has asked for that are not sent yet"),
        ("served", "u32", "", "Chunks sent to the phone since power-on"),
        ("cardReads", "u32", "", "Of them, read from the card for the phone"),
        ("mac", "u8[8]", "", "Signature, under the session's key: the message is dropped without it"),
    ]),
    "Ack": ("once for each command", "Signed under the key of the session the command named. One that says BadSignature is not signed: the panel and the sender share no key.", [
        ("counter", "u32", "", "The command's counter"),
        ("result", "u8", "Result", ""),
        ("pad0", "u8", "", ""),
        ("command", "u16", "Cmd", ""),
        ("note", "char[40]", "", "Why it was refused, in plain words"),
        ("mac", "u8[8]", "", "Signature, under the key of the session the command named. 0 with BadSignature"),
    ]),
    "Pong": ("once for each ping", "Signed.", [
        ("appMs", "u32", "ms", "The ping's own time, sent back"),
        ("panelMs", "u32", "ms", "The panel's clock when it answered"),
        ("nonce", "u32", "", "The ping's own number, sent back: the app takes a pong only for a ping it sent"),
        ("mac", "u8[8]", "", "Signature, under the session's key. 0 when the panel has no session: such a pong tells the app nothing"),
    ]),
    "Welcome": ("once for each hello", "Signed with the pairing secret, since it is what gives the session, and it names the hello it answers.", [
        ("session", "u32", "", "Goes into every command. 0 when the hello was refused"),
        ("panelMs", "u32", "ms", ""),
        ("result", "u8", "Result", ""),
        ("pad0", "u8", "", ""),
        ("pad1", "u16", "", ""),
        ("panelId", "char[8]", "", ""),
        ("firmware", "char[24]", "", ""),
        ("challenge", "u32", "", "With Challenge: the number the next hello must carry. 0 otherwise"),
        ("nonce", "u32", "", "The `nonce` of the hello this answers: the app takes a welcome only for the hello it last said. 0 with BadVersion"),
        ("mac", "u8[8]", "", "Signature, under the pairing secret, with Done and Challenge. 0 with BadSignature and BadVersion, which the panel cannot sign for this phone"),
    ]),
    "Hello": ("when the app connects, and each 400 ms until welcomed", "Signed.", [
        ("nonce", "u32", "", "A random number, new for each hello and never 0: the welcome carries it back"),
        ("challenge", "u32", "", "0 in the first hello; then the number the panel's welcome asked for"),
        ("phoneName", "char[24]", "", "Shown on the panel's Phone page"),
        ("mac", "u8[8]", "", "Signature"),
    ]),
    "Ping": ("4 a second", "Not signed: it only asks for the clock and keeps the stream coming.", [
        ("appMs", "u32", "ms", "The app's clock"),
        ("nonce", "u32", "", "A random number, new for each ping: the pong carries it back, so a pong made ready beforehand answers nothing"),
    ]),
    "Command": ("when the pilot acts; sent again each 120 ms until answered", "Signed. `counter` rises by one for each new command; one sent again keeps its counter.", [
        ("session", "u32", "", "From the welcome"),
        ("counter", "u32", "", ""),
        ("command", "u16", "Cmd", ""),
        ("pad0", "u16", "", ""),
        ("a", "i32", "", "See the command"),
        ("b", "i32", "", ""),
        ("x", "f32", "", ""),
        ("y", "f32", "", ""),
        ("latitude", "f64", "deg", ""),
        ("longitude", "f64", "deg", ""),
        ("text", "char[16]", "", ""),
        ("mac", "u8[8]", "", "Signature"),
    ]),
    "Fetch": ("while a pack is fetched: when the pieces last asked for have come, or 250 ms after the last one came", "Signed. Each one replaces the one before. `counter` rises with each: one that does not is an old one sent again, and is not taken.", [
        ("session", "u32", "", "From the welcome"),
        ("kind", "u8", "PackKind", ""),
        ("pad0", "u8", "", ""),
        ("pad1", "u16", "", ""),
        ("tag", "u32", "", "Pack.tag"),
        ("first", "u32", "", "The number of the first piece this asks about"),
        ("counter", "u32", "", "Higher than in any Fetch of this session before it"),
        ("want", "u8[16]", "", "128 bits, lowest first: bit n set means piece first + n is wanted"),
        ("mac", "u8[8]", "", "Signature"),
    ]),
    "Want": ("when the chunks last asked for have come, when what the phone needs first changes, and every second while it wants any", "Signed. Each one replaces the one before. `counter` rises with each: one that does not is an old one sent again, and is not taken.", [
        ("session", "u32", "", "From the welcome"),
        ("counter", "u32", "", "Higher than in any Want of this session before it"),
        ("store", "u32", "", "GroundStore.tag of the store the chunks are wanted from. The panel sends nothing for another"),
        ("count", "u8", "", "How many of `items` are set"),
        ("pad0", "u8", "", ""),
        ("pad1", "u16", "", ""),
        ("items", "Wanted[16]", "", "The chunks, the most wanted first"),
        ("mac", "u8[8]", "", "Signature"),
    ]),
}
HEADER = [
    ("magic", "u16", "", "0x4854: the bytes T, H"),
    ("version", "u8", "", "This protocol's version"),
    ("type", "u8", "Type", "Which message follows"),
    ("sequence", "u16", "", "Goes up by one for each message of this type"),
    ("size", "u16", "bytes", "The whole datagram"),
]


def parse(kind):
    m = re.fullmatch(r"(\w+)(?:\[(\d+)\])?", kind)
    return m.group(1), int(m.group(2)) if m.group(2) else 0


def size_of(kind):
    base, n = parse(kind)
    if base == "char":
        return n
    one = SCALAR[base][0] if base in SCALAR else sum(size_of(f[1]) for f in STRUCTS[base])
    return one * (n or 1)


def message_size(fields):
    return sum(size_of(f[1]) for f in fields)


for _name, _fields in STRUCTS.items():
    assert message_size(_fields) % 4 == 0, _name
for _name, (_r, _v, _fields) in MESSAGES.items():
    assert message_size(_fields) % 4 == 0, (_name, message_size(_fields))
    assert 8 + message_size(_fields) <= 1400, (_name, message_size(_fields))  # One datagram, never split.


# ---- C++ --------------------------------------------------------------------------------------
def cpp_fields(fields):
    out = []
    for name, kind, unit, doc in fields:
        base, n = parse(kind)
        ctype = "char" if base == "char" else SCALAR[base][1] if base in SCALAR else base
        note = " · ".join(x for x in (unit, doc) if x)
        out.append(f"  {ctype} {name}{f'[{n}]' if n else ''};" + (f"  // {note}" if note else ""))
    return out


def cpp_dump(fields, prefix, var, lines, indent="  "):
    for name, kind, unit, doc in fields:
        base, n = parse(kind)
        if name.startswith("pad"):
            continue
        ref = f"{var}.{name}"
        if base == "char":
            lines.append(f'{indent}fprintf(f, "{prefix}{name}=\\"%.{n}s\\"\\n", {ref});')
        elif base in STRUCTS:
            lines.append(f"{indent}for (int i{len(indent)} = 0; i{len(indent)} < {n}; i{len(indent)}++) {{")
            sub = []
            cpp_dump(STRUCTS[base], f"{prefix}{name}[%d].", f"{ref}[i{len(indent)}]", sub, indent + "  ")
            # The index is one more printf argument in every line below.
            for s in sub:
                lines.append(s.replace('\\n", ', f'\\n", i{len(indent)}, ', 1))
            lines.append(f"{indent}}}")
        elif n:
            lines.append(f"{indent}for (int i = 0; i < {n}; i++) {cpp_value(base, prefix + name + '[%d]', ref + '[i]', 'i, ')}")
        else:
            lines.append(indent + cpp_value(base, prefix + name, ref, ""))


def cpp_value(base, label, ref, extra):
    if base == "f32":
        return f'fprintf(f, "{label}=%08x\\n", {extra}bits32({ref}));'
    if base == "f64":
        return f'fprintf(f, "{label}=%016llx\\n", {extra}(unsigned long long)bits64({ref}));'
    if base == "u32":
        return f'fprintf(f, "{label}=%lu\\n", {extra}(unsigned long){ref});'
    return f'fprintf(f, "{label}=%d\\n", {extra}int({ref}));'


def cpp():
    o = [
        "// GENERATED by tools/phonelink.py. Do not edit: change the tool and run it.",
        "// The phone link's messages, as the panel sends and reads them (docs/systems/phone-link.md).",
        "#pragma once",
        "#include <stdint.h>",
        "#include <stdio.h>",
        "#include <string.h>",
        "",
        "namespace phonewire {",
        f"constexpr uint8_t version = {VERSION};",
        f"constexpr uint16_t port = {PORT};",
        f"constexpr uint16_t magic = 0x{MAGIC:04X};",
        "",
    ]
    for name, (kind, members) in ENUMS.items():
        width = "uint32_t" if kind == "bits" and max(v for _, v, _ in members) > 15 else "uint16_t"
        o.append(f"namespace {name} {{")
        o.append(f"enum : {width} {{")
        for member, value, doc in members:
            shown = f"1u << {value}" if kind == "bits" else str(value)
            o.append(f"  {member} = {shown}," + (f"  // {doc}" if doc else ""))
        o.append("};")
        o.append("}")
    o += ["", "#pragma pack(push, 1)", "struct Header {"] + cpp_fields(HEADER) + ["};", "static_assert(sizeof(Header) == 8, \"phone link header\");"]
    for name, fields in STRUCTS.items():
        o += [f"struct {name} {{"] + cpp_fields(fields) + ["};", f"static_assert(sizeof({name}) == {message_size(fields)}, \"{name}\");"]
    for name, (rate, rule, fields) in MESSAGES.items():
        o += [f"// {rate}. {rule}".rstrip(), f"struct {name} {{", "  Header header;"] + cpp_fields(fields) + [
            "};", f"static_assert(sizeof({name}) == {8 + message_size(fields)}, \"{name}\");"]
    o += ["#pragma pack(pop)", ""]
    o += [
        "inline uint32_t bits32(float v) {", "  uint32_t b;", "  memcpy(&b, &v, 4);", "  return b;", "}",
        "inline uint64_t bits64(double v) {", "  uint64_t b;", "  memcpy(&b, &v, 8);", "  return b;", "}",
        "// Every field as text, one a line. The app's reader writes the same lines for the same bytes",
        "// (tests/PhoneLinkChecks.cpp and the app's WireTest keep the two honest).",
    ]
    for name, (rate, rule, fields) in MESSAGES.items():
        lines = []
        cpp_dump(HEADER, "header.", "m.header", lines)
        cpp_dump(fields, "", "m", lines)
        o += [f"inline void dump(const {name}& m, FILE* f) {{"] + lines + ["}"]
    o += ["}  // namespace phonewire", ""]
    return "\n".join(o)


# ---- Kotlin -----------------------------------------------------------------------------------
def kt_read(base, at):
    return {
        "u8": f"(b.get({at}).toInt() and 0xff)", "i8": f"b.get({at}).toInt()", "u16": f"(b.getShort({at}).toInt() and 0xffff)",
        "i16": f"b.getShort({at}).toInt()", "u32": f"(b.getInt({at}).toLong() and 0xffffffffL)", "i32": f"b.getInt({at})",
        "f32": f"b.getFloat({at})", "f64": f"b.getDouble({at})",
    }[base]


def kt_write(base, at, v):
    return {
        "u8": f"b.put({at}, {v}.toByte())", "i8": f"b.put({at}, {v}.toByte())", "u16": f"b.putShort({at}, {v}.toShort())",
        "i16": f"b.putShort({at}, {v}.toShort())", "u32": f"b.putInt({at}, {v}.toInt())", "i32": f"b.putInt({at}, {v})",
        "f32": f"b.putFloat({at}, {v})", "f64": f"b.putDouble({at}, {v})",
    }[base]


def kt_dump(base, label, v):
    if base == "f32":
        return f'sb.append("{label}=").append(hex8(java.lang.Float.floatToRawIntBits({v}))).append(\'\\n\')'
    if base == "f64":
        return f'sb.append("{label}=").append(hex16(java.lang.Double.doubleToRawLongBits({v}))).append(\'\\n\')'
    return f'sb.append("{label}=").append({v}).append(\'\\n\')'


def kt_class(name, fields, header):
    zero = {"Int": "0", "Long": "0L", "Float": "0f", "Double": "0.0"}
    decl, read, write, dump = [], [], [], []
    at = 8 if header else 0
    for fname, kind, unit, doc in fields:
        base, n = parse(kind)
        size = size_of(kind)
        pad = fname.startswith("pad")
        note = " · ".join(x for x in (unit, doc) if x)
        tail = f"  // {note}" if note else ""
        if pad:
            pass
        elif base == "char":
            decl.append(f"    @JvmField var {fname}: String = \"\"{tail}")
            decl.append(f"    private val {fname}Raw = ByteArray({n})")
            read.append(f"        {fname} = text(b, at + {at}, {fname}Raw, {fname})")
            write.append(f"        putText(b, at + {at}, {n}, {fname})")
            dump.append(f'        sb.append(prefix).append("{fname}=\\"").append({fname}).append("\\"\\n")')
        elif base in STRUCTS:
            one = size // n
            decl.append(f"    @JvmField val {fname} = Array({n}) {{ {base}() }}{tail}")
            read.append(f"        for (i in 0 until {n}) {fname}[i].read(b, at + {at} + i * {one})")
            write.append(f"        for (i in 0 until {n}) {fname}[i].write(b, at + {at} + i * {one})")
            dump.append(f'        for (i in 0 until {n}) {fname}[i].dump(sb, prefix + "{fname}[" + i + "].")')
        elif n:
            ktype = SCALAR[base][2]
            one = SCALAR[base][0]
            arr = {"Int": "IntArray", "Long": "LongArray", "Float": "FloatArray", "Double": "DoubleArray"}[ktype]
            if base == "u8":
                decl.append(f"    @JvmField val {fname} = ByteArray({n}){tail}")
                read.append(f"        for (i in 0 until {n}) {fname}[i] = b.get(at + {at} + i)")
                write.append(f"        for (i in 0 until {n}) b.put(at + {at} + i, {fname}[i])")
                dump.append(f'        for (i in 0 until {n}) sb.append(prefix).append("{fname}[").append(i).append("]=").append({fname}[i].toInt() and 0xff).append(\'\\n\')')
            else:
                decl.append(f"    @JvmField val {fname} = {arr}({n}){tail}")
                read.append(f"        for (i in 0 until {n}) {fname}[i] = {kt_read(base, f'at + {at} + i * {one}')}")
                write.append(f"        for (i in 0 until {n}) {kt_write(base, f'at + {at} + i * {one}', fname + '[i]')}")
                inner = kt_dump(base, "", f"{fname}[i]").replace('sb.append("=")', f'sb.append(prefix).append("{fname}[").append(i).append("]=")')
                dump.append(f"        for (i in 0 until {n}) {inner}")
        elif base == "u32" and unit in ENUMS and ENUMS[unit][0] == "bits":
            # A set of 32 bits is an Int in Kotlin, so it is tested with the Int constants: valid and Valid.Attitude.
            decl.append(f"    @JvmField var {fname}: Int = 0{tail}")
            read.append(f"        {fname} = b.getInt(at + {at})")
            write.append(f"        b.putInt(at + {at}, {fname})")
            dump.append(f'        sb.append(prefix).append("{fname}=").append({fname}.toLong() and 0xffffffffL).append(\'\\n\')')
        else:
            ktype = SCALAR[base][2]
            decl.append(f"    @JvmField var {fname}: {ktype} = {zero[ktype]}{tail}")
            read.append(f"        {fname} = {kt_read(base, f'at + {at}')}")
            write.append(f"        {kt_write(base, f'at + {at}', fname)}")
            dump.append("        " + kt_dump(base, fname, fname).replace(f'sb.append("{fname}=")', f'sb.append(prefix).append("{fname}=")'))
        at += size
    # The buffer is `buf`: a message may have a field called b.
    fix = lambda lines: [re.sub(r"\bb\.(get|put)", r"buf.\1", line).replace("(b, ", "(buf, ") for line in lines]
    read, write = fix(read), fix(write)
    o = [f"class {name} {{"]
    if header:
        o += ["    @JvmField var sequence: Int = 0", f"    companion object {{ const val SIZE = {at}; const val TYPE = Type.{name} }}"]
    else:
        o += [f"    companion object {{ const val SIZE = {at} }}"]
    o += decl
    o += ["    fun read(buf: ByteBuffer, at: Int) {"]
    if header:
        o += ["        sequence = buf.getShort(at + 4).toInt() and 0xffff"]
    o += read + ["    }"]
    o += ["    fun write(buf: ByteBuffer, at: Int) {"]
    if header:
        o += [f"        buf.putShort(at, Wire.MAGIC.toShort()); buf.put(at + 2, Wire.VERSION.toByte()); buf.put(at + 3, Type.{name}.toByte())",
              "        buf.putShort(at + 4, sequence.toShort()); buf.putShort(at + 6, SIZE.toShort())"]
    o += write + ["    }"]
    o += ['    fun dump(sb: StringBuilder, prefix: String = "") {']
    if header:
        o += [f'        sb.append("header.magic=").append(Wire.MAGIC).append(\'\\n\')',
              f'        sb.append("header.version=").append(Wire.VERSION).append(\'\\n\')',
              f'        sb.append("header.type=").append(Type.{name}).append(\'\\n\')',
              '        sb.append("header.sequence=").append(sequence).append(\'\\n\')',
              '        sb.append("header.size=").append(SIZE).append(\'\\n\')']
    o += dump + ["    }", "}", ""]
    return o


def kotlin():
    o = [
        "// GENERATED by tools/phonelink.py. Do not edit: change the tool and run it.",
        "// The phone link's messages, as the app reads and sends them (docs/systems/phone-link.md).",
        "@file:Suppress(\"unused\", \"MemberVisibilityCanBePrivate\", \"ConstPropertyName\")",
        "",
        "package org.truehorizon.app.link",
        "",
        "import java.nio.ByteBuffer",
        "",
        "object Wire {",
        f"    const val VERSION = {VERSION}",
        f"    const val PORT = {PORT}",
        f"    const val MAGIC = 0x{MAGIC:04X}",
        "    const val HEADER = 8",
        "",
        "    /** The message type of a datagram, or -1 when it is not one of ours. */",
        "    fun typeOf(b: ByteBuffer, length: Int): Int {",
        "        if (length < HEADER) return -1",
        "        if ((b.getShort(0).toInt() and 0xffff) != MAGIC || (b.get(2).toInt() and 0xff) != VERSION) return -1",
        "        if ((b.getShort(6).toInt() and 0xffff) != length) return -1",
        "        return b.get(3).toInt() and 0xff",
        "    }",
        "}",
        "",
        "private val HEX = \"0123456789abcdef\".toCharArray()",
        "internal fun hex8(v: Int): String { val c = CharArray(8); for (i in 0 until 8) c[i] = HEX[(v ushr (28 - 4 * i)) and 15]; return String(c) }",
        "internal fun hex16(v: Long): String { val c = CharArray(16); for (i in 0 until 16) c[i] = HEX[((v ushr (60 - 4 * i)) and 15).toInt()]; return String(c) }",
        "",
        "/** The text in a fixed field. Returns `was` itself when the bytes have not changed, so a 50 Hz message makes no garbage. */",
        "internal fun text(b: ByteBuffer, at: Int, raw: ByteArray, was: String): String {",
        "    var same = true",
        "    for (i in raw.indices) { val v = b.get(at + i); if (raw[i] != v) { raw[i] = v; same = false } }",
        "    if (same) return was",
        "    var n = 0",
        "    while (n < raw.size && raw[n].toInt() != 0) n++",
        "    return String(raw, 0, n, Charsets.UTF_8)",
        "}",
        "internal fun putText(b: ByteBuffer, at: Int, size: Int, s: String) {",
        "    val bytes = s.toByteArray(Charsets.UTF_8)",
        "    for (i in 0 until size) b.put(at + i, if (i < bytes.size && i < size - 1) bytes[i] else 0)",
        "}",
        "",
    ]
    for name, (kind, members) in ENUMS.items():
        o.append(f"object {name} {{")
        for member, value, doc in members:
            shown = f"1 shl {value}" if kind == "bits" else str(value)
            o.append(f"    const val {member} = {shown}" + (f"  // {doc}" if doc else ""))
        o += ["}", ""]
    for name, fields in STRUCTS.items():
        o += kt_class(name, fields, False)
    for name, (rate, rule, fields) in MESSAGES.items():
        o.append(f"/** {rate}. {rule} */".replace(" . ", " "))
        o += kt_class(name, fields, True)
    return "\n".join(o)


# ---- The spec's tables ------------------------------------------------------------------------
def unit_text(unit):
    return f"one of [{unit}](#{unit.lower()})" if unit in ENUMS and ENUMS[unit][0] == "enum" else f"bits of [{unit}](#{unit.lower()})" if unit in ENUMS else unit


def table(fields, start):
    o = ["| At | Field | Type | Unit | Meaning |", "| --- | --- | --- | --- | --- |"]
    at = start
    for name, kind, unit, doc in fields:
        if not name.startswith("pad"):
            o.append(f"| {at} | `{name}` | `{kind}` | {unit_text(unit)} | {doc} |")
        at += size_of(kind)
    return o


def markdown():
    o = ["### The header", "", "Every message starts with these 8 bytes.", ""] + table(HEADER, 0) + [""]
    types = {m: (v, d) for m, v, d in ENUMS["Type"][1]}
    for name, (rate, rule, fields) in MESSAGES.items():
        o += [f"### {name}", "", f"Type {types[name][0]}, {8 + message_size(fields)} bytes, {rate}. {rule}".rstrip(), ""] + table(fields, 8) + [""]
    o += ["### Repeated structures", ""]
    for name, fields in STRUCTS.items():
        o += [f"#### {name}", "", f"{message_size(fields)} bytes.", ""] + table(fields, 0) + [""]
    o += ["### Named values", ""]
    for name, (kind, members) in ENUMS.items():
        o += [f"#### {name}", "", "| " + ("Bit" if kind == "bits" else "Value") + " | Name | Meaning |", "| --- | --- | --- |"]
        o += [f"| {value} | `{member}` | {doc} |" for member, value, doc in members] + [""]
    return "\n".join(o).rstrip() + "\n"


BEGIN, END = "<!-- phonelink:begin (written by tools/phonelink.py) -->", "<!-- phonelink:end -->"


def distinct():
    """Every member of a set has a value of its own: two with one value read as whichever the reader tests first."""
    for name, (_kind, members) in ENUMS.items():
        seen = {}
        for member, value, _doc in members:
            if value in seen:
                sys.exit(f"{name}: {member} and {seen[value]} are both {value}")
            seen[value] = member


def main():
    check = "--check" in sys.argv
    distinct()
    targets = {
        root / "firmware/panel/PhoneWire.h": cpp(),
        root / "app/android/app/src/main/kotlin/org/truehorizon/app/link/Wire.kt": kotlin(),
    }
    doc = root / "docs/systems/phone-link.md"
    if doc.exists():
        text = doc.read_text(encoding="utf-8")
        if BEGIN in text and END in text:
            head, rest = text.split(BEGIN, 1)
            targets[doc] = head + BEGIN + "\n\n" + markdown() + "\n" + END + rest.split(END, 1)[1]
    stale = []
    for path, text in targets.items():
        if path.exists() and path.read_text(encoding="utf-8") == text:
            continue
        stale.append(path)
        if not check:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8", newline="\n")
            print(f"wrote {path.relative_to(root)}")
    if check and stale:
        sys.exit("Out of date, run tools/phonelink.py: " + ", ".join(str(p.relative_to(root)) for p in stale))
    sizes = ", ".join(f"{n} {8 + message_size(f)}" for n, (_r, _v, f) in MESSAGES.items())
    print(f"phone link v{VERSION}: {sizes} bytes")


if __name__ == "__main__":
    main()
