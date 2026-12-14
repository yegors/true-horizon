// Aux – ADS-B Status (GTX 345R; PG pp. 304, 352-353, Figures 6-57 and 6-84, Table 6-29): what the
// transponder's ADS-B In reports about its traffic applications (Airborne, Surface, Airborne Alerts),
// TIS-B/ADS-R coverage from the FAA's ground stations, the GPS position source it uses, the time since
// the last ground uplink, and FIS-B weather processing with its products. No softkeys but Checklist.
import type { App } from "../app";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import type { MfdPage } from "../mfd/mfd";
import { Ctx, SIZE, text } from "../gdu/draw";
import { UI, box, pageBackground } from "../pages/ui";
import { distance } from "../nav/geo";
import { checklistKey } from "../map/navmap";
import type { TrafficSim } from "./tfcSim";
import { HAZ } from "./config";

export type AppStatus = "On" | "Available to Run" | "Not Available" | "Fault" | "Not Configured" | "----------------";

// FAA ground stations near the region (ADS-B ground radio sites) [EST positions]: their uplinks and
// TIS-B/ADS-R reach line of sight, so low and far away there is none. None in Canada.
const STATIONS = [
  { lat: 47.45, lon: -122.31 }, // Seattle
  { lat: 47.91, lon: -122.28 }, // Everett
  { lat: 48.79, lon: -122.54 }, // Bellingham
  { lat: 47.24, lon: -123.14 }, // Shelton
  { lat: 46.97, lon: -122.9 }, // Olympia
  { lat: 45.59, lon: -122.6 }, // Portland
  { lat: 46.57, lon: -120.54 }, // Yakima
  { lat: 47.4, lon: -120.21 }, // Wenatchee
  { lat: 47.62, lon: -117.53 }, // Spokane
  { lat: 46.26, lon: -119.12 }, // Pasco
  { lat: 48.12, lon: -123.5 }, // Port Angeles
];
const FISB_PRODUCTS = ["AIRMET", "CONUS NEXRAD", "METAR", "METAR Graphical", "NOTAM/TFR", "PIREP", "Regional NEXRAD", "SIGMET", "TAF", "Winds/Temp Aloft"];

export class AdsbStatus {
  lastUplinkT: number | null = null; // sim seconds
  t = 0;
  constructor(private app: App, private tfc: TrafficSim) {}

  // A ground station in line of sight: radio horizon from the aircraft's height plus the station's
  // (about 1.23 * sqrt(ft) NM each) [EST station antenna 100 ft].
  inCoverage(): boolean {
    const o = this.tfc.own();
    const h = Math.max(0, o.onGround ? 10 : o.agl);
    const reach = 1.23 * (Math.sqrt(h + 10) + Math.sqrt(100));
    return STATIONS.some((x) => distance(x, o) < Math.min(reach, 150));
  }
  update(dt: number) {
    this.t += dt;
    if (this.unitUp() && this.inCoverage()) this.lastUplinkT = this.t;
  }
  private unitUp() {
    const s = this.app.sys;
    return s.power.on && !this.tfc.failed && this.tfc.t >= this.tfc.feedLostUntil; // GTX 345R: essential bus
  }
  private noData() {
    return !this.app.sys.power.on || this.tfc.t < this.tfc.feedLostUntil;
  }

  // Traffic Application Status (Table 6-29).
  apps(): { airb: AppStatus; surf: AppStatus; csa: AppStatus } {
    const dash: AppStatus = "----------------";
    if (this.noData()) return { airb: dash, surf: dash, csa: dash };
    if (this.tfc.failed) return { airb: "Fault", surf: "Fault", csa: "Fault" };
    const o = this.tfc.own();
    // Without a GPS position the applications lack their input data.
    if (!o.gpsValid) return { airb: "Fault", surf: "Fault", csa: "Fault" };
    const surf = this.tfc.surface(o);
    // Airborne alerts run in the air, clear of the ground (CSA is inhibited below 500 ft AGL).
    const csaOn = !surf && !o.onGround && o.agl >= 500;
    return { airb: surf ? "Available to Run" : "On", surf: surf ? "On" : "Available to Run", csa: csaOn ? "On" : "Available to Run" };
  }
  coverage(): string {
    if (this.noData()) return "---------------";
    if (this.tfc.failed) return "Not Available";
    return this.inCoverage() ? "Available" : "Not Available";
  }
  gpsSource(): string {
    if (this.noData()) return "---------";
    return this.app.sys.sensors.gps.valid ? "External #1" : "---------";
  }
  lastUplink(): string {
    if (this.noData() || this.lastUplinkT === null) return "------";
    return `${Math.floor((this.t - this.lastUplinkT) / 60)} MIN`;
  }
}

export class AdsbStatusPage implements MfdPage {
  group = "Aux" as const;
  name = "ADS-B Status";
  constructor(private app: App, private st: AdsbStatus) {}

  softkeys(): Level {
    return [null, null, null, null, null, null, null, null, null, null, null, checklistKey(this.app)];
  }
  handle(_ev: GduEvent): boolean {
    return false;
  }

  draw(ctx: Ctx, _now: number) {
    pageBackground(ctx);
    const st = this.st;
    // Boxes and rows measured on Figure 6-84 (screen = 262 + (x - 82) * 1.58).
    const LX = 180, LW = 439, VX = 396;
    const lab = (s: string, y: number) => text(ctx, s, LX + 9, y, UI.label, SIZE.tiny, "left");
    const val = (s: string, y: number) => text(ctx, s, VX, y, UI.value, SIZE.label, "left");
    const a = st.apps();
    box(ctx, LX, 80, LW, 114, "Traffic Application Status");
    lab("Airborne (AIRB)", 106);
    val(a.airb, 104);
    lab("Surface (SURF)", 137);
    val(a.surf, 135);
    lab("Airborne Alerts (CSA)", 167);
    val(a.csa, 165);
    box(ctx, LX, 206, LW, 49, "TIS-B/ADS-R Status");
    lab("TIS-B/ADS-R Coverage", 234);
    val(st.coverage(), 232);
    box(ctx, LX, 279, LW, 46, "GPS Status");
    lab("GPS Source", 304);
    val(st.gpsSource(), 302);
    box(ctx, LX, 345, LW, 49, "Ground Uplink Status");
    lab("Last Uplink", 372);
    val(st.lastUplink(), 370);
    // FIS-B weather: processing is the pilot's choice on the Weather Data Link (FIS-B) page; this
    // airplane's FIS-B is not enabled (no FIS-B in Canada), so the products are not processed.
    const fisb = HAZ.fisb && (this.app.sys.ext as any).fisbEnabled !== false;
    box(ctx, LX, 415, LW, 48, "FIS-B Weather Status");
    lab("FIS-B Processing", 441);
    val(fisb ? "Enabled" : "Disabled", 439);
    const RX = 646, RW = 359;
    box(ctx, RX, 80, RW, 349, "Weather Products");
    text(ctx, "Status", 811, 107, UI.label, SIZE.tiny, "left");
    const uplink = st.lastUplinkT !== null && st.t - st.lastUplinkT < 600;
    FISB_PRODUCTS.forEach((p, i) => {
      const y = 137 + i * 30.4;
      text(ctx, p, RX + 11, y + 1, UI.label, SIZE.tiny, "left");
      // [EST] "Unavailable" while FIS-B is not processed or no uplink has come for ten minutes.
      text(ctx, fisb && uplink ? "Available" : "Unavailable", 811, y, UI.value, SIZE.label, "left");
    });
  }
}

export function installAdsbStatus(app: App, tfc: TrafficSim): MfdPage | null {
  // Only with ADS-B In (the GTX 345R); a GTX 335R airplane has no such page.
  if (HAZ.traffic === "tis") return null;
  const st = new AdsbStatus(app, tfc);
  app.afterStep.push((dt) => st.update(dt));
  const s = app.sys;
  const prev = s.ext.stateExtras;
  s.ext.stateExtras = () => ({ ...(prev?.() ?? {}), adsbStatus: { ...st.apps(), coverage: st.coverage(), gps: st.gpsSource(), lastUplink: st.lastUplink() } });
  return new AdsbStatusPage(app, st);
}
