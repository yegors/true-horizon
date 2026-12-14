// The alerting system: the DA40 NG's crew alerts (CAS) in the PFD's annunciation window, the
// system messages, the Alerts window, the Alerts softkey's annunciation and acknowledgement, and the
// aural tones that go with them.
//
// Warnings (red) sound a continuous tone until acknowledged and turn softkey 12 into a flashing
// red "Warning"; cautions (amber) sound one chime and flash "Caution"; advisories (white) flash
// "Advisory" silently; system messages flash "Message". One press acknowledges the most severe level
// waiting [EST: per level], opening the Alerts window. In the annunciation window a white rule
// separates the unacknowledged (above, flashing) from the acknowledged (below); within each part
// warnings come before cautions before advisories, the newest first.
import type { App } from "../app";
import type { Alert, AlertLevel, AlertsApi } from "../sys/contracts";
import type { PfdWindow } from "../pfd/windows";
import type { GduEvent } from "../gdu/events";
import { Ctx, font, line, text } from "../gdu/draw";
import type { EngineData } from "./engine";
import { P } from "./palette";

interface CasDef {
  id: string;
  text: string;
  message: string;
  level: AlertLevel;
  // The condition, from the sim's state and the engine indications.
  on(c: CasInputs): boolean;
  off?(c: CasInputs): boolean; // hysteresis: clear only when this holds (default: !on)
  delay?: number; // s the condition must hold before the alert shows (default 1)
}
interface CasInputs {
  get(name: string): number;
  e: EngineData["r"];
}

// The CAS list (Pilot's Guide Appendix A; AFM 2.6). Texts exact; thresholds AFM; delays and
// hysteresis ours [EST].
const CAS: CasDef[] = [
  // Warnings.
  { id: "ALTN AMPS", text: "ALTN AMPS", message: "Engine alternator output is > 70 amps.", level: "warning", on: (c) => c.e.airframeValid && c.e.amps > 70, off: (c) => c.e.amps < 68, delay: 2 },
  { id: "ALTN FAIL", text: "ALTN FAIL", message: "Engine alternator has failed.", level: "warning", on: (c) => c.e.ecuValid && c.get("AltOnline") < 0.5 },
  { id: "DOOR OPEN", text: "DOOR OPEN", message: "Front or rear door is not closed.", level: "warning", on: (c) => c.get("DoorOpen") > 0.5, delay: 0.5 },
  { id: "ENG TEMP", text: "ENG TEMP", message: "Engine coolant temp is >105 deg. C.", level: "warning", on: (c) => c.e.ecuValid && c.e.coolant > 105, off: (c) => c.e.coolant < 103 },
  { id: "FUEL PRES", text: "FUEL PRES", message: "Engine fuel pressure is low.", level: "warning", on: (c) => c.e.ecuValid && c.get("EcuPowered") > 0.5 && c.get("FuelPressBar") < 4, off: (c) => c.get("FuelPressBar") > 4.2 || c.get("EcuPowered") < 0.5 },
  { id: "GBOX TEMP", text: "GBOX TEMP", message: "Engine gearbox temp is > 120 deg. C.", level: "warning", on: (c) => c.e.ecuValid && c.e.gearbox > 120, off: (c) => c.e.gearbox < 118 },
  { id: "L FUEL TEMP", text: "L FUEL TEMP", message: "Left fuel temp is greater than 60 deg. C.", level: "warning", on: (c) => c.e.airframeValid && c.e.fuelTempL > 60, off: (c) => c.e.fuelTempL < 58 },
  { id: "OIL PRES", text: "OIL PRES", message: "Engine oil pressure is less than 0.9 bar.", level: "warning", on: (c) => c.e.ecuValid && c.e.oilPress < 0.9, off: (c) => c.e.oilPress > 1.0, delay: 0.5 },
  { id: "OIL TEMP", text: "OIL TEMP", message: "Engine oil temp is greater than 140 deg. C.", level: "warning", on: (c) => c.e.ecuValid && c.e.oilTemp > 140, off: (c) => c.e.oilTemp < 138 },
  { id: "R FUEL TEMP", text: "R FUEL TEMP", message: "Right fuel temp is greater than 60 deg. C.", level: "warning", on: (c) => c.e.airframeValid && c.e.fuelTempR > 60, off: (c) => c.e.fuelTempR < 58 },
  { id: "STARTER", text: "STARTER", message: "Engine starter is engaged.", level: "warning", on: (c) => c.get("Starter") > 0.5, delay: 0.3 },
  // Cautions.
  { id: "COOL LVL", text: "COOL LVL", message: "Engine coolant level is low.", level: "caution", on: (c) => c.e.ecuValid && c.get("CoolantLow") > 0.5 },
  { id: "ECU A FAIL", text: "ECU A FAIL", message: "Engine ECU A has failed.", level: "caution", on: (c) => c.get("EcuAFail") > 0.5, delay: 0.3 },
  { id: "ECU B FAIL", text: "ECU B FAIL", message: "Engine ECU B has failed.", level: "caution", on: (c) => c.get("EcuBFail") > 0.5, delay: 0.3 },
  { id: "FUEL LOW", text: "FUEL LOW", message: "Left fuel quantity is low", level: "caution", on: (c) => c.e.airframeValid && c.e.fuelQtyL < 3, off: (c) => c.e.fuelQtyL > 3.3 },
  { id: "VOLTS LOW", text: "VOLTS LOW", message: "Bus voltage is less than 25 volts.", level: "caution", on: (c) => c.e.airframeValid && c.e.volts < 25, off: (c) => c.e.volts >= 25.3, delay: 2 },
  { id: "PITOT FAIL", text: "PITOT FAIL", message: "Pitot heat has failed.", level: "caution", on: (c) => c.get("PitotHeatFail") > 0.5 },
  { id: "PITOT HT OFF", text: "PITOT HT OFF", message: "Pitot heat is off.", level: "caution", on: (c) => c.get("PitotHeatOn") < 0.5 && c.get("PitotHeatFail") < 0.5 },
  // Advisories.
  { id: "GLOW ON", text: "GLOW ON", message: "Engine glow plug active.", level: "advisory", on: (c) => c.get("EcuPowered") > 0.5 && c.get("Glow") > 0, delay: 0.2 },
  { id: "FUEL XFER", text: "FUEL XFER", message: "Fuel transfer in progress", level: "advisory", on: (c) => c.get("FuelXfer") > 0.5, delay: 0.5 },
];
const CAS_BY_ID = new Map(CAS.map((d) => [d.id, d]));

interface Entry extends Alert {
  detail: string; // the Alerts window's message
  inactive?: boolean; // a system message whose condition has gone (grey until the window closes)
  seq: number;
}

const RANK: Record<AlertLevel, number> = { warning: 0, caution: 1, advisory: 2, message: 3 };

export class CasAlerts implements AlertsApi {
  active: Entry[] = [];
  private timers = new Map<string, number>(); // s each condition has held (or its clear has held, negative)
  private seq = 0;
  private preAck = false;
  private wasPowered = false;
  windowOpen = false;
  // Warnings acknowledged on the ground at a scenario start are taken as already seen.
  constructor(private app: App, private eng: EngineData) {}

  annunciations(): Alert[] {
    const cas = this.active.filter((a) => a.level !== "message");
    return cas.sort((a, b) => Number(a.ack) - Number(b.ack) || RANK[a.level] - RANK[b.level] || b.seq - a.seq);
  }
  messages(): Alert[] {
    return this.active.filter((a) => a.level === "message");
  }
  // Everything for the Alerts window: CAS by priority, then the messages, the newest first.
  windowList(): Entry[] {
    return [...this.active].sort((a, b) => RANK[a.level] - RANK[b.level] || Number(!!a.inactive) - Number(!!b.inactive) || b.seq - a.seq).slice(0, 64);
  }
  unacknowledged(): AlertLevel | null {
    for (const l of ["warning", "caution", "advisory", "message"] as AlertLevel[]) if (this.active.some((a) => a.level === l && !a.ack && !a.inactive)) return l;
    return null;
  }
  // Acknowledges the most severe level waiting.
  acknowledge(): void {
    const l = this.unacknowledged();
    if (!l) return;
    for (const a of this.active) if (a.level === l) a.ack = true;
    if (l === "warning") this.app.sys.audio.stopTone("warning");
  }
  acknowledgeAll() {
    for (const a of this.active) a.ack = true;
    this.app.sys.audio.stopTone("warning");
  }
  // Other modules post system messages: "TEXT – message" (or "TEXT - message"); the part before
  // the dash is the short text the cursor highlights. Posting again re-activates a message.
  post(id: string, text: string, level: AlertLevel): void {
    const a = this.active.find((x) => x.id === id);
    const [short, detail] = splitMessage(text);
    if (a) {
      const changed = a.text !== short || a.detail !== detail || a.inactive;
      a.text = short;
      a.detail = detail;
      if (changed && a.level === "message") {
        a.inactive = false;
        a.ack = false;
        a.seq = ++this.seq;
      }
      return;
    }
    this.add({ id, text: short, detail, level, ack: false, since: performance.now(), seq: ++this.seq });
  }
  // A CAS alert goes away; a system message turns grey (inactive) until the Alerts window closes,
  // and flashes "Message" again as its state changed.
  clear(id: string): void {
    const a = this.active.find((x) => x.id === id);
    if (!a) return;
    if (a.level === "message") {
      if (!a.inactive) {
        a.inactive = true;
        a.ack = this.windowOpen ? a.ack : false;
      }
      return;
    }
    this.active = this.active.filter((x) => x !== a);
    if (a.level === "warning" && !a.ack && !this.active.some((x) => x.level === "warning" && !x.ack)) this.app.sys.audio.stopTone("warning");
  }
  purgeInactive() {
    this.active = this.active.filter((a) => !a.inactive);
  }
  private add(e: Entry) {
    if (this.preAck) e.ack = true;
    this.active.push(e);
    if (e.ack) return;
    if (e.level === "warning") this.app.sys.audio.tone("warning");
    else if (e.level === "caution") this.app.sys.audio.tone("caution");
  }
  // After a scenario has placed the aircraft: what is present now counts as already acknowledged.
  scenarioStart() {
    this.active = this.active.filter((a) => a.level === "message");
    this.timers.clear();
    // Only when the scenario starts with the panel powered (a cold start's alerts are new).
    this.preAck = this.app.sys.sim.control("SBattery" as any) > 0.5;
    this.app.sys.audio.stopTone("warning");
  }

  update(dt: number): void {
    const s = this.app.sys;
    const powered = s.power.pfdOn ?? s.power.avionics;
    const ready = powered && (s.power.pfdReady ?? true) && (s.power.pfdPoweredS ?? 1000) > 3;
    if (!ready) {
      if (this.wasPowered) {
        this.active = [];
        this.timers.clear();
        this.app.sys.audio.stopTone("warning");
      }
      this.wasPowered = false;
      if ((s.power.pfdPoweredS ?? 1000) > 30 || !powered) this.preAck = false;
      return;
    }
    this.wasPowered = true;
    const sim = s.sim;
    const inputs: CasInputs = { get: (n) => sim.get(n as any), e: this.eng.r };
    for (const d of CAS) {
      const present = this.active.some((a) => a.id === d.id);
      let t = this.timers.get(d.id) ?? 0;
      if (!present) {
        t = d.on(inputs) ? t + dt : 0;
        if (t >= (d.delay ?? 1) || (this.preAck && d.on(inputs))) {
          this.add({ id: d.id, text: d.text, detail: d.message, level: d.level, ack: false, since: performance.now(), seq: ++this.seq });
          t = 0;
        }
      } else {
        const off = d.off ? d.off(inputs) : !d.on(inputs);
        t = off ? t + dt : 0;
        if (t >= 0.5) {
          this.clear(d.id);
          t = 0;
        }
      }
      this.timers.set(d.id, t);
    }
    this.preAck = false;
    // The warning tone runs while a warning waits (also once audio has been allowed to start).
    if (this.active.some((a) => a.level === "warning" && !a.ack)) s.audio.tone("warning");
  }
}

function splitMessage(text: string): [string, string] {
  const m = /^(.+?)\s+[–-]\s*(.+)$/.exec(text); // "XPDR1 PRES ALT –Transponder" has no space (sic)
  return m ? [m[1].trim(), m[2].trim()] : [text, ""];
}

// ---- The annunciation window (PFD, right of the VSI) ------------------------------------------
// x 879-1022, first line at y ~325, 19 px a line, the level's colour; unacknowledged items above a
// white rule, flashing in inverse video; the window grows downward.
export function drawAnnunciationWindow(ctx: Ctx, alerts: AlertsApi, now: number) {
  const list = alerts.annunciations();
  if (!list.length) return;
  const x = 878, y = 324, w = 144, rowH = 19;
  const unack = list.filter((a) => !a.ack);
  const ack = list.filter((a) => a.ack);
  const sep = unack.length && ack.length ? 3 : 0;
  const rows = Math.min(list.length, 18);
  const h = rows * rowH + sep + 3;
  ctx.save();
  ctx.fillStyle = "rgba(38,42,43,0.96)";
  ctx.fillRect(x, y, w, h);
  ctx.strokeStyle = "#3e4a52";
  ctx.lineWidth = 1;
  ctx.strokeRect(x + 0.5, y + 0.5, w - 1, h - 1);
  const flash = Math.floor(now / 500) % 2 === 0;
  let yy = y + 2;
  let n = 0;
  const row = (a: Alert, blinking: boolean) => {
    if (n++ >= rows) return;
    const color = a.level === "warning" ? P.red : a.level === "caution" ? P.yellow : P.white;
    if (blinking && flash) {
      ctx.fillStyle = color;
      ctx.fillRect(x + 2, yy, w - 4, rowH);
      text(ctx, a.text, x + 3, yy + rowH / 2 + 1, a.level === "warning" ? P.white : "#000", 19, "left", 400);
    } else text(ctx, a.text, x + 3, yy + rowH / 2 + 1, color, 19, "left", 400); // native p461: 19 px (ALTN FAIL 87 px wide)
    yy += rowH;
  };
  for (const a of unack) row(a, true);
  if (sep) {
    line(ctx, x + 1, yy + 1.5, x + w - 1, yy + 1.5, "#ffffff", 1);
    yy += sep;
  }
  for (const a of ack) row(a, false);
  ctx.restore();
}

// ---- The Alerts window (PFD lower right) --------------------------------------------------------
// x 720-1022, y 491-713: title "Alerts" in cyan, each alert "TEXT - message" in white wrapped to the
// width, a grey rule between alerts, a scroll bar; the FMS knob scrolls with a cursor on the text.
const WIN = { x: 720, y: 491, w: 302, h: 222 };
const SLOT = 63; // px an alert takes (up to two lines, 25 px apart; a third is clipped) (fig: 63 px pitch)
export function makeAlertsWindow(alerts: CasAlerts): (pfd: any) => PfdWindow {
  return () => {
    let top = 0;
    let cursor = -1; // index under the cursor, -1 none
    alerts.windowOpen = true;
    const visible = Math.floor((WIN.h - 30) / SLOT);
    const win: PfdWindow & { close?(): void } = {
      id: "alerts",
      close() {
        alerts.windowOpen = false;
        alerts.purgeInactive();
      },
      handle(ev: GduEvent): boolean {
        const n = alerts.windowList().length;
        if (ev.kind === "knob" && (ev.knob === "FMS_OUTER" || ev.knob === "FMS_INNER")) {
          if (!n) return true;
          cursor = Math.max(0, Math.min(n - 1, (cursor < 0 ? top - 1 : cursor) + Math.sign(ev.delta) + (cursor < 0 && ev.delta < 0 ? 1 : 0)));
          if (cursor < top) top = cursor;
          if (cursor >= top + visible) top = cursor - visible + 1;
          return true;
        }
        if (ev.kind === "key" && ev.key === "FMS_PUSH") {
          cursor = cursor < 0 && n ? top : -1;
          return true;
        }
        return false;
      },
      draw(ctx: Ctx) {
        const list = alerts.windowList();
        ctx.save();
        ctx.beginPath();
        ctx.roundRect(WIN.x + 1, WIN.y + 1, WIN.w - 2, WIN.h - 2, 7);
        ctx.fillStyle = "rgba(38,42,43,0.97)";
        ctx.fill();
        ctx.strokeStyle = "#c3c8cb";
        ctx.lineWidth = 2.5;
        ctx.stroke();
        text(ctx, "Alerts", WIN.x + WIN.w / 2, WIN.y + 14, P.cyan, 18, "center", 500);
        line(ctx, WIN.x + 3, WIN.y + 26.5, WIN.x + WIN.w - 3, WIN.y + 26.5, "#ffffff", 1);
        ctx.beginPath();
        ctx.rect(WIN.x + 2, WIN.y + 27, WIN.w - 4, WIN.h - 29);
        ctx.clip();
        if (top > Math.max(0, list.length - visible)) top = Math.max(0, list.length - visible);
        for (let i = top; i < list.length && i < top + visible + 1; i++) {
          const a = list[i];
          const y0 = WIN.y + 25 + (i - top) * SLOT;
          const color = a.inactive ? P.grey : P.white;
          const lines = wrapAlert(ctx, a.text, a.detail, WIN.w - 36);
          lines.forEach((ln, k) => {
            const ly = y0 + 12 + k * 25;
            if (k === 0) {
              font(ctx, 17, 400);
              const tw = ctx.measureText(a.text).width;
              if (i === cursor) {
                ctx.fillStyle = "#ffffff";
                ctx.fillRect(WIN.x + 8, ly - 11, tw + 4, 22);
                text(ctx, a.text, WIN.x + 10, ly, "#000", 17, "left", 400);
              } else text(ctx, a.text, WIN.x + 10, ly, color, 17, "left", 400);
              if (ln.length > a.text.length) text(ctx, ln.slice(a.text.length), WIN.x + 10 + tw, ly, color, 17, "left", 400);
            } else text(ctx, ln, WIN.x + 10, ly, color, 17, "left", 400);
          });
          line(ctx, WIN.x + 6, y0 + SLOT - 0.5, WIN.x + WIN.w - 12, y0 + SLOT - 0.5, "#6d7377", 1);
        }
        ctx.restore();
        // The scroll bar.
        const bx = WIN.x + WIN.w - 7, by = WIN.y + 32, bh = WIN.h - 51; // native p461: x 1015, arrows y 519-699
        line(ctx, bx + 0.5, by, bx + 0.5, by + bh, "#9aa0a4", 1);
        ctx.fillStyle = "#c9cdd0";
        ctx.beginPath();
        ctx.moveTo(bx + 0.5, by - 5);
        ctx.lineTo(bx - 2.5, by);
        ctx.lineTo(bx + 3.5, by);
        ctx.fill();
        ctx.beginPath();
        ctx.moveTo(bx + 0.5, by + bh + 5);
        ctx.lineTo(bx - 2.5, by + bh);
        ctx.lineTo(bx + 3.5, by + bh);
        ctx.fill();
        if (list.length > visible) {
          const th = Math.max(16, (bh * visible) / list.length);
          const ty = by + ((bh - th) * top) / Math.max(1, list.length - visible);
          ctx.fillStyle = "#d8dcdf";
          ctx.fillRect(bx - 2, ty, 5, th);
        }
      },
    };
    return win;
  };
}

// "ALTN FAIL - Engine alternator has failed." wrapped to the width (up to three lines).
function wrapAlert(ctx: Ctx, short: string, detail: string, width: number): string[] {
  font(ctx, 17, 400);
  const words = (detail ? `${short}  -  ${detail}` : short).split(/(\s+)/);
  const lines: string[] = [];
  let cur = "";
  for (const w of words) {
    const next = cur + w;
    if (cur && ctx.measureText(next.trimEnd()).width > width && w.trim()) {
      lines.push(cur.trimEnd());
      cur = w.trimStart();
    } else cur = next;
  }
  if (cur.trim()) lines.push(cur.trimEnd());
  // The short text never splits: the first line always starts with it. (A message without a short
  // title, "RAIM not available from FAF to MAP", simply wraps.)
  if (detail && !lines[0]?.startsWith(short)) lines.unshift(short);
  return lines.slice(0, 3);
}

export { CAS_BY_ID };
