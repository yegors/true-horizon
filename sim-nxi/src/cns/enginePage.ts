// The MFD's EIS - Engine page: four dials (Load, RPM, oil pressure, oil temperature), the Fluids
// box (coolant and gearbox), the Electrical box (volts, amps), total service time, the Fuel System
// box (fuel flow, fuel temperatures, the two tank columns) and the Fuel Calculator (the totaliser).
// Softkeys: Engine (back to the page before), DEC Fuel, INC Fuel, RST Fuel. It fills the screen: no
// engine strip beside it.
import type { App } from "../app";
import type { MfdPage } from "../mfd/mfd";
import type { Level } from "../gdu/softkeys";
import { Ctx, font, line, text } from "../gdu/draw";
import { EngineData, GAUGES, levelOf } from "./engine";
import { DialSpec, HBarSpec, amberX, barPointer, drawDial, drawHBarScale, drawVBar, frac, pointerColor, readout } from "./gauges";
import { fmtValue } from "./eis";
import { P } from "./palette";

const dial = (cy: number, label: string, minText: string, maxText: string): DialSpec => ({
  cx: 141, cy, rOut: 79, width: 6, label, labelY: cy + 33, labelSize: 18, valueY: cy + 59, valueSize: 33, // value 3 px lower (native p105)
  minText, maxText, minAt: [15, -8, "left"], maxAt: [-15, -5, "right"], endSize: 13,
});
const D_LOAD = dial(152, "Load %", "0", "100");
const D_RPM = dial(324, "RPM", "0", "3000");
const D_OILP = dial(491, "Oil bar", "0", "6.8");
const D_OILT = dial(654, "Oil °C", "-40", "155");

// A titled box: thin light rounded frame, its title breaking the top edge at the left.
export function titledBox(ctx: Ctx, x: number, y: number, w: number, h: number, title: string) {
  font(ctx, 16, 500);
  const tw = ctx.measureText(title).width;
  const r = 6;
  const t0 = x + 14, t1 = t0 + tw + 6;
  ctx.beginPath();
  ctx.moveTo(t0, y + 0.5);
  ctx.lineTo(x + r, y + 0.5);
  ctx.arcTo(x + 0.5, y + 0.5, x + 0.5, y + r, r);
  ctx.lineTo(x + 0.5, y + h - r);
  ctx.arcTo(x + 0.5, y + h - 0.5, x + r, y + h - 0.5, r);
  ctx.lineTo(x + w - r, y + h - 0.5);
  ctx.arcTo(x + w - 0.5, y + h - 0.5, x + w - 0.5, y + h - r, r);
  ctx.lineTo(x + w - 0.5, y + r);
  ctx.arcTo(x + w - 0.5, y + 0.5, x + w - r, y + 0.5, r);
  ctx.lineTo(t1, y + 0.5);
  ctx.strokeStyle = "#c9cdd0";
  ctx.lineWidth = 1;
  ctx.stroke();
  text(ctx, title, t0 + 3, y + 1, P.white, 16, "left", 500);
}

export function makeEnginePage(app: App, eng: EngineData): MfdPage {
  const s = app.sys;
  const softkeys: Level = [
    { label: "Engine", press: () => back() },
    null,
    null,
    { label: "DEC Fuel", press: () => eng.adjust(-1) },
    { label: "INC Fuel", press: () => eng.adjust(+1) },
    { label: "RST Fuel", press: () => eng.resetTotaliser() },
    null, null, null, null, null, null,
  ];
  const back = () => {
    const m = app.mfd;
    const prev = m.previous && m.previous !== page ? m.previous : m.find("Map", "Navigation Map");
    if (prev) m.show(prev, false);
  };
  const page: MfdPage = {
    group: "EIS",
    name: "Engine",
    fullWidth: true,
    softkeys: () => softkeys,
    handle: () => false,
    draw(ctx: Ctx, now: number) {
      const r = eng.r;
      const ecu = r.ecuValid, af = r.airframeValid;
      ctx.fillStyle = P.panel;
      ctx.fillRect(0, 55, 1024, 683);

      drawDial(ctx, D_LOAD, GAUGES.load, r.load, fmtValue(GAUGES.load, Math.min(100, r.load), 0), ecu, now);
      drawDial(ctx, D_RPM, GAUGES.rpm, r.rpm, fmtValue(GAUGES.rpm, r.rpm, 0, 10), ecu, now);
      drawDial(ctx, D_OILP, GAUGES.oilPress, r.oilPress, fmtValue(GAUGES.oilPress, r.oilPress, 1), ecu, now);
      drawDial(ctx, D_OILT, GAUGES.oilTemp, r.oilTemp, fmtValue(GAUGES.oilTemp, r.oilTemp, 0), ecu, now);

      // Fluids: coolant and gearbox, vertical.
      titledBox(ctx, 342, 93, 294, 270, "Fluids");
      const fluid = (cx: number, label: string, def: typeof GAUGES.coolant, v: number) => {
        const lvl = ecu ? levelOf(def, v) : "normal";
        const lc = lvl === "warning" ? P.red : lvl === "caution" ? P.yellow : P.white;
        text(ctx, label, cx, 139, lc, 17, "center", 400);
        text(ctx, "°C", cx, 158, lc, 16, "center", 400);
        drawVBar(ctx, { x: cx - 5, y: 175, w: 12, h: 136 }, def, v, ecu);
        if (ecu) readout(ctx, fmtValue(def, v, 0), cx + 1, 329, 26, lvl, now, "center");
        else amberX(ctx, cx - 40, 128, cx + 42, 342, 2);
      };
      fluid(424, "Coolant", GAUGES.coolant, r.coolant);
      fluid(547, "Gearbox", GAUGES.gearbox, r.gearbox);

      // Electrical: volts and amps.
      titledBox(ctx, 672, 93, 225, 205, "Electrical");
      const elec = (label: string, y: number, def: typeof GAUGES.volts, v: number, s: string) => {
        const lvl = af ? levelOf(def, v) : "normal";
        text(ctx, label, 694, y, lvl === "warning" ? P.red : lvl === "caution" ? P.yellow : P.white, 17, "left", 400);
        const b: HBarSpec = { x: 694, w: 175, y: y + 32, h: 16, capUp: 6, capDown: 1 };
        drawHBarScale(ctx, b, def);
        if (af) {
          readout(ctx, s, 870, y, 21, lvl, now, "right");
          barPointer(ctx, 694 + frac(def, v) * 175, y + 48, "down", 15, 15, 14, pointerColor(def, v));
        } else amberX(ctx, 688, y - 12, 876, y + 52, 2);
      };
      elec("Volts", 128, GAUGES.volts, r.volts, r.volts.toFixed(1));
      const amps = Math.round(r.amps);
      elec("Amps", 223, GAUGES.amps, r.amps, `${amps >= 0 ? "+" : "-"}${Math.abs(amps)}`);

      titledBox(ctx, 672, 316, 225, 46, "Total Service");
      text(ctx, eng.serviceHours.toFixed(1), 792, 343, P.white, 20, "right", 500);
      text(ctx, "HRS", 806, 344, P.white, 16, "left", 500);

      // Fuel System.
      titledBox(ctx, 342, 393, 555, 210, "Fuel System");
      text(ctx, "FFlow GPH", 412, 449, P.white, 16, "left", 500);
      if (ecu) readout(ctx, r.fuelFlow.toFixed(1), 548, 449, 21, "normal", now, "right");
      else amberX(ctx, 505, 438, 552, 460, 1.5);
      const ft = GAUGES.fuelTemp;
      const lvlL = af ? levelOf(ft, r.fuelTempL) : "normal", lvlR = af ? levelOf(ft, r.fuelTempR) : "normal";
      text(ctx, "°C", 479, 512, P.white, 16, "center", 500);
      const fb: HBarSpec = { x: 409, w: 140, y: 545, h: 8, capUp: 12, capDown: 12 };
      drawHBarScale(ctx, fb, ft);
      if (af) {
        readout(ctx, fmtValue(ft, r.fuelTempL, 0), 421, 511, 21, lvlL, now, "center");
        readout(ctx, fmtValue(ft, r.fuelTempR, 0), 538, 511, 21, lvlR, now, "center");
        barPointer(ctx, 409 + frac(ft, r.fuelTempL) * 140, 549, "down", 12, 12, 5, pointerColor(ft, r.fuelTempL), "L");
        barPointer(ctx, 409 + frac(ft, r.fuelTempR) * 140, 550, "up", 12, 12, 5, pointerColor(ft, r.fuelTempR), "R");
      } else amberX(ctx, 400, 496, 558, 570, 1.5);
      line(ctx, 617.5, 410, 617.5, 585, "#e8eaeb", 1);
      text(ctx, "Main", 757, 420, P.white, 18, "center", 500);
      drawTanks(ctx, r.fuelQtyL, r.fuelQtyR, af, now);

      // Fuel Calculator (the totaliser). Rows on baselines 663/693 (native: text y 653-667, 684-701).
      titledBox(ctx, 342, 626, 555, 87, "Fuel Calculator");
      text(ctx, "Gallons Remain", 380, 663, P.white, 17, "left", 500);
      text(ctx, "Gallons Used", 380, 693, P.white, 17, "left", 500);
      text(ctx, eng.remain.toFixed(1), 570, 663, P.white, 18, "right", 500);
      text(ctx, eng.used.toFixed(1), 570, 693, P.white, 18, "right", 500);
      text(ctx, "Endurance", 670, 663, P.white, 17, "left", 500);
      text(ctx, "Range NM", 670, 693, P.white, 17, "left", 500);
      const end = eng.endurance();
      if (end !== null) {
        const h = Math.floor(end), m = Math.floor((end - h) * 60);
        text(ctx, `${h}+${String(m).padStart(2, "0")}`, 860, 663, P.white, 21, "right", 500);
        const gs = s.sensors.gps.valid || s.sensors.gps.dr ? s.sensors.gps.gs : 0;
        text(ctx, gs > 30 ? String(Math.round(gs * end)) : "___", 860, 693, P.white, 18, "right", 500);
      } else {
        text(ctx, "_+__", 860, 663, P.white, 21, "right", 500);
        text(ctx, "___", 860, 693, P.white, 18, "right", 500);
      }
    },
  };
  return page;
}

// The two tank columns: a scale per tank (red below 1 gal, green to 14, uncoloured to 15), the
// numerals between them, and a grey column beside each standing as high as the fuel.
function drawTanks(ctx: Ctx, l: number, r: number, valid: boolean, now: number) {
  const y0 = 555, k = 7.57; // y of 0 gal, px per gal
  const y = (g: number) => y0 - g * k;
  const def = GAUGES.fuelQty;
  for (const [bx, inner] of [[716, 1], [790, -1]] as const) {
    for (const b of def.bands) {
      ctx.fillStyle = b.color;
      ctx.fillRect(bx, y(Math.min(b.to, 14)), 6, (Math.min(b.to, 14) - b.from) * k);
    }
    // The white scale line on the inner side, the ticks at 5, 10 and 14, the cap at 15.
    const ex = inner > 0 ? bx + 7 : bx - 2;
    ctx.fillStyle = "#ffffff";
    ctx.fillRect(ex, y(15), 1, 15 * k + 1);
    for (const g of [5, 10, 14]) ctx.fillRect(inner > 0 ? ex : ex - 6, Math.round(y(g)), 7, 1);
    ctx.fillRect(inner > 0 ? bx - 1 : bx - 2, Math.round(y(15)), 10, 1);
    ctx.fillRect(inner > 0 ? bx - 1 : bx + 7, Math.round(y(15)), 1, 5);
  }
  for (const [g, label] of [[14, "14"], [10, "10"], [5, "5"]] as const) text(ctx, label, 757, y(g), P.white, 13, "center", 500);
  text(ctx, "Gal", 757, 556, P.white, 14, "center", 500); // fig: at the foot of the scale
  if (!valid) {
    amberX(ctx, 690, 435, 824, 590, 2);
    return;
  }
  // The columns: metal-grey, their heads slanting up to point at the scale.
  const column = (x0: number, x1: number, qty: number, towardRight: boolean) => {
    const top = y(Math.max(0, Math.min(14, qty)));
    const gr = ctx.createLinearGradient(x0, 0, x1, 0);
    gr.addColorStop(0, "#8d9396");
    gr.addColorStop(0.45, "#f1f3f4");
    gr.addColorStop(1, "#9ba1a4");
    ctx.beginPath();
    if (towardRight) {
      ctx.moveTo(x0, y0);
      ctx.lineTo(x0, top + 8);
      ctx.lineTo(x0 - 2, top + 8);
      ctx.lineTo(x0 - 2, top);
      ctx.lineTo(x1 + 3, top);
      ctx.lineTo(x1, top + 12);
      ctx.lineTo(x1, y0);
    } else {
      ctx.moveTo(x1, y0);
      ctx.lineTo(x1, top + 8);
      ctx.lineTo(x1 + 2, top + 8);
      ctx.lineTo(x1 + 2, top);
      ctx.lineTo(x0 - 3, top);
      ctx.lineTo(x0, top + 12);
      ctx.lineTo(x0, y0);
    }
    ctx.closePath();
    ctx.fillStyle = gr;
    ctx.fill();
  };
  column(700, 712, l, true);
  column(800, 812, r, false);
  const ll = levelOf(GAUGES.fuelQty, l), lr = levelOf(GAUGES.fuelQty, r);
  readout(ctx, String(Math.round(l)), 713, 574, 21, ll, now, "center");
  readout(ctx, String(Math.round(r)), 801, 574, 21, lr, now, "center");
}
