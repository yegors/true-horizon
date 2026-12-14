// The PFD Setup Menu (MENU with no PFD window open): display and key backlighting for each display.
// Rows: "PFD Display" / "MFD Display" (the small knob on the label switches it to "PFD Key" /
// "MFD Key"), Auto or Manual, and the intensity in percent. In Auto the photocell sets it: the
// sim has no ambient light, so Auto holds a fixed day level. [EST]
import type { App } from "../../app";
import type { GduEvent } from "../../gdu/events";
import type { Ctx } from "../../gdu/draw";
import { COL } from "../../gdu/draw";
import { drawPfdWindowFrame, PfdWindow } from "../../pfd/windows";
import { txt, width } from "./common";

interface Channel { auto: boolean; pct: number }
const AUTO_PCT = { display: 100, key: 40 }; // [EST]
const state = {
  PFD: { display: { auto: true, pct: 100 } as Channel, key: { auto: true, pct: 40 } as Channel },
  MFD: { display: { auto: true, pct: 100 } as Channel, key: { auto: true, pct: 40 } as Channel },
};

// Apply the levels to the displays and the bezel key lights.
export function applyBacklight(app: App) {
  const lvl = (c: Channel, kind: "display" | "key") => (c.auto ? AUTO_PCT[kind] : c.pct) / 100;
  // Below about 10% the screen would be unreadable; the dimmer keeps a floor. [EST]
  app.pfd.brightness = Math.max(0.1, lvl(state.PFD.display, "display"));
  app.mfd.brightness = Math.max(0.1, lvl(state.MFD.display, "display"));
  app.sys.ext.mfdBacklightPercent = lvl(state.MFD.display, "display") * 100;
  app.sys.ext.keyBacklight = { PFD: lvl(state.PFD.key, "key"), MFD: lvl(state.MFD.key, "key") };
  if (typeof document !== "undefined") {
    document.documentElement.style.setProperty("--nxi-key-light-pfd", String(lvl(state.PFD.key, "key")));
    document.documentElement.style.setProperty("--nxi-key-light-mfd", String(lvl(state.MFD.key, "key")));
  }
}

export function setupMenuWindow(app: App): PfdWindow {
  const kinds: ("display" | "key")[] = ["display", "display"];
  let row = 0;
  let col = 1; // 0 label, 1 mode, 2 percent
  const disp = (r: number) => (r === 0 ? "PFD" : "MFD") as "PFD" | "MFD";
  const chan = (r: number) => state[disp(r)][kinds[r]];
  const win: PfdWindow = {
    id: "menu",
    cursor: true,
    handle(ev: GduEvent) {
      if (ev.kind === "knob") {
        if (ev.knob === "FMS_OUTER") {
          // Through the fields: mode then percent (Manual only) on each row.
          const order: [number, number][] = [];
          for (let r = 0; r < 2; r++) {
            order.push([r, 0], [r, 1]);
            if (!chan(r).auto) order.push([r, 2]);
          }
          let i = order.findIndex(([a, b]) => a === row && b === col);
          if (i < 0) i = 0;
          i = Math.max(0, Math.min(order.length - 1, i + Math.sign(ev.delta)));
          [row, col] = order[i];
          return true;
        }
        if (ev.knob === "FMS_INNER") {
          const c = chan(row);
          // The label turns only the way its green arrowhead points (PG p43): Display -> Key clockwise,
          // Key -> Display anticlockwise. Auto/Manual is a two-item list in that order.
          if (col === 0) kinds[row] = ev.delta > 0 ? "key" : "display";
          else if (col === 1) c.auto = ev.delta < 0;
          else c.pct = Math.max(0, Math.min(100, Math.round((c.pct + ev.delta) * 100) / 100));
          applyBacklight(app);
          return true;
        }
        return false;
      }
      if (ev.key === "ENT") {
        if (col < 2 && !chan(row).auto) col = Math.min(2, col + 1);
        return true;
      }
      if (ev.key === "MENU" || ev.key === "CLR" || ev.key === "FMS_PUSH") {
        app.pfd.closeWindow();
        return true;
      }
      return false;
    },
    draw(ctx: Ctx) {
      const body = drawPfdWindowFrame(ctx, "PFD Setup Menu");
      for (let r = 0; r < 2; r++) {
        const y = body.y + 18 + r * 28;
        const c = chan(r);
        const label = `${disp(r)} ${kinds[r] === "display" ? "Display" : "Key"}`;
        const lx = body.x + 18;
        const lw = width(ctx, label, 18);
        if (row === r && col === 0) {
          ctx.fillStyle = COL.cyan;
          ctx.fillRect(lx - 3, y - 11, lw + 6, 22);
        }
        // White label; one green arrowhead on the side the small knob turns to reach the other
        // setting (Display -> Key on the right, Key -> Display on the left) (PG fig: PFD Setup Menu).
        txt(ctx, label, lx, y, row === r && col === 0 ? "#000" : "#fff", 18);
        ctx.fillStyle = COL.green;
        ctx.beginPath();
        if (kinds[r] === "display") {
          ctx.moveTo(lx + lw + 5, y - 5);
          ctx.lineTo(lx + lw + 10, y);
          ctx.lineTo(lx + lw + 5, y + 5);
        } else {
          ctx.moveTo(lx - 6, y - 5);
          ctx.lineTo(lx - 11, y);
          ctx.lineTo(lx - 6, y + 5);
        }
        ctx.fill();
        const mode = c.auto ? "Auto" : "Manual";
        const mx = body.x + 176;
        if (row === r && col === 1) {
          ctx.fillStyle = COL.cyan;
          ctx.fillRect(mx - 34, y - 11, 68, 22);
        }
        txt(ctx, mode, mx, y, row === r && col === 1 ? "#000" : "#fff", 19, "center");
        const pct = `${(c.auto ? AUTO_PCT[kinds[r]] : c.pct).toFixed(2)}%`;
        const px = body.x + body.w - 8;
        if (row === r && col === 2) {
          ctx.fillStyle = COL.cyan;
          ctx.fillRect(px - width(ctx, pct, 19) - 3, y - 11, width(ctx, pct, 19) + 6, 22);
        }
        txt(ctx, pct, px, y, row === r && col === 2 ? "#000" : c.auto ? "#fff" : COL.cyan, 19, "right");
      }
    },
  };
  return win;
}
