// The SVT sky: the same blue gradient as the PFD's plain sky (darker overhead, lighter at the
// horizon), worked out per pixel from the line of sight so it stays right in any attitude. Below
// the geometric horizon (past the dip, where the terrain grids end) it fills with hazy ground.
import { GL, program, uniforms } from "./gl";
import { Camera, SVT_CAM } from "./camera";

const VS = `#version 300 es
in vec2 aXY;
void main() { gl_Position = vec4(aXY, 0.0, 1.0); }`;

const FS = `#version 300 es
precision highp float;
uniform vec3 uR; uniform vec3 uU; uniform vec3 uF;
uniform vec4 uCam; // cx, cy, focal, screen height
uniform float uDip; // radians
uniform vec3 uGround;
out vec4 outColor;
void main() {
  float px = gl_FragCoord.x, py = uCam.w - gl_FragCoord.y;
  vec3 dir = uF + uR * ((px - uCam.x) / uCam.z) + uU * ((uCam.y - py) / uCam.z);
  float e = asin(clamp(dir.z / length(dir), -1.0, 1.0));
  if (e < -uDip) { outColor = vec4(uGround, 1.0); gl_FragDepth = 1.0; return; }
  vec3 top = vec3(0.094, 0.376, 0.659);   // #1860A8
  // Native figure (PG p90): #1860AC down to about 9.5 deg above the horizon, then a near-linear
  // ramp to #2A67B5 at the horizon.
  vec3 hor = vec3(0.165, 0.404, 0.71);
  float t = clamp((e + uDip) / 0.165, 0.0, 1.0);
  outColor = vec4(mix(hor, top, t), 1.0);
  gl_FragDepth = 1.0;
}`;

export class Sky {
  private prog: WebGLProgram;
  private u: Record<string, WebGLUniformLocation>;
  private vao: WebGLVertexArrayObject;
  constructor(private gl: GL) {
    this.prog = program(gl, VS, FS);
    this.u = uniforms(gl, this.prog);
    this.vao = gl.createVertexArray()!;
    gl.bindVertexArray(this.vao);
    const b = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, b);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    const a = gl.getAttribLocation(this.prog, "aXY");
    gl.enableVertexAttribArray(a);
    gl.vertexAttribPointer(a, 2, gl.FLOAT, false, 0, 0);
    gl.bindVertexArray(null);
  }
  draw(cam: Camera, dip: number, ground: [number, number, number]) {
    const gl = this.gl, u = this.u;
    gl.useProgram(this.prog);
    gl.uniform3f(u.uR, ...cam.R);
    gl.uniform3f(u.uU, ...cam.U);
    gl.uniform3f(u.uF, ...cam.F);
    gl.uniform4f(u.uCam, SVT_CAM.cx, SVT_CAM.cy, SVT_CAM.focal, SVT_CAM.h);
    gl.uniform1f(u.uDip, dip);
    gl.uniform3f(u.uGround, ...ground);
    gl.bindVertexArray(this.vao);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.bindVertexArray(null);
  }
}
