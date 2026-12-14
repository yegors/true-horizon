// A display unit: its 1024 x 768 screen (a 2D canvas over an optional WebGL layer), its softkeys,
// and the events its bezel sends it. The PFD and the MFD are subclasses.
import type { Sys } from "../sys/contracts";
import type { GduEvent } from "./events";
import { SoftkeyBar, Level } from "./softkeys";
import { COL, Ctx, SIZE, text } from "./draw";

export const W = 1024;
export const H = 768;

export abstract class Gdu {
  canvas: HTMLCanvasElement;
  ctx: Ctx;
  gl: HTMLCanvasElement;
  softkeys: SoftkeyBar;
  // Reversionary: this display shows the flight instruments and the engine strip together.
  reversionary = false;
  failed = false;
  brightness = 1;
  // Softkey submenus go back to the top level 45 s after the last key press.
  private lastSoftkeyAt = 0;

  constructor(public sys: Sys, public name: "PFD" | "MFD", host: HTMLElement) {
    this.gl = document.createElement("canvas");
    this.gl.width = W;
    this.gl.height = H;
    this.canvas = document.createElement("canvas");
    this.canvas.width = W;
    this.canvas.height = H;
    host.appendChild(this.gl);
    host.appendChild(this.canvas);
    this.ctx = this.canvas.getContext("2d")!;
    this.softkeys = new SoftkeyBar(this.rootSoftkeys());
  }

  abstract rootSoftkeys(): Level;
  abstract drawScreen(ctx: Ctx, now: number): void;
  // Returns true when the event was used.
  abstract handle(ev: GduEvent): boolean;

  // True when the display used the event (the keyboard's typing falls back to the flight keys when
  // neither display takes a character).
  event(ev: GduEvent): boolean {
    if (!(this.sys.power.mainBus ?? this.sys.power.avionics) || this.failed) return false;
    if (ev.kind === "key" && ev.key.startsWith("SK")) {
      this.lastSoftkeyAt = performance.now();
      if (this.handle(ev)) return true;
      this.softkeys.press(Number(ev.key.slice(2)) - 1);
      return true;
    }
    return this.handle(ev);
  }

  draw(now: number) {
    const ctx = this.ctx;
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    if (!(this.sys.power.mainBus ?? this.sys.power.avionics) || this.failed) {
      ctx.fillStyle = "#000";
      ctx.fillRect(0, 0, W, H);
      this.gl.style.visibility = "hidden";
      return;
    }
    if (this.softkeys.stack.length && now - this.lastSoftkeyAt > 45000) this.softkeys.home();
    ctx.clearRect(0, 0, W, H);
    this.drawScreen(ctx, now);
    if (this.brightness < 1) {
      ctx.fillStyle = `rgba(0,0,0,${1 - this.brightness})`;
      ctx.fillRect(0, 0, W, H);
    }
  }

  // A boot screen until the unit is up.
  drawBoot(ctx: Ctx, seconds: number, lines: string[]) {
    ctx.fillStyle = "#000";
    ctx.fillRect(0, 0, W, H);
    this.gl.style.visibility = "hidden";
    if (seconds < 1.2) return;
    text(ctx, "INTEGRATED FLIGHT DECK", W / 2, 300, COL.white, SIZE.huge, "center", 600);
    text(ctx, "Simulation", W / 2, 340, COL.grey, SIZE.body, "center", 400);
    lines.forEach((l, i) => text(ctx, l, W / 2, 420 + i * 26, COL.white, SIZE.label, "center", 400));
  }
}
