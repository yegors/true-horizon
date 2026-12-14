// What Terrain-SVT draws: the MFD's "TERRAIN ALERT" pop-up, the potential impact area on the maps,
// and the alert/status annunciation at the lower left of the MFD maps that show relative terrain.
import type { App } from "../app";
import type { GduEvent } from "../gdu/events";
import type { MapCtx, MapPainter } from "../map/types";
import { COL, Ctx, roundRect, rect, text } from "../gdu/draw";
import type { TerrainSvt } from "./terrain";

const TERRAIN_PAGE = "Terrain-SVT";

// The pop-up at the MFD's lower right, on every page but the terrain page (PG p317, Figure 6-65).
// ENT goes to the terrain page; CLR puts it away until the next alert (a new one, or an escalation).
export function terrainPopup(app: App, t: TerrainSvt) {
  let dismissed = -1; // the alert serial that was dismissed
  const onTerrainPage = () => app.mfd.current?.group === "Map" && app.mfd.current?.name === TERRAIN_PAGE;
  const active = () => !!t.cur && dismissed !== t.serial && !onTerrainPage();
  return {
    active,
    draw(ctx: Ctx, now: number) {
      const c = t.cur;
      if (!c) return;
      void now;
      const x = 672, y = 565, w = 348, h = 170;
      roundRect(ctx, x, y, w, h, 6, "rgba(16,20,26,0.96)", "#8f9aa6", 2);
      text(ctx, "TERRAIN ALERT", x + w / 2, y + 17, "#fff", 15, "center", 500);
      const warn = c.level === "warning";
      const label = `${warn ? "WARNING" : "CAUTION"} - ${c.obstacle ? "OBSTACLE" : "TERRAIN"}`;
      const bw = 230, bx = x + (w - bw) / 2, by = y + 34;
      rect(ctx, bx, by, bw, 26, warn ? COL.red : COL.yellow);
      text(ctx, label, x + w / 2, by + 13.5, warn ? "#fff" : "#000", 17, "center", 600);
      // The wording of the figure's pop-up.
      const lines = [
        'Press "ENT" on MFD for TERRAIN-SVT page',
        'Press "CLR" on MFD for previous page',
        "The TERRAIN-SVT page provides a means",
        "to inhibit TERRAIN-SVT functionality.",
      ];
      lines.forEach((l, i) => text(ctx, l, x + w / 2, y + 80 + i * 20, "#fff", 14, "center", 500));
    },
    handle(ev: GduEvent): boolean {
      if (ev.kind !== "key") return false;
      if (ev.key === "ENT") {
        dismissed = t.serial;
        app.mfd.showNamed("Map", TERRAIN_PAGE);
        return true;
      }
      if (ev.key === "CLR") {
        dismissed = t.serial;
        return true;
      }
      return false;
    },
  };
}

// The annunciation box as the PFD and the terrain page draw it (PG Tables 6-11, 6-12): "TERRAIN"
// white on red (warning) or black on yellow (caution), "TER TEST" / "TER INH" white on black with a
// white border, "TER N/A" / "TER FAIL" black on yellow.
export function drawTerrainAnnunciation(ctx: Ctx, x: number, y: number, a: { text: string; level: "warning" | "caution" | "advisory" }, w = 108, h = 20, fs = 15) {
  let fg = "#fff", bg = "#000", border = "#fff";
  if (a.text === "TERRAIN") {
    bg = border = a.level === "warning" ? COL.red : COL.yellow;
    fg = a.level === "warning" ? "#fff" : "#000";
  } else if (a.text === "TER N/A" || a.text === "TER FAIL") {
    bg = border = COL.yellow;
    fg = "#000";
  }
  roundRect(ctx, x, y, w, h, 3, bg, border, 1);
  text(ctx, a.text, x + w / 2, y + h / 2 + 0.5, fg, fs, "center", 700);
}

// The MFD maps other than the terrain page that show relative terrain carry the annunciation at
// their lower left (PG Table 6-11 note, Table 6-12 note, Figure 6-66, p320). The terrain page draws
// its own; the PFD has its annunciation by the selected altitude.
export function terrainAnnunciationPainter(t: TerrainSvt): MapPainter {
  return {
    draw() {},
    banners(ctx: CanvasRenderingContext2D, mc: MapCtx, left: number, bottom: number) {
      if (mc.pfd || mc.layers.terrain !== "REL" || mc.view.owner === "MFD_TERRAIN") return 0;
      const a = t.annunciation();
      if (!a) return 0;
      drawTerrainAnnunciation(ctx, left, bottom - 20, a);
      return 23;
    },
  };
}

// The potential impact area (PG Table 6-10): for terrain, an elongated blob along the track at the
// predicted impact, solid yellow (caution) or red (warning) inside a white rim; for an obstacle, a
// white disc with spokes and the obstacle in the alert colour. Drawn on every map during an alert.
export function impactPainter(t: TerrainSvt): MapPainter {
  return {
    draw(ctx: CanvasRenderingContext2D, mc: MapCtx, phase) {
      if (phase !== "top") return;
      const c = t.cur;
      if (!c) return;
      if (mc.view.owner === "MFD_TRAFFIC" || mc.view.owner === "MFD_CHARTS") return;
      const [x, y] = mc.toScreen(c.lat, c.lon);
      if (!mc.inside(x, y, 30)) return;
      const warn = c.level === "warning";
      const fill = warn ? "#f2401f" : COL.yellow;
      ctx.save();
      ctx.translate(x, y);
      if (c.obstacle) {
        const r = mc.pfd ? 10 : 13;
        ctx.beginPath();
        ctx.arc(0, 0, r + 1.5, 0, Math.PI * 2);
        ctx.fillStyle = "#000";
        ctx.fill();
        ctx.beginPath();
        ctx.arc(0, 0, r, 0, Math.PI * 2);
        ctx.fillStyle = "#fff";
        ctx.fill();
        // Eight spokes across the disc, in the alert colour.
        ctx.strokeStyle = fill;
        ctx.lineCap = "round";
        ctx.lineWidth = 2.6;
        for (let i = 0; i < 4; i++) {
          const a = (i * Math.PI) / 4;
          ctx.beginPath();
          ctx.moveTo(Math.cos(a) * r * 1.05, Math.sin(a) * r * 1.05);
          ctx.lineTo(-Math.cos(a) * r * 1.05, -Math.sin(a) * r * 1.05);
          ctx.stroke();
        }
        // The obstacle (a mast on a splayed base) in the alert colour.
        ctx.beginPath();
        ctx.moveTo(-r * 0.55, r * 0.75);
        ctx.lineTo(0, -r * 0.2);
        ctx.lineTo(r * 0.55, r * 0.75);
        ctx.lineWidth = 3;
        ctx.stroke();
        ctx.beginPath();
        ctx.arc(0, r * 0.6, 2.4, 0, Math.PI * 2);
        ctx.fillStyle = fill;
        ctx.fill();
        ctx.restore();
        return;
      }
      // Along the track: about 0.5 NM by 0.3 NM [EST], never smaller than 22 by 15 px, a little
      // wider at the far end as in the figures.
      const g = mc.sys.sensors.gps;
      ctx.rotate(mc.screenAngle(g.track) + Math.PI / 2);
      const len = Math.max(22, 0.5 * mc.ppn), wid = Math.max(15, 0.3 * mc.ppn);
      const blob = (grow: number) => {
        const l = len + grow * 2, wNear = wid * 0.85 + grow * 2, wFar = wid + grow * 2;
        ctx.beginPath();
        ctx.moveTo(-wFar / 2, -l / 2 + wFar / 2);
        ctx.arc(0, -l / 2 + wFar / 2, wFar / 2, Math.PI, 0);
        ctx.lineTo(wNear / 2, l / 2 - wNear / 2);
        ctx.arc(0, l / 2 - wNear / 2, wNear / 2, 0, Math.PI);
        ctx.closePath();
      };
      blob(4);
      ctx.fillStyle = "#000";
      ctx.fill();
      blob(2.5);
      ctx.fillStyle = "#fff";
      ctx.fill();
      blob(0);
      ctx.fillStyle = fill;
      ctx.fill();
      ctx.restore();
    },
  };
}
