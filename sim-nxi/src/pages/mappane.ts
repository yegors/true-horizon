// The map on the left of the WPT and NRST pages: drawn by the map module's renderer (sys.ext.map) with
// this page as its owner, north up, centred on the waypoint (WPT) or on the aircraft (NRST). The page
// keeps its own range (the joystick), and can draw over the map with the renderer's projection.
import type { MapView, Sys } from "../sys/contracts";
import { MAP_RANGES_NM, rangeParts } from "../sys/settings";
import { COL, Ctx, SIZE, line, rect, roundRect, text } from "../gdu/draw";
import { DEG, Projection } from "../nav/geo";
import { LEFT_MAP, UI } from "./ui";

export class MapPane {
  rangeIndex: number;
  rect = { ...LEFT_MAP };
  constructor(public sys: Sys, public owner: MapView["owner"], defaultRangeNm: number) {
    this.rangeIndex = nearestRange(defaultRangeNm);
  }
  get rangeNm() {
    return MAP_RANGES_NM[this.rangeIndex];
  }
  setRange(nm: number) {
    this.rangeIndex = nearestRange(nm);
  }
  zoom(d: number) {
    this.rangeIndex = Math.max(0, Math.min(MAP_RANGES_NM.length - 1, this.rangeIndex + Math.sign(d)));
  }
  view(center: { lat: number; lon: number }, highlight?: MapView["highlight"], orientation: MapView["orientation"] = "NORTH_UP"): MapView {
    const g = this.sys.sensors.gps;
    const att = this.sys.sensors.att;
    const valid = g.valid || g.dr;
    return {
      center: { lat: center.lat, lon: center.lon },
      aircraft: valid ? { lat: g.lat, lon: g.lon, trackTrue: g.gs > 3 ? g.track : att.heading + g.magVar, headingTrue: att.heading + g.magVar } : null,
      orientation,
      rangeNm: this.rangeNm,
      rect: { ...this.rect },
      anchor: { x: 0.5, y: 0.5 },
      shape: "rect",
      owner: this.owner,
      highlight: highlight ?? null,
    };
  }
  // Screen position of a point in this view, from the renderer when it offers its projection.
  projector(view: MapView, now: number): (lat: number, lon: number) => [number, number] {
    const r: any = this.sys.ext.map;
    if (r && typeof r.ctxFor === "function") {
      try {
        const mc = r.ctxFor(view, now);
        if (mc && typeof mc.toScreen === "function") return (lat, lon) => mc.toScreen(lat, lon);
      } catch {
        /* the renderer cannot project yet: use the local projection */
      }
    }
    const p = new Projection(view.center);
    const ppn = (view.rect.h * view.anchor.y) / (2 * view.rangeNm);
    const cx = view.rect.x + view.rect.w * view.anchor.x, cy = view.rect.y + view.rect.h * view.anchor.y;
    return (lat, lon) => {
      const [x, y] = p.toXY({ lat, lon });
      return [cx + x * ppn, cy - y * ppn];
    };
  }
  draw(ctx: Ctx, view: MapView, now: number) {
    const R = this.rect;
    ctx.save();
    ctx.beginPath();
    ctx.rect(R.x, R.y, R.w, R.h);
    ctx.clip();
    const r = this.sys.ext.map;
    let drew = false;
    if (r) {
      try {
        r.draw(ctx, view, now);
        drew = true;
      } catch (e) {
        console.warn("map", e);
      }
    }
    if (!drew) this.fallback(ctx, view);
    ctx.restore();
  }
  // Without the map module: black, the range ring and label, north up.
  private fallback(ctx: Ctx, view: MapView) {
    const R = view.rect;
    rect(ctx, R.x, R.y, R.w, R.h, "#000");
    const cx = R.x + R.w / 2, cy = R.y + R.h / 2;
    const rr = (R.h * 0.5) / 2;
    ctx.beginPath();
    ctx.arc(cx, cy, rr, 0, Math.PI * 2);
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.2;
    ctx.stroke();
    const [v, u] = rangeParts(view.rangeNm);
    const lx = cx - rr * Math.cos(45 * DEG), ly = cy - rr * Math.sin(45 * DEG);
    roundRect(ctx, lx - 26, ly - 9, 52, 18, 3, "#000", "#fff", 1);
    text(ctx, v + u, lx, ly, COL.cyan, SIZE.tiny, "center");
    roundRect(ctx, R.x + 2, R.y + 2, 76, 16, 3, "#000", "#fff", 1);
    text(ctx, "NORTH UP", R.x + 40, R.y + 10, "#fff", 11, "center", 600);
    void line;
    void UI;
  }
}

export function nearestRange(nm: number) {
  let best = 0;
  for (let i = 0; i < MAP_RANGES_NM.length; i++) if (Math.abs(Math.log(MAP_RANGES_NM[i] / nm)) < Math.abs(Math.log(MAP_RANGES_NM[best] / nm))) best = i;
  return best;
}

// A white dashed line from the aircraft to the selected item (NRST pages).
export function dashedLine(ctx: Ctx, a: [number, number], b: [number, number]) {
  ctx.save();
  ctx.setLineDash([7, 5]);
  ctx.strokeStyle = "#fff";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(a[0], a[1]);
  ctx.lineTo(b[0], b[1]);
  ctx.stroke();
  ctx.restore();
}
