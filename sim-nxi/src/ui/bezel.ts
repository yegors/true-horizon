// The bezels around the two displays, the audio panel between them and the switch panel below, as
// DOM over the canvases. Knobs turn with the mouse wheel, a click on either half (held: it repeats)
// or a drag around the knob; the outer ring of a dual knob is the outer knob (Shift+wheel or a
// sideways swipe turns it too), and a click in the middle pushes; keys click. Holding a key
// for its hold time sends its hold event (COM swap: 121.5; CLR: the default map).
import type { GduEvent, KeyId, KnobId } from "../gdu/events";

// Measured on the DA40 NG bezel figures (PG p20 MFD, p114 PFD), at display scale.
export const BEZEL = { side: 188, top: 45, bottom: 95, screenW: 1024, screenH: 768 };
export const GDU_W = BEZEL.side * 2 + BEZEL.screenW;
export const GDU_H = BEZEL.top + BEZEL.screenH + BEZEL.bottom;
export const GMA_W = 150;

export type Send = (target: "PFD" | "MFD" | "BOTH", ev: GduEvent) => void;

interface KnobSpec {
  x: number;
  y: number;
  size: number;
  outer?: KnobId;
  inner: KnobId;
  push?: KeyId;
  label: string;
  sub?: string;
  tip: string;
}
interface KeySpec {
  x: number;
  y: number;
  w: number;
  h: number;
  key: KeyId;
  label: string;
  hold?: KeyId;
  holdMs?: number;
  cls?: string;
}

function el(tag: string, cls: string, parent: HTMLElement, style: Partial<CSSStyleDeclaration> = {}) {
  const e = document.createElement(tag);
  e.className = cls;
  Object.assign(e.style, style);
  parent.appendChild(e);
  return e;
}

// A knob drawn in SVG: an outer ring and an inner cap, both knurled. The knurling of each part is a
// group that turns a little with every detent, and each part has a highlight ring shown while the
// pointer is over it (the class on the knob says which: hover-outer, hover-inner, hover-push).
function knobSvg(dual: boolean): string {
  const teeth = (r: number, n: number, w: number) => {
    let d = "";
    for (let i = 0; i < n; i++) {
      const a = (i / n) * Math.PI * 2;
      const x1 = 50 + Math.cos(a) * (r - w), y1 = 50 + Math.sin(a) * (r - w);
      const x2 = 50 + Math.cos(a) * r, y2 = 50 + Math.sin(a) * r;
      d += `M${x1.toFixed(1)},${y1.toFixed(1)}L${x2.toFixed(1)},${y2.toFixed(1)}`;
    }
    return d;
  };
  const outer = dual
    ? `<circle cx="50" cy="50" r="48" fill="url(#gk)" stroke="#0a0a0a" stroke-width="2"/><g class="turn-outer"><path d="${teeth(48, 40, 7)}" stroke="#4b4f55" stroke-width="2"/></g>` +
      `<circle class="hl hl-outer" cx="50" cy="50" r="49.5" fill="none" stroke-width="2.5"/>`
    : "";
  const ir = dual ? 30 : 46;
  return `<svg viewBox="0 0 100 100"><defs><radialGradient id="gk" cx="40%" cy="35%"><stop offset="0" stop-color="#4c5056"/><stop offset="1" stop-color="#16171a"/></radialGradient><radialGradient id="gi" cx="40%" cy="35%"><stop offset="0" stop-color="#5a5f66"/><stop offset="1" stop-color="#1b1c1f"/></radialGradient></defs>${outer}` +
    `<circle cx="50" cy="50" r="${ir}" fill="url(#gi)" stroke="#0a0a0a" stroke-width="2"/><g class="turn-inner"><path d="${teeth(ir, 28, 5)}" stroke="#555a61" stroke-width="2"/></g>` +
    `<circle class="hl hl-inner" cx="50" cy="50" r="${ir + 0.5}" fill="none" stroke-width="2.5"/>` +
    `<circle cx="50" cy="50" r="${ir * 0.55}" fill="#26282c"/><circle class="hl hl-push" cx="50" cy="50" r="${ir * 0.55}" fill="none" stroke-width="2"/></svg>`;
}

// The ring under the pointer, from its distance to the centre (in knob radii). The hit areas are a
// little larger than the drawing: the outer ring takes everything from just inside its knurling to
// a margin outside the knob, so the large knob can be turned at panel scale on a laptop.
const OUTER_FROM = 0.56, PUSH_INSIDE = 0.3, HIT_MARGIN = 0.22;
const DRAG_DEGREES = 18; // one detent per this much rotation when dragging around the knob
const REPEAT_AFTER = 450, REPEAT_EVERY = 110; // ms: a held click keeps turning

// Wheel events to knob detents: one per notch of a mouse wheel (line mode, or a large pixel delta);
// a trackpad's stream of small deltas adds up to detents, never more than one per event, so a flick
// does not run away. The sign is the wheel's (down / right = clockwise).
// The first event after a pause always turns one detent, however small its delta: a slow notch of a
// Mac mouse (whose system acceleration can make it a few pixels) or the start of a trackpad swipe.
function wheelDetents() {
  let acc = 0, at = -1e9;
  return (e: WheelEvent): number => {
    const v = Math.abs(e.deltaX) > Math.abs(e.deltaY) ? e.deltaX : e.deltaY;
    if (!v) return 0;
    const fresh = e.timeStamp - at > 160;
    at = e.timeStamp;
    if (e.deltaMode !== 0 || Math.abs(v) >= 50 || fresh) {
      acc = 0;
      return Math.sign(v);
    }
    if (Math.sign(acc) !== Math.sign(v)) acc = 0;
    acc += v;
    if (Math.abs(acc) < 30) return 0;
    acc = 0;
    return Math.sign(v);
  };
}

function makeKnob(parent: HTMLElement, k: KnobSpec, send: (ev: GduEvent) => void) {
  // The element is the hit area (the knob plus a margin); the drawing sits in its middle.
  const hit = k.size * (1 + HIT_MARGIN * 2);
  const div = el("div", "knob", parent, { left: `${k.x - hit / 2}px`, top: `${k.y - hit / 2}px`, width: `${hit}px`, height: `${hit}px` });
  div.innerHTML = `<div class="face" style="inset:${(hit - k.size) / 2}px">${knobSvg(!!k.outer)}</div><div class="tip">${k.tip}</div>`;
  div.title = "";
  div.dataset.knob = k.outer ?? k.inner;
  type Ring = { knob: KnobId; ring: "outer" | "inner" | "push" };
  const geom = (e: { clientX: number; clientY: number }) => {
    const r = div.getBoundingClientRect();
    const cx = r.left + r.width / 2, cy = r.top + r.height / 2;
    const radius = (r.width / (1 + HIT_MARGIN * 2)) / 2;
    return { cx, cy, d: Math.hypot(e.clientX - cx, e.clientY - cy) / radius, a: Math.atan2(e.clientY - cy, e.clientX - cx) };
  };
  const which = (e: { clientX: number; clientY: number; shiftKey?: boolean }): Ring => {
    const { d } = geom(e);
    if (k.outer && (d > OUTER_FROM || e.shiftKey)) return { knob: k.outer, ring: "outer" };
    if (d < PUSH_INSIDE && k.push) return { knob: k.inner, ring: "push" };
    return { knob: k.inner, ring: "inner" };
  };
  // The knurling turns with the knob.
  const angle = { outer: 0, inner: 0 };
  const turn = (w: Ring, delta: number) => {
    const ring = w.ring === "outer" ? "outer" : "inner";
    angle[ring] += delta * (ring === "outer" ? 9 : 12.857);
    const g = div.querySelector(`.turn-${ring}`) as SVGGElement | null;
    g?.setAttribute("transform", `rotate(${angle[ring].toFixed(1)} 50 50)`);
    send({ kind: "knob", knob: w.knob, delta });
  };
  // The tip names what the part under the pointer does (the tip text is "Outer: ... · inner: ... ·
  // push: ..."; a single knob's first part is its turn).
  const tip = div.querySelector(".tip") as HTMLElement;
  const parts = k.tip.split(" · ");
  const partFor = (ring: Ring["ring"]) => {
    const pick = (re: RegExp) => parts.find((t) => re.test(t));
    const found = ring === "outer" ? pick(/^outer/i) : ring === "push" ? pick(/^push/i) : pick(/^inner/i) ?? parts.find((t) => !/^(outer|push)/i.test(t));
    return (found ?? k.tip).replace(/^\w/, (c) => c.toUpperCase());
  };
  const hover = (w: Ring | null) => {
    div.classList.toggle("hover-outer", w?.ring === "outer");
    div.classList.toggle("hover-inner", w?.ring === "inner");
    div.classList.toggle("hover-push", w?.ring === "push");
    if (w) tip.textContent = partFor(w.ring);
  };

  // The wheel (see wheelDetents). Shift, or a sideways swipe, turns the outer knob wherever the
  // pointer is.
  const detents = wheelDetents();
  div.addEventListener("wheel", (e) => {
    e.preventDefault();
    const sideways = Math.abs(e.deltaX) > Math.abs(e.deltaY);
    const w = which({ clientX: e.clientX, clientY: e.clientY, shiftKey: e.shiftKey || sideways });
    hover(w);
    const d = detents(e);
    // Wheel down (or a swipe right) turns clockwise.
    if (d) turn({ ...w, knob: w.knob === "PAN_X" ? "RANGE" : w.knob }, d);
  }, { passive: false });

  // Pointer: a click on the right half turns clockwise one detent, on the left half anticlockwise
  // (held, it keeps turning); dragging around the knob turns it with the pointer; a click in the
  // middle pushes.
  let drag: { w: Ring; last: number; acc: number; moved: boolean; side: number; repeated: boolean; x: number; y: number; timer?: number } | null = null;
  const stopRepeat = () => {
    if (drag?.timer) window.clearTimeout(drag.timer);
    if (drag) drag.timer = undefined;
  };
  div.addEventListener("pointerdown", (e) => {
    if (e.button !== 0) return;
    e.preventDefault();
    const w = which(e);
    if (w.ring === "push") {
      send({ kind: "key", key: k.push! });
      return;
    }
    div.setPointerCapture(e.pointerId);
    const g = geom(e);
    const side = e.clientX >= g.cx ? 1 : -1;
    drag = { w, last: g.a, acc: 0, moved: false, side, repeated: false, x: e.clientX, y: e.clientY };
    const repeat = () => {
      if (!drag || drag.moved) return;
      drag.repeated = true;
      turn(drag.w, drag.side);
      drag.timer = window.setTimeout(repeat, REPEAT_EVERY);
    };
    drag.timer = window.setTimeout(repeat, REPEAT_AFTER);
  });
  div.addEventListener("pointermove", (e) => {
    if (!drag) {
      hover(which(e));
      return;
    }
    const g = geom(e);
    if (g.d < 0.15) return; // too near the centre to tell the angle
    let da = ((g.a - drag.last) * 180) / Math.PI;
    if (da > 180) da -= 360;
    if (da < -180) da += 360;
    drag.last = g.a;
    drag.acc += da;
    // Any movement makes it a drag (no click, no repeat).
    if (!drag.moved && Math.hypot(e.clientX - drag.x, e.clientY - drag.y) > 3) {
      drag.moved = true;
      stopRepeat();
    }
    while (Math.abs(drag.acc) >= DRAG_DEGREES) {
      const d = Math.sign(drag.acc);
      drag.acc -= d * DRAG_DEGREES;
      turn(drag.w, d);
    }
  });
  const end = () => {
    stopRepeat();
    drag = null;
  };
  // A click (no drag, released before it started repeating) is one detent.
  div.addEventListener("pointerup", () => {
    if (drag && !drag.moved && !drag.repeated) turn(drag.w, drag.side);
    end();
  });
  div.addEventListener("pointercancel", end);
  div.addEventListener("pointerleave", () => {
    if (!drag) hover(null);
  });
  div.addEventListener("contextmenu", (e) => e.preventDefault());
  return div;
}

function makeKey(parent: HTMLElement, k: KeySpec, send: (ev: GduEvent) => void) {
  const div = el("div", "key " + (k.cls ?? ""), parent, { left: `${k.x}px`, top: `${k.y}px`, width: `${k.w}px`, height: `${k.h}px` });
  div.innerHTML = k.label;
  let timer: number | undefined;
  let held = false;
  const down = (e: Event) => {
    e.preventDefault();
    div.classList.add("down");
    held = false;
    if (k.hold) {
      timer = window.setTimeout(() => {
        held = true;
        send({ kind: "key", key: k.hold! });
      }, k.holdMs ?? 1500);
    } else send({ kind: "key", key: k.key });
  };
  const up = () => {
    if (!div.classList.contains("down")) return;
    div.classList.remove("down");
    if (k.hold) {
      window.clearTimeout(timer);
      if (!held) send({ kind: "key", key: k.key });
    }
  };
  div.addEventListener("mousedown", down);
  div.addEventListener("touchstart", down, { passive: false });
  div.addEventListener("mouseup", up);
  div.addEventListener("mouseleave", up);
  div.addEventListener("touchend", up);
  return div;
}

export interface BezelHandles {
  root: HTMLElement;
  screen: HTMLElement;
}

// A legend printed on the bezel, centred on (x, y). `small` lines are the PUSH captions.
function legend(parent: HTMLElement, x: number, y: number, html: string, cls = "") {
  const d = el("div", "legend " + cls, parent, { left: `${x - 70}px`, top: `${y}px`, width: "140px" });
  d.innerHTML = html;
  return d;
}

// One display's bezel, laid out as the DA40 NG units are (PG figures: GDU 1050 PFD p114, GDU 1054
// MFD p20). Both: NAV/COM volume, transfer and frequency knobs, RANGE, D-> MENU FPL PROC CLR ENT and
// the FMS knob. The PFD has BARO alone on the right and nothing below the NAV knob; the MFD adds
// HDG, the AFCS keys and ALT SEL on the left, and CRS/BARO on the right.
export function buildGdu(parent: HTMLElement, x: number, kind: "PFD" | "MFD", send: Send): BezelHandles {
  const root = el("div", "gdu", parent, { left: `${x}px`, top: "0px", width: `${GDU_W}px`, height: `${GDU_H}px` });
  const screen = el("div", "screen", root, { left: `${BEZEL.side - 3}px`, top: `${BEZEL.top - 3}px`, width: `${BEZEL.screenW + 6}px`, height: `${BEZEL.screenH + 6}px` });
  const inner = el("div", "", screen, { position: "absolute", left: "0", top: "0", width: "1024px", height: "768px" });
  const brand = el("div", "brand", root, { left: "0", right: "0", top: "14px", textAlign: "center" });
  brand.textContent = kind === "PFD" ? "PRIMARY FLIGHT DISPLAY" : "MULTI-FUNCTION DISPLAY";
  const to = (ev: GduEvent) => send(kind, ev);
  const L = 88, R = GDU_W - 82;
  const push = (cap: string) => `<span class="push">PUSH</span><br>${cap}`;
  // ---- Left column: NAV.
  makeKnob(root, { x: L, y: 64, size: 46, inner: "NAV_VOL", push: "NAV_VOL_PUSH", label: "", tip: "NAV volume · Push: ident audio on/off" }, to);
  legend(root, L - 12, 96, `VOL<sup>PUSH<br>ID</sup>`, "tiny");
  makeKey(root, { x: L + 37 - 26, y: 118 - 15, w: 52, h: 30, key: "NAV_SWAP", label: "⟷", cls: "xfer" }, to);
  legend(root, L, 143, "NAV", "name");
  makeKnob(root, { x: L, y: 207, size: 86, outer: "NAV_OUTER", inner: "NAV_INNER", push: "NAV_PUSH", label: "", tip: "Outer: NAV MHz · Inner: NAV kHz · Push: tuning box to NAV1/NAV2" }, to);
  legend(root, L, 257, push("1-2"), "cap");
  if (kind === "MFD") {
    legend(root, L, 299, "HDG", "name");
    makeKnob(root, { x: L, y: 363, size: 82, inner: "HDG", push: "HDG_PUSH", label: "", tip: "Heading bug · Push: heading sync" }, to);
    legend(root, L, 409, `<span class="push">PUSH</span><br><span class="push">HDG SYNC</span>`, "cap");
    const keys: [KeyId, string][][] = [
      [["AP", "AP"]],
      [["FD", "FD"], ["AFCS_HDG", "HDG"]],
      [["AFCS_NAV", "NAV"], ["APR", "APR"]],
      [["AFCS_ALT", "ALT"], ["VNV", "VNV"]],
      [["VS", "VS"], ["NOSE_UP", "<span class='sm'>NOSE</span>UP"]],
      [["FLC", "FLC"], ["NOSE_DN", "<span class='sm'>NOSE</span>DN"]],
    ];
    keys.forEach((row, i) => {
      row.forEach(([key, label], j) => {
        const cx = j === 0 ? 53 : 121;
        makeKey(root, { x: cx - 26, y: 469 + i * 53 - 16, w: 52, h: 32, key, label, cls: label.includes("NOSE") ? "nose" : "" }, to);
      });
    });
    legend(root, L, 762, "ALT SEL", "name");
    makeKnob(root, { x: L, y: 825, size: 86, outer: "ALT_OUTER", inner: "ALT_INNER", label: "", tip: "Outer: selected altitude, 1000 ft · Inner: selected altitude, 100 ft" }, to);
  }
  // ---- Right column: COM, BARO (CRS/BARO), RANGE, the keys, FMS.
  makeKnob(root, { x: R, y: 64, size: 46, inner: "COM_VOL", push: "COM_VOL_PUSH", label: "", tip: "COM volume · Push: squelch on/off" }, to);
  legend(root, R + 24, 96, `VOL<sup>PUSH<br>SQ</sup>`, "tiny");
  makeKey(root, { x: R - 37 - 26, y: 118 - 15, w: 52, h: 30, key: "COM_SWAP", label: "⟷", hold: "COM_SWAP_HOLD", holdMs: 2000, cls: "xfer" }, to);
  legend(root, R - 48, 136, `↑<br>EMERG`, "tiny");
  legend(root, R, 143, "COM", "name");
  makeKnob(root, { x: R, y: 207, size: 86, outer: "COM_OUTER", inner: "COM_INNER", push: "COM_PUSH", label: "", tip: "Outer: COM MHz · Inner: COM kHz · Push: tuning box to COM1/COM2" }, to);
  legend(root, R, 257, push("1-2"), "cap");
  if (kind === "MFD") {
    legend(root, R, 296, `CRS<span class="crsbaro">⟲</span>BARO`, "name");
    makeKnob(root, { x: R, y: 363, size: 84, outer: "BARO", inner: "CRS", push: "CRS_PUSH", label: "", tip: "Outer: altimeter setting · Inner: course · Push: course direct to the station" }, to);
  } else {
    legend(root, R, 304, "BARO", "name");
    makeKnob(root, { x: R, y: 370, size: 84, inner: "BARO", push: "ALT_PUSH", label: "", tip: "Altimeter setting · Push: standard" }, to);
  }
  legend(root, R, kind === "MFD" ? 409 : 418, `<span class="push">PUSH</span><br><span class="push">STD</span>`, "cap");
  // Range joystick: wheel zooms, click pans (a push), drag moves the pointer.
  const jy = kind === "MFD" ? 519 : 525;
  legend(root, R, jy - 62, "RANGE", "name");
  const arrows = el("div", "jsarrows", root, { left: `${R - 45}px`, top: `${jy - 45}px`, width: "90px", height: "90px" });
  arrows.innerHTML = `<svg viewBox="0 0 90 90"><path d="M22,22 A32,32 0 0 1 68,22" fill="none" stroke="#d8d8d8" stroke-width="1.6"/><path d="M45,9 l-5,6 h10z M45,81 l-5,-6 h10z M7,45 l6,-5 v10z M83,45 l-6,-5 v10z M22,22 l1,7 l5,-5z M68,22 l-1,7 l-5,-5z" fill="#d8d8d8"/><text x="10" y="27" fill="#d8d8d8" font-size="11" font-family="Roboto">–</text><text x="74" y="27" fill="#d8d8d8" font-size="11" font-family="Roboto">+</text></svg>`;
  const js = el("div", "joystick", root, { left: `${R - 30}px`, top: `${jy - 30}px`, width: "60px", height: "60px" });
  js.title = "RANGE: wheel to zoom (down = out) · click: pan pointer · drag: move pointer";
  legend(root, R, jy + 46, `<span class="push">PUSH</span><br>PAN`, "cap pan");
  const rangeDetents = wheelDetents();
  js.addEventListener("wheel", (e) => {
    e.preventDefault();
    const d = rangeDetents(e);
    if (d) to({ kind: "knob", knob: "RANGE", delta: d });
  }, { passive: false });
  let drag: { x: number; y: number; moved: boolean } | null = null;
  js.addEventListener("mousedown", (e) => (drag = { x: e.clientX, y: e.clientY, moved: false }));
  window.addEventListener("mousemove", (e) => {
    if (!drag) return;
    const dx = e.clientX - drag.x, dy = e.clientY - drag.y;
    if (Math.abs(dx) > 6 || Math.abs(dy) > 6) {
      drag.moved = true;
      if (Math.abs(dx) > 6) to({ kind: "knob", knob: "PAN_X", delta: Math.sign(dx) });
      if (Math.abs(dy) > 6) to({ kind: "knob", knob: "PAN_Y", delta: Math.sign(dy) });
      drag.x = e.clientX;
      drag.y = e.clientY;
    }
  });
  window.addEventListener("mouseup", () => {
    if (drag && !drag.moved) to({ kind: "key", key: "RANGE_PUSH" });
    drag = null;
  });
  const ky0 = kind === "MFD" ? 627 : 636;
  const keys: [KeyId, string, KeyId?][][] = [
    [["DIRECT", "<span class='dto'>D</span><span class='dtoa'>➔</span>"], ["MENU", "MENU"]],
    [["FPL", "FPL"], ["PROC", "PROC"]],
    [["CLR", "CLR", "CLR_HOLD"], ["ENT", "ENT"]],
  ];
  keys.forEach((row, i) =>
    row.forEach(([key, label, hold], j) => makeKey(root, { x: R - 34 + j * 68 - 26, y: ky0 + i * 53.5 - 16, w: 52, h: 32, key, label, hold, holdMs: 1200 }, to)),
  );
  legend(root, R - 50, ky0 + 2 * 53.5 + 18, `<span style="padding-left:14px">↑</span><br>DEFAULT<br>MAP`, "tiny dflt");
  legend(root, R, 773, "FMS", "name");
  makeKnob(root, { x: R, y: 838, size: 86, outer: "FMS_OUTER", inner: "FMS_INNER", push: "FMS_PUSH", label: "", tip: "Outer: page group, or with the cursor on, field to field · Inner: page, or with the cursor on, the value · Push: cursor on/off" }, to);
  legend(root, R, 884, `<span class="push">PUSH CRSR</span>`, "cap");
  // The softkeys under the screen: a ledge with notches between the label slots, the keys below.
  el("div", "skledge", root, { left: `${BEZEL.side - 4}px`, top: `${BEZEL.top + BEZEL.screenH + 2}px`, width: `${BEZEL.screenW + 8}px`, height: "10px" });
  for (let i = 1; i < 12; i++) el("div", "sknotch", root, { left: `${BEZEL.side + (i * BEZEL.screenW) / 12 - 1}px`, top: `${BEZEL.top + BEZEL.screenH + 2}px` });
  for (let i = 0; i < 12; i++) {
    const cx = 253 + i * 82.2;
    makeKey(root, { x: cx - 29, y: BEZEL.top + BEZEL.screenH + 30, w: 58, h: 28, key: `SK${i + 1}` as KeyId, label: "▲", cls: "soft" }, to);
  }
  return { root, screen: inner };
}

export interface GmaHandles {
  root: HTMLElement;
  lights: Map<string, HTMLElement>;
}
// The GMA 1347 audio panel, laid out as the unit is (PG fig. 4-2, 131 x 760 px at display scale):
// two columns of keys, each with its triangular annunciator above it (lit green when selected); the
// COM keys inside a bracket; AUX alone on the left with the photocell right of it; PILOT and COPLT in
// the CREW / ICS ISOLATION bracket; the PILOT/PASS dual knob with its VOL and SQ annunciations; the
// red DISPLAY BACKUP button. Lights are keyed by the key's name, plus "VOL" and "SQ".
export function buildGma(parent: HTMLElement, x: number, press: (k: string) => void): GmaHandles {
  const root = el("div", "gma", parent, { left: `${x}px`, top: `${BEZEL.top + 40}px`, width: `${GMA_W}px`, height: `${GDU_H - 120}px` });
  const ox = Math.round((GMA_W - 131) / 2), oy = 2;
  const lights = new Map<string, HTMLElement>();
  const at = (cls: string, l: number, t: number, w: number, h: number, html = "") => {
    const d = el("div", cls, root, { left: `${ox + l}px`, top: `${oy + t}px`, width: `${w}px`, height: `${h}px` });
    if (html) d.innerHTML = html;
    return d;
  };
  // Rows: the annunciator's top edge (native y); keys 38 x 25 below it, the columns centred at x 36
  // and 96.
  const rows: [number, string | null, string | null][] = [
    [23, "COM1 MIC", "COM1"], [74, "COM2 MIC", "COM2"], [124, "COM3 MIC", "COM3"], [175, "COM 1/2", "TEL"],
    [225, "PA", "SPKR"], [276, "MKR MUTE", "HI SENS"], [327, "DME", "NAV1"], [378, "ADF", "NAV2"],
    [430, "AUX", null], [481, "MAN SQ", "PLAY"], [530, "PILOT", "COPLT"],
  ];
  const caption: Record<string, string> = {
    "COM1 MIC": "COM1<br>MIC", "COM2 MIC": "COM2<br>MIC", "COM3 MIC": "COM3<br>MIC", "COM 1/2": "COM<br>1/2",
    "MKR MUTE": '<span class="mkr">MKR</span><br>MUTE', "HI SENS": "HI<br>SENS", "MAN SQ": "MAN<br>SQ",
  };
  // The brackets: round the COM keys, and the CREW / ICS ISOLATION one round PILOT and COPLT.
  at("brk", 9, 27, 113, 193);
  at("brk", 9, 534, 113, 47);
  at("brk-lbl", 46, 529, 39, 10, "CREW");
  at("brk-lbl", 30, 575, 71, 10, "ICS&nbsp;&nbsp;ISOLATION");
  for (const [ty, ...keys] of rows) {
    keys.forEach((name, col) => {
      if (!name) return;
      const cx = col === 0 ? 36 : 96;
      const tri = at("tri", cx - 7, ty, 14, 5);
      lights.set(name, tri);
      const k = at("gkey", cx - 19, ty + 10, 38, 25, `<span>${caption[name] ?? name}</span>`);
      k.title = name;
      k.addEventListener("mousedown", (e) => {
        e.preventDefault();
        press(name);
      });
    });
  }
  at("photocell", 103, 427, 7, 7);
  at("gma-txt", 20, 586, 91, 11, 'PILOT<span class="pp">&#8211;<span class="ring"></span>&#8211;</span>PASS');
  // The PILOT/PASS knob: the small knob the pilot's, the large the copilot's and passengers' volume
  // (or squelch with MAN SQ); pushing it swaps volume and squelch.
  const knob = at("knob", 65 - 27, 643 - 27, 54, 54, `<svg viewBox="0 0 100 100"><defs><radialGradient id="gmo" cx="45%" cy="40%"><stop offset=".55" stop-color="#2a2c30"/><stop offset="1" stop-color="#0c0d0f"/></radialGradient><radialGradient id="gmi" cx="42%" cy="36%"><stop offset="0" stop-color="#8d9298"/><stop offset=".7" stop-color="#4b4f55"/><stop offset="1" stop-color="#2a2c30"/></radialGradient></defs><circle cx="50" cy="50" r="49" fill="url(#gmo)" stroke="#060607" stroke-width="2"/><circle cx="50" cy="50" r="33" fill="url(#gmi)" stroke="#16171a" stroke-width="3"/></svg>`);
  knob.title = "PILOT/PASS: wheel turns (inner: pilot, outer: passengers); click the centre to push (VOL/SQ with MAN SQ)";
  const ring = (e: MouseEvent) => {
    const r = knob.getBoundingClientRect();
    return Math.hypot(e.clientX - (r.left + r.width / 2), e.clientY - (r.top + r.height / 2)) / (r.width / 2);
  };
  knob.addEventListener("wheel", (e) => {
    e.preventDefault();
    press(`ICS ${ring(e) > 0.62 ? "PASS" : "PILOT"} ${e.deltaY > 0 ? 1 : -1}`);
  }, { passive: false });
  knob.addEventListener("mousedown", (e) => {
    e.preventDefault();
    if (ring(e) < 0.32) press("PILOT PASS PUSH");
  });
  lights.set("VOL", at("gma-ann", 14, 676, 24, 11, "VOL"));
  lights.set("SQ", at("gma-ann", 95, 676, 22, 11, "SQ"));
  const backup = at("dbkup", 65 - 19, 717 - 19, 38, 38);
  backup.title = "DISPLAY BACKUP: reversionary mode";
  at("gma-txt", 5, 742, 121, 11, "DISPLAY BACKUP");
  backup.addEventListener("mousedown", (e) => {
    e.preventDefault();
    press("DISPLAY BACKUP");
  });
  return { root, lights };
}
