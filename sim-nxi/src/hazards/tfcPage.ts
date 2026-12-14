// MFD "Map – Traffic Map" (ADS-B, GTX 345R): heading up, own ship a little below centre, two range
// rings, the mode boxes at the top right, the motion box at the bottom right, banners at the
// bottom left; softkeys ADS-B (display on/off), Test, Motion and ALT Mode; FMS push to select a target.
import type { App } from "../app";
import type { MfdPage, GroupName } from "../mfd/mfd";
import type { Level, Softkey } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import { Menu } from "../gdu/menu";
import { COL, Ctx, measure, roundRect, text, poly } from "../gdu/draw";
import { bearing, distance, norm360, DEG } from "../nav/geo";
import type { TrafficSim, AltMode, Tgt } from "./tfcSim";
import { TFC, TFC_RANGES, banner, drawOwnShip, drawRings, drawTargets, geomPoint, ringLabel, testTargets, TfcGeom, altLabel, nonBearing, nonBearingText } from "./tfcDraw";

const OWN = { x: 587, y: 410 }; // [EST, measured]
const OUTER_R = 313;

export class TrafficPage implements MfdPage {
  group: GroupName = "Map";
  name = "Traffic Map";
  rangeIdx = 6; // 6/12 NM
  motion: { mode: "OFF" | "ABS" | "REL"; seconds: number } = { mode: "OFF", seconds: 60 };
  selecting = false;
  selectedId: string | null = null;

  constructor(public app: App, public sim: TrafficSim) {}

  private get sys() {
    return this.app.sys;
  }
  private open(l: Level) {
    this.app.mfd.softkeys.open(l);
  }
  private back() {
    this.app.mfd.softkeys.back();
  }

  softkeys(): Level {
    const s = this.sys;
    const sim = this.sim;
    const eis = () => this.app.mfd.pages.find((p) => p.group === "EIS");
    if (sim.tis)
      // TIS (GTX 335R): Standby/Operate, TNA Mute, ALT Mode [EST positions; the figure shows 9 and 10].
      return [
        { label: "Engine", press: () => { const p = eis(); if (p) this.app.mfd.show(p); }, disabled: () => !eis() },
        null, null, null,
        { label: "Standby", press: () => (sim.tisSel = "STBY"), on: () => !sim.tisOperating() },
        { label: "Operate", press: () => (sim.tisSel = "OPER"), on: () => sim.tisOperating() },
        null, null,
        { label: "TNA Mute", press: () => (sim.tnaMute = !sim.tnaMute), on: () => sim.tnaMute },
        { label: "ALT Mode", press: () => this.open(this.altKeys()) },
        null,
        { label: "Checklist", press: () => s.ext.openChecklist?.(), disabled: () => !s.ext.openChecklist || s.ext.checklistAvailable?.() === false },
      ];
    return [
      { label: "Engine", press: () => { const p = eis(); if (p) this.app.mfd.show(p); }, disabled: () => !eis() },
      null,
      { label: "ADS-B", press: () => (sim.displayOn = !sim.displayOn), on: () => sim.displayOn },
      null,
      null,
      null,
      { label: "Test", press: () => this.test(), on: () => sim.testing() },
      null,
      null,
      { label: "Motion", press: () => this.open(this.motionKeys()) },
      { label: "ALT Mode", press: () => this.open(this.altKeys()) },
      { label: "Checklist", press: () => s.ext.openChecklist?.(), disabled: () => !s.ext.openChecklist || s.ext.checklistAvailable?.() === false },
    ];
  }
  motionKeys(): Level {
    const m = (label: string, mode: "OFF" | "ABS" | "REL"): Softkey => ({ label, press: () => (this.motion.mode = mode), on: () => this.motion.mode === mode });
    return [null, null, null, m("Absolute", "ABS"), m("Relative", "REL"), m("Off", "OFF"), null, { label: "Duration", press: () => this.open(this.durationKeys()) }, null, null, { label: "Back", press: () => this.back() }, null];
  }
  durationKeys(): Level {
    const d = (label: string, sec: number): Softkey => ({ label, press: () => (this.motion.seconds = sec), on: () => this.motion.seconds === sec });
    return [null, null, null, d("30 SEC", 30), d("1 MIN", 60), d("2 MIN", 120), d("5 MIN", 300), null, null, null, { label: "Back", press: () => this.back() }, null];
  }
  altKeys(): Level {
    const a = (label: string, mode: AltMode): Softkey => ({ label, press: () => (this.sim.altMode = mode), on: () => this.sim.altMode === mode });
    return [null, null, null, null, null, a("Above", "ABOVE"), a("Normal", "NORMAL"), a("Below", "BELOW"), a("UNREST", "UNREST"), null, { label: "Back", press: () => this.back() }, null];
  }
  // The test leaves the range alone (the pilot sets it with the joystick, PG p346 step 2); the
  // pattern is scaled to it (testTargets).
  test() {
    if (this.sim.testing()) return;
    this.sim.startTest();
  }
  menu() {
    const sim = this.sim;
    const close = () => (this.app.mfd.menu = null);
    if (sim.tis)
      return new Menu("Page Menu", [
        sim.tisOperating() ? { label: "Standby Mode", action: () => { sim.tisSel = "STBY"; close(); } } : { label: "Operate Mode", action: () => { sim.tisSel = "OPER"; close(); } },
        { label: `'Not Available' Mute ${sim.tnaMute ? "Off" : "On"}`, action: () => { sim.tnaMute = !sim.tnaMute; close(); } },
      ]);
    // The ADS-B page menu (PG pp. 346-349): display on/off, test, altitude modes, motion vectors.
    const act = (fn: () => void) => () => { fn(); close(); };
    return new Menu("Page Menu", [
      { label: sim.displayOn ? "ADS-B Off" : "ADS-B On", action: act(() => (sim.displayOn = !sim.displayOn)) },
      { label: "Test Mode", action: act(() => this.test()) },
      { label: "Above", action: act(() => (sim.altMode = "ABOVE")) },
      { label: "Normal", action: act(() => (sim.altMode = "NORMAL")) },
      { label: "Below", action: act(() => (sim.altMode = "BELOW")) },
      { label: "Unrestricted", action: act(() => (sim.altMode = "UNREST")) },
      { label: "Relative Motion", action: act(() => (this.motion.mode = "REL")) },
      { label: "Absolute Motion", action: act(() => (this.motion.mode = "ABS")) },
      { label: "Motion Vector Off", action: act(() => (this.motion.mode = "OFF")) },
    ]);
  }
  cursorActive() {
    return this.selecting;
  }
  leave() {
    this.selecting = false;
    this.selectedId = null;
  }

  private selectable(): Tgt[] {
    const o = this.sim.own();
    return this.sim
      .shown()
      .filter((t) => distance(o, t) <= TFC_RANGES[this.rangeIdx][1])
      .sort((a, b) => distance(o, a) - distance(o, b));
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob") {
      if (ev.knob === "RANGE") {
        this.rangeIdx = Math.max(0, Math.min(TFC_RANGES.length - 1, this.rangeIdx + ev.delta));
        return true;
      }
      if (this.selecting && (ev.knob === "FMS_OUTER" || ev.knob === "FMS_INNER")) {
        const list = this.selectable();
        if (!list.length) return true;
        let i = list.findIndex((t) => t.id === this.selectedId);
        i = (i + (ev.delta > 0 ? 1 : -1) + list.length) % list.length;
        this.selectedId = list[i].id;
        return true;
      }
      return false;
    }
    if (ev.key === "FMS_PUSH") {
      this.selecting = !this.selecting;
      this.selectedId = this.selecting ? this.selectable()[0]?.id ?? null : null;
      return true;
    }
    if (ev.key === "CLR" && this.selecting) {
      this.selecting = false;
      this.selectedId = null;
      return true;
    }
    return false;
  }

  draw(ctx: Ctx, now: number) {
    const sim = this.sim;
    const o = sim.own();
    const hdgValid = this.sys.sensors.att.headingValid;
    const up = hdgValid ? o.heading : o.track;
    const [inner, outer] = TFC_RANGES[this.rangeIdx];
    const g: TfcGeom = { cx: OWN.x, cy: OWN.y, outerR: OUTER_R, outerNm: outer, upTrue: up, own: { lat: o.lat, lon: o.lon, track: o.track, gs: o.gs } };
    ctx.save();
    ctx.beginPath();
    ctx.rect(151, 55, 873, 683);
    ctx.clip();
    ctx.fillStyle = "#000";
    ctx.fillRect(151, 55, 873, 683);
    const mode = sim.mode();
    // SURF: the airport's runways under the traffic at 1 NM and less.
    if (mode === "SURF" && outer <= 1.0001) this.drawRunways(ctx, g);
    const rings: { r: number; label: [string, string] | null }[] = [{ r: OUTER_R, label: ringLabel(outer) }];
    if (inner) rings.unshift({ r: (OUTER_R * inner) / outer, label: ringLabel(inner) });
    drawRings(ctx, OWN.x, OWN.y, rings);
    let off: Tgt[] = [];
    if (mode === "TEST") off = drawTargets(ctx, g, testTargets(sim, { ...o, heading: up }, outer), { offScale: true, size: 11, font: 18 });
    else if (mode === "AIRB" || mode === "SURF") {
      if (this.selectedId && !sim.shown().some((t) => t.id === this.selectedId)) this.selectedId = this.selectable()[0]?.id ?? null;
      off = drawTargets(ctx, g, sim.shown(), {
        offScale: true,
        size: 11,
        font: 18,
        motion: this.motion.mode === "OFF" ? null : { mode: this.motion.mode, seconds: this.motion.seconds },
        selectedId: this.selecting ? this.selectedId : null,
      });
    }
    drawOwnShip(ctx, OWN.x, OWN.y, 1);
    // TIS reports without bearing: text under own ship (PG Figure 6-70).
    if (mode === "AIRB") nonBearing(sim.shown()).forEach((t, i) => text(ctx, nonBearingText(t), OWN.x, OWN.y + 34 + i * 17, TFC.yellow, 14, "center", 700));
    ctx.restore();

    // Orientation and the north arrow.
    roundRect(ctx, 153, 57, 58, 16, 3, "#000", COL.cyan, 1);
    text(ctx, hdgValid ? "HDG UP" : "TRK UP", 182, 65.5, COL.cyan, 12, "center", 600);
    northArrow(ctx, 172, 95, -up);

    // Mode boxes, top right.
    const boxes = [sim.tis ? sim.tisMode() : `ADS-B: ${mode}`, { NORMAL: "NORMAL", ABOVE: "ABOVE", BELOW: "BELOW", UNREST: "UNRESTRICTED" }[sim.altMode]];
    if (sim.tis && sim.tnaMute) boxes.push("TNA MUTE ON");
    boxes.forEach((b, i) => {
      const y = 57 + i * 19;
      roundRect(ctx, 869, y, 152, 17, 2, "#000", "#cfd3d6", 1);
      text(ctx, b, 945, y + 9, "#fff", 13, "center", 700);
    });

    // Centre banner.
    const tm = sim.tis ? sim.tisMode() : "";
    const centre = sim.tis
      ? tm === "STANDBY" ? ["STANDBY", "#fff"] : tm !== "OPERATING" ? ["TRFC FAIL", TFC.yellow] : mode === "N/A" ? ["UNAVAILABLE", TFC.yellow] : null // PG Table 6-15
      : mode === "TEST" ? ["TEST MODE", "#fff"] : mode === "OFF" ? ["ADS-B TRFC OFF", "#fff"] : mode === "N/A" ? ["ADS-B TRFC N/A", TFC.yellow]
      // PG Tables 6-26, 6-27: the failure, or nothing received from the transponder.
      : mode === "FAIL" ? [sim.failed ? "ADS-B TRFC FAIL" : "NO DATA", TFC.yellow] : null;
    if (centre) {
      const w = measure(ctx, centre[0], 18, 700) + 14;
      roundRect(ctx, OWN.x - w / 2, OWN.y - 196, w, 24, 3, "#000", centre[1], 1.5);
      text(ctx, centre[0], OWN.x, OWN.y - 183.5, centre[1], 18, "center", 700);
    }

    // Motion box, bottom right.
    const mv = this.motion.mode === "OFF" ? "Off" : this.motion.mode;
    const mw = measure(ctx, "Motion: ", 13, 700) + measure(ctx, mv, 13, 700) + 12;
    roundRect(ctx, 1021 - mw, 718, mw, 18, 2, "#000", "#cfd3d6", 1);
    text(ctx, "Motion: ", 1021 - mw + 6, 727.5, "#fff", 13, "left", 700);
    text(ctx, mv, 1015, 727.5, COL.cyan, 13, "right", 700);

    // Bottom left: nothing but the selected target's window. An off-scale TA is its half symbol on
    // the outer ring here, not the TA OFF SCALE banner of the other maps (PG Table 6-28 note).
    let y = 736;
    if (sim.tis && off.length) y -= banner(ctx, 155, y, "TA OFF SCALE") + 3; // TIS: Figure 6-70
    // The selected target's information.
    if (this.selecting && this.selectedId) {
      const t = sim.shown().find((x) => x.id === this.selectedId);
      if (t) this.drawInfo(ctx, t, y, up);
    }
    void now;
  }

  private drawInfo(ctx: Ctx, t: Tgt, bottom: number, up: number) {
    const o = this.sim.own();
    const d = distance(o, t);
    const rel = norm360(bearing(o, t) - up);
    const clock = Math.round(rel / 30) % 12 || 12;
    const rows: [string, string][] = [
      ["ID", t.callsign ?? "-----"],
      ["ALT", t.onGround ? "GND" : `${altLabel(t.relAltFt)} ${t.vsFpm > 500 ? "↑" : t.vsFpm < -500 ? "↓" : ""}`.trim()],
      ["GS", `${t.gs}KT`],
      ["TRK", `${String(Math.round(norm360(t.trackTrue - this.sys.sensors.gps.magVar)) || 360).padStart(3, "0")}°`],
      ["DIS", `${d < 10 ? d.toFixed(1) : Math.round(d)}NM ${clock} O'CLK`],
    ];
    const w = 210, h = rows.length * 17 + 10;
    const x = 155, y = bottom - h - 2;
    roundRect(ctx, x, y, w, h, 4, "rgba(0,0,0,0.92)", "#cfd3d6", 1.2);
    rows.forEach(([k, v], i) => {
      text(ctx, k, x + 8, y + 13 + i * 17, "#fff", 13, "left", 600);
      text(ctx, v, x + w - 8, y + 13 + i * 17, COL.cyan, 13, "right", 600);
    });
  }

  // Runways of the airport we are at (SURF), grey strips with their numbers.
  private drawRunways(ctx: Ctx, g: TfcGeom) {
    const sim = this.sim;
    const pxPerNm = g.outerR / g.outerNm;
    for (const r of sim.sys.sim.runwayList) {
      const mid = { lat: (r.lat[0] + r.lat[1]) / 2, lon: (r.lon[0] + r.lon[1]) / 2 };
      if (distance(g.own, mid) > g.outerNm * 3 + 2) continue;
      const [x0, y0] = geomPoint(g, r.lat[0], r.lon[0]);
      const [x1, y1] = geomPoint(g, r.lat[1], r.lon[1]);
      const len = Math.hypot(x1 - x0, y1 - y0);
      if (len < 2) continue;
      const ux = (x1 - x0) / len, uy = (y1 - y0) / len;
      const hw = Math.max(2, ((r.widthFt / 6076.115) * pxPerNm) / 2);
      poly(ctx, [x0 - uy * hw, y0 + ux * hw, x1 - uy * hw, y1 + ux * hw, x1 + uy * hw, y1 - ux * hw, x0 + uy * hw, y0 - ux * hw], "#b4b8bc", "#6c7075", 1);
      // Centre line dashes.
      ctx.save();
      ctx.setLineDash([8, 8]);
      ctx.strokeStyle = "#ffffff";
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.moveTo(x0 + ux * 14, y0 + uy * 14);
      ctx.lineTo(x1 - ux * 14, y1 - uy * 14);
      ctx.stroke();
      ctx.restore();
      for (const [e, x, y, dx, dy] of [[0, x0, y0, -ux, -uy], [1, x1, y1, ux, uy]] as const) {
        const id = r.ident[e];
        if (!id) continue;
        const lx = x + dx * 14, ly = y + dy * 14;
        const w = measure(ctx, id, 13, 700) + 10;
        roundRect(ctx, lx - w / 2, ly - 9, w, 18, 8, "#1d3f8f", "#fff", 1.2);
        text(ctx, id, lx, ly + 0.5, "#fff", 13, "center", 700);
      }
    }
    void DEG;
  }
}

// A white north arrow with an "N", pointing to true north (rotation in degrees, screen clockwise).
export function northArrow(ctx: Ctx, x: number, y: number, rotDeg: number) {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate((rotDeg * Math.PI) / 180);
  ctx.beginPath();
  ctx.moveTo(0, -15);
  ctx.lineTo(11, 13);
  ctx.lineTo(0, 7);
  ctx.lineTo(-11, 13);
  ctx.closePath();
  ctx.fillStyle = "#e8ecef";
  ctx.fill();
  ctx.strokeStyle = "#333";
  ctx.lineWidth = 1;
  ctx.stroke();
  ctx.rotate((-rotDeg * Math.PI) / 180);
  text(ctx, "N", 0, 2, "#222", 11, "center", 800);
  ctx.restore();
}
