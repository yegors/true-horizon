// The SVT terrain: six nested square grids centred on the aircraft (a clipmap), each twice the
// spacing of the one inside it, from the database's 3 arc-second samples near the aircraft to
// 96 arc-seconds out at 150 NM. A level whose centre falls too far behind the aircraft is rebuilt
// in the background a strip of rows per frame from the simulator core's height grid, then swapped
// in whole. Shading: absolute-altitude topographic colours, hill shading from the north-west, a
// fine mottle, the 1 arc-minute grid, distance haze, blue water, and the FLTA caution/warning tint.
import type { SimCore } from "../../sim/core";
import { GL, program, uniforms, PROJECT, DEPTH, FAR_LOG } from "./gl";
import { Camera, M_PER_DEG, SVT_CAM } from "./camera";

const N = 192; // cells per side
const V = N + 1; // vertices per side
const B = V + 2; // fetched samples per side (a border for the normals)
const LEVELS = 6;
const BASE_STEP = 3 / 3600; // degrees of latitude, level 0
const STRIDE = 6; // x, y, h, nx, ny, water
const T = 4; // tiles per side
const TN = N / T; // cells per tile side

const VS = `#version 300 es
precision highp float;
in vec3 aPos; in vec3 aNrm;
uniform vec3 uEye; // eye in this level's metres
uniform vec2 uMinOff; uniform vec2 uMinScale;
out vec3 vN; out float vWater; out float vH; out vec2 vXY; out vec2 vMin; out float vDist;
${PROJECT}
void main() {
  vec3 d = vec3(aPos.xy - uEye.xy, aPos.z - uEye.z);
  d.z -= curvature(d.xy);
  gl_Position = project(d);
  vN = vec3(aNrm.xy, 1.0); vWater = aNrm.z; vH = aPos.z; vXY = aPos.xy;
  vMin = uMinOff + aPos.xy * uMinScale;
  vDist = length(d);
}`;

const FS = `#version 300 es
precision highp float;
in vec3 vN; in float vWater; in float vH; in vec2 vXY; in vec2 vMin; in float vDist;
uniform vec4 uInner; // the finer level's box in this level's metres: cx, cy, half, on
uniform vec2 uFlta; // caution, warning heights (m); 1e9 when quiet
uniform vec4 uFltaArea; // around the predicted impact, this level's metres: x, y, radius, on
uniform vec3 uHaze;
${DEPTH}
out vec4 outColor;
// Value noise, period 256, baked into a mipmapped texture (one fetch instead of four hashes).
uniform sampler2D uNoise;
float vnoise(vec2 p) { return texture(uNoise, p * (1.0 / 256.0)).r; }
vec3 topo(float h) {
  vec3 c = vec3(0.20, 0.25, 0.12);
  c = mix(c, vec3(0.275, 0.282, 0.165), smoothstep(0.0, 250.0, h));
  c = mix(c, vec3(0.34, 0.32, 0.19), smoothstep(250.0, 700.0, h));
  c = mix(c, vec3(0.42, 0.37, 0.23), smoothstep(700.0, 1200.0, h));
  c = mix(c, vec3(0.49, 0.42, 0.29), smoothstep(1200.0, 1700.0, h));
  c = mix(c, vec3(0.56, 0.52, 0.43), smoothstep(1700.0, 2200.0, h));
  c = mix(c, vec3(0.68, 0.68, 0.67), smoothstep(2200.0, 2700.0, h));
  c = mix(c, vec3(0.88, 0.89, 0.92), smoothstep(2700.0, 3300.0, h));
  return c;
}
void main() {
  if (uInner.w > 0.5 && abs(vXY.x - uInner.x) < uInner.z && abs(vXY.y - uInner.y) < uInner.z) discard;
  vec3 n = normalize(vN);
  vec3 L = normalize(vec3(-0.5, 0.5, 0.75));
  float lit = 0.36 + 0.86 * max(dot(n, L), 0.0);
  // The database's texture, approximated: a mottle at two scales (minutes: 1' ~ 1.85 km).
  float m = vnoise(vMin * 90.0) * 0.35 + vnoise(vMin * 30.0) * 0.4 + vnoise(vMin * 7.0) * 0.25;
  vec3 c;
  if (vWater > 0.5) {
    c = vec3(0.10, 0.21, 0.46) * (0.92 + 0.1 * m);
  } else {
    c = topo(vH) * lit * (0.82 + 0.36 * m);
    float inArea = uFltaArea.w > 0.5 ? 1.0 - smoothstep(uFltaArea.z * 0.85, uFltaArea.z, length(vXY - uFltaArea.xy)) : 1.0;
    if (vH > uFlta.y && inArea > 0.0) c = mix(c, vec3(0.91, 0.25, 0.16) * (0.3 + 0.8 * lit) * (0.8 + 0.4 * m), 0.88 * inArea);
    else if (vH > uFlta.x && inArea > 0.0) c = mix(c, vec3(0.96, 0.85, 0.0) * (0.3 + 0.8 * lit) * (0.8 + 0.4 * m), 0.88 * inArea);
  }
  // 1 arc-minute grid, true north, fading with distance.
  vec2 g = abs(fract(vMin + 0.5) - 0.5) / max(fwidth(vMin), vec2(1e-5));
  float line = 1.0 - min(min(g.x, g.y), 1.0);
  float gridFade = 1.0 - smoothstep(4000.0, 16000.0, vDist);
  c = mix(c, c * 0.62, line * 0.55 * gridFade);
  float haze = 0.5 * (1.0 - exp(-vDist / 70000.0));
  c = mix(c, uHaze, haze);
  outColor = vec4(c, 1.0);
  logDepth(1.0);
}`;

interface Level {
  k: number;
  step: number; // degrees of latitude
  stepM: number;
  clat: number;
  clon: number;
  mPerDegLon: number;
  buf: WebGLBuffer | null;
  ready: boolean;
  tileZ: Float32Array; // per tile: min, max height (m)
}
interface Build {
  level: Level;
  clat: number;
  clon: number;
  stepLon: number;
  rows: number;
  heights: Float32Array;
}

export class Terrain {
  private prog: WebGLProgram;
  private u: Record<string, WebGLUniformLocation>;
  private index: WebGLBuffer;
  private vao: WebGLVertexArrayObject[] = [];
  levels: Level[] = [];
  private build: Build | null = null;
  private verts = new Float32Array(V * V * STRIDE);
  private noise: WebGLTexture;

  constructor(private gl: GL, private sim: SimCore) {
    this.prog = program(gl, VS, FS);
    this.u = uniforms(gl, this.prog);
    const idx = new Uint32Array(N * N * 6);
    let o = 0;
    // Tile-major, so the tiles out of view can be skipped with one range per run of visible tiles.
    for (let tj = 0; tj < T; tj++)
      for (let ti = 0; ti < T; ti++)
        for (let j = tj * TN; j < (tj + 1) * TN; j++)
          for (let i = ti * TN; i < (ti + 1) * TN; i++) {
        const a = j * V + i, b = a + 1, c = a + V, d = c + 1;
        idx[o++] = a; idx[o++] = c; idx[o++] = b;
        idx[o++] = b; idx[o++] = c; idx[o++] = d;
      }
    this.noise = makeNoiseTexture(gl);
    this.index = gl.createBuffer()!;
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.index);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, idx, gl.STATIC_DRAW);
    for (let k = 0; k < LEVELS; k++) {
      const step = BASE_STEP * (1 << k);
      this.levels.push({ k, step, stepM: step * M_PER_DEG, clat: 0, clon: 0, mPerDegLon: M_PER_DEG, buf: null, ready: false, tileZ: new Float32Array(T * T * 2) });
    }
  }

  // Schedules and advances the rebuilds. A level that is missing or far off is built at once
  // (the first frame after a scenario change); otherwise rows are fetched within the time budget.
  update(cam: Camera, budgetMs: number) {
    const t0 = performance.now();
    for (const L of this.levels) {
      const span = N * L.stepM;
      const off = Math.hypot((cam.lon - L.clon) * M_PER_DEG * Math.cos((cam.lat * Math.PI) / 180), (cam.lat - L.clat) * M_PER_DEG);
      const stale = !L.ready || off > span * 0.4;
      if (stale) {
        if (this.build && this.build.level !== L) this.build = null;
        if (!this.build) this.start(L, cam);
        this.finish(Infinity);
      }
    }
    if (!this.build) {
      // The finest level that has drifted, first.
      for (const L of this.levels) {
        const span = N * L.stepM;
        const off = Math.hypot((cam.lon - L.clon) * M_PER_DEG * Math.cos((cam.lat * Math.PI) / 180), (cam.lat - L.clat) * M_PER_DEG);
        if (off > span * 0.12) {
          this.start(L, cam);
          break;
        }
      }
    }
    if (this.build) this.finish(t0 + budgetMs);
  }

  private start(L: Level, cam: Camera) {
    // Centres snap to 4 cells so the grid does not swim as it follows the aircraft.
    const snap = L.step * 4;
    const clat = Math.round(cam.lat / snap) * snap;
    const stepLon = L.step / Math.cos((clat * Math.PI) / 180);
    const clon = Math.round(cam.lon / (stepLon * 4)) * stepLon * 4;
    this.build = { level: L, clat, clon, stepLon, rows: 0, heights: new Float32Array(B * B) };
  }

  private finish(deadline: number) {
    const b = this.build!;
    const north = b.clat + (N / 2 + 1) * b.level.step;
    const west = b.clon - (N / 2 + 1) * b.stepLon;
    while (b.rows < B) {
      const n = Math.min(32, B - b.rows);
      const g = this.sim.grid(north - b.rows * b.level.step, west, b.level.step, b.stepLon, B, n);
      b.heights.set(g.subarray(0, B * n), b.rows * B);
      b.rows += n;
      if (performance.now() > deadline) return;
    }
    this.upload(b);
    this.build = null;
  }

  private upload(b: Build) {
    const L = b.level;
    const h = b.heights;
    const v = this.verts;
    const stepM = L.step * M_PER_DEG;
    const height = (r: number, c: number) => {
      const x = h[r * B + c];
      return x <= -999.5 ? -1000 - x : x;
    };
    let o = 0;
    for (let j = 0; j < V; j++)
      for (let i = 0; i < V; i++) {
        const raw = h[(j + 1) * B + i + 1];
        const water = raw <= -999.5;
        const z = water ? -1000 - raw : raw;
        const dx = (height(j + 1, i + 2) - height(j + 1, i)) / (2 * stepM);
        const dy = (height(j, i + 1) - height(j + 2, i + 1)) / (2 * stepM);
        v[o++] = (i - N / 2) * stepM;
        v[o++] = (N / 2 - j) * stepM;
        v[o++] = z;
        v[o++] = -dx;
        v[o++] = -dy;
        v[o++] = water ? 1 : 0;
      }
    const gl = this.gl;
    if (!L.buf) L.buf = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, L.buf);
    gl.bufferData(gl.ARRAY_BUFFER, v, gl.STATIC_DRAW);
    if (!this.vao[L.k]) {
      const vao = gl.createVertexArray()!;
      gl.bindVertexArray(vao);
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.index);
      gl.bindBuffer(gl.ARRAY_BUFFER, L.buf);
      const aPos = gl.getAttribLocation(this.prog, "aPos"), aNrm = gl.getAttribLocation(this.prog, "aNrm");
      gl.enableVertexAttribArray(aPos);
      gl.vertexAttribPointer(aPos, 3, gl.FLOAT, false, STRIDE * 4, 0);
      gl.enableVertexAttribArray(aNrm);
      gl.vertexAttribPointer(aNrm, 3, gl.FLOAT, false, STRIDE * 4, 12);
      gl.bindVertexArray(null);
      this.vao[L.k] = vao;
    }
    L.clat = b.clat;
    L.clon = b.clon;
    L.mPerDegLon = M_PER_DEG * Math.cos((b.clat * Math.PI) / 180);
    for (let t = 0; t < T * T; t++) {
      const ti = t % T, tj = Math.floor(t / T);
      let lo = 1e9, hi = -1e9;
      for (let j = tj * TN; j <= (tj + 1) * TN; j++)
        for (let i = ti * TN; i <= (ti + 1) * TN; i++) {
          const z = v[(j * V + i) * STRIDE + 2];
          if (z < lo) lo = z;
          if (z > hi) hi = z;
        }
      L.tileZ[t * 2] = lo;
      L.tileZ[t * 2 + 1] = hi;
    }
    L.ready = true;
  }

  // A tile is skipped when its box (with the curvature drop) is wholly behind the eye or wholly
  // outside the left or right edge of the view.
  private tileVisible(cam: Camera, L: Level, t: number): boolean {
    const ti = t % T, tj = Math.floor(t / T);
    const ex = (cam.lon - L.clon) * L.mPerDegLon, ey = (cam.lat - L.clat) * M_PER_DEG;
    const x0 = (ti * TN - N / 2) * L.stepM - ex, x1 = x0 + TN * L.stepM;
    const y1 = (N / 2 - tj * TN) * L.stepM - ey, y0 = y1 - TN * L.stepM;
    let behind = 0, left = 0, right = 0;
    for (let c = 0; c < 8; c++) {
      const x = c & 1 ? x1 : x0, y = c & 2 ? y1 : y0;
      const drop = (x * x + y * y) / 12742000;
      const z = (c & 4 ? L.tileZ[t * 2 + 1] : L.tileZ[t * 2] - drop) - cam.altM;
      const p = cam.cam([x, y, z]);
      if (p[2] < 1) behind++;
      else {
        if (p[0] * SVT_CAM.focal > (SVT_CAM.w - SVT_CAM.cx + 4) * p[2] && Math.abs(p[1]) < 1e12) right++;
        if (-p[0] * SVT_CAM.focal > (SVT_CAM.cx + 4) * p[2]) left++;
      }
    }
    if (behind === 8) return false;
    if (behind === 0 && (right === 8 || left === 8)) return false;
    return true;
  }

  draw(cam: Camera, flta: [number, number], area: { lat: number; lon: number; radiusM: number } | null, haze: [number, number, number]) {
    const gl = this.gl, u = this.u;
    gl.useProgram(this.prog);
    gl.uniform3f(u.uR, ...cam.R);
    gl.uniform3f(u.uU, ...cam.U);
    gl.uniform3f(u.uF, ...cam.F);
    gl.uniform4f(u.uP, (2 * SVT_CAM.focal) / SVT_CAM.w, (2 * SVT_CAM.cx) / SVT_CAM.w - 1, (2 * SVT_CAM.focal) / SVT_CAM.h, 1 - (2 * SVT_CAM.cy) / SVT_CAM.h);
    gl.uniform1f(u.uFarLog, FAR_LOG);
    gl.uniform2f(u.uFlta, flta[0], flta[1]);
    gl.uniform3f(u.uHaze, ...haze);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, this.noise);
    gl.uniform1i(u.uNoise, 0);
    for (const L of this.levels) {
      if (!L.ready) continue;
      gl.uniform3f(u.uEye, (cam.lon - L.clon) * L.mPerDegLon, (cam.lat - L.clat) * M_PER_DEG, cam.altM);
      const m = (x: number) => ((x % 64) + 64) % 64;
      gl.uniform2f(u.uMinOff, m(L.clon * 60), m(L.clat * 60));
      gl.uniform2f(u.uMinScale, 60 / L.mPerDegLon, 60 / M_PER_DEG);
      if (area) gl.uniform4f(u.uFltaArea, (area.lon - L.clon) * L.mPerDegLon, (area.lat - L.clat) * M_PER_DEG, area.radiusM, 1);
      else gl.uniform4f(u.uFltaArea, 0, 0, 0, 0);
      const inner = L.k > 0 ? this.levels[L.k - 1] : null;
      if (inner && inner.ready) {
        gl.uniform4f(u.uInner, (inner.clon - L.clon) * L.mPerDegLon, (inner.clat - L.clat) * M_PER_DEG, (N / 2) * inner.stepM - 1.5 * L.stepM, 1);
      } else gl.uniform4f(u.uInner, 0, 0, 0, 0);
      gl.bindVertexArray(this.vao[L.k]);
      const per = TN * TN * 6;
      let run = -1;
      for (let t = 0; t <= T * T; t++) {
        const vis = t < T * T && this.tileVisible(cam, L, t);
        if (vis && run < 0) run = t;
        if (!vis && run >= 0) {
          gl.drawElements(gl.TRIANGLES, (t - run) * per, gl.UNSIGNED_INT, run * per * 4);
          run = -1;
        }
      }
    }
    gl.bindVertexArray(null);
  }
}

// Smooth value noise over a 256 x 256 lattice that wraps, sampled 2 texels per lattice cell.
function makeNoiseTexture(gl: GL): WebGLTexture {
  const P = 256, R = 2, S = P * R;
  const lattice = new Float32Array(P * P);
  let seed = 0x2545f491;
  for (let i = 0; i < lattice.length; i++) {
    seed ^= seed << 13;
    seed ^= seed >>> 17;
    seed ^= seed << 5;
    lattice[i] = ((seed >>> 0) % 10007) / 10006;
  }
  const at = (x: number, y: number) => lattice[(y & (P - 1)) * P + (x & (P - 1))];
  const px = new Uint8Array(S * S);
  for (let y = 0; y < S; y++)
    for (let x = 0; x < S; x++) {
      const fx = x / R, fy = y / R;
      const ix = Math.floor(fx), iy = Math.floor(fy);
      let u = fx - ix, v = fy - iy;
      u = u * u * (3 - 2 * u);
      v = v * v * (3 - 2 * v);
      const a = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * u;
      const b = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * u;
      px[y * S + x] = Math.round((a + (b - a) * v) * 255);
    }
  const t = gl.createTexture()!;
  gl.bindTexture(gl.TEXTURE_2D, t);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, S, S, 0, gl.RED, gl.UNSIGNED_BYTE, px);
  gl.generateMipmap(gl.TEXTURE_2D);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.REPEAT);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.REPEAT);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.bindTexture(gl.TEXTURE_2D, null);
  return t;
}
