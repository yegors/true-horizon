// The PFD's ADF/DME Tuning window (the ADF/DME softkey, PG p112-115): the ADF's active (green) and
// standby (white) frequencies, the ADF mode, its volume, and the DME's source (NAV1, NAV2, HOLD).
//
// The FMS knob, as the guide describes it:
//  - the window opens with the cursor on the standby frequency; FMS push turns the cursor off and on;
//  - the large knob moves the cursor: standby frequency, mode, volume, DME mode (stopping at the ends);
//  - standby frequency: the small knob starts the entry with the first digit highlighted and changes
//    it, the large knob moves digit to digit, ENT completes it (out of the 190.0-1799.5 range the old
//    frequency stays), CLR during the entry restores the old one; CLR with the cursor merely on the
//    field clears it to 0000.0; ENT with the cursor on the field (no entry) swaps active and standby
//    (PG p113, CRG p13: ENT accepts, ENT again transfers);
//  - mode: the small knob steps ANT, ADF, ADF/BFO, ANT/BFO; volume: the small knob, 1 % a click;
//  - DME mode: the small knob opens the NAV1 / NAV2 / HOLD list (Fig 4-13), the small knob moves in
//    it, ENT selects, CLR or FMS push cancels (PG p115).
// CLR with no entry and no list, off the standby field, closes the window, as the softkey does.
import type { App } from "../app";
import type { PfdWindow } from "../pfd/windows";
import type { GduEvent } from "../gdu/events";
import type { AdfMode, DmeMode } from "../sys/radios";
import { drawPfdWindowFrame, PFD_WIN } from "../pfd/windows";
import { Ctx, font, line, text } from "../gdu/draw";
import { Radios, fmtAdf } from "../sys/radios";
import { P } from "./palette";

const ADF_MODES: AdfMode[] = ["ANT", "ADF", "ADF/BFO", "ANT/BFO"];
const DME_MODES: DmeMode[] = ["NAV1", "NAV2", "HOLD"];
type Field = "sby" | "mode" | "vol" | "dme";
const FIELDS: Field[] = ["sby", "mode", "vol", "dme"];

// The standby frequency as five entry positions: thousands, hundreds, tens, units, tenth (0 or 5).
function toDigits(khz: number): number[] {
  const whole = Math.floor(khz + 1e-6);
  const s = String(Math.min(9999, whole)).padStart(4, "0");
  return [...s].map(Number).concat(khz - whole >= 0.25 ? 5 : 0);
}
function fromDigits(d: number[]): number {
  return d[0] * 1000 + d[1] * 100 + d[2] * 10 + d[3] + d[4] / 10;
}
// What the standby field shows: the frequency, or 0000.0 once cleared.
function fmtStandby(khz: number): string {
  return khz <= 0 ? "0000.0" : fmtAdf(khz);
}

export function adfDmeWindow(app: App): PfdWindow {
  const s = app.sys;
  const r = s.radios;
  let cursor = 0; // index in FIELDS, -1 off
  let entry: { digits: number[]; pos: number } | null = null;
  let list: number | null = null; // the DME list's highlighted row
  const cancel = () => {
    entry = null;
    list = null;
  };
  const stepDigit = (d: number) => {
    const e = entry!;
    const v = e.digits[e.pos];
    if (e.pos === 4) e.digits[4] = v === 0 ? 5 : 0;
    else if (e.pos === 0) e.digits[0] = (v + 1) % 2; // 0 or 1 thousand
    else e.digits[e.pos] = (v + d + 10) % 10;
  };
  const setDme = (m: DmeMode) => {
    const was = r.dmeMode;
    r.dmeMode = m;
    // HOLD keeps the frequency the DME was on.
    if (m === "HOLD" && was !== "HOLD") r.dmeHoldMhz = s.nav.dme.mhz ?? r.nav[was === "NAV2" ? 1 : 0].active;
  };
  const win: PfdWindow = {
    id: "adfdme",
    get cursor() {
      return cursor >= 0;
    },
    close: cancel,
    handle(ev: GduEvent): boolean {
      const f = cursor >= 0 ? FIELDS[cursor] : null;
      if (ev.kind === "key") {
        switch (ev.key) {
          case "FMS_PUSH":
            // An entry or the open list is cancelled with the cursor.
            cancel();
            cursor = cursor < 0 ? 0 : -1;
            return true;
          case "ENT":
            if (entry) {
              const k = fromDigits(entry.digits);
              if (k >= Radios.adfMin && k <= Radios.adfMax) r.adfStandby = k;
              entry = null;
            } else if (list !== null) {
              setDme(DME_MODES[list]);
              list = null;
            } else if (f === "sby" && r.adfStandby >= Radios.adfMin) {
              // A cleared (0000.0) standby is not transferred.
              const a = r.adfActive;
              r.adfActive = r.adfStandby;
              r.adfStandby = a;
            }
            return true;
          case "CLR":
            if (entry || list !== null) cancel();
            else if (f === "sby") r.adfStandby = 0;
            else app.pfd.closeWindow();
            return true;
        }
        return false;
      }
      if (ev.knob === "FMS_OUTER") {
        const d = Math.sign(ev.delta);
        if (entry) entry.pos = Math.max(0, Math.min(4, entry.pos + d));
        else if (list !== null) list = Math.max(0, Math.min(DME_MODES.length - 1, list + d));
        else if (cursor < 0) cursor = 0;
        else cursor = Math.max(0, Math.min(FIELDS.length - 1, cursor + d));
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        if (!f) return true;
        const d = Math.sign(ev.delta);
        switch (f) {
          case "sby":
            // The first click starts the entry on the first digit; the next clicks change the digit.
            if (!entry) entry = { digits: toDigits(r.adfStandby), pos: 0 };
            else stepDigit(d);
            break;
          case "mode":
            r.adfMode = ADF_MODES[(ADF_MODES.indexOf(r.adfMode) + ADF_MODES.length + d) % ADF_MODES.length];
            break;
          case "vol":
            r.adfVolume = Math.max(0, Math.min(100, r.adfVolume + d));
            break;
          case "dme":
            if (list === null) list = DME_MODES.indexOf(r.dmeMode);
            else list = Math.max(0, Math.min(DME_MODES.length - 1, list + d));
            break;
        }
        return true;
      }
      return false;
    },
    draw(ctx: Ctx) {
      ctx.save();
      drawPfdWindowFrame(ctx, "ADF/DME Tuning");
      // Rows as the unit lays them out: ADF active ↔ standby; Mode and Vol; a rule; DME Mode.
      const on = (f: Field) => cursor >= 0 && FIELDS[cursor] === f;
      // A value in cyan (black on the cyan cursor), with ◂ ▸ around a selection field.
      // Geometry from the native figure (p114): baselines y 535 / 560 / 589, labels regular weight,
      // the frequencies 25 px condensed, values 20 px, green selection arrows.
      // A value wider than maxW (ADF/BFO, ANT/BFO beside "Vol") is narrowed to fit.
      const field = (s1: string, x: number, yy: number, sel: boolean, arrows: boolean, maxW = 999) => {
        font(ctx, 20, 500);
        const nat = ctx.measureText(s1).width;
        const k = Math.min(1, maxW / nat);
        const w = nat * k;
        if (sel) {
          ctx.fillStyle = P.cyan;
          ctx.fillRect(x - 2, yy - 11, w + 4, 22);
        }
        ctx.save();
        ctx.translate(x, 0);
        ctx.scale(k, 1);
        text(ctx, s1, 0, yy, sel ? "#000" : P.cyan, 20, "left", 500);
        ctx.restore();
        if (arrows) {
          ctx.fillStyle = P.green;
          for (const [ax, d] of [[x - 4, -1], [x + w + 4, 1]] as const) {
            ctx.beginPath();
            ctx.moveTo(ax + d * 6, yy - 1);
            ctx.lineTo(ax, yy - 6);
            ctx.lineTo(ax, yy + 4);
            ctx.closePath();
            ctx.fill();
          }
        }
        return w;
      };
      const label = (s1: string, x: number, base: number) => text(ctx, s1, x, base - 3.5, P.white, 16, "left", 400);
      const cond = (s1: string, x: number, base: number, color: string, align: CanvasTextAlign) => {
        font(ctx, 25, 500, true);
        ctx.fillStyle = color;
        ctx.textAlign = align;
        ctx.textBaseline = "alphabetic";
        ctx.fillText(s1, x, base);
        const w = ctx.measureText(s1).width;
        (ctx as any).fontStretch = "normal";
        return w;
      };
      let y = 534;
      label("ADF", 728, y);
      cond(fmtAdf(r.adfActive), 852, y, P.green, "right");
      text(ctx, "↔", 873, y - 8, P.white, 25, "center", 400);
      // The standby frequency: highlighted whole with the cursor on it; during an entry the five
      // digits ("0528.0", Fig 4-30) with the one being entered highlighted.
      const sx = 892;
      if (entry) {
        const e = entry;
        const str = `${e.digits.slice(0, 4).join("")}.${e.digits[4]}`;
        const hi = e.pos === 4 ? 5 : e.pos;
        let x = sx;
        [...str].forEach((ch, i) => {
          font(ctx, 25, 500, true);
          const w = ctx.measureText(ch).width;
          (ctx as any).fontStretch = "normal";
          if (i === hi) {
            ctx.fillStyle = P.cyan;
            ctx.fillRect(x - 0.5, y - 20, w + 1, 24);
          }
          cond(ch, x, y, i === hi ? "#000" : P.white, "left");
          x += w;
        });
      } else {
        const str = fmtStandby(r.adfStandby);
        if (on("sby")) {
          font(ctx, 25, 500, true);
          const w = ctx.measureText(str).width;
          (ctx as any).fontStretch = "normal";
          ctx.fillStyle = P.cyan;
          ctx.fillRect(sx - 1, y - 20, w + 2, 24);
        }
        cond(str, sx, y, on("sby") ? "#000" : P.white, "left");
      }
      y = 559;
      label("Mode", 757, y);
      field(r.adfMode, 843, y - 4.5, on("mode"), true, 68);
      label("Vol", 928, y);
      field(`${Math.round(r.adfVolume)}%`, 972, y - 4.5, on("vol"), false);
      line(ctx, PFD_WIN.x + 3, 567.5, PFD_WIN.x + PFD_WIN.w - 3, 567.5, "#5a5e5c", 1);
      y = 588;
      label("DME", 728, y);
      label("Mode", 787, y);
      const dw = field(r.dmeMode, 838, y - 4.5, on("dme"), false);
      if (r.dmeMode === "HOLD" && r.dmeHoldMhz) text(ctx, r.dmeHoldMhz.toFixed(2), 1012, y - 4, P.white, 19, "right", 500);
      // The DME list (Fig 4-13): a rounded box under the field, the highlighted row in cyan.
      if (list !== null) {
        const bw = 74, bx = 838 + dw / 2 - bw / 2, by = 600, rh = 26;
        ctx.beginPath();
        ctx.roundRect(bx, by, bw, rh * DME_MODES.length + 10, 7);
        ctx.fillStyle = "#1d2022";
        ctx.fill();
        ctx.strokeStyle = "#c9cdd0";
        ctx.lineWidth = 1.5;
        ctx.stroke();
        DME_MODES.forEach((m, i) => {
          const yy = by + 5 + rh * i + rh / 2;
          font(ctx, 20, 500);
          const w = ctx.measureText(m).width;
          if (i === list) {
            ctx.fillStyle = P.cyan;
            ctx.fillRect(bx + bw / 2 - w / 2 - 2, yy - 11, w + 4, 22);
          }
          text(ctx, m, bx + bw / 2, yy, i === list ? "#000" : P.white, 20, "center", 500);
        });
      }
      ctx.restore();
    },
  };
  return win;
}
