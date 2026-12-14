// Synthetic vision on a display's WebGL canvas: the sky, the terrain with its FLTA tint and the
// runways in GL, then the pathways, airport signs and obstacles in 2-D over them (overlay()).
// The PFD draws the zero-pitch line, the heading marks, the ladder and the flight path marker
// with the same camera (SVT_CAM). One instance per display: the PFD, and the MFD in reversionary.
import type { App } from "../../app";
import type { Ctx } from "../../gdu/draw";
import type { Gdu } from "../../gdu/gdu";
import type { GL } from "./gl";
import { Camera, FT, EARTH_M, SVT_CAM as CAM } from "./camera";
import { Terrain } from "./terrain";
import { Sky } from "./sky";
import { Runways } from "./runways";
import { SvtOverlay } from "./overlay";

// The camera every SVT layer shares with the 2D instruments: the aircraft reference point is at
// (460, 285) and the focal length is 819 px (14.3 px/deg near the centre; 30 deg to the left
// edge, 35 deg to the right edge).
export const SVT_CAM = { cx: CAM.cx, cy: CAM.cy, focal: CAM.focal };

const HAZE: [number, number, number] = [0.47, 0.54, 0.64];
const BELOW_HORIZON: [number, number, number] = [0.36, 0.39, 0.33];

export class Svt {
  cam = new Camera();
  private gl: GL | null = null;
  private failed = false;
  private lost = false;
  private terrain: Terrain | null = null;
  private sky: Sky | null = null;
  private runways: Runways | null = null;
  private over: SvtOverlay;
  private inRegion = false;
  private regionAt = -1e9;
  private regionPos = { lat: 999, lon: 999 };
  // Frame time of the last render (ms), for checking the budget.
  lastRenderMs = 0;

  constructor(public app: App, public target: Gdu = app.pfd) {
    this.over = new SvtOverlay(app.sys, app.sys.sim);
    const canvas = target.gl;
    canvas.addEventListener("webglcontextlost", (e) => {
      e.preventDefault();
      this.lost = true;
      this.gl = this.terrain = this.sky = this.runways = null;
    });
    canvas.addEventListener("webglcontextrestored", () => {
      this.lost = false;
    });
  }

  private init(): boolean {
    if (this.gl) return true;
    if (this.failed || this.lost) return false;
    try {
      const gl = this.target.gl.getContext("webgl2", { antialias: true, alpha: false, depth: true, preserveDrawingBuffer: false, powerPreference: "high-performance" }) as GL | null;
      if (!gl) {
        this.failed = true;
        return false;
      }
      this.gl = gl;
      const sim = this.app.sys.sim;
      this.terrain = new Terrain(gl, sim);
      this.sky = new Sky(gl);
      this.runways = new Runways(gl, sim, this.app.sys);
      return true;
    } catch (e) {
      console.warn("SVT unavailable", e);
      this.failed = true;
      this.gl = null;
      return false;
    }
  }

  // Outside the terrain region the core returns sea level water everywhere.
  private regionCheck(now: number) {
    const g = this.app.sys.sensors.gps;
    const moved = Math.abs(g.lat - this.regionPos.lat) + Math.abs(g.lon - this.regionPos.lon) > 0.05;
    if (!moved && now - this.regionAt < 5000 && now >= this.regionAt) return;
    this.regionAt = now;
    this.regionPos = { lat: g.lat, lon: g.lon };
    const n = 8;
    const grid = this.app.sys.sim.grid(g.lat + 0.2, g.lon - 0.3, 0.05, 0.075, n, n);
    let any = false;
    for (let i = 0; i < n * n; i++) if (!(grid[i] <= -999.5 && grid[i] >= -1000.5)) any = true;
    this.inRegion = any;
  }

  enabled(): boolean {
    const s = this.app.sys;
    const sen = s.sensors;
    if (!s.refs.svtTerrain || !sen.att.valid || !sen.att.headingValid || !sen.gps.valid || sen.gps.dr) return false;
    if (!s.sim.hasTerrain || this.failed || this.lost) return false;
    this.regionCheck(performance.now());
    if (!this.inRegion) return false;
    return this.init();
  }

  private updateCamera() {
    const s = this.app.sys;
    const sen = s.sensors;
    const g = sen.gps;
    const ground = s.sim.groundFt(g.lat, g.lon) * FT;
    const alt = Math.max(g.altFt * FT, ground + 2);
    this.cam.set(g.lat, g.lon, alt, sen.att.heading + g.magVar, sen.att.pitch, sen.att.roll);
  }

  render(now: number): void {
    void now;
    if (!this.init() || !this.gl) return;
    const t0 = performance.now();
    const gl = this.gl;
    if (gl.isContextLost()) return;
    this.updateCamera();
    const cam = this.cam;
    this.terrain!.update(cam, 3);
    const f = this.app.sys.ext.fltaShading?.() ?? null;
    const flta: [number, number] = f ? [f.cautionAboveFt * FT, f.warningAboveFt * FT] : [1e9, 1e9];
    // The hazards module gives the area around the predicted impact; without one, the whole view.
    const a = (f as any)?.area as { lat: number; lon: number; radiusNm: number } | undefined;
    const area = a ? { lat: a.lat, lon: a.lon, radiusM: a.radiusNm * 1852 } : null;
    gl.viewport(0, 0, CAM.w, CAM.h);
    gl.clearDepth(1);
    gl.clear(gl.DEPTH_BUFFER_BIT);
    gl.disable(gl.BLEND);
    gl.disable(gl.CULL_FACE);
    gl.enable(gl.DEPTH_TEST);
    gl.depthFunc(gl.ALWAYS);
    gl.depthMask(true);
    this.sky!.draw(cam, Math.sqrt((2 * Math.max(0, cam.altM)) / EARTH_M), BELOW_HORIZON);
    gl.depthFunc(gl.LESS);
    this.terrain!.draw(cam, flta, area, HAZE);
    gl.depthFunc(gl.LEQUAL);
    this.runways!.draw(cam);
    this.lastRenderMs = performance.now() - t0;
  }

  overlay(ctx: Ctx, now: number): void {
    if (!this.gl) return;
    this.over.draw(ctx, this.cam, now);
  }
}
