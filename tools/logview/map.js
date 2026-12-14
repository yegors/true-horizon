// The track on a 3D map: the ground's own shape under it, the track coloured by any series, a mark for the
// cursor, and a curtain down to the ground where the log was above it. MapLibre GL draws it; the pictures come
// from the web by where the map looks (OpenFreeMap's streets, Esri's imagery, Mapzen's terrain on AWS).

import { before, valueAt, show } from "./model.js";

const STREETS = "https://tiles.openfreemap.org/styles/dark";
const IMAGERY = "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}";
const TERRAIN = "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png";
const NIGHT = "#03060a";
// Magnitude: one hue, dark to light on a dark map. Polarity: blue and red about a grey middle.
const SEQUENTIAL = ["#1757ac", "#2370cd", "#338ced", "#6aabf1", "#9dc8f7", "#cce3fd", "#f3f8ff"];
const DIVERGING = ["#338ced", "#5f9fe6", "#8fb3d9", "#8a8f96", "#dc9a95", "#e77a76", "#eb6263"];
const PLAIN = "#9be3ff";
const AIRBORNE = 45;  // Metres above the ground before a curtain is hung: under it, GPS height is the road's.

const ok = (x) => x === x && x !== Infinity && x !== -Infinity;

function bareStyle() {
  return { version: 8, sources: {}, layers: [{ id: "background", type: "background", paint: { "background-color": "#070c12" } }] };
}

// The streets in the viewer's own night colours: ground, water, roads by rank, names in the dim ink.
const TINT = [
  [/^background$/, { "background-color": "#070d14" }],
  [/^water$/, { "fill-color": "#03070c" }],
  [/^waterway$/, { "line-color": "#03070c" }],
  [/^landuse_residential$/, { "fill-color": "#0a131c", "fill-opacity": 0.7 }],
  [/^(landcover_wood|landuse_park)$/, { "fill-color": "#0a1a1c" }],
  [/^building$/, { "fill-color": "#0d1823", "fill-outline-color": "#16202b" }],
  [/^aeroway-(runway|taxiway)$/, { "line-color": "#31465c" }],
  [/^aeroway-runway-casing$/, { "line-color": "#0a121b" }],
  [/^aeroway-area$/, { "fill-color": "#0d1823" }],
  [/^highway_path$/, { "line-color": "#141f2b" }],
  [/^highway_minor$/, { "line-color": "#1c2a39" }],
  [/^highway_(major|motorway)_casing$/, { "line-color": "#060b11" }],
  [/^highway_major_(inner|subtle)$/, { "line-color": "#2b3f55" }],
  [/^highway_motorway_(inner|subtle)$/, { "line-color": "#3d5873" }],
  [/^railway/, { "line-color": "#182430" }],
  [/^boundary/, { "line-color": "#243243" }],
  [/^highway_name/, { "text-color": "#62758a", "text-halo-color": "#03060a" }],
  [/^water_name$/, { "text-color": "#31465c", "text-halo-color": "#03070c" }],
  [/^place_/, { "text-color": "#98a9bb", "text-halo-color": "#03060acc" }],
];
function retint(style) {
  for (const layer of style.layers) {
    for (const [match, paint] of TINT) {
      if (match.test(layer.id)) { layer.paint = { ...layer.paint, ...paint }; delete layer.paint["fill-pattern"]; }
    }
  }
}

async function baseStyle() {
  let style;
  try {
    const r = await fetch(STREETS);
    style = r.ok ? await r.json() : bareStyle();
  } catch { style = bareStyle(); }
  retint(style);
  style.sources.imagery = { type: "raster", tiles: [IMAGERY], tileSize: 256, maxzoom: 19,
    attribution: "Imagery © Esri, Maxar, Earthstar Geographics" };
  style.sources.dem = { type: "raster-dem", tiles: [TERRAIN], tileSize: 256, maxzoom: 14, encoding: "terrarium",
    attribution: "Terrain: Mapzen, AWS" };
  style.sources.shade = { ...style.sources.dem };
  const first = style.layers.findIndex((l) => l.type !== "background");
  style.layers.splice(first < 0 ? style.layers.length : first, 0,
    { id: "th-imagery", type: "raster", source: "imagery", layout: { visibility: "none" }, paint: { "raster-saturation": -0.25, "raster-brightness-max": 0.86 } });
  // The ground's relief over the streets' flat colours, under the roads and names.
  const road = style.layers.findIndex((l) => l.type === "line" || l.type === "symbol");
  style.layers.splice(road < 0 ? style.layers.length : road, 0,
    { id: "th-shade", type: "hillshade", source: "shade", paint: { "hillshade-exaggeration": 0.5, "hillshade-shadow-color": "#000000", "hillshade-highlight-color": "#3a5068", "hillshade-accent-color": "#0a121b" } });
  style.terrain = { source: "dem", exaggeration: 1 };  // True to scale: the curtain's heights are.
  style.sky = { "sky-color": "#0a1826", "horizon-color": "#1c3147", "fog-color": "#0a121b", "fog-ground-blend": 0.6, "horizon-fog-blend": 0.7, "sky-horizon-blend": 0.9, "atmosphere-blend": 0.6 };
  return style;
}

// The ground's height under each fix, from the same terrain pictures the map is shaped by (Terrarium: metres
// = R * 256 + G + B / 256 - 32768). The zoom is the finest that covers the track in a few dozen pictures.
const tiles = new Map();
function tile(z, x, y) {
  const key = `${z}/${x}/${y}`;
  if (!tiles.has(key)) {
    tiles.set(key, (async () => {
      const r = await fetch(TERRAIN.replace("{z}", z).replace("{x}", x).replace("{y}", y));
      if (!r.ok) throw new Error("no terrain");
      const bitmap = await createImageBitmap(await r.blob());
      const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
      const c = canvas.getContext("2d", { willReadFrequently: true });
      c.drawImage(bitmap, 0, 0);
      return { size: bitmap.width, data: c.getImageData(0, 0, bitmap.width, bitmap.height).data };
    })());
  }
  return tiles.get(key);
}
const tileX = (lon, z) => (lon + 180) / 360 * 2 ** z;
const tileY = (lat, z) => (1 - Math.asinh(Math.tan(lat * Math.PI / 180)) / Math.PI) / 2 * 2 ** z;

async function groundUnder(k) {
  const n = k.t.length;
  if (!n) return null;
  let z = 13, wanted;
  for (; z >= 6; z--) {
    wanted = new Set();
    for (let i = 0; i < n; i++) wanted.add(`${Math.floor(tileX(k.lon[i], z))}/${Math.floor(tileY(k.lat[i], z))}`);
    if (wanted.size <= 40) break;
  }
  const got = {};
  await Promise.all([...wanted].map(async (key) => {
    const [x, y] = key.split("/").map(Number);
    try { got[key] = await tile(z, x, y); } catch { /* A picture that did not come leaves its fixes without ground. */ }
  }));
  const ground = new Float32Array(n).fill(NaN);
  for (let i = 0; i < n; i++) {
    const fx = tileX(k.lon[i], z), fy = tileY(k.lat[i], z), t = got[`${Math.floor(fx)}/${Math.floor(fy)}`];
    if (!t) continue;
    const px = Math.min(t.size - 1, Math.floor((fx % 1) * t.size)), py = Math.min(t.size - 1, Math.floor((fy % 1) * t.size));
    const at = (py * t.size + px) * 4;
    ground[i] = t.data[at] * 256 + t.data[at + 1] + t.data[at + 2] / 256 - 32768;
  }
  return ground;
}

export class TrackMap {
  constructor(el, hooks) {
    this.el = el;
    this.hooks = hooks;
    this.session = null;
    this.series = null;
    this.satellite = false;
    this.following = false;
    this.pins = [];
    this.ready = this.start();
  }

  async start() {
    if (!window.maplibregl) throw new Error("The map library did not load");
    const map = new maplibregl.Map({ container: this.el, style: await baseStyle(), center: [0, 30], zoom: 1.5, pitch: 0,
      maxPitch: 80, attributionControl: { compact: false }, hash: false });
    this.map = map;
    await new Promise((done) => map.once("load", done));
    // What the streets draw as areas and lines, hidden under the imagery: the picture shows them itself.
    this.fills = map.getStyle().layers.filter((l) => !l.id.startsWith("th-") && ["fill", "fill-extrusion", "line"].includes(l.type)).map((l) => l.id);
    map.addSource("track", { type: "geojson", data: { type: "FeatureCollection", features: [] } });
    map.addSource("curtain", { type: "geojson", data: { type: "FeatureCollection", features: [] } });
    map.addSource("mast", { type: "geojson", data: { type: "FeatureCollection", features: [] } });
    map.addLayer({ id: "th-mast", type: "fill-extrusion", source: "mast",
      paint: { "fill-extrusion-color": "#9be3ff", "fill-extrusion-height": ["get", "h"], "fill-extrusion-base": 0, "fill-extrusion-opacity": 0.9 } });
    map.addLayer({ id: "th-curtain", type: "fill-extrusion", source: "curtain",
      paint: { "fill-extrusion-color": ["get", "c"], "fill-extrusion-height": ["get", "h"], "fill-extrusion-base": 0, "fill-extrusion-opacity": 0.34 } });
    map.addLayer({ id: "th-track-case", type: "line", source: "track", layout: { "line-cap": "round", "line-join": "round" },
      paint: { "line-color": NIGHT, "line-width": ["interpolate", ["linear"], ["zoom"], 8, 4, 16, 9], "line-opacity": 0.85 } });
    map.addLayer({ id: "th-track", type: "line", source: "track", layout: { "line-cap": "round", "line-join": "round" },
      paint: { "line-color": ["get", "c"], "line-width": ["interpolate", ["linear"], ["zoom"], 8, 2, 16, 4.5] } });
    const craft = document.createElement("div");
    craft.className = "craft";
    craft.innerHTML = `<svg viewBox="-13 -13 26 26"><path d="M0 -12 L9 10 L0 5 L-9 10 Z" fill="#9be3ff" stroke="#03060a" stroke-width="2" stroke-linejoin="round"/></svg>`;
    this.craft = new maplibregl.Marker({ element: craft, rotationAlignment: "map", pitchAlignment: "map" });
    // Pointing at the track looks at that moment; a press leaves the cursor there.
    map.on("mousemove", (e) => this.hover(e));
    map.on("click", (e) => { const t = this.nearest(e); if (t !== null) this.hooks.onCursor?.(t, true); });
    map.getCanvas().addEventListener("mouseleave", () => { map.getCanvas().style.cursor = ""; this.peeking = false; this.hooks.onPeek?.(null); });
  }

  setSatellite(on) {
    this.satellite = on;
    const map = this.map;
    if (!map) return;
    map.setLayoutProperty("th-imagery", "visibility", on ? "visible" : "none");
    map.setLayoutProperty("th-shade", "visibility", on ? "none" : "visible");
    for (const id of this.fills) map.setLayoutProperty(id, "visibility", on ? "none" : "visible");
  }

  async show(session) {
    await this.ready;
    this.session = session;
    this.series = null;
    for (const p of this.pins) p.remove();
    this.pins = [];
    const k = session.track;
    if (!k.t.length) { this.craft.remove(); this.paint(); return; }
    // Where each alert began and where the pod was lost, on the track.
    const pin = (t, cls, title) => {
      const i = before(k.t, t);
      if (i < 0 || t - k.t[i] > 5) return;
      const el = document.createElement("div");
      el.className = `pin ${cls}`; el.title = title;
      el.addEventListener("click", () => this.hooks.onCursor?.(t, true));
      this.pins.push(new maplibregl.Marker({ element: el }).setLngLat([k.lon[i], k.lat[i]]).addTo(this.map));
    };
    for (const a of session.alerts) pin(a.t0, a.level || "advisory", a.value);
    for (const state of session.states) {
      if (state.id === "pod") for (const run of state.runs) if (run.value === "Lost" && run.t1 - run.t0 > 2) pin(run.t0, "lost", "Pod lost");
    }
    this.height = null;
    this.paint();
    this.fit(false);
    this.setCursor(session.t0);
    // Height above the ground at each fix: GPS altitude less the ground's, once the terrain has come.
    groundUnder(k).then((ground) => {
      if (this.session !== session || !ground) return;
      const vacc = session.log.types.GPS.cols.VAcc, gt = session.log.types.GPS.cols.t;
      this.height = Float32Array.from(ground, (g, i) => {
        const a = vacc[before(gt, k.t[i])];
        return ok(g) && ok(k.alt[i]) && a < 15 ? k.alt[i] - g : NaN;
      });
      if (this.height.some((h) => h > AIRBORNE)) { this.paint(); this.setCursor(this.at ?? session.t0); }
    });
  }

  fit(animate = true) {
    const k = this.session?.track;
    if (!this.map || !k || !k.t.length) return;
    let w = Infinity, e = -Infinity, s = Infinity, n = -Infinity;
    for (let i = 0; i < k.t.length; i++) { w = Math.min(w, k.lon[i]); e = Math.max(e, k.lon[i]); s = Math.min(s, k.lat[i]); n = Math.max(n, k.lat[i]); }
    // Looked at from the south-east and above, the whole track in the picture.
    const pitch = 56, bearing = -20;
    const camera = this.map.cameraForBounds([[w, s], [e, n]], { padding: { top: 60, bottom: 40, left: 50, right: 50 }, bearing, pitch, maxZoom: 16.5 });
    if (!camera) return;
    // cameraForBounds allows for the far edge of a pitched view; the track itself wants less room.
    const to = { center: camera.center, zoom: Math.min(camera.zoom + 0.7, 16.5), bearing, pitch };
    if (animate) this.map.easeTo({ ...to, duration: 900 }); else this.map.jumpTo(to);
  }

  /** Colours the track by a series (its value at each fix), or plainly when none is chosen. */
  colourBy(series, lane) {
    this.series = series;
    this.lane = lane;
    this.paint();
  }

  scale() {
    const k = this.session.track, s = this.series;
    if (!s) return null;
    const values = new Float64Array(k.t.length);
    const sorted = [];
    for (let i = 0; i < k.t.length; i++) { values[i] = valueAt(s, k.t[i], s.age ?? 3); if (ok(values[i])) sorted.push(values[i]); }
    if (!sorted.length) return null;
    sorted.sort((a, b) => a - b);
    // The scale runs between the 2nd and 98th hundredths, so one wild sample does not flatten the rest.
    let lo = sorted[Math.floor(sorted.length * 0.02)], hi = sorted[Math.min(sorted.length - 1, Math.floor(sorted.length * 0.98))];
    const diverging = Boolean(this.lane?.zero) && lo < 0 && hi > 0;
    if (diverging) { const m = Math.max(-lo, hi); lo = -m; hi = m; }
    if (hi - lo < 1e-9) hi = lo + 1;
    const ramp = diverging ? DIVERGING : SEQUENTIAL;
    const bin = (v) => (ok(v) ? Math.min(ramp.length - 1, Math.max(0, Math.floor((v - lo) / (hi - lo) * ramp.length))) : -1);
    return { values, lo, hi, ramp, bin, diverging };
  }

  paint() {
    if (!this.map || !this.session) return;
    const map = this.map, k = this.session.track;
    const scale = this.series ? this.scale() : null;
    const features = [], walls = [];
    const colourAt = (i) => { if (!scale) return PLAIN; const b = scale.bin(scale.values[i]); return b < 0 ? "#62758a" : scale.ramp[b]; };
    // Runs of one colour, broken where the receiver lost its fix for more than 3 s.
    let run = null;
    for (let i = 0; i < k.t.length; i++) {
      const c = colourAt(i);
      const gap = i > 0 && k.t[i] - k.t[i - 1] > 3;
      if (run && !gap) run.geometry.coordinates.push([k.lon[i], k.lat[i]]);
      if (!run || gap || run.properties.c !== c) {
        run = { type: "Feature", properties: { c }, geometry: { type: "LineString", coordinates: [[k.lon[i], k.lat[i]]] } };
        features.push(run);
      }
    }
    // Above the ground a curtain hangs from the track down to it, in the track's colours.
    const H = this.height;
    if (H) {
      const stride = Math.max(1, Math.ceil(k.t.length / 6000));
      for (let i = stride; i < k.t.length; i += stride) {
        const j = i - stride;
        if (k.t[i] - k.t[j] > 3 * stride) continue;
        const h = Math.min(H[i], H[j]);
        if (!(h > AIRBORNE)) continue;
        const a = [k.lon[j], k.lat[j]], b = [k.lon[i], k.lat[i]];
        const cos = Math.cos(a[1] * Math.PI / 180), dx = (b[0] - a[0]) * cos, dy = b[1] - a[1], len = Math.hypot(dx, dy);
        if (!(len > 0)) continue;
        const nx = -dy / len * 1.5e-5 / cos, ny = dx / len * 1.5e-5;
        walls.push({ type: "Feature", properties: { c: colourAt(i), h: (H[i] + H[j]) / 2 },
          geometry: { type: "Polygon", coordinates: [[[a[0] - nx, a[1] - ny], [b[0] - nx, b[1] - ny], [b[0] + nx, b[1] + ny], [a[0] + nx, a[1] + ny], [a[0] - nx, a[1] - ny]]] } });
      }
    }
    map.getSource("track").setData({ type: "FeatureCollection", features: features.filter((f) => f.geometry.coordinates.length > 1) });
    map.getSource("curtain").setData({ type: "FeatureCollection", features: walls });
    this.hooks.onLegend?.(scale && { name: `${this.lane?.title ?? ""}${this.lane && this.lane.series.length > 1 ? ` · ${this.series.name}` : ""}`,
      unit: this.lane?.unit ?? this.series.unit ?? "", lo: scale.lo, hi: scale.hi, ramp: scale.ramp });
  }

  setCursor(t, { follow = true } = {}) {
    const k = this.session?.track;
    if (!k || !k.t.length || !this.map) return;
    let i = before(k.t, t);
    if (i < 0) i = 0;
    let lon = k.lon[i], lat = k.lat[i];
    if (i + 1 < k.t.length && k.t[i + 1] - k.t[i] < 3 && t > k.t[i]) {
      const f = (t - k.t[i]) / (k.t[i + 1] - k.t[i]);
      lon += (k.lon[i + 1] - lon) * f; lat += (k.lat[i + 1] - lat) * f;
    }
    // The nose: the track when moving, else the heading the panel showed.
    let bearing = k.crs[i];
    if (!(k.spd[i] > 3) || !ok(bearing)) {
      const att = this.session.log.types.ATT;
      const yaw = att?.count ? valueAt({ t: att.cols.t, v: att.cols.Yaw }, t, 2) : NaN;
      if (ok(yaw)) bearing = yaw;
    }
    this.craft.setLngLat([lon, lat]).setRotation(ok(bearing) ? bearing : 0).addTo(this.map);
    this.at = t;
    // In the air the mark stands on the ground under the craft, and a mast rises to its height.
    const h = this.height ? this.height[i] : NaN, d = 4e-5, dx = d / Math.cos(lat * Math.PI / 180);
    this.map.getSource("mast").setData({ type: "FeatureCollection", features: h > AIRBORNE ? [{ type: "Feature", properties: { h },
      geometry: { type: "Polygon", coordinates: [[[lon - dx, lat - d], [lon + dx, lat - d], [lon + dx, lat + d], [lon - dx, lat + d], [lon - dx, lat - d]]] } }] : [] });
    if (follow && this.following && !this.map.isMoving()) {
      const p = this.map.project([lon, lat]), c = this.map.getContainer();
      const mx = c.clientWidth * 0.3, my = c.clientHeight * 0.3;
      if (p.x < mx || p.x > c.clientWidth - mx || p.y < my || p.y > c.clientHeight - my) this.map.easeTo({ center: [lon, lat], duration: 500 });
    }
  }

  hover(e) {
    const t = this.nearest(e);
    this.map.getCanvas().style.cursor = t === null ? "" : "crosshair";
    if (t === null && !this.peeking) return;
    this.peeking = t !== null;
    this.hooks.onPeek?.(t);
  }

  /** The time of the fix nearest the pointer, or null when none is within reach. */
  nearest(e) {
    const k = this.session?.track;
    if (!k || !k.t.length) return null;
    const { lng, lat } = e.lngLat, cos = Math.cos(lat * Math.PI / 180);
    let best = -1, bestD = Infinity;
    for (let i = 0; i < k.t.length; i++) {
      const dx = (k.lon[i] - lng) * cos, dy = k.lat[i] - lat, d = dx * dx + dy * dy;
      if (d < bestD) { bestD = d; best = i; }
    }
    if (best < 0) return null;
    // Where a road was driven both ways, stay with the pass the cursor is on.
    const now = this.hooks.cursor?.();
    if (now != null) {
      let near = best, nearDt = Math.abs(k.t[best] - now);
      const reach = bestD * 2.2 + 1e-10;
      for (let i = 0; i < k.t.length; i++) {
        const dx = (k.lon[i] - lng) * cos, dy = k.lat[i] - lat;
        if (dx * dx + dy * dy <= reach && Math.abs(k.t[i] - now) < nearDt) { near = i; nearDt = Math.abs(k.t[i] - now); }
      }
      best = near;
    }
    const p = this.map.project([k.lon[best], k.lat[best]]);
    return Math.hypot(p.x - e.point.x, p.y - e.point.y) < 24 ? k.t[best] : null;
  }

  resize() { this.map?.resize(); }
}

export { show };
