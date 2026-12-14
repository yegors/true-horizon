// The MFD's electronic checklists (SK12 "Checklist"): Group and Checklist fields at the top, the items
// below. The highlighted item is checked with ENT (or "Check") and the highlight moves on; CLR (or
// "Uncheck") unchecks it. Under the last item: "*Checklist Finished*" (green) or "*Checklist Not
// Finished*" (yellow) and "Go To Next Checklist?". "Emergency" jumps to the emergency group; "Exit"
// returns to the page the checklists were opened from. The checked state is kept until power-off.
import type { App } from "../app";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import type { MfdPage } from "../mfd/mfd";
import { Menu } from "../gdu/menu";
import { Dropdown } from "./dropdown";
import { Ctx, SIZE, line, measure, rect, roundRect, text } from "../gdu/draw";
import { UI, pageBackground, scrollFirst, scrollbar } from "./ui";
import { CHECKLISTS, ChecklistDef } from "./checklist-data";

interface Row {
  kind: "item" | "note" | "cond";
  a: string;
  b: string;
}
function rowsOf(l: ChecklistDef): Row[] {
  return l.items.map((s) => {
    if (s.startsWith("> ")) return { kind: "note", a: s.slice(2), b: "" };
    if (s.startsWith("# ")) return { kind: "cond", a: s.slice(2), b: "" };
    const [a, b] = s.split("|");
    return { kind: "item", a, b: b ?? "" };
  });
}

export class ChecklistPage implements MfdPage {
  group = "CHKLIST" as const;
  name = "Checklist";
  fullWidth = false;
  // The checklist file was read (index.ts); without one the page is not in the knob rotation.
  available: () => boolean = () => true;
  get hidden() {
    return !this.available();
  }
  // The normal checklist shown when EMER was pressed (the Return softkey goes back to it).
  private beforeEmer: { g: number; l: number; sel: number } | null = null;
  private opening = false;
  g = 0;
  l = 0;
  sel = 0; // row index; -2 = Group field, -1 = Checklist field, rows.length = "Go To Next Checklist?"
  first = 0;
  checked = new Map<string, Set<number>>();
  groupDD: Dropdown;
  listDD: Dropdown;
  returnTo: MfdPage | null = null;
  constructor(public app: App) {
    this.groupDD = new Dropdown(() => CHECKLISTS.map((g) => g.name), () => this.g, (i) => this.select(i, 0));
    this.listDD = new Dropdown(() => CHECKLISTS[this.g].lists.map((l) => l.name), () => this.l, (i) => this.select(this.g, i));
  }
  title() {
    return "Checklist";
  }
  key() {
    return `${this.g}/${this.l}`;
  }
  list() {
    return CHECKLISTS[this.g].lists[this.l];
  }
  rows() {
    return rowsOf(this.list());
  }
  done(): Set<number> {
    const k = this.key();
    let s = this.checked.get(k);
    if (!s) this.checked.set(k, (s = new Set()));
    return s;
  }
  finished() {
    const d = this.done();
    return this.rows().every((r, i) => r.kind !== "item" || d.has(i));
  }
  select(g: number, l: number) {
    this.g = g;
    this.l = l;
    this.first = 0;
    this.sel = this.firstOpen();
  }
  firstOpen() {
    const d = this.done();
    const rows = this.rows();
    const i = rows.findIndex((r, k) => r.kind === "item" && !d.has(k));
    return i < 0 ? rows.length : i;
  }
  next() {
    const G = CHECKLISTS[this.g];
    if (this.l + 1 < G.lists.length) this.select(this.g, this.l + 1);
    else if (this.g + 1 < CHECKLISTS.length && !G.emergency) this.select(this.g + 1, 0);
  }
  // Moves the highlight to the next row that can be selected (items, the end line, the fields).
  step(d: number) {
    const rows = this.rows();
    let i = this.sel;
    for (;;) {
      i += Math.sign(d);
      if (i < -2) return;
      if (i > rows.length) return;
      if (i < 0 || i === rows.length || rows[i].kind === "item") break;
    }
    this.sel = i;
  }
  // The item after the selected one (the box moves on as items are checked), or -1 on the last.
  private nextItem(): number {
    const rows = this.rows();
    for (let i = this.sel + 1; i < rows.length; i++) if (rows[i].kind === "item") return i;
    return -1;
  }
  // ENT / Check on an item (PG p442 steps 6-9): an open item is checked and the box moves to the next
  // item (it stays on the last one); ENT on a checked item moves on, from the last item to
  // "Go To Next Checklist?".
  check() {
    const rows = this.rows();
    if (this.sel < 0 || this.sel >= rows.length || rows[this.sel].kind !== "item") return;
    const was = this.done().has(this.sel);
    this.done().add(this.sel);
    const n = this.nextItem();
    if (n >= 0) this.sel = n;
    else if (was) this.sel = rows.length;
  }
  uncheck() {
    const rows = this.rows();
    if (this.sel >= 0 && this.sel < rows.length) this.done().delete(this.sel);
  }
  inEmergency() {
    return !!CHECKLISTS[this.g].emergency;
  }
  // EMER: the emergency group, its checklist list opened for the knobs (PG p443 steps 2-3).
  emergency() {
    const g = CHECKLISTS.findIndex((x) => x.emergency);
    if (g < 0) return;
    if (!this.inEmergency()) this.beforeEmer = { g: this.g, l: this.l, sel: this.sel };
    this.select(g, 0);
    this.sel = -1;
    this.listDD.open = true;
    this.listDD.index = 0;
  }
  // Return: back to the checklist shown before EMER (PG p443 step 8).
  returnFromEmergency() {
    const b = this.beforeEmer;
    if (!b) return;
    this.listDD.open = false;
    this.select(b.g, b.l);
    this.sel = b.sel;
    this.beforeEmer = null;
  }
  exit() {
    const back = this.returnTo && this.returnTo !== this ? this.returnTo : this.app.mfd.find("Map", "Navigation Map");
    if (back) this.app.mfd.show(back, false);
  }
  open(emergency = false) {
    const mfd = this.app.mfd;
    if (mfd.current !== this) this.returnTo = mfd.current;
    this.opening = true;
    mfd.show(this, false);
    this.opening = false;
    if (emergency) this.emergency();
  }
  enter() {
    // Reached with the large FMS knob: Exit goes back to the page the knob left.
    if (!this.opening) this.returnTo = this.app.mfd.previous;
    if (this.sel === 0 && this.done().size === 0) this.sel = this.firstOpen();
  }
  leave() {
    this.groupDD.open = false;
    this.listDD.open = false;
  }
  powerDown() {
    this.checked.clear();
    this.g = 0;
    this.l = 0;
    this.sel = 0;
  }
  softkeys(): Level {
    const rows = this.rows();
    const onItem = this.sel >= 0 && this.sel < rows.length;
    return [
      null,
      null,
      null,
      null,
      null,
      null,
      null,
      { label: "Check", press: () => this.check(), disabled: () => !onItem || this.done().has(this.sel) },
      { label: "Uncheck", press: () => this.uncheck(), disabled: () => !onItem || !this.done().has(this.sel) },
      this.inEmergency() && this.beforeEmer ? { label: "Return", press: () => this.returnFromEmergency() } : null,
      { label: "EMER", press: () => this.emergency() },
      { label: "Exit", press: () => this.exit() },
    ];
  }
  menu(): Menu {
    return new Menu("Page Menu", [
      { label: "Check All Items", action: () => this.rows().forEach((r, i) => r.kind === "item" && this.done().add(i)) },
      { label: "Uncheck All Items", action: () => this.done().clear() },
      { label: "Reset All Checklists", action: () => (this.checked.clear(), this.select(this.g, this.l)) },
      { label: "Emergency Checklists", action: () => this.emergency() },
    ]);
  }
  cursorActive() {
    return true; // the knobs stay on the checklist (no page changes while it is open)
  }
  handle(ev: GduEvent): boolean {
    const dd = this.sel === -2 ? this.groupDD : this.sel === -1 ? this.listDD : null;
    if (dd && dd.open) {
      const f = dd.field("dd");
      if (ev.kind === "knob" && ev.knob === "FMS_INNER") return (f.inner!(ev.delta), true);
      if (ev.kind === "knob" && ev.knob === "FMS_OUTER") return f.outer!(ev.delta);
      // ENT on the Group list keeps the cursor on Group (the large knob then goes to Checklist, PG
      // p442 step 4); on the Checklist list the box goes to the first item still open (step 5).
      if (ev.kind === "key" && ev.key === "ENT") {
        const onGroup = this.sel === -2;
        f.ent!();
        this.sel = onGroup ? -2 : this.firstOpen();
        return true;
      }
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) return (f.clr!(), true);
      return false;
    }
    if (ev.kind === "knob" && (ev.knob === "FMS_OUTER" || ev.knob === "FMS_INNER")) {
      if (dd && ev.knob === "FMS_INNER") {
        dd.field("dd").inner!(ev.delta);
        return true;
      }
      this.step(ev.delta);
      return true;
    }
    if (ev.kind === "key") {
      const rows = this.rows();
      switch (ev.key) {
        case "ENT":
          if (this.sel === rows.length) this.next();
          else if (this.sel === -2) this.sel = -1;
          else if (this.sel === -1) this.sel = this.firstOpen();
          else this.check();
          return true;
        case "CLR":
          this.uncheck();
          return true;
        case "FMS_PUSH":
          return true;
      }
    }
    return false;
  }
  draw(ctx: Ctx, _now: number) {
    pageBackground(ctx);
    const rows = this.rows();
    const d = this.done();
    const X = 168, W = 846, R = X + W - 22;
    // Group and Checklist fields.
    roundRect(ctx, X, 66, W, 62, 6, UI.boxFill, UI.border, 1.2);
    text(ctx, "Group", X + 14, 84, UI.label, SIZE.small, "left");
    text(ctx, "Checklist", X + 14, 112, UI.label, SIZE.small, "left");
    const fld = (s: string, y: number, hl: boolean) => {
      const w = measure(ctx, s, SIZE.label) + 8;
      if (hl) rect(ctx, X + 110 - 4, y - 12, w, 24, UI.cyan);
      text(ctx, s, X + 110, y, hl ? "#000" : UI.cyan, SIZE.label, "left");
    };
    fld(CHECKLISTS[this.g].name, 84, this.sel === -2);
    fld(this.list().name, 112, this.sel === -1);
    // Items.
    const top = 146, rh = 27;
    const vis = Math.floor((700 - top) / rh);
    const total = rows.length + 2;
    const selRow = this.sel < 0 ? 0 : this.sel;
    this.first = scrollFirst(Math.min(total - 1, selRow + 1), total, vis, this.first);
    roundRect(ctx, X, top - 10, W, vis * rh + 14, 6, UI.boxFill, UI.border, 1.2);
    for (let k = 0; k < vis; k++) {
      const i = this.first + k;
      const y = top + 6 + k * rh;
      if (i < rows.length) {
        const r = rows[i];
        const isSel = i === this.sel;
        if (r.kind === "note") {
          text(ctx, r.a, X + 48, y, UI.value, SIZE.small, "left");
          continue;
        }
        if (r.kind === "cond") {
          text(ctx, r.a, X + 34, y, UI.cyan, SIZE.label, "left");
          continue;
        }
        const ok = d.has(i);
        const col = ok ? UI.green : UI.value;
        // The box (with a check when done).
        ctx.strokeStyle = col;
        ctx.lineWidth = 1.5;
        ctx.strokeRect(X + 20.5, y - 8.5, 15, 15);
        if (ok) {
          ctx.beginPath();
          ctx.moveTo(X + 23, y);
          ctx.lineTo(X + 27, y + 4);
          ctx.lineTo(X + 34, y - 6);
          ctx.stroke();
        }
        text(ctx, r.a, X + 48, y, col, SIZE.label, "left");
        const bw = measure(ctx, r.b, SIZE.label);
        text(ctx, r.b, R, y, col, SIZE.label, "right");
        // Dotted leader between challenge and response.
        const x0 = X + 54 + measure(ctx, r.a, SIZE.label), x1 = R - bw - 8;
        ctx.fillStyle = col;
        for (let x = x0; x < x1; x += 6) ctx.fillRect(x, y + 5, 1.5, 1.5);
        if (isSel) {
          ctx.strokeStyle = "#fff";
          ctx.lineWidth = 2;
          ctx.strokeRect(X + 12, y - 12, W - 30, 25);
        }
      } else if (i === rows.length) {
        const fin = this.finished();
        text(ctx, fin ? "*Checklist Finished*" : "*Checklist Not Finished*", X + 20, y, fin ? UI.green : UI.amber, SIZE.label, "left");
      } else if (i === rows.length + 1) {
        const hl = this.sel === rows.length;
        const s = "Go To Next Checklist?";
        const w = measure(ctx, s, SIZE.label) + 12;
        const x = X + W / 2 - w / 2;
        if (hl) rect(ctx, x, y - 12, w, 24, UI.cyan);
        else roundRect(ctx, x, y - 12, w, 24, 4, "#3a4146", "#9aa4ab", 1);
        text(ctx, s, X + W / 2, y, hl ? "#000" : UI.value, SIZE.label, "center");
      }
    }
    scrollbar(ctx, X + W - 9, top, vis * rh - 6, total, vis, this.first);
    line(ctx, X, 700, X, 700, UI.border, 0);
    // Open lists.
    this.groupDD.draw(ctx, X + 104, 96, 300, 6);
    this.listDD.draw(ctx, X + 104, 124, 420, 18);
  }
}
