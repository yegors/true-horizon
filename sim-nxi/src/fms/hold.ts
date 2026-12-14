// The "Hold at" window (PG p212-216, Figs 5-66 / 5-67): a user-defined hold at a flight plan waypoint,
// at present position or at a direct-to waypoint. Its boxes: "Direction, Course" (Hold <side> of
// <fix>, the entry Course and Inbound/Outbound), "Leg Time, Distance" (the Time/Distance button and
// the length), "Turns" (Right/Left), "Map" (the hold drawn at its fix), "Expect Further Clearance"
// (EFC Time) and the Load? (or Activate?) button.
//
// The FMS knob, as the guide's steps go: the window opens with the Course highlighted. Numbers (course,
// length, EFC time) are edited a character at a time: the small knob starts the edit on the first
// character and spells it, the large knob moves along, ENT accepts and moves to the next field, CLR
// restores. Choices (Inbound/Outbound, Time/Distance, Right/Left) step with the small knob; ENT moves on.
// With no edit in progress the large knob moves field to field. CLR or the FMS push closes the window.
import type { Sys } from "../sys/contracts";
import { norm360 } from "../nav/geo";
import { COL, Ctx, SIZE, measure, rect, roundRect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import type { HoldSpec } from "./plan";
import { UI, box, btn, hlText } from "./ui";

type HField = "course" | "dir" | "legType" | "leg" | "turn" | "efc" | "ok";
const ORDER: HField[] = ["course", "dir", "legType", "leg", "turn", "efc", "ok"];

// A number edited a character at a time: the template's "#" are digits, the rest fixed ("#:##", "##.#").
export class DigitEdit {
  chars: string[];
  pos: number;
  constructor(public template: string, value: string) {
    this.chars = value.padStart(template.length, "0").slice(-template.length).split("");
    this.pos = template.indexOf("#");
  }
  value() {
    return this.chars.join("");
  }
  spin(d: number) {
    const c = this.chars[this.pos];
    this.chars[this.pos] = String(((Number(c) || 0) + Math.sign(d) + 10) % 10);
  }
  step(d: number) {
    let p = this.pos;
    do p += Math.sign(d);
    while (p >= 0 && p < this.template.length && this.template[p] !== "#");
    if (p >= 0 && p < this.template.length) this.pos = p;
  }
  type(c: string) {
    this.chars[this.pos] = c;
    this.step(1);
  }
  draw(ctx: Ctx, xr: number, y: number, size: number, unit = "") {
    const us = Math.round(size * 0.72);
    const ws = this.chars.map((c) => measure(ctx, c, size));
    let x = xr - ws.reduce((a, b) => a + b, 0) - (unit ? measure(ctx, unit, us) : 0);
    this.chars.forEach((c, i) => {
      const hl = i === this.pos;
      if (hl) rect(ctx, x - 1, y - size * 0.62, ws[i] + 2, size * 1.24, UI.cyan);
      text(ctx, c, x, y, hl ? "#000" : UI.cyan, size, "left");
      x += ws[i];
    });
    if (unit) text(ctx, unit, x, y + size * 0.12, UI.cyan, us, "left");
  }
}

export class HoldWindow {
  field: HField = "course";
  course: number;
  inbound = true;
  byTime = true;
  minutes = 1.0;
  nm = 4.0;
  turn: "L" | "R" = "R";
  efc: string | null = null; // "HHMM" UTC
  edit: DigitEdit | null = null;
  constructor(public sys: Sys, public ident: string, courseMag: number, public done: (h: HoldSpec | null) => void, public button = "Load?") {
    this.course = Math.round(norm360(courseMag)) || 360;
  }
  spec(): HoldSpec {
    const inb = this.inbound ? this.course : norm360(this.course + 180) || 360;
    return { inboundMag: inb, turn: this.turn, legMin: this.byTime ? this.minutes : undefined, legNm: this.byTime ? undefined : this.nm, efc: this.efc, kind: "HM", user: true };
  }
  private startEdit() {
    switch (this.field) {
      case "course":
        this.edit = new DigitEdit("###", String(this.course).padStart(3, "0"));
        break;
      case "leg":
        if (this.byTime) {
          const m = Math.floor(this.minutes), s = Math.round((this.minutes - m) * 60);
          this.edit = new DigitEdit("#:##", `${Math.min(9, m)}:${String(s).padStart(2, "0")}`);
        } else this.edit = new DigitEdit("##.#", this.nm.toFixed(1).padStart(4, "0"));
        break;
      case "efc":
        this.edit = new DigitEdit("##:##", this.efc ? `${this.efc.slice(0, 2)}:${this.efc.slice(2)}` : "00:00");
        break;
    }
  }
  private acceptEdit() {
    const e = this.edit!;
    const v = e.value();
    this.edit = null;
    switch (this.field) {
      case "course": {
        const n = Number(v);
        if (n >= 1 && n <= 360) this.course = n;
        else if (n === 0) this.course = 360;
        break;
      }
      case "leg":
        if (this.byTime) {
          const [m, s] = v.split(":").map(Number);
          const t = m + Math.min(59, s) / 60;
          if (t > 0) this.minutes = t;
        } else {
          const n = Number(v);
          if (n > 0) this.nm = n;
        }
        break;
      case "efc": {
        const [h, m] = v.split(":").map(Number);
        if (h < 24 && m < 60) this.efc = `${String(h).padStart(2, "0")}${String(m).padStart(2, "0")}`;
        break;
      }
    }
    this.next();
  }
  private next() {
    this.field = ORDER[Math.min(ORDER.length - 1, ORDER.indexOf(this.field) + 1)];
  }
  handle(ev: GduEvent): boolean {
    if (this.edit) {
      const e = this.edit;
      if (ev.kind === "knob") {
        if (ev.knob === "FMS_INNER") e.spin(ev.delta);
        else if (ev.knob === "FMS_OUTER") e.step(ev.delta);
        return true;
      }
      const k = ev.key as string;
      if (/^CHAR_[0-9]$/.test(k)) {
        e.type(k.slice(5));
        return true;
      }
      if (ev.key === "ENT") {
        this.acceptEdit();
        return true;
      }
      if (ev.key === "CLR") {
        this.edit = null;
        return true;
      }
      if (ev.key === "FMS_PUSH") {
        this.edit = null;
        this.done(null);
        return true;
      }
      return true;
    }
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        const i = Math.max(0, Math.min(ORDER.length - 1, ORDER.indexOf(this.field) + Math.sign(ev.delta)));
        this.field = ORDER[i];
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        switch (this.field) {
          case "course":
          case "leg":
          case "efc":
            this.startEdit();
            break;
          case "dir":
            this.inbound = !this.inbound;
            break;
          case "legType":
            this.byTime = !this.byTime;
            break;
          case "turn":
            this.turn = this.turn === "R" ? "L" : "R";
            break;
        }
        return true;
      }
      return false;
    }
    const k = ev.key as string;
    if (/^CHAR_[0-9]$/.test(k) && (this.field === "course" || this.field === "leg" || this.field === "efc")) {
      this.startEdit();
      this.edit!.type(k.slice(5));
      return true;
    }
    if (ev.key === "ENT") {
      if (this.field === "ok") this.done(this.spec());
      else this.next();
      return true;
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") {
      this.done(null);
      return true;
    }
    return true;
  }
  private side(): string {
    const inb = this.inbound ? this.course : norm360(this.course + 180);
    const names = ["North", "Northeast", "East", "Southeast", "South", "Southwest", "West", "Northwest"];
    return names[Math.round(norm360(inb + 180) / 45) % 8];
  }
  // A choice with its arrows (◂ Inbound ▸), right-aligned.
  private choice(ctx: Ctx, s: string, xr: number, y: number, hl: boolean, size: number) {
    const w = hlText(ctx, s, xr - 12, y, UI.cyan, hl, size, "right");
    text(ctx, "◂", xr - 12 - w - 12, y, COL.green, size - 4, "left");
    text(ctx, "▸", xr - 10, y, COL.green, size - 4, "left");
  }
  private legText(): [string, string] {
    if (this.byTime) {
      const m = Math.floor(this.minutes), s = Math.round((this.minutes - m) * 60);
      return [`${m}:${String(s).padStart(2, "0")}`, ""];
    }
    return [this.nm.toFixed(1), "NM"];
  }
  draw(ctx: Ctx, now: number, display: "PFD" | "MFD") {
    void now;
    const mfd = display === "MFD";
    const r = mfd ? { x: 732, y: 59, w: 289, h: 653 } : { x: 720, y: 712 - 300, w: 302, h: 300 };
    roundRect(ctx, r.x, r.y, r.w, r.h, 6, "#262a2b", "#b8bec2", 2);
    if (!mfd) {
      roundRect(ctx, r.x + 3, r.y + 3, r.w - 6, 19, 5, "#33383a");
      text(ctx, "Hold at", r.x + r.w / 2, r.y + 12, COL.cyan, 16, "center");
    } else text(ctx, "Hold at", r.x + r.w / 2, r.y + 18, UI.value, SIZE.label, "center");
    const x = r.x + 10, w = r.w - 20, sz = SIZE.label;
    const rowH = mfd ? 30 : 24;
    let y = r.y + (mfd ? 40 : 30);
    const xr = x + w - 10;
    // Direction, Course.
    box(ctx, x, y, w, rowH * 2 + 14, "Direction, Course", "#1d2124", mfd ? 17 : 14);
    text(ctx, `Hold ${this.side()} of`, x + 8, y + rowH - 2, UI.value, SIZE.small);
    text(ctx, this.ident, xr, y + rowH - 2, UI.value, SIZE.label, "right");
    text(ctx, "Course", x + 8, y + rowH * 2 - 2, UI.value, SIZE.small);
    const cx = x + 8 + measure(ctx, "Course ", SIZE.small) + 4;
    if (this.edit && this.field === "course") this.edit.draw(ctx, cx + measure(ctx, "000", sz), y + rowH * 2 - 2, sz, "°");
    else hlText(ctx, `${String(this.course).padStart(3, "0")}°`, cx, y + rowH * 2 - 2, UI.cyan, this.field === "course", sz);
    this.choice(ctx, this.inbound ? "Inbound" : "Outbound", xr, y + rowH * 2 - 2, this.field === "dir", sz);
    y += rowH * 2 + 14 + (mfd ? 16 : 8);
    // Leg Time, Distance.
    box(ctx, x, y, w, rowH + 14, "Leg Time, Distance", "#1d2124", mfd ? 17 : 14);
    text(ctx, "Leg", x + 8, y + rowH, UI.value, SIZE.small);
    const lt = this.byTime ? "Time" : "Distance";
    const ltx = x + 60;
    text(ctx, "◂", ltx - 12, y + rowH, COL.green, sz - 4, "left");
    const ltw = hlText(ctx, lt, ltx, y + rowH, UI.cyan, this.field === "legType", sz);
    text(ctx, "▸", ltx + ltw + 3, y + rowH, COL.green, sz - 4, "left");
    if (this.edit && this.field === "leg") this.edit.draw(ctx, xr, y + rowH, sz, this.byTime ? "" : "NM");
    else {
      const [v, u] = this.legText();
      const uw = u ? measure(ctx, u, Math.round(sz * 0.72)) : 0;
      hlText(ctx, v, xr - uw, y + rowH, UI.cyan, this.field === "leg", sz, "right");
      if (u) text(ctx, u, xr - uw, y + rowH + sz * 0.12, UI.cyan, Math.round(sz * 0.72), "left");
    }
    y += rowH + 14 + (mfd ? 16 : 8);
    // Turns.
    box(ctx, x, y, w, rowH + 14, "Turns", "#1d2124", mfd ? 17 : 14);
    text(ctx, "Turn Direction", x + 8, y + rowH, UI.value, SIZE.small);
    this.choice(ctx, this.turn === "R" ? "Right" : "Left", xr, y + rowH, this.field === "turn", sz);
    y += rowH + 14 + (mfd ? 16 : 8);
    // Map (the MFD's tall window only).
    if (mfd) {
      const mh = 250;
      box(ctx, x, y, w, mh, "Map", "#11161a", 17);
      this.drawMap(ctx, x, y + 14, w, mh - 14);
      y += mh + 16;
    }
    // Expect Further Clearance.
    box(ctx, x, y, w, rowH + 14, "Expect Further Clearance", "#1d2124", mfd ? 17 : 14);
    text(ctx, "EFC Time", x + 8, y + rowH, UI.value, SIZE.small);
    if (this.edit && this.field === "efc") this.edit.draw(ctx, xr - measure(ctx, "UTC", SIZE.small), y + rowH, sz);
    else hlText(ctx, this.efc ? `${this.efc.slice(0, 2)}:${this.efc.slice(2)}` : "__:__", xr - measure(ctx, "UTC", SIZE.small), y + rowH, UI.cyan, this.field === "efc", sz, "right");
    text(ctx, "UTC", xr, y + rowH, UI.cyan, SIZE.small, "right");
    btn(ctx, this.button, r.x + r.w / 2, r.y + r.h - (mfd ? 30 : 18), this.field === "ok", true, SIZE.label, "center");
  }
  // The hold at its fix, north up: the inbound leg into the fix, the turns on the hold side, the
  // outbound leg; the length labelled. [EST] scale: the racetrack fills the box.
  private drawMap(ctx: Ctx, x: number, y: number, w: number, h: number) {
    const inbMag = this.inbound ? this.course : norm360(this.course + 180);
    const inbTrue = norm360(inbMag + this.sys.sensors.gps.magVar);
    const a = (inbTrue * Math.PI) / 180;
    const ux = Math.sin(a), uy = -Math.cos(a); // the inbound direction on screen
    const side = this.turn === "R" ? 1 : -1;
    const px = -uy * side, py = ux * side; // toward the hold side (right of inbound for right turns)
    const L = Math.min(w, h) * 0.42, R = L * 0.28;
    const fx = x + w / 2 + ux * L * 0.5 - px * R, fy = y + h / 2 + uy * L * 0.5 - py * R;
    const sx = fx - ux * L, sy = fy - uy * L;
    ctx.save();
    ctx.beginPath();
    ctx.rect(x + 2, y, w - 4, h - 2);
    ctx.clip();
    ctx.strokeStyle = "#ffffff";
    ctx.lineWidth = 2;
    // Inbound leg, the turn at the fix, the outbound leg, the turn back.
    const ang = Math.atan2(uy, ux);
    ctx.beginPath();
    ctx.moveTo(sx, sy);
    ctx.lineTo(fx, fy);
    ctx.arc(fx + px * R, fy + py * R, R, ang - (Math.PI / 2) * side, ang + (Math.PI / 2) * side, side < 0);
    ctx.lineTo(sx + px * 2 * R, sy + py * 2 * R);
    ctx.arc(sx + px * R, sy + py * R, R, ang + (Math.PI / 2) * side, ang + (Math.PI * 3) / 2 * side, side < 0);
    ctx.stroke();
    // The fix.
    ctx.fillStyle = UI.cyan;
    ctx.beginPath();
    ctx.moveTo(fx, fy - 6);
    ctx.lineTo(fx + 6, fy + 5);
    ctx.lineTo(fx - 6, fy + 5);
    ctx.closePath();
    ctx.fill();
    ctx.restore();
    roundRect(ctx, fx - 4, fy + 10, measure(ctx, this.ident, SIZE.small) + 8, 20, 3, "#ffffff");
    text(ctx, this.ident, fx, fy + 20, "#000", SIZE.small, "left");
    const [v, u] = this.legText();
    const lx = (sx + fx) / 2 + px * R * 2 + 10, ly = (sy + fy) / 2 + py * R * 2;
    roundRect(ctx, lx - 4, ly - 11, measure(ctx, v + u, SIZE.small) + 10, 22, 3, "#000", "#ffffff", 1);
    text(ctx, v + (u ? "" : ""), lx + 1, ly, UI.cyan, SIZE.small, "left");
    if (u) text(ctx, u, lx + 1 + measure(ctx, v, SIZE.small), ly + 2, UI.cyan, SIZE.tiny, "left");
    text(ctx, "N", x + 22, y + 22, "#ffffff", SIZE.small, "center");
  }
}
