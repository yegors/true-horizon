// The interfaces between the systems: what the FMS, the autopilot, the alerting, the hazard systems
// and the engine monitoring each offer the displays and each other. Each system is a class in its own
// module that implements its interface here; app.ts builds them and hands every display one `Sys`.
import type { LatLon } from "../nav/geo";
import type { NavDb, Facility } from "../nav/navdb";
import type { SimCore } from "../sim/core";
import type { Sensors } from "./sensors";
import type { Radios } from "./radios";
import type { Refs } from "./refs";
import type { NavReceivers, CdiSource } from "./nav";
import type { Settings } from "./settings";
import type { GduEvent } from "../gdu/events";

// ---- FMS (GPS navigation) -----------------------------------------------------------------------
export type GpsPhase = "DPRT" | "TERM" | "ENR" | "OCN" | "LNAV" | "LNAV+V" | "L/VNAV" | "LP" | "LP+V" | "LPV" | "MAPR";

export interface GpsGuidance {
  active: boolean; // a leg is being flown (a flight plan or direct-to)
  fromIdent: string | null;
  toIdent: string | null;
  to: LatLon | null;
  dtk: number; // magnetic desired track
  dis: number; // NM to the active waypoint
  brg: number; // magnetic bearing to the active waypoint
  xtk: number; // NM, + = aircraft right of course
  toFrom: "TO" | "FROM" | null;
  phase: GpsPhase;
  fullScaleNm: number; // CDI full scale (two dots)
  obs: boolean;
  susp: boolean;
  directTo: boolean;
  // Roll steering for the autopilot in GPS mode: the bank the path asks for (deg, + right), and
  // whether the leg can be coupled (not a manual termination or a vectors leg).
  rollSteering: number;
  couplable: boolean;
  // Heading legs (VM, VA, VI...): the heading to fly, the autopilot in GPS flies it.
  headingLeg: number | null;
  // Vertical: VNAV path and the approach glidepath.
  vnav: VnavGuidance | null;
  glidepath: GlidepathGuidance | null;
  approachActive: boolean; // an approach is active and the aircraft is on it
  approachType: string | null; // e.g. "RNAV LPV", "ILS"
  approachLocFrequency: number | null; // for ILS/LOC: the localizer to tune
  approachVlocCourse: number | null;
  autoSlewToLoc: boolean; // the CDI should switch from GPS to LOC now
  // Next leg, for the turn annunciation "Next DTK 270°".
  nextDtk: number | null;
  turnInSeconds: number | null;
  timeToTod: number | null; // seconds
  destination: Facility | null;
  destinationDis: number;
  eteDest: number; // s
}
export interface VnavGuidance {
  targetAlt: number; // ft, the constraint being flown to
  vdevFt: number; // + = aircraft above the path
  requiredVs: number; // fpm, negative descending
  fpa: number; // degrees, positive descending
  pathActive: boolean; // descending on the path (VPTH)
  todInSeconds: number | null;
  bodInSeconds: number | null;
  armed: boolean;
}
export interface GlidepathGuidance {
  devFt: number; // + = aircraft above
  dots: number; // + = fly up
  valid: boolean;
  kind: "GP"; // SBAS or baro-VNAV glidepath on an RNAV approach
  angle: number;
  limitDots?: number; // LNAV/VNAV between the FAF and the MAP: the ±75 ft limit lines, in dots
}

// The active flight plan as the map, the PFD's Flight Plan window and the other pages see it.
export interface PlanLegView {
  ident: string;
  lat: number | null; // null for legs with no fix (heading to altitude, vectors, manual termination)
  lon: number | null;
  kind: string; // ARINC 424 leg type: "TF", "DF", "CF", "IF", "VA", "VM", "HM", "RF"...
  label?: string; // what the list shows for fixless legs, e.g. "hdg 140° → 1500ft"
  dtk: number | null; // magnetic
  dis: number | null; // NM, this leg
  cumDis: number | null; // NM from the aircraft along the plan
  altitude?: { kind: "AT" | "AT_OR_ABOVE" | "AT_OR_BELOW" | "BETWEEN"; ft: number; ft2?: number; designated: boolean; pilot: boolean; invalid?: boolean } | null;
  procedure: string | null; // heading row this leg sits under: "Departure – BFI.BANGR3", "Approach – KBFI-ILS 14R"
  isMissed: boolean;
  isFaf: boolean;
  isMap: boolean;
  isHold: boolean;
  flyover: boolean;
  // Arc legs and holds as polylines for the map (lat/lon pairs), when the leg is not a straight line.
  path?: [number, number][];
}
export interface FlightPlanView {
  name: string; // "KBFI / KPAE"
  legs: PlanLegView[];
  activeIndex: number; // the leg being flown (its "to" fix), -1 if none
  fromIndex: number; // the "from" fix, -1 if none
  approachLoaded: string | null; // "KBFI-ILS 14R"
  directTo: { ident: string; lat: number; lon: number; fromLat: number; fromLon: number } | null; // off-plan direct-to
  missedActive: boolean;
  version: number; // changes whenever the plan does, so consumers can cache
}

export interface FmsApi {
  guidance: GpsGuidance;
  plan(): FlightPlanView;
  update(dt: number): void;
  directTo(target: Facility, course?: number): void;
  cancelDirectTo(): void;
  toggleObs(): void;
  activateMissed(): void;
  // For the AFCS: a vectors-to-final or a lost GPS reverts GPS NAV.
}

// ---- AFCS ---------------------------------------------------------------------------------------
export interface AfcsAnnunciation {
  lateralActive: string; // "ROL", "HDG", "GPS", "VOR", "LOC", "BC", "GA", "LVL", "TO", ""
  lateralArmed: string;
  verticalActive: string; // "PIT", "ALT", "ALTS", "VS", "FLC", "VPTH", "GS", "GP", "GA", "LVL", "TO", "ALTV"
  verticalArmed: string[]; // up to two
  verticalRef: string; // "↑1000FPM", "90KT", "5000FT", "↓2.0°"...
  apState: "off" | "on" | "disconnect-manual" | "disconnect-auto" | "pft" | "pft-fail";
  // Black-on-yellow flashing of a lost mode name; inverse flash of an automatic change.
  lateralFlash: "none" | "change" | "lost";
  verticalFlash: "none" | "change" | "lost" | "ack";
  apFlash: boolean;
  fdOn: boolean;
  cws: boolean;
  trimAnnunciation: string | null; // "↑ELE", "↓ELE", "AIL→" ...
  maxSpeed: boolean; // MAXSPD
}
export interface AfcsApi {
  ann: AfcsAnnunciation;
  // Command bars, attitude (deg) the FD asks for; null when the FD is off.
  fdCommand: { pitch: number; roll: number } | null;
  // The servos: when engaged, the attitude they drive the aircraft to.
  servos: { engaged: boolean; bank: number; pitch: number };
  key(key: string): void; // AP FD HDG ALT NAV VNV APR VS FLC NOSE_UP NOSE_DN BC, and stick: AP_DISC, CWS, TRIM, GA
  update(dt: number): void;
  // References the AFCS reads from the bugs (Refs) and owns itself (pitch, VS, IAS).
}

// ---- Alerting -----------------------------------------------------------------------------------
export type AlertLevel = "warning" | "caution" | "advisory" | "message";
export interface Alert {
  id: string;
  text: string; // as shown
  level: AlertLevel;
  ack: boolean;
  since: number; // ms
}
export interface AlertsApi {
  active: Alert[];
  // The PFD's annunciation window (warnings and cautions), newest unacknowledged first.
  annunciations(): Alert[];
  messages(): Alert[];
  unacknowledged(): AlertLevel | null; // the most severe level waiting to be acknowledged
  acknowledge(): void;
  update(dt: number): void;
  post(id: string, text: string, level: AlertLevel): void;
  clear(id: string): void;
}

// ---- Audio --------------------------------------------------------------------------------------
export interface AudioApi {
  tone(kind: "ap-disconnect" | "alt-alert" | "caution" | "warning" | "minimums" | "traffic" | "click" | "chime", durationS?: number): void;
  stopTone(kind: string): void;
  say(phrase: string, priority?: number): void;
  unsay?(phrase: string): void; // drops a phrase still waiting in the queue
  enabled: boolean;
}

// ---- Hazards ------------------------------------------------------------------------------------
export interface TrafficTarget {
  id: string;
  lat: number;
  lon: number;
  altFt: number; // pressure altitude
  relAltFt: number; // relative to us, + above
  trackTrue: number;
  gs: number;
  vsFpm: number;
  threat: "other" | "proximate" | "ta";
  ageS: number;
  callsign?: string;
  onGround?: boolean;
}

// ---- Weather (simulated SiriusXM / FIS-B products and the WPT weather page) ----------------------
export interface WeatherApi {
  // Decoded and raw text for an airport, null when the airport has no report.
  metar(ident: string): { raw: string; flightCategory: "VFR" | "MVFR" | "IFR" | "LIFR"; ageMin: number } | null;
  taf(ident: string): { raw: string } | null;
  windsAloft(lat: number, lon: number, ft: number): { fromTrue: number; kt: number; tempC: number };
  // Data-link status for Aux pages: service, product ages in minutes.
  status(): { service: string; signal: number; products: { name: string; ageMin: number | null }[] };
}

// ---- Map rendering (one renderer for every map: MFD pages, PFD inset map and HSI map) ------------
export interface MapView {
  center: { lat: number; lon: number }; // the aircraft, or the pan point
  aircraft: { lat: number; lon: number; trackTrue: number; headingTrue: number } | null;
  orientation: "NORTH_UP" | "TRACK_UP" | "HDG_UP" | "DTK_UP";
  rangeNm: number; // the scale shown on the map's range ring / range label
  rect: { x: number; y: number; w: number; h: number };
  // Where the aircraft sits in the rect (fractions): (0.5, 0.5) centred, (0.5, 0.75) for heading up.
  anchor: { x: number; y: number };
  shape: "rect" | "hsi-arc";
  owner: "MFD" | "PFD_INSET" | "PFD_HSI" | "MFD_TRAFFIC" | "MFD_WEATHER" | "MFD_TERRAIN" | "MFD_WPT" | "MFD_NRST" | "MFD_FPL" | "MFD_PROC" | "MFD_CHARTS";
  // Highlight of a waypoint or leg the page has under its cursor.
  highlight?: { lat: number; lon: number; ident: string } | null;
  // Map module: layer overrides for this map (see map/types.ts MapLayers), the range label to show
  // ("AUTO" above it when auto zoom set it), and a pointer to draw (panning).
  layers?: Partial<import("../map/types").MapLayers>;
  autoRange?: boolean;
  pointer?: { x: number; y: number } | null;
}
export interface MapRenderer {
  draw(ctx: CanvasRenderingContext2D, view: MapView, now: number): void;
}

// ---- Hooks between the modules ------------------------------------------------------------------
// Each module fills its members of sys.ext at install time. A member is optional so the displays
// still draw while the module that provides it is absent. Add members here (additively) when a new
// connection is needed; do not rename existing ones.
export interface Ext {
  // FMS: the line in the PFD's navigation status box, or null for the default leg display.
  navStatusText?(now: number): string | null;
  // PFD lower-right windows by id: "nrst" "tmr" "fpl" "direct" "proc" "alerts" "adfdme" "menu".
  pfdWindows: Record<string, (pfd: any) => import("../pfd/windows").PfdWindow>;
  // Map module.
  map?: MapRenderer;
  weather?: WeatherApi;
  // Hazard annunciations shown on the PFD (TERRAIN / TRAFFIC / "PULL UP" etc), null when quiet.
  terrainAnnunciation?(): { text: string; level: "warning" | "caution" | "advisory" } | null;
  trafficAnnunciation?(): { text: string; level: "warning" | "caution" | "advisory" } | null;
  // FLTA shading for the SVT: terrain cells to shade yellow/red, in ft MSL thresholds.
  fltaShading?(): { cautionAboveFt: number; warningAboveFt: number } | null;
  // AFCS: draws row 2 of the PFD's top-centre box (x 258-766, y 27-54).
  drawAfcsStatus?(ctx: CanvasRenderingContext2D, now: number): void;
  // AFCS: its other PFD marks, drawn after the tapes: MAXSPD in the airspeed reference box, ESP's
  // roll limit indicators (unless the PFD sets pfdDrawsEspTicks and draws espRollIndicators() itself).
  drawAfcsOverlays?(ctx: CanvasRenderingContext2D, now: number): void;
  espRollIndicators?(): { left: number; right: number } | null; // deg on the roll scale, null = hidden
  pfdDrawsEspTicks?: boolean;
  // PFD: true when its roll scale turns with the horizon (the pointer fixed at the top), so the
  // AFCS draws ESP's roll limit indicators turning with it.
  rollScaleTurns?: boolean;
  // AFCS: ESP enabled (Aux - System Setup 2 "Stability & Protection" writes it; on at power-up).
  espEnabled?: boolean;
  // AFCS: failures to inject (red PTCH / ROLL / AFCS / PTRM).
  afcsFailures?: { ptch?: boolean; roll?: boolean; afcs?: boolean; ptrm?: boolean; iau1?: boolean; iau2?: boolean };
  // Controls: the keyboard's trim keys (Home/End) held, -1 nose down, +1 nose up. With manual
  // electric trim unavailable they turn the manual trim wheel instead.
  trimWheel?: number;
  // PFD: settings the AFCS needs (ESP enabled...).
  pfdTfcInset?: boolean;
  // Map module: painters the hazard modules add to every map (weather, traffic, terrain alerts).
  mapPainters?: import("../map/types").MapPainter[];
  // Map module: the PFD's traffic-only map (Map/HSI > Layout > TFC Map, and the inset that pops up
  // on a traffic advisory), drawn into a rect: rings, own ship, targets, no basemap.
  drawTrafficMap?(ctx: CanvasRenderingContext2D, rect: { x: number; y: number; w: number; h: number }, now: number): void;
  // Map module: true while a traffic advisory wants the PFD inset map shown with traffic.
  trafficInsetWanted?(): boolean;
  // Pages module (offered): open the waypoint information page for a facility. The map calls it
  // when ENT is pressed with the pointer on an airport, navaid or intersection.
  showWaypoint?(f: Facility): void;
  // Extra fields for nxi.state(), merged in by each module.
  stateExtras?(): Record<string, unknown>;
  // Called after a scenario has placed the aircraft (modules reset their state).
  onScenario?(): void;
  onSelectedAltitudeChange?(): void;
  hdgShownUntil?: number;
  crsShownUntil?: number;
  [k: string]: any;
}

// ---- What every display gets --------------------------------------------------------------------
export interface Sys {
  sim: SimCore;
  // What is installed in this airplane (sys/equipment.ts); show only what is.
  equipment: import("./equipment").Equipment;
  db: NavDb;
  sensors: Sensors;
  radios: Radios;
  refs: Refs;
  settings: Settings;
  nav: NavReceivers;
  fms: FmsApi;
  afcs: AfcsApi;
  alerts: AlertsApi;
  audio: AudioApi;
  // The CDI source shown on the HSI and coupled to the autopilot.
  cdi: { source: CdiSource; set(s: CdiSource): void; cycle(): void };
  // on: electric master (essential bus); avionics: avionic master. bootedAt: performance.now() when
  // the MFD was powered (its splash); mfdReady: the MFD's splash is over (pfdx/power.ts sets it
  // 8 s after power, the pages module then shows the power-up database page); pfdReady: the PFD's
  // splash is over. pfdOn: the PFD has power; pfdPoweredS / mfdPoweredS: sim seconds since each
  // display was powered (1000 when a scenario starts warm); lampTest: the 1 s key-light test.
  power: { on: boolean; avionics: boolean; bootedAt: number; mfdReady: boolean; pfdReady: boolean; pfdOn?: boolean; mainBus?: boolean; avionicBus?: boolean; pfdPoweredS?: number; mfdPoweredS?: number; lampTest?: boolean };
  time: { utc: Date; sim: number };
  // Facilities and the hazard systems are reached through registries so later modules can add them.
  traffic: TrafficTarget[];
  ext: Ext;
  // Sends an event to the other display (e.g. the PFD's Direct-to opens on the MFD's knobs).
  dispatch(target: "PFD" | "MFD", ev: GduEvent): void;
}
