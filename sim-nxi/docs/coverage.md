# Coverage against the pilot's guide

Every item the DA40 NG G1000 NXi Pilot's Guide describes (pages, windows, menus, softkey levels, annunciations, alerts, voices, modes, settings, dialogs) as one inventory line, and what the simulator does with it. The statuses come from the audit passes that exercised each item in the browser:

- **exact**: checked against the guide's figure.
- **done**: implemented as the guide describes; no figure to compare.
- **approx**: implemented, with a difference the note names.
- **n/a**: not on this airplane (the note says why).
- **missing**: not implemented yet.
- **unaudited**: no audit pass has recorded it.

| exact | done | approx | n/a | missing | unaudited | total |
|---|---|---|---|---|---|---|
| 62 | 1058 | 158 | 111 | 0 | 0 | 1389 |

## By section

| Section | exact | done | approx | n/a | missing | unaudited |
|---|---|---|---|---|---|---|
| 1.1 System Description (LRUs) |  | 1 |  |  |  |  |
| 1.2 System Controls (PFD/MFD bezels) |  | 2 | 2 |  |  |  |
| 1.3 System Operation: Power-up |  | 4 | 1 |  |  |  |
| 1.3 System Operation: Normal and Reversionary |  | 3 | 1 |  |  |  |
| 1.3 System Operation: System Annunciations (Table 1-1) |  | 10 |  |  |  |  |
| 1.3 System Operation: System Status |  | 6 | 1 |  |  |  |
| 1.3 System Operation: AHRS |  |  | 2 |  |  |  |
| 1.3 System Operation: GPS Receiver (Aux - GPS Status) |  | 11 | 3 |  |  |  |
| 1.4 Accessing System Functionality: Softkey conventions |  | 3 |  |  |  |  |
| 1.4 PFD Softkeys (Table 1-2) |  | 4 | 1 |  |  |  |
| 1.4 MFD Softkeys (Table 1-3, Navigation Map page) |  | 1 |  |  |  |  |
| 1.4 Menus |  | 3 |  |  |  |  |
| 1.4 MFD Page Groups (Table 1-4) | 1 | 1 | 3 | 1 |  |  |
| 1.4 System Settings (Aux - System Setup 1/2) |  | 19 | 30 |  |  |  |
| 1.4 System Utilities (Aux - Utility) | 1 | 1 | 9 |  |  |  |
| 1.5 Display Backlighting |  | 3 | 1 |  |  |  |
| 2 Flight Instruments: PFD layout and softkeys | 2 | 7 |  |  |  |  |
| 2.1 Airspeed Indicator | 2 | 5 |  | 1 |  |  |
| Timer / References | 1 | 6 |  |  |  |  |
| Attitude Indicator | 1 | 2 | 1 |  |  |  |
| Altimeter | 3 | 7 |  |  |  |  |
| VSI and vertical deviation |  | 7 | 2 |  |  |  |
| HSI | 3 | 12 |  |  |  |  |
| CDI and GPS CDI scaling |  | 19 | 1 |  |  |  |
| 2.2 Supplemental flight data | 3 | 5 | 1 |  |  |  |
| 2.3 PFD annunciations and alerting functions |  | 13 |  |  |  |  |
| 2.4 Synthetic Vision (SVT) (OPT:SVT; DA40NG guide calls SVT "optional… | 1 | 15 | 2 |  |  |  |
| 2.5 Abnormal operations |  | 2 |  |  |  |  |
| 3 EIS (MFD left strip; PFD in reversionary) | 19 | 7 | 1 |  |  |  |
| 4.1 Overview / PFD Controls and Frequency Display / Audio Panel Contr… | 5 | 2 |  |  |  |  |
| 4.2 COM Operation | 3 | 7 |  |  |  |  |
| 4.3 NAV Operation | 2 | 6 |  |  |  |  |
| 4.3 Marker Beacon Receiver |  | 2 |  |  |  |  |
| 4.3 ADF/DME Tuning |  | 5 | 1 | 1 |  |  |
| 4.4 Mode S Transponder | 2 | 7 |  | 2 |  |  |
| 4.5 Additional Audio Panel Functions (each key/lamp) | 1 | 28 | 3 | 1 |  |  |
| 4.7 Abnormal Operation |  | 4 |  |  |  |  |
| 5.1 Introduction: PFD maps, Navigation Status Box, Navigation Data Bar |  | 8 | 7 | 1 |  |  |
| 5.2 Using Map Displays: Navigation Map page |  | 19 |  |  |  |  |
| Map orientation, range, auto zoom |  | 9 |  |  |  |  |
| Panning, pointer, measuring |  | 8 |  |  |  |  |
| Topography |  | 3 |  |  |  |  |
| Map symbols: Land group (Map Settings > Land) |  | 13 |  |  |  |  |
| Map symbols: Aviation group (Map Settings > Aviation) |  | 11 | 3 |  |  |  |
| Map symbols: Airspace group (Map Settings > Airspace) |  | 9 |  |  |  |  |
| Declutter |  | 4 |  |  |  |  |
| Airways |  | 3 |  |  |  |  |
| Additional navigation map items |  | 3 | 1 |  |  |  |
| IFR/VFR Charts | 1 | 6 | 1 |  |  |  |
| 5.3 Waypoints | 1 | 10 | 29 |  |  |  |
| 5.4 Airspaces |  | 5 | 1 |  |  |  |
| 5.5 Direct-to Navigation |  | 8 | 1 |  |  |  |
| 5.6 Flight Planning |  | 67 | 2 | 7 |  |  |
| 5.7 Vertical Navigation |  | 19 | 2 |  |  |  |
| 5.8 Procedures |  | 19 |  |  |  |  |
| 5.9 Trip Planning |  | 3 | 4 |  |  |  |
| 5.10 Abnormal Operation |  | 5 | 1 |  |  |  |
| 6 Hazard Avoidance: overview and options |  | 1 |  |  |  |  |
| 6.1 Activating data link weather services |  | 3 | 1 |  |  |  |
| 6.1 Weather product age |  | 9 |  |  |  |  |
| 6.1 Weather Data Link page (one page, three source variants) |  | 14 |  | 3 |  |  |
| 6.1 Menus and setup windows |  | 19 |  | 3 |  |  |
| 6.1 Weather on other maps (Table 6-4) |  | 10 | 1 | 1 |  |  |
| 6.1 Connext data requests |  | 9 |  |  |  |  |
| 6.1 Weather product overlays (one line per product) |  | 21 | 1 | 3 |  |  |
| 6.1 FIS-B weather status |  | 2 |  |  |  |  |
| 6.1 Abnormal operations for Garmin Connext weather (Request Status me… |  | 12 | 8 |  |  |  |
| 6.2 Stormscope Lightning Detection System |  |  |  | 15 |  |  |
| 6.3 Terrain Displays |  | 46 |  | 2 |  |  |
| 6.4 Traffic Information Service (TIS) |  | 36 |  |  |  |  |
| 6.5 Avidyne TAS600 Traffic |  | 12 |  | 7 |  |  |
| 6.7 ADS-B Traffic |  | 23 |  | 1 |  |  |
| 7.1 AFCS Overview / AFCS Controls |  | 4 |  |  |  |  |
| 7.2 Flight Director Operation | 3 | 4 |  |  |  |  |
| 7.3 AFCS Modes – Vertical | 1 | 8 | 1 |  |  |  |
| 7.3 AFCS Modes – Lateral |  | 7 |  |  |  |  |
| 7.3 AFCS Modes – Combination (VNV, APR, NAV, BC, GA) | 2 | 19 |  |  |  |  |
| 7.4 Autopilot Operation | 1 | 5 |  |  |  |  |
| 7.5 AFCS Annunciations and Alerts (Table 7-6, centre field) | 1 | 10 |  |  |  |  |
| 7.6 Abnormal Operation |  | 2 |  |  |  |  |
| 8 Additional Features (overview) |  | 1 |  |  |  |  |
| 8.1 SafeTaxi |  |  | 3 |  |  |  |
| 8.2 Charts (ChartView / FliteCharts / IFR-VFR / Airport Directory) |  | 23 | 4 | 7 |  |  |
| 8.3 Database cycle number and revisions |  | 6 |  |  |  |  |
| 8.4 SiriusXM Radio Entertainment (OPT: GDL 69A SXM, optional on DA40N… |  | 9 | 1 |  |  |  |
| 8.5 Flight Data Logging (standard) |  | 2 |  |  |  |  |
| 8.6 Satellite Telephone and SMS (OPT: GSR 56 Iridium, optional; Garmi… |  | 34 | 1 |  |  |  |
| 8.7 Electronic Stability and Protection (OPT: ESP, optional; needs GF… |  | 5 | 1 | 1 |  |  |
| 8.8 Electronic Checklists (OPT: checklist file on SD card; optional, … |  | 5 | 5 |  |  |  |
| 8.9 Abnormal Operation: SiriusXM Data Link Receiver troubleshooting (… |  | 8 | 3 |  |  |  |
| Alert levels | 2 | 8 | 1 |  |  |  |
| CAS warnings |  | 11 |  |  |  |  |
| CAS cautions |  | 7 |  |  |  |  |
| CAS advisories |  | 2 |  |  |  |  |
| Voice alerts |  |  | 2 |  |  |  |
| Approach, GPS navigation and flight plan |  | 24 |  | 3 |  |  |
| Airspace |  | 4 |  |  |  |  |
| Databases and SD cards |  | 32 |  | 1 |  |  |
| Displays (PFD1 / MFD1), crosstalk and software |  | 16 | 2 |  |  |  |
| GIA 63W (integrated avionics), COM, NAV, G/S, GPS |  | 37 |  |  |  |  |
| GRS 79 AHRS, GMU 44, GDC 72 |  | 14 |  |  |  |  |
| GEA 71, GMA 1347, GTX, GDL 69A, GSR 56, GFC 700/ESP, other LRUs |  | 33 |  | 1 |  |  |
| Pilot-generated |  | 2 |  |  |  |  |
| Abnormal operation states |  | 1 |  |  |  |  |
| Archer-only messages (not in DA40NG guides) |  |  |  | 49 |  |  |
| Appendix B Database Management |  | 11 | 1 |  |  |  |
| Appendix D Frequently Asked Questions (display-relevant items only) |  | 5 | 3 |  |  |  |
| Appendix E Miscellaneous Map Symbols (fms-misc-map-symbols.png) |  | 10 | 1 |  |  |  |

## Approximate (158)

| ID | Item | Note |
|---|---|---|
| SYS-002 | Bezel control set (PFD vs MFD) | bezel.ts rebuilt from pfd-bezel-*-native figs: 1400x908 GDU, knob/key/legend positions within ~3-6 px; legends text-only (no Garmin art) |
| SYS-006 | SD card slots (2 per bezel, top right) | SD card behaviour in fms/sdcard.ts; no slot drawn on bezel [EST] |
| SYS-009 | MFD Power-up Page (splash) | power-up splash/DB pages in pfdx/power.ts; MagVar DB prompt not built |
| SYS-015 | NAV1 and COM1 flagged invalid (failed PFD) / NAV2 and COM2 flagged (f… | NAV/COM flags in reversion handled by cns; not re-verified |
| SYS-027 | LRU Information box (Status / Serial Number / Version) | LRU box exists; "Select LRU Window" menu option not found |
| SYS-033 | AHRS operating modes: Normal / No-GPS / No-Mag / No-Mag-No-Air / coas… | AHRS modes: GPS+ADC loss invalidates, mag loss -> heading invalid airborne; no coast mode |
| SYS-034 | AHRS backup GPS source switching | AHRS backup GPS message text in cns/sysmsgs.ts; no real dual-GPS switch |
| SYS-039 | GPS Solution states: ACQUIRING / 2D NAV / 2D DIFF NAV / 3D NAV / 3D D… | solution states, ACQUIRING/3D DIFF NAV only exercised |
| SYS-047 | Aux - GPS Status Page Menu | GPS1/GPS2 menu option not verified |
| SYS-048 | Approach is not active | approach not active logic in fms; alert text not verified |
| SYS-065 | PFD wind display option: Off / Option 1 (headwind-tailwind + crosswin… | wind Off/Opt1/2/3; Opt1 arrow glyph shape differs slightly from pfd-wind-options.png |
| SYS-103 | Aux - Utility | Aux - Utility (wave 1), not re-audited beyond logger |
| SYS-105 | Aux - System Setup 1 | System Setup 1 (wave 1) |
| SYS-106 | Aux - System Setup 2 | System Setup 2 (ESP, voice) |
| SYS-130 | Aux - System Setup 1/2 softkeys | Setup 1 / Setup 2 / Import / Export / Defaults; slots [EST]; Import/Export now work |
| SYS-133 | Crew Profile box (Active / Used / Available; Create, Delete, Rename b… | Crew Profile box Active/Used/Available + Create/Delete/Rename buttons |
| SYS-135 | Create Profile window | Create Profile confirm (auto name CREW PROFILE n) [EST] |
| SYS-136 | Rename Profile window | Rename by spelling in place; invalid name now gives SYS-145 message |
| SYS-148 | Pilot profile import succeeded. | guide has both "Crew profile import succeeded." and "Pilot profile import succeeded."; sim shows the Crew one |
| SYS-150 | Pilot profile export succeeded. | as SYS-148, "Crew profile export succeeded." used |
| SYS-151 | Date / Time box | Date/Time box (wave 1) |
| SYS-152 | Time Format: Local 12hr / Local 24hr / UTC | Time Format Local12/Local24/UTC |
| SYS-153 | Time Offset (+/-HH:MM) | Time Offset |
| SYS-154 | Display Units box | Display Units box |
| SYS-155 | NAV Angle: Magnetic(°) / True(°T) | NAV Angle |
| SYS-156 | MAG VAR (read-only, e.g. 6°E) | MAG VAR read-only |
| SYS-157 | DIS, SPD: Nautical(NM,KT) / Metric | DIS,SPD |
| SYS-158 | ALT, VS: Feet(FT,FPM) / Meters | ALT,VS |
| SYS-159 | Temperature: Celsius(°C) / Fahrenheit | Temperature |
| SYS-160 | Fuel: Gallons(GAL,GAL/HR) / IMP GALS / Kilograms / Liters / Pounds | Fuel units incl IMP GALS |
| SYS-161 | Weight: Pounds(LB) / Kilograms | Weight |
| SYS-162 | Position: HDDD°MM.MM' / HDDD°MM'SS.S" / MGRS 1m / MGRS 10m / UTM/UPS | Position incl MGRS/UTM |
| SYS-163 | BARO Transition Alert box | BARO Transition Alert box |
| SYS-164 | BARO Transition Alert Altitude: On/Off + altitude (default 18000FT) | altitude on/off + value |
| SYS-165 | BARO Transition Alert Level: On/Off + flight level (default FL180) | level on/off + value |
| SYS-166 | Airspace Alerts box | Airspace Alerts box |
| SYS-167 | Altitude Buffer (default 200FT) | Altitude Buffer |
| SYS-169 | Arrival Alert box | Arrival Alert box |
| SYS-170 | Arrival Alert On/Off and Distance (default 1.0NM, max 99.9) | On/Off + distance |
| SYS-175 | MFD Data Bar Fields 1-4 (defaults GS, DTK, TRK, ETE) | MFD Data Bar Fields 1-4 drop-downs with full option list + Defaults (wave 1); not re-audited |
| SYS-176 | GPS CDI Format Allowed: Auto / 2.0NM / 1.0NM / 0.3NM, System CDI read… | GPS CDI |
| SYS-177 | COM Configuration Channel Spacing: 25.0 kHz / 8.33 kHz | Channel Spacing |
| SYS-178 | Nearest Airport Runway Surface: Any / Hard Only / Hard/Soft / Water | Runway Surface |
| SYS-181 | Audio Voice: Female / Male | Voice Female/Male |
| SYS-182 | Timers box (Generic / Flight / Departure Time) | Timers box |
| SYS-183 | Generic timer direction Up / Dn and start value HH:MM:SS | Generic timer Up/Dn |
| SYS-184 | Generic timer button Start? / Stop? / Reset? | Start?/Stop?/Reset? |
| SYS-185 | Flight timer start criterion Pwr-On / In-Air | Pwr-On/In-Air |
| SYS-186 | Departure Time criterion Pwr-On / In-Air | Pwr-On/In-Air |
| SYS-187 | Trip Statistics box (Odometer, Trip Odometer, Trip Average GS, Maximu… | Trip Statistics |
| SYS-189 | Aux - Utility Page Menu | Utility menu (wave 1) |
| SYS-190 | Scheduler box (4 entries: Message, Type, Time, Remaining) | Scheduler 4 entries (6 visible rows, scrolls) |
| SYS-191 | Scheduler Type: One Time (default) / Periodic / Event | One Time / Periodic / Event |
| SYS-195 | Display backlight PFD Display / MFD Display: Auto / Manual + % | display Auto/Manual + %; Auto shows 100.00% (fig 24.38%, photocell not modelled) [EST] |
| FI-028 | ESP pitch/roll limit indications on attitude | ESP limit marks owned by AFCS area; not verified here |
| FI-045 | VNV Target Altitude readout | VNV target altitude gated; box position vs pfd-vnv-indications.png not re-measured |
| FI-050 | Vertical Deviation Limit Indicators | L/VNAV limit indicators drawn; not compared to figure |
| FI-086 | OBS mode | OBS mode works (st-obs.png); our CRS readout window/XTK placement differs slightly from pfd-obs-mode.png |
| FI-093 | Wind window Option 1 | wind option 1 glyph shape approximate |
| FI-119 | Pathways: gray preview boxes | gray preview boxes partly |
| FI-120 | Pathways: intercept boxes with corner pointers | intercept boxes with pointers; not compared to figure |
| EIS-014 | EIS - Engine page softkeys | DEC/INC/RST Fuel slots 4-6 exact; slot 1 shows "Engine" (exits, per the PG table) where the native figure shows it blank |
| CNS-038 | ADF/DME softkey label variants: "ADF/DME", "ADF" or "DME" | label "ADF/DME"; ADF and DME are not in sys.equipment, so the ADF-only/DME-only variants are not selectable |
| CNS-104 | PLAY key/lamp | PLAY lamp lit while a block plays; the sim has no recorded ATC audio, so a block is ~4 s of silence [EST] |
| CNS-086 | Clearance recorder/player (2.5 min, memory blocks) | PLAY once plays/stops, MKR/MUTE stops; no previous-block (double press) and nothing recorded (no ATC audio in the sim) |
| CNS-087 | Entertainment input: SiriusXM radio audio | XM radio audio not simulated (no entertainment audio); XM Radio page is the hazards/pages agents' |
| FM-004 | Nav status symbol: Left Procedure Turn | procedure turn L glyph drawn; not exercised in a scenario |
| FM-005 | Nav status symbol: Right Procedure Turn | procedure turn R, same |
| FM-006 | Nav status symbol: Left Holding Pattern | hold L glyph; KPAE test gave no hold leg |
| FM-007 | Nav status symbol: Right Holding Pattern | hold R, same |
| FM-009 | Nav status symbol: Left DME Arc/Radius to Fix Leg | arc L glyph, not exercised |
| FM-010 | Nav status symbol: Right DME Arc/Radius to Fix Leg | arc R glyph, not exercised |
| FM-011 | "Turn right to 021° in 8 seconds" | turn advisory text from navStatusLeft, white flashing; not exercised at a turn |
| FM-075 | Aviation: Taxiways (SafeTaxi) | taxiways drawn at close range; no full SafeTaxi detail |
| FM-084 | Aviation: VNAV Constraints | VNAV constraint tags left of flags; Show All variant not distinct |
| FM-085 | Aviation: (VNAV Constraints) Show All | VNAV constraint tags left of flags; Show All variant not distinct |
| FM-106 | SVT field-of-view lines | new: dashed FOV lines from aircraft, ±25° about heading [EST]; shots/map2/navmap-fov |
| FM-113 | Gray circle of uncertainty | gray translucent disk about the aircraft, radius by chart [EST from Figs 5-22..5-24: sec 2.4 NM, TAC 1.2, IFR Low 15, IFR High 12.5], capped at the range ring |
| FM-116 | Waypoint Information window (waypoint entry; title 'Waypoint Informat… | waypoint info window (fms/ident, wave 1) |
| FM-118 | Duplicate Waypoints window | Duplicate Waypoints window in fms/entry.ts |
| FM-122 | WPT - DEPARTURE INFORMATION | Departure Information view (wave 1) |
| FM-127 | Airport Frequencies box: frequency type labels | frequency labels |
| FM-130 | PFD Nearest Airports window menu: 'No Options' | 'No Options' menu (pfd area) |
| FM-131 | Airport Information window (PFD) | PFD Airport Information window |
| FM-132 | NRST - NEAREST AIRPORTS ('NRST - Nearest Airports') | NRST Nearest Airports (wave 1) |
| FM-133 | NRST - Nearest Airports top level | softkeys per figure (wave 1) |
| FM-134 | NRST - Nearest Airports Page Menu | menu |
| FM-137 | WPT - INTERSECTION INFORMATION ('WPT - Intersection Information') | WPT Intersection |
| FM-139 | NRST - NEAREST INTERSECTIONS ('NRST - Nearest Intersections') | NRST Intersections |
| FM-141 | WPT - NDB INFORMATION ('WPT - NDB Information') | WPT NDB |
| FM-142 | NRST - NEAREST NDB ('NRST - Nearest NDB') | NRST NDB |
| FM-143 | WPT - VOR INFORMATION ('WPT - VOR Information') | WPT VOR |
| FM-144 | NRST - NEAREST VOR ('NRST - Nearest VOR') | NRST VOR |
| FM-145 | NRST - Nearest VOR top level | VOR / FREQ keys |
| FM-146 | NRST - Nearest VOR Page Menu | menu |
| FM-147 | WPT - VRP INFORMATION ('WPT - VRP Information') | WPT VRP |
| FM-148 | NRST - NEAREST VRP ('NRST - Nearest VRP') | NRST VRP |
| FM-149 | WPT - USER WPT INFORMATION ('WPT - User WPT Information') | WPT User WPT |
| FM-150 | WPT - User WPT Information top level | New/Delete/Rename/Hide LST |
| FM-151 | WPT - User WPT Information Page Menu | menu |
| FM-152 | Waypoint Setup (user waypoint default storage) | Waypoint Setup |
| FM-153 | "Are you sure you want to create the new User Waypoint AAAAAA?" | create confirmation |
| FM-154 | "Do you want to rename the user waypoint AAAAAA to BBBBBB?" | rename confirmation |
| FM-155 | Delete user waypoint confirmation | delete confirmation |
| FM-158 | NRST - NEAREST USER WPTS ('NRST - Nearest User WPTS') | NRST User WPTS |
| FM-159 | NRST - NEAREST FREQUENCIES ('NRST - Nearest Frequencies') | NRST Frequencies |
| FM-160 | NRST - Nearest Frequencies Page Menu | menu |
| FM-167 | ARSPC AHEAD – Airspace ahead – less than 10 minutes. | wave 3: nested airspaces raise each message kind once, several kinds together (INSIDE ARSPC with ARSPC AHEAD for the next Class B shelf); the guide lists them … |
| FM-177 | Direct-to VNV altitude field with MSL / AGL choice | VNV ALT + offset fields; MSL/AGL choice for airports not separately verified this wave |
| FM-524 | Catalog plan action pop-up (ACTIVATE / EDIT) | ACTIVATE/EDIT handled by softkeys/ENT; no separate pop-up (wave 1) |
| FM-527 | Import confirmation (second ENT) | import starts on ENT in the file list (no second confirm) [EST] |
| FM-588 | Vertical Situation Display (VSD) inset | VSD inset exists (map/vsd.ts, map area); not re-audited here |
| FM-589 | Map - Navigation Map, Map Opt > Inset level (VSD) | Map Opt > Inset VSD (map area) |
| FM-642 | Aux - Trip Planning Page Menu | pages area |
| FM-643 | Trip Planning Auto page mode | pages area |
| FM-644 | Trip Planning Manual page mode | pages area |
| FM-646 | Trip Planning Waypoints (WPTs) mode | pages area |
| FM-655 | PFD map removed at extreme attitude | pfd area (attitude.ts) |
| HZ-005 | Connext® Registration | new Connext Registration window (Fig 6-3 layout), auto-opens when unregistered; access-code entry [EST]; cnxt-registration |
| HZ-054 | Product display matrix by map (Table 6-4) | matrix followed for PFD/nav/WDL; Aux Video n/a; Trip Planning/Nearest overlays not checked |
| HZ-087 | Overlay: Infrared Satellite "IR SAT" (Connext; listed for FIS-B too) | new IR SAT raster from model cloud-top temperature, grey scale; legend reuses Cloud Tops [EST] |
| HZ-105 | Connext Comm Error [1] | error code numbering not in guide; sim raises [5] no signal and [7] link timeout only |
| HZ-106 | Connext Comm Error [2] | error code numbering not in guide; sim raises [5] no signal and [7] link timeout only |
| HZ-107 | Connext Comm Error [3] | error code numbering not in guide; sim raises [5] no signal and [7] link timeout only |
| HZ-108 | Connext Comm Error [4] | error code numbering not in guide; sim raises [5] no signal and [7] link timeout only |
| HZ-110 | Connext Comm Error [6] | error code numbering not in guide; sim raises [5] no signal and [7] link timeout only |
| HZ-112 | Connext Comm Error [8] | error code numbering not in guide; sim raises [5] no signal and [7] link timeout only |
| HZ-113 | Connext Comm Error [9] | error code numbering not in guide; sim raises [5] no signal and [7] link timeout only |
| HZ-122 | Data link weather in reversionary mode | auto requests continue (updater independent of display); Data Request window only on MFD page |
| AF-019 | "FLC" active + Airspeed Reference "nnnKT" | FLC present IAS, 1 kt/press, NOSE UP = slower, never away from SA. Range clamped 70-185 (PG table 90-185; AFM AP minimum 70) [EST] |
| AX-002 | SafeTaxi airport depiction (enhanced airport layout at close range) | runways/taxiways at close range; declutter with Detail; not full SafeTaxi |
| AX-003 | Airport Hot Spot outline (magenta circle/outline) | hot spots for KSEA (1), KBFI (3), KPAE (1), KGRF (1) read off the FAA airport diagrams via their georeference (map/hotspots.ts), translucent magenta outlines i… |
| AX-004 | SafeTaxi declutter via Detail softkey (Detail All / Detail 3 / Detail… | runways/taxiways at close range; declutter with Detail; not full SafeTaxi |
| AX-007 | Preferred Charts Source | Preferred Charts Source shows FliteCharts only (no ChartView on this airplane), not selectable |
| AX-013 | WPT - Airport Information, Info view (chart plus Airport/Info/Runways… | Info view with chart (FliteCharts: Info key cycles info charts) |
| AX-018 | Chart full-screen header bar ("Airport KPDK  Info AIRPORT, AIRPORT IN… | full-screen header bar one line; layout approximate |
| AX-024 | CHRT Opt level (FliteCharts) | FliteCharts CHRT Opt: All(3) Fit WDTH(8) Full SCN(9) Back(11); slots after the ChartView level [EST]; 45 s revert from the bar |
| AX-067 | "Activation Required" (yellow, centre of Map - Weather Data Link page) | WDL page owned by hazards; XM Info shows ACTIVATION REQUIRED |
| AX-082 | Phone connection lines (blue dashed = calling/incoming; green dashed … | connection lines; calling drawn blue dashed [EST colour vs figure] |
| AX-106 | ESP Roll Limit Indicators (double ticks on the roll scale at ±45°) | ±45 deg double ticks, on-side moves to 30 when engaged; hidden with AP on / below 200 ft / ESP off / not installed. Were never drawn (overlay not called by the… |
| AX-114 | Checklist page (CHKLIST group) | checklist page (wave 1) |
| AX-115 | Checklist page softkeys | Check/Uncheck/Emergency/Exit |
| AX-116 | Checklist Group drop-down list | group list |
| AX-117 | Checklist selection drop-down list | checklist list |
| AX-118 | Emergency checklists group | emergency group |
| AX-131 | "WEATHER DATA LINK FAILED" | WDL page (hazards) |
| AX-133 | "DETECTING ACTIVATION" | WDL (hazards) |
| AX-134 | "WAITING FOR DATA..." | WDL (hazards) |
| AP-012 | Annunciator test mode (ANN Test) | ANN Test (Aux - System Status) now plays the annunciation test sound (warning then caution tone) [EST: real test tone]; the MENU "Enable Annunciator Test Mode"… |
| AP-053 | Warning tone (continuous) | warning tone repeats (high-low chime every 1.1 s) until acknowledged; verified in headed Chromium; the guide only says "continuous aural tone" [EST: the sound] |
| AP-054 | Caution tone (single) | caution: one struck chime (880 Hz); verified headed; [EST: the sound] |
| AP-129 | MFD1 KEYSTK – MFD1 [key name] is stuck. | text exact, level message; from the list; [key name] rendered as "ENT" [EST] |
| AP-134 | PFD1 KEYSTK – PFD1 [key name] is stuck. | text exact, level message; from the list; [key name] rendered as "ENT" [EST] |
| DB-008 | Database Details (per-display database information) | Database Details window, contents [EST] (guide shows none); ENT/FMS/CLR close; blank softkeys |
| DB-015 | Waypoint alert "Next DTK ###° in # seconds" / "Next HDG ###° in # sec… | Next DTK/HDG messages from fms navStatusLeft; not exercised |
| DB-016 | Turn advisory "Turn [right/left] to ###° in # seconds" | turn advisory, same |
| DB-017 | "Turn [right/left] to ###° now" / "Next [DTK/HDG] to ###° now" | "...now", same |
| DB-021 | ARTCC Frequency or FSS Frequency symbol | ARTCC/FSS only in NRST lists, no map symbol |

## Every item

| ID | Kind | Display | Item | Status |
|---|---|---|---|---|
| SYS-001 | mode | PFD+MFD | Installed LRU configuration (drives System Status rows and which pages/softkeys… | done |
| SYS-002 | mode | PFD+MFD | Bezel control set (PFD vs MFD) | approx |
| SYS-003 | mode | MFD | Default map recall (hold CLR) | done |
| SYS-005 | annunciation | MFD | Momentary digital heading readout left of HSI (HDG knob push / sync) | done |
| SYS-006 | mode | PFD+MFD | SD card slots (2 per bezel, top right) | approx |
| SYS-007 | mode | PFD+MFD | Power-up self-test (lamp test) | done |
| SYS-008 | annunciation | PFD | AHRS ALIGN: Remain Stationary | done |
| SYS-009 | page | MFD | MFD Power-up Page (splash) | approx |
| SYS-010 | dialog | MFD | Power-up page continue prompt (press ENT to continue) | done |
| SYS-011 | dialog | MFD | Magnetic Field Variation Database update prompt (OK) | done |
| SYS-012 | mode | PFD+MFD | Normal operation (PFD flight instruments; MFD moving map with EIS strip at left) | done |
| SYS-013 | mode | Both (rever… | Reversionary mode (manual) | done |
| SYS-014 | mode | Both (rever… | Reversionary mode (automatic, display failure) | done |
| SYS-015 | annunciation | Both (rever… | NAV1 and COM1 flagged invalid (failed PFD) / NAV2 and COM2 flagged (failed MFD) | approx |
| SYS-016 | annunciation | PFD | Attitude red X (attitude invalid) | done |
| SYS-017 | annunciation | PFD | CALIBRATE AHRS/MAG | done |
| SYS-018 | annunciation | PFD | GPS LOI | done |
| SYS-019 | annunciation | PFD | Airspeed red X (airspeed tape invalid) | done |
| SYS-020 | annunciation | PFD | Vertical speed amber X (VSI invalid) | done |
| SYS-021 | annunciation | PFD | Heading red X (heading box invalid) | done |
| SYS-022 | annunciation | PFD | Altitude red X (altimeter invalid) | done |
| SYS-023 | annunciation | PFD | OAT amber X | done |
| SYS-024 | annunciation | PFD | XPDR FAIL | done |
| SYS-025 | annunciation | PFD+MFD | Other red/amber X on any field (engine gauges, NAV/COM, etc.) | done |
| SYS-026 | page | MFD | Aux - System Status | done |
| SYS-027 | window | MFD | LRU Information box (Status / Serial Number / Version) | approx |
| SYS-028 | window | MFD | Airframe box | done |
| SYS-029 | window | MFD | MFD1 Database box / PFD1 Database box | done |
| SYS-030 | softkey-level | MFD | Aux - System Status softkeys | done |
| SYS-031 | menu | MFD | Aux - System Status Page Menu | done |
| SYS-032 | voice | Audio panel | Annunciation test tone | done |
| SYS-033 | mode | PFD | AHRS operating modes: Normal / No-GPS / No-Mag / No-Mag-No-Air / coast-on-gyros | approx |
| SYS-034 | mode | PFD | AHRS backup GPS source switching | approx |
| SYS-035 | page | MFD | Aux - GPS Status | done |
| SYS-036 | window | MFD | Constellation sky view | done |
| SYS-037 | window | MFD | Satellite Status box | done |
| SYS-038 | window | MFD | GPS Status box | done |
| SYS-039 | annunciation | MFD | GPS Solution states: ACQUIRING / 2D NAV / 2D DIFF NAV / 3D NAV / 3D DIFF NAV | approx |
| SYS-040 | annunciation | MFD | SBAS field states: Active / Inactive / Disabled | done |
| SYS-041 | window | MFD | GPS Signal Strength bar graph | done |
| SYS-042 | window | MFD | RAIM Prediction box | done |
| SYS-043 | annunciation | MFD | RAIM prediction states: Compute RAIM? / Computing Availability / RAIM Available… | done |
| SYS-045 | window | MFD | SBAS Selection box | done |
| SYS-046 | softkey-level | MFD | Aux - GPS Status softkeys | done |
| SYS-047 | menu | MFD | Aux - GPS Status Page Menu | approx |
| SYS-048 | alert | PFD | Approach is not active | approx |
| SYS-049 | alert | PFD | RAIM not available from FAF to MAP | done |
| SYS-050 | annunciation | PFD+MFD | Softkey annunciator states: green bar (on) / grey bar (off) / subdued (dimmed, … | done |
| SYS-051 | mode | PFD+MFD | Softkey sub-level timeout (revert after 45 s inactivity) | done |
| SYS-052 | annunciation | PFD | Alerts softkey label states: Alerts / flashing Message / inverse (black on whit… | done |
| SYS-056 | softkey-level | PFD | PFD Map/HSI > Lightning level | done |
| SYS-063 | mode | PFD | PFD map layout: Map Off / Inset Map / HSI Map / TFC Map | done |
| SYS-064 | mode | PFD | PFD map declutter: All (no declutter) / Detail 3 (land data off) / Detail 2 (la… | done |
| SYS-065 | mode | PFD | PFD wind display option: Off / Option 1 (headwind-tailwind + crosswind) / Optio… | approx |
| SYS-066 | mode | PFD | Bearing 1 / Bearing 2 source cycle: NAV1, NAV2, GPS (waypoint ident + GPS dista… | done |
| SYS-072 | softkey-level | MFD | Map Opt > Inset level (VSD) | done |
| SYS-080 | window | PFD+MFD | Page Menu window (title "Page Menu", inner box "Options") | done |
| SYS-081 | menu | PFD | Page Menu "No Options" state | done |
| SYS-082 | menu | MFD | FPL Page Menu example (Figure 1-10) | done |
| SYS-083 | window | MFD | Page group window (page list above tabs Map WPT Aux FPL NRST EIS) | done |
| SYS-084 | window | MFD | Active page title ("<Group> - <Page>") below Navigation Data Bar | exact |
| SYS-103 | page | MFD | Aux - Utility | approx |
| SYS-105 | page | MFD | Aux - System Setup 1 | approx |
| SYS-106 | page | MFD | Aux - System Setup 2 | approx |
| SYS-111 | page | MFD | Aux - Maintenance WiFi Setup | n/a |
| SYS-130 | softkey-level | MFD | Aux - System Setup 1/2 softkeys | approx |
| SYS-131 | menu | MFD | Aux - System Setup Page Menu | done |
| SYS-132 | dialog | MFD | Restore Setup X Page Defaults? (OK / Cancel) | done |
| SYS-133 | window | MFD | Crew Profile box (Active / Used / Available; Create, Delete, Rename buttons) | approx |
| SYS-134 | setting | MFD | Crew Profile: Active profile | done |
| SYS-135 | window | MFD | Create Profile window | approx |
| SYS-136 | window | MFD | Rename Profile window | approx |
| SYS-137 | window | MFD | Delete Profile window | done |
| SYS-138 | window | MFD | Crew Profile Importing window (+ import results window) | done |
| SYS-139 | window | MFD | Crew Profile Exporting window (+ results) | done |
| SYS-140 | dialog | MFD | Overwrite existing profile? OK or CANCEL | done |
| SYS-141 | dialog | MFD | Overwrite existing file? (OK or CANCEL) | done |
| SYS-142 | dialog | MFD | Crew profile import succeeded. | done |
| SYS-143 | dialog | MFD | Crew profile export succeeded. | done |
| SYS-144 | dialog | MFD | No pilot profile plan files found to import. | done |
| SYS-145 | dialog | MFD | Profile name invalid. Enter a different profile name. | done |
| SYS-146 | dialog | MFD | All available pilot profiles in use. Delete a profile before importing another. | done |
| SYS-147 | dialog | MFD | Pilot profile import failed. | done |
| SYS-148 | dialog | MFD | Pilot profile import succeeded. | approx |
| SYS-149 | dialog | MFD | Pilot profile export failed. | done |
| SYS-150 | dialog | MFD | Pilot profile export succeeded. | approx |
| SYS-151 | window | MFD | Date / Time box | approx |
| SYS-152 | setting | MFD | Time Format: Local 12hr / Local 24hr / UTC | approx |
| SYS-153 | setting | MFD | Time Offset (+/-HH:MM) | approx |
| SYS-154 | window | MFD | Display Units box | approx |
| SYS-155 | setting | MFD | NAV Angle: Magnetic(°) / True(°T) | approx |
| SYS-156 | setting | MFD | MAG VAR (read-only, e.g. 6°E) | approx |
| SYS-157 | setting | MFD | DIS, SPD: Nautical(NM,KT) / Metric | approx |
| SYS-158 | setting | MFD | ALT, VS: Feet(FT,FPM) / Meters | approx |
| SYS-159 | setting | MFD | Temperature: Celsius(°C) / Fahrenheit | approx |
| SYS-160 | setting | MFD | Fuel: Gallons(GAL,GAL/HR) / IMP GALS / Kilograms / Liters / Pounds | approx |
| SYS-161 | setting | MFD | Weight: Pounds(LB) / Kilograms | approx |
| SYS-162 | setting | MFD | Position: HDDD°MM.MM' / HDDD°MM'SS.S" / MGRS 1m / MGRS 10m / UTM/UPS | approx |
| SYS-163 | window | MFD | BARO Transition Alert box | approx |
| SYS-164 | setting | MFD | BARO Transition Alert Altitude: On/Off + altitude (default 18000FT) | approx |
| SYS-165 | setting | MFD | BARO Transition Alert Level: On/Off + flight level (default FL180) | approx |
| SYS-166 | window | MFD | Airspace Alerts box | approx |
| SYS-167 | setting | MFD | Altitude Buffer (default 200FT) | approx |
| SYS-169 | window | MFD | Arrival Alert box | approx |
| SYS-170 | setting | MFD | Arrival Alert On/Off and Distance (default 1.0NM, max 99.9) | approx |
| SYS-171 | annunciation | PFD | Arrival at waypoint (Navigation Status box) | done |
| SYS-172 | annunciation | PFD | Arriving at waypoint (Navigation Status box) | done |
| SYS-174 | setting | MFD | Flight Director Format Active: Single Cue (read-only) | done |
| SYS-175 | setting | MFD | MFD Data Bar Fields 1-4 (defaults GS, DTK, TRK, ETE) | approx |
| SYS-176 | setting | MFD | GPS CDI Format Allowed: Auto / 2.0NM / 1.0NM / 0.3NM, System CDI read-only | approx |
| SYS-177 | setting | MFD | COM Configuration Channel Spacing: 25.0 kHz / 8.33 kHz | approx |
| SYS-178 | setting | MFD | Nearest Airport Runway Surface: Any / Hard Only / Hard/Soft / Water | approx |
| SYS-180 | setting | MFD | Stability & Protection Status: Enabled / Disabled | done |
| SYS-181 | setting | MFD | Audio Voice: Female / Male | approx |
| SYS-182 | window | MFD | Timers box (Generic / Flight / Departure Time) | approx |
| SYS-183 | setting | MFD | Generic timer direction Up / Dn and start value HH:MM:SS | approx |
| SYS-184 | dialog | MFD | Generic timer button Start? / Stop? / Reset? | approx |
| SYS-185 | setting | MFD | Flight timer start criterion Pwr-On / In-Air | approx |
| SYS-186 | setting | MFD | Departure Time criterion Pwr-On / In-Air | approx |
| SYS-187 | window | MFD | Trip Statistics box (Odometer, Trip Odometer, Trip Average GS, Maximum GS) | approx |
| SYS-188 | window | MFD | Flight Data Logger box (Status, e.g. Logging Data) | done |
| SYS-189 | menu | MFD | Aux - Utility Page Menu | approx |
| SYS-190 | window | MFD | Scheduler box (4 entries: Message, Type, Time, Remaining) | approx |
| SYS-191 | setting | MFD | Scheduler Type: One Time (default) / Periodic / Event | approx |
| SYS-193 | window | PFD | Alerts window (PFD lower right) | exact |
| SYS-194 | menu | PFD | PFD Setup Menu | done |
| SYS-195 | setting | PFD | Display backlight PFD Display / MFD Display: Auto / Manual + % | approx |
| SYS-196 | setting | PFD | Key backlight PFD Key / MFD Key: Auto / Manual + % | done |
| SYS-197 | mode | PFD+MFD | Backlight control location: PFD only in normal mode; remaining display in rever… | done |
| FI-001 | mode | PFD | PFD default layout (non-SVT, blue sky / brown ground) | exact |
| FI-002 | mode | PFD | PFD additional information layout | done |
| FI-003 | softkey-level | PFD | PFD top level | exact |
| FI-004 | softkey-level | PFD | PFD Opt (second level) | done |
| FI-005 | softkey-level | PFD | PFD Opt > SVT | done |
| FI-006 | softkey-level | PFD | PFD Opt > Wind | done |
| FI-007 | softkey-level | PFD | PFD Opt > ALT Units | done |
| FI-008 | softkey-level | PFD | Map/HSI (second level) | done |
| FI-009 | softkey-level | PFD | Map/HSI > Layout | done |
| FI-011 | window | PFD | Airspeed Indicator tape | exact |
| FI-012 | annunciation | PFD | Airspeed pointer red at VNE | done |
| FI-013 | annunciation | PFD | Airspeed color bands | done |
| FI-014 | annunciation | PFD | VMCA red bar / VYSE cyan bar | n/a |
| FI-015 | annunciation | PFD | Airspeed Trend Vector | done |
| FI-016 | window | PFD | True airspeed readout "TAS nnnKT" | exact |
| FI-017 | annunciation | PFD | Vspeed bugs (Glide, Vr, Vx, Vy) | done |
| FI-018 | annunciation | PFD | Vspeed changed-value asterisk | done |
| FI-019 | window | PFD | References window ("References") | done |
| FI-020 | menu | PFD | References Page Menu | done |
| FI-021 | window | PFD | UP/DOWN window (timer direction pop-up) | done |
| FI-022 | dialog | PFD | Timer "Start?" / "Stop?" / "Reset?" | done |
| FI-023 | window | PFD | Timer readout "TMR hh:mm:ss" | done |
| FI-024 | window | PFD | System time "UTC hh:mm:ss" | exact |
| FI-025 | setting | PFD | MINS selector | done |
| FI-026 | window | PFD | Attitude Indicator | exact |
| FI-027 | annunciation | PFD | Slip/Skid indicator | done |
| FI-028 | annunciation | PFD | ESP pitch/roll limit indications on attitude | approx |
| FI-029 | annunciation | PFD | Red unusual-attitude pitch chevrons | done |
| FI-030 | window | PFD | Altimeter tape | exact |
| FI-031 | window | PFD | Selected Altitude box with bug icon | exact |
| FI-032 | annunciation | PFD | Selected Altitude bug on tape | done |
| FI-033 | annunciation | PFD | Altitude Trend Vector | done |
| FI-034 | window | PFD | Barometric setting box (in / hPa) | exact |
| FI-035 | annunciation | PFD | STD BARO display | done |
| FI-036 | mode | PFD | Metric altitude overlay | done |
| FI-037 | annunciation | PFD | Baro Transition Alert (altitude) | done |
| FI-038 | annunciation | PFD | Baro Transition Alert (flight level) | done |
| FI-041 | annunciation | PFD | MDA/DH altitude bug on tape | done |
| FI-042 | window | PFD | Vertical Speed Indicator | done |
| FI-043 | annunciation | PFD | Required Vertical Speed Indicator (RVSI) | done |
| FI-044 | annunciation | PFD | Vertical Deviation Indicator (VDI) | done |
| FI-045 | window | PFD | VNV Target Altitude readout | approx |
| FI-046 | annunciation | PFD | Glideslope Indicator | done |
| FI-047 | annunciation | PFD | "NO GS" | done |
| FI-048 | annunciation | PFD | Glidepath Indicator | done |
| FI-049 | annunciation | PFD | "NO GP" | done |
| FI-050 | annunciation | PFD | Vertical Deviation Limit Indicators | approx |
| FI-051 | window | PFD | HSI 360 deg compass rose | exact |
| FI-053 | window | PFD | Current heading readout box | done |
| FI-054 | window | PFD | Selected Heading readout (cyan) | done |
| FI-055 | annunciation | PFD | Heading bug | done |
| FI-056 | window | PFD | DTK / CRS readout | done |
| FI-057 | annunciation | PFD | Current Track Indicator | done |
| FI-058 | mode | PFD | Navigation angle True vs Magnetic | done |
| FI-060 | window | PFD | Turn Rate Indicator and Turn Rate Trend Vector | done |
| FI-061 | annunciation | PFD | Course pointer / To-From indicator | done |
| FI-062 | annunciation | PFD | Navigation source label on HSI | done |
| FI-063 | window | PFD | Bearing 1 Information Window | exact |
| FI-064 | window | PFD | Bearing 2 Information Window | done |
| FI-065 | annunciation | PFD | Bearing pointers BRG1 (single) / BRG2 (double) | done |
| FI-066 | annunciation | PFD | Bearing window "NO DATA" | done |
| FI-067 | window | PFD | DME Information Window | exact |
| FI-068 | window | PFD | Course Deviation Indicator and lateral deviation scale | done |
| FI-069 | annunciation | PFD | Crosstrack error "XTK n.nnNM" | done |
| FI-070 | mode | PFD | CDI source cycle FMS -> NAV1 -> NAV2 -> FMS | done |
| FI-071 | mode | PFD | Automatic GPS -> LOC source switch | done |
| FI-072 | annunciation | PFD | Flight phase "DPRT" | done |
| FI-073 | annunciation | PFD | Flight phase "TERM" | done |
| FI-074 | annunciation | PFD | Flight phase "ENR" | done |
| FI-075 | annunciation | PFD | Flight phase "OCN" | done |
| FI-076 | annunciation | PFD | Flight phase "LNAV" | done |
| FI-077 | annunciation | PFD | Flight phase "LNAV+V" | done |
| FI-078 | annunciation | PFD | Flight phase "L/VNAV" | done |
| FI-079 | annunciation | PFD | Flight phase "LPV" | done |
| FI-080 | annunciation | PFD | Flight phase "LP+V" | done |
| FI-081 | annunciation | PFD | Flight phase "LP" | done |
| FI-082 | annunciation | PFD | Flight phase "MAPR" | done |
| FI-083 | annunciation | PFD | Selected CDI scale shown instead of phase (e.g. "1.0NM"/"0.3NM") | done |
| FI-084 | annunciation | PFD | "HDG LEG" | done |
| FI-086 | mode | PFD | OBS mode | approx |
| FI-087 | annunciation | PFD | "OBS" | done |
| FI-088 | annunciation | PFD | "SUSP" + SUSP softkey | done |
| FI-089 | window | PFD | OAT readout "OAT n°C" | exact |
| FI-090 | window | PFD | ISA temperature deviation "ISA +n°C" | exact |
| FI-091 | window | PFD | Ground speed "GS nnnKT" | exact |
| FI-093 | window | PFD | Wind window Option 1 | approx |
| FI-094 | window | PFD | Wind window Option 2 | done |
| FI-095 | window | PFD | Wind window Option 3 | done |
| FI-096 | annunciation | PFD | "NO WIND DATA" | done |
| FI-097 | window | PFD | VNV indications set (target altitude, RVSI, VDI) | done |
| FI-098 | alert | PFD | TOD within 1 minute | done |
| FI-100 | annunciation | PFD | Marker beacon "O" | done |
| FI-101 | annunciation | PFD | Marker beacon "M" | done |
| FI-102 | annunciation | PFD | Marker beacon "I" | done |
| FI-103 | annunciation | PFD | Altitude alert: within 1000 ft | done |
| FI-104 | annunciation | PFD | Altitude alert: within 200 ft | done |
| FI-105 | annunciation | PFD | Altitude alert: deviation +/-200 ft | done |
| FI-106 | voice | PFD | Altitude alert tone | done |
| FI-107 | annunciation | PFD | "LOW ALT" | done |
| FI-108 | window | PFD | MDA/DH box "BARO MIN nnnnFT" | done |
| FI-109 | window | PFD | MDA/DH box "COMP MIN nnnnFT" | done |
| FI-110 | annunciation | PFD | Minimums alert: within 100 ft | done |
| FI-111 | annunciation | PFD | Minimums alert: reached | done |
| FI-112 | voice | PFD | "Minimums. Minimums" | done |
| FI-113 | mode | PFD | SVT on (synthetic terrain) | exact |
| FI-114 | mode | PFD | SVT off (blue over brown) | done |
| FI-115 | mode | PFD | SVT disabled fallback | done |
| FI-116 | annunciation | PFD | Pathways: magenta boxes | done |
| FI-117 | annunciation | PFD | Pathways: green boxes | done |
| FI-118 | annunciation | PFD | Pathways: white boxes | done |
| FI-119 | annunciation | PFD | Pathways: gray preview boxes | approx |
| FI-120 | annunciation | PFD | Pathways: intercept boxes with corner pointers | approx |
| FI-121 | annunciation | PFD | Flight Path Marker (FPM) | done |
| FI-122 | annunciation | PFD | Zero Pitch Line | done |
| FI-123 | annunciation | PFD | Horizon Heading marks | done |
| FI-124 | annunciation | PFD | SVT traffic symbols (3-D) | done |
| FI-125 | annunciation | PFD | Airport sign without identifier | done |
| FI-126 | annunciation | PFD | Airport sign with identifier | done |
| FI-127 | annunciation | PFD | SVT runways | done |
| FI-128 | annunciation | PFD | SVT terrain caution shading (yellow) | done |
| FI-129 | annunciation | PFD | SVT terrain warning shading (red) + potential impact point | done |
| FI-132 | mode | PFD | SVT unusual-attitude sky/earth bar | done |
| FI-134 | annunciation | PFD | "GPS INTEG OK" | done |
| FI-137 | mode | PFD | Unusual attitude declutter | done |
| EIS-001 | window | MFD | EIS strip (engine display) | exact |
| EIS-002 | window | MFD | "Load %" dial | exact |
| EIS-003 | window | MFD | "RPM" dial | exact |
| EIS-004 | window | MFD | "FFlow GPH" digital | exact |
| EIS-005 | window | MFD | "Oil Temp" bar | exact |
| EIS-006 | window | MFD | "Oil Press" bar | exact |
| EIS-007 | window | MFD | "Coolant Temp" bar | exact |
| EIS-008 | window | MFD | "Fuel Temp" bar (L/R pointers) | exact |
| EIS-009 | window | MFD | "Fuel Qty Gal" bar (L/R pointers) | exact |
| EIS-010 | annunciation | MFD/PFD | Amber "X" over an EIS instrument | done |
| EIS-011 | annunciation | MFD/PFD | Dashes "---" instead of value | done |
| EIS-012 | annunciation | MFD/PFD | EIS caution/warning coloring | done |
| EIS-013 | page | MFD | EIS - Engine | exact |
| EIS-014 | softkey-level | MFD | EIS - Engine page softkeys | approx |
| EIS-015 | window | MFD | Engine page "Load %" dial | exact |
| EIS-016 | window | MFD | Engine page "RPM" dial | exact |
| EIS-017 | window | MFD | Engine page "Oil bar" dial | exact |
| EIS-018 | window | MFD | Engine page "Oil °C" dial | exact |
| EIS-019 | window | MFD | "Fluids" box: Coolant °C and Gearbox °C vertical bars | exact |
| EIS-020 | window | MFD | "Electrical" box: Volts and Amps | exact |
| EIS-021 | window | MFD | "Total Service" box | exact |
| EIS-022 | window | MFD | "Fuel System" box | exact |
| EIS-023 | window | MFD | "Fuel Calculator" box | exact |
| EIS-024 | mode | MFD | Fuel totalizer adjust | done |
| EIS-025 | mode | MFD | Fuel totalizer reset | done |
| EIS-026 | annunciation | MFD/PFD | Fuel Range Ring | done |
| EIS-027 | mode | PFD (or MFD) | Reversionary mode with EIS strip | done |
| CNS-001 | window | PFD+MFD | NAV Frequency Box (NAV1 upper row, NAV2 lower row) | exact |
| CNS-002 | window | PFD+MFD | COM Frequency Box (COM1 upper, COM2 lower) | exact |
| CNS-003 | window | PFD | Transponder Data Box ("XPDR" code, mode, reply) | exact |
| CNS-004 | window | PFD | ADF/DME Tuning Window (title "ADF/DME Tuning") | exact |
| CNS-005 | window | Audio panel | GMA 1347 audio panel (24 controls, triangular lamp above each key) | exact |
| CNS-006 | window | Bezel | PFD/MFD NAV/COM bezel controls (NAV VOL/ID, NAV knob, NAV transfer, COM VOL/SQ,… | done |
| CNS-007 | annunciation | PFD | COM station name strip (e.g. "KIXD TOWER") below COM box | done |
| CNS-008 | annunciation | PFD+MFD | COM active frequency GREEN (selected transmitter) | exact |
| CNS-009 | annunciation | PFD+MFD | COM Frequency Transfer Arrow (cyan, between active and standby) | exact |
| CNS-010 | annunciation | PFD+MFD | COM Frequency Tuning Box (cyan box around standby) | exact |
| CNS-011 | annunciation | PFD+MFD | "SQ" Automatic Squelch disabled indication | done |
| CNS-012 | annunciation | PFD+MFD | "TX" transmit indication (white) | done |
| CNS-013 | annunciation | PFD+MFD | "RX" receive indication (white) | done |
| CNS-014 | annunciation | PFD+MFD | COM volume "nn% VOL" | done |
| CNS-015 | mode | PFD+MFD | COM emergency tune 121.500 | done |
| CNS-017 | mode | PFD+MFD | COM 8.33 kHz display format (3-decimal frequencies e.g. 136.990) | done |
| CNS-019 | mode | PFD+MFD | COM auto-tune from MFD pages (ENT loads standby of selected COM) | done |
| CNS-024 | annunciation | PFD+MFD | NAV active frequency GREEN (radio selected on CDI) | exact |
| CNS-025 | annunciation | PFD+MFD | NAV Frequency Transfer Arrow | exact |
| CNS-026 | annunciation | PFD+MFD | NAV Tuning Box (cyan) | done |
| CNS-027 | annunciation | PFD+MFD | "ID" Morse code audio indication (white) | done |
| CNS-028 | annunciation | PFD+MFD | Decoded Morse station identifier (e.g. "TOP", "STJ") | done |
| CNS-029 | annunciation | PFD+MFD | NAV volume "VOL nn%" | done |
| CNS-031 | mode | PFD+MFD | NAV auto-tune from MFD pages (ENT loads NAV standby) | done |
| CNS-032 | mode | PFD+MFD | NAV auto-tune on approach load/activation (VOR, ILS/LOC) | done |
| CNS-099 | mode | Audio panel | Marker beacon audio states: On / Muted / Deselected | done |
| CNS-100 | mode | Audio panel | Marker sensitivity HI SENS / LO SENS | done |
| CNS-038 | softkey-level | PFD | ADF/DME softkey label variants: "ADF/DME", "ADF" or "DME" | approx |
| CNS-039 | annunciation | PFD | ADF active frequency field (green) | done |
| CNS-040 | annunciation | PFD | ADF standby frequency field (cursor, digit entry) | done |
| CNS-041 | setting | PFD | ADF Mode: ANT / ADF / ADF/BFO / ANT/BFO | done |
| CNS-042 | setting | PFD | ADF Volume nn% | done |
| CNS-043 | setting | PFD | DME tuning mode: NAV1 / NAV2 / HOLD | done |
| CNS-044 | window | PFD | DME Tuning Window (DME-only installs) | n/a |
| CNS-045 | softkey-level | PFD | XPDR Mode Selection level | exact |
| CNS-046 | softkey-level | PFD | XPDR Code Selection level | exact |
| CNS-047 | mode | PFD | Code entry by FMS knob (alternative to softkeys) | done |
| CNS-048 | annunciation | PFD | "STBY" (white code and mode) | done |
| CNS-049 | annunciation | PFD | "ON" mode (white on ground / green airborne) | done |
| CNS-050 | annunciation | PFD | "ALT" mode (white on ground / green airborne) | done |
| CNS-051 | annunciation | PFD | Reply indicator "R" (white, momentary) | done |
| CNS-052 | annunciation | PFD | VFR code "1200" | done |
| CNS-053 | annunciation | PFD | "Ident" (green, in mode field, 18 s) | done |
| CNS-054 | window | PFD | Flight ID field in Timer/References window (max 7 chars) | n/a |
| CNS-055 | annunciation | PFD | Flight ID "updating" text | n/a |
| CNS-056 | annunciation | Audio panel | COM1 MIC key/lamp | done |
| CNS-057 | annunciation | Audio panel | COM1 key/lamp (receive) | done |
| CNS-058 | annunciation | Audio panel | COM2 MIC key/lamp | done |
| CNS-059 | annunciation | Audio panel | COM2 key/lamp (receive) | done |
| CNS-060 | annunciation | Audio panel | COM3 MIC key | done |
| CNS-061 | annunciation | Audio panel | COM3 key | done |
| CNS-062 | annunciation | Audio panel | COM 1/2 (Split COM) key/lamp | done |
| CNS-063 | annunciation | Audio panel | TEL key/lamp | done |
| CNS-064 | annunciation | Audio panel | PA key | done |
| CNS-065 | annunciation | Audio panel | SPKR key/lamp | done |
| CNS-066 | annunciation | Audio panel | MKR/MUTE key/lamp | done |
| CNS-067 | annunciation | Audio panel | HI SENS key/lamp | done |
| CNS-068 | annunciation | Audio panel | DME key/lamp | done |
| CNS-069 | annunciation | Audio panel | NAV1 key/lamp | done |
| CNS-070 | annunciation | Audio panel | ADF key/lamp | done |
| CNS-101 | annunciation | Audio panel | NAV2 key/lamp | done |
| CNS-102 | annunciation | Audio panel | AUX key | done |
| CNS-103 | annunciation | Audio panel | MAN SQ key/lamp | done |
| CNS-104 | annunciation | Audio panel | PLAY key/lamp | approx |
| CNS-105 | annunciation | Audio panel | PILOT key/lamp (pilot isolation) | done |
| CNS-106 | annunciation | Audio panel | COPLT key/lamp (copilot isolation) | done |
| CNS-107 | annunciation | Audio panel | VOL lamp / SQ lamp (under PILOT/PASS knob) | done |
| CNS-108 | annunciation | Audio panel | DISPLAY BACKUP button (red) | exact |
| CNS-079 | mode | Audio panel… | Split COM operation | done |
| CNS-080 | mode | Audio panel | Audio panel power-up self-test (all lamps ~2 s) | done |
| CNS-109 | mode | Audio panel | ICS isolation ALL (PILOT off, COPLT off) | done |
| CNS-110 | mode | Audio panel | ICS isolation PILOT (PILOT on, COPLT off) | done |
| CNS-111 | mode | Audio panel | ICS isolation COPILOT (PILOT off, COPLT on) | done |
| CNS-112 | mode | Audio panel | ICS isolation CREW (both on) | done |
| CNS-085 | mode | Audio panel | Intercom squelch Automatic / Manual | done |
| CNS-086 | mode | Audio panel | Clearance recorder/player (2.5 min, memory blocks) | approx |
| CNS-087 | mode | Audio panel | Entertainment input: SiriusXM radio audio | approx |
| CNS-088 | mode | Audio panel | Mono headset in stereo jack (left channel only) | n/a |
| CNS-089 | mode | Audio panel… | Stuck microphone: transmitter stops after 35 s | done |
| CNS-092 | mode | PFD+MFD | COM tuning failure: 121.500 automatically tuned in failed radio; red X may cove… | done |
| CNS-093 | mode | Audio panel | Audio panel fail-safe: pilot headset/mic direct to COM1, no speaker audio | done |
| CNS-095 | annunciation | PFD+MFD | Amber X over NAV/COM row (radio data invalid) | done |
| FM-001 | window | PFD | Navigation Status Box | done |
| FM-002 | annunciation | PFD | Nav status symbol: Active Leg (arrow) | done |
| FM-003 | annunciation | PFD | Nav status symbol: Direct-to (D->) | done |
| FM-004 | annunciation | PFD | Nav status symbol: Left Procedure Turn | approx |
| FM-005 | annunciation | PFD | Nav status symbol: Right Procedure Turn | approx |
| FM-006 | annunciation | PFD | Nav status symbol: Left Holding Pattern | approx |
| FM-007 | annunciation | PFD | Nav status symbol: Right Holding Pattern | approx |
| FM-008 | annunciation | PFD | Nav status symbol: Vector to Final | done |
| FM-009 | annunciation | PFD | Nav status symbol: Left DME Arc/Radius to Fix Leg | approx |
| FM-010 | annunciation | PFD | Nav status symbol: Right DME Arc/Radius to Fix Leg | approx |
| FM-011 | annunciation | PFD | "Turn right to 021° in 8 seconds" | approx |
| FM-013 | annunciation | PFD | GPS navigation mode / flight phase label: DPRT, TERM, ENR, OCN, LNAV, LNAV+V, L… | done |
| FM-014 | window | PFD | Inset Map | done |
| FM-015 | window | PFD | HSI Map | done |
| FM-016 | mode | PFD | PFD lower-right window slot | done |
| FM-017 | window | MFD | Navigation Data Bar | n/a |
| FM-019 | page | MFD | MAP - NAVIGATION MAP ('Map - Navigation Map') | done |
| FM-020 | softkey-level | MFD | Navigation Map top level | done |
| FM-021 | softkey-level | MFD | Map Opt level | done |
| FM-023 | menu | MFD | Navigation Map Page Menu ('Page Menu', 'Options') | done |
| FM-024 | window | MFD | Map Settings ('Map Setting' window) | done |
| FM-025 | setting | MFD | Map group: Orientation | done |
| FM-026 | setting | MFD | Map group: North Up Above | done |
| FM-027 | setting | MFD | Map group: Terrain Display | done |
| FM-028 | setting | MFD | Map group: Topo Scale | done |
| FM-029 | setting | MFD | Map group: Obstacle Data | done |
| FM-030 | setting | MFD | Map group: Auto Zoom | done |
| FM-031 | setting | MFD | Map group: Max Look FWD | done |
| FM-032 | setting | MFD | Map group: Min Look FWD | done |
| FM-033 | setting | MFD | Map group: Time Out | done |
| FM-034 | setting | MFD | Map group: Track Vector | done |
| FM-035 | setting | MFD | Map group: Select ALT Arc | done |
| FM-036 | setting | MFD | Map group: Wind Vector | done |
| FM-037 | setting | MFD | Map group: Fuel Range (RSV) | done |
| FM-038 | setting | MFD | Map group: Field of View | done |
| FM-039 | mode | MFD+PFD | North Up orientation ("NORTH UP") | done |
| FM-040 | mode | MFD+PFD | Track Up orientation ("TRK UP") | done |
| FM-041 | mode | MFD+PFD | Heading Up orientation ("HDG UP") | done |
| FM-042 | mode | MFD+PFD | Auto North Up above range | done |
| FM-043 | annunciation | MFD+PFD | Map orientation label (upper left of map) | done |
| FM-044 | window | MFD+PFD | Map range label on range ring | done |
| FM-045 | annunciation | MFD+PFD | Magnifying glass icon left of map range | done |
| FM-046 | mode | MFD+PFD | Auto Zoom ("AUTO" tag above range) | done |
| FM-047 | mode | MFD+PFD | Automatic range change on terrain caution/warning or new traffic advisory | done |
| FM-048 | mode | MFD | Map panning (Map Pointer) | done |
| FM-049 | window | MFD | Map Pointer information box (top of map) | done |
| FM-050 | annunciation | MFD | Pointer on map object: object name highlighted + info flag | done |
| FM-051 | annunciation | MFD | Pointer on airspace boundary: boundary highlighted + airspace info | done |
| FM-052 | menu | MFD | Map pointer options menu | done |
| FM-053 | window | MFD | Airspace 'Information' window | done |
| FM-054 | mode | MFD | Measure Bearing/Distance | done |
| FM-055 | window | MFD | Measurement information box (top of map) | done |
| FM-056 | mode | MFD | Topo on / off on MFD maps | done |
| FM-057 | mode | PFD | Topo on / off on PFD Map | done |
| FM-058 | window | MFD | Topo Scale ("ELEVATION" scale, lower right) | done |
| FM-059 | setting | MFD | Land: User Waypoint | done |
| FM-060 | setting | MFD | Land: Interstate Highway (Freeway) | done |
| FM-061 | setting | MFD | Land: International Highway (Freeway) | done |
| FM-062 | setting | MFD | Land: US Highway (National Highway) | done |
| FM-063 | setting | MFD | Land: State Highway (Local Highway) | done |
| FM-064 | setting | MFD | Land: Local Road (Local Road) | done |
| FM-065 | setting | MFD | Land: Railroads (RAILROAD) | done |
| FM-066 | setting | MFD | Land: Large City (> 200,000) | done |
| FM-067 | setting | MFD | Land: Medium City (> 50,000) | done |
| FM-068 | setting | MFD | Land: Small City (> 5,000) | done |
| FM-069 | setting | MFD | Land: State/Province | done |
| FM-070 | setting | MFD | Land: River/Lake | done |
| FM-071 | setting | MFD | Land: Latitude/Longitude (LAT/LON) | done |
| FM-072 | setting | MFD | Aviation: Large Airport (Longest Runway ≥ 8100 ft) | done |
| FM-073 | setting | MFD | Aviation: Medium Airport (8100 ft > Longest Runway ≥ 5000 ft) | done |
| FM-074 | setting | MFD | Aviation: Small Airport (Longest Runway < 5000 ft) | done |
| FM-075 | setting | MFD | Aviation: Taxiways (SafeTaxi) | approx |
| FM-076 | setting | MFD | Aviation: Runway Extension | done |
| FM-077 | setting | MFD | Aviation: Missed Approach Preview (Missed APR) | done |
| FM-078 | setting | MFD | Aviation: Intersection (INT) | done |
| FM-079 | setting | MFD | Aviation: Non-directional Beacon (NDB) | done |
| FM-080 | setting | MFD | Aviation: VOR | done |
| FM-081 | setting | MFD | Aviation: VOR Compass Rose | done |
| FM-082 | setting | MFD | Aviation: Visual Reporting Point (VRP) | done |
| FM-083 | setting | MFD | Aviation: Temporary Flight Restriction (TFR) | done |
| FM-084 | setting | MFD | Aviation: VNAV Constraints | approx |
| FM-085 | setting | MFD | Aviation: (VNAV Constraints) Show All | approx |
| FM-086 | setting | MFD | Airspace: Smart Airspace | done |
| FM-087 | setting | MFD | Airspace: Airspace Altitude Labels (Airspace ALT LBL) | done |
| FM-088 | setting | MFD | Airspace: Class B Airspace/TMA (CLASS B/TMA) | done |
| FM-089 | setting | MFD | Airspace: Class C Airspace/TCA (CLASS C/TCA) | done |
| FM-090 | setting | MFD | Airspace: Class D Airspace (CLASS D) | done |
| FM-091 | setting | MFD | Airspace: Alert/Prohibited/Restricted/Warning Areas (RESTRICTED) | done |
| FM-092 | setting | MFD | Airspace: Military Operations Area [MOA(MILITARY)] | done |
| FM-093 | setting | MFD | Airspace: Other/Air Defense Interdiction Zone (OTHER/ADIZ) | done |
| FM-094 | annunciation | MFD+PFD | Airspace depictions on map: Class B, Class C, Class D, Restricted, MOA, Alert, … | done |
| FM-095 | mode | MFD | Declutter level: Detail All | done |
| FM-096 | mode | MFD | Declutter level: Detail 3 | done |
| FM-097 | mode | MFD | Declutter level: Detail 2 | done |
| FM-098 | mode | MFD | Declutter level: Detail 1 | done |
| FM-100 | mode | MFD | Airways display: AWY On / AWY LO / AWY HI / AWY Off | done |
| FM-101 | setting | MFD | Airways: Low ALT Airways | done |
| FM-102 | setting | MFD | Airways: High ALT Airways | done |
| FM-103 | annunciation | MFD+PFD | Track vector | done |
| FM-104 | window | MFD | Wind vector box (upper right of map) | done |
| FM-106 | annunciation | MFD | SVT field-of-view lines | approx |
| FM-107 | annunciation | MFD | Selected altitude intercept arc | done |
| FM-108 | page | MFD | MAP - IFR/VFR CHARTS ('Map - IFR/VFR Charts') | done |
| FM-109 | softkey-level | MFD | IFR/VFR Charts top level | exact |
| FM-110 | mode | MFD | VFR chart (Sectional / TAC auto switch) | done |
| FM-111 | mode | MFD | IFR Low chart | done |
| FM-112 | mode | MFD | IFR High chart | done |
| FM-113 | annunciation | MFD | Gray circle of uncertainty | approx |
| FM-114 | menu | MFD | IFR/VFR Charts Page Menu | done |
| FM-115 | setting | MFD | Chart Settings: Color Scheme | done |
| FM-116 | window | MFD+PFD | Waypoint Information window (waypoint entry; title 'Waypoint Information' or ho… | approx |
| FM-117 | annunciation | MFD+PFD | "Press "ENT" for dups" | done |
| FM-118 | window | MFD+PFD | Duplicate Waypoints window | approx |
| FM-119 | page | MFD | WPT - AIRPORT INFORMATION ('WPT - Airport Information'; Info 1 view) | done |
| FM-120 | softkey-level | MFD | WPT - Airport Information top level | done |
| FM-121 | page | MFD | WPT - AIRPORT DIRECTORY ('WPT - Airport Directory'; Info 2 view) | done |
| FM-122 | page | MFD | WPT - DEPARTURE INFORMATION | approx |
| FM-127 | window | MFD | Airport Frequencies box: frequency type labels | approx |
| FM-128 | window | PFD | Nearest Airports window (PFD) | exact |
| FM-129 | annunciation | PFD+MFD | "None Within 200nm" | done |
| FM-130 | menu | PFD | PFD Nearest Airports window menu: 'No Options' | approx |
| FM-131 | window | PFD | Airport Information window (PFD) | approx |
| FM-132 | page | MFD | NRST - NEAREST AIRPORTS ('NRST - Nearest Airports') | approx |
| FM-133 | softkey-level | MFD | NRST - Nearest Airports top level | approx |
| FM-134 | menu | MFD | NRST - Nearest Airports Page Menu | approx |
| FM-136 | setting | MFD | Nearest Airport: Minimum Length | done |
| FM-137 | page | MFD | WPT - INTERSECTION INFORMATION ('WPT - Intersection Information') | approx |
| FM-138 | softkey-level | MFD | WPT - Intersection/NDB/VOR/VRP Information top level | done |
| FM-139 | page | MFD | NRST - NEAREST INTERSECTIONS ('NRST - Nearest Intersections') | approx |
| FM-140 | softkey-level | MFD | NRST - Nearest Intersections / NDB / VRP / User WPTS top level | done |
| FM-141 | page | MFD | WPT - NDB INFORMATION ('WPT - NDB Information') | approx |
| FM-142 | page | MFD | NRST - NEAREST NDB ('NRST - Nearest NDB') | approx |
| FM-143 | page | MFD | WPT - VOR INFORMATION ('WPT - VOR Information') | approx |
| FM-144 | page | MFD | NRST - NEAREST VOR ('NRST - Nearest VOR') | approx |
| FM-145 | softkey-level | MFD | NRST - Nearest VOR top level | approx |
| FM-146 | menu | MFD | NRST - Nearest VOR Page Menu | approx |
| FM-147 | page | MFD | WPT - VRP INFORMATION ('WPT - VRP Information') | approx |
| FM-148 | page | MFD | NRST - NEAREST VRP ('NRST - Nearest VRP') | approx |
| FM-149 | page | MFD | WPT - USER WPT INFORMATION ('WPT - User WPT Information') | approx |
| FM-150 | softkey-level | MFD | WPT - User WPT Information top level | approx |
| FM-151 | menu | MFD | WPT - User WPT Information Page Menu | approx |
| FM-152 | window | MFD | Waypoint Setup (user waypoint default storage) | approx |
| FM-153 | dialog | MFD | "Are you sure you want to create the new User Waypoint AAAAAA?" | approx |
| FM-154 | dialog | MFD | "Do you want to rename the user waypoint AAAAAA to BBBBBB?" | approx |
| FM-155 | dialog | MFD | Delete user waypoint confirmation | approx |
| FM-156 | dialog | MFD | Delete all user waypoints confirmation | done |
| FM-157 | dialog | MFD | Use Present Position confirmation | done |
| FM-158 | page | MFD | NRST - NEAREST USER WPTS ('NRST - Nearest User WPTS') | approx |
| FM-159 | page | MFD | NRST - NEAREST FREQUENCIES ('NRST - Nearest Frequencies') | approx |
| FM-160 | menu | MFD | NRST - Nearest Frequencies Page Menu | approx |
| FM-161 | page | MFD | NRST - NEAREST AIRSPACES ('NRST - Nearest Airspaces') | done |
| FM-162 | softkey-level | MFD | NRST - Nearest Airspaces top level | done |
| FM-163 | menu | MFD | NRST - Nearest Airspaces Page Menu | done |
| FM-165 | setting | MFD | Airspace Alerts: CLASS B/TMA, CLASS C/TCA, CLASS D, RESTRICTED, MOA (MILITARY),… | done |
| FM-167 | alert | PFD | ARSPC AHEAD – Airspace ahead – less than 10 minutes. | approx |
| FM-170 | mode | MFD+PFD | Smart Airspace on (subdued airspace) | done |
| FM-171 | window | MFD | Direct To window (MFD) | done |
| FM-172 | window | PFD | Direct To window (PFD) | done |
| FM-173 | window | MFD+PFD | Waypoint submenu (Flight Plan / Nearest / Recent / User) | done |
| FM-174 | dialog | MFD+PFD | "Activate?" | done |
| FM-175 | dialog | MFD+PFD | "Hold?" | done |
| FM-176 | menu | MFD+PFD | Direct To window Page Menu | done |
| FM-177 | window | MFD+PFD | Direct-to VNV altitude field with MSL / AGL choice | approx |
| FM-178 | annunciation | MFD | "MAPWPT" temporary waypoint | done |
| FM-179 | mode | MFD+PFD | Direct-to active (great-circle course from present position, or manual Course) | done |
| FM-500 | page | MFD | FPL - Active Flight Plan | done |
| FM-501 | window | PFD | Flight Plan (Active Flight Plan Window) | done |
| FM-502 | page | MFD | FPL - Flight Plan Catalog | done |
| FM-503 | page | MFD | FPL - Stored Flight Plan | done |
| FM-504 | page | MFD | FPL - Select Airway | done |
| FM-505 | page | MFD | FPL - Preview Flight Plan | n/a |
| FM-506 | window | MFD | Pending Flight Plan pop-up alert | n/a |
| FM-507 | annunciation | MFD | Connext (pending Connext action annunciator) | n/a |
| FM-508 | softkey-level | MFD | Pending Flight Plan pop-up softkeys | n/a |
| FM-509 | softkey-level | MFD | FPL - Preview Flight Plan softkeys | n/a |
| FM-510 | window | MFD/PFD | Set Runway | done |
| FM-511 | window | MFD/PFD | Waypoint Information (FPL insertion) with waypoint selection submenu | done |
| FM-512 | annunciation | MFD/PFD | Flight plan list headers and rows | done |
| FM-513 | annunciation | MFD/PFD | Special leg identifiers in flight plan | done |
| FM-514 | annunciation | MFD/PFD maps | Flight plan leg symbology (Table 5-8) | done |
| FM-515 | softkey-level | MFD | FPL - Active Flight Plan, top level | done |
| FM-516 | softkey-level | MFD | FPL - Active Flight Plan, View level | done |
| FM-517 | softkey-level | MFD | FPL page with LD AIRWY softkey | done |
| FM-518 | softkey-level | MFD | FPL page panning, LD WPT softkey | done |
| FM-519 | menu | MFD/PFD | FPL - Active Flight Plan Page Menu | done |
| FM-520 | menu | MFD | FPL - Flight Plan Catalog Page Menu | done |
| FM-521 | softkey-level | MFD | FPL - Flight Plan Catalog | done |
| FM-522 | softkey-level | MFD | FPL - Stored Flight Plan | done |
| FM-523 | menu | MFD | FPL - Stored Flight Plan Page Menu | done |
| FM-524 | window | MFD | Catalog plan action pop-up (ACTIVATE / EDIT) | approx |
| FM-525 | window | MFD | SD card flight plan file list (Import) | done |
| FM-526 | dialog | MFD | Overwrite existing flight plan? OK or CANCEL | done |
| FM-527 | dialog | MFD | Import confirmation (second ENT) | approx |
| FM-528 | window | MFD | Export flight plan (file name + confirm) | done |
| FM-529 | alert | MFD | Flight plan successfully imported. | done |
| FM-530 | alert | MFD | File contained user waypoints only.  User waypoints imported successfully.  No … | done |
| FM-531 | alert | MFD | No flight plan files found to import. | done |
| FM-532 | alert | MFD | Flight plan import failed. | done |
| FM-533 | alert | MFD | Flight plan partially imported. | done |
| FM-534 | alert | MFD | File contained user waypoints only. | done |
| FM-535 | alert | MFD | Too many points.  Flight plan truncated. | done |
| FM-536 | alert | MFD | Some waypoints not loaded.  Waypoints locked. | done |
| FM-537 | alert | MFD | User waypoint database full.  Not all loaded. | done |
| FM-538 | alert | MFD | One or more user waypoints renamed. | done |
| FM-539 | alert | MFD | Flight plan successfully exported. | done |
| FM-540 | alert | MFD | Flight plan export failed. | done |
| FM-541 | dialog | MFD/PFD | Flight plan is full. Remove unnecessary waypoints. | done |
| FM-542 | window | MFD | Flight Plan Modified By Other User | done |
| FM-543 | dialog | MFD/PFD | Store Flight Plan confirmation (OK) | done |
| FM-544 | dialog | MFD | Activate stored flight plan? | done |
| FM-545 | dialog | MFD | Invert and activate stored flight plan? | done |
| FM-546 | dialog | MFD | Copy to flight plan XX? | done |
| FM-547 | dialog | MFD | Delete flight plan XX? | done |
| FM-548 | dialog | MFD | Delete all flight plans? | done |
| FM-549 | dialog | MFD/PFD | Delete all waypoints in flight plan? | done |
| FM-550 | dialog | MFD/PFD | Invalid flight plan modification | done |
| FM-551 | dialog | MFD/PFD | Remove XXXXX? | done |
| FM-552 | dialog | MFD/PFD | Remove <airway name> from flight plan? | done |
| FM-553 | dialog | MFD/PFD | Remove <procedure name> from flight plan? | done |
| FM-554 | dialog | MFD/PFD | Activate Leg confirmation ("Activate" / "Cancel") | done |
| FM-555 | dialog | MFD/PFD | Invert active flight plan? | done |
| FM-556 | dialog | MFD | Activate Flight Plan? | n/a |
| FM-557 | dialog | MFD | Delete all pending flight plans? | n/a |
| FM-558 | window | MFD/PFD | Along track offset entry | done |
| FM-559 | window | MFD/PFD | Parallel Track | done |
| FM-560 | dialog | MFD/PFD | Activate Parallel Track? | done |
| FM-561 | dialog | MFD/PFD | Cancel Parallel Track? | done |
| FM-562 | annunciation | MFD/PFD | Parallel Track Unavailable Approach Leg Active | done |
| FM-563 | annunciation | MFD/PFD | Parallel Track Unavailable Invalid Route Geometry | done |
| FM-564 | annunciation | MFD/PFD | Parallel Track Unavailable Not Allowed for Active Leg | done |
| FM-565 | mode | MFD/PFD | Parallel track active | done |
| FM-566 | mode | MFD | Flight plan view Narrow / Wide | done |
| FM-567 | mode | MFD | Distance Leg-Leg / CUM | done |
| FM-568 | mode | MFD/PFD | Airways collapsed / expanded | done |
| FM-569 | window | MFD/PFD | Closest Point Of FPL | done |
| FM-570 | window | MFD/PFD | Hold at (at flight plan waypoint) | done |
| FM-571 | window | MFD/PFD | Hold at (present position) | done |
| FM-572 | window | MFD/PFD | Hold at (direct-to waypoint) | done |
| FM-573 | dialog | MFD/PFD | Remove Holding Pattern? | done |
| FM-574 | mode | PFD/MFD | User-defined hold active | done |
| FM-575 | mode | MFD/PFD | Active flight plan retention at power-up | done |
| FM-580 | window | MFD | Active VNV Profile box | done |
| FM-581 | mode | MFD/PFD | VNV enabled / disabled | done |
| FM-582 | dialog | MFD | Activate vertical Direct-to to:  NNNNNFT at XXXXXX? | done |
| FM-583 | annunciation | MFD/PFD maps | Altitude constraint display states (Table 5-10) | done |
| FM-584 | window | MFD | Altitude constraint entry (ALT field edit) | done |
| FM-585 | dialog | MFD | Remove VNV altitude? | done |
| FM-586 | dialog | MFD | Remove or Revert to published VNV altitude of nnnnnFT? | done |
| FM-587 | dialog | MFD | Edit or Revert to published VNV altitude of nnnnnFT? | done |
| FM-588 | window | MFD | Vertical Situation Display (VSD) inset | approx |
| FM-589 | softkey-level | MFD | Map - Navigation Map, Map Opt > Inset level (VSD) | approx |
| FM-590 | mode | MFD | VSD mode AUTO FPL | done |
| FM-591 | mode | MFD | VSD mode AUTO TRK | done |
| FM-592 | mode | MFD | VSD mode FPL | done |
| FM-593 | mode | MFD | VSD mode TRK | done |
| FM-594 | alert | MFD | Loading... | done |
| FM-595 | alert | MFD | Flight Plan Not Available | done |
| FM-596 | alert | MFD | Flight Plan mode unavailable because aircraft off course and active leg over 20… | done |
| FM-597 | alert | MFD | Aircraft Beyond Active Leg | done |
| FM-598 | alert | MFD | Active Leg Begins Beyond Aircraft Position | done |
| FM-599 | alert | MFD | VSD Not Available | done |
| FM-600 | alert | MFD | VSD Data Old. Deselect and Reselect VSD | done |
| FM-610 | window | MFD | Procedures | done |
| FM-611 | window | PFD | Procedures (PFD window) | done |
| FM-612 | page | MFD | PROC - Departure Loading | done |
| FM-613 | page | MFD | PROC - Arrival Loading | done |
| FM-614 | page | MFD | PROC - Approach Loading | done |
| FM-615 | softkey-level | MFD | PROC loading pages (Departure / Arrival / Approach) | done |
| FM-616 | menu | MFD | PROC - Approach Loading Page Menu | done |
| FM-617 | menu | MFD | WPT - Departure / Arrival / Approach Information Page Menu | done |
| FM-618 | annunciation | MFD | "GPS" designation after approach name | done |
| FM-619 | annunciation | MFD | NOT APPROVED FOR GPS | done |
| FM-620 | dialog | MFD | Load? or Activate? | done |
| FM-621 | dialog | MFD | Load? | done |
| FM-622 | mode | MFD/PFD | Approach activated | done |
| FM-623 | mode | MFD/PFD | Vector-to-Final activated | done |
| FM-624 | mode | MFD/PFD | Missed approach activated | done |
| FM-631 | window | MFD | Temperature Compensation | done |
| FM-632 | dialog | MFD | Activate Compensation? | done |
| FM-633 | dialog | MFD | Cancel Compensation? | done |
| FM-634 | mode | MFD/PFD | Temperature-compensated approach altitudes active | done |
| FM-640 | page | MFD | Aux - Trip Planning | done |
| FM-641 | softkey-level | MFD | Aux - Trip Planning | done |
| FM-642 | menu | MFD | Aux - Trip Planning Page Menu | approx |
| FM-643 | mode | MFD | Trip Planning Auto page mode | approx |
| FM-644 | mode | MFD | Trip Planning Manual page mode | approx |
| FM-645 | mode | MFD | Trip Planning Flight Plan (FPL) mode | done |
| FM-646 | mode | MFD | Trip Planning Waypoints (WPTs) mode | approx |
| FM-650 | mode | PFD+MFD | Dead Reckoning (DR) mode | done |
| FM-651 | annunciation | PFD+MFD maps | DR (amber, over own-aircraft symbol) | done |
| FM-652 | annunciation | PFD | DR (amber, on HSI below-left of aircraft symbol) | done |
| FM-653 | annunciation | PFD+MFD | Amber GPS-derived data in DR | done |
| FM-654 | annunciation | PFD+MFD maps | NO GPS POSITION | done |
| FM-655 | mode | PFD | PFD map removed at extreme attitude | approx |
| HZ-001 | mode | MFD+PFD | Data link weather source selection (XM / FIS-B / CNXT) | done |
| HZ-002 | page | MFD | Aux - XM Information | done |
| HZ-003 | softkey-level | MFD | Aux - XM Information / XM Radio softkeys | done |
| HZ-004 | window | MFD | Aux - System Status: GSR1 serial number row and Airframe "System ID" field (ide… | done |
| HZ-005 | window | MFD | Connext® Registration | approx |
| HZ-006 | window | MFD | Weather product icon and age box (stack at top right of MFD maps) | done |
| HZ-007 | annunciation | MFD+PFD | Product age in white | done |
| HZ-008 | annunciation | MFD+PFD | Product age in amber | done |
| HZ-009 | annunciation | MFD+PFD | Expired product: white dashes in place of the age | done |
| HZ-010 | annunciation | MFD+PFD | "N/A" in place of the age | done |
| HZ-011 | window | PFD | PFD map weather legend box (provider name, product icons, ages) | done |
| HZ-012 | mode | MFD | Product expiry and broadcast timing, SiriusXM (Table 6-1) | done |
| HZ-013 | mode | MFD | Product expiry and broadcast timing, FIS-B (Table 6-2) | done |
| HZ-014 | mode | MFD | Product expiry and refresh timing, Connext (Table 6-3) | done |
| HZ-015 | page | MFD | Map - Weather Data Link (XM) | done |
| HZ-016 | page | MFD | Map - Weather Data Link (FIS-B) | n/a |
| HZ-017 | page | MFD | Map - Weather Data Link (CNXT) | done |
| HZ-018 | softkey-level | MFD | WDL (XM) top level | done |
| HZ-019 | softkey-level | MFD | WDL (XM) More WX level | done |
| HZ-020 | softkey-level | MFD | WDL (XM) SFC level (Surface Analysis/City Forecast) | done |
| HZ-021 | softkey-level | MFD | WDL (XM) Wind level, page 1 (SFC-15000) | done |
| HZ-022 | softkey-level | MFD | WDL Wind level, page 2 (18000-33000) | done |
| HZ-023 | softkey-level | MFD | WDL Wind level, page 3 (36000-42000) | done |
| HZ-024 | softkey-level | MFD | WDL (XM) ICNG level, page 1 (1000-15000) | done |
| HZ-025 | softkey-level | MFD | WDL (XM) ICNG level, page 2 (18000-30000) | done |
| HZ-026 | softkey-level | MFD | WDL (XM) TURB level, page 1 (21000-36000) | done |
| HZ-027 | softkey-level | MFD | WDL (XM) TURB level, page 2 (39000-45000) | done |
| HZ-028 | softkey-level | MFD | WDL (CNXT) top level | done |
| HZ-029 | softkey-level | MFD | WDL (CNXT) More WX level | done |
| HZ-030 | softkey-level | MFD | WDL (FIS-B) top level | n/a |
| HZ-031 | softkey-level | MFD | WDL (FIS-B) More WX level | n/a |
| HZ-032 | menu | MFD | Page Menu, Weather Data Link page (source-change figure) | done |
| HZ-033 | menu | MFD | Page Menu, Weather Data Link (CNXT) | done |
| HZ-034 | menu | MFD | Page Menu, Weather Data Link (FIS-B) | n/a |
| HZ-035 | menu | MFD | Page Menu, Weather Data Link (XM) | done |
| HZ-036 | window | MFD | WEATHER SETUP | done |
| HZ-037 | menu | MFD | Weather Setup page menu (restore defaults) | done |
| HZ-038 | setting | MFD | Weather Setup (FIS-B) NEXRAD On/Off + max range | n/a |
| HZ-039 | setting | MFD | Weather Setup (FIS-B) Regional On/Off + max range | n/a |
| HZ-040 | setting | MFD | Weather Setup SIGMET / AIRMET On/Off + max range | done |
| HZ-041 | setting | MFD | Weather Setup METAR On/Off + max range | done |
| HZ-042 | setting | MFD | Weather Setup Winds Aloft On/Off + range; sub-rows TEMP (°F) On/Off + value (25… | done |
| HZ-043 | setting | MFD | Weather Setup PIREPS On/Off + max range | done |
| HZ-044 | setting | MFD | Weather Setup TFR On/Off + max range | done |
| HZ-045 | setting | MFD | Weather Setup (XM) NEXRAD Region: US / CNDA | done |
| HZ-046 | setting | MFD | Weather Setup (XM/CNXT) per-product On/Off + max range for every other product … | done |
| HZ-047 | setting | MFD | Weather Data Link page orientation: North up / Track up / HDG up / SYNC | done |
| HZ-048 | window | MFD | Weather Legends window | done |
| HZ-049 | window | MFD | Map Pointer weather readout box (summary of the feature under the pointer) | done |
| HZ-050 | window | MFD | Information window (full product text) | done |
| HZ-051 | menu | MFD | TFR pop-up menu | done |
| HZ-052 | window | MFD | TFR Information window | done |
| HZ-053 | window | MFD | PIREP/AIREP Information window | done |
| HZ-054 | mode | MFD+PFD | Product display matrix by map (Table 6-4) | approx |
| HZ-055 | window | MFD | Navigation Map weather Legend window | done |
| HZ-056 | setting | MFD | Map Settings > Weather group: per-product max map range and On/Off for nav maps… | done |
| HZ-057 | setting | MFD | Map Settings > Weather > NEXRAD Data Region: CONUS / RGNL / Combined | n/a |
| HZ-058 | setting | MFD | Map Settings > Weather > Cell Movement: On / Off | done |
| HZ-059 | setting | MFD | Map Settings > VSD > Winds: On / Off | done |
| HZ-061 | window | MFD | VSD winds aloft: head/tailwind component arrows | done |
| HZ-062 | window | PFD+MFD | METAR raw text box next to the flag under the Map Pointer | done |
| HZ-063 | window | MFD | FPL - Active Flight Plan: METAR flags next to waypoints and the "Selected Waypo… | done |
| HZ-064 | page | MFD | WPT - Weather Information | done |
| HZ-065 | annunciation | MFD+PFD | "TFR N/A" | done |
| HZ-066 | mode | PFD | PFD map data link weather overlays (NEXRAD, METAR, data link lightning) | done |
| HZ-067 | window | MFD | Connext Data Request | done |
| HZ-068 | setting | MFD | Connext Update Rate: Off / 5 Min / 10 Min / 15 Min / 20 Min / 30 Min / 45 Min /… | done |
| HZ-069 | setting | MFD | Connext FPL look-ahead: Next nnNM / Remaining FPL | done |
| HZ-070 | annunciation | MFD | Request Status: "Contacting Connext..." | done |
| HZ-071 | annunciation | MFD | Request Status: "Receiving Wx Data...  Time Remaining:" + estimated minutes or … | done |
| HZ-072 | annunciation | MFD | Request Status: "OK" | done |
| HZ-073 | annunciation | MFD | Request Status: countdown to the next automatic request (minutes or seconds) | done |
| HZ-074 | annunciation | MFD | Request Status: "INVALID COVERAGE AREA" (pre-check) | done |
| HZ-075 | annunciation | MFD | Connext request coverage boundary (white line around the request area) | done |
| HZ-076 | mode | MFD+PFD | Overlay: NEXRAD (SiriusXM), US composite reflectivity | done |
| HZ-077 | mode | MFD | Overlay: NEXRAD (SiriusXM), Canada base reflectivity | done |
| HZ-078 | mode | MFD+PFD | Overlay: No Radar Coverage (gray shade of purple) | done |
| HZ-079 | mode | MFD+PFD | Overlay: NEXRAD (FIS-B) CONUS ("US") | n/a |
| HZ-080 | mode | MFD+PFD | Overlay: NEXRAD (FIS-B) Regional ("RGNL") with white spiked coverage boundary | n/a |
| HZ-081 | mode | MFD+PFD | Overlay: NEXRAD (FIS-B) Combined ("US/RGNL") | n/a |
| HZ-082 | mode | MFD+PFD | Overlay: Precipitation (Connext) "PRECIP" | done |
| HZ-083 | mode | MFD | Overlay: Echo Tops (SiriusXM) | done |
| HZ-084 | mode | MFD | Overlay: Cloud Tops (SiriusXM) | done |
| HZ-085 | mode | MFD+PFD | Overlay: Data Link Lightning (SiriusXM "XM LTNG", Connext "DL LTNG") | done |
| HZ-086 | mode | MFD | Overlay: Cell Movement (SiriusXM) | done |
| HZ-087 | mode | MFD | Overlay: Infrared Satellite "IR SAT" (Connext; listed for FIS-B too) | approx |
| HZ-088 | mode | MFD | Overlay: SIGMETs/AIRMETs | done |
| HZ-089 | mode | MFD+PFD | Overlay: METAR flags (graphical METARs) | done |
| HZ-090 | mode | MFD | TAF text (no overlay; text only) | done |
| HZ-091 | mode | MFD | Overlay: Surface Analysis & City Forecast (SiriusXM): Current / 12 HR / 24 HR /… | done |
| HZ-092 | mode | MFD | Overlay: Freezing Levels (SiriusXM) | done |
| HZ-093 | mode | MFD | Overlay: Winds Aloft, SFC to 42,000 ft in 3,000 ft steps | done |
| HZ-094 | mode | MFD | Overlay: County Warnings (SiriusXM) | done |
| HZ-095 | mode | MFD | Overlay: Cyclone (SiriusXM) | done |
| HZ-096 | mode | MFD | Overlay: Icing (CIP & SLD) (SiriusXM), 1,000-30,000 ft | done |
| HZ-097 | mode | MFD | Overlay: Turbulence (SiriusXM), 21,000-45,000 ft | done |
| HZ-098 | mode | MFD | Overlay: PIREPs (routine UA / urgent UUA) | done |
| HZ-099 | mode | MFD | Overlay: AIREPs | done |
| HZ-100 | mode | MFD+PFD | Overlay: TFRs | done |
| HZ-101 | window | MFD | Aux - ADS-B Status (FIS-B weather part) | done |
| HZ-102 | mode | MFD+PFD | FIS-B weather feature enabled / disabled | done |
| HZ-103 | alert | MFD | Auto requests inhibited  Send manual request to reset. | done |
| HZ-104 | alert | MFD | Auto update retry:  ## Seconds | done |
| HZ-105 | alert | MFD | Connext Comm Error [1] | approx |
| HZ-106 | alert | MFD | Connext Comm Error [2] | approx |
| HZ-107 | alert | MFD | Connext Comm Error [3] | approx |
| HZ-108 | alert | MFD | Connext Comm Error [4] | approx |
| HZ-109 | alert | MFD | Connext Comm Error [5] | done |
| HZ-110 | alert | MFD | Connext Comm Error [6] | approx |
| HZ-111 | alert | MFD | Connext Comm Error [7] | done |
| HZ-112 | alert | MFD | Connext Comm Error [8] | approx |
| HZ-113 | alert | MFD | Connext Comm Error [9] | approx |
| HZ-114 | alert | MFD | Connext Login Invalid | done |
| HZ-115 | alert | MFD | Connext Server Temp Inop | done |
| HZ-116 | alert | MFD | Connext Server Inop | done |
| HZ-117 | alert | MFD | Invalid Coverage Area | done |
| HZ-118 | alert | MFD | No Connext Subscription | done |
| HZ-119 | alert | MFD | Reduce Request Area | done |
| HZ-120 | alert | MFD | Request Canceled | done |
| HZ-121 | alert | MFD | Request Failed - Try Again | done |
| HZ-122 | mode | PFD (revers… | Data link weather in reversionary mode | approx |
| HZ-500 | page | MFD | Map - Stormscope® | n/a |
| HZ-501 | window | MFD | Stormscope mode box ("CELL" / "STRIKE") | n/a |
| HZ-502 | window | MFD | Lightning strike rate box (strikes per minute, e.g. "40") | n/a |
| HZ-503 | annunciation | PFD+MFD | Stormscope lightning age symbols | n/a |
| HZ-504 | softkey-level | MFD | Map - Stormscope top level | n/a |
| HZ-505 | softkey-level | MFD | Map - Stormscope > Mode | n/a |
| HZ-506 | menu | MFD | Stormscope Page Menu | n/a |
| HZ-507 | mode | MFD | Stormscope CELL mode | n/a |
| HZ-508 | mode | MFD | Stormscope STRIKE mode | n/a |
| HZ-509 | mode | PFD+MFD | Clear Stormscope lightning (all displays) | n/a |
| HZ-511 | window | MFD | Nav map Stormscope overlay (strikes/cells, mode, rate, overlay-enabled icon) | n/a |
| HZ-512 | window | PFD | PFD map Stormscope overlay | n/a |
| HZ-513 | setting | MFD | Map Settings > Weather: Stormscope (On/Off) | n/a |
| HZ-514 | setting | MFD | Map Settings > Weather: Stormscope maximum display range ("STRMSCP SMBL") | n/a |
| HZ-515 | setting | MFD | Map Settings > Weather: Stormscope Mode (Cell / Strike) | n/a |
| HZ-516 | mode | PFD+MFD | Terrain system configuration: Terrain Proximity vs Terrain-SVT | done |
| HZ-517 | page | MFD | Map - Terrain Proximity | n/a |
| HZ-518 | page | MFD | Map - Terrain-SVT | done |
| HZ-519 | window | MFD | GPS ALT box ("GPS ALT" / "6400FTGSL") | done |
| HZ-520 | window | MFD | Terrain page orientation label "HDG UP" (or "TRK UP") | done |
| HZ-521 | softkey-level | MFD | Map - Terrain Proximity top level | n/a |
| HZ-522 | softkey-level | MFD | Map - Terrain-SVT top level | done |
| HZ-523 | menu | MFD | Terrain Page Menu | done |
| HZ-524 | mode | MFD | Terrain page aviation data shown / hidden | done |
| HZ-525 | window | PFD+MFD | Relative terrain legend, In-Air | done |
| HZ-526 | window | PFD+MFD | Relative terrain legend, On-Ground | done |
| HZ-527 | mode | PFD+MFD | Relative terrain colouring in air (red/yellow/green/black) | done |
| HZ-528 | mode | PFD+MFD | Relative terrain on-ground colouring and transition fade | done |
| HZ-529 | annunciation | PFD+MFD | Relative obstacle symbols (unlighted/lighted, <1000 ft / >1000 ft AGL) | done |
| HZ-530 | annunciation | PFD+MFD | Wind turbine obstacle symbols (unlighted / lighted) | done |
| HZ-531 | annunciation | PFD+MFD | Terrain-SVT potential impact area (yellow caution / red warning) | done |
| HZ-532 | mode | PFD+MFD | TER softkey cycle on MFD maps: Off / Topo / REL | done |
| HZ-533 | mode | PFD | PFD inset/HSI map relative terrain | done |
| HZ-534 | window | MFD | Nav map relative terrain overlay (Terrain Display Enabled icon + legend) | done |
| HZ-535 | window | MFD | Obstacle info at map pointer (panning) | done |
| HZ-538 | annunciation | PFD | "TERRAIN" warning annunciation (white on red) | done |
| HZ-539 | annunciation | PFD | "TERRAIN" caution annunciation (black on yellow) | done |
| HZ-540 | annunciation | MFD | Terrain-SVT page alert annunciation box (bottom left) | done |
| HZ-541 | window | MFD | "TERRAIN ALERT" pop-up | done |
| HZ-542 | alert | MFD | WARNING - TERRAIN | done |
| HZ-543 | alert | MFD | WARNING - OBSTACLE | done |
| HZ-544 | alert | MFD | CAUTION - TERRAIN | done |
| HZ-545 | alert | MFD | CAUTION - OBSTACLE | done |
| HZ-546 | voice | Audio panel | "Warning; Terrain, Terrain" | done |
| HZ-547 | voice | Audio panel | "Warning; Obstacle, Obstacle" | done |
| HZ-548 | voice | Audio panel | "Caution; Terrain, Terrain" | done |
| HZ-549 | voice | Audio panel | "Caution; Obstacle, Obstacle" | done |
| HZ-550 | mode | PFD+MFD | FLTA alerting (RTC/ROC reduced clearance, ITI/IOI imminent impact) | done |
| HZ-551 | mode | PFD+MFD | FLTA automatic inhibit near runway | done |
| HZ-552 | mode | PFD+MFD | FLTA manual inhibit | done |
| HZ-553 | annunciation | PFD+MFD | TER INH | done |
| HZ-554 | annunciation | PFD+MFD | TER TEST | done |
| HZ-555 | annunciation | PFD+MFD | TER N/A | done |
| HZ-556 | annunciation | PFD+MFD | TER FAIL | done |
| HZ-557 | annunciation | MFD | TERRAIN TEST (terrain page centre banner) | done |
| HZ-558 | annunciation | MFD | NO GPS POSITION (terrain page centre banner) | done |
| HZ-559 | annunciation | MFD | TERRAIN FAIL (terrain page centre banner) | done |
| HZ-560 | annunciation | MFD | TERRAIN DATABASE FAILURE (terrain page centre banner) | done |
| HZ-561 | voice | Audio panel | "Terrain System Test OK" | done |
| HZ-562 | voice | Audio panel | "Terrain System Not Available" | done |
| HZ-563 | voice | Audio panel | "Terrain System Available" | done |
| HZ-564 | voice | Audio panel | "Terrain System Failure" | done |
| HZ-565 | mode | MFD | Terrain alert auto range (map zooms to show potential impact area) | done |
| HZ-566 | mode | PFD+MFD | Traffic system configuration: TIS (Mode S) / TAS600 / ADS-B (GTX 345R) / TAS + … | done |
| HZ-567 | annunciation | PFD+MFD | TIS traffic symbols (Non-Threat, Traffic Advisory, TA Off Scale) | done |
| HZ-568 | annunciation | PFD+MFD | Intruder relative altitude label and vertical trend arrow | done |
| HZ-569 | page | MFD | Map - Traffic Map (TIS) | done |
| HZ-570 | softkey-level | MFD | Map - Traffic Map top level (TIS) | done |
| HZ-571 | menu | MFD | Traffic Map Page Menu (TIS) | done |
| HZ-572 | window | MFD | Traffic mode annunciation (TIS): OPERATING / STANDBY / DATA FAILED / NO DATA / … | done |
| HZ-573 | window | MFD | TNA mute status box "TNA MUTE ON" | done |
| HZ-574 | window | MFD | Altitude display mode box (NORMAL / ABOVE / BELOW / UNRESTRICTED) | done |
| HZ-575 | annunciation | MFD | Non-bearing TA banner "TA X.X ± XX ↕" (e.g. "TA 4.0 +11 <DN>") | done |
| HZ-576 | annunciation | MFD | Traffic map centre banner: NO DATA | done |
| HZ-577 | annunciation | MFD | Traffic map centre banner: DATA FAILED | done |
| HZ-578 | annunciation | MFD | Traffic map centre banner: FAILED | done |
| HZ-579 | annunciation | MFD | Traffic map centre banner: UNAVAILABLE | done |
| HZ-580 | annunciation | MFD | Traffic map centre banner: STANDBY | done |
| HZ-581 | annunciation | MFD | Traffic map centre banner: TRFC FAIL | done |
| HZ-582 | annunciation | PFD+MFD | Traffic overlay status icon (nav maps; crossed out in Standby/failed/test) | done |
| HZ-583 | annunciation | PFD+MFD | Traffic status banner: TA OFF SCALE | done |
| HZ-584 | annunciation | PFD+MFD | Traffic status banner: AGE MM:SS | done |
| HZ-585 | annunciation | PFD+MFD | Traffic status banner: TRFC COAST | done |
| HZ-586 | annunciation | PFD+MFD | Traffic status banner: TRFC RMVD | done |
| HZ-587 | annunciation | PFD+MFD | Traffic status banner: TRFC FAIL | done |
| HZ-588 | annunciation | PFD+MFD | Traffic status banner: NO TRFC DATA | done |
| HZ-589 | annunciation | PFD+MFD | Traffic status banner: TRFC UNAVAIL | done |
| HZ-590 | annunciation | PFD | "TRAFFIC" annunciation (black on yellow) | done |
| HZ-591 | mode | PFD | PFD map auto-display on TA | done |
| HZ-592 | voice | Audio panel | "Traffic" | done |
| HZ-593 | voice | Audio panel | "TIS Not Available" | done |
| HZ-594 | mode | MFD | TIS Standby / Operating | done |
| HZ-595 | mode | MFD | TNA mute on / off | done |
| HZ-596 | window | MFD | Nav map traffic overlay (TIS/TAS/ADS-B) | done |
| HZ-597 | window | PFD | PFD Inset/HSI map traffic overlay | done |
| HZ-598 | setting | MFD | Map Settings > Traffic: Traffic (On/Off) | done |
| HZ-599 | setting | MFD | Map Settings > Traffic: Traffic Mode | done |
| HZ-600 | setting | MFD | Map Settings > Traffic: Traffic Symbols (max range) | done |
| HZ-601 | setting | MFD | Map Settings > Traffic: Traffic Labels (max range or Off) | done |
| HZ-602 | annunciation | PFD+MFD | TAS symbols (Non-Threat, Proximity Advisory, Traffic Advisory, TA Off Scale) | n/a |
| HZ-603 | page | MFD | Map - Traffic Map (TAS) | n/a |
| HZ-604 | softkey-level | MFD | Map - Traffic Map top level (TAS / ADS-B) | done |
| HZ-605 | softkey-level | MFD | Traffic Map > ALT Mode | done |
| HZ-606 | menu | MFD | Traffic Map Page Menu (TAS) | n/a |
| HZ-607 | window | MFD | TAS mode annunciation: "TAS: OPERATING" / "TAS: STANDBY" / "TAS: TEST" / "TAS: … | n/a |
| HZ-608 | annunciation | MFD | TEST MODE (traffic map centre) | done |
| HZ-609 | mode | MFD | Traffic system test with test pattern | done |
| HZ-610 | mode | MFD | TAS Standby / Operating | n/a |
| HZ-611 | mode | MFD | Altitude display mode: Above / Normal / Below / Unrestricted | done |
| HZ-612 | mode | MFD | Traffic Map range set | done |
| HZ-613 | window | PFD | PFD Traffic map (traffic-only inset) | done |
| HZ-614 | voice | Audio panel | "Traffic! <bearing>, <relative altitude>, <distance>" (e.g. "Traffic! 12 o'cloc… | done |
| HZ-615 | voice | Audio panel | TA bearing phrases: "One o'clock" through "Twelve o'clock", or "No Bearing" | done |
| HZ-616 | voice | Audio panel | TA relative altitude phrases: "High", "Low", "Same Altitude", "Altitude not ava… | done |
| HZ-617 | voice | Audio panel | TA distance phrases: "Less than one mile", "One Mile" through "Ten Miles", "Mor… | done |
| HZ-618 | voice | Audio panel | "Traffic, Traffic" | done |
| HZ-619 | voice | Audio panel | "Traffic Advisory System Test Passed" | n/a |
| HZ-620 | voice | Audio panel | "Traffic Advisory System Test Failed" | n/a |
| HZ-621 | annunciation | PFD+MFD | ADS-B traffic symbols (12 variants) | done |
| HZ-622 | mode | PFD+MFD | ADS-B with TAS correlation | n/a |
| HZ-623 | mode | PFD+MFD | CSA alerting sensitivity levels 4-10 | done |
| HZ-624 | mode | MFD | ADS-B AIRB application | done |
| HZ-625 | mode | MFD | ADS-B SURF application with SafeTaxi | done |
| HZ-626 | page | MFD | Map - Traffic Map (ADS-B) | done |
| HZ-627 | menu | MFD | Traffic Map Page Menu (ADS-B) | done |
| HZ-628 | mode | MFD | ADS-B traffic display on / off | done |
| HZ-629 | mode | MFD | ADS-B traffic display test | done |
| HZ-630 | voice | Audio panel | "Traffic System Test" | done |
| HZ-631 | softkey-level | MFD | Traffic Map > Motion | done |
| HZ-632 | softkey-level | MFD | Traffic Map > Motion > Duration | done |
| HZ-633 | mode | MFD | Motion vectors: Absolute / Relative / Off | done |
| HZ-634 | window | MFD | Motion box "Motion: Off" / "Motion: REL" / "Motion: ABS" | done |
| HZ-635 | window | MFD | Selected traffic information window | done |
| HZ-636 | window | MFD | ADS-B mode annunciation: "ADS-B: TEST" / "ADS-B: AIRB" / "ADS-B: SURF" / "ADS-B… | done |
| HZ-637 | annunciation | MFD | ADS-B TRFC OFF (centre banner) | done |
| HZ-638 | annunciation | MFD | ADS-B TRFC N/A (centre banner) | done |
| HZ-639 | annunciation | MFD | ADS-B TRFC FAIL (centre banner) | done |
| HZ-640 | page | MFD | Aux - ADS-B Status | done |
| HZ-641 | window | MFD | Traffic Application Status: Airborne (AIRB) / Surface (SURF) / Airborne Alerts … | done |
| HZ-642 | window | MFD | TIS-B/ADS-R Status: TIS-B/ADS-R Coverage | done |
| HZ-643 | window | MFD | GPS Status: GPS Source | done |
| HZ-644 | window | MFD | Ground Uplink Status: Last Uplink | done |
| AF-001 | window | Bezel | MFD AFCS key block: AP; FD, HDG; NAV, APR; ALT, VNV; VS, NOSE UP; FLC, NOSE DN | done |
| AF-002 | window | Stick/throt… | AP DISC (each stick), CWS (left stick top), GO AROUND (left throttle), AP TRIM … | done |
| AF-003 | mode | PFD | Manual Electric Trim (MET) | done |
| AF-004 | mode | PFD | IAU #1 failure: loss of Flight Director; any IAU failure: loss of AP and MET | done |
| AF-005 | window | PFD | AFCS Status Box (lateral armed+active / AP status / vertical active+reference+a… | exact |
| AF-006 | annunciation | PFD | Command Bars (single-cue, magenta) | done |
| AF-007 | mode | PFD | Flight Director activation (Table 7-1) | done |
| AF-008 | mode | PFD | FD off (no command bars, no mode annunciations) | done |
| AF-009 | annunciation | PFD | Automatic armed -> active transition: mode moves to active field and flashes gr… | exact |
| AF-010 | annunciation | PFD | Mode reversion flash: lost mode flashing yellow (e.g. "GPS" black on yellow) | exact |
| AF-011 | mode | PFD | FD automatically disabled (attitude invalid) | done |
| AF-012 | annunciation | PFD | "PIT" Pitch Hold (default vertical, green) | done |
| AF-013 | annunciation | PFD | "ALTS" armed (white) | done |
| AF-014 | annunciation | PFD | "ALTS" active (green, flashing up to 10 s) + Altitude Reference "nnnnnFT" + "AL… | done |
| AF-015 | annunciation | PFD | "ALT" active (green) + Altitude Reference "nnnnnFT" | done |
| AF-016 | annunciation | PFD | "ALT" armed (white) | done |
| AF-017 | annunciation | PFD | "VS" active + VS Reference "↑nnnnFPM"/"↓nnnnFPM" | done |
| AF-018 | window | PFD | Vertical Speed Reference box above VSI + VS Reference Bug on VSI (cyan) | done |
| AF-019 | annunciation | PFD | "FLC" active + Airspeed Reference "nnnKT" | approx |
| AF-020 | window | PFD | Airspeed Reference box above airspeed tape + Airspeed Reference Bug (cyan) | done |
| AF-021 | annunciation | PFD | "MAXSPD" (flashing yellow in Airspeed Reference box) | exact |
| AF-022 | annunciation | PFD | "ROL" Roll Hold (default lateral, green) | done |
| AF-023 | annunciation | PFD | "HDG" Heading Select active | done |
| AF-024 | annunciation | PFD | "GPS" Navigation mode active (green) | done |
| AF-025 | annunciation | PFD | "GPS" Navigation mode armed (white, left of active lateral) | done |
| AF-026 | annunciation | PFD | "VOR" Navigation mode active / armed | done |
| AF-027 | annunciation | PFD | "LOC" Navigation mode (no GS) active / armed | done |
| AF-028 | mode | PFD | Lateral reversion to ROL (wings level) | done |
| AF-029 | annunciation | PFD | "VPTH" armed (white) | done |
| AF-030 | annunciation | PFD | "GP/V" / "GS/V" armed (VPTH armed together with GP or GS) | done |
| AF-031 | annunciation | PFD | "VPTH" armed flashing (inverse white) = acknowledgment required | exact |
| AF-032 | annunciation | PFD | "VPTH" active (green) | done |
| AF-033 | mode | PFD | VPTH automatic reversion to PIT (VPTH + altitude capture re-armed) | done |
| AF-034 | mode | PFD | Non-path descent (PIT/VS/FLC during VNV; VPTH re-armed) | done |
| AF-035 | annunciation | PFD | "ALTV" armed (white) | done |
| AF-036 | annunciation | PFD | "ALTV" active (green flash up to 10 s) + Altitude Reference (VNV target) + "ALT… | done |
| AF-039 | voice | PFD | "Vertical Track" | done |
| AF-040 | annunciation | PFD | "GP" armed (white) | done |
| AF-041 | annunciation | PFD | "GP" active (green, flash) | done |
| AF-042 | annunciation | PFD | "GS" armed (white) with "LOC" armed | done |
| AF-043 | annunciation | PFD | "GS" active (green, flash) | done |
| AF-044 | annunciation | PFD | "GPS" approach mode active / armed (APR) | done |
| AF-045 | annunciation | PFD | "VAPP" VOR approach mode active / armed | done |
| AF-046 | annunciation | PFD | "LOC" approach mode active / armed (GS auto-armed) | done |
| AF-047 | annunciation | PFD | "BC" Backcourse active / armed | done |
| AF-048 | annunciation | PFD | "TO" / "TO" Takeoff (lateral and vertical) | done |
| AF-049 | annunciation | PFD | "GA" / "GA" Go Around (lateral and vertical) | done |
| AF-050 | annunciation | PFD | "LVL" / "LVL" Level mode (lateral and vertical) | exact |
| AF-051 | voice | PFD | "Engaging Autopilot" | done |
| AF-052 | annunciation | PFD | "AP" engaged (green, centre field) | done |
| AF-053 | annunciation | PFD | "CWS" (white, replaces AP) | done |
| AF-054 | annunciation | PFD | "AP" flashing yellow 5 s (manual disconnect) | exact |
| AF-055 | annunciation | PFD | "AP" flashing red and white (automatic disconnect) | done |
| AF-056 | voice | Audio | Autopilot disconnect aural alert (tone) | done |
| AF-057 | mode | PFD | Pitch autotrim / roll axis servo control | done |
| AF-058 | alert | PFD | AIL→ | done |
| AF-059 | alert | PFD | ←AIL | done |
| AF-060 | alert | PFD | ↓ELE | done |
| AF-061 | alert | PFD | ↑ELE | done |
| AF-062 | alert | PFD | PTRM | done |
| AF-063 | alert | PFD | ROLL | done |
| AF-064 | alert | PFD | PTCH | done |
| AF-065 | alert | PFD | AFCS | done |
| AF-066 | alert | PFD | PFT (white box) | exact |
| AF-067 | alert | PFD | PFT (red) | done |
| AF-068 | voice | Audio | Preflight test complete / failed aural (tone) | done |
| AF-069 | mode | PFD | Suspected AP malfunction: AP DISC held removes AP, trim and servo power | done |
| AF-070 | mode | PFD | Overpowering autopilot servos -> out-of-trim (trim runs to stop) | done |
| AX-001 | mode | MFD | Additional features availability set (SafeTaxi, ChartView/FliteCharts/IFR-VFR c… | done |
| AX-002 | mode | PFD+MFD | SafeTaxi airport depiction (enhanced airport layout at close range) | approx |
| AX-003 | annunciation | PFD+MFD | Airport Hot Spot outline (magenta circle/outline) | approx |
| AX-004 | mode | MFD | SafeTaxi declutter via Detail softkey (Detail All / Detail 3 / Detail 2 / Detai… | approx |
| AX-006 | window | MFD | Chart Setup window ("Chart Setup") | done |
| AX-007 | setting | MFD | Preferred Charts Source | approx |
| AX-008 | window | MFD | Chart "Source" field (shows active chart brand) | done |
| AX-010 | menu | MFD | WPT - Airport Information Page Menu (Options) | done |
| AX-011 | menu | MFD | Chart view Page Menu (Options) | done |
| AX-012 | page | MFD | WPT - Airport Information, chart view (airport diagram) | done |
| AX-013 | page | MFD | WPT - Airport Information, Info view (chart plus Airport/Info/Runways/Frequenci… | approx |
| AX-015 | page | MFD | WPT - Arrival Information (STAR chart) | done |
| AX-016 | page | MFD | WPT - Approach Information (approach chart) | done |
| AX-018 | window | MFD | Chart full-screen header bar ("Airport KPDK  Info AIRPORT, AIRPORT INFO, (50-9)… | approx |
| AX-019 | window | MFD | Chart Scale box (lower right, e.g. "0 ⊢ 4 NM", "500 FT") | done |
| AX-020 | window | MFD | Chart selection drop-down list (Approach/Departure/Arrival/Info box list) | done |
| AX-021 | softkey-level | MFD | Chart selection level (ChartView) | n/a |
| AX-022 | softkey-level | MFD | CHRT Opt level (ChartView) | n/a |
| AX-023 | softkey-level | MFD | Chart selection level (FliteCharts) | done |
| AX-024 | softkey-level | MFD | CHRT Opt level (FliteCharts) | approx |
| AX-025 | softkey-level | MFD | Blank softkeys while a chart selection box, Info box or Chart Setup is active | done |
| AX-026 | mode | MFD | Chart view: All | done |
| AX-027 | mode | MFD | Chart view: Header (briefing strip) | n/a |
| AX-028 | mode | MFD | Chart view: Plan (plan view) | n/a |
| AX-029 | mode | MFD | Chart view: Profile (descent profile strip) | n/a |
| AX-030 | mode | MFD | Chart view: Minimums (minimums strip) | n/a |
| AX-031 | mode | MFD | Chart view: Fit Width | done |
| AX-032 | mode | MFD | Chart Full Screen on/off (data window to the right removed/restored) | done |
| AX-033 | mode | MFD | Chart Day view (white background) | done |
| AX-034 | mode | MFD | Chart Night view (black background) | done |
| AX-035 | mode | MFD | Chart Auto day/night (crossover at backlight %) | done |
| AX-036 | mode | MFD | Chart Mode Off (return to map in WPT page) | done |
| AX-037 | annunciation | MFD | "NO AVAILABLE CHARTS" banner | done |
| AX-038 | annunciation | MFD | "UNABLE TO DISPLAY CHART" banner | done |
| AX-039 | annunciation | MFD | "NOT TO SCALE" (chart scale box banner) | done |
| AX-040 | annunciation | MFD | Aircraft Not Shown icon (magenta aircraft with white X, lower right) | done |
| AX-041 | annunciation | MFD | Geo-referenced own-ship symbol on chart (magenta aircraft) | done |
| AX-042 | window | MFD | NOTAM information display (ChartView NOTAMs) | n/a |
| AX-049 | annunciation | MFD | "FliteCharts Data: N/A" | done |
| AX-050 | annunciation | MFD | "FliteCharts Data: Expires DD-MMM-YYYY" | done |
| AX-051 | annunciation | MFD | "FliteCharts Data: Disables DD-MMM-YYYY" | done |
| AX-052 | annunciation | MFD | "FliteCharts Data: Disabled" (yellow) | done |
| AX-053 | annunciation | MFD | "Chart data is out of date!" (yellow) | done |
| AX-055 | annunciation | MFD | Database cycle formats (YYII, YYMI, YYTI, YYBI, YYSI, YYDI) | done |
| AX-058 | page | MFD | Aux - XM Radio | done |
| AX-059 | softkey-level | MFD | Aux - XM Radio top level | done |
| AX-060 | softkey-level | MFD | XM Radio Channel level | done |
| AX-061 | softkey-level | MFD | XM Radio Direct CH (numeric) level | done |
| AX-062 | softkey-level | MFD | XM Radio Category level | done |
| AX-063 | window | MFD | XM Categories list (drop-down) | done |
| AX-064 | softkey-level | MFD | XM Radio Presets level | done |
| AX-065 | softkey-level | MFD | XM Radio Volume level | done |
| AX-066 | annunciation | MFD | XM Radio volume "%" readout and Mute state | done |
| AX-067 | annunciation | MFD | "Activation Required" (yellow, centre of Map - Weather Data Link page) | approx |
| AX-068 | annunciation | MFD | Aux - Utility, Flight Data Logging status "NO CARD" | done |
| AX-069 | annunciation | MFD | Aux - Utility, Flight Data Logging status "LOGGING DATA" | done |
| AX-070 | page | MFD | Aux - Telephone | done |
| AX-071 | softkey-level | MFD | Aux - Telephone top level | done |
| AX-072 | softkey-level | MFD | Aux - Telephone with a contact highlighted | done |
| AX-073 | softkey-level | MFD | Telephone keypad (number entry) level | done |
| AX-074 | menu | MFD | Aux - Telephone Page Menu | done |
| AX-075 | window | MFD | Phone Call window ("Phone Call": Phone To Call ◂Iridium▸, Enter Phone Number, O… | done |
| AX-076 | window | MFD | Contact Details editing (Name, Phone Number, Email; Save / Cancel) | done |
| AX-077 | dialog | MFD | Delete contact confirmation (OK / Cancel) | done |
| AX-078 | window | MFD | Incoming call pop-up (shows "Iridium" for network calls) | done |
| AX-079 | voice | Audio | "Incoming Call" | done |
| AX-080 | annunciation | MFD | Ringing phone symbol to the right of the MFD page title | done |
| AX-081 | annunciation | MFD | Phone status icons, internal (Cockpit) and external (Iridium) phones | done |
| AX-082 | annunciation | MFD | Phone connection lines (blue dashed = calling/incoming; green dashed = other ph… | approx |
| AX-083 | mode | MFD | Cockpit phone on hold | done |
| AX-084 | mode | MFD | Iridium transceiver disabled | done |
| AX-085 | page | MFD | Aux - Text Messaging | done |
| AX-086 | softkey-level | MFD | Aux - Text Messaging top level | done |
| AX-087 | softkey-level | MFD | Text Messaging Arrange level | done |
| AX-088 | softkey-level | MFD | Viewing message level | done |
| AX-089 | softkey-level | MFD | Message drafting level (SMS Text Message Draft open) | done |
| AX-090 | softkey-level | MFD | Numbers entry level / Symbols entry level (SMS) | done |
| AX-091 | menu | MFD | Aux - Text Messaging Page Menu | done |
| AX-092 | window | MFD | "SMS Text Message Draft" window (To, Message, "Used 0 / 160") | done |
| AX-093 | window | MFD | "New SMS Text Message" view window (From, Message, "Sent 04:37PM 01-APR-17") | done |
| AX-094 | window | MFD | "Predefined SMS Text Message" window (Title, Message, Used N / 160) | done |
| AX-095 | window | MFD | Predefined Messages view (list, "Viewing Predefined Messages") | done |
| AX-096 | window | MFD | Predefined Message Menu window (choose a predefined text) | done |
| AX-097 | window | MFD | "1 New Text Message" pop-up | done |
| AX-098 | annunciation | MFD | New text message envelope symbol at the right of the MFD page title (e.g. "Map … | done |
| AX-099 | annunciation | MFD | Text message type symbols | done |
| AX-100 | dialog | MFD | Mark All New Messages As Read confirmation (YES / NO) | done |
| AX-101 | mode | MFD | SMS message box views: Inbox / Outbox / Drafts / All Messages (any combination) | done |
| AX-102 | mode | MFD | SMS sort: Date / Time, Type, Address | done |
| AX-103 | setting | MFD | New Message Popups enable/disable | done |
| AX-104 | setting | MFD | Incoming Call Alerts enable/disable | done |
| AX-106 | annunciation | PFD | ESP Roll Limit Indicators (double ticks on the roll scale at ±45°) | approx |
| AX-107 | mode | PFD | ESP roll engagement (force from 30° to 75°, engages above 45°, disengages below… | done |
| AX-108 | mode | PFD | ESP pitch engagement (17° nose-up / 15° nose-down; maximum force from 20/18° to… | done |
| AX-109 | annunciation | PFD | ESP Pitch Limit Indicator (AOA protection; shown 4° below the computed stall pi… | n/a |
| AX-110 | mode | PFD | ESP high airspeed protection (nose-up force above Vmo/Mmo; no maximum limit) | done |
| AX-111 | annunciation | PFD | ESP-initiated autopilot engagement in Level mode: "LVL" lateral and vertical, A… | done |
| AX-113 | mode | PFD | ESP interrupted (hold AP DISC or CWS) | done |
| AX-114 | page | MFD | Checklist page (CHKLIST group) | approx |
| AX-115 | softkey-level | MFD | Checklist page softkeys | approx |
| AX-116 | window | MFD | Checklist Group drop-down list | approx |
| AX-117 | window | MFD | Checklist selection drop-down list | approx |
| AX-118 | mode | MFD | Emergency checklists group | approx |
| AX-119 | annunciation | MFD | "*Checklist Finished*" (green, bottom left of the checklist window) | done |
| AX-120 | annunciation | MFD | "*Checklist Not Finished*" (yellow, bottom left) | done |
| AX-121 | dialog | MFD | "Go To Next Checklist?" (highlighted by cursor; ENT advances) | done |
| AX-122 | annunciation | MFD | Power-up page "Checklist File: Invalid" | done |
| AX-123 | annunciation | MFD | Power-up page "Checklist File: N/A" | done |
| AX-124 | annunciation | MFD | Aux - System Status LRU Info: GDL 69A SXM status red X | done |
| AX-125 | annunciation | MFD | "CHECK ANTENNA" | done |
| AX-126 | annunciation | MFD | "UPDATING" | done |
| AX-127 | annunciation | MFD | "NO SIGNAL" | done |
| AX-128 | annunciation | MFD | "LOADING" | done |
| AX-129 | annunciation | MFD | "OFF AIR" | done |
| AX-130 | annunciation | MFD | "--------" | done |
| AX-131 | annunciation | MFD | "WEATHER DATA LINK FAILED" | approx |
| AX-132 | annunciation | MFD | "ACTIVATION REQUIRED" | done |
| AX-133 | annunciation | MFD | "DETECTING ACTIVATION" | approx |
| AX-134 | annunciation | MFD | "WAITING FOR DATA..." | approx |
| AP-001 | window | PFD | Annunciation Window | exact |
| AP-003 | annunciation | PFD | Alerts softkey, normal label "Alerts" | done |
| AP-004 | annunciation | PFD | Warning softkey annunciation "Warning" | done |
| AP-005 | annunciation | PFD | Caution softkey annunciation "Caution" | done |
| AP-006 | annunciation | PFD | Advisory softkey annunciation "Advisory" | done |
| AP-007 | annunciation | PFD | Message softkey annunciation "Message" | done |
| AP-008 | mode | PFD | Alert level: Warning | done |
| AP-009 | mode | PFD | Alert level: Caution | done |
| AP-010 | mode | PFD | Alert level: Advisory | done |
| AP-011 | mode | PFD | Alert level: Message advisory (system message) | exact |
| AP-012 | mode | MFD | Annunciator test mode (ANN Test) | approx |
| AP-014 | alert | PFD | ALTN AMPS | done |
| AP-015 | alert | PFD | ALTN FAIL | done |
| AP-016 | alert | PFD | DOOR OPEN | done |
| AP-017 | alert | PFD | ENG TEMP | done |
| AP-018 | alert | PFD | FUEL PRES | done |
| AP-019 | alert | PFD | GBOX TEMP | done |
| AP-020 | alert | PFD | L FUEL TEMP | done |
| AP-021 | alert | PFD | OIL PRES | done |
| AP-022 | alert | PFD | OIL TEMP | done |
| AP-023 | alert | PFD | R FUEL TEMP | done |
| AP-024 | alert | PFD | STARTER | done |
| AP-025 | alert | PFD | COOL LVL | done |
| AP-026 | alert | PFD | ECU A FAIL | done |
| AP-027 | alert | PFD | ECU B FAIL | done |
| AP-028 | alert | PFD | FUEL LOW | done |
| AP-029 | alert | PFD | VOLTS LOW | done |
| AP-030 | alert | PFD | PITOT FAIL | done |
| AP-031 | alert | PFD | PITOT HT OFF | done |
| AP-032 | alert | PFD | GLOW ON | done |
| AP-033 | alert | PFD | FUEL XFER | done |
| AP-053 | voice | Audio | Warning tone (continuous) | approx |
| AP-054 | voice | Audio | Caution tone (single) | approx |
| AP-057 | alert | PFD | ABORT APR – Loss of GPS navigation. Abort approach. | done |
| AP-058 | alert | PFD | APR DWNGRADE – Approach downgraded. | done |
| AP-059 | alert | PFD | APR INACTV – Approach is not active. | done |
| AP-060 | alert | PFD | CHECK CRS – Database course for LOC2 / [LOC ID] is [CRS]°. | done |
| AP-061 | alert | PFD | GPS NAV LOST – Loss of GPS navigation. Insufficient satellites. | done |
| AP-062 | alert | PFD | GPS NAV LOST – Loss of GPS navigation. Position error. | done |
| AP-063 | alert | PFD | GPS NAV LOST – Loss of GPS navigation. GPS fail. | done |
| AP-064 | alert | PFD | LOI – GPS integrity lost. Crosscheck with other NAVS. | done |
| AP-065 | alert | PFD | LRG MAG VAR – Verify all course angles. | n/a |
| AP-066 | alert | PFD | NON WGS84 WPT – Do not use GPS for navigation to [xxxx] | n/a |
| AP-067 | alert | PFD | SLCT FREQ – Select appropriate frequency for approach. | done |
| AP-068 | alert | PFD | SLCT MAG – Select MAGNETIC NAV ANGLE display units. | done |
| AP-069 | alert | PFD | SLCT NAV – Select NAV on CDI for approach. | done |
| AP-070 | alert | PFD | SLCT NON-MAG – Select alternate NAV ANGLE display units. | n/a |
| AP-071 | alert | PFD | STEEP TURN – Steep turn ahead. | done |
| AP-072 | alert | PFD | WPT ARRIVAL – Arriving at waypoint -[xxxx] | done |
| AP-073 | alert | PFD | FPL TRUNC – Flight plan has been truncated. | done |
| AP-074 | alert | PFD | FPL WPT LOCK – Flight plan waypoint is locked. | done |
| AP-075 | alert | PFD | LOCKED FPL – Cannot navigate locked flight plan. | done |
| AP-076 | alert | PFD | PTK FAIL – Parallel track unavailable: invalid leg type. | done |
| AP-077 | alert | PFD | PTK FAIL – Parallel track unavailable: past IAF. | done |
| AP-078 | alert | PFD | PTK FAIL – Parallel track unavailable: bad geometry. | done |
| AP-079 | alert | PFD | UNABLE V WPT – Can’t reach current vertical waypoint. | done |
| AP-080 | alert | PFD | VNV UNAVAILABLE. – Excessive crosstrack error. | done |
| AP-081 | alert | PFD | VNV UNAVAILABLE. – Excessive track angle error. | done |
| AP-082 | alert | PFD | VNV UNAVAILABLE. – Parallel course selected. | done |
| AP-083 | alert | PFD | VNV UNAVAILABLE. – Unsupported leg type in flight plan. | done |
| AP-084 | alert | PFD | ARSPC AHEAD – Airspace ahead less than 10 minutes. | done |
| AP-085 | alert | PFD | ARSPC NEAR – Airspace near – less than 2 nm. | done |
| AP-086 | alert | PFD | ARSPC NEAR – Airspace near and ahead. | done |
| AP-087 | alert | PFD | INSIDE ARSPC – Inside airspace. | done |
| AP-088 | alert | PFD | DATA LOST – Pilot stored data was lost.  Recheck settings. | done |
| AP-089 | alert | PFD | DB CHANGE – Database changed.  Verify user modified procedures. | done |
| AP-090 | alert | PFD | DB CHANGE – Database changed.  Verify stored airways. | done |
| AP-091 | alert | PFD | DB MISMATCH – Navigation database mismatch.  Xtalk is off. | done |
| AP-092 | alert | PFD | DB MISMATCH – Obstacle database mismatch. | done |
| AP-093 | alert | PFD | DB MISMATCH – Standby Navigation database mismatch. | done |
| AP-094 | alert | PFD | DB MISMATCH – Terrain database mismatch. | done |
| AP-095 | alert | PFD | MFD1 CARD 1 ERR – Card 1 is invalid. | done |
| AP-096 | alert | PFD | MFD1 CARD 1 REM – Card 1 was removed.  Reinsert card. | done |
| AP-097 | alert | PFD | MFD1 CARD 2 ERR – Card 2 is invalid. | done |
| AP-098 | alert | PFD | MFD1 CARD 2 REM – Card 2 was removed.  Reinsert card. | done |
| AP-099 | alert | PFD | MFD1 DB ERR – MFD1 Airport Directory database error exists. | done |
| AP-100 | alert | PFD | MFD1 DB ERR – MFD1 basemap database error exists. | done |
| AP-101 | alert | PFD | MFD1 DB ERR – MFD1 Chartview database error exists. | n/a |
| AP-102 | alert | PFD | MFD1 DB ERR – MFD1 FliteCharts database error exists. | done |
| AP-103 | alert | PFD | MFD1 DB ERR – MFD1 multiple database errors exists. | done |
| AP-104 | alert | PFD | MFD1 DB ERR – MFD1 navigation database error exists. | done |
| AP-105 | alert | PFD | MFD1 DB ERR – MFD1 obstacle database error exists. | done |
| AP-106 | alert | PFD | MFD1 DB ERR – MFD1 obstacle database missing. | done |
| AP-107 | alert | PFD | MFD1 DB ERR – MFD1 Safe Taxi database error exists. | done |
| AP-108 | alert | PFD | MFD1 DB ERR – MFD1 terrain database error exists. | done |
| AP-109 | alert | PFD | MFD1 DB ERR – MFD1 terrain database missing. | done |
| AP-110 | alert | PFD | PFD1 CARD 1 ERR – Card 1 is invalid. | done |
| AP-111 | alert | PFD | PFD1 CARD 1 REM – Card 1 was removed.  Reinsert card. | done |
| AP-112 | alert | PFD | PFD1 CARD 2 ERR – Card 2 is invalid. | done |
| AP-113 | alert | PFD | PFD1 CARD 2 REM – Card 2 was removed.  Reinsert card. | done |
| AP-114 | alert | PFD | PFD1 DB ERR – PFD1 basemap database error exists. | done |
| AP-115 | alert | PFD | PFD1 DB ERR – PFD1 multiple database errors exists. | done |
| AP-116 | alert | PFD | PFD1 DB ERR – PFD1 navigation database error exists. | done |
| AP-117 | alert | PFD | PFD1 DB ERR – PFD1 obstacle database missing. | done |
| AP-118 | alert | PFD | PFD1 DB ERR – PFD1 Safe Taxi database error exists. | done |
| AP-119 | alert | PFD | PFD1 DB ERR – PFD1 terrain database error exists. | done |
| AP-120 | alert | PFD | PFD1 DB ERR – PFD1 terrain database missing. | done |
| AP-121 | alert | PFD | CNFG MODULE – PFD1 configuration module is inoperative. | done |
| AP-122 | alert | PFD | FAILED PATH – A data path has failed. | done |
| AP-123 | alert | PFD | MANIFEST – MFD1 software mismatch, communication halted. | done |
| AP-124 | alert | PFD | MANIFEST – PFD1 software mismatch, communication halted. | done |
| AP-125 | alert | PFD | MFD FAN FAIL – The cooling fan for the MFD is inoperative.. | done |
| AP-126 | alert | PFD | MFD1 CONFIG – MFD1 config error.  Config service req’d. | done |
| AP-127 | alert | PFD | MFD1 COOLING – MFD1 has poor cooling.  Reducing power usage. | done |
| AP-128 | alert | PFD | MFD1 SERVICE – MFD1 needs service.  Return unit for repair. | done |
| AP-129 | alert | PFD | MFD1 KEYSTK – MFD1 [key name] is stuck. | approx |
| AP-130 | alert | PFD | MFD1 VOLTAGE – MFD1 has low voltage.  Reducing power usage | done |
| AP-131 | alert | PFD | PFD1 CONFIG – PFD1 config error.  Config service req’d. | done |
| AP-132 | alert | PFD | PFD1 COOLING – PFD1 has poor cooling.  Reducing power usage. | done |
| AP-133 | alert | PFD | PFD FAN FAIL – The cooling fan for the PFD is inoperative. | done |
| AP-134 | alert | PFD | PFD1 KEYSTK – PFD1 [key name] is stuck. | approx |
| AP-135 | alert | PFD | PFD1 SERVICE – PFD1 needs service.  Return unit for repair. | done |
| AP-136 | alert | PFD | PFD1 VOLTAGE – PFD1 has low voltage.  Reducing power usage | done |
| AP-137 | alert | PFD | SW MISMATCH – GDU software version mismatch.  Xtalk is off. | done |
| AP-138 | alert | PFD | XTALK ERROR – A flight display crosstalk error has occurred. | done |
| AP-139 | alert | PFD | AUDIO MANIFEST - Audio software mismatch, communication halted. | done |
| AP-140 | alert | PFD | COM1 CONFIG – COM1 config error.  Config service req’d. | done |
| AP-141 | alert | PFD | COM1 PTT – COM1 push-to-talk key is stuck. | done |
| AP-142 | alert | PFD | COM1 RMT XFR – COM1 remote transfer key is stuck. | done |
| AP-143 | alert | PFD | COM1 SERVICE – COM1 needs service.  Return unit for repair. | done |
| AP-144 | alert | PFD | COM1 TEMP – COM1 over temp.  Reducing transmitter power. | done |
| AP-145 | alert | PFD | COM2 CONFIG – COM2 config error.  Config service req’d. | done |
| AP-146 | alert | PFD | COM2 PTT – COM2 push-to-talk key is stuck. | done |
| AP-147 | alert | PFD | COM2 RMT XFR – COM2 remote transfer key is stuck. | done |
| AP-148 | alert | PFD | COM2 SERVICE – COM2 needs service.  Return unit for repair. | done |
| AP-149 | alert | PFD | COM2 TEMP – COM2 over temp.  Reducing transmitter power. | done |
| AP-150 | alert | PFD | G/S1 FAIL – G/S1 is inoperative. | done |
| AP-151 | alert | PFD | G/S1 SERVICE – G/S1 needs service.  Return unit for repair. | done |
| AP-152 | alert | PFD | G/S2 FAIL – G/S2 is inoperative. | done |
| AP-153 | alert | PFD | G/S2 SERVICE – G/S2 needs service.  Return unit for repair. | done |
| AP-154 | alert | PFD | GIA FAN FAIL – The cooling fan for the GIAs is inoperative. | done |
| AP-155 | alert | PFD | GIA1 CONFIG – GIA1 audio config error.  Config service req’d. | done |
| AP-156 | alert | PFD | GIA1 CONFIG – GIA1 config error.  Config service req’d. | done |
| AP-157 | alert | PFD | GIA1 COOLING – GIA1 temperature too low. | done |
| AP-158 | alert | PFD | GIA1 COOLING – GIA1 over temperature. | done |
| AP-159 | alert | PFD | GIA1 MANIFEST – GIA1 software mismatch, communication halted. | done |
| AP-160 | alert | PFD | GIA1 SERVICE – GIA1 needs service.  Return the unit for repair. | done |
| AP-161 | alert | PFD | GIA2 CONFIG – GIA2 audio config error.  Config service req’d. | done |
| AP-162 | alert | PFD | GIA2 CONFIG – GIA2 config error.  Config service req’d. | done |
| AP-163 | alert | PFD | GIA2 COOLING – GIA2 over temperature. | done |
| AP-164 | alert | PFD | GIA2 COOLING – GIA2 temperature too low. | done |
| AP-165 | alert | PFD | GIA2 MANIFEST – GIA2 software mismatch, communication halted. | done |
| AP-166 | alert | PFD | GIA2 SERVICE – GIA2 needs service.  Return the unit for repair. | done |
| AP-167 | alert | PFD | GPS1 SERVICE – GPS1 needs service.  Return unit for repair. | done |
| AP-168 | alert | PFD | GPS2 SERVICE – GPS2 needs service.  Return unit for repair. | done |
| AP-169 | alert | PFD | HW MISMATCH – GIA hardware mismatch.  GIA1 communication halted. | done |
| AP-170 | alert | PFD | HW MISMATCH – GIA hardware mismatch.  GIA2 communication halted. | done |
| AP-171 | alert | PFD | NAV1 RMT XFR – NAV1 remote transfer key is stuck. | done |
| AP-172 | alert | PFD | NAV1 SERVICE – NAV1 needs service.  Return unit for repair. | done |
| AP-173 | alert | PFD | NAV2 RMT XFR – NAV2 remote transfer key is stuck. | done |
| AP-174 | alert | PFD | NAV2 SERVICE – NAV2 needs service.  Return unit for repair. | done |
| AP-175 | alert | PFD | INVALID ADM – Invalid ADM: ATN communication halted. | done |
| AP-176 | alert | PFD | ADC1 SERVICE – ADC1 needs service.  Return unit for repair. | done |
| AP-177 | alert | PFD | ADC2 SERVICE – ADC1 needs service.  Return unit for repair. | done |
| AP-178 | alert | PFD | AHRS1 CAL – AHRS1 calibration version error. Srvc req’d. | done |
| AP-179 | alert | PFD | AHRS1 GPS – AHRS1 using backup GPS source. | done |
| AP-180 | alert | PFD | AHRS1 GPS – AHRS1 not receiving any GPS information. | done |
| AP-181 | alert | PFD | AHRS1 GPS – AHRS1 not receiving backup GPS information. | done |
| AP-182 | alert | PFD | AHRS1 GPS – AHRS1 operating exclusively in no-GPS mode. | done |
| AP-183 | alert | PFD | AHRS1 SRVC – AHRS1 Magnetic-field model needs update. | done |
| AP-184 | alert | PFD | AHRS1 TAS – AHRS1 not receiving airspeed. | done |
| AP-185 | alert | PFD | GDC1 MANIFEST – GDC1 software mismatch, communication halted. | done |
| AP-186 | alert | PFD | GEO LIMITS – AHRS1 too far North/South, no magnetic compass. | done |
| AP-187 | alert | PFD | GMU1 MANIFEST – GMU1 software mismatch, communication halted. | done |
| AP-188 | alert | PFD | GRS1 MANIFEST – GRS1 software mismatch, communication halted. | done |
| AP-189 | alert | PFD | HDG FAULT – AHRS1 magnetometer fault has occurred. | done |
| AP-190 | alert | PFD | GEA1 CONFIG – GEA1 config error.  Config service req’d. | done |
| AP-191 | alert | PFD | GEA1 MANIFEST – GEA1 software mismatch, communication halted. | done |
| AP-192 | alert | PFD | GMA1 CONFIG – GMA1 config error.  Config service req’d. | done |
| AP-193 | alert | PFD | GMA1 FAIL – GMA1 is inoperative. | done |
| AP-194 | alert | PFD | GMA1 MANIFEST – GMA1 software mismatch, communication halted. | done |
| AP-195 | alert | PFD | GMA1 SERVICE – GMA1 needs service.  Return unit for repair. | done |
| AP-196 | alert | PFD | GTX MANIFEST – GTX software mismatch, communication halted. | done |
| AP-197 | alert | PFD | XPDR1 ADS-B 1090 – Datalink: ADS-B 1090 receiver has failed. | done |
| AP-198 | alert | PFD | XPDR1 ADS-B FAIL – Transponder: XPDR1 is unable to transmit ADS-B messages. | done |
| AP-199 | alert | PFD | XPDR1 ADS-B NO POS – Transponder: ADS-B is not transmitting position. | done |
| AP-200 | alert | PFD | XPDR1 ADS-B TRFC – Transponder: ADS-B traffic has failed | done |
| AP-201 | alert | PFD | XPDR1 ADS-B UAT – Datalink: ADS-B in UAT receiver has failed. | done |
| AP-202 | alert | PFD | XPDR1 CONFIG – XPDR1 config error. Config service req’d. | done |
| AP-203 | alert | PFD | XPDR1 CSA FAIL - Traffic: ADS-B In traffic alerting has failed. | done |
| AP-204 | alert | PFD | XPDR1 FAIL – XPDR1 is inoperative. | done |
| AP-205 | alert | PFD | XPDR1 FAULT – Datalink: ADSB-B in has failed. | done |
| AP-206 | alert | PFD | XPDR1 FIS-B WX – Datalink: FIS-B Weather has failed. | n/a |
| AP-207 | alert | PFD | XPDR1 OVER TEMP - Transponder: Transponder over temp. | done |
| AP-208 | alert | PFD | XPDR1 PRES ALT –Transponder: ADS-B no pressure altitude. | done |
| AP-209 | alert | PFD | XPDR1 SRVC – XPDR1 needs service. Return unit for repair. | done |
| AP-210 | alert | PFD | XPDR1 UNDER TEMP - Transponder: Transponder under temp. | done |
| AP-211 | alert | PFD | GDL69 CONFIG – GDL 69 config error.  Config service req’d. | done |
| AP-212 | alert | PFD | GDL69 FAIL – GDL 69 has failed. | done |
| AP-213 | alert | PFD | GDL69 MANIFEST – GDL software mismatch, communication halted. | done |
| AP-214 | alert | PFD | GSR1 FAIL – GSR1 has failed. | done |
| AP-215 | alert | PFD | GFC MANIFEST – GFC software mismatch, communication halted. | done |
| AP-216 | alert | PFD | ESP CONFIG – ESP config error. Config service req’d. | done |
| AP-217 | alert | PFD | ESP DEGRADE – ESP IAS mode is inoperative. | done |
| AP-218 | alert | PFD | ESP FAIL – ESP is inoperative. | done |
| AP-219 | alert | PFD | ESP OFF – ESP selected off. | done |
| AP-220 | alert | PFD | STRMSCP FAIL – Stormscope has failed. | done |
| AP-221 | alert | PFD | SVT DISABLED – Out of available terrain region. | done |
| AP-222 | alert | PFD | SVT DISABLED – Terrain DB resolution too low. | done |
| AP-223 | alert | PFD | TRAFFIC FAIL – Traffic device has failed. | done |
| AP-224 | alert | PFD | SCHEDULER [#] – <message>. | done |
| AP-225 | alert | PFD | TIMER EXPIRD – Timer has expired. | done |
| AP-335 | annunciation | MFD | Hazard display loss with GPS loss (crossed hazard icons) | done |
| AP-341 | alert | PFD | AHRS1 CONFIG – AHRS1 config error. Config service req’d. | n/a |
| AP-342 | alert | PFD | AHRS1 SERVICE – AHRS1 Magnetic-field model needs update. | n/a |
| AP-343 | alert | PFD | CHECK ARRIVAL SPEED – [Arrival Speed] KT AT [LOC ID] exceeds MMO. | n/a |
| AP-344 | alert | PFD | CHECK ARRIVAL SPEED – [Arrival Speed] KT AT [LOC ID] exceeds VMO | n/a |
| AP-345 | alert | PFD | CHECK DEPARTURE SPEED – [Departure Speed] KT AT [LOC ID] exceeds VMO | n/a |
| AP-346 | alert | PFD | CO DET FAIL – The carbon monoxide detector is inoperative. | n/a |
| AP-347 | alert | PFD | CO DET SRVC – The carbon monoxide detector needs service. | n/a |
| AP-348 | alert | PFD | COM #[1, 2] INOP – CAL – Check COM calibration. | n/a |
| AP-349 | alert | PFD | COM #[1, 2] INOP – CRNT – Check COM current. | n/a |
| AP-350 | alert | PFD | COM #[1, 2] INOP – INTRL – Com internal fault. | n/a |
| AP-351 | alert | PFD | COM #[1, 2] INOP – SYNTH – COM synthesizer lock fault. | n/a |
| AP-352 | alert | PFD | COM1 MANIFEST – COM1 software mismatch, communication halted. | n/a |
| AP-353 | alert | PFD | COM2 MANIFEST – COM2 software mismatch, communication halted. | n/a |
| AP-354 | alert | PFD | COPILOT RADIOS MUTED – Copilot radios are muted. | n/a |
| AP-355 | alert | PFD | PILOT RADIOS MUTED – Pilot radios are muted. | n/a |
| AP-356 | alert | PFD | DIG GMA1 MANIFEST – DIG GMA 1 software mismatch, communication halted. | n/a |
| AP-357 | alert | PFD | GDL59 CONFIG – GDL 59 config error. Config service req’d. | n/a |
| AP-358 | alert | PFD | GDL59 FAIL – GDL 59 has failed. | n/a |
| AP-359 | alert | PFD | GDL59 RTR FAIL – The GDL 59 router has failed. | n/a |
| AP-360 | alert | PFD | GDL59 SERVICE – GDL 59 needs service. Return unit for repair. | n/a |
| AP-361 | alert | PFD | GEA #1 CM INOP – COMM – Check GEA config module connection. | n/a |
| AP-362 | alert | PFD | GEA #1 CM INOP – TEMP – Check GEA config module cooling. | n/a |
| AP-363 | alert | PFD | GEA #1 INOP – CAL – Check GEA rigging. | n/a |
| AP-364 | alert | PFD | GEA #1 INOP – CNFG – Check GEA software and configuration. | n/a |
| AP-365 | alert | PFD | GEA #1 INOP – INTRL – GEA internal fault. | n/a |
| AP-366 | alert | PFD | GEA #1 INOP – SENS – Check GEA configuration. | n/a |
| AP-367 | alert | PFD | GEA #1 INOP – VOLT – Check GEA voltages. | n/a |
| AP-368 | alert | PFD | GTS CONFIG – GTS config error. Config service req’d. | n/a |
| AP-369 | alert | PFD | GTS MANIFEST – GTS software mismatch, communication halted. | n/a |
| AP-370 | alert | PFD | GTX1 MANIFEST – GTX1 software mismatch, communication halted. | n/a |
| AP-371 | alert | PFD | MFD SOFTWARE – MFD mismatch, communication halted. | n/a |
| AP-372 | alert | PFD | MFD TERRAIN DSP – MFD Terrain awareness display unavailable. | n/a |
| AP-373 | alert | PFD | PFD1 TERRAIN DSP – PFD1 Terrain awareness display unavailable. | n/a |
| AP-374 | alert | PFD | MFD1 BACKLIGHT CALIBRATION – MFD1 calibration. Return for repair. | n/a |
| AP-375 | alert | PFD | PFD1 BACKLIGHT CALIBRATION – PFD1 calibration lost. Return for repair. | n/a |
| AP-376 | alert | PFD | NAV #[1, 2] INOP – CAL — Check COM calibration. | n/a |
| AP-377 | alert | PFD | NAV #[1, 2] INOP – CRNT — Check COM current. | n/a |
| AP-378 | alert | PFD | NAV #[1, 2] INOP – INTRL — Com internal fault. | n/a |
| AP-379 | alert | PFD | NAV #[1, 2] INOP – SERIAL – Check NAV serial communication. | n/a |
| AP-380 | alert | PFD | NAV #[1, 2] INOP – SYNTH LOCK – COM synthesiser lock fault. | n/a |
| AP-381 | alert | PFD | NAV1 MANIFEST – NAV1 software mismatch, communication halted. | n/a |
| AP-382 | alert | PFD | NAV2 MANIFEST – NAV2 software mismatch, communication halted. | n/a |
| AP-383 | alert | PFD | SYSTEM CONFIG – SYSTEM config error. Config service req’d. | n/a |
| AP-384 | alert | PFD | TERRAIN AUD CFG – Trn Awareness audio config error. Service req’d. | n/a |
| AP-385 | alert | PFD | TERRAIN DISABLED – Terrain Awareness DB resolution too low. | n/a |
| AP-386 | alert | PFD | TRN AUD FAIL – Trn Awareness audio source unavailable | n/a |
| AP-387 | voice | Audio | "Stall" | n/a |
| AP-388 | voice | Audio | "Airspeed" | n/a |
| AP-389 | voice | Audio | "Timer Expired" | n/a |
| DB-001 | page | MFD | Aux - Databases | done |
| DB-002 | softkey-level | MFD | Aux - Databases softkeys | done |
| DB-003 | annunciation | MFD | Database Update status "No update in progress" | done |
| DB-004 | annunciation | MFD | Database Update status "Restart avionics to activate selected standby databases" | done |
| DB-005 | annunciation | MFD | Sync Status "Sync Complete" | done |
| DB-006 | annunciation | MFD | Cyan double-sided arrow (↔) between the Standby and Active columns | done |
| DB-007 | annunciation | MFD | Amber/yellow expired active database dates (Aux - Databases); amber effective d… | done |
| DB-008 | window | MFD | Database Details (per-display database information) | approx |
| DB-009 | dialog | MFD | Manual standby activation (ENT on a highlighted database row toggles the cyan a… | done |
| DB-010 | dialog | MFD | "GRS1 MV DB Update Available: Update from 2010 to 2015?"  OK  or  CANCEL | done |
| DB-011 | window | MFD | "Uploading GRS1 Mag Var Database" progress window ("UPLOADING" bar, "10.0%") | done |
| DB-012 | mode | MFD | Database update via the bottom MFD SD slot: copy to standby and sync across uni… | done |
| DB-013 | annunciation | MFD+PFD | "NONE" in the available-procedures list | done |
| DB-014 | mode | MFD | Stored flight plan "locked" (procedure no longer in the database) | done |
| DB-015 | annunciation | PFD | Waypoint alert "Next DTK ###° in # seconds" / "Next HDG ###° in # seconds" | approx |
| DB-016 | annunciation | PFD | Turn advisory "Turn [right/left] to ###° in # seconds" | approx |
| DB-017 | annunciation | PFD | "Turn [right/left] to ###° now" / "Next [DTK/HDG] to ###° now" | approx |
| DB-018 | annunciation | PFD | HSI TO/FROM indicator momentary flip at the turn midpoint | done |
| DB-019 | annunciation | PFD | "SUSP" on HSI, with the OBS softkey label changing to "SUSP" | done |
| DB-020 | dialog | MFD+PFD | "Are you sure you want to discontinue the current approach?" | done |
| DB-021 | annunciation | MFD+PFD | ARTCC Frequency or FSS Frequency symbol | approx |
| DB-022 | annunciation | MFD | Map Pointer (when panning) | done |
| DB-023 | annunciation | MFD | Measuring Pointer | done |
| DB-024 | annunciation | MFD+PFD | User Waypoint symbol | done |
| DB-025 | annunciation | MFD+PFD | Vertical Navigation Along Track Waypoint symbol | done |
| DB-026 | annunciation | MFD+PFD | Parallel Track Waypoint symbol | done |
| DB-027 | annunciation | MFD+PFD | Unanchored Flight Path Waypoint symbol | done |
| DB-028 | annunciation | MFD+PFD | Aircraft symbol for valid GPS position with invalid heading | done |
| DB-029 | annunciation | MFD+PFD | Top of Descent (TOD) symbol | done |
| DB-030 | annunciation | MFD+PFD | Bottom of Descent (BOD) symbol | done |
| DB-031 | annunciation | MFD+PFD | Dead Reckoning aircraft symbol (navigating using DR) | done |
