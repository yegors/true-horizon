// Airport hot spots for SafeTaxi (PG p390): the areas of an airport surface where runway incursions
// and confusion happen most, drawn as a translucent magenta outline. The positions were read off the
// FAA airport diagrams (d-TPP, cycle 2612) through their georeference; the FAA publishes the hot spots
// only as circles on those diagrams, so these are as accurate as the drawing. [EST outlines]
import type { Ctx } from "../gdu/draw";
import type { MapCtx } from "./types";

export interface HotSpot {
  apt: string;
  id: string;
  lat: number;
  lon: number;
  rx: number; // NM east-west
  ry: number; // NM north-south
}

export const HOT_SPOTS: HotSpot[] = [
  { apt: "KSEA", id: "HS 1", lat: 47.45472, lon: -122.30942, rx: 0.052, ry: 0.052 },
  { apt: "KBFI", id: "HS 1", lat: 47.53997, lon: -122.31277, rx: 0.017, ry: 0.017 },
  { apt: "KBFI", id: "HS 2", lat: 47.52719, lon: -122.29912, rx: 0.031, ry: 0.031 },
  { apt: "KBFI", id: "HS 3", lat: 47.52665, lon: -122.30072, rx: 0.031, ry: 0.031 },
  { apt: "KPAE", id: "HS 1", lat: 47.89777, lon: -122.28317, rx: 0.02, ry: 0.074 },
  { apt: "KGRF", id: "HS 1", lat: 47.08025, lon: -122.58364, rx: 0.027, ry: 0.027 },
];

// An airport's hot spots, on a map in SafeTaxi range.
export function drawHotSpots(ctx: Ctx, mc: MapCtx, apt: string) {
  for (const h of HOT_SPOTS) {
    if (h.apt !== apt) continue;
    const [x, y] = mc.toScreen(h.lat, h.lon);
    const rx = Math.max(6, h.rx * mc.ppn), ry = Math.max(6, h.ry * mc.ppn);
    if (!mc.inside(x, y, -Math.max(rx, ry))) continue;
    ctx.save();
    ctx.beginPath();
    // North-south ellipse, turned with the map.
    ctx.ellipse(x, y, rx, ry, (-mc.upTrue * Math.PI) / 180, 0, Math.PI * 2);
    ctx.fillStyle = "rgba(196, 92, 214, 0.28)";
    ctx.fill();
    ctx.lineWidth = Math.max(2, Math.min(7, Math.min(rx, ry) * 0.18));
    ctx.strokeStyle = "rgba(214, 128, 228, 0.6)";
    ctx.stroke();
    ctx.restore();
  }
}
