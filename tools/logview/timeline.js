// The timeline: every lane on one time axis, with one cursor through them all. A view is the handful of lanes
// that belong together; the band above them is what was so (the alert, the page, each press, the links).
// A lane names its series over its own plot and says each one's value at the time looked at, so no figure is
// written twice. Pointing looks; a press leaves the cursor there. A press on a series colours the track by it.
// A drag with shift held marks a stretch, and each series then says its average, least and most over it.

import { VIEWS, before, valueAt, show, clock, lasted } from "./model.js";

export const SERIES = ["#338ced", "#e76624", "#00a888", "#d28e05"];
const ROW_H = 15, BAND_PAD = 5, AXIS_H = 38, OVER_H = 15;
const INK = "#eef3f8", DIM = "#98a9bb", FAINT = "#62758a", RULE = "#16202b", RULE2 = "#243243", ICE = "#9be3ff";
const LEVEL = { advisory: INK, caution: "#ffb224", warning: "#ff5a5a" };
const STEPS = [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200];

const ok = (x) => x === x && x !== Infinity && x !== -Infinity;
const make = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };

function niceStep(span, count) {
  const raw = span / count, mag = Math.pow(10, Math.floor(Math.log10(raw)));
  for (const m of [1, 2, 5, 10]) if (raw <= m * mag) return m * mag;
  return 10 * mag;
}

/** The longest a sample stands for: four of the series' usual steps, and at least 1.5 s. */
function ageOf(series) {
  const t = series.t, n = Math.min(t.length - 1, 400);
  if (n < 2) return 5;
  const steps = [];
  for (let i = 1; i <= n; i++) steps.push(t[i] - t[i - 1]);
  steps.sort((a, b) => a - b);
  return Math.max(1.5, 4 * steps[steps.length >> 1]);
}

export class Timeline {
  constructor(root, hooks) {
    this.root = root;
    this.hooks = hooks;
    this.axis = root.querySelector("#axisCanvas");
    this.lanesEl = root.querySelector("#lanes");
    this.cursorEl = root.querySelector("#cursor");
    this.peekEl = root.querySelector("#peek");
    this.clockEl = root.querySelector("#clock");
    this.viewsEl = root.querySelector("#views");
    // How much of the log the window shows; a press on it shows the whole of it.
    this.spanEl = root.querySelector("#span");
    this.spanEl.addEventListener("click", () => this.session && this.setWindow(this.session.t0, this.session.t1));
    this.session = null;
    this.all = [];      // Every lane of the log.
    this.lanes = [];    // Those of the view, the band first.
    this.view = "overview";
    this.w0 = 0; this.w1 = 1; this.cursor = null; this.peekT = null; this.coloured = null;
    this.dpr = window.devicePixelRatio || 1;
    this.pending = false;
    new ResizeObserver(() => this.layout()).observe(this.lanesEl);
    this.pointer(this.axis, true);
    window.addEventListener("keydown", (e) => this.key(e));
  }

  load(session, { fields = [], view = "overview", colour = null } = {}) {
    this.session = session;
    this.w0 = session.t0; this.w1 = session.t1;
    this.cursor = session.t0; this.peekT = null; this.sel = null;
    this.coloured = null;
    this.all = [];
    if (session.states.length) this.all.push(this.build({ id: "states", states: session.states }));
    for (const lane of session.lanes) this.all.push(this.build(lane));
    for (const [type, field] of fields) this.addField(type, field, false);
    this.setView(this.has(view) ? view : "overview", false);
    const found = colour && this.all.flatMap((l) => (l.series || []).map((s) => [s, l])).find(([s]) => s.key === colour);
    if (found) this.colour(found[0], found[1]);
  }

  has(view) { return this.all.some((l) => !l.states && l.in.includes(view)); }

  build(def) {
    const el = make("div", "lane"), name = make("div", "lane-name"), plot = make("div", "plot"), canvas = make("canvas");
    const lane = { ...def, in: (def.in || "").split(" "), el, canvas, rows: [] };
    if (def.states) {
      el.classList.add("band");
      lane.names = name;
    } else {
      name.append(make("span", "", def.title));
      if (def.unit) name.append(make("small", "", def.unit));
      const keys = make("div", "keys");
      def.series.forEach((series, i) => {
        series.color = SERIES[i % SERIES.length];
        series.age = ageOf(series);
        const row = make("button", "series");
        row.title = "Colour the track by this";
        row.setAttribute("aria-pressed", "false");
        row.style.setProperty("--c", series.color);
        const val = make("span", "sval");
        row.append(make("i"), make("span", "sname", series.name), val);
        row.addEventListener("click", () => this.colour(this.coloured === series ? null : series, lane));
        keys.append(row);
        lane.rows.push({ series, val, row });
      });
      plot.append(keys);
      if (def.field) {
        const x = make("button", "lane-x", "×");
        x.title = "Take this lane away";
        x.addEventListener("click", () => this.removeField(def.field));
        name.append(x);
      }
    }
    plot.prepend(canvas);
    el.append(name, plot);
    this.pointer(canvas, false);
    return lane;
  }

  setView(view, tell = true) {
    this.view = view;
    this.lanes = this.all.filter((l) => l.states || l.in.includes(view));
    for (const lane of this.lanes) {
      if (!lane.states) continue;
      // The band's rows: those drawn in every view, and those of this one.
      lane.shown = lane.states.filter((s) => !s.in || s.in === view);
      lane.names.textContent = "";
      for (const s of lane.shown) lane.names.append(make("span", "", s.name));
      lane.height = lane.shown.length * ROW_H + BAND_PAD * 2;
      lane.el.style.height = `${lane.height}px`;
    }
    this.lanesEl.replaceChildren(...this.lanes.map((l) => l.el));
    this.lanesEl.scrollTop = 0;
    this.views();
    this.layout();
    if (tell) this.hooks.onView?.(view);
  }

  views() {
    this.viewsEl.textContent = "";
    for (const [id, name] of VIEWS) {
      if (!this.has(id)) continue;
      const b = make("button", "key", name);
      b.setAttribute("aria-pressed", String(id === this.view));
      b.addEventListener("click", () => this.setView(id));
      this.viewsEl.append(b);
    }
  }

  hasField(key) { return this.all.some((l) => l.field === key); }

  addField(type, field, show = true) {
    const series = this.session.field(type, field);
    if (!series || this.hasField(series.key)) return false;
    this.all.push(this.build({ id: series.key, in: "added", field: series.key, title: `${type} ${field}`, unit: series.unit, series: [{ ...series, name: field }] }));
    if (show) { this.setView("added"); this.lanesEl.scrollTop = this.lanesEl.scrollHeight; this.hooks.onFields?.(); }
    return true;
  }

  removeField(key) {
    const i = this.all.findIndex((l) => l.field === key);
    if (i < 0) return;
    if (this.all[i].series.includes(this.coloured)) this.colour(null);
    this.all.splice(i, 1);
    this.setView(this.has(this.view) ? this.view : "overview");
    this.hooks.onFields?.();
  }

  fields() { return this.all.filter((l) => l.field).map((l) => l.field.split(".")); }

  colour(series, lane) {
    this.coloured = series;
    this.colouredLane = series ? lane : null;
    for (const l of this.all) for (const r of l.rows) r.row?.setAttribute("aria-pressed", String(r.series === series));
    this.hooks.onColour?.(series, lane);
  }

  // ── Geometry ──────────────────────────────────────────────────────────────────────────────────────────
  layout() {
    if (!this.session) return;
    this.dpr = window.devicePixelRatio || 1;
    this.gut = parseFloat(getComputedStyle(this.root).getPropertyValue("--gut")) || 104;
    const bar = this.lanesEl.offsetWidth - this.lanesEl.clientWidth;
    this.axis.parentElement.style.paddingRight = `${bar}px`;
    this.plotW = Math.max(50, this.lanesEl.clientWidth - this.gut);
    this.size(this.axis, this.plotW, AXIS_H);
    for (const lane of this.lanes) {
      if (!lane.states) lane.height = Math.max(40, lane.el.clientHeight);
      this.size(lane.canvas, this.plotW, lane.height);
    }
    this.draw();
  }

  size(canvas, w, h) {
    const cw = Math.round(w * this.dpr), ch = Math.round(h * this.dpr);
    if (canvas.width !== cw) canvas.width = cw;
    if (canvas.height !== ch) canvas.height = ch;
    canvas.style.width = `${w}px`;
    canvas.style.height = `${h}px`;
  }

  x(t) { return (t - this.w0) / (this.w1 - this.w0) * this.plotW; }
  time(x) { return this.w0 + x / this.plotW * (this.w1 - this.w0); }
  get whole() { return this.session && this.w0 <= this.session.t0 && this.w1 >= this.session.t1; }

  setWindow(a, b) {
    const s = this.session, full = s.t1 - s.t0;
    const span = Math.min(Math.max(b - a, 2), full);
    a = Math.min(Math.max(a, s.t0), s.t1 - span);
    this.w0 = a; this.w1 = a + span;
    this.request();
  }

  setCursor(t, { reveal = false } = {}) {
    if (!this.session) return;
    this.cursor = Math.min(Math.max(t, this.session.t0), this.session.t1);
    if (reveal && (this.cursor < this.w0 || this.cursor > this.w1)) {
      const span = this.w1 - this.w0;
      this.setWindow(this.cursor - span / 2, this.cursor + span / 2);
    }
    this.readouts();
  }

  /** The time looked at without leaving the cursor there, or null to look at the cursor again. */
  setPeek(t) {
    this.peekT = t === null || !this.session ? null : Math.min(Math.max(t, this.session.t0), this.session.t1);
    this.readouts();
  }

  /** Keeps a playing cursor in the window: when it runs off the right, the window steps on. */
  follow() {
    const span = this.w1 - this.w0;
    if (this.cursor > this.w1 || this.cursor < this.w0) this.setWindow(this.cursor - span * 0.1, this.cursor + span * 0.9);
  }

  request() {
    if (this.pending) return;
    this.pending = true;
    requestAnimationFrame(() => { this.pending = false; this.draw(); });
  }

  // ── Input ─────────────────────────────────────────────────────────────────────────────────────────────
  pointer(canvas, isAxis) {
    let drag = null;
    const local = (e) => { const r = canvas.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
    canvas.addEventListener("pointerdown", (e) => {
      if (!this.session || e.button !== 0) return;
      const [x, y] = local(e);
      canvas.setPointerCapture(e.pointerId);
      if (isAxis && y < OVER_H + 2) { drag = { scrub: true }; this.scrub(x); return; }
      if (e.shiftKey) { drag = { x, from: this.time(x), moved: false }; return; }
      drag = { x, w0: this.w0, w1: this.w1, moved: false };
    });
    canvas.addEventListener("pointermove", (e) => {
      if (!this.session) return;
      const [x, y] = local(e);
      if (drag?.scrub) return this.scrub(x);
      if (drag?.from !== undefined) {
        if (Math.abs(x - drag.x) > 3) drag.moved = true;
        if (drag.moved) this.select(drag.from, this.time(Math.min(Math.max(x, 0), this.plotW)));
        return;
      }
      if (drag) {
        const dt = (x - drag.x) / this.plotW * (drag.w1 - drag.w0);
        if (Math.abs(x - drag.x) > 3) drag.moved = true;
        if (drag.moved) { this.setWindow(drag.w0 - dt, drag.w1 - dt); return; }
      }
      if (isAxis && y < OVER_H + 2) return this.hooks.onPeek?.(null);
      this.hooks.onPeek?.(this.time(x));
    });
    canvas.addEventListener("pointerup", (e) => {
      if (drag && !drag.scrub && !drag.moved) { this.select(null); this.hooks.onCursor?.(this.time(local(e)[0])); }
      drag = null;
    });
    canvas.addEventListener("pointercancel", () => { drag = null; });
    canvas.addEventListener("pointerleave", () => { if (!drag) this.hooks.onPeek?.(null); });
    canvas.addEventListener("dblclick", () => this.session && this.setWindow(this.session.t0, this.session.t1));
    canvas.addEventListener("wheel", (e) => {
      if (!this.session) return;
      // The wheel zooms about the pointer; sideways, or with shift, it moves along.
      e.preventDefault();
      const [x] = local(e);
      if (Math.abs(e.deltaX) > Math.abs(e.deltaY) || e.shiftKey) {
        const dt = (e.deltaX || e.deltaY) / this.plotW * (this.w1 - this.w0);
        return this.setWindow(this.w0 + dt, this.w1 + dt);
      }
      const at = this.time(x), k = Math.exp(e.deltaY * 0.0016);
      this.setWindow(at - (at - this.w0) * k, at + (this.w1 - at) * k);
    }, { passive: false });
  }

  /** Marks the stretch between two times, or none; each series' average, least and most over it are worked out once. */
  select(a, b) {
    this.sel = a === null || !(Math.abs(b - a) > 0) ? null : [Math.min(a, b), Math.max(a, b)];
    if (this.sel) {
      for (const lane of this.all) for (const row of lane.rows) {
        const s = row.series, i0 = before(s.t, this.sel[0]) + 1, i1 = before(s.t, this.sel[1]);
        let n = 0, sum = 0, lo = Infinity, hi = -Infinity, sx = 0, sy = 0;
        for (let i = i0; i <= i1; i++) {
          const v = s.v[i];
          if (!ok(v)) continue;
          n++; sum += v; if (v < lo) lo = v; if (v > hi) hi = v;
          sx += Math.cos(v * Math.PI / 180); sy += Math.sin(v * Math.PI / 180);
        }
        // A bearing's average is its mean direction; its least and most say nothing across north.
        row.over = !n ? "–" : lane.wrap ? `${show((Math.atan2(sy, sx) * 180 / Math.PI + 360) % 360)} avg`
          : `${show(sum / n)} avg, ${show(lo)} to ${show(hi)}`;
      }
    }
    this.request();
  }

  scrub(x) {
    const s = this.session, span = this.w1 - this.w0;
    const t = s.t0 + x / this.plotW * (s.t1 - s.t0);
    this.setWindow(t - span / 2, t + span / 2);
    this.hooks.onCursor?.(Math.min(Math.max(t, this.w0), this.w1));
  }

  key(e) {
    if (!this.session || e.target.closest?.("input, textarea") || e.ctrlKey || e.metaKey || e.altKey) return;
    const step = e.shiftKey ? 10 : 1;
    if (e.key === "ArrowLeft") { this.hooks.onCursor?.(this.cursor - step, true); e.preventDefault(); }
    else if (e.key === "ArrowRight") { this.hooks.onCursor?.(this.cursor + step, true); e.preventDefault(); }
    else if (e.key === " " && !e.target.closest?.("button")) { this.hooks.onPlay?.(); e.preventDefault(); }
    else if (e.key === "Escape" && this.sel) this.select(null);
  }

  // ── Drawing ───────────────────────────────────────────────────────────────────────────────────────────
  draw() {
    if (!this.session) return;
    this.ticks = this.timeTicks();
    this.spanEl.textContent = this.whole ? "All" : lasted(this.w1 - this.w0);
    this.spanEl.disabled = this.whole;
    this.drawAxis();
    for (const lane of this.lanes) (lane.states ? this.drawStates(lane) : this.drawLane(lane));
    this.readouts();
  }

  timeTicks() {
    const span = this.w1 - this.w0, want = Math.max(3, Math.floor(this.plotW / 110));
    const step = STEPS.find((s) => span / s <= want) || 7200;
    const s = this.session, out = [];
    // Ticks fall on round clock times when the log knows the time.
    const base = s.utc0 === null ? s.t0 : -((s.utc0 - new Date().getTimezoneOffset() * 60) % step);
    for (let t = base + Math.ceil((this.w0 - base) / step) * step; t <= this.w1; t += step) out.push(t);
    return { step, at: out };
  }

  ctx(canvas) {
    const c = canvas.getContext("2d");
    c.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    c.clearRect(0, 0, canvas.width, canvas.height);
    c.font = '500 10.5px "Barlow", "Segoe UI", sans-serif';
    c.textBaseline = "middle";
    return c;
  }

  drawAxis() {
    const c = this.ctx(this.axis), s = this.session, W = this.plotW;
    // The whole session: where it moved, where it alerted, and the window on it.
    const xs = (t) => (t - s.t0) / (s.t1 - s.t0) * W;
    const speed = s.lanes.find((l) => l.id === "speed")?.series.find((x) => x.key === "AIR.GS");
    if (speed) {
      let top = 1;
      for (let i = 0; i < speed.v.length; i++) if (speed.v[i] > top) top = speed.v[i];
      c.fillStyle = RULE2;
      c.beginPath(); c.moveTo(0, OVER_H);
      const n = speed.t.length, stride = Math.max(1, Math.floor(n / (W * 2)));
      for (let i = 0; i < n; i += stride) c.lineTo(xs(speed.t[i]), OVER_H - (ok(speed.v[i]) ? speed.v[i] / top : 0) * (OVER_H - 3));
      c.lineTo(W, OVER_H); c.fill();
    }
    for (const a of s.alerts) { c.fillStyle = LEVEL[a.level] || DIM; c.fillRect(xs(a.t0), 0, Math.max(1.5, xs(a.t1) - xs(a.t0)), 3); }
    if (!this.whole) {
      c.fillStyle = "#9be3ff1f";
      c.fillRect(xs(this.w0), 0, Math.max(2, xs(this.w1) - xs(this.w0)), OVER_H);
      c.fillStyle = ICE;
      c.fillRect(xs(this.w0), OVER_H - 1, Math.max(2, xs(this.w1) - xs(this.w0)), 1);
    }
    c.fillStyle = ICE; c.fillRect(Math.round(xs(this.cursor)), 0, 1, OVER_H);
    c.fillStyle = RULE; c.fillRect(0, OVER_H, W, 1);
    // The window's own times.
    const seconds = this.ticks.step < 60;
    for (const t of this.ticks.at) {
      const x = Math.round(this.x(t)) + 0.5;
      c.fillStyle = RULE2; c.fillRect(x, AXIS_H - 5, 1, 5);
      c.fillStyle = DIM;
      c.fillText(clock(s, t, seconds), x + 5, OVER_H + 12);
    }
  }

  grid(c, h) {
    c.fillStyle = "#10182180";
    for (const t of this.ticks.at) c.fillRect(Math.round(this.x(t)), 0, 1, h);
    if (!this.sel) return;
    const x0 = Math.round(this.x(this.sel[0])), x1 = Math.round(this.x(this.sel[1]));
    c.fillStyle = "#9be3ff12"; c.fillRect(x0, 0, x1 - x0, h);
    c.fillStyle = "#9be3ff66"; c.fillRect(x0, 0, 1, h); c.fillRect(x1, 0, 1, h);
  }

  drawLane(lane) {
    const c = this.ctx(lane.canvas), W = this.plotW, H = lane.height, top = 22, bottom = H - 6;
    this.grid(c, H);
    let lo = Infinity, hi = -Infinity;
    const spans = lane.series.map((s) => [Math.max(0, before(s.t, this.w0)), Math.min(s.t.length - 1, before(s.t, this.w1) + 1)]);
    if (lane.wrap) { lo = 0; hi = 360; } else {
      lane.series.forEach((s, k) => {
        for (let i = spans[k][0]; i <= spans[k][1]; i++) { const v = s.v[i]; if (ok(v)) { if (v < lo) lo = v; if (v > hi) hi = v; } }
      });
      if (!(hi >= lo)) { lo = 0; hi = 1; }
      if (hi - lo < 1e-9) { lo -= 1; hi += 1; }
      const pad = (hi - lo) * 0.05; lo -= pad; hi += pad;
    }
    const y = (v) => bottom - (v - lo) / (hi - lo) * (bottom - top);
    // Two or three levels, each a hairline with its figure at the right.
    const step = lane.wrap ? 180 : niceStep(hi - lo, Math.max(2, (bottom - top) / 26));
    const thousands = Math.max(Math.abs(lo), Math.abs(hi)) >= 1e4;
    c.textAlign = "right";
    for (let v = Math.ceil(lo / step) * step; v <= hi + 1e-9; v += step) {
      const yy = Math.round(y(v)) + 0.5;
      c.fillStyle = lane.zero && Math.abs(v) < step / 1e6 ? RULE2 : RULE;
      c.fillRect(0, yy, W, 1);
      c.fillStyle = FAINT;
      c.fillText(thousands ? `${+(v / 1000).toFixed(1)}k` : String(+v.toFixed(6)), W - 5, yy - 6);
    }
    c.textAlign = "left";
    lane.series.forEach((s, k) => this.plot(c, s, spans[k], y, lane.wrap, W));
  }

  /** One series: a line through its samples, or where they crowd, each pixel's lowest and highest. */
  plot(c, s, [i0, i1], y, wrapped, W) {
    c.strokeStyle = s.color; c.lineWidth = 1.5; c.lineJoin = "round";
    c.beginPath();
    const t = s.t, v = s.v, gap = s.age;
    let pen = false, lastT = -Infinity, lastV = NaN;
    const crowd = (i1 - i0) > W * 3;
    if (!crowd) {
      for (let i = i0; i <= i1; i++) {
        const vi = v[i];
        if (!ok(vi)) { pen = false; continue; }
        if (pen && (t[i] - lastT > gap || (wrapped && Math.abs(vi - lastV) > 180))) pen = false;
        const px = this.x(t[i]), py = y(vi);
        if (pen) c.lineTo(px, py); else c.moveTo(px, py);
        pen = true; lastT = t[i]; lastV = vi;
      }
    } else {
      let col = -1, lo = 0, hi = 0, has = false;
      const flush = () => {
        if (!has) return;
        const px = col + 0.5;
        if (pen) c.lineTo(px, y(lo)); else c.moveTo(px, y(lo));
        c.lineTo(px, y(hi));
        pen = true;
      };
      for (let i = i0; i <= i1; i++) {
        const vi = v[i];
        if (!ok(vi)) { flush(); has = false; pen = false; continue; }
        const px = Math.floor(this.x(t[i]));
        if (t[i] - lastT > gap || (wrapped && Math.abs(vi - lastV) > 180)) { flush(); has = false; pen = false; }
        if (px !== col || !has) { flush(); col = px; lo = hi = vi; has = true; }
        else { if (vi < lo) lo = vi; if (vi > hi) hi = vi; }
        lastT = t[i]; lastV = vi;
      }
      flush();
    }
    c.stroke();
  }

  drawStates(lane) {
    const c = this.ctx(lane.canvas), W = this.plotW;
    this.grid(c, lane.height);
    lane.shown.forEach((state, r) => {
      const mid = BAND_PAD + r * ROW_H + ROW_H / 2;
      if (state.kind === "ticks") {
        c.fillStyle = ICE;
        for (const p of state.ticks) { const x = this.x(p.t); if (x >= -1 && x <= W) c.fillRect(Math.round(x), mid - 4, 1.5, 8); }
        return;
      }
      for (const run of state.runs) {
        const x0 = Math.max(-2, this.x(run.t0)), x1 = Math.min(W + 2, this.x(run.t1));
        if (x1 < -2 || x0 > W + 2) continue;
        const w = Math.max(1.5, x1 - x0);
        if (state.kind === "alert") {
          c.fillStyle = LEVEL[run.level] || DIM;
          c.fillRect(x0, mid - 5.5, w, 11);
          this.label(c, run.value, x0, w, mid, "#03060a", true);
        } else if (state.kind === "onoff") {
          const on = state.on instanceof RegExp ? state.on.test(run.value) : run.value === state.on;
          if (on) { c.fillStyle = RULE2; c.fillRect(x0, mid - 0.5, w, 1); }
          else { c.fillStyle = "#ffb22426"; c.fillRect(x0, mid - 5.5, w, 11); c.fillStyle = LEVEL.caution; c.fillRect(x0, mid - 5.5, Math.min(w, 1.5), 11); this.label(c, run.value, x0, w, mid, LEVEL.caution); }
        } else {
          c.fillStyle = RULE2; c.fillRect(Math.round(x0), mid - 5, 1, 10);
          this.label(c, run.value, x0, w, mid, DIM);
        }
      }
    });
  }

  label(c, text, x0, w, mid, color, bold = false) {
    const from = Math.max(x0, 0);
    const room = x0 + w - from - 10;
    if (room < 24) return;
    c.font = `${bold ? 600 : 500} 10.5px "Barlow Semi Condensed", "Barlow", "Segoe UI", sans-serif`;
    let say = String(text);
    if (c.measureText(say).width > room) {
      while (say.length > 2 && c.measureText(say + "…").width > room) say = say.slice(0, -1);
      if (say.length <= 2) return;
      say += "…";
    }
    c.fillStyle = color;
    c.fillText(say, from + 5, mid + 0.5);
  }

  /** The cursor's line, the line of the time looked at, that time, and each series' value there. */
  readouts() {
    const s = this.session;
    if (!s || this.cursor === null || this.plotW == null) return;
    const place = (el, t) => {
      const x = t === null ? -1 : this.x(t);
      el.hidden = x < 0 || x > this.plotW;
      el.style.left = `${this.gut + x}px`;
    };
    place(this.cursorEl, this.cursor);
    place(this.peekEl, this.peekT);
    const t = this.peekT ?? this.cursor;
    const minSec = (x) => `${Math.floor(x / 60)}:${String(Math.floor(x % 60)).padStart(2, "0")}`;
    // With a stretch marked and nothing pointed at, the readouts speak of the stretch.
    const over = this.sel && this.peekT === null;
    this.clockEl.classList.toggle("peeking", this.peekT !== null);
    this.clockEl.replaceChildren(make("b", "", over ? minSec(this.sel[1] - this.sel[0]) : s.utc0 === null ? "" : clock(s, t)),
      make("small", "", over ? `from ${clock(s, this.sel[0])}` : `${minSec(t - s.t0)} in`));
    if (this.axisCursor !== this.cursor && this.ticks) { this.axisCursor = this.cursor; this.drawAxis(); }
    for (const lane of this.lanes) for (const row of lane.rows) row.val.textContent = over ? row.over ?? "–" : show(valueAt(row.series, t, row.series.age));
  }
}
