// Small WebGL2 helpers and the GLSL shared by the SVT shaders: the camera projection with a
// logarithmic depth (terrain runs from a few metres to a few hundred kilometres away).
export type GL = WebGL2RenderingContext;

export function program(gl: GL, vs: string, fs: string): WebGLProgram {
  const sh = (type: number, src: string) => {
    const s = gl.createShader(type)!;
    gl.shaderSource(s, src);
    gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS) && !gl.isContextLost()) throw new Error("SVT shader: " + gl.getShaderInfoLog(s) + "\n" + src);
    return s;
  };
  const p = gl.createProgram()!;
  gl.attachShader(p, sh(gl.VERTEX_SHADER, vs));
  gl.attachShader(p, sh(gl.FRAGMENT_SHADER, fs));
  gl.linkProgram(p);
  if (!gl.getProgramParameter(p, gl.LINK_STATUS) && !gl.isContextLost()) throw new Error("SVT link: " + gl.getProgramInfoLog(p));
  return p;
}

export function uniforms(gl: GL, p: WebGLProgram): Record<string, WebGLUniformLocation> {
  const out: Record<string, WebGLUniformLocation> = {};
  const n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS) as number;
  for (let i = 0; i < n; i++) {
    const info = gl.getActiveUniform(p, i)!;
    out[info.name.replace(/\[0\]$/, "")] = gl.getUniformLocation(p, info.name)!;
  }
  return out;
}

export const FAR_LOG = 1 / Math.log2(3e6 + 1);

// Every SVT vertex shader includes this: `d` is the point relative to the eye in east-north-up
// metres (curvature already taken off); it returns the clip position and the distance along the
// line of sight for the fragment's depth.
export const PROJECT = `
uniform vec3 uR; uniform vec3 uU; uniform vec3 uF;
uniform vec4 uP; // 2f/W, 2cx/W-1, 2f/H, 1-2cy/H
out float vW;
vec4 project(vec3 d) {
  float xc = dot(d, uR), yc = dot(d, uU), zf = dot(d, uF);
  vW = zf;
  return vec4(xc * uP.x + zf * uP.y, yc * uP.z + zf * uP.w, zf - 2.0, zf);
}
float curvature(vec2 xy) { return dot(xy, xy) / (2.0 * 6371000.0); }
`;
export const DEPTH = `
in float vW;
uniform float uFarLog;
void logDepth(float bias) { gl_FragDepth = log2(max(1.0, vW * bias + 1.0)) * uFarLog; }
`;
