// The blackbox viewer's page: one log open on the map and the timeline, its figures along the top, and beside
// it the log's lines, every record, or the drive's report. The session at the top left opens the list of logs.

import { parse } from "./dataflash.js";
import { buildSession, before, show, clock, unitText, lasted } from "./model.js";
import { Timeline } from "./timeline.js";
import { TrackMap } from "./map.js";

const $ = (id) => document.getElementById(id);
const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };
const store = {
  get: (k, d) => { try { const v = localStorage.getItem(`logview.${k}`); return v === null ? d : JSON.parse(v); } catch { return d; } },
  set: (k, v) => { try { localStorage.setItem(`logview.${k}`, JSON.stringify(v)); } catch { /* private mode */ } },
};

const state = { names: {}, logs: [], sorted: [], ended: {}, open: null, session: null, filter: store.get("filter", "key"), tab: store.get("tab", "log"),
  playing: false, rate: store.get("rate", 8), lineTimes: [], lineEls: [], jump: {} };
const RATES = [1, 4, 8, 30, 120];

const timeline = new Timeline($("timeline"), {
  onCursor: (t, reveal) => setCursor(t, { reveal }),
  onPeek: (t) => peek(t),
  onColour: (series, lane) => { map.colourBy(series, lane); if (state.session) store.set("colour", series ? series.key : null); },
  onPlay: () => play(!state.playing),
  onFields: () => { store.set("fields", timeline.fields()); renderRecords(); },
  onView: (view) => store.set("view", view),
});
const map = new TrackMap($("map"), {
  onCursor: (t) => setCursor(t, { reveal: true }),
  onPeek: (t) => peek(t),
  cursor: () => shown(),
  onLegend: (legend) => renderLegend(legend),
});

// Without the map's library (no web), the timeline takes the map's place.
map.ready.catch(() => { state.noMap = true; $("app").classList.add("no-track"); });

// ── One time looked at: the cursor, or while the pointer is on the timeline, the track or a line, that moment ──
let peekT = null, queued = false, queuedOpts = {};
const shown = () => peekT ?? timeline.cursor;
function follow(opts = {}) {
  queuedOpts = { ...queuedOpts, ...opts };
  if (queued) return;
  queued = true;
  requestAnimationFrame(() => {
    queued = false;
    const o = queuedOpts; queuedOpts = {};
    map.setCursor(shown(), { follow: peekT === null });
    markLine(!o.fromList);
    updateRecordValues();
  });
}
function setCursor(t, opts = {}) {
  if (!state.session) return;
  timeline.setCursor(t, { reveal: opts.reveal });
  follow(opts);
}
function peek(t, opts = {}) {
  if (!state.session || t === peekT) return;
  peekT = t;
  timeline.setPeek(t);
  follow(opts);
}

function play(on) {
  state.playing = on && Boolean(state.session);
  $("kPlay").setAttribute("aria-pressed", String(state.playing));
  $("kPlay").textContent = state.playing ? "Pause" : "Play";
  if (!state.playing) return;
  if (timeline.cursor >= state.session.t1 - 0.5) timeline.setCursor(state.session.t0);
  let last = performance.now();
  const tick = (now) => {
    if (!state.playing) return;
    const t = timeline.cursor + (now - last) / 1000 * state.rate;
    last = now;
    if (t >= state.session.t1) { setCursor(state.session.t1); return play(false); }
    setCursor(t);
    timeline.follow();
    requestAnimationFrame(tick);
  };
  requestAnimationFrame(tick);
}

// ── The logs ────────────────────────────────────────────────────────────────────────────────────────────
const two = (n) => String(n).padStart(2, "0");
const dayOf = (at) => at.toLocaleDateString(undefined, { weekday: "short", day: "numeric", month: "short", year: "numeric" });
const timeOf = (at) => `${two(at.getHours())}:${two(at.getMinutes())}`;
const badEnd = (end) => Boolean(end) && !/power off|restart|recording/i.test(end);
const levelOf = (l) => ["", "advisory", "caution", "warning"][l.worstAlert] || "";

function renderLogs() {
  const box = $("logs");
  box.textContent = "";
  if (!state.logs.length) { box.append(el("div", "empty", "No logs in these folders. Pull one with tools/blackbox.py pull, or drop a .BIN on the page.")); return; }
  let day = null;
  for (const l of state.sorted) {
    const at = l.start ? new Date(l.start) : null;
    const d = at ? dayOf(at) : "No clock";
    if (d !== day) { day = d; box.append(el("div", "day", d)); }
    const row = el("button", "log");
    row.setAttribute("role", "option");
    row.setAttribute("aria-selected", String(state.open === l.id));
    row.title = l.name;
    const end = state.ended[l.session];
    row.append(
      el("span", "n", l.session ? String(l.session) : l.name.replace(/\.BIN$/i, "")),
      el("span", "", at ? timeOf(at) : ""),
      el("span", "", l.error ? "" : lasted(l.seconds)),
      el("span", "", l.nm >= 0.1 ? `${l.nm.toFixed(1)} NM` : ""),
      el("span", "", l.nm >= 0.1 ? `${l.topKt} kt` : ""),
      el("span", l.error ? "mark warning" : l.alerts ? `mark ${levelOf(l)}` : "none", l.error ? "Not a log" : l.alerts ? String(l.alerts) : "None"),
      el("span", badEnd(end) ? "bad" : "", end || (l.error ? "" : "–")),
      el("span", "faint", l.firmware || ""),
      el("span", "faint", `${(l.bytes / 1e6).toFixed(1)} MB`));
    row.addEventListener("click", () => { list(false); openLog(l.id); });
    box.append(row);
  }
}

function list(open) {
  $("list").hidden = !open;
  $("session").setAttribute("aria-expanded", String(open));
  if (open) $("logs").querySelector('[aria-selected="true"]')?.scrollIntoView({ block: "center" });
}

/** The open log's name at the top left, and the keys to the logs either side of it. */
function renderSession() {
  const l = state.logs.find((x) => x.id === state.open), s = state.session;
  const at = l?.start ? new Date(l.start) : s && s.utc0 !== null ? new Date((s.utc0 + s.t0) * 1000) : null;
  $("sN").textContent = l?.session || s?.session || (state.open ? "" : "Logs");
  $("sDay").textContent = at ? dayOf(at) : state.open ? (l?.name ?? state.open.replace(/^file:/, "")) : `${state.logs.length} in the folders`;
  $("sTime").textContent = [at ? timeOf(at) : "", s ? lasted(s.t1 - s.t0) : ""].filter(Boolean).join(" · ");
  const i = state.sorted.findIndex((x) => x.id === state.open);
  $("kOlder").disabled = i < 0 || i >= state.sorted.length - 1;
  $("kNewer").disabled = i <= 0;
}

/** The session in a line: each figure says one thing, and a press on it goes to the moment it speaks of. */
function renderFigures() {
  const box = $("figures"), s = state.session;
  box.textContent = "";
  state.jump = {};
  if (!s) return;
  const l = state.logs.find((x) => x.id === state.open);
  const figures = [...s.figures];
  const end = l && state.ended[l.session];
  if (end) figures.push({ id: "ended", name: "Ended", value: end, tone: badEnd(end) ? "warning" : "" });
  if (s.firmware) figures.push({ id: "firmware", name: "Firmware", value: s.firmware });
  for (const f of figures) {
    const moments = f.at?.length ? f.at : null;
    const cell = el(moments ? "button" : "div", `figure ${f.tone || ""}`);
    cell.append(el("small", "", f.name), el("b", "", f.value));
    cell.title = [f.title, moments ? (moments.length > 1 ? "Press to go to each in turn" : "Press to go there") : ""].filter(Boolean).join("\n");
    if (moments) cell.addEventListener("click", () => {
      // The next of its moments after the cursor, and round again.
      const next = moments.find((t) => t > timeline.cursor + 0.05) ?? moments[0];
      setCursor(next, { reveal: true });
      if (f.id === "alerts" && state.tab === "log") setFilter("alert");
    });
    box.append(cell);
  }
}

async function refresh() {
  try {
    const [names, got] = await Promise.all([fetch("/blackbox/names").then((r) => r.json()), fetch("/blackbox/sessions").then((r) => r.json())]);
    state.names = names;
    state.logs = got.logs;
    $("folders").textContent = got.folders.join("  ·  ");
  } catch (e) {
    $("folders").textContent = "Opened without tools/logview.py: drop a .BIN on the page.";
  }
  // How a session ended is said by the next one's start.
  state.ended = {};
  for (const l of state.logs) if (l.previous) state.ended[l.previous] = l.previousEnd;
  const key = (l) => (l.start ? Date.parse(l.start) : 0) || (l.session || 0);
  state.sorted = [...state.logs].sort((a, b) => key(b) - key(a) || b.name.localeCompare(a.name));
  renderLogs();
  renderSession();
}

/** A log's id as the path the server knows it by: its folder's number, then its file. */
const at = (id) => id.split("/").map(encodeURIComponent).join("/");

function status(text, bad = false) {
  const s = $("status");
  s.hidden = !text; s.textContent = text || ""; s.classList.toggle("bad", bad);
}

async function openLog(id) {
  if (state.open === id && state.session) return;
  play(false);
  state.open = id;
  renderLogs();
  status("Reading the log");
  try {
    const r = await fetch(`/blackbox/file/${at(id)}`);
    if (!r.ok) throw new Error("The log could not be read");
    showLog(await r.arrayBuffer());
    status("");
  } catch (e) { status(e.message, true); }
}

function showLog(buffer) {
  const session = buildSession(parse(buffer), state.names);
  state.session = session;
  state.report = null;
  peekT = null;
  $("app").classList.toggle("no-track", Boolean(state.noMap) || !session.track.t.length);
  timeline.load(session, { fields: store.get("fields", []), view: store.get("view", "overview"), colour: store.get("colour", null) });
  map.show(session).then(() => {
    map.resize();
    if (timeline.coloured) map.colourBy(timeline.coloured, timeline.colouredLane);
    map.setCursor(shown());
  }).catch(() => {});
  renderSession();
  renderFigures();
  renderFilters();
  renderLines();
  renderRecords();
  if (state.tab === "figures") loadReport();
  setCursor(session.t0);
}

// ── The log's own lines ─────────────────────────────────────────────────────────────────────────────────
// "Key" is what a reader wants first: the alerts, the starts and crashes, and what the panel noted as events.
const FILTERS = [["key", "Key"], ["alert", "Alerts"], ["press", "Pressed"], ["note", "Notes"], ["all", "All"]];
const inFilter = (l, f) => f === "all" || l.kind === f || (f === "key" && l.kind !== "press" && l.kind !== "note") || (f === "note" && (l.kind === "boot" || l.kind === "crash"));

function renderFilters() {
  const box = $("logFilters");
  box.textContent = "";
  for (const [id, name] of FILTERS) {
    const b = el("button", "", name);
    if (state.session) b.append(el("small", "", String(state.session.lines.filter((l) => inFilter(l, id)).length)));
    b.setAttribute("aria-pressed", String(id === state.filter));
    b.addEventListener("click", () => setFilter(id));
    box.append(b);
  }
}

function setFilter(id) {
  if (state.filter === id) return;
  state.filter = id;
  store.set("filter", id);
  renderFilters();
  renderLines();
}

function renderLines() {
  const s = state.session, box = $("lines");
  box.textContent = "";
  state.lineTimes = []; state.lineEls = []; state.nowLine = null;
  if (!s) return;
  const keep = s.lines.filter((l) => inFilter(l, state.filter));
  if (!keep.length) { box.append(el("div", "empty", "None")); return; }
  const frag = document.createDocumentFragment();
  for (const l of keep) {
    const row = el("button", `line ${l.kind} ${l.level || ""}`);
    row.append(el("span", "at", clock(s, l.t)), el("span", "say", l.kind === "press" ? `Pressed ${l.say}` : l.say));
    row.addEventListener("click", () => setCursor(l.t, { reveal: true, fromList: true }));
    row.addEventListener("pointerenter", () => peek(l.t, { fromList: true }));
    frag.append(row);
    state.lineTimes.push(l.t); state.lineEls.push(row);
  }
  box.append(frag);
  markLine(true);
}

function markLine(scroll) {
  const i = before(state.lineTimes, shown() ?? 0);
  const row = i >= 0 ? state.lineEls[i] : null;
  if (row === state.nowLine) return;
  state.nowLine?.classList.remove("now");
  row?.classList.add("now");
  state.nowLine = row;
  if (row && scroll && state.tab === "log") {
    const box = $("lines"), top = row.offsetTop - box.offsetTop;
    if (top < box.scrollTop + 20 || top > box.scrollTop + box.clientHeight - 40) box.scrollTop = top - box.clientHeight / 2;
  }
}

// ── A drive's figures: the report tools/blackbox.py writes, as it writes it ─────────────────────────────
function inline(text, into) {
  for (const part of text.split(/(\*\*[^*]+\*\*|`[^`]+`)/)) {
    if (part.startsWith("**")) into.append(el("b", "", part.slice(2, -2)));
    else if (part.startsWith("`")) into.append(el("code", "", part.slice(1, -1)));
    else into.append(part);
  }
}

function renderMarkdown(md, box) {
  box.textContent = "";
  const lines = md.split("\n");
  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    if (!line.trim()) continue;
    if (/^#+ /.test(line)) { box.append(el("h4", "", line.replace(/^#+ /, ""))); continue; }
    if (line.startsWith("|")) {
      const table = el("table");
      let head = true;
      for (; i < lines.length && lines[i].startsWith("|"); i++) {
        const cells = lines[i].split("|").slice(1, -1).map((c) => c.trim());
        if (cells.every((c) => /^-+$/.test(c))) { head = false; continue; }
        const tr = el("tr");
        for (const c of cells) {
          const td = el(head ? "th" : "td");
          if (!head && /^\*\*Fail\*\*$/.test(c)) { td.className = "fail"; td.textContent = "Fail"; }
          else if (!head && c === "Pass") { td.className = "pass"; td.textContent = "Pass"; }
          else inline(c, td);
          tr.append(td);
        }
        table.append(tr);
      }
      i--;
      box.append(table);
      continue;
    }
    const p = el("p");
    inline(line, p);
    box.append(p);
  }
}

async function loadReport() {
  const box = $("paneFigures");
  if (!state.session || state.report) return;
  box.className = "pane fig";
  if (!state.open || state.open.startsWith("file:")) { box.textContent = ""; box.append(el("div", "wait", "A dropped log has no report: open it from a folder.")); return; }
  box.textContent = ""; box.append(el("div", "wait", "Writing the report"));
  const id = state.open;
  try {
    const r = await fetch(`/blackbox/figures/${at(id)}`).then((x) => x.json());
    if (state.open !== id) return;
    state.report = r.markdown;
    renderMarkdown(r.markdown, box);
  } catch (e) { box.textContent = ""; box.append(el("div", "wait", "The report could not be written.")); }
}

// ── Everything recorded: each record type, each field, its value at the time looked at ──────────────────
function renderRecords() {
  const s = state.session, box = $("paneRecords");
  const wasOpen = new Set([...box.querySelectorAll("details[open]")].map((d) => d.dataset.type));
  box.textContent = "";
  state.recordRows = [];
  if (!s) return;
  const span = s.t1 - s.t0;
  for (const [type, rec] of Object.entries(s.log.types)) {
    if (["FMT", "UNIT", "MULT", "FMTU"].includes(type) || !rec.count) continue;
    const d = el("details", "rec");
    d.dataset.type = type;
    d.open = wasOpen.has(type);
    const sum = el("summary");
    const rate = rec.count / span;
    sum.append(el("span", "rec-name", type), el("span", "count", `${rec.count.toLocaleString()} records`),
      el("span", "rate", rate >= 0.5 ? `${rate >= 10 ? rate.toFixed(0) : rate.toFixed(1)} a second` : ""));
    d.append(sum);
    for (const f of rec.fields) {
      const key = `${type}.${f.name}`;
      const row = el(f.text ? "div" : "button", `field${f.text ? " text" : ""}`);
      if (!f.text) { row.setAttribute("aria-pressed", String(timeline.hasField(key))); row.title = "Draw this in a lane of its own"; }
      const name = el("span", "fname", f.name);
      const unit = unitText(f.unit);
      if (unit) name.append(el("small", "", unit));
      const val = el("span", "fval");
      row.append(el("i"), name, val);
      if (f.text) row.querySelector("i").style.visibility = "hidden";
      else row.addEventListener("click", () => { timeline.hasField(key) ? timeline.removeField(key) : timeline.addField(type, f.name); });
      d.append(row);
      state.recordRows.push({ d, t: rec.cols.t, v: rec.cols[f.name], val, text: f.text, f });
    }
    d.addEventListener("toggle", updateRecordValues);
    box.append(d);
  }
  updateRecordValues();
}

function updateRecordValues() {
  if (state.tab !== "records" || !state.recordRows) return;
  const t = shown();
  for (const r of state.recordRows) {
    if (!r.d.open || !r.t) continue;
    const i = before(r.t, t);
    if (i < 0) { r.val.textContent = "–"; continue; }
    const v = r.v[i];
    r.val.textContent = r.text ? v : /^(Lat|Lng)$/.test(r.f.name) ? v.toFixed(6) : Number.isInteger(v) ? String(v) : show(v);
    if (r.text) r.val.title = v;
  }
}

// ── Map furniture ───────────────────────────────────────────────────────────────────────────────────────
function renderLegend(legend) {
  const box = $("legend");
  box.hidden = !legend;
  if (!legend) return;
  box.textContent = "";
  const ramp = el("div", "ramp");
  ramp.style.background = `linear-gradient(90deg, ${legend.ramp.map((c, i) => `${c} ${i / legend.ramp.length * 100}% ${(i + 1) / legend.ramp.length * 100}%`).join(", ")})`;
  const ends = el("div", "ends");
  ends.append(el("span", "", show(legend.lo, legend.unit)), el("span", "", show(legend.hi, legend.unit)));
  const off = el("button", "legend-x", "×");
  off.title = "The track in one colour";
  off.addEventListener("click", () => timeline.colour(null));
  box.append(el("b", "", legend.name), off, ramp, ends);
}

/** The pane beside the map: one of its tabs, or none. A press on the tab that is open closes the pane. */
function setTab(tab) {
  state.tab = tab;
  store.set("tab", tab);
  $("app").classList.toggle("no-side", !tab);
  for (const t of document.querySelectorAll(".tab")) t.setAttribute("aria-selected", String(t.dataset.tab === tab));
  $("paneLog").hidden = tab !== "log";
  $("paneRecords").hidden = tab !== "records";
  $("paneFigures").hidden = tab !== "figures";
  if (tab === "figures") loadReport();
  if (tab === "records") updateRecordValues();
  if (tab === "log") markLine(true);
  map.resize();
}

function wire() {
  for (const tab of document.querySelectorAll(".tab")) tab.addEventListener("click", () => setTab(state.tab === tab.dataset.tab ? null : tab.dataset.tab));
  setTab(state.tab);

  $("session").addEventListener("click", () => list($("list").hidden));
  document.addEventListener("pointerdown", (e) => { if (!$("list").hidden && !e.target.closest("#list, #session")) list(false); });
  document.addEventListener("keydown", (e) => { if (e.key === "Escape") list(false); });
  const step = (by) => { const i = state.sorted.findIndex((x) => x.id === state.open); const l = state.sorted[i + by]; if (i >= 0 && l) openLog(l.id); };
  $("kOlder").addEventListener("click", () => step(1));
  $("kNewer").addEventListener("click", () => step(-1));
  $("lines").addEventListener("pointerleave", () => peek(null, { fromList: true }));

  $("kPlay").addEventListener("click", () => play(!state.playing));
  const rate = $("kRate");
  rate.textContent = `${state.rate}×`;
  rate.addEventListener("click", () => {
    state.rate = RATES[(RATES.indexOf(state.rate) + 1) % RATES.length];
    rate.textContent = `${state.rate}×`;
    store.set("rate", state.rate);
  });
  const base = $("kBase");
  const setBase = (sat) => { base.setAttribute("aria-pressed", String(sat)); map.ready.then(() => map.setSatellite(sat)).catch(() => {}); store.set("satellite", sat); };
  base.addEventListener("click", () => setBase(base.getAttribute("aria-pressed") !== "true"));
  setBase(store.get("satellite", false));
  $("kFit").addEventListener("click", () => map.fit());
  $("kFollow").addEventListener("click", (e) => {
    map.following = !map.following;
    e.currentTarget.setAttribute("aria-pressed", String(map.following));
  });

  // The line between the map and the timeline.
  const app = $("app"), split = $("split");
  const saved = store.get("timelineHeight", null);
  if (saved) app.style.setProperty("--tl", `${Math.min(saved, window.innerHeight - 180)}px`);
  split.addEventListener("pointerdown", (e) => {
    split.setPointerCapture(e.pointerId);
    const move = (m) => {
      const h = Math.min(window.innerHeight - 180, Math.max(150, window.innerHeight - m.clientY - 3));
      app.style.setProperty("--tl", `${h}px`);
      store.set("timelineHeight", h);
    };
    split.addEventListener("pointermove", move);
    split.addEventListener("pointerup", () => split.removeEventListener("pointermove", move), { once: true });
  });
  new ResizeObserver(() => map.resize()).observe($("mapCell"));

  // A log dropped on the page is read here and goes nowhere.
  let depth = 0;
  window.addEventListener("dragenter", (e) => { e.preventDefault(); depth++; $("drop").hidden = false; });
  window.addEventListener("dragleave", () => { if (--depth <= 0) { depth = 0; $("drop").hidden = true; } });
  window.addEventListener("dragover", (e) => e.preventDefault());
  window.addEventListener("drop", async (e) => {
    e.preventDefault(); depth = 0; $("drop").hidden = true;
    const file = e.dataTransfer.files[0];
    if (!file) return;
    play(false);
    list(false);
    state.open = `file:${file.name}`;
    renderLogs();
    try { showLog(await file.arrayBuffer()); status(""); } catch (err) { status("That file is not a blackbox log", true); }
  });
}

wire();
await refresh();
// Keep recording names out of browser history and persistent preferences.
const first = state.sorted.find((l) => l.nm >= 0.1) || state.sorted[0];
if (first) openLog(first.id); else list(true);
window.logview = { state, timeline, map, setCursor, peek };
