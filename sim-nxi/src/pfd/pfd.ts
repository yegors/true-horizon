// The primary flight display: the instruments over the horizon or synthetic vision, the NAV/COM
// boxes, the navigation status box and the AFCS status row across the top, the bottom bar (ISA,
// OAT, ground speed, transponder, timer, time), the windows in the lower right, and the softkeys.
//
// The same drawing serves the MFD in reversionary mode (both displays then show this format with
// the engine strip on the left): `render(ctx, now, host)` draws on any display.
import { Gdu } from "../gdu/gdu";
import { Level, Softkey } from "../gdu/softkeys";
import { GduEvent } from "../gdu/events";
import { COL, Ctx, line, rect, roundRect, text } from "../gdu/draw";
import { drawComBox, drawNavBox } from "../gdu/bars";
import { ATT, AttitudeView, drawAttitude, drawAttitudeFlag, pxPerDeg, pitchPx } from "./attitude";
import { tapeHorizon, drawAirspeed, drawAltitude, drawVsi, drawVdi, drawMarker, drawMinimumsBox, capText, valueUnit, failX, SelAltStyle, VdiView } from "./tapes";
import { drawHsi, drawBearingInfo, drawHdgReadout, drawCrsReadout, drawDmeWindow, HSI, HSI_ARC, BearingPointer } from "./hsi";
import { drawSoftkeyRow } from "./softbar";
import { drawParts, drawDisBrg, LegGlyph, Part } from "./navstatus";
import { norm360, norm180, bearing as gcBearing, distance } from "../nav/geo";
import { gpsDots } from "../sys/nav";
import { Da40ng } from "../sys/aircraft";
import { MAP_RANGES_NM } from "../sys/settings";
import type { PfdWindow } from "./windows";
import { PageMenu } from "../pfdx/windows/common";
import type { MapView } from "../sys/contracts";

export interface SvtLike {
  enabled(): boolean;
  render(now: number): void;
  overlay(ctx: Ctx, now: number): void;
}

// What the PFD's own systems (pfdx: alerters, boot, markers) decide each frame and the frame shows.
export interface PfdStatus {
  selAltStyle: SelAltStyle;
  selAltFlash: boolean;
  baroFlash: boolean;
  minimums: { label: "BARO" | "COMP"; ft: number; color: string; bugColor: string; boxVisible: boolean; bugVisible: boolean } | null;
  lowAlt: { flash: boolean } | null;
  marker: "O" | "M" | "I" | null;
  gpsLoi: boolean;
  gpsIntegOk: boolean;
  trafficSince: number; // when the TRAFFIC annunciation appeared (ms), for its 5 s flash
  unusual: boolean;
  calibrateAhrs: boolean;
}

export interface RenderHost {
  gl: HTMLCanvasElement;
  svt: SvtLike | null;
  reversionary: boolean;
}

const rad = (d: number) => (d * Math.PI) / 180;

export class Pfd extends Gdu {
  // A window in the lower right (Nearest, Timer/References, Flight plan, Alerts...) and how the knobs reach it.
  window: PfdWindow | null = null;
  // MENU over a window that has no options of its own: the Page Menu reading "No Options" (PG p26).
  noOptions: PageMenu | null = null;
  // Set by pfdx: the SVT renderer on this display's WebGL canvas.
  svt: SvtLike | null = null;
  // Extra layers other modules draw on the PFD (after the instruments, before the windows).
  overlays: ((ctx: Ctx, now: number) => void)[] = [];
  // pfdx fills this every frame.
  status: PfdStatus = {
    selAltStyle: "normal", selAltFlash: false, baroFlash: false, minimums: null, lowAlt: null, marker: null,
    gpsLoi: false, gpsIntegOk: false, trafficSince: 0, unusual: false, calibrateAhrs: false,
  };
  // The engine strip in reversionary mode (the cns module's EIS, via the MFD).
  eisDraw: ((ctx: Ctx, now: number) => void) | null = null;
  // Display power and boot (pfdx/power.ts): seconds since this display was powered.
  poweredS = 1000;
  // The MFD cannot show anything (failed or unpowered): this display reverts automatically.
  autoReversion = false;
  // Softkey actions other modules provide (the transponder): return true when handled.
  xpdrAction: ((a: string) => boolean) | null = null;
  // Map range for the inset and the HSI map, and pan.
  private trafficSeen = false;

  rootSoftkeys(): Level {
    const s = this.sys;
    const k = (label: string, press?: () => void, extra: Partial<Softkey> = {}): Softkey => ({ label, press, ...extra });
    const self = this;
    const alerts: Softkey = {
      get label() {
        const u = s.alerts.unacknowledged();
        return u === "warning" ? "Warning" : u === "caution" ? "Caution" : u === "advisory" ? "Advisory" : u === "message" ? "Message" : "Alerts";
      },
      // A waiting alert is acknowledged (opening the window acknowledges too); otherwise toggle.
      press: () => {
        if (s.alerts.unacknowledged() && this.window?.id === "alerts") s.alerts.acknowledge();
        else this.toggleWindow("alerts");
      },
      selected: () => s.alerts.active.length > 0 || self.window?.id === "alerts",
      flash: () => {
        const u = s.alerts.unacknowledged();
        return u === "warning" ? COL.red : u === "caution" ? COL.yellow : u ? "#dde5e7" : undefined;
      },
    };
    const dimUnusual = () => this.status.unusual;
    return [
      null,
      k("Map/HSI", () => this.open(this.mapHsiKeys()), { disabled: dimUnusual }),
      k("TFC Map", () => {
        const r = s.refs;
        r.mapLayout = r.mapLayout === "TFC" ? "OFF" : "TFC";
        s.ext.tfcInset = r.mapLayout === "TFC";
        s.ext.pfdTfcInset = s.ext.tfcInset;
      }, { on: () => s.refs.mapLayout === "TFC" }),
      k("PFD Opt", () => this.open(this.pfdOptKeys()), { disabled: dimUnusual }),
      {
        get label() {
          return s.fms.guidance.susp ? "SUSP" : "OBS";
        },
        press: () => s.fms.toggleObs(),
        on: () => s.fms.guidance.obs || s.fms.guidance.susp,
        disabled: () => this.status.unusual || s.cdi.source !== "GPS" || !s.fms.guidance.active,
      },
      k("CDI", () => this.cycleCdi()),
      k("ADF/DME", () => this.toggleWindow("adfdme"), { disabled: () => !s.ext.pfdWindows?.adfdme }),
      k("XPDR", () => this.open(this.xpdrKeys())),
      k("Ident", () => this.xpdr("IDENT")),
      k("Tmr/Ref", () => this.toggleWindow("tmr")),
      k("Nearest", () => this.toggleWindow("nrst")),
      alerts,
    ];
  }
  // A sub-level always ends with Back and Alerts.
  private open(level: Level) {
    const out = level.slice(0, 12);
    while (out.length < 12) out.push(null);
    out[10] = out[10] ?? { label: "Back", press: () => this.softkeys.back() };
    out[11] = this.softkeys.root[11];
    this.softkeys.open(out);
  }
  cycleCdi() {
    this.sys.cdi.cycle();
  }

  mapHsiKeys(): Level {
    const s = this.sys;
    const m = s.settings.pfdMap;
    const save = () => s.settings.save();
    return [
      { label: "Layout", press: () => this.open(this.layoutKeys()) },
      { label: "Detail", press: () => { m.declutter = ((m.declutter + 1) % 4) as 0 | 1 | 2 | 3; save(); }, value: () => ["All", "3", "2", "1"][m.declutter] },
      { label: "Traffic", press: () => { m.traffic = !m.traffic; save(); }, on: () => m.traffic },
      // Two on/off keys on the PFD (PG p22 table, p314 "Rel Ter", p7875 "Topo"): topographic or
      // relative terrain, each turning the other off.
      {
        label: "Topo",
        press: () => {
          m.terrain = m.terrain === "TOPO" ? "OFF" : "TOPO";
          m.topo = m.terrain === "TOPO";
          save();
        },
        on: () => m.terrain === "TOPO",
      },
      {
        label: "Rel Ter",
        press: () => {
          m.terrain = m.terrain === "REL" ? "OFF" : "REL";
          m.topo = false;
          save();
        },
        on: () => m.terrain === "REL",
      },
      null, // WX LGND is on the Layout level (PG p22, p251)
      { label: "NEXRAD", press: () => { m.nexrad = !m.nexrad; save(); }, on: () => m.nexrad, disabled: () => !s.ext.weather },
      { label: "METAR", press: () => { m.metar = !m.metar; save(); }, on: () => m.metar, disabled: () => !s.ext.weather },
      { label: "Lightning", press: () => this.open(this.lightningKeys()), disabled: () => !s.ext.weather },
      null,
    ];
  }
  lightningKeys(): Level {
    const m = this.sys.settings.pfdMap;
    const save = () => this.sys.settings.save();
    return [
      { label: "LTNG Off", press: () => { m.lightning = false; save(); }, on: () => !m.lightning },
      { label: "Datalink", press: () => { m.lightning = true; m.lightningSource = "DL"; save(); }, on: () => m.lightning && m.lightningSource !== "WX500" },
      // Stormscope: only when one is fitted (not on this airplane).
      this.sys.ext.stormscope ? { label: "STRMSCP", press: () => { m.lightning = true; m.lightningSource = "WX500"; save(); }, on: () => m.lightning && m.lightningSource === "WX500" } : null,
    ];
  }
  layoutKeys(): Level {
    const s = this.sys;
    const r = this.sys.refs;
    const set = (l: typeof r.mapLayout) => () => {
      r.mapLayout = l;
      this.sys.ext.tfcInset = l === "TFC";
      this.sys.ext.pfdTfcInset = l === "TFC";
      r.save();
    };
    return [
      { label: "Map Off", press: set("OFF"), on: () => r.mapLayout === "OFF" },
      { label: "Inset Map", press: set("INSET"), on: () => r.mapLayout === "INSET" },
      { label: "HSI Map", press: set("HSI"), on: () => r.mapLayout === "HSI" },
      { label: "TFC Map", press: set("TFC"), on: () => r.mapLayout === "TFC" },
      // The weather provider, product icons and ages on the PFD maps (PG p22, p251, p263).
      { label: "WX LGND", press: () => { s.ext.pfdWxLegend = !s.ext.pfdWxLegend; }, on: () => !!s.ext.pfdWxLegend, disabled: () => !s.ext.weather },
    ];
  }
  pfdOptKeys(): Level {
    const s = this.sys;
    const r = s.refs;
    const hasAdf = !!s.ext.pfdWindows?.adfdme;
    const cycleBearing = (i: 0 | 1) => {
      const order: (typeof r.bearing)[0][] = [i === 0 ? "NAV1" : "NAV2", "GPS", ...(hasAdf ? (["ADF"] as const) : []), "OFF"];
      const at = order.indexOf(r.bearing[i]);
      r.bearing[i] = order[(at + 1) % order.length];
      r.save();
    };
    return [
      s.equipment?.svt === false ? null : { label: "SVT", press: () => this.open(this.svtKeys()) },
      null,
      { label: "Wind", press: () => this.open(this.windKeys()) },
      { label: "DME", press: () => { r.dmeWindow = !r.dmeWindow; r.save(); }, on: () => r.dmeWindow, disabled: () => !hasAdf },
      { label: "Bearing 1", press: () => cycleBearing(0) },
      null,
      { label: "Bearing 2", press: () => cycleBearing(1) },
      null,
      { label: "ALT Units", press: () => this.open(this.altUnitKeys()) },
      { label: "STD Baro", press: () => { s.sensors.baroStd = true; this.softkeys.home(); } },
    ];
  }
  svtKeys(): Level {
    const r = this.sys.refs;
    const tog = (f: "svtPathways" | "svtTerrain" | "svtHdgLbl" | "svtAptSign") => () => {
      r[f] = !r[f];
      r.save();
    };
    const needsTerrain = () => !r.svtTerrain;
    return [
      { label: "Pathways", press: tog("svtPathways"), on: () => r.svtPathways, disabled: needsTerrain },
      { label: "Terrain", press: tog("svtTerrain"), on: () => r.svtTerrain },
      { label: "HDG LBL", press: tog("svtHdgLbl"), on: () => r.svtHdgLbl, disabled: needsTerrain },
      { label: "APT Sign", press: tog("svtAptSign"), on: () => r.svtAptSign, disabled: needsTerrain },
    ];
  }
  windKeys(): Level {
    const r = this.sys.refs;
    const opt = (label: string, m: typeof r.windMode): Softkey => ({ label, press: () => { r.windMode = m; r.save(); }, on: () => r.windMode === m });
    return [null, opt("Off", "OFF"), opt("Option 1", "OPTN 1"), opt("Option 2", "OPTN 2"), opt("Option 3", "OPTN 3")];
  }
  altUnitKeys(): Level {
    const r = this.sys.refs;
    return [
      null, null, null, null, null,
      { label: "Meters", press: () => { r.altUnitsMeters = !r.altUnitsMeters; r.save(); }, on: () => r.altUnitsMeters },
      null,
      { label: "IN", press: () => { r.baroUnits = "IN"; r.save(); }, on: () => r.baroUnits === "IN" },
      { label: "HPA", press: () => { r.baroUnits = "HPA"; r.save(); }, on: () => r.baroUnits === "HPA" },
    ];
  }
  xpdrKeys(): Level {
    const r = this.sys.radios;
    const mode = (label: string, m: "STBY" | "ON" | "ALT"): Softkey => ({
      label,
      press: () => this.xpdr("MODE_" + m),
      on: () => (m === "ALT" ? r.xpdrMode === "ALT" || r.xpdrMode === "GND" : r.xpdrMode === m),
    });
    return [
      null, null,
      mode("Standby", "STBY"),
      mode("On", "ON"),
      mode("ALT", "ALT"),
      null,
      { label: "VFR", press: () => this.xpdr("VFR"), on: () => r.xpdrCode === r.vfrCode },
      { label: "Code", press: () => { this.xpdr("CODE"); this.open(this.codeKeys()); } },
      { label: "Ident", press: () => { this.xpdr("IDENT"); this.softkeys.home(); } },
      null,
    ];
  }
  codeKeys(): Level {
    const digit = (d: number): Softkey => ({ label: String(d), press: () => this.xpdr("DIGIT_" + d) });
    return [
      digit(0), digit(1), digit(2), digit(3), digit(4), digit(5), digit(6), digit(7),
      { label: "Ident", press: () => { this.xpdr("IDENT"); this.softkeys.home(); } },
      { label: "BKSP", press: () => this.xpdr("BKSP") },
      { label: "Back", press: () => { this.xpdr("CANCEL"); this.softkeys.back(); } },
    ];
  }
  // Transponder actions: pfdx/xpdr.ts (or the cns module) does the work.
  xpdr(action: string) {
    if (this.xpdrAction?.(action)) return;
    const r = this.sys.radios;
    if (action === "IDENT" && r.xpdrMode !== "STBY") r.identUntil = performance.now() + 18000;
  }

  toggleWindow(id: string) {
    if (this.window?.id === id) {
      this.closeWindow();
      return;
    }
    this.openWindow(id);
  }
  openWindow(id: string) {
    const make = this.sys.ext.pfdWindows?.[id];
    if (!make) return;
    this.window?.close?.();
    this.window = make(this);
    if (id === "alerts") this.sys.alerts.acknowledge();
  }
  closeWindow() {
    this.window?.close?.();
    this.window = null;
    this.noOptions = null;
  }

  handle(ev: GduEvent): boolean {
    const s = this.sys;
    if (this.noOptions) {
      const r = this.noOptions.handle(ev);
      if (r === "close") this.noOptions = null;
      if (r) return true;
    }
    // Windows are removed in the unusual-attitude declutter (the Alerts window stays).
    if (this.window && (!this.status.unusual || this.window.id === "alerts") && this.window.handle(ev)) return true;
    if (ev.kind === "knob") {
      switch (ev.knob) {
        case "RANGE": {
          const m = s.settings.pfdMap;
          m.rangeIndex = Math.max(0, Math.min(MAP_RANGES_NM.length - 1, m.rangeIndex + ev.delta));
          s.settings.save();
          return true;
        }
      }
      return false;
    }
    switch (ev.key) {
      case "MENU":
        // MENU with nothing open: the PFD Setup Menu.
        if (!this.window) this.openWindow("menu");
        else if (this.window.id === "menu") this.closeWindow();
        else this.noOptions = new PageMenu([]);
        return true;
      case "CLR":
        if (this.window) {
          this.closeWindow();
          return true;
        }
        return false;
      case "FPL":
        this.toggleWindow("fpl");
        return true;
      case "PROC": {
        const open = s.ext.procKey as ((d: "PFD" | "MFD") => void) | undefined;
        if (open && !s.ext.pfdWindows?.proc) open("PFD");
        else this.toggleWindow("proc");
        return true;
      }
      case "DIRECT":
        this.toggleWindow("direct");
        return true;
    }
    return false;
  }

  // ---- Power and drawing ----------------------------------------------------------------------
  // The PFD is on the essential bus: it runs on the battery master alone. [EST]
  override event(ev: GduEvent): boolean {
    if (!this.sys.power.on || this.failed || this.poweredS < 8) return false;
    return this.route(ev);
  }
  // The PFD's handling of a bezel event, from its own bezel or the MFD's in reversionary.
  route(ev: GduEvent): boolean {
    if (ev.kind === "key" && ev.key.startsWith("SK")) {
      (this as any).lastSoftkeyAt = performance.now();
      if (this.handle(ev)) return true;
      this.pressSoftkey(Number(ev.key.slice(2)) - 1);
      return true;
    }
    return this.handle(ev);
  }
  // PG p87-88: in the unusual-attitude declutter the softkeys of what is removed are disabled: the
  // PFD maps (Map/HSI, TFC Map), PFD Opt, OBS, the References and Nearest windows.
  static readonly UNUSUAL_OFF = new Set([1, 2, 3, 4, 9, 10]);
  unusualDisabled(i: number): boolean {
    return this.status.unusual && this.softkeys.stack.length === 0 && Pfd.UNUSUAL_OFF.has(i);
  }
  pressSoftkey(i: number) {
    if (this.unusualDisabled(i)) return;
    this.softkeys.press(i);
  }
  override draw(now: number) {
    const ctx = this.ctx;
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    if (!this.sys.power.on || this.failed) {
      ctx.fillStyle = "#000";
      ctx.fillRect(0, 0, 1024, 768);
      this.gl.style.visibility = "hidden";
      return;
    }
    if (this.softkeys.stack.length && now - ((this as any).lastSoftkeyAt ?? 0) > 45000) this.softkeys.home();
    ctx.clearRect(0, 0, 1024, 768);
    if (this.poweredS < 8) {
      this.drawSplash(ctx, this.poweredS);
    } else this.render(ctx, now, { gl: this.gl, svt: this.svt, reversionary: this.reversionary || this.autoReversion });
    if (this.brightness < 1) {
      ctx.fillStyle = `rgba(0,0,0,${(1 - this.brightness) * 0.85})`;
      ctx.fillRect(0, 0, 1024, 768);
    }
  }
  drawScreen(ctx: Ctx, now: number) {
    this.render(ctx, now, { gl: this.gl, svt: this.svt, reversionary: this.reversionary || this.autoReversion });
  }
  // Power-up splash: black, then the system name, before the flight instruments come up.
  drawSplash(ctx: Ctx, t: number) {
    ctx.fillStyle = "#000";
    ctx.fillRect(0, 0, 1024, 768);
    this.gl.style.visibility = "hidden";
    if (t < 1.2) return;
    text(ctx, "G1000 NXi", 512, 360, "#fff", 44, "center", 500);
    text(ctx, "DA40 NG", 512, 410, "#8a9094", 20, "center", 400);
  }

  render(ctx: Ctx, now: number, host: RenderHost) {
    const s = this.sys;
    const sen = s.sensors;
    const att = sen.att, air = sen.air, gps = sen.gps;
    const st = this.status;
    const rev = host.reversionary;
    const unusual = st.unusual;
    const svtOn = !!host.svt && att.valid && host.svt.enabled();
    host.gl.style.visibility = svtOn ? "visible" : "hidden";
    if (svtOn) host.svt!.render(now);

    // ---- Attitude --------------------------------------------------------------------------
    const fdOn = s.afcs.fdCommand && s.afcs.ann.fdOn !== false;
    const fpa = gps.gs > 30 && (gps.valid || this.drMode()) ? Math.atan2(air.vs / 60, gps.gs * 1.6878) / (Math.PI / 180) : null;
    const av: AttitudeView = {
      valid: att.valid,
      pitch: att.pitch,
      roll: att.roll,
      slip: att.slip,
      svt: svtOn,
      fd: fdOn ? s.afcs.fdCommand : null,
      unusual,
      headingMag: this.toDisplayAngle()(att.heading),
      trackMag: this.toDisplayAngle()(gps.trackMag),
      showHorizonHeadings: s.refs.svtHdgLbl,
      fpm: svtOn && fpa !== null ? { fpa, drift: norm180(gps.trackMag - att.heading) } : null,
      afterBackground: svtOn ? () => host.svt!.overlay(ctx, now) : undefined,
    };
    if (att.valid) drawAttitude(ctx, av);
    else drawAttitudeFlag(ctx, att.aligning, sen.onGround);
    if (st.calibrateAhrs && att.valid) {
      rect(ctx, 300, 215, 320, 24, COL.yellow);
      capText(ctx, "CALIBRATE AHRS/MAG", 460, 227, "#000", 19, "center", 600);
    }
    for (const o of this.overlays) o(ctx, now);

    // ---- Tapes ------------------------------------------------------------------------------
    tapeHorizon.v = att.valid ? { cx: ATT.cx, cy: ATT.cy, hy: pitchPx(att.pitch, svtOn), roll: att.roll, svt: svtOn } : null;
    const ap = Da40ng;
    const afcs = s.afcs.ann;
    const flc = afcs.verticalActive === "FLC" && !unusual;
    drawAirspeed(ctx, {
      valid: air.valid,
      ias: air.ias,
      tas: air.tas,
      tasValid: air.valid,
      trend: air.iasTrend,
      vs0: ap.vs0,
      vs1: ap.vs1,
      vfe: ap.vfeLdg,
      vno: ap.vno,
      vne: ap.vne,
      bugs: s.refs.vspeeds.filter((v) => v.on).map((v) => ({ letter: v.letter, kt: v.kt })),
      selected: flc ? s.refs.selectedIas : null,
      overspeed: air.valid && air.ias >= ap.vne,
      showTas: !unusual,
    });
    const mins = st.minimums;
    drawAltitude(
      ctx,
      {
        valid: air.valid,
        alt: air.alt,
        trend: air.altTrend,
        selected: s.refs.selectedAltitude,
        selStyle: st.selAltStyle,
        selFlash: st.selAltFlash,
        showSelected: !unusual,
        baro: sen.baro,
        baroUnits: s.refs.baroUnits,
        std: sen.baroStd,
        baroFlash: st.baroFlash,
        showBaro: !unusual,
        minimums: mins && mins.bugVisible ? { ft: mins.ft, color: mins.bugColor } : null,
        meters: s.refs.altUnitsMeters,
      },
      now,
    );
    if (mins && mins.boxVisible && !unusual) drawMinimumsBox(ctx, mins.label, mins.ft, mins.color);
    const vdi = this.verticalDeviation();
    if (vdi && !unusual) drawVdi(ctx, vdi);
    if (st.marker) drawMarker(ctx, st.marker);
    const g = s.fms.guidance;
    // The VNV target altitude, the RVSI and the VDI: shown from "TOD within 1 minute" until the FMS
    // removes them (Table 2-3 rules live in the FMS, which sets vnav.displayed).
    const vnavShown = this.vnavDisplayed();
    drawVsi(ctx, {
      valid: air.valid,
      vs: air.vs,
      selected: afcs.verticalActive === "VS" ? s.refs.selectedVs : null,
      required: vnavShown && !unusual ? g.vnav!.requiredVs : null,
    });
    // VNV target altitude, magenta, beside the selected altitude box.
    if (vnavShown && !unusual && g.vnav) {
      roundRect(ctx, 810, 85, 62, 26, [0, 6, 6, 0] as any, "#1b1f22");
      valueUnit(ctx, [[String(Math.round(g.vnav.targetAlt)), COL.magenta, 20], ["FT", COL.magenta, 14]], 868, 104, "right");
    }

    // ---- HSI --------------------------------------------------------------------------------
    // The bottom data bar runs the full width; the compass card overlaps it.
    // Native figures (p114, p90): the bar is cut away under the compass card, so the card shows the
    // ground (or terrain) through its translucent face down to its bottom edge.
    ctx.save();
    if (!(s.refs.mapLayout === "HSI" && !unusual)) {
      ctx.beginPath();
      ctx.rect(0, 0, 1024, 768);
      ctx.arc(HSI.cx, HSI.cy, HSI.r + 1, 0, Math.PI * 2);
      ctx.clip("evenodd");
    }
    rect(ctx, rev ? 152 : 0, 686, rev ? 872 : 1024, 55, "#2a3436");
    ctx.restore();
    this.drawHsiArea(ctx, now, unusual, rev);

    // ---- Top: NAV/COM boxes, navigation status, AFCS row ---------------------------------------
    drawNavBox(ctx, { radios: s.radios, navSourceIndex: s.cdi.source === "NAV1" ? 0 : s.cdi.source === "NAV2" ? 1 : null, navIdents: s.nav.rx.map((r) => r.ident), now, comReceive: [s.radios.com[0].receiving, s.radios.com[1].receiving] });
    drawComBox(ctx, { radios: s.radios, navSourceIndex: null, navIdents: [], now, comReceive: [s.radios.com[0].receiving, s.radios.com[1].receiving] });
    const station = (s.ext.comStationName as (() => string | null) | undefined)?.();
    if (station) {
      roundRect(ctx, 775, 57, 248, 24, [0, 0, 6, 6] as any, "#2a3436");
      capText(ctx, station, 899, 69, COL.green, 20, "center");
    }
    this.drawNavStatus(ctx, now);
    this.drawAfcsRow(ctx, now, unusual);

    // ---- Annunciations ----------------------------------------------------------------------
    this.drawHazardAnnunciations(ctx, now, unusual);
    if (st.lowAlt && (!st.lowAlt.flash || Math.floor(now / 500) % 2 === 0)) {
      roundRect(ctx, 616, 86, 84, 24, 4, COL.yellow);
      capText(ctx, "LOW ALT", 658, 98, "#000", 19, "center", 600);
    }

    // ---- Bottom ------------------------------------------------------------------------------
    this.drawBottomBar(ctx, now, unusual, rev);
    if (!unusual) this.drawWind(ctx, rev);
    if (!unusual) this.drawMapArea(ctx, now, rev);
    if (rev) this.drawEis(ctx, now);
    if (this.window && (!unusual || this.window.id === "alerts")) this.window.draw(ctx, now);
    if (this.window && this.noOptions && !unusual) this.noOptions.draw(ctx);
    this.drawAnnunciationWindow(ctx, now);
    drawSoftkeyRow(ctx, this.softkeys, now, (i) => this.unusualDisabled(i));
  }

  drawEis(ctx: Ctx, now: number) {
    ctx.fillStyle = "#000";
    ctx.fillRect(0, 56, 152, 685);
    line(ctx, 152, 56, 152, 741, "#3a4246", 2);
    this.eisDraw?.(ctx, now);
  }

  // Dead reckoning as the system flies it: the sensors' estimated position, used only while the FMS
  // is in the enroute or oceanic phase (PG p243). Elsewhere a lost GPS is simply no position: no DR
  // annunciation and nothing amber.
  drMode(): boolean {
    return this.sys.sensors.gps.dr && (this.sys.ext.fmsDrNav ?? true) !== false;
  }

  vnavDisplayed(): boolean {
    const s = this.sys;
    const v = s.fms.guidance.vnav as (import("../sys/contracts").VnavGuidance & { displayed?: boolean }) | null;
    return !!v && !!v.displayed && s.cdi.source === "GPS" && !s.fms.guidance.obs;
  }
  // The vertical deviation indicator: glideslope (green) on an ILS selected on the CDI, glidepath
  // (magenta) on an SBAS approach from the FAF, the VNV chevron on a descent.
  verticalDeviation(): VdiView | null {
    const s = this.sys;
    const g = s.fms.guidance;
    if (s.cdi.source !== "GPS") {
      const rx = s.nav.rx[s.cdi.source === "NAV1" ? 0 : 1];
      if (!rx.isLoc || !rx.tuned) return null;
      const hasGs = (rx.tuned as any).gs_lat !== undefined;
      if (!hasGs) return { kind: "GS", dots: 0, valid: false, color: COL.green };
      return { kind: "GS", dots: rx.gsDev, valid: rx.gsValid, color: COL.green };
    }
    if (g.glidepath) {
      // LNAV/VNAV past the FAF: the limit lines, and both amber beyond them (PG p55, Fig 2-11).
      const lim = g.glidepath.limitDots ?? null;
      const amber = lim !== null && g.glidepath.valid && Math.abs(g.glidepath.devFt) > 75;
      return { kind: "GP", dots: g.glidepath.dots, valid: g.glidepath.valid, color: COL.magenta, limitLinesDots: lim, amber };
    }
    if (g.vnav && this.vnavDisplayed()) {
      return { kind: "VNV", dots: Math.max(-2.4, Math.min(2.4, -g.vnav.vdevFt / 125)), valid: true, color: COL.magenta };
    }
    return null;
  }

  // Magnetic angles as the display shows them: true when the NAV Angle setting is True.
  toDisplayAngle(): (mag: number) => number {
    const s = this.sys;
    if (s.settings.sys.units.navAngle !== "TRUE") return (d) => d;
    const v = s.sensors.gps.magVar;
    return (d) => norm360(d + v) || 360;
  }

  // ---- HSI area ---------------------------------------------------------------------------------
  bearingPointers(): (BearingPointer | null)[] {
    const s = this.sys;
    const g = s.fms.guidance;
    const gps = s.sensors.gps;
    const dr = this.drMode();
    return s.refs.bearing.map((b): BearingPointer | null => {
      if (b === "OFF") return null;
      if (b === "GPS") {
        if (!g.active || !g.to || (!gps.valid && !dr)) return { source: "GPS", bearing: 0, ident: "", dist: null, valid: false };
        return { source: "GPS", bearing: g.brg, ident: g.toIdent ?? "", dist: g.dis < 100 ? g.dis.toFixed(1) : String(Math.round(g.dis)), valid: true, amber: dr };
      }
      if (b === "NAV1" || b === "NAV2") {
        const i = b === "NAV1" ? 0 : 1;
        const rx = s.nav.rx[i];
        // A localizer on the source NAV removes the pointer.
        if (!rx.tuned || rx.isLoc) return { source: b, bearing: 0, ident: "", dist: null, valid: false };
        const ident = rx.ident ?? s.radios.nav[i].active.toFixed(2);
        const dme = rx.dmeNm;
        return { source: b, bearing: rx.bearingTo, ident, dist: dme != null ? (dme < 100 ? dme.toFixed(1) : String(Math.round(dme))) : null, valid: true };
      }
      if (b === "ADF") {
        const adf = s.ext.adfBearing as (() => number | null) | undefined;
        const brg = adf?.();
        const kHz = s.radios.adfActive;
        if (brg == null) return { source: "ADF", bearing: 0, ident: "", dist: null, valid: false };
        return { source: "ADF", bearing: brg, ident: kHz.toFixed(1), dist: null, valid: true };
      }
      return null;
    });
  }

  drawHsiArea(ctx: Ctx, now: number, unusual: boolean, rev: boolean) {
    const s = this.sys;
    const sen = s.sensors;
    const g = s.fms.guidance;
    const src = s.cdi.source;
    const gps = sen.gps;
    let course: number, deviation: number, toFrom: "TO" | "FROM" | null, label: string, color: string;
    let phase: string | undefined, phaseColor: string | undefined, xtk: number | null = null, isLoc = false;
    if (src === "GPS") {
      course = g.obs ? s.refs.gpsObsCourse : g.active ? g.dtk : s.refs.gpsObsCourse;
      // Dead reckoning keeps the deviation bar for its first 20 minutes (PG p243).
      deviation = g.active && (gps.valid || sen.drDeviation()) ? gpsDots(g.xtk, g.fullScaleNm) * 1 : NaN;
      // gpsDots gives + when right of course -> course to the left; the HSI wants + = course right.
      deviation = isNaN(deviation) ? NaN : -deviation * -1;
      toFrom = g.active && (gps.valid || this.drMode()) ? g.toFrom : null;
      label = "GPS";
      color = COL.magenta;
      const cdiSetting = s.settings.sys.gpsCdi;
      phase = g.phase;
      // PG p62: a System CDI setting smaller than the phase's automatic scale (enroute, oceanic,
      // terminal) replaces the phase annunciation.
      const autoNm = g.phase === "OCN" ? 4 : g.phase === "ENR" ? 2 : g.phase === "TERM" ? 1 : null;
      if (cdiSetting !== "AUTO" && autoNm !== null && parseFloat(cdiSetting) < autoNm) phase = cdiSetting;
      phaseColor = this.drMode() || !gps.valid ? COL.yellow : COL.magenta;
      if (g.active && gps.valid && Math.abs(g.xtk) > g.fullScaleNm) xtk = g.xtk;
    } else {
      const i = src === "NAV1" ? 0 : 1;
      const rx = s.nav.rx[i];
      course = s.refs.selectedCourse[i];
      deviation = rx.valid ? rx.deviation : NaN;
      toFrom = rx.valid ? rx.toFrom : null;
      isLoc = rx.isLoc;
      label = (rx.isLoc ? "LOC" : "VOR") + (i + 1);
      color = COL.green;
    }
    // Aux - System Setup 1 NAV Angle True (PG p58): every angle the PFD shows is referenced to
    // true north (the references stay magnetic underneath; the display adds the variation).
    const T = this.toDisplayAngle();
    course = T(course);
    const bearings = this.bearingPointers().map((b) => (b ? { ...b, bearing: T(b.bearing) } : b));
    const arc = s.refs.mapLayout === "HSI" && !unusual;
    drawHsi(ctx, {
      valid: sen.att.valid || sen.att.aligning,
      heading: T(sen.att.heading),
      headingValid: sen.att.headingValid,
      trueSuffix: s.settings.sys.units.navAngle === "TRUE",
      selectedHeading: T(s.refs.selectedHeading),
      track: T(gps.trackMag),
      trackValid: (gps.valid || this.drMode()) && gps.gs > 2,
      trackAmber: this.drMode(),
      turnRate: sen.att.turnRate,
      course,
      courseColor: color,
      doubleLine: src === "NAV2",
      source: label,
      phase: src === "GPS" ? phase : undefined,
      phaseColor,
      // Dead reckoning keeps the deviation for its first 20 minutes, then removes it (PG p243).
      deviation: src === "GPS" && this.drMode() && !this.sys.sensors.drDeviation() ? NaN : deviation,
      toFrom,
      isLoc,
      xtk,
      bearings,
      obs: src === "GPS" && g.obs,
      susp: src === "GPS" && g.susp,
      dr: this.drMode(),
      headingLeg: src === "GPS" && g.headingLeg !== null,
      arc,
      drawMap: arc ? (clip) => this.drawHsiMap(ctx, now, clip) : undefined,
    });
    if (!unusual) {
      const trueSfx = s.settings.sys.units.navAngle === "TRUE";
      if (now < (s.ext.hdgShownUntil ?? 0)) drawHdgReadout(ctx, T(s.refs.selectedHeading), trueSfx, arc);
      if (now < (s.ext.crsShownUntil ?? 0)) {
        // PG p57: CRS (green) on VOR/LOC, CRS magenta on GPS with OBS, otherwise the GPS DTK.
        if (src !== "GPS") drawCrsReadout(ctx, "CRS", course, COL.green, trueSfx);
        else if (g.obs) drawCrsReadout(ctx, "CRS", course, COL.magenta, trueSfx);
        else if (g.active) drawCrsReadout(ctx, "DTK", course, COL.magenta, trueSfx);
      }
      if (s.refs.dmeWindow) {
        const dme = s.ext.dmeReadout as (() => { mode: string; freq: string; nm: number | null }) | undefined;
        const d = dme?.();
        const mode = d?.mode ?? s.radios.dmeMode;
        const mhz = d?.freq ?? (s.radios.dmeMode === "HOLD" ? (s.radios.dmeHoldMhz ?? 0) : s.radios.nav[s.radios.dmeMode === "NAV2" ? 1 : 0].active).toFixed(2);
        let nm = d ? d.nm : null;
        if (!d) {
          const rx = s.nav.rx[s.radios.dmeMode === "NAV2" ? 1 : 0];
          nm = rx.dmeNm;
        }
        drawDmeWindow(ctx, mode, mhz, nm == null ? null : nm.toFixed(1), arc);
      }
    }
    // Bearing information windows stay through the declutter.
    drawBearingInfo(ctx, bearings[0], 0);
    drawBearingInfo(ctx, bearings[1], 1);
    // GPS LOI / GPS INTEG OK, right of the HSI.
    if (this.status.gpsLoi) {
      roundRect(ctx, 614, 497, 84, 22, 4, COL.yellow);
      capText(ctx, "GPS LOI", 656, 508, "#000", 18, "center", 600);
    } else if (this.status.gpsIntegOk) {
      roundRect(ctx, 590, 497, 110, 22, 4, "#1b1f22");
      capText(ctx, "GPS INTEG OK", 645, 508, "#fff", 16, "center", 500);
    }
    void rev;
  }

  // The HSI Map: the renderer draws inside the arc (clipped by the caller).
  drawHsiMap(ctx: Ctx, now: number, clip: () => void) {
    const s = this.sys;
    const sen = s.sensors;
    const m = s.settings.pfdMap;
    const map = s.ext.map;
    void clip;
    if (!map || !(sen.gps.valid || this.drMode())) return;
    const r = HSI_ARC.r;
    const rangeNm = MAP_RANGES_NM[Math.max(0, Math.min(MAP_RANGES_NM.length - 1, m.rangeIndex))];
    const view: MapView = {
      center: { lat: sen.gps.lat, lon: sen.gps.lon },
      aircraft: { lat: sen.gps.lat, lon: sen.gps.lon, trackTrue: sen.gps.track, headingTrue: norm360(sen.att.heading + sen.gps.magVar) },
      orientation: "HDG_UP",
      rangeNm,
      rect: { x: HSI_ARC.cx - r, y: HSI_ARC.cy - r, w: 2 * r, h: 686 - (HSI_ARC.cy - r) },
      anchor: { x: 0.5, y: r / (686 - (HSI_ARC.cy - r)) },
      shape: "hsi-arc",
      owner: "PFD_HSI",
      ...(s.ext.trafficInsetWanted?.() && !m.traffic ? { layers: { traffic: true } } : {}),
    };
    map.draw(ctx, view, now);
  }

  insetShown(): boolean {
    const s = this.sys;
    const l = s.refs.mapLayout;
    return l === "INSET" || l === "TFC" || (l === "OFF" && !!s.ext.trafficInsetWanted?.());
  }
  // The inset map (lower left; lower right in reversionary) or the traffic inset.
  drawMapArea(ctx: Ctx, now: number, rev: boolean) {
    const s = this.sys;
    const layout = s.refs.mapLayout;
    // A traffic advisory: on the inset map when it is shown (traffic turned on for it), otherwise the
    // Traffic Map comes up in its place (PG p343).
    const tfcWanted = !!s.ext.trafficInsetWanted?.();
    const forced = tfcWanted && (layout === "OFF" || (layout === "INSET" && !s.settings.pfdMap.traffic));
    if (layout !== "INSET" && layout !== "TFC" && !forced) return;
    const tfcMap = layout === "TFC" || (forced && layout === "OFF");
    const sen = s.sensors;
    const x = rev ? 782 : 0, y = 483, w = 242, h = 229;
    ctx.save();
    ctx.beginPath();
    ctx.rect(x, y, w, h);
    ctx.fillStyle = "#000";
    ctx.fill();
    ctx.clip();
    const m = s.settings.pfdMap;
    const rangeNm = MAP_RANGES_NM[Math.max(0, Math.min(MAP_RANGES_NM.length - 1, m.rangeIndex))];
    const map = s.ext.map;
    const orient = m.orientation === "NORTH UP" ? "NORTH_UP" : m.orientation === "HDG UP" ? "HDG_UP" : "TRACK_UP";
    if (map && (sen.gps.valid || this.drMode())) {
      const view: MapView = {
        center: { lat: sen.gps.lat, lon: sen.gps.lon },
        aircraft: { lat: sen.gps.lat, lon: sen.gps.lon, trackTrue: sen.gps.track, headingTrue: norm360(sen.att.heading + sen.gps.magVar) },
        orientation: tfcMap ? "HDG_UP" : orient,
        rangeNm,
        rect: { x, y, w, h },
        anchor: { x: 0.5, y: 0.5 },
        shape: "rect",
        owner: tfcMap ? ("PFD_TFC" as any) : "PFD_INSET",
        ...(forced ? { layers: { traffic: true } } : {}),
      };
      map.draw(ctx, view, now);
    } else if (!map) {
      capText(ctx, "MAP", x + w / 2, y + h / 2, "#666", 18, "center");
    }
    ctx.restore();
    ctx.strokeStyle = "#8a9094";
    ctx.lineWidth = 1;
    ctx.strokeRect(x + 0.5, y + 0.5, w - 1, h - 1);
  }

  // ---- Top-centre box ----------------------------------------------------------------------------
  drawNavStatus(ctx: Ctx, now: number) {
    const s = this.sys;
    const g = s.fms.guidance;
    const gps = s.sensors.gps;
    const x = 258, w = 508;
    ctx.beginPath();
    ctx.roundRect(x, 0, w, 55, [0, 0, 7, 7]);
    ctx.fillStyle = "#2b363b";
    ctx.fill();
    line(ctx, x, 27.5, x + w, 27.5, "#56606a", 1);
    line(ctx, 538.5, 0, 538.5, 27, "#56606a", 1);
    // The left field draws ext.navStatusLeft itself (the FMS's own painter stands down).
    s.ext.pfdDrawsNavStatusLeft = true;
    const trueSfx = s.settings.sys.units.navAngle === "TRUE";
    // Dead reckoning: distance and bearing turn amber, the active leg stays magenta (PG Fig 5-84).
    const amber = this.drMode();
    const mag = COL.magenta;
    const left = s.ext.navStatusLeft?.(now) as { text: string; flash: boolean } | null | undefined;
    if (left) {
      // A flight plan annunciation (turn advisories, "Arriving at waypoint") replaces the leg.
      if (!left.flash || Math.floor(now / 500) % 2 === 0) capText(ctx, left.text, 400, 14, "#fff", 19, "center", 500);
    } else if (g.active && g.toIdent) {
      const plan = s.fms.plan();
      const f = s.fms as any;
      const sfx = (idx: number) => {
        const l = plan.legs[idx];
        if (!l) return "";
        return l.isFaf ? " faf" : l.isMap ? " map" : l.isMissed && l.isHold ? " mahp" : "";
      };
      const T = (t: string, size = 20): Part => ({ text: t, size, color: mag });
      const G = (gl: LegGlyph): Part => ({ glyph: gl, color: mag });
      const to = [T(g.toIdent), ...(sfx(plan.activeIndex) ? [T(sfx(plan.activeIndex), 16)] : [])];
      const from = g.fromIdent ? [T(g.fromIdent), ...(sfx(plan.fromIndex) ? [T(sfx(plan.fromIndex), 16)] : [])] : [];
      const pt: string = f.active?.pt ?? plan.legs[plan.activeIndex]?.kind ?? "";
      const turn: string | undefined = f.active?.turn;
      let parts: Part[];
      if (g.obs) {
        parts = [T("obs ", 19), T(`${String(Math.round(this.toDisplayAngle()(s.refs.gpsObsCourse)) % 360 || 360).padStart(3, "0")}°${trueSfx ? "T" : ""}`), G("leg"), ...to];
      } else if (g.directTo) {
        parts = [G("direct"), ...to];
      } else if (f.vtf && !f.missedActive) {
        parts = [G("vtf"), ...to];
      } else if (pt === "HM" || pt === "HA" || pt === "HF") {
        parts = [...from, G(turn === "L" ? "holdL" : "holdR"), ...to];
      } else if (pt === "PI") {
        parts = [...from, G(turn === "L" ? "ptL" : "ptR"), ...to];
      } else if (pt === "RF" || pt === "AF") {
        parts = [...from, G(turn === "L" ? "arcL" : "arcR"), ...to];
      } else if (!g.fromIdent) {
        parts = [G("direct"), ...to];
      } else parts = [...from, G("leg"), ...to];
      drawParts(ctx, parts, 400, 14, 272);
    }
    const valid = g.active && !!g.toIdent && (gps.valid || this.drMode());
    // Messages in the right field: "TOD within 1 minute"...
    const msg = s.ext.navStatusText?.(now) ?? null;
    drawDisBrg(ctx, valid, g.dis, this.toDisplayAngle()(g.brg), amber, trueSfx, msg);
  }

  drawAfcsRow(ctx: Ctx, now: number, unusual: boolean) {
    line(ctx, 381.5, 28, 381.5, 55, "#56606a", 1);
    line(ctx, 497.5, 28, 497.5, 55, "#56606a", 1);
    if (unusual) return;
    const draw = this.sys.ext.drawAfcsStatus;
    if (draw) {
      ctx.save();
      ctx.beginPath();
      ctx.rect(258, 28, 508, 27);
      ctx.clip();
      draw(ctx, now);
      ctx.restore();
      return;
    }
    // Without the AFCS module: the modes as the stub reports them.
    const a = this.sys.afcs.ann;
    if (!a.fdOn && a.apState === "off") return;
    capText(ctx, a.lateralArmed, 268, 41, "#fff", 17);
    capText(ctx, a.lateralActive, 375, 41, COL.green, 26, "right");
    if (a.apState === "on") capText(ctx, "AP", 439, 41, COL.green, 26, "center");
    capText(ctx, a.verticalActive, 505, 41, COL.green, 26);
    capText(ctx, a.verticalRef, 640, 41, COL.green, 19, "right");
    capText(ctx, a.verticalArmed.join(" "), 760, 41, "#fff", 17, "right");
  }

  drawHazardAnnunciations(ctx: Ctx, now: number, unusual: boolean) {
    const s = this.sys;
    const ter = s.ext.terrainAnnunciation?.();
    if (ter) {
      const since = (s.ext.terrainAlertSince as number | undefined) ?? 0;
      const flashing = (ter.text === "TERRAIN") && now - since < 5000;
      const on = !flashing || Math.floor(now / 500) % 2 === 0;
      let bg: string, fg: string, border: string | undefined;
      if (ter.text === "TERRAIN") {
        bg = ter.level === "warning" ? COL.red : COL.yellow;
        fg = ter.level === "warning" ? "#fff" : "#000";
      } else if (ter.text === "TER N/A" || ter.text === "TER FAIL") {
        bg = COL.yellow;
        fg = "#000";
      } else {
        bg = "#000";
        fg = "#fff";
        border = "#fff";
      }
      if (on) {
        roundRect(ctx, 532, 58, 88, 22, 4, bg, border, 1);
        capText(ctx, ter.text, 576, 69, fg, 18, "center", 600);
      }
    }
    const tfc = unusual ? null : s.ext.trafficAnnunciation?.();
    if (tfc) {
      // It flashes for 5 s from the newest traffic advisory, then stays steady while any TA lasts.
      const since = s.ext.trafficTaSince as number | undefined;
      if (since !== undefined && since > 0) this.status.trafficSince = since;
      else if (!this.trafficSeen) this.status.trafficSince = now;
      this.trafficSeen = true;
      const on = now - this.status.trafficSince > 5000 || Math.floor(now / 500) % 2 === 0;
      if (on) {
        const bg = tfc.level === "warning" ? COL.red : tfc.level === "advisory" ? "#000" : COL.yellow;
        const fg = tfc.level === "caution" ? "#000" : "#fff";
        roundRect(ctx, 266, 326, 84, 22, 3, bg, tfc.level === "advisory" ? "#fff" : undefined, 1);
        capText(ctx, tfc.text, 308, 337, fg, 18, "center", 600);
      }
    } else this.trafficSeen = false;
  }

  // ---- Bottom bar --------------------------------------------------------------------------------
  drawBottomBar(ctx: Ctx, now: number, unusual: boolean, rev: boolean) {
    const s = this.sys;
    const sen = s.sensors;
    const tUnit = s.settings.sys.units.temp === "°F" ? "F" : "C";
    const temp = (c: number, diff = false) => Math.round(tUnit === "C" ? c : diff ? c * 1.8 : c * 1.8 + 32);
    const gpsOk = sen.gps.valid || this.drMode();
    const insetLeft = !rev && this.insetShown() && !unusual;
    if (!unusual) {
      // ISA (row 1) and GS, OAT (row 2); in reversionary OAT then GS under the TAS box.
      const oat = sen.air.oat;
      const isa = sen.air.isaDev;
      const oatField = (x: number, y: number) => {
        // Native figure p114: labels 16 px with caps at y 721-732; values one pixel lower than before.
        capText(ctx, "OAT", x, y + 2, "#fff", 16);
        if (sen.oatValid) valueUnit(ctx, [[`${temp(oat) >= 0 ? "" : "−"}${Math.abs(temp(oat))}°`, "#fff", 21], [tUnit, "#fff", 15]], x + 87, y + 8, "right");
        else failX(ctx, x + 40, y - 9, 46, 18, COL.yellow, "");
      };
      const gsField = (x: number, y: number) => {
        capText(ctx, "GS", x, y + 2, "#fff", 16);
        const c = this.drMode() ? COL.yellow : "#fff";
        valueUnit(ctx, [[gpsOk ? String(Math.round(sen.gps.gs)) : "---", c, 21], ["KT", c, 15]], x + 82, y + 8, "right");
      };
      if (rev) {
        oatField(156, 700);
        gsField(156, 725);
      } else {
        if (!insetLeft) {
          capText(ctx, "ISA", 2, 701, "#fff", 16);
          const d = temp(isa, true);
          if (sen.air.valid && sen.oatValid) valueUnit(ctx, [[`${d >= 0 ? "+" : "−"}${Math.abs(d)}°`, "#fff", 21], [tUnit, "#fff", 15]], 90, 707, "right");
        }
        gsField(2, 725);
        oatField(103, 725);
      }
    }
    // Transponder, timer, time.
    if (!unusual) this.drawXpdr(ctx, now);
    const r = s.refs;
    // The timer line shows above the clock whenever the lower-right window slot is empty.
    if (!this.window && !unusual) {
      const tm = Math.floor(r.timerSeconds);
      const h = Math.floor(tm / 3600), m = Math.floor((tm % 3600) / 60), sec = tm % 60;
      capText(ctx, "TMR", 902, 701, "#fff", 16);
      capText(ctx, `${h}:${String(m).padStart(2, "0")}:${String(sec).padStart(2, "0")}`, 1017, 700, "#fff", 20, "right", 400);
    }
    if (!unusual) {
      const fmt = s.settings.sys.dateTimeFormat;
      const local = fmt !== "UTC";
      const t = new Date(s.time.utc.getTime() + (local ? s.settings.sys.timeOffsetMin * 60000 : 0));
      let hh = t.getUTCHours();
      let ampm = "";
      if (fmt === "LOCAL 12hr") {
        ampm = hh >= 12 ? "pm" : "am";
        hh = hh % 12 || 12;
      }
      const mm = String(t.getUTCMinutes()).padStart(2, "0"), ss = String(t.getUTCSeconds()).padStart(2, "0");
      capText(ctx, local ? "LCL" : "UTC", 902, 727, "#fff", 16);
      valueUnit(ctx, [[`${fmt === "LOCAL 12hr" ? hh : String(hh).padStart(2, "0")}:${mm}:${ss}`, "#fff", 20], [ampm, "#fff", 14]], 1017, 733, "right", 400);
    }
  }

  drawXpdr(ctx: Ctx, now: number) {
    const s = this.sys;
    const r = s.radios;
    capText(ctx, "XPDR", 703, 727, "#fff", 16);
    if (r.xpdrFailed || s.sensors.fail.xpdr) {
      capText(ctx, "XPDR FAIL", 800, 725, COL.yellow, 19, "center", 600);
      failX(ctx, 752, 714, 98, 22, COL.yellow, "");
      return;
    }
    const ident = now < r.identUntil && r.xpdrMode !== "STBY" && r.xpdrMode !== "OFF";
    // On and ALT are white on the ground and green in the air (the air/ground state is automatic:
    // there is no GND key). STBY is white. Ident shows a green "Ident" for 18 s.
    const airborne = r.xpdrAirborne; // the cns module sets it from the squat switch
    const live = r.xpdrMode === "ON" || r.xpdrMode === "ALT" || r.xpdrMode === "GND";
    const color = live && airborne ? COL.green : "#fff";
    const modeText = r.xpdrMode === "STBY" ? "STBY" : r.xpdrMode === "ON" ? "On" : r.xpdrMode === "OFF" ? "OFF" : "ALT";
    let code: [string, string, number];
    if (r.xpdrEntry !== null && r.xpdrEntry !== undefined) code = [(r.xpdrEntry + "____").slice(0, 4), COL.cyan, 21];
    else code = [String(r.xpdrCode).padStart(4, "0"), color, 21];
    valueUnit(ctx, [code, ["\u2002", color, 21], ident ? ["Ident", COL.green, 21] : [modeText, color, 21]], 756, 733, "left");
    if (r.replying && live) capText(ctx, "R", 862, 721, "#fff", 13, "left", 600);
  }

  // The wind window, upper left of the HSI.
  drawWind(ctx: Ctx, rev: boolean) {
    const s = this.sys;
    const mode = s.refs.windMode;
    if (mode === "OFF") return;
    const x = 245, y = 455, w = 87, h = 55;
    void rev;
    roundRect(ctx, x, y, w, h, 5, "#2a2f31");
    const sen = s.sensors;
    const valid = (sen.gps.valid || this.drMode()) && sen.att.headingValid && sen.air.valid && !sen.onGround && sen.air.tas > 30;
    if (!valid) {
      capText(ctx, "NO WIND", x + w / 2, y + 16, "#fff", 18, "center", 600);
      capText(ctx, "DATA", x + w / 2, y + 38, "#fff", 18, "center", 600);
      return;
    }
    const c = this.drMode() ? COL.yellow : "#fff";
    const from = norm360(s.sim.get("WindFromTrue") - sen.gps.magVar);
    const kt = s.sim.get("WindKt");
    const rel = from - sen.att.heading; // wind from, relative to the nose
    const arrow = (ax: number, ay: number, len: number, angleDeg: number) => {
      // An arrow pointing where the wind blows (angleDeg: 0 = up the screen).
      ctx.save();
      ctx.translate(ax, ay);
      ctx.rotate(rad(angleDeg));
      // Native figure p96: a 3 px shaft with a filled head.
      line(ctx, 0, len / 2, 0, -len / 2 + 6, c, 3);
      ctx.beginPath();
      ctx.moveTo(-5, -len / 2 + 8);
      ctx.lineTo(0, -len / 2);
      ctx.lineTo(5, -len / 2 + 8);
      ctx.closePath();
      ctx.fillStyle = c;
      ctx.fill();
      ctx.restore();
    };
    if (kt < 1) {
      capText(ctx, "CALM", x + w / 2, y + h / 2, c, 20, "center", 500);
      return;
    }
    if (mode === "OPTN 1") {
      const head = kt * Math.cos(rad(rel)); // + headwind
      const cross = kt * Math.sin(rad(rel)); // + from the right
      // Head/tail arrow (down = headwind) and the crosswind arrow, crossed.
      arrow(x + 18, y + 18, 22, head >= 0 ? 180 : 0);
      arrow(x + 18, y + 18, 22, cross >= 0 ? -90 : 90);
      capText(ctx, String(Math.abs(Math.round(head))), x + 36, y + 17, c, 25, "left");
      capText(ctx, String(Math.abs(Math.round(cross))), x + 10, y + 41, c, 25, "left");
      return;
    }
    arrow(x + 23, y + h / 2, mode === "OPTN 2" ? 24 : 30, rel + 180);
    if (mode === "OPTN 2") {
      capText(ctx, String(Math.round(kt)), x + 41, y + h / 2 + 1, c, 21, "left", 400);
    } else {
      const shown = this.toDisplayAngle()(from);
      capText(ctx, `${String(Math.round(shown) % 360 || 360).padStart(3, "0")}°${s.settings.sys.units.navAngle === "TRUE" ? "T" : ""}`, x + 36, y + 16, c, 21, "left");
      valueUnit(ctx, [[String(Math.round(kt)), c, 21], ["KT", c, 15]], x + 36, y + 47, "left");
    }
  }

  // The annunciation window: warnings, cautions, advisories, right of the VSI. Unacknowledged
  // items above a white line, acknowledged below.
  drawAnnunciationWindow(ctx: Ctx, now: number) {
    const list = this.sys.alerts.annunciations();
    if (!list.length) return;
    const x = 875, y = 325, w = 147, rowH = 22;
    const unack = list.filter((a) => !a.ack);
    const ack = list.filter((a) => a.ack);
    const rows = unack.length + ack.length;
    const h = 6 + rows * rowH + (unack.length && ack.length ? 4 : 0);
    roundRect(ctx, x, y, w, Math.min(h, 400), 4, "#000", "#6a7074", 1);
    const blinkOn = Math.floor(now / 500) % 2 === 0;
    let yy = y + 3;
    const row = (a: (typeof list)[0], flashing: boolean) => {
      const color = a.level === "warning" ? COL.red : a.level === "caution" ? COL.yellow : "#fff";
      if (flashing && blinkOn) {
        rect(ctx, x + 3, yy + 1, w - 6, rowH - 2, color);
        capText(ctx, a.text, x + w / 2, yy + rowH / 2, a.level === "warning" ? "#fff" : "#000", 18, "center", 700);
      } else capText(ctx, a.text, x + w / 2, yy + rowH / 2, color, 18, "center", 700);
      yy += rowH;
    };
    for (const a of unack) row(a, a.level !== "advisory");
    if (unack.length && ack.length) {
      line(ctx, x + 4, yy + 2, x + w - 4, yy + 2, "#fff", 1.5);
      yy += 4;
    }
    for (const a of ack) row(a, false);
  }
}

// For other modules that need the geometry.
export const PFD_GEOM = { att: ATT, hsi: HSI, pxPerDeg, distance, gcBearing };
