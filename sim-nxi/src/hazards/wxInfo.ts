// The Information window the weather products open (ENT with the map pointer on a METAR, SIGMET,
// AIRMET, TFR, PIREP...): the product's full text in a group box, scrolled with the FMS knobs; the
// FMS knob push, CLR or ENT closes it. One window for every MFD map (registered as an MFD pop-up).
import type { GduEvent } from "../gdu/events";
import { COL, Ctx, SIZE, line, rect, roundRect, text, groupBox } from "../gdu/draw";

export interface InfoSection {
  title: string;
  lines: string[];
  color?: string;
  fixed?: boolean; // a small box above the scrolling one (Location, Age)
}

class WxInfo {
  sections: InfoSection[] | null = null;
  footer = "Press the FMS CRSR knob to return to base page";
  buttons: string[] = [];
  scroll = 0;
  cursor = 0;

  open(sections: InfoSection[], footer?: string, buttons: string[] = []) {
    this.sections = sections;
    this.footer = footer ?? "Press the FMS CRSR knob to return to base page";
    this.buttons = buttons;
    this.scroll = 0;
    this.cursor = 0;
  }
  close() {
    this.sections = null;
  }
  // The pop-up of choices ENT opens on some products (a TFR: 'Review Airspaces', PG p302): the FMS
  // knob moves, ENT chooses, CLR or the FMS knob push closes it.
  choice: { items: string[]; index: number; then: (i: number) => void } | null = null;
  pick(items: string[], then: (i: number) => void) {
    this.choice = { items, index: 0, then };
  }
  active() {
    return this.sections !== null || this.choice !== null;
  }
  private main(): InfoSection | undefined {
    return this.sections?.find((s) => !s.fixed);
  }
  handle(ev: GduEvent): boolean {
    const c = this.choice;
    if (c) {
      if (ev.kind === "knob") {
        if (ev.knob !== "FMS_INNER" && ev.knob !== "FMS_OUTER") return false;
        c.index = Math.max(0, Math.min(c.items.length - 1, c.index + Math.sign(ev.delta)));
        return true;
      }
      if (ev.key === "ENT") {
        this.choice = null;
        c.then(c.index);
        return true;
      }
      if (ev.key === "FMS_PUSH" || ev.key === "CLR" || ev.key === "MENU") {
        this.choice = null;
        return true;
      }
      return false;
    }
    if (!this.sections) return false;
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER") {
        const n = this.main()?.lines.length ?? 0;
        this.cursor = Math.max(0, Math.min(Math.max(0, n - 1), this.cursor + Math.sign(ev.delta)));
        if (this.cursor < this.scroll) this.scroll = this.cursor;
        if (this.cursor >= this.scroll + this.visible()) this.scroll = this.cursor - this.visible() + 1;
        return true;
      }
      return false; // the range knob still zooms the map under it
    }
    if (ev.key === "FMS_PUSH" || ev.key === "CLR" || ev.key === "ENT" || ev.key === "MENU") {
      this.close();
      return true;
    }
    return false;
  }
  private visible() {
    const fixedH = (this.sections ?? []).filter((s) => s.fixed).reduce((a, s) => a + s.lines.length * 20 + 30, 0);
    return Math.floor((560 - fixedH - (this.buttons.length ? 40 : 0)) / 20);
  }

  draw(ctx: Ctx, now: number) {
    const c = this.choice;
    if (c) {
      const x = 700, y = 120, w = 316, h = 66 + c.items.length * 24;
      roundRect(ctx, x, y, w, h, 6, "rgba(22,26,32,0.97)", "#8f9aa6", 2);
      groupBox(ctx, x + 10, y + 18, w - 20, c.items.length * 24 + 14, "Options");
      c.items.forEach((it, i) => {
        const iy = y + 38 + i * 24;
        if (i === c.index) rect(ctx, x + 16, iy - 10, w - 32, 21, COL.cyan);
        text(ctx, it, x + 22, iy, i === c.index ? "#000" : "#fff", SIZE.small, "left", 500);
      });
      text(ctx, "Press the FMS CRSR knob to return to base page", x + w / 2, y + h - 12, "#fff", 12, "center", 400);
      return;
    }
    if (!this.sections) return;
    void now;
    const x = 700, y = 120, w = 316, h = 610;
    roundRect(ctx, x, y, w, h, 6, "rgba(22,26,32,0.97)", "#8f9aa6", 2);
    text(ctx, "Information", x + w / 2, y + 15, "#fff", SIZE.label, "center", 500);
    line(ctx, x + 8, y + 29, x + w - 8, y + 29, "#56606a", 1);
    let yy = y + 46;
    const fixed = this.sections.filter((s) => s.fixed);
    // Location and Age side by side when both are there.
    if (fixed.length) {
      const fw = (w - 24 - (fixed.length - 1) * 8) / fixed.length;
      const fh = Math.max(...fixed.map((s) => s.lines.length)) * 20 + 14;
      fixed.forEach((s, i) => {
        const fx = x + 12 + i * (fw + 8);
        groupBox(ctx, fx, yy, fw, fh, s.title);
        s.lines.forEach((l, j) => text(ctx, l, fx + fw / 2, yy + 18 + j * 20, COL.cyan, SIZE.small, "center", 500));
      });
      yy += fh + 20;
    }
    const m = this.main();
    if (m) {
      const vis = this.visible();
      const bh = y + h - 40 - (this.buttons.length ? 40 : 0) - yy;
      groupBox(ctx, x + 12, yy, w - 24, bh, m.title);
      const shown = m.lines.slice(this.scroll, this.scroll + vis);
      shown.forEach((l, i) => {
        const ly = yy + 18 + i * 20;
        const sel = this.scroll + i === this.cursor;
        if (sel && l) rect(ctx, x + 18, ly - 9, w - 36 - 8, 18, COL.cyan);
        text(ctx, l, x + 22, ly, sel && l ? "#000" : m.color ?? "#fff", SIZE.small, "left", 500);
      });
      // Scroll bar.
      if (m.lines.length > vis) {
        const sx = x + w - 22, sy = yy + 8, sh = bh - 16;
        rect(ctx, sx, sy, 5, sh, "#2a3038");
        const th = Math.max(16, (sh * vis) / m.lines.length);
        rect(ctx, sx, sy + ((sh - th) * this.scroll) / Math.max(1, m.lines.length - vis), 5, th, "#c0c6cc");
      }
      yy += bh + 8;
    }
    for (const b of this.buttons) {
      roundRect(ctx, x + w / 2 - 80, yy, 160, 26, 5, "#2b2e33", "#6f7a86", 1);
      text(ctx, b, x + w / 2, yy + 13, "#fff", SIZE.small, "center", 500);
      yy += 32;
    }
    line(ctx, x + 8, y + h - 30, x + w - 8, y + h - 30, "#56606a", 1);
    text(ctx, this.footer, x + w / 2, y + h - 15, "#fff", 12, "center", 400);
  }
}

export const wxInfo = new WxInfo();
