// The simulator core (core/SimCore.cpp compiled to simcore.wasm): True Horizon's FlightModel with
// the DA40 NG's hands and systems around it, over the True Horizon pages' terrain region.
// Everything the avionics know about the aircraft and the world's ground comes through here.
import { C, S } from "./layout.gen";

export type StateName = keyof typeof S;
export type ControlName = keyof typeof C;

interface Exports {
  memory: WebAssembly.Memory;
  _initialize?: () => void;
  controls(): number;
  state(): number;
  controlCount(): number;
  stateCount(): number;
  init(year: number): void;
  place(lat: number, lon: number, feet: number, heading: number, kias: number, onGround: number, running: number): void;
  leverAfterPlace(): number;
  setFuel(l: number, r: number, al: number, ar: number): void;
  resetFuelUsed(): void;
  step(dt: number): void;
  regionBuffer(bytes: number): number;
  regionReady(): number;
  height(lat: number, lon: number): number;
  grid(north: number, west: number, stepLat: number, stepLon: number, nx: number, ny: number): number;
  runways(): number;
  runwayCount(): number;
  obstacles(): number;
  obstacleCount(): number;
  magVar(lat: number, lon: number): number;
}

export interface TerrainRunway {
  lat: [number, number];
  lon: [number, number];
  elevFt: [number, number];
  widthFt: number;
  surface: number;
  ident: [string, string];
}
export interface Obstacle {
  lat: number;
  lon: number;
  topFt: number;
  heightFt: number;
  lit: boolean;
  kind: number;
}

export class SimCore {
  private x!: Exports;
  private ctl!: Float32Array;
  private st!: Float64Array;
  hasTerrain = false;
  runwayList: TerrainRunway[] = [];
  obstacleList: Obstacle[] = [];

  static async load(url: string): Promise<SimCore> {
    const core = new SimCore();
    const bytes = await (await fetch(url)).arrayBuffer();
    const { instance } = await WebAssembly.instantiate(bytes, {});
    core.x = instance.exports as unknown as Exports;
    core.x._initialize?.();
    const now = new Date();
    const year = now.getUTCFullYear() + (now.getUTCMonth() + now.getUTCDate() / 31) / 12;
    core.x.init(year);
    core.views();
    return core;
  }

  // Views over the wasm memory go stale when it grows: make them again.
  private views() {
    const buf = this.x.memory.buffer;
    this.ctl = new Float32Array(buf, this.x.controls(), this.x.controlCount());
    this.st = new Float64Array(buf, this.x.state(), this.x.stateCount());
  }
  private fresh() {
    if (this.ctl.buffer !== this.x.memory.buffer || this.ctl.byteLength === 0) this.views();
  }

  get(name: StateName): number {
    this.fresh();
    return this.st[S[name]];
  }
  set(name: ControlName, value: number | boolean) {
    this.fresh();
    this.ctl[C[name]] = typeof value === "boolean" ? (value ? 1 : 0) : value;
  }
  control(name: ControlName): number {
    this.fresh();
    return this.ctl[C[name]];
  }
  // A copy of the whole state, by name.
  snapshot(): Record<StateName, number> {
    this.fresh();
    const out = {} as Record<StateName, number>;
    for (const k of Object.keys(S) as StateName[]) out[k] = this.st[S[k]];
    return out;
  }

  step(dt: number) {
    this.x.step(dt);
  }
  place(lat: number, lon: number, feet: number, headingTrue: number, kias: number, onGround: boolean, running: boolean) {
    this.x.place(lat, lon, feet, headingTrue, kias, onGround ? 1 : 0, running ? 1 : 0);
    if (!onGround) this.set("CPowerLever", this.x.leverAfterPlace());
  }
  leverAfterPlace() {
    return this.x.leverAfterPlace();
  }
  setFuel(l: number, r: number, al = 0, ar = 0) {
    this.x.setFuel(l, r, al, ar);
  }
  resetFuelUsed() {
    this.x.resetFuelUsed();
  }

  // Terrain region bytes (already inflated).
  loadRegion(bytes: Uint8Array): boolean {
    const at = this.x.regionBuffer(bytes.length);
    if (!at) return false;
    new Uint8Array(this.x.memory.buffer, at, bytes.length).set(bytes);
    const ok = this.x.regionReady() >= 0;
    this.views();
    this.hasTerrain = ok;
    if (ok) this.readFeatures();
    return ok;
  }
  private readFeatures() {
    const mem = this.x.memory.buffer;
    const n = this.x.runwayCount(), at = this.x.runways();
    const dv = new DataView(mem);
    const text = (o: number) => {
      let s = "";
      for (let i = 0; i < 4; i++) {
        const c = dv.getUint8(o + i);
        if (c) s += String.fromCharCode(c);
      }
      return s;
    };
    this.runwayList = [];
    for (let i = 0; i < n; i++) {
      const o = at + i * 32;
      this.runwayList.push({
        lat: [dv.getFloat32(o, true), dv.getFloat32(o + 4, true)],
        lon: [dv.getFloat32(o + 8, true), dv.getFloat32(o + 12, true)],
        elevFt: [dv.getInt16(o + 16, true), dv.getInt16(o + 18, true)],
        widthFt: dv.getUint16(o + 20, true),
        surface: dv.getUint8(o + 22),
        ident: [text(o + 24), text(o + 28)],
      });
    }
    const m = this.x.obstacleCount(), ob = this.x.obstacles();
    this.obstacleList = [];
    for (let i = 0; i < m; i++) {
      const o = ob + i * 12;
      const top = dv.getUint16(o + 8, true), h = dv.getUint16(o + 10, true);
      this.obstacleList.push({
        lat: dv.getFloat32(o, true),
        lon: dv.getFloat32(o + 4, true),
        topFt: top & 0x7fff,
        lit: (top & 0x8000) !== 0,
        heightFt: h & 0x0fff,
        kind: h >> 12,
      });
    }
  }

  // Ground under a point, feet.
  groundFt(lat: number, lon: number): number {
    return this.x.height(lat, lon) / 0.3048;
  }
  // Heights in metres of a grid from (north, west); water as -1000 - h. The array is a view into
  // the core's memory, valid until the next call.
  grid(north: number, west: number, stepLat: number, stepLon: number, nx: number, ny: number): Float32Array {
    const at = this.x.grid(north, west, stepLat, stepLon, nx, ny);
    return new Float32Array(this.x.memory.buffer, at, nx * ny);
  }
  magVar(lat: number, lon: number): number {
    return this.x.magVar(lat, lon);
  }
}
