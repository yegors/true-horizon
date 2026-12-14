// The AHRS magnetic variation database update (PG p462-463): when the navigation database carries a
// newer magnetic variation model than the GRS's, the MFD asks at startup, on the Navigation Map,
// whether to update it; OK uploads it with a progress window. The simulated GRS 79 holds the newer
// model already unless the instructor marks it old (ext.grsMvDbOld = true, or the "mvdb" scenario
// hook), so the prompt shows only when asked for. The upload time is our own [EST].
import type { App } from "../app";
import type { GduEvent } from "../gdu/events";
import type { Level } from "../gdu/softkeys";
import { Ctx, SIZE, rect, roundRect, text } from "../gdu/draw";
import { UI, button } from "./ui";

const UPLOAD_S = 40; // [EST]

export class MvDbUpdate {
  phase: "idle" | "ask" | "upload" = "idle";
  choice = 0; // 0 OK, 1 CANCEL
  progress = 0;
  from = 2020; // [EST] years
  to = 2025;
  constructor(public app: App) {}

  // After the power-up page: ask if the GRS's model is older than the navigation database's.
  check() {
    const s = this.app.sys;
    if (!s.ext.grsMvDbOld || this.phase !== "idle") return;
    this.phase = "ask";
    this.choice = 0;
    this.app.mfd.modal = this;
  }
  close() {
    this.phase = "idle";
    if (this.app.mfd.modal === this) this.app.mfd.modal = null;
  }
  update(dt: number) {
    if (this.phase !== "upload") return;
    this.progress = Math.min(100, this.progress + (100 / UPLOAD_S) * dt);
    if (this.progress >= 100) {
      this.app.sys.ext.grsMvDbOld = false;
      this.close();
    }
  }
  softkeys(): Level {
    return Array(12).fill(null);
  }
  handle(ev: GduEvent): boolean {
    if (this.phase === "upload") return ev.kind === "key" ? ev.key !== "MENU" : ev.knob.startsWith("FMS");
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      this.choice = ev.delta > 0 ? 1 : 0;
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      if (this.choice === 0) {
        this.phase = "upload";
        this.progress = 0;
      } else this.close();
      return true;
    }
    if (ev.kind === "key" && ev.key === "CLR") {
      this.close();
      return true;
    }
    return ev.kind === "key" ? ev.key !== "MENU" && !ev.key.startsWith("SK") : false;
  }
  draw(ctx: Ctx, _now: number) {
    const x = 352, y = 300, w = 520;
    if (this.phase === "ask") {
      const h = 132;
      roundRect(ctx, x, y, w, h, 6, "#2a2f34", "#9aa4ad", 2);
      text(ctx, "GRS1 MV DB Update Available:", x + w / 2, y + 30, "#fff", SIZE.body, "center");
      text(ctx, `Update from ${this.from} to ${this.to}?`, x + w / 2, y + 58, "#fff", SIZE.body, "center");
      button(ctx, "OK", x + w / 2 - 110, y + 100, this.choice === 0, true, SIZE.label);
      button(ctx, "CANCEL", x + w / 2 + 40, y + 100, this.choice === 1, true, SIZE.label);
    } else if (this.phase === "upload") {
      const h = 120;
      roundRect(ctx, x, y, w, h, 6, "#2a2f34", "#9aa4ad", 2);
      text(ctx, "Uploading GRS1 Mag Var Database", x + w / 2, y + 28, "#fff", SIZE.body, "center");
      const bx = x + 40, bw = w - 80, by = y + 52;
      rect(ctx, bx, by, bw, 26, "#000");
      rect(ctx, bx, by, (bw * this.progress) / 100, 26, UI.cyan);
      text(ctx, "UPLOADING", bx + bw / 2, by + 13, this.progress > 45 ? "#000" : "#fff", SIZE.small, "center");
      text(ctx, `${this.progress.toFixed(1)}%`, x + w / 2, y + 98, "#fff", SIZE.label, "center");
    }
  }
}
