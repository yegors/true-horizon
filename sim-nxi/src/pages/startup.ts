// The MFD power-up page: after the boot splash the MFD lists the system software, the crew profile
// and the databases with their cycles and dates, and waits for ENT or the rightmost softkey
// ("Continue"). It comes back each time the avionics are switched on. Warm scenarios start past it.
import type { App } from "../app";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import type { MfdStartup } from "../mfd/mfd";
import { Ctx, SIZE, line, measure, rect, text } from "../gdu/draw";
import { UI } from "./ui";
import { databases, dbIcon } from "./aux-pages";
import { fmtDate } from "./ui";

export class PowerUpPage implements MfdStartup {
  acked = true;
  constructor(public app: App) {}
  active() {
    return !this.acked && this.app.sys.power.mfdReady;
  }
  ack() {
    this.acked = true;
    const nav = this.app.mfd.find("Map", "Navigation Map");
    if (nav) this.app.mfd.show(nav, false);
  }
  softkeys(): Level {
    return [null, null, null, null, null, null, null, null, null, null, null, { label: "Continue", press: () => this.ack() }];
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "key" && (ev.key === "ENT" || ev.key === "SK12")) {
      this.ack();
      return true;
    }
    return true;
  }
  draw(ctx: Ctx, _now: number) {
    const s = this.app.sys;
    rect(ctx, 0, 0, 1024, 738, "#000");
    // Title (our own lettering, no manufacturer artwork).
    text(ctx, "G1000 NXi", 512, 58, "#fff", 40, "center", 300);
    text(ctx, "Diamond DA40 NG", 512, 96, UI.label, SIZE.label, "center");
    line(ctx, 160, 118, 864, 118, "#3a4044", 1);
    text(ctx, "System Software Version 2421.00", 512, 142, "#fff", SIZE.label, "center"); // [EST]
    text(ctx, `Crew Profile: ${s.settings.sys.crewProfile ?? "DEFAULT PROFILE"}`, 512, 168, "#fff", SIZE.label, "center");
    const now = s.time.utc.getTime();
    const dbs = databases(s);
    const col = (i: number) => (i % 2 === 0 ? 140 : 540);
    dbs.forEach((d, i) => {
      const x = col(i), y = 214 + Math.floor(i / 2) * 82;
      const expired = !!d.expires && d.expires.getTime() < now;
      const c = expired ? UI.amber : "#fff";
      dbIcon(ctx, d.icon, x + 14, y + 4);
      text(ctx, d.name === "FliteCharts" ? "FliteCharts Data:" : `${d.name}${d.effective ? "" : ` ${d.version ?? d.cycle}`}`, x + 36, y, c, SIZE.label, "left");
      if (d.name === "FliteCharts") {
        text(ctx, "└", x + 40, y + 24, c, SIZE.label, "left");
        // Expired charts stay usable for a grace period ("Disables"), then are disabled (yellow). [EST: 28 days]
        const disables = d.expires ? new Date(d.expires.getTime() + 28 * 86400e3) : null;
        const off = !!disables && disables.getTime() < now;
        const line2 = !d.expires ? "N/A" : off ? "Disabled" : expired ? `Disables ${fmtLong(disables!)}` : `Expires ${fmtLong(d.expires)}`;
        text(ctx, line2, x + 60, y + 24, off ? UI.amber : "#fff", SIZE.label, "left");
      } else if (d.effective) {
        text(ctx, `Region ${d.region}   Cycle ${d.cycle}`, x + 36, y + 22, c, SIZE.small, "left");
        // A database loaded before its effective date shows its expiration date in amber (PG p459).
        const early = d.effective.getTime() > now;
        const eff = `Effective ${fmtDate(d.effective)}   `;
        text(ctx, eff, x + 36, y + 42, c, SIZE.small, "left");
        text(ctx, `Expires ${d.expires ? fmtDate(d.expires) : "----"}`, x + 36 + measure(ctx, eff, SIZE.small), y + 42, early ? UI.amber : c, SIZE.small, "left");
      } else text(ctx, `Region ${d.region}`, x + 36, y + 22, c, SIZE.small, "left");
    });
    const chartsExpired = dbs.some((d) => d.name === "FliteCharts" && d.expires && d.expires.getTime() < now);
    if (chartsExpired) text(ctx, "Chart data is out of date!", 512, 560, UI.amber, SIZE.label, "center");
    // "Ready" for a valid file is our own wording [EST]; "Invalid" and "N/A" are the guide's (p442).
    const ck = (s.ext.checklistFile?.() ?? "valid") as string;
    text(ctx, `Checklist File: ${ck === "invalid" ? "Invalid" : ck === "none" ? "N/A" : "Ready"}`, 512, 590, "#fff", SIZE.label, "center");
    text(ctx, "Navigation data: FAA CIFP. Charts: FAA d-TPP. Simulator use only.", 512, 640, UI.label, SIZE.small, "center");
    text(ctx, "Press the ENT key to continue", 512, 700, UI.cyan, SIZE.body, "center");
  }
}
function fmtLong(d: Date) {
  const M = ["JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"];
  return `${String(d.getUTCDate()).padStart(2, "0")}-${M[d.getUTCMonth()]}-${d.getUTCFullYear()}`;
}
