// The engine strip down the left of the MFD (and of the PFD in reversionary mode), x 0-149,
// y 55-737: Load % and RPM dials, fuel flow, then the bars for oil temperature, oil pressure,
// coolant temperature, fuel temperature (L/R) and fuel quantity (L/R). Volts, amps and the gearbox
// are not on the strip; they are on the EIS - Engine page.
import { Ctx, text } from "../gdu/draw";
import { EngineData, GAUGES, GaugeDef, levelOf } from "./engine";
import { DialSpec, HBarSpec, amberX, barPointer, drawDial, drawHBarScale, frac, pointerColor, readout } from "./gauges";
import { P } from "./palette";

export const STRIP = { x: 0, y: 55, w: 150, h: 683 };

const dial = (cy: number, label: string, maxText: string): DialSpec => ({
  // Native p478 strip: label 3.5 px and value 3.5 px lower than before, the value 22 px (was 25).
  cx: 74, cy, rOut: 59, width: 6, label, labelY: cy + 21.5, labelSize: 17, valueY: cy + 40.5, valueSize: 22,
  minText: "0", maxText, minAt: [0, 10.5, "center"], maxAt: [9, 10, "right"], endSize: 13,
});
const LOAD = dial(125, "Load %", "100");
const RPM = dial(245, "RPM", "3000");

const BAR_X = 14, BAR_W = 121;
const bar = (y: number, caps = 3): HBarSpec => ({ x: BAR_X, w: BAR_W, y, h: 6, capUp: caps, capDown: caps > 3 ? caps : 1 });

export function fmtValue(def: GaugeDef, v: number, decimals: number, step = 1): string {
  if (v < def.min - 1e-6 || v > def.max + 1e-6) return "---";
  const r = decimals > 0 ? v.toFixed(decimals) : String(Math.round(v / step) * step);
  return r === "-0" ? "0" : r;
}

export function drawEisStrip(ctx: Ctx, eng: EngineData, now: number) {
  const r = eng.r;
  ctx.save();
  ctx.fillStyle = P.panel;
  ctx.fillRect(STRIP.x, STRIP.y, STRIP.w, STRIP.h);
  const ecu = r.ecuValid;
  drawDial(ctx, LOAD, GAUGES.load, r.load, fmtValue(GAUGES.load, Math.min(100, r.load), 0), ecu, now);
  drawDial(ctx, RPM, GAUGES.rpm, r.rpm, fmtValue(GAUGES.rpm, r.rpm, 0, 10), ecu, now);

  // Fuel flow.
  text(ctx, "FFlow GPH", 16, 332, P.white, 16, "left", 400); // native: y 324-335
  if (ecu) readout(ctx, r.fuelFlow.toFixed(1), 137, 331, 20, "normal", now, "right");
  else amberX(ctx, 10, 316, 140, 338, 1.5);

  const single = (label: string, labelY: number, barY: number, def: GaugeDef, v: number, valid: boolean) => {
    const lvl = valid ? levelOf(def, v) : "normal";
    text(ctx, label, 74, labelY + 2, valid && lvl !== "normal" ? (lvl === "warning" ? P.red : P.yellow) : P.white, 16, "center", 400); // native: 16 px regular, 2 px lower
    const b = bar(barY);
    drawHBarScale(ctx, b, def);
    if (valid) barPointer(ctx, BAR_X + frac(def, v) * BAR_W, barY + 7, "down", 10, 9, 9, pointerColor(def, v));
    else amberX(ctx, 8, labelY + 10, 141, barY + 10, 1.5);
  };
  single("Oil Temp", 364, 387, GAUGES.oilTemp, r.oilTemp, ecu);
  single("Oil Press", 428, 452, GAUGES.oilPress, r.oilPress, ecu);
  single("Coolant Temp", 494, 517, GAUGES.coolant, r.coolant, ecu);

  // Fuel temperature and quantity: L pointer above, R below.
  const dual = (label: string, labelY: number, barY: number, def: GaugeDef, l: number, rr: number, valid: boolean, qty: boolean) => {
    const worst = valid ? [levelOf(def, l), levelOf(def, rr)].sort((a, b) => rank(b) - rank(a))[0] : "normal";
    text(ctx, label, 74, labelY + 2, worst === "warning" ? P.red : worst === "caution" ? P.yellow : P.white, 16, "center", 400);
    const b = bar(barY, 14);
    drawHBarScale(ctx, b, def);
    const mid = barY + 3;
    if (qty) {
      // Ticks at 5, 10 and 14 gal, and the uncoloured frame from 14 to 15.
      for (const g of [5, 10, 14]) {
        const x = Math.round(BAR_X + frac(def, g) * BAR_W);
        ctx.fillStyle = "#ffffff";
        ctx.fillRect(x, barY + 6, 1, 9);
      }
      const x14 = BAR_X + frac(def, 14) * BAR_W;
      ctx.fillRect(x14, mid, BAR_X + BAR_W - x14, 1);
      text(ctx, "0", BAR_X, 683, P.white, 15, "center", 500);
      text(ctx, "5", BAR_X + frac(def, 5) * BAR_W, 683, P.white, 15, "center", 500);
      text(ctx, "10", BAR_X + frac(def, 10) * BAR_W, 683, P.white, 15, "center", 500);
      text(ctx, "14", BAR_X + frac(def, 14) * BAR_W, 683, P.white, 15, "center", 500);
    }
    if (valid) {
      barPointer(ctx, BAR_X + frac(def, l) * BAR_W, mid, "down", 12, 12, 5, pointerColor(def, l), "L");
      barPointer(ctx, BAR_X + frac(def, rr) * BAR_W, mid + 1, "up", 12, 12, 5, pointerColor(def, rr), "R");
    } else amberX(ctx, 8, labelY + 10, 141, barY + 22, 1.5);
  };
  dual("Fuel Temp", 559, 587, GAUGES.fuelTemp, r.fuelTempL, r.fuelTempR, r.airframeValid, false);
  dual("Fuel Qty Gal", 624, 652, GAUGES.fuelQty, r.fuelQtyL, r.fuelQtyR, r.airframeValid, true);
  ctx.restore();
}

function rank(l: string) {
  return l === "warning" ? 2 : l === "caution" ? 1 : 0;
}
