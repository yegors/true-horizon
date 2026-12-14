// GFC 700 autopilot and flight director, ESP.
//
// install() replaces the stub AFCS, runs it every frame after the FMS (it reads the FMS's
// guidance), and gives the PFD its status box (ext.drawAfcsStatus) and its other marks
// (ext.drawAfcsOverlays: MAXSPD and ESP's roll limit indicators).
//
// Hooks in sys.ext:
//   espEnabled        ESP on or off (Aux - System Setup 2, "Stability & Protection"); default on.
//   afcsFailures      { ptch, roll, afcs, ptrm } failures an instructor can inject.
//   fmsRollSteering   false makes the AP fly GPS legs from DTK/XTK instead of the FMS's roll steering.
//   afcs              the Afcs object itself (for tests and the instructor).
import type { App } from "../app";
import { Afcs } from "./afcs";
import { drawAfcsStatus, drawEspTicks, drawMaxSpd, drawPitchLimit, drawVsReference } from "./status";
import { ATT, ROLL_NOW, pitchPx } from "../pfd/attitude";
import { ASI } from "../pfd/tapes";

export function install(app: App) {
  const s = app.sys;
  // An airplane without the GFC 700: no flight director, autopilot or ESP; the stub stays, and the
  // PFD's top box has no AFCS modes to show.
  if (s.equipment && !s.equipment.afcs) {
    s.ext.espEnabled = false;
    return;
  }
  const afcs = new Afcs(s);
  s.afcs = afcs;
  s.ext.afcs = afcs;
  if (s.ext.espEnabled === undefined) s.ext.espEnabled = true;
  // A display entering reversionary mode (PG 374: VPTH reverts to PIT).
  let wasRev = false;
  app.updaters.push((dt) => {
    const rev = !!(app.pfd as { reversionary?: boolean } | undefined)?.reversionary || !!(app.mfd as { reversionary?: boolean } | undefined)?.reversionary;
    if (rev && !wasRev) afcs.displayReverted(!!(s.fms as unknown as { vnav?: { vdto?: unknown } }).vnav?.vdto);
    wasRev = rev;
    afcs.update(dt);
  });

  s.ext.drawAfcsStatus = (ctx, now) => {
    void now;
    drawAfcsStatus(ctx, afcs, s.time.sim, afcs.fdPowered()); // GIA 1, essential bus
  };
  // Its other PFD marks. ESP's roll limit indicators go on the roll scale, with the attitude
  // indicator (the PFD's overlays, drawn after it); MAXSPD goes over the airspeed reference box,
  // after the tapes (the end of the PFD's render, which also draws the reversionary MFD).
  const espTicks = (ctx: CanvasRenderingContext2D) => {
    const att = s.sensors.att;
    if (!att.valid || s.ext.pfdDrawsEspTicks) return;
    drawEspTicks(ctx, afcs, { attCx: ATT.cx, attCy: ATT.cy, rollRadius: ROLL_NOW.r, roll: att.roll, scaleTurns: !!s.ext.rollScaleTurns });
  };
  // ESP's Pitch Limit Indicator on the ladder (PG 441); gone with the ladder's declutter in an
  // unusual attitude.
  const pli = (ctx: CanvasRenderingContext2D) => {
    const att = s.sensors.att;
    const limit = afcs.esp.pliPitch;
    if (!att.valid || limit === null || att.pitch > 30 || att.pitch < -20 || Math.abs(att.roll) > 65) return;
    const svt = ROLL_NOW.svt;
    drawPitchLimit(ctx, { attCx: ATT.cx, attCy: ATT.cy, pitch: att.pitch, roll: att.roll, limit, pitchPx: (d) => pitchPx(d, svt) });
  };
  const maxSpd = (ctx: CanvasRenderingContext2D) => {
    if (s.sensors.air.valid) drawMaxSpd(ctx, afcs, s.time.sim, { asiX: ASI.x, asiW: ASI.w });
  };
  // The Vertical Speed Reference above the VSI in VS mode (PG 365, Fig 7-8); not in the unusual-
  // attitude declutter.
  const vsRef = (ctx: CanvasRenderingContext2D) => {
    const unusual = !!(app.pfd as { status?: { unusual?: boolean } } | undefined)?.status?.unusual;
    if (afcs.fdOn && afcs.ver === "VS" && s.sensors.air.valid && !unusual) drawVsReference(ctx, s.refs.selectedVs);
  };
  s.ext.drawAfcsOverlays = (ctx: CanvasRenderingContext2D) => {
    pli(ctx);
    espTicks(ctx);
    maxSpd(ctx);
    vsRef(ctx);
  };
  // ESP's roll limit indicators for a PFD that draws them itself (set ext.pfdDrawsEspTicks).
  s.ext.espRollIndicators = () => afcs.esp.indicators();
  const pfd = app.pfd as any;
  if (pfd && Array.isArray(pfd.overlays)) pfd.overlays.push((ctx: CanvasRenderingContext2D) => {
    pli(ctx);
    espTicks(ctx);
  });
  if (pfd && typeof pfd.render === "function") {
    const render = pfd.render.bind(pfd);
    pfd.render = (ctx: CanvasRenderingContext2D, now: number, host: unknown) => {
      render(ctx, now, host);
      maxSpd(ctx);
      vsRef(ctx);
    };
  }

  // The CDI softkey cycles the source: a manual change, which reverts an active nav mode; the FMS's
  // own switch to the localizer is automatic and keeps GPS steering until the LOC captures.
  const cycle = s.cdi.cycle.bind(s.cdi);
  s.cdi.cycle = () => {
    afcs.manualCdiAt = s.time.sim;
    cycle();
  };
  // The HDG knob's clicks, so the turn goes the way the bug was turned even past 180 degrees.
  const bump = s.refs.bumpHeading.bind(s.refs);
  s.refs.bumpHeading = (delta: number) => {
    afcs.bugClicks += delta;
    bump(delta);
  };
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    // A new start: the CDI back on GPS (a scenario that wants a NAV source sets it after this), and
    // the AFCS as at power-up: FD off, AP off, nothing armed, no flashes, alerts or held switches.
    s.cdi.set("GPS");
    afcs.resetForScenario();
  };
  const prevExtras = s.ext.stateExtras;
  s.ext.stateExtras = () => ({ ...(prevExtras ? prevExtras() : {}), afcsState: afcs.state() });
}
