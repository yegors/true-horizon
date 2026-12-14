// Garmin Connext weather over the GSR 56 Iridium transceiver (PG pp. 249-250, 254, 264-267, 305):
// nothing arrives until the pilot asks. The Connext Data Request window defines the coverage
// (present position, the flight plan's destination, the flight plan ahead or to its end, a waypoint;
// a diameter or route width) and sends the request, now or on an automatic update rate. The request
// goes out over the Iridium link: the call is set up ("Contacting Connext..."), the data comes down
// at the link's rate ("Receiving Wx Data...  Time Remaining:"), and every product the service has
// for the area arrives at once, stamped with the server's compile times (Table 6-3). The link fails
// the way the real one does (no signal, a dropped call, a server out), with the Request Status
// messages of p305. The products are the same weather model the SiriusXM feed is cut from, so the
// two sources agree; Connext's are clipped to the area requested, drawn with a white boundary.
//
//   sys.ext.connextWx              this object (nxi.state().connext shows its state)
//   sys.ext.connextFail(code|null) the instructor's failures: "signal", "server", "serverLong",
//                                  "timeout", "subscription", "login", null to clear
import type { App } from "../app";
import type { GduEvent } from "../gdu/events";
import type { ProductState } from "./wxProducts";
import { COL, Ctx, SIZE, line, rect, roundRect, text } from "../gdu/draw";
import { bearing, destination, distance } from "../nav/geo";
import type { MapCtx } from "../map/types";
import { Cursor, type Field } from "../pages/fields";
import { Dropdown } from "../pages/dropdown";
import { IdentEdit, identField } from "../pages/ident";
import { facilityId } from "../nav/navdb";

export type CnxtArea = { kind: "circle"; lat: number; lon: number; rNm: number } | { kind: "corridor"; pts: { lat: number; lon: number }[]; halfNm: number };

// Table 6-3: expiry, s; the server's compile cadence and lag, s ("continuous" products are compiled
// as the request is served).
const CNXT: Record<string, { expiry: number; every: number; lag: number }> = {
  precip: { expiry: 1800, every: 180, lag: 75 },
  irSat: { expiry: 3600, every: 1800, lag: 840 },
  lightning: { expiry: 1800, every: 0, lag: 25 },
  sigmet: { expiry: 3600, every: 0, lag: 240 },
  airmet: { expiry: 3600, every: 0, lag: 420 },
  metar: { expiry: 5400, every: 0, lag: 0 },
  winds: { expiry: 5400, every: 3600, lag: 600 },
  pirep: { expiry: 5400, every: 0, lag: 90 },
  tfr: { expiry: 3600, every: 0, lag: 300 },
  taf: { expiry: 3600, every: 0, lag: 300 },
};
// The SiriusXM product keys the painter asks for, and the Connext product that answers each.
const KEY_OF: Record<string, string> = {
  nexrad: "precip", nexradCN: "precip", noCov: "precip", irSat: "irSat", lightning: "lightning", sigmet: "sigmet", airmet: "airmet",
  metar: "metar", metarCN: "metar", winds: "winds", windsCN: "winds", pirep: "pirep", tfr: "tfr", taf: "taf",
};
export function cnxtExpiry(key: string): number {
  const k = KEY_OF[key];
  return k ? CNXT[k].expiry : 1800;
}

export const FPL_AHEAD: (number | "REMAINING")[] = [50, 100, 150, 200, 300, 400, 500, "REMAINING"];
export const DIAMETERS = [20, 50, 100, 150, 200, 250, 300, 400, 500];
export const RATES = [0, 5, 10, 15, 20, 30, 45, 60];
const RATE_BPS = 260; // the GSR 56's data rate after overheads, bytes/s [EST: 2.4 kbit/s Iridium]

type Fail = "signal" | "server" | "serverLong" | "timeout" | "subscription" | "login" | null;

export class ConnextWx {
  // The service registration (Connext Registration window).
  registered = true;
  accessCode = "";
  // Coverage.
  ppos = true;
  dest = false;
  fpl = false;
  wpt = false;
  fplAhead: number | "REMAINING" = 200;
  wptIdent: string | null = null;
  diameter = 100;
  updateRate = 0; // minutes, 0 = Off
  // The request in progress.
  phase: "idle" | "contacting" | "receiving" = "idle";
  manual = true;
  private phaseLeft = 0; // s of call setup left
  bytesTotal = 0;
  bytesDone = 0;
  private stall = 0; // s without signal while receiving
  private reqUtc = 0;
  private reqAreas: CnxtArea[] = [];
  status: string[] = []; // the Request Status window's lines (the last outcome)
  statusAt = 0;
  // What the last good request delivered.
  last: { utc: number; areas: CnxtArea[] } | null = null;
  // Automatic requests.
  nextAutoUtc: number | null = null;
  autoFails = 0;
  inhibited = false;
  retryUtc: number | null = null;
  // The link.
  failure: Fail = null;
  private ownSignal = 0;
  private fadeLeft = 0;
  private fadeIn = 60;

  constructor(private app: App) {}

  private now() {
    return this.app.sys.time.utc.getTime() / 1000;
  }
  // Iridium signal, 0..5 bars: the transceiver's own (pages module, sys.ext.iridium) when there is one.
  signal(): number {
    const ext = (this.app.sys.ext as any).iridium ?? (this.app.sys.ext as any).connext;
    if (ext && typeof ext.signal === "number") return ext.registered === false ? 0 : Math.round(ext.signal);
    return Math.round(this.ownSignal);
  }
  powered(): boolean {
    return !!this.app.sys.power.avionics;
  }

  // ---- Coverage --------------------------------------------------------------------------------
  // The flight plan's destination (not a direct-to's), the legs ahead, a waypoint's position.
  private planPoints(): { ident: string; lat: number; lon: number }[] {
    const p = this.app.sys.fms.plan();
    if (!p || p.activeIndex < 0) return [];
    return p.legs.slice(Math.max(0, p.activeIndex)).filter((l) => l.lat !== null && l.lon !== null && !l.isMissed).map((l) => ({ ident: l.ident, lat: l.lat!, lon: l.lon! }));
  }
  destination(): { ident: string; lat: number; lon: number } | null {
    const p = this.app.sys.fms.plan();
    if (!p || !p.legs.length) return null;
    const legs = p.legs.filter((l) => l.lat !== null && !l.isMissed);
    const d = legs[legs.length - 1];
    if (!d) return null;
    // The destination is the plan's last airport (the approach's runway fix stands for its airport).
    const apt = this.app.sys.db.airport(d.ident) ?? (p.name.includes("/") ? this.app.sys.db.airport(p.name.split("/")[1].trim()) : undefined);
    return apt ? { ident: apt.ident, lat: apt.lat, lon: apt.lon } : { ident: d.ident, lat: d.lat!, lon: d.lon! };
  }
  waypoint(): { ident: string; lat: number; lon: number } | null {
    if (!this.wptIdent) return null;
    const f = this.app.sys.db.find(this.wptIdent)[0] as any;
    return f && f.lat !== undefined ? { ident: this.wptIdent, lat: f.lat, lon: f.lon } : null;
  }
  // The choices the Waypoint field steps through (the plan's fixes, then airports and VORs nearby).
  waypointChoices(): string[] {
    const s = this.app.sys;
    const out: string[] = [];
    for (const w of this.planPoints()) if (!out.includes(w.ident)) out.push(w.ident);
    const g = s.sensors.gps;
    const near = s.db.near({ lat: g.lat, lon: g.lon }, 150);
    const apts = (near.airports as any[]).filter((a) => !a.private && a.runways?.some((r: any) => (r.length ?? 0) >= 3000)).sort((a, b) => distance(g, a) - distance(g, b));
    for (const a of apts.slice(0, 30)) if (!out.includes(a.ident)) out.push(a.ident);
    for (const v of (near.vors as any[]).sort((a, b) => distance(g, a) - distance(g, b)).slice(0, 12)) if (!out.includes(v.id)) out.push(v.id);
    return out;
  }
  // The areas the selections make now; [] when none is valid.
  areas(): CnxtArea[] {
    const s = this.app.sys;
    const g = s.sensors.gps;
    const r = this.diameter / 2;
    const out: CnxtArea[] = [];
    if (this.ppos && (g.valid || g.dr)) out.push({ kind: "circle", lat: g.lat, lon: g.lon, rNm: r });
    const d = this.destination();
    if (this.dest && d) out.push({ kind: "circle", lat: d.lat, lon: d.lon, rNm: r });
    if (this.fpl) {
      const pts = this.planPoints();
      if (pts.length) {
        const from = g.valid || g.dr ? { lat: g.lat, lon: g.lon } : pts[0];
        const line: { lat: number; lon: number }[] = [from];
        let left = this.fplAhead === "REMAINING" ? Infinity : this.fplAhead;
        let at = from;
        for (const p of pts) {
          const dd = distance(at, p);
          if (dd >= left) {
            line.push(destination(at, bearing(at, p), left));
            left = 0;
            break;
          }
          line.push(p);
          left -= dd;
          at = p;
        }
        out.push({ kind: "corridor", pts: line, halfNm: r });
      }
    }
    const w = this.waypoint();
    if (this.wpt && w) out.push({ kind: "circle", lat: w.lat, lon: w.lon, rNm: r });
    return out;
  }
  // At least the present position or a waypoint (of the plan, or entered) must be in the request.
  validCoverage(): boolean {
    return this.areas().length > 0;
  }
  static areaNm2(a: CnxtArea[]): number {
    let sum = 0;
    for (const x of a) {
      if (x.kind === "circle") sum += Math.PI * x.rNm * x.rNm;
      else {
        let len = 0;
        for (let i = 1; i < x.pts.length; i++) len += distance(x.pts[i - 1], x.pts[i]);
        sum += len * 2 * x.halfNm + Math.PI * x.halfNm * x.halfNm;
      }
    }
    return sum;
  }
  static inside(a: CnxtArea[], lat: number, lon: number): boolean {
    for (const x of a) {
      if (x.kind === "circle") {
        if (distance(x, { lat, lon }) <= x.rNm) return true;
      } else {
        for (let i = 1; i < x.pts.length; i++) if (segDist(x.pts[i - 1], x.pts[i], { lat, lon }) <= x.halfNm) return true;
        if (x.pts.length === 1 && distance(x.pts[0], { lat, lon }) <= x.halfNm) return true;
      }
    }
    return false;
  }

  // ---- Requests --------------------------------------------------------------------------------
  canSend(): boolean {
    return this.powered() && this.phase === "idle" && this.validCoverage();
  }
  send(manual: boolean): boolean {
    if (!this.powered() || this.phase !== "idle") return false;
    const areas = this.areas();
    if (!areas.length) {
      this.setStatus(["INVALID COVERAGE AREA"]);
      return false;
    }
    if (manual) {
      // A manual request resets inhibited automatic requests.
      this.inhibited = false;
      this.autoFails = 0;
      this.retryUtc = null;
    }
    this.manual = manual;
    this.reqAreas = areas;
    this.reqUtc = this.now();
    this.phase = "contacting";
    // Call set-up over Iridium: 8-20 s, longer on a weak signal.
    this.phaseLeft = 8 + Math.random() * 8 + (5 - Math.min(5, this.signal())) * 3;
    this.status = [];
    return true;
  }
  cancel() {
    if (this.phase === "idle") return;
    this.phase = "idle";
    this.setStatus(["Request Canceled"]);
    this.scheduleAuto();
  }
  private setStatus(lines: string[]) {
    this.status = lines;
    this.statusAt = this.now();
  }
  private scheduleAuto() {
    this.nextAutoUtc = this.updateRate > 0 && !this.inhibited ? this.now() + this.updateRate * 60 : null;
  }
  setRate(min: number) {
    this.updateRate = min;
    this.retryUtc = null;
    this.scheduleAuto();
  }
  // The request's size: the graphics for the area (more where it rains) and the text products of
  // the stations in it.
  private sizeOf(areas: CnxtArea[]): number {
    const nm2 = ConnextWx.areaNm2(areas);
    const s = this.app.sys;
    let stations = 0;
    for (const a of s.db.airports as any[]) if (!a.private && a.freqs?.length && ConnextWx.inside(areas, a.lat, a.lon)) stations++;
    const wet = (s.ext as any).wxProducts?.model ? 1.3 : 1;
    // [EST] sized so a 100 NM request takes the guide's one to four minutes.
    return Math.round(9000 + nm2 * 0.8 * wet + stations * 200);
  }
  private fail(lines: string[]) {
    this.phase = "idle";
    this.setStatus(lines);
    if (!this.manual) {
      this.autoFails++;
      if (this.autoFails >= 3) {
        this.inhibited = true;
        this.nextAutoUtc = null;
        this.retryUtc = null;
        this.setStatus([...lines, "", "Auto requests inhibited", "Send manual request to reset."]);
        return;
      }
      this.retryUtc = this.now() + 60;
      this.nextAutoUtc = null;
    } else this.scheduleAuto();
  }

  update(dt: number) {
    const s = this.app.sys;
    // The transceiver's own signal model: none for about a minute after power-up, then three to five
    // bars with the odd satellite hand-off gap.
    if (!this.powered()) {
      this.ownSignal = 0;
      this.fadeIn = 60;
      if (this.phase !== "idle") this.phase = "idle";
      this.nextAutoUtc = null;
      this.retryUtc = null;
      this.inhibited = false;
      this.autoFails = 0;
      this.updateRate = 0; // automatic requests stop when power is removed
      return;
    }
    if (this.fadeIn > 0) {
      this.fadeIn -= dt;
      this.ownSignal = this.fadeIn > 0 ? 0 : 3;
    } else {
      this.fadeLeft -= dt;
      if (this.fadeLeft < -240 && Math.random() < dt / 400) this.fadeLeft = 4 + Math.random() * 10;
      const target = this.fadeLeft > 0 ? 0 : 4 + (Math.sin(s.time.sim / 37) > 0.6 ? 1 : 0);
      this.ownSignal += (target - this.ownSignal) * Math.min(1, dt * 0.8);
    }
    if (this.failure === "signal") this.ownSignal = 0;
    const now = this.now();
    if (this.phase === "contacting") {
      this.phaseLeft -= dt;
      if (this.phaseLeft > 0) return;
      // The call is answered, or not.
      if (this.signal() <= 0) return this.fail(["Connext Comm Error [5]"]);
      if (!this.registered || this.failure === "login") return this.fail(["Connext Login Invalid"]);
      if (this.failure === "subscription") return this.fail(["No Connext Subscription"]);
      if (this.failure === "server") return this.fail(["Connext Server Temp Inop"]);
      if (this.failure === "serverLong") return this.fail(["Connext Server Inop"]);
      if (Math.random() < 0.03) return this.fail(["Request Failed - Try Again"]);
      this.bytesTotal = this.sizeOf(this.reqAreas);
      if (this.bytesTotal > 160000) return this.fail(["Reduce Request Area"]);
      this.bytesDone = 0;
      this.stall = 0;
      this.phase = "receiving";
      return;
    }
    if (this.phase === "receiving") {
      const sig = this.signal();
      if (sig <= 0 || this.failure === "timeout") {
        this.stall += dt;
        if (this.stall > 25) return this.fail(["Connext Comm Error [7]"]);
        return;
      }
      this.stall = 0;
      this.bytesDone += dt * RATE_BPS * (0.55 + 0.1 * Math.min(5, sig)) * (0.9 + Math.random() * 0.2);
      if (this.bytesDone >= this.bytesTotal) {
        this.phase = "idle";
        this.last = { utc: this.reqUtc, areas: this.reqAreas };
        this.autoFails = 0;
        this.retryUtc = null;
        this.setStatus(["OK"]);
        this.scheduleAuto();
      }
      return;
    }
    // Idle: automatic requests and retries.
    if (this.retryUtc !== null && now >= this.retryUtc) {
      this.retryUtc = null;
      if (!this.send(false)) this.scheduleAuto();
      return;
    }
    if (this.nextAutoUtc !== null && now >= this.nextAutoUtc) {
      this.nextAutoUtc = null;
      if (!this.send(false)) this.scheduleAuto();
    }
  }

  // The Request Status window's text now.
  statusLines(): string[] {
    const now = this.now();
    const mmss = (sec: number) => (sec >= 60 ? `${Math.ceil(sec / 60)} min` : `${Math.max(1, Math.ceil(sec))} sec`);
    if (!this.validCoverage() && this.phase === "idle") return ["INVALID COVERAGE AREA"];
    if (this.phase === "contacting") return ["Contacting Connext..."];
    if (this.phase === "receiving") {
      const rate = RATE_BPS * (0.55 + 0.1 * Math.min(5, Math.max(1, this.signal())));
      return ["Receiving Wx Data...", "Time Remaining:", mmss((this.bytesTotal - this.bytesDone) / rate)];
    }
    const out = [...this.status];
    if (this.retryUtc !== null) out.push("", "Auto update retry:", `${Math.max(1, Math.ceil(this.retryUtc - now))} Seconds`);
    else if (this.nextAutoUtc !== null) out.push("", "Next Request In:", mmss(this.nextAutoUtc - now)); // [EST] wording
    return out;
  }

  // ---- Product delivery ------------------------------------------------------------------------
  // A product's state as Connext delivered it, under the SiriusXM product key the maps use.
  state(key: string, t: number): ProductState {
    const k = KEY_OF[key];
    if (!k || !this.last || !this.powered()) return { key, age: null, expired: false, compile: null, arrived: null };
    const c = CNXT[k];
    const req = this.last.utc;
    let compile: number;
    if (c.every > 0) compile = Math.floor((req - c.lag) / c.every) * c.every;
    else compile = req - c.lag;
    if (k === "metar") compile = req; // METARs carry their own observation times
    const age = t - compile;
    return { key, age, expired: age >= c.expiry, compile, arrived: req };
  }
  areasDelivered(): CnxtArea[] {
    return this.last ? this.last.areas : [];
  }

  // The union of the delivered areas as a canvas path (for clipping and the boundary).
  pathOn(ctx: Ctx, mc: MapCtx) {
    ctx.beginPath();
    for (const a of this.areasDelivered()) {
      if (a.kind === "circle") {
        const [x, y] = mc.toScreen(a.lat, a.lon);
        ctx.moveTo(x + a.rNm * mc.ppn, y);
        ctx.arc(x, y, a.rNm * mc.ppn, 0, Math.PI * 2);
      } else {
        const R = a.halfNm * mc.ppn;
        const pts = a.pts.map((p) => mc.toScreen(p.lat, p.lon));
        for (let i = 0; i < pts.length; i++) {
          const [x, y] = pts[i];
          ctx.moveTo(x + R, y);
          ctx.arc(x, y, R, 0, Math.PI * 2);
          if (i) {
            const [x0, y0] = pts[i - 1];
            const dx = x - x0, dy = y - y0, L = Math.hypot(dx, dy) || 1;
            const nx = (-dy / L) * R, ny = (dx / L) * R;
            // Wound the same way as the circles (clockwise on screen) so nonzero fill unites them.
            const quad = [[x0 + nx, y0 + ny], [x + nx, y + ny], [x - nx, y - ny], [x0 - nx, y0 - ny]];
            const cross = (quad[1][0] - quad[0][0]) * (quad[2][1] - quad[0][1]) - (quad[1][1] - quad[0][1]) * (quad[2][0] - quad[0][0]);
            if (cross < 0) quad.reverse();
            ctx.moveTo(quad[0][0], quad[0][1]);
            for (let k = 1; k < 4; k++) ctx.lineTo(quad[k][0], quad[k][1]);
            ctx.closePath();
          }
        }
      }
    }
  }
  private boundary: HTMLCanvasElement | null = null;
  // The white boundary of the requested area: each shape's outline, less what lies inside the union.
  drawBoundary(ctx: Ctx, mc: MapCtx) {
    if (!this.areasDelivered().length) return;
    const r = mc.rect;
    const W = Math.ceil(r.w), H = Math.ceil(r.h);
    if (!this.boundary) this.boundary = document.createElement("canvas");
    const b = this.boundary;
    if (b.width !== W || b.height !== H) (b.width = W), (b.height = H);
    const o = b.getContext("2d")!;
    o.setTransform(1, 0, 0, 1, 0, 0);
    o.clearRect(0, 0, W, H);
    o.translate(-r.x, -r.y);
    this.pathOn(o, mc);
    o.setLineDash([5, 4]);
    o.lineWidth = 4;
    o.strokeStyle = "#fff";
    o.stroke();
    o.globalCompositeOperation = "destination-out";
    this.pathOn(o, mc);
    o.fill("nonzero");
    o.globalCompositeOperation = "source-over";
    ctx.drawImage(b, r.x, r.y);
  }
}

function segDist(a: { lat: number; lon: number }, b: { lat: number; lon: number }, p: { lat: number; lon: number }): number {
  const cos = Math.cos((p.lat * Math.PI) / 180);
  const ax = (a.lon - p.lon) * 60 * cos, ay = (a.lat - p.lat) * 60;
  const bx = (b.lon - p.lon) * 60 * cos, by = (b.lat - p.lat) * 60;
  const dx = bx - ax, dy = by - ay;
  const t = Math.max(0, Math.min(1, -(ax * dx + ay * dy) / Math.max(1e-9, dx * dx + dy * dy)));
  return Math.hypot(ax + t * dx, ay + t * dy);
}


// ---- The Connext Data Request window (Figure 6-8, PG p264-267) ---------------------------------------
// Opens with Send Request highlighted (Figure 6-8). The large FMS knob moves the cursor field to field;
// ENT shows or hides a coverage check mark; the small knob opens the list of an FPL look-ahead,
// diameter or update rate field (ENT selects, and after the update rate Send Request is highlighted),
// or spells the waypoint; Send Request and Cancel Request act on ENT; the FMS knob push or CLR removes
// the window and a request goes on in the background.
const FPL_LABEL = (v: number | "REMAINING") => (v === "REMAINING" ? "Remaining FPL" : `Next ${v}NM`);
const RATE_LABEL = (m: number) => (m ? `${m} Min` : "Off");

export class ConnextRequestWindow {
  open = false;
  cursor: Cursor;
  private ddFpl: Dropdown;
  private ddDia: Dropdown;
  private ddRate: Dropdown;
  private wptEdit: IdentEdit;
  private wptField: Field;
  constructor(private c: ConnextWx, private app: App) {
    this.ddFpl = new Dropdown(() => FPL_AHEAD.map(FPL_LABEL), () => FPL_AHEAD.indexOf(c.fplAhead), (i) => (c.fplAhead = FPL_AHEAD[i]));
    this.ddDia = new Dropdown(() => DIAMETERS.map((d) => `${d}NM`), () => DIAMETERS.indexOf(c.diameter), (i) => (c.diameter = DIAMETERS[i]));
    this.ddRate = new Dropdown(() => RATES.map(RATE_LABEL), () => RATES.indexOf(c.updateRate), (i) => c.setRate(RATES[i]));
    this.wptEdit = new IdentEdit(app.sys, ["airport", "vor", "ndb", "int", "user"]);
    this.wptField = identField("wptv", this.wptEdit, {
      current: () => c.wptIdent ?? "",
      pick: (f) => (c.wptIdent = facilityId(f)),
      near: () => app.sys.sensors.gps,
    });
    this.cursor = new Cursor(() => this.fields());
  }
  show() {
    this.open = true;
    this.cursor.activate(this.c.phase === "idle" ? "send" : "cancel");
  }
  private check(id: "ppos" | "dest" | "fpl" | "wpt"): Field {
    const c = this.c;
    return {
      id,
      inner: () => void (c[id] = !c[id]),
      ent: () => {
        c[id] = !c[id];
        return true; // the cursor stays on the check box
      },
    };
  }
  fields(): Field[] {
    const c = this.c;
    const idle = () => c.phase === "idle";
    return [
      this.check("ppos"),
      this.check("dest"),
      this.check("fpl"),
      this.ddFpl.field("fplv"),
      this.check("wpt"),
      this.wptField,
      this.ddDia.field("dia"),
      // The update rate chosen, Send Request is highlighted (PG p267 step 6): the next field.
      this.ddRate.field("rate"),
      { id: "send", enabled: idle, ent: () => { if (c.send(true)) this.cursor.goto("cancel"); return true; } },
      { id: "cancel", enabled: () => !idle(), ent: () => { c.cancel(); this.cursor.goto("send"); return true; } },
    ];
  }
  private openDd(): Dropdown | null {
    return [this.ddFpl, this.ddDia, this.ddRate].find((d) => d.open) ?? null;
  }
  handle(ev: GduEvent): boolean {
    if (!this.open) return false;
    if (ev.kind === "key" && (ev.key === "FMS_PUSH" || ev.key === "CLR")) {
      // An open list or an identifier being spelled is cancelled first; then the window goes.
      const d = this.openDd();
      if (d) d.open = false;
      else if (this.wptEdit.editing) this.wptEdit.cancel();
      else {
        this.cursor.deactivate();
        this.open = false;
      }
      return true;
    }
    if (ev.kind === "key" && ev.key === "MENU") return true;
    return this.cursor.handle(ev) || (ev.kind === "key" && ev.key === "ENT");
  }

  draw(ctx: Ctx) {
    if (!this.open) return;
    const c = this.c;
    // The request ended (or began) by itself: the cursor leaves the subdued button for the other.
    const cur = this.cursor.current();
    if (cur?.id === "cancel" && c.phase === "idle") this.cursor.goto("send");
    if (cur?.id === "send" && c.phase !== "idle") this.cursor.goto("cancel");
    const x = 726, y = 58, w = 292, h = 678;
    roundRect(ctx, x, y, w, h, 6, "rgba(52,58,66,0.98)", "#8f9aa6", 2);
    text(ctx, "Connext Data Request", x + w / 2, y + 15, "#fff", SIZE.small, "center", 500);
    const sel = (f: string) => this.cursor.is(f);
    const groupBox = (title: string, by: number, bh: number) => {
      roundRect(ctx, x + 10, by, w - 20, bh, 5, "#1c2026", "#7c8792", 1);
      rect(ctx, x + 18, by - 7, title.length * 7 + 8, 12, "rgba(52,58,66,1)");
      text(ctx, title, x + 22, by, "#fff", 12, "left", 500);
    };
    // Coverage.
    groupBox("Coverage", y + 36, 178);
    const L = x + 22, R = x + w - 22;
    const checkRow = (f: "ppos" | "dest" | "fpl" | "wpt", label: string, ry: number) => {
      const on = c[f];
      roundRect(ctx, L, ry - 7, 14, 14, 2, sel(f) ? COL.cyan : "#2a3038", "#9aa4ae", 1);
      if (on) {
        ctx.save();
        ctx.strokeStyle = sel(f) ? "#000" : "#3fd23f";
        ctx.lineWidth = 2.4;
        ctx.beginPath();
        ctx.moveTo(L + 3, ry);
        ctx.lineTo(L + 6, ry + 4);
        ctx.lineTo(L + 12, ry - 5);
        ctx.stroke();
        ctx.restore();
      }
      text(ctx, label, L + 22, ry + 1, "#fff", 13, "left", 500);
    };
    // A value with its unit small (100NM), cyan; inverse under the cursor.
    const value = (f: string, v: string, ry: number, color = COL.cyan) => {
      const unit = /\dNM$/.test(v) ? "NM" : "";
      const num = unit ? v.slice(0, -2) : v;
      const tw = Math.max(30, num.length * 7.6 + (unit ? 15 : 0) + 6);
      if (sel(f)) rect(ctx, R - tw - 1, ry - 9, tw + 3, 18, COL.cyan);
      const col = sel(f) ? "#000" : color;
      if (unit) {
        text(ctx, num, R - 15, ry + 1, col, 14, "right", 500);
        text(ctx, unit, R, ry + 3, col, 10, "right", 500);
      } else text(ctx, v, R, ry + 1, col, 14, "right", 500);
    };
    checkRow("ppos", "Present Position", y + 58);
    checkRow("dest", "Destination", y + 84);
    const d = c.destination();
    text(ctx, d ? d.ident : "____", R, y + 85, "#fff", 14, "right", 500);
    checkRow("fpl", "FPL", y + 110);
    value("fplv", FPL_LABEL(c.fplAhead), y + 110);
    checkRow("wpt", "Waypoint", y + 136);
    if (this.wptEdit.editing) {
      const shown = this.wptEdit.shown().padEnd(6, "_");
      this.wptEdit.draw(ctx, R - shown.length * 9.4, y + 137, 14, 6);
    } else value("wptv", c.wptIdent ?? "_____", y + 136);
    line(ctx, x + 18, y + 158, x + w - 18, y + 158, "#5a646e", 1);
    text(ctx, "Diameter/Route Width", L, y + 184, "#fff", 13, "left", 500);
    value("dia", `${c.diameter}NM`, y + 184);
    // Auto Request.
    groupBox("Auto Request", y + 236, 40);
    text(ctx, "Update Rate", L, y + 257, "#fff", 13, "left", 500);
    value("rate", RATE_LABEL(c.updateRate), y + 257);
    // Manual Request.
    groupBox("Manual Request", y + 298, 82);
    const button = (f: string, label: string, by: number, en: boolean) => {
      const bw = 170, bx = x + w / 2 - bw / 2;
      roundRect(ctx, bx, by - 10, bw, 20, 9, sel(f) ? COL.cyan : "#1c2026", en ? "#c8d0d8" : "#5a646e", 1.2);
      text(ctx, label, x + w / 2, by + 1, sel(f) ? "#000" : en ? "#fff" : "#6c7680", 13, "center", 500);
    };
    button("send", "Send Request", y + 324, c.phase === "idle");
    button("cancel", "Cancel Request", y + 354, c.phase !== "idle");
    // Request Status.
    groupBox("Request Status", y + 402, 190);
    c.statusLines().forEach((l, i) => text(ctx, l, x + w / 2, y + 428 + i * 19, "#fff", 13, "center", 500));
    line(ctx, x + 10, y + h - 64, x + w - 10, y + h - 64, "#5a646e", 1);
    text(ctx, "Press the FMS CRSR knob to", x + w / 2, y + h - 42, "#fff", 13, "center", 500);
    text(ctx, "return to base page", x + w / 2, y + h - 23, "#fff", 13, "center", 500);
    // An open list over its field.
    this.ddFpl.draw(ctx, R - 130, y + 120, 136, 8, 14);
    this.ddDia.draw(ctx, R - 80, y + 194, 86, 9, 14);
    this.ddRate.draw(ctx, R - 80, y + 267, 86, 8, 14);
  }
}

// ---- The Connext Registration window (Figure 6-3, PG p249-250) -------------------------------------
// Access Code: the small knob starts the entry on the first character and spells it, the large knob
// moves character to character, ENT accepts the code and highlights Register; ENT on Register calls
// Garmin over Iridium; the Current Registration box then shows the airframe on file. The FMS knob push
// removes the window.
export class ConnextRegistrationWindow {
  open = false;
  cursor: Cursor;
  private registering = 0; // s left of the registration call
  private codeEdit: IdentEdit;
  constructor(private c: ConnextWx, private app: App) {
    this.codeEdit = new IdentEdit(app.sys, [], "text");
    this.codeEdit.maxLen = 16;
    this.cursor = new Cursor(() => this.fields());
  }
  show() {
    this.open = true;
    this.cursor.activate("code");
  }
  update(dt: number) {
    if (this.registering > 0) {
      this.registering -= dt;
      if (this.registering <= 0) this.c.registered = this.c.accessCode.length >= 4 && this.c.signal() > 0;
    }
  }
  private acceptCode() {
    const e = this.codeEdit;
    if (!e.chars) return;
    this.c.accessCode = e.chars.join("").trim();
    e.cancel();
  }
  fields(): Field[] {
    const e = this.codeEdit;
    return [
      {
        id: "code",
        editing: () => e.editing,
        cancel: () => e.cancel(),
        inner: (d) => {
          if (!e.editing) e.start(this.c.accessCode);
          else e.spin(d);
        },
        outer: (d) => e.step(d),
        ent: () => {
          this.acceptCode();
          return false; // on to Register
        },
        clr: () => {
          if (!e.editing) return false;
          e.cancel();
          return true;
        },
        char: (ch) => {
          if (ch === "BKSP") return true;
          if (!e.editing) e.start("");
          e.type(ch);
          return true;
        },
      },
      {
        id: "register",
        ent: () => {
          if (this.c.accessCode.length && this.registering <= 0) this.registering = 6;
          return true;
        },
      },
    ];
  }
  handle(ev: GduEvent): boolean {
    if (!this.open) return false;
    if (ev.kind === "key" && (ev.key === "FMS_PUSH" || (ev.key === "CLR" && !this.codeEdit.editing))) {
      this.codeEdit.cancel();
      this.cursor.deactivate();
      this.open = false;
      return true;
    }
    if (ev.kind === "key" && ev.key === "MENU") return true;
    return this.cursor.handle(ev) || (ev.kind === "key" && ev.key === "ENT");
  }
  draw(ctx: Ctx) {
    if (!this.open) return;
    const c = this.c;
    const x = 726, y = 58, w = 292, h = 560;
    roundRect(ctx, x, y, w, h, 6, "rgba(52,58,66,0.98)", "#8f9aa6", 2);
    text(ctx, "Connext® Registration", x + w / 2, y + 15, "#fff", SIZE.small, "center", 500);
    const groupBox = (title: string, by: number, bh: number) => {
      roundRect(ctx, x + 10, by, w - 20, bh, 5, "#1c2026", "#7c8792", 1);
      rect(ctx, x + 18, by - 7, title.length * 7 + 8, 12, "rgba(52,58,66,1)");
      text(ctx, title, x + 22, by, "#fff", 12, "left", 500);
    };
    groupBox("Status", y + 38, 34);
    text(ctx, this.registering > 0 ? "Registering..." : c.registered ? "Registered" : "Not Registered", x + w / 2, y + 56, "#fff", 14, "center", 500);
    groupBox("New Registration", y + 92, 92);
    text(ctx, "Access Code", x + 22, y + 110, "#fff", 12, "left", 500);
    const onCode = this.cursor.is("code");
    if (this.codeEdit.editing) {
      const n = Math.max(6, this.codeEdit.chars!.length);
      this.codeEdit.draw(ctx, x + w / 2 - n * 4.6, y + 134, 14, 6);
    } else {
      const code = c.accessCode || "______";
      if (onCode) rect(ctx, x + w / 2 - code.length * 4.5 - 4, y + 124, code.length * 9 + 8, 18, COL.cyan);
      text(ctx, code, x + w / 2, y + 134, onCode ? "#000" : COL.cyan, 14, "center", 500);
    }
    line(ctx, x + 22, y + 146, x + w - 22, y + 146, "#9aa4ae", 1);
    const bw = 110;
    const onReg = this.cursor.is("register");
    roundRect(ctx, x + w / 2 - bw / 2, y + 156, bw, 20, 9, onReg ? COL.cyan : "#1c2026", "#c8d0d8", 1.2);
    text(ctx, "Register", x + w / 2, y + 167, onReg ? "#000" : "#fff", 13, "center", 500);
    groupBox("Current Registration", y + 204, 196);
    const reg = c.registered;
    // The registration on file: this airplane's, and the GSR 56 the Aux - System Status page lists.
    const tail = (this.app.sys.radios as any).flightId ?? "N/A";
    const rows: [string, string][] = [["Airframe", reg ? "DA40 NG" : "N/A"], ["Tail Number", reg ? tail : "N/A"], ["Airframe Serial Number", reg ? "40.N392" : "N/A"], ["Iridium 1 Serial Number", reg ? GSR1_SERIAL : "N/A"]];
    rows.forEach(([k, v], i) => {
      text(ctx, k, x + 22, y + 222 + i * 46, "#fff", 12, "left", 500);
      text(ctx, v, x + w / 2, y + 240 + i * 46, "#fff", 14, "center", 500);
    });
    line(ctx, x + 10, y + h - 54, x + w - 10, y + h - 54, "#5a646e", 1);
    text(ctx, "Press the FMS CRSR knob", x + w / 2, y + h - 36, "#fff", 13, "center", 500);
    text(ctx, "to return to base page", x + w / 2, y + h - 18, "#fff", 13, "center", 500);
  }
}
// The GSR 56's serial number, as Aux - System Status lists it (GSR1).
const GSR1_SERIAL = "2KJ000318";
