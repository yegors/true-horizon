// The multi-function display: the engine strip down the left, the navigation data bar and page
// title across the top, the page area, the page group window, and the softkeys. Pages are
// registered by group; the FMS knobs move between them when the cursor is off.
//
// Rules the frame enforces for every page (PG §1 and §5, CRG "MFD page navigation"):
//   - cursor off: the large FMS knob changes the page group, the small knob the page in the group; the
//     page group window shows in the lower right while the knobs turn (3 s after the last click);
//   - cursor on: the page has the knobs (and ENT/CLR);
//   - MENU opens the page's menu ("No Options" when it has none); FMS push or CLR closes it;
//   - FPL shows the active flight plan, FPL again goes back; PROC opens the procedures window;
//   - CLR held two seconds returns to the Navigation Map;
//   - SK1 is "Engine" and SK12 "Checklist" unless the page puts something there itself.
import { Gdu } from "../gdu/gdu";
import { Level, Softkey } from "../gdu/softkeys";
import { GduEvent } from "../gdu/events";
import { COL, Ctx, SIZE, line, measure, rect, roundRect, runs, text } from "../gdu/draw";
import { TOP_H, drawComBox, drawNavBox } from "../gdu/bars";
import { Menu } from "../gdu/menu";
import { drawSoftkeyRow } from "../pfd/softbar";
import type { Facility } from "../nav/navdb";

// CHKLIST: the electronic checklists, reached with the large FMS knob as well as the Checklist
// softkey when a checklist file is loaded (PG p442).
export type GroupName = "Map" | "WPT" | "Aux" | "FPL" | "NRST" | "EIS" | "PROC" | "CHKLIST";
export const GROUPS: GroupName[] = ["Map", "WPT", "Aux", "FPL", "NRST", "EIS", "CHKLIST"];

export const PAGE = { x: 151, y: 55, w: 873, h: 683 };

// The order of the pages in each group as the unit lists them (pages registered with other names go
// after these, in registration order).
export const PAGE_ORDER: Partial<Record<GroupName, string[]>> = {
  Map: ["Navigation Map", "IFR/VFR Charts", "Traffic Map", "Stormscope", "Weather Data Link", "Weather Data Link (XM)", "Weather Data Link (FIS-B)", "Terrain-SVT", "Terrain Proximity"],
  WPT: ["Airport Information", "Intersection Information", "NDB Information", "VOR Information", "VRP Information", "User WPT Information"],
  Aux: ["Trip Planning", "Utility", "GPS Status", "System Setup", "XM Radio", "Satellite Phone", "Maintenance WiFi Setup", "System Status", "ADS-B Status", "Databases"],
  FPL: ["Active Flight Plan", "Flight Plan Catalog"],
  NRST: ["Nearest Airports", "Nearest Intersections", "Nearest NDB", "Nearest VOR", "Nearest VRP", "Nearest User WPTS", "Nearest Frequencies", "Nearest Airspaces"],
};

export interface MfdPage {
  group: GroupName;
  name: string; // "Navigation Map"
  title?(): string; // when the title changes with the view
  hidden?: boolean; // not in the knob rotation (PROC pages, Stored Flight Plan)
  softkeys(): Level;
  draw(ctx: Ctx, now: number): void;
  // True when the page used the event. Pages own the cursor (FMS_PUSH) and the knobs while it is on.
  handle(ev: GduEvent): boolean;
  menu?(): Menu | null;
  cursorActive?(): boolean;
  enter?(): void;
  leave?(): void;
  // Pages that fill the whole screen (the engine strip is hidden).
  fullWidth?: boolean;
  // The waypoint the page shows or has under its cursor: the Direct-to window opens on it.
  selectedWaypoint?(): Facility | null;
  // The name shown in the page group window when it differs from `name` (e.g. "Stormscope®").
  listName?: string;
  // True while the page's own softkey level fills all twelve keys (no Engine / Checklist), e.g. a
  // drafting window or a chart selection box with its blank softkeys.
  noFrameKeys?(): boolean;
}

// A full-screen state that comes before the pages (the power-up database page).
export interface MfdStartup {
  active(): boolean;
  draw(ctx: Ctx, now: number): void;
  handle(ev: GduEvent): boolean;
  softkeys(): Level;
}

export class Mfd extends Gdu {
  pages: MfdPage[] = [];
  current!: MfdPage;
  previous: MfdPage | null = null;
  groupWindowUntil = 0;
  menu: Menu | null = null;
  // The engine strip (EIS) and pop-ups are registered by their modules.
  eis: { draw(ctx: Ctx, now: number, full: boolean): void } | null = null;
  // A pop-up may bring its own softkeys (the new text message and incoming call pop-ups).
  popups: { active(): boolean; draw(ctx: Ctx, now: number): void; handle(ev: GduEvent): boolean; softkeys?(): Level }[] = [];
  // Drawn at the right of the page title: the envelope and ringing phone (Satellite Phone).
  titleIcons: ((ctx: Ctx, x: number, y: number, now: number) => void) | null = null;
  // A modal window (Direct-to, PROC menu...) that takes the knobs.
  modal: { draw(ctx: Ctx, now: number): void; handle(ev: GduEvent): boolean; softkeys?(): Level } | null = null;
  // The power-up page (pages module) and the boot splash before it.
  startup: MfdStartup | null = null;
  // What SK12 "Checklist" opens (pages module).
  openChecklist: (() => void) | null = null;
  checklistAvailable: () => boolean = () => !!this.openChecklist;
  private lastPageOf = new Map<GroupName, MfdPage>();
  private framelessLevel = false;
  private returnFromEngine: MfdPage | null = null;

  rootSoftkeys(): Level {
    return [];
  }
  register(p: MfdPage) {
    this.pages.push(p);
    if (!this.current) this.current = p;
    // The Navigation Map is the page the unit starts on.
    else if (p.group === "Map" && p.name === "Navigation Map" && this.current.group !== "Map") this.current = p;
  }
  groupPages(g: GroupName) {
    const order = PAGE_ORDER[g] ?? [];
    const rank = (p: MfdPage) => {
      const i = order.indexOf(p.name);
      return i < 0 ? order.length + this.pages.indexOf(p) : i;
    };
    return this.pages.filter((p) => p.group === g && !p.hidden).sort((a, b) => rank(a) - rank(b));
  }
  show(p: MfdPage, remember = true) {
    if (p === this.current) return;
    this.current.leave?.();
    if (remember) this.previous = this.current;
    this.current = p;
    this.menu = null;
    p.enter?.();
    this.softkeys.home();
    if (!p.hidden) this.lastPageOf.set(p.group, p);
  }
  find(group: GroupName, name: string) {
    return this.pages.find((p) => p.group === group && p.name === name);
  }
  showNamed(group: GroupName, name: string) {
    const p = this.find(group, name);
    if (p) this.show(p);
    return p;
  }
  // Back to the page shown before this one (the "Go Back" softkeys).
  back() {
    if (this.previous && this.previous !== this.current) this.show(this.previous, false);
  }

  handle(ev: GduEvent): boolean {
    const now = performance.now();
    if (this.startup?.active()) {
      this.startup.handle(ev);
      return true;
    }
    if (this.menu) {
      if (this.menu.closed) this.menu = null;
      else {
        if (this.menu.handle(ev)) {
          if (this.menu?.closed) this.menu = null;
          return true;
        }
        if (ev.kind === "key" && (ev.key === "MENU" || ev.key === "CLR" || ev.key === "FMS_PUSH")) {
          this.menu = null;
          return true;
        }
        if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) return true;
      }
    }
    if (this.modal) {
      if (this.modal.handle(ev)) return true;
      if (ev.kind === "key" && (ev.key.startsWith("SK") || (ev.key as string).startsWith("CHAR_"))) return false;
      if (ev.kind === "knob" && (ev.knob === "RANGE" || ev.knob === "PAN_X" || ev.knob === "PAN_Y")) {
        /* the map under a modal still zooms */
      } else return true;
    }
    for (const p of this.popups) if (p.active() && p.handle(ev)) return true;
    // The page group window goes as soon as the page takes the cursor.
    if (ev.kind === "key" && ev.key === "FMS_PUSH") this.groupWindowUntil = 0;
    if (this.current.handle(ev)) return true;
    if (ev.kind === "knob") {
      const cursor = this.current.cursorActive?.() ?? false;
      if (cursor) return false;
      if (ev.knob === "FMS_OUTER" || ev.knob === "FMS_INNER") {
        this.groupWindowUntil = now + 3000;
        if (ev.knob === "FMS_OUTER") {
          // The large knob changes group; the first detent moves too.
          const visible = GROUPS.filter((g) => this.groupPages(g).length);
          let gi = visible.indexOf(this.current.group as GroupName);
          if (gi < 0) gi = 0;
          gi = Math.max(0, Math.min(visible.length - 1, gi + Math.sign(ev.delta)));
          const pages = this.groupPages(visible[gi]);
          const last = this.lastPageOf.get(visible[gi]);
          const target = last && pages.includes(last) ? last : pages[0];
          if (target) this.show(target);
        } else {
          const pages = this.groupPages(this.current.group);
          let i = pages.indexOf(this.current);
          if (i < 0) i = 0;
          else i = Math.max(0, Math.min(pages.length - 1, i + Math.sign(ev.delta)));
          if (pages[i]) this.show(pages[i]);
        }
        this.lastPageOf.set(this.current.group, this.current);
        return true;
      }
      return false;
    }
    switch (ev.key) {
      case "MENU": {
        const m = this.current.menu?.();
        this.menu = m ?? new Menu("Page Menu", [{ label: "No Options", enabled: false }]);
        return true;
      }
      case "FPL": {
        if (this.current.group === "FPL" && this.previous) {
          this.show(this.previous, false);
        } else {
          const p = this.find("FPL", "Active Flight Plan");
          if (p) this.show(p);
        }
        return true;
      }
      case "PROC": {
        const open = this.sys.ext.procKey as ((d: "PFD" | "MFD") => void) | undefined;
        if (open) open("MFD");
        else {
          const p = this.pages.find((x) => x.group === "PROC");
          if (p) this.show(p);
        }
        return true;
      }
      case "DIRECT": {
        // The Direct To window (FMS module), on the waypoint this page shows or points at.
        const open = this.sys.ext.directKey as ((d: "PFD" | "MFD") => void) | undefined;
        if (!open) return false;
        open("MFD");
        return true;
      }
      case "CLR_HOLD": {
        // Holding CLR returns to the Navigation Map.
        const p = this.find("Map", "Navigation Map");
        if (p) this.show(p);
        return true;
      }
    }
    return false;
  }

  // The page's softkeys with the frame's own in the corners: SK1 Engine, SK12 Checklist.
  private frameSoftkeys(level: Level): Level {
    const out = level.slice(0, 12);
    while (out.length < 12) out.push(null);
    if (this.current.group === "EIS") return out;
    if (this.framelessLevel) return out;
    if (!out[0] && this.softkeys.stack.length === 0) {
      const eis = this.groupPages("EIS")[0];
      out[0] = {
        label: "Engine",
        disabled: () => !eis,
        press: () => {
          if (!eis) return;
          this.returnFromEngine = this.current;
          this.show(eis);
        },
      } as Softkey;
    }
    if (!out[11] && this.softkeys.stack.length === 0) {
      out[11] = { label: "Checklist", disabled: () => !this.checklistAvailable(), press: () => this.openChecklist?.() };
    }
    return out;
  }

  drawScreen(ctx: Ctx, now: number) {
    const s = this.sys;
    this.gl.style.visibility = "hidden";
    ctx.fillStyle = "#000";
    ctx.fillRect(0, 0, 1024, 768);
    if (!s.power.mfdReady) {
      this.drawBoot(ctx, (performance.now() - s.power.bootedAt) / 1000, []);
      return;
    }
    if (this.startup?.active()) {
      this.startup.draw(ctx, now);
      const sk = this.startup.softkeys();
      this.softkeys.root = sk;
      this.softkeys.stack = [];
      drawSoftkeyRow(ctx, this.softkeys, now); // the same key faces as the PFD (native p478)
      return;
    }
    // The page.
    ctx.save();
    this.current.draw(ctx, now);
    ctx.restore();
    // Engine strip.
    if (!this.current.fullWidth) {
      rect(ctx, 0, TOP_H, PAGE.x - 1, 742 - TOP_H, "#000");
      // Native figures (p478, EIS page): a 1 px white line at x 150 from under the data bar down
      // to the softkeys.
      rect(ctx, PAGE.x - 1, Math.ceil(TOP_H), 1, 738 - Math.ceil(TOP_H), "#f9fdfc");
      this.eis?.draw(ctx, now, false);
    }
    for (const p of this.popups) if (p.active()) p.draw(ctx, now);
    // Top bars.
    drawNavBox(ctx, { radios: s.radios, navSourceIndex: s.cdi.source === "NAV1" ? 0 : s.cdi.source === "NAV2" ? 1 : null, navIdents: s.nav.rx.map((r) => r.ident), now, comReceive: [false, false] });
    drawComBox(ctx, { radios: s.radios, navSourceIndex: null, navIdents: [], now, comReceive: [false, false] });
    this.drawDataBar(ctx);
    if (this.modal) this.modal.draw(ctx, now);
    if (now < this.groupWindowUntil) this.drawGroupWindow(ctx);
    if (this.menu) {
      if (this.menu.closed) this.menu = null;
      else drawPageMenu(ctx, this.menu, now);
    }
    // Softkeys: a modal's own, a pop-up's, else the page's.
    const pop = this.popups.find((p) => p.softkeys && p.active());
    const level = this.modal?.softkeys?.() ?? pop?.softkeys?.() ?? this.current.softkeys();
    this.framelessLevel = !this.modal?.softkeys && (!!pop || !!this.current.noFrameKeys?.());
    if (pop && this.softkeys.stack.length) this.softkeys.home();
    if (this.softkeys.stack.length === 0) this.softkeys.root = this.frameSoftkeys(level);
    drawSoftkeyRow(ctx, this.softkeys, now); // the same key faces as the PFD (native p478)
  }

  drawDataBar(ctx: Ctx) {
    const s = this.sys;
    // Native figures (p478, EIS page): the bar fills x 250-773 between the NAV and COM boxes and shares
    // their edges; no top edge; fields every 128 px from x 254, the label regular white, the value
    // 35 px after the field start whatever the label's width, units small.
    const x = 250.5, w = 523;
    const g = ctx.createLinearGradient(0, 0, 0, TOP_H);
    g.addColorStop(0, "#2b3034");
    g.addColorStop(1, "#2e3641");
    ctx.fillStyle = g;
    ctx.beginPath();
    ctx.roundRect(x, -2, w, TOP_H + 2, [0, 0, 8, 8]);
    ctx.fill();
    ctx.strokeStyle = "#62696f";
    ctx.lineWidth = 1;
    ctx.stroke();
    // The shared side edges read lighter (#80848d) where the two boxes' edges coincide.
    line(ctx, 250.5, 0, 250.5, TOP_H - 8, "#80848d", 1);
    line(ctx, 773.5, 0, 773.5, TOP_H - 8, "#80848d", 1);
    const fields = s.settings.sys.mfdDataBar;
    const dr = s.sensors.gps.dr;
    fields.forEach((f, i) => {
      // Dead reckoning: GPS-derived values amber; DTK, TAS and the non-GPS ones stay magenta (PG Fig 5-84).
      const vc = dr && !["DTK", "TAS", "ISA", "FOB", "END", "FLT"].includes(f) ? COL.yellow : COL.magenta;
      const [label, value0, unit0] = dataField(s, f);
      const fx = 254 + i * 128;
      // A true course's "T" is drawn small, like a unit.
      let value = value0, unit = unit0;
      if (!unit && /°T$/.test(value)) {
        value = value.slice(0, -1);
        unit = "T";
      }
      text(ctx, label, fx - 1, 21, "#fff", 16, "left", 400, "alphabetic");
      const vx = Math.max(fx + 35, fx + measure(ctx, label, 16, 400) + 4);
      if (value.includes("_")) {
        // Dashed-out value: separate 10 x 2 px dashes at a 12.7 px pitch (native "___°T", "__:__").
        let at = vx - 1;
        for (const c of value) {
          if (c === "_") {
            rect(ctx, Math.round(at), 19, 10, 2, vc);
            at += 12.7;
          } else at += runs(ctx, [[c, vc, 20, 400]], at + (c === ":" ? -1.5 : 1), 21, "left") + (c === ":" ? -0.5 : 1);
        }
        if (unit) runs(ctx, [[unit, vc, 15, 400]], at, 21, "left");
      } else runs(ctx, [[value, vc, 20, 400], [unit, vc, 15, 400]], vx, 21, "left");
    });
    const title = this.current.title?.() ?? `${this.current.group} – ${this.current.name}`;
    text(ctx, title, 511.5, 48, "#5ff4f6", 20, "center", 500, "alphabetic");
    this.titleIcons?.(ctx, x + w - 22, 41, performance.now());
  }

  // The page group window: the current group's pages, then the group tabs (PG p43-44, Figure 1-x,
  // measured from its 1.72x callout): an opaque window on the softkeys' top edge at x 770-1024, pages
  // listed at a 20 px pitch (16 px, the current one cyan, the others grey), a rule 25 px above the
  // bottom broken by the current group's tab (sides slanting in 5 px towards the bottom), the group
  // names in one row (16 px).
  drawGroupWindow(ctx: Ctx) {
    const pages = this.groupPages(this.current.group);
    const groups = GROUPS.filter((g) => this.groupPages(g).length);
    const pitch = 20.06, bottom = 738, sepY = 712.5, lastBase = 705.4;
    const names = pages.map((p) => p.listName ?? p.name);
    const listW = Math.max(...names.map((n) => measure(ctx, n, 16, 500)));
    // The width the group row takes, laid out exactly as drawn below (all six tabs fit: "Map WPT Aux
    // FPL NRST EIS", Fig 1-11).
    let tabsW = 8.5 - 2 + 6;
    for (const g of groups) tabsW += g === this.current.group ? measure(ctx, g, 16, 500) + 17 : measure(ctx, g, 16, 500) + measure(ctx, " ", 16, 500) + 2;
    const x0 = Math.floor(Math.min(770, 1024 - Math.max(listW + 18, tabsW))) + 0.5;
    const firstBase = lastBase - (pages.length - 1) * pitch;
    const y0 = Math.round(firstBase - 26) + 0.5;
    ctx.fillStyle = "#262a2b";
    ctx.fillRect(x0, y0, 1024 - x0, bottom - y0);
    ctx.strokeStyle = "#6d7275";
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(x0, bottom);
    ctx.lineTo(x0, y0);
    ctx.lineTo(1024, y0);
    ctx.stroke();
    const lx = x0 + 8.5;
    names.forEach((n, i) => text(ctx, n, lx, firstBase + i * pitch, pages[i] === this.current ? "#5ff4f6" : "#8f9295", 16, "left", 500, "alphabetic"));
    // The group row.
    let gx = lx - 2;
    ctx.strokeStyle = "#5a5e61";
    ctx.beginPath();
    ctx.moveTo(x0, sepY);
    for (const g of groups) {
      const cur = g === this.current.group;
      const gw = measure(ctx, g, 16, 500);
      if (cur) {
        ctx.lineTo(gx, sepY);
        ctx.moveTo(gx, sepY);
        ctx.lineTo(gx + 5, bottom);
        ctx.moveTo(gx + gw + 15, sepY);
        ctx.lineTo(gx + gw + 10, bottom);
        ctx.moveTo(gx + gw + 15, sepY);
        text(ctx, g, gx + 7.5, 731.6, "#5ff4f6", 16, "left", 500, "alphabetic");
        gx += gw + 17;
      } else {
        text(ctx, g, gx + 1, 731.6, "#8f9295", 16, "left", 500, "alphabetic");
        gx += gw + measure(ctx, " ", 16, 500) + 2;
      }
    }
    ctx.lineTo(1024, sepY);
    ctx.stroke();
  }
}

import type { Sys } from "../sys/contracts";
import { dataBarField } from "../pages/databar";

// The MFD's Page Menu window (PG Fig 8-24, 8-34): the title, an "Options" box showing eight items at a
// time with a scroll bar, greyed items that do not apply, and the footer telling how to close it.
export function drawPageMenu(ctx: Ctx, m: Menu, now: number) {
  void now;
  const VIS = 8, rowH = 25;
  const x = m.x, w = m.w, y = m.y;
  const n = m.items.length;
  const vis = Math.min(VIS, n);
  const mm = m as Menu & { first?: number };
  let first = mm.first ?? 0;
  if (m.index < first) first = m.index;
  if (m.index >= first + vis) first = m.index - vis + 1;
  first = Math.max(0, Math.min(first, n - vis));
  mm.first = first;
  const boxY = y + 40, boxH = vis * rowH + 14;
  const h = boxY - y + boxH + 62;
  roundRect(ctx, x, y, w, h, 6, "#3a3f44", "#9aa4ad", 2);
  text(ctx, m.title, x + w / 2, y + 18, "#fff", 18, "center", 500);
  // The Options box.
  roundRect(ctx, x + 12.5, boxY + 0.5, w - 25, boxH, 7, "#1b1f23", "#8e9ba3", 1.2);
  rect(ctx, x + 24, boxY - 3, measure(ctx, "Options", 15, 500) + 8, 6, "#1b1f23");
  text(ctx, "Options", x + 28, boxY + 1, "#fff", 15, "left", 500);
  for (let k = 0; k < vis; k++) {
    const i = first + k;
    const it = m.items[i];
    const iy = boxY + 8 + k * rowH;
    if (it.separator) {
      line(ctx, x + 22, iy + rowH / 2, x + w - 30, iy + rowH / 2, "#56606a", 1);
      continue;
    }
    const enabled = it.enabled !== false;
    const sel = i === m.index;
    if (sel) rect(ctx, x + 18, iy, w - 46, rowH - 1, "#9fdcdc");
    text(ctx, it.label, x + 22, iy + rowH / 2 + 1, sel ? "#000" : enabled ? "#fff" : "#6b7075", 19, "left", 500);
  }
  if (n > vis) {
    const sx = x + w - 22, sy = boxY + 8, sh = vis * rowH;
    line(ctx, sx + 2, sy, sx + 2, sy + sh, "#59626a", 2);
    const th = Math.max(16, (sh * vis) / n);
    const ty = sy + ((sh - th) * first) / Math.max(1, n - vis);
    roundRect(ctx, sx, ty, 4, th, 2, "#d0d6da");
  }
  text(ctx, "Press the FMS CRSR knob to return to", x + w / 2, y + h - 40, "#fff", 18, "center", 400);
  text(ctx, "base page", x + w / 2, y + h - 17, "#fff", 18, "center", 400);
}
// One field of the navigation data bar: label, value, unit.
export function dataField(s: Sys, f: string): [string, string, string] {
  return dataBarField(s, f);
}
