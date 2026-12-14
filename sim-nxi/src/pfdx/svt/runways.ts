// SVT runways: each runway of the terrain region as a flat surface at its threshold elevations,
// painted in the fragment shader (edges, threshold bars, numbers, dashed centre line once close).
// Runways within 45 degrees of the aircraft's heading are light with white markings, the others
// darker grey; the runway of the loaded approach is brighter and boxed in white.
import type { SimCore, TerrainRunway } from "../../sim/core";
import type { Sys } from "../../sys/contracts";
import { GL, program, uniforms, PROJECT, DEPTH, FAR_LOG } from "./gl";
import { Camera, M_PER_DEG, SVT_CAM, FT } from "./camera";

const STRIDE = 13;
const ATLAS_COLS = 8, ATLAS_ROWS = 16;

const VS = `#version 300 es
precision highp float;
in vec3 aPos; in vec2 aUV; in vec4 aDim; // length, width, margin, bearing
in vec3 aMisc; // active, atlas index end 0, atlas index end 1
uniform vec3 uEye;
out vec2 vUV; out vec4 vDim; out vec3 vMisc; out float vDist;
${PROJECT}
void main() {
  vec3 d = aPos - uEye;
  d.z -= curvature(d.xy);
  gl_Position = project(d);
  vUV = aUV; vDim = aDim; vMisc = aMisc; vDist = length(d);
}`;

const FS = `#version 300 es
precision highp float;
in vec2 vUV; in vec4 vDim; in vec3 vMisc; in float vDist;
uniform float uHdg;
uniform sampler2D uAtlas;
${DEPTH}
out vec4 outColor;
float aa(float x, float w) { float f = fwidth(x); return 1.0 - smoothstep(w - f, w + f, abs(x)); }
float number(float idx, float u, float v, float W) {
  if (idx < 0.0) return 0.0;
  float s = (v + 0.42 * W) / (0.84 * W), t = (u - 40.0) / (0.84 * W);
  if (s < 0.0 || s > 1.0 || t < 0.0 || t > 1.0) return 0.0;
  float col = mod(idx, ${ATLAS_COLS}.0), row = floor(idx / ${ATLAS_COLS}.0);
  return texture(uAtlas, vec2((col + s) / ${ATLAS_COLS}.0, (row + 1.0 - t) / ${ATLAS_ROWS}.0)).a;
}
void main() {
  float u = vUV.x, v = vUV.y, L = vDim.x, W = vDim.y, M = vDim.z;
  float hw = W * 0.5;
  bool act = vMisc.x > 0.5;
  if (u < 0.0 || u > L || abs(v) > hw) {
    if (!act) discard;
    float e = min(min(u + M, L + M - u), hw + M - abs(v));
    float f = fwidth(e) * 1.6;
    if (e > f) discard;
    outColor = vec4(1.0);
    logDepth(0.996);
    return;
  }
  float d = abs(mod(vDim.w - uHdg + 540.0, 360.0) - 180.0);
  bool aligned = act || d <= 45.0 || d >= 135.0;
  vec3 base = aligned ? vec3(0.40, 0.40, 0.42) : vec3(0.29, 0.29, 0.30);
  if (act) base *= 1.25;
  float paint = aligned ? 0.95 : 0.58;
  float near = 1.0 - smoothstep(2500.0, 7000.0, vDist);
  float m = 0.0;
  m = max(m, aa(abs(v) - (hw - 1.5), 0.8));                    // edge lines
  float ue = min(u, L - u);
  float stripeW = W / 10.0;
  if (ue > 6.0 && ue < 36.0 && abs(v) > 3.0 && abs(v) < hw - 3.0)
    m = max(m, near * aa(mod(v + hw, stripeW) - stripeW * 0.5, stripeW * 0.25)); // threshold bars
  if (u > 140.0 && u < L - 140.0 && fract(u / 60.0) < 0.5) m = max(m, near * aa(v, 0.5)); // centre line
  m = max(m, near * number(vMisc.y, u, v, W));
  m = max(m, near * number(vMisc.z, L - u, -v, W));
  outColor = vec4(mix(base, vec3(paint), m), 1.0);
  logDepth(0.996);
}`;

export class Runways {
  private prog: WebGLProgram;
  private u: Record<string, WebGLUniformLocation>;
  private vao: WebGLVertexArrayObject;
  private vbuf: WebGLBuffer;
  private ibuf: WebGLBuffer;
  private tex: WebGLTexture;
  private count = 0;
  private olat = NaN;
  private olon = 0;
  private mPerDegLon = M_PER_DEG;
  private atlas = new Map<string, number>();
  private activeKey = "";

  constructor(private gl: GL, private sim: SimCore, private sys: Sys) {
    this.prog = program(gl, VS, FS);
    this.u = uniforms(gl, this.prog);
    this.vbuf = gl.createBuffer()!;
    this.ibuf = gl.createBuffer()!;
    this.vao = gl.createVertexArray()!;
    gl.bindVertexArray(this.vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.vbuf);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.ibuf);
    const at = (name: string, n: number, off: number) => {
      const a = gl.getAttribLocation(this.prog, name);
      gl.enableVertexAttribArray(a);
      gl.vertexAttribPointer(a, n, gl.FLOAT, false, STRIDE * 4, off * 4);
    };
    at("aPos", 3, 0);
    at("aUV", 2, 3);
    at("aDim", 4, 5);
    at("aMisc", 3, 9);
    gl.bindVertexArray(null);
    this.tex = this.makeAtlas(sim.runwayList);
  }

  // Runway numbers drawn once into a texture: white figures, tall and narrow as painted.
  private makeAtlas(list: TerrainRunway[]): WebGLTexture {
    const cw = 128, ch = 64;
    const c = document.createElement("canvas");
    c.width = cw * ATLAS_COLS;
    c.height = ch * ATLAS_ROWS;
    const x = c.getContext("2d")!;
    x.fillStyle = "#fff";
    x.textAlign = "center";
    x.textBaseline = "middle";
    x.font = "700 56px Roboto, sans-serif";
    for (const r of list)
      for (const id of r.ident) {
        if (!id || this.atlas.has(id) || this.atlas.size >= ATLAS_COLS * ATLAS_ROWS) continue;
        const i = this.atlas.size;
        this.atlas.set(id, i);
        x.fillText(id, (i % ATLAS_COLS) * cw + cw / 2, Math.floor(i / ATLAS_COLS) * ch + ch / 2 + 2, cw - 8);
      }
    const gl = this.gl;
    const t = gl.createTexture()!;
    gl.bindTexture(gl.TEXTURE_2D, t);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, c);
    gl.generateMipmap(gl.TEXTURE_2D);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    return t;
  }

  // The runway of the loaded approach: "KBFI-ILS 14R" gives KBFI and 14R.
  private approachRunway(): { apt: string; rwy: string } | null {
    const a = this.sys.fms.plan().approachLoaded;
    if (!a) return null;
    const apt = a.split(/[-\s]/)[0];
    const m = a.match(/(\d{1,2}[LRC]?)(?!.*\d)/);
    return m ? { apt, rwy: m[1].padStart(2, "0") } : null;
  }

  private rebuild(cam: Camera, active: { apt: string; rwy: string } | null) {
    this.olat = cam.lat;
    this.olon = cam.lon;
    this.mPerDegLon = M_PER_DEG * Math.cos((cam.lat * Math.PI) / 180);
    const aptPos = active ? this.sys.db.airport(active.apt) : undefined;
    const verts: number[] = [];
    const idx: number[] = [];
    for (const r of this.sim.runwayList) {
      const p = r.lat.map((la, i) => [(r.lon[i] - this.olon) * this.mPerDegLon, (la - this.olat) * M_PER_DEG]);
      if (Math.hypot(p[0][0], p[0][1]) > 70000) continue;
      const dx = p[1][0] - p[0][0], dy = p[1][1] - p[0][1];
      const L = Math.hypot(dx, dy);
      if (L < 50 || r.ident.some((id) => /W$/.test(id))) continue; // seaplane lanes are water
      const W = Math.max(15, (r.widthFt || 75) * FT);
      const brg = ((Math.atan2(dx, dy) * 180) / Math.PI + 360) % 360;
      const ex = dx / L, ey = dy / L; // along
      const rx = ey, ry = -ex; // right of the direction end 0 to end 1
      const ids = r.ident.map((id) => id.padStart(2, "0"));
      let isActive = false;
      if (active && aptPos && (ids[0] === active.rwy || ids[1] === active.rwy)) {
        const km = Math.hypot((r.lat[0] - aptPos.lat) * M_PER_DEG, (r.lon[0] - aptPos.lon) * this.mPerDegLon);
        isActive = km < 6000;
      }
      const M = isActive ? Math.max(30, W * 0.6) : 0;
      const a0 = this.atlas.get(r.ident[0]) ?? -1, a1 = this.atlas.get(r.ident[1]) ?? -1;
      // Laid on the terrain (the database's ground, which the aircraft rolls on) in strips, so
      // the surface never floats over or sinks into the mesh; the thresholds' published
      // elevations can differ from the terrain cells by several feet.
      const strips = Math.max(1, Math.ceil((L + 2 * M) / 250));
      const base = verts.length / STRIDE;
      for (let k = 0; k <= strips; k++) {
        const u = -M + ((L + 2 * M) * k) / strips;
        for (const sv of [-1, 1]) {
          const v = sv * (W / 2 + M);
          const x = p[0][0] + ex * u + rx * v, y = p[0][1] + ey * u + ry * v;
          const z = this.sim.groundFt(this.olat + y / M_PER_DEG, this.olon + x / this.mPerDegLon) * FT + 0.5;
          verts.push(x, y, z, u, v, L, W, M, brg, isActive ? 1 : 0, a0, a1, 0);
        }
        if (k < strips) {
          const a = base + k * 2;
          idx.push(a, a + 1, a + 2, a + 2, a + 1, a + 3);
        }
      }
    }
    const gl = this.gl;
    gl.bindBuffer(gl.ARRAY_BUFFER, this.vbuf);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(verts), gl.STATIC_DRAW);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.ibuf);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint32Array(idx), gl.STATIC_DRAW);
    this.count = idx.length;
  }

  draw(cam: Camera) {
    const active = this.approachRunway();
    const key = active ? active.apt + active.rwy : "";
    const far = isNaN(this.olat) || Math.hypot((cam.lat - this.olat) * M_PER_DEG, (cam.lon - this.olon) * this.mPerDegLon) > 25000;
    if (far || key !== this.activeKey) {
      this.activeKey = key;
      this.rebuild(cam, active);
    }
    if (!this.count) return;
    const gl = this.gl, u = this.u;
    gl.useProgram(this.prog);
    gl.uniform3f(u.uR, ...cam.R);
    gl.uniform3f(u.uU, ...cam.U);
    gl.uniform3f(u.uF, ...cam.F);
    gl.uniform4f(u.uP, (2 * SVT_CAM.focal) / SVT_CAM.w, (2 * SVT_CAM.cx) / SVT_CAM.w - 1, (2 * SVT_CAM.focal) / SVT_CAM.h, 1 - (2 * SVT_CAM.cy) / SVT_CAM.h);
    gl.uniform1f(u.uFarLog, FAR_LOG);
    gl.uniform3f(u.uEye, (cam.lon - this.olon) * this.mPerDegLon, (cam.lat - this.olat) * M_PER_DEG, cam.altM);
    gl.uniform1f(u.uHdg, cam.heading);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, this.tex);
    gl.uniform1i(u.uAtlas, 0);
    gl.bindVertexArray(this.vao);
    gl.drawElements(gl.TRIANGLES, this.count, gl.UNSIGNED_INT, 0);
    gl.bindVertexArray(null);
  }
}
