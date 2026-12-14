// What the WPT, NRST and Aux pages share: the cursor, the map pane and the joystick, a confirmation
// window, the waypoint submenu, and how a page tunes a frequency it has under the cursor.
import type { App } from "../app";
import type { Sys } from "../sys/contracts";
import type { GduEvent } from "../gdu/events";
import type { Level, Softkey } from "../gdu/softkeys";
import type { Menu } from "../gdu/menu";
import type { GroupName, MfdPage } from "../mfd/mfd";
import type { Facility } from "../nav/navdb";
import { Cursor, Field } from "./fields";
import { MapPane } from "./mappane";
import { WaypointSubmenu } from "./ident";
import { Ctx, SIZE, text } from "../gdu/draw";
import { UI, box, button, wrapText } from "./ui";

export abstract class InfoPage implements MfdPage {
  cursor: Cursor;
  map: MapPane | null = null;
  submenu: WaypointSubmenu | null = null;
  confirm: Confirm | null = null;
  hidden?: boolean;
  fullWidth?: boolean;
  constructor(public app: App, public group: GroupName, public name: string) {
    this.cursor = new Cursor(() => this.fields(), (f) => this.cursorMoved(f));
  }
  get sys(): Sys {
    return this.app.sys;
  }
  abstract fields(): Field[];
  abstract softkeys(): Level;
  abstract draw(ctx: Ctx, now: number): void;
  cursorMoved(_f: Field | null) {}
  cursorActive() {
    return this.cursor.on || !!this.submenu || !!this.confirm;
  }
  enter() {}
  leave() {
    this.cursor.deactivate();
    this.submenu = null;
    this.confirm = null;
  }
  menu(): Menu | null {
    return null;
  }
  // Keys the page handles before the cursor (softkey-like keys, the joystick).
  pageKey(_ev: GduEvent): boolean {
    return false;
  }
  handle(ev: GduEvent): boolean {
    if (this.confirm) {
      if (ev.kind === "key" && ev.key.startsWith("SK")) return false;
      return this.confirm.handle(ev);
    }
    if (this.submenu) {
      if (this.submenu.handle(ev)) return true;
    }
    if (this.pageKey(ev)) return true;
    if (ev.kind === "knob" && ev.knob === "RANGE" && this.map) {
      this.map.zoom(ev.delta);
      return true;
    }
    return this.cursor.handle(ev);
  }
  // Draws the overlays every page has (submenu, confirmation); call last in draw().
  drawOverlays(ctx: Ctx) {
    if (this.submenu) this.submenu.draw(ctx, 744, 300);
    if (this.confirm) this.confirm.draw(ctx);
  }
  openSubmenu(kinds: Facility["kind"][], pick: (f: Facility) => void) {
    this.submenu = new WaypointSubmenu(this.sys, kinds, pick, () => (this.submenu = null));
  }
}

// A window that asks a question with YES / NO (or OK) buttons; ENT chooses the highlighted one.
export class Confirm {
  choice = 0;
  constructor(public title: string, public question: string, public buttons: string[], public onChoose: (i: number) => void, public x = 650, public y = 300, public w = 360) {}
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      this.choice = Math.max(0, Math.min(this.buttons.length - 1, this.choice + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      this.onChoose(this.choice);
      return true;
    }
    if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) {
      this.onChoose(this.buttons.length - 1 === 0 ? 0 : -1);
      return true;
    }
    return ev.kind === "key" ? ev.key !== "MENU" : false;
  }
  draw(ctx: Ctx) {
    const lines = wrapText(ctx, this.question, this.w - 30, SIZE.label);
    const h = 40 + lines.length * 22 + 44;
    box(ctx, this.x, this.y, this.w, h, this.title, "rgba(30,34,38,0.98)");
    lines.forEach((l, i) => text(ctx, l, this.x + this.w / 2, this.y + 28 + i * 22, UI.value, SIZE.label, "center"));
    let bx = this.x + this.w / 2 - this.buttons.length * 45;
    this.buttons.forEach((b, i) => {
      bx += button(ctx, b, bx, this.y + h - 24, i === this.choice) + 30;
    });
  }
}

// A pop-up window with its own fields and buttons (Create Profile, Crew Profile Importing...): it opens
// with the cursor on `start`, the FMS knobs and ENT/CLR work its fields by the same rules as a page (a
// button is a field whose ENT acts), and FMS push or CLR with nothing to undo closes it (`onClose`).
export class Dialog extends Confirm {
  cursor: Cursor;
  constructor(title: string, public dfields: () => Field[], public body: (ctx: Ctx, d: Dialog) => void, public onClose: () => void, x: number, y: number, w: number, public h: number, start?: string) {
    super(title, "", [], () => {}, x, y, w);
    this.cursor = new Cursor(() => this.dfields());
    this.cursor.activate(start);
  }
  override handle(ev: GduEvent): boolean {
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      this.cursor.deactivate();
      this.onClose();
      return true;
    }
    if (ev.kind === "key" && ev.key === "MENU") return false;
    if (this.cursor.handle(ev)) return true;
    if (ev.kind === "key" && ev.key === "CLR") {
      this.onClose();
      return true;
    }
    return ev.kind === "key" ? !ev.key.startsWith("SK") : ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER";
  }
  override draw(ctx: Ctx) {
    box(ctx, this.x, this.y, this.w, this.h, undefined, "rgba(30,34,38,0.98)");
    text(ctx, this.title, this.x + this.w / 2, this.y + 14, UI.value, SIZE.small, "center", 500);
    this.body(ctx, this);
  }
  is(id: string) {
    return this.cursor.is(id);
  }
}

// Tunes a frequency into a standby: COM (the tuned COM) or NAV, through the CNS module when present.
export function tune(sys: Sys, mhz: number, kind: "com" | "nav") {
  if (kind === "com") {
    if (sys.ext.tuneCom) sys.ext.tuneCom(mhz);
    else sys.radios.setStandbyCom(mhz);
  } else {
    if (sys.ext.tuneNav) sys.ext.tuneNav(mhz);
    else sys.radios.setStandbyNav(mhz);
  }
}

export function key(label: string, press?: () => void, extra: Partial<Softkey> = {}): Softkey {
  return { label, press, ...extra };
}
export function blankKey(label: string): Softkey {
  return { label, disabled: () => true };
}

// The Map Opt softkey: the map module's Map Opt level (the same keys as on the Navigation Map, acting on
// the same map settings), without the Inset key, which belongs to the Navigation Map alone [EST].
export function mapOptKey(app: App): Softkey {
  return {
    label: "Map Opt",
    press: () => {
      const make = app.sys.ext.mapOptLevel as ((back: () => void) => Level) | undefined;
      if (make) return app.mfd.softkeys.open(make(() => app.mfd.softkeys.back()));
      const nav = app.mfd.find("Map", "Navigation Map") as (MfdPage & { mapOptKeys?: () => Level }) | undefined;
      if (!nav?.mapOptKeys) return;
      const level = nav.mapOptKeys().map((k) => (k && k.label === "Inset" ? null : k));
      app.mfd.softkeys.open(level);
    },
  };
}
