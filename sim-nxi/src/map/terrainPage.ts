// Map – Terrain-SVT (or Map – Terrain Proximity without SVT): relative terrain without the basemap
// (no water, no status icons), heading up, a 120-degree heading arc ahead of the aircraft, the GPS
// altitude box at the top right, the terrain legend, the alert annunciation at the bottom left, the
// status banners, and the Inhibit softkey. PG pp. 316-321 (Figures 6-64, 6-66, Table 6-12).
import type { App } from "../app";
import type { MapView } from "../sys/contracts";
import type { Level } from "../gdu/softkeys";
import { COL, Ctx, roundRect, text, runs } from "../gdu/draw";
import { Menu } from "../gdu/menu";
import { MAP_RANGES_NM } from "../sys/settings";
import { distance } from "../nav/geo";
import { MapPageBase } from "./page";
import { checklistKey, engineKey } from "./navmap";
import type { MapLayers, TerrainSystem } from "./types";
import { HAZ } from "../hazards/config";
import { drawTerrainAnnunciation } from "../hazards/terPopup";

// Ranges 1 to 200 NM [EST: the map ranges within those limits].
const TER_RANGES = MAP_RANGES_NM.filter((r) => r >= 1 - 1e-6 && r <= 250 + 1e-6);

export class TerrainPage extends MapPageBase {
  group = "Map" as const;
  name = HAZ.terrainSvt ? "Terrain-SVT" : "Terrain Proximity";
  private idx = TER_RANGES.indexOf(10);
  private lastSerial = 0;
  showAviation = false; // the figure's page shows terrain and obstacles only

  get rangeIndex() {
    return this.idx;
  }
  set rangeIndex(i: number) {
    this.idx = i;
  }
  override ranges() {
    return TER_RANGES;
  }
  owner(): MapView["owner"] {
    return "MFD_TERRAIN";
  }
  override orientation(): MapView["orientation"] {
    const att = this.app.sys.sensors.att;
    return att.valid ? "HDG_UP" : "TRACK_UP";
  }
  override anchor() {
    return this.pointer.active ? { x: 0.5, y: 0.5 } : { x: 0.5, y: 0.65 };
  }
  override layers(): Partial<MapLayers> {
    return { aviation: this.showAviation, flightPlan: true, rangeRing: false, compassArc: true, statusIcons: false, water: false };
  }
  private ter(): TerrainSystem | undefined {
    return this.app.sys.ext.terrainSystem;
  }

  // A new alert (or an escalation) re-ranges the page when the potential impact area would be off
  // the map or too small to see (PG p316). [EST: visible within 1.2x its distance, no more than four
  // ranges out]
  private autoRangeForAlert() {
    const t = this.ter() as (TerrainSystem & { serial?: number }) | undefined;
    const serial = t?.serial ?? 0;
    if (serial === this.lastSerial) return;
    this.lastSerial = serial;
    const z = t?.zoomTarget?.();
    const g = this.app.sys.sensors.gps;
    if (!z || !g.valid) return;
    const want = Math.max(1, distance(g, z) * 1.2);
    const cur = TER_RANGES[this.idx];
    if (cur >= want && cur <= want * 4) return;
    const i = TER_RANGES.findIndex((r) => r >= want - 1e-6);
    this.idx = i < 0 ? TER_RANGES.length - 1 : i;
  }

  draw(ctx: Ctx, now: number) {
    const s = this.app.sys;
    if (HAZ.terrainSvt) this.autoRangeForAlert();
    this.drawMap(ctx, now);
    const r = this.mapRect;
    // GPS altitude box, top right.
    const g = s.sensors.gps;
    const bx = r.x + r.w - 105, by = r.y + 2;
    roundRect(ctx, bx, by, 102, 38, 3, "#000", "#9aa0a6", 1);
    text(ctx, "GPS ALT", bx + 51, by + 10, "#fff", 12, "center", 600);
    if (g.valid) runs(ctx, [[String(Math.round(g.altFt / 10) * 10), COL.magenta, 16, 600], ["FT", COL.magenta, 10, 600], ["GSL", COL.magenta, 10, 600]], bx + 51, by + 32, "center");
    else text(ctx, "_____FT", bx + 51, by + 27, COL.magenta, 15, "center", 600);
    const ter = this.ter();
    // The centre banner (PG Table 6-12): yellow text on black.
    const banner = HAZ.terrainSvt ? ter?.banner?.() ?? null : null;
    if (banner) {
      const w = banner.length * 10 + 24;
      roundRect(ctx, r.x + r.w / 2 - w / 2, r.y + r.h / 2 - 50, w, 28, 3, "#000", "#9aa0a6", 1);
      text(ctx, banner, r.x + r.w / 2, r.y + r.h / 2 - 35, COL.yellow, 18, "center", 600);
    }
    // The alert or status annunciation, bottom left.
    const a = HAZ.terrainSvt ? s.ext.terrainAnnunciation?.() : null;
    if (a) drawTerrainAnnunciation(ctx, r.x + 4, r.y + r.h - 24, a);
  }

  softkeys(): Level {
    const svt = HAZ.terrainSvt;
    return [
      engineKey(this.app),
      null,
      // FLTA alerting inhibited while the annunciator is green (Archer PG p354; DA40 PG p320).
      svt
        ? { label: "Inhibit", on: () => !!this.ter()?.inhibited?.(), press: () => { const t = this.ter(); t?.setInhibit(!t.inhibited()); } }
        : null,
      null, null, null, null, null, null, null,
      { label: "Go Back", press: () => { const p = this.app.mfd.previous; if (p && p !== this) this.app.mfd.show(p, false); } },
      checklistKey(this.app),
    ];
  }

  override menu(): Menu | null {
    const items = [{ label: this.showAviation ? "Hide Aviation Data" : "Show Aviation Data", action: () => { this.showAviation = !this.showAviation; } }];
    if (HAZ.terrainSvt) {
      const t = this.ter();
      items.push({ label: t?.inhibited() ? "Enable TERRAIN-SVT" : "Inhibit TERRAIN-SVT", action: () => { t?.setInhibit(!t.inhibited()); } }); // [EST] wording
    }
    return new Menu("Page Menu", items, 662, 65, 358);
  }
}
