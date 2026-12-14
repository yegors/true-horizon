// Aux - XM Radio and Aux - XM Information (GDL 69A SXM), PG §8.4: one page in the Aux group whose title
// changes with the Radio / Info softkeys.
//
// XM Radio: the Active Channel (number, name, artist, title), the Category (with the cursor on it the small FMS opens the list:
// All Categories, the categories, Presets), the Volume (%, or Muted), the Channels list for the
// category. Channel (CH + / CH - / Direct CH with number softkeys), Category (CAT + / CAT -), Presets
// (Preset 1-5, More cycles 6-10 and 11-15, Set), Volume (VOL - / VOL + / Mute, and the small FMS) levels;
// sub-levels go back after 45 s. XM Information: the Data and Audio Radio IDs, their signal strength,
// the Service Class and the weather products of the subscription.
//
// The service is simulated: a made-up line-up (no real channel names), programs that change every few
// minutes, a channel that is off the air, talk channels without song data, the receiver acquiring the
// satellites after power-up, and the receiver's status messages (PG p444) when it is failed, has no
// antenna, no signal or no subscription.
import type { App } from "../app";
import type { MfdPage } from "../mfd/mfd";
import type { GduEvent } from "../gdu/events";
import type { Level, Softkey } from "../gdu/softkeys";
import { Menu } from "../gdu/menu";
import { Ctx, SIZE, line, measure, rect, text } from "../gdu/draw";
import { key } from "./base";
import { UI, box, field, pageBackground, scrollFirst, scrollbar } from "./ui";

interface Channel {
  n: number;
  name: string;
  cat: string;
  talk?: boolean; // program names instead of artist / title
  offAir?: boolean;
  noInfo?: boolean;
}
// [EST] An invented line-up. None of these are real SiriusXM channel names.
const LINEUP: Channel[] = [
  { n: 2, name: "Lumen Pop", cat: "Pop" },
  { n: 3, name: "Daydream Hits", cat: "Pop" },
  { n: 5, name: "Golden Decades", cat: "Pop" },
  { n: 7, name: "Retro Seventies", cat: "Pop" },
  { n: 8, name: "Neon Eighties", cat: "Pop" },
  { n: 9, name: "Nineties Mixtape", cat: "Pop" },
  { n: 20, name: "Granite Rock", cat: "Rock" },
  { n: 22, name: "Overdrive", cat: "Rock" },
  { n: 24, name: "Riverstone Classics", cat: "Rock" },
  { n: 26, name: "Indie Basement", cat: "Rock" },
  { n: 28, name: "Heavy Iron", cat: "Rock" },
  { n: 30, name: "Prairie Roads", cat: "Country" },
  { n: 32, name: "Two-Lane Country", cat: "Country" },
  { n: 34, name: "Bluegrass Porch", cat: "Country" },
  { n: 40, name: "Velvet Soul", cat: "Hip-Hop/R&B" },
  { n: 42, name: "Block Party", cat: "Hip-Hop/R&B" },
  { n: 50, name: "Afterglow Dance", cat: "Dance/Electronic" },
  { n: 52, name: "Chillwave Lounge", cat: "Dance/Electronic" },
  { n: 60, name: "Blue Room Jazz", cat: "Jazz/Standards" },
  { n: 62, name: "Supper Club", cat: "Jazz/Standards" },
  { n: 64, name: "Smooth Harbour", cat: "Jazz/Standards" },
  { n: 70, name: "Concert Hall", cat: "Classical" },
  { n: 72, name: "Opera Stage", cat: "Classical" },
  { n: 80, name: "True North Hits", cat: "Canadian" },
  { n: 82, name: "Coast to Coast Folk", cat: "Canadian" },
  { n: 84, name: "Radio Francophone", cat: "Canadian" },
  { n: 90, name: "Laugh Track", cat: "Comedy" },
  { n: 92, name: "Clean Comedy", cat: "Comedy" },
  { n: 100, name: "Long Form Talk", cat: "Talk", talk: true },
  { n: 102, name: "Hangar Talk", cat: "Talk", talk: true },
  { n: 110, name: "Rinkside Hockey", cat: "Sports", talk: true },
  { n: 112, name: "Ballpark Live", cat: "Sports", talk: true, offAir: true },
  { n: 120, name: "World Report", cat: "News", talk: true },
  { n: 122, name: "Market Hour", cat: "News", talk: true },
  { n: 124, name: "Canada Now", cat: "News", talk: true },
  { n: 130, name: "Weather Watch", cat: "News", talk: true, noInfo: true },
  { n: 140, name: "Storytime", cat: "Kids" },
];
const CATEGORIES = [...new Set(LINEUP.map((c) => c.cat))];
const ARTISTS = ["The Low Ceilings", "Mara Quill", "Iron Pass", "Sable Coast", "June Halloway", "The Northern Fields", "Otis Brand", "Kestrel", "Lena Marsh", "The Tide Lines", "Copper & Pine", "Wes Calder", "Nightjar", "Ruby Ferris", "The Long Haul", "Elsa Moreau", "Glass Harbour", "Theo Banks", "Quiet Engines", "Port Angela"];
const TITLES = ["Crosswind", "Moon Over the Strait", "Last Light", "Paper Maps", "Holding Pattern", "Gravel Road", "Slow Fade", "Harbour Lights", "Second Chance", "Blue Hour", "Highway Rain", "Coming Home", "Wildfire Summer", "Glass and Stone", "Northbound", "Static", "Open Water", "Midnight Ferry", "Little Victories", "Golden Field", "Echo Valley", "Clear Skies", "Ten Thousand Feet", "Lantern"];
const SHOWS = ["Morning Briefing", "The Afternoon Hour", "Weekend Edition", "Listener Calls", "Interview Hour", "Overtime", "Pre-Game Show", "Market Open", "Headlines", "Around the Country"];
const COMPOSERS = ["Brahms", "Dvorak", "Haydn", "Vivaldi", "Elgar", "Ravel", "Sibelius", "Handel"];
const WORKS = ["Symphony No. 4", "Serenade for Strings", "Piano Concerto No. 2", "The Four Seasons", "Enigma Variations", "String Quartet in G", "Violin Concerto", "Water Music"];

function hash(n: number) {
  let x = (n * 2654435761) >>> 0;
  x ^= x >>> 16;
  x = (x * 2246822519) >>> 0;
  x ^= x >>> 13;
  return x >>> 0;
}

export type XmService = "OK" | "CHECK ANTENNA" | "UPDATING" | "NO SIGNAL" | "ACTIVATION REQUIRED";

export class XmRadio {
  ch = 7;
  volume = 0.5;
  muted = false;
  presets: (number | null)[] = Array(15).fill(null);
  // The receiver's status, set by the instructor station. Leaving ACTIVATION REQUIRED shows
  // "DETECTING ACTIVATION" on the weather page for a while.
  private svc: XmService = "OK";
  detectingUntil = 0; // performance.now()
  get service(): XmService {
    return this.svc;
  }
  set service(v: XmService) {
    if (this.svc === "ACTIVATION REQUIRED" && v === "OK") this.detectingUntil = performance.now() + 20000;
    this.svc = v;
  }
  bootS = 0;
  loadingUntil = 0; // performance.now(): "LOADING" after a channel change
  constructor(public app: App) {
    try {
      const d = JSON.parse(localStorage.getItem("nxi-sim-xm-v1") ?? "null");
      if (d) Object.assign(this, { ch: d.ch ?? 7, volume: d.volume ?? 0.5, muted: !!d.muted, presets: d.presets ?? this.presets });
    } catch {
      /* defaults */
    }
  }
  save() {
    try {
      localStorage.setItem("nxi-sim-xm-v1", JSON.stringify({ ch: this.ch, volume: this.volume, muted: this.muted, presets: this.presets }));
    } catch {
      /* not kept */
    }
  }
  failed() {
    const s = this.app.sys;
    return !!(s.ext.cnsFaults as any)?.gdl69 || !!(s.ext.sysMsgInject as Set<string> | undefined)?.has("GDL69 FAIL");
  }
  // What stops the audio: failed receiver, power, acquisition, the status set by the instructor.
  status(): XmService | "FAILED" | "ACQUIRING" {
    if (!this.app.sys.power.avionics || this.failed()) return "FAILED";
    if (this.service !== "OK") return this.service;
    if (this.bootS < 12) return "ACQUIRING";
    return "OK";
  }
  update(dt: number) {
    if (this.app.sys.power.avionics) this.bootS += dt;
    else this.bootS = 0;
  }
  tune(n: number) {
    if (n === this.ch || !LINEUP.some((c) => c.n === n)) return;
    this.ch = n;
    this.loadingUntil = performance.now() + 1800;
    this.save();
  }
  channel(n = this.ch) {
    return LINEUP.find((c) => c.n === n) ?? LINEUP[0];
  }
  // The program on a channel now: [artist or composer or show, title], changing every 3-5 minutes.
  nowPlaying(c: Channel): [string, string] | null {
    if (c.noInfo) return null;
    const t = this.app.sys.time.utc.getTime() / 1000;
    const len = c.talk ? 1800 : 180 + (hash(c.n) % 120);
    const slot = Math.floor((t + (hash(c.n * 7) % len)) / len);
    const h = hash(c.n * 1000 + slot);
    if (c.talk) return [c.name, SHOWS[h % SHOWS.length]];
    if (c.cat === "Classical") return [COMPOSERS[h % COMPOSERS.length], WORKS[(h >>> 8) % WORKS.length]];
    return [ARTISTS[h % ARTISTS.length], TITLES[(h >>> 8) % TITLES.length]];
  }
  setVolume(v: number) {
    this.volume = Math.max(0, Math.min(1, Math.round(v * 20) / 20));
    this.save();
  }
}

type Sub = "channel" | "direct" | "category" | "presets" | "volume" | null;

export class XmPage implements MfdPage {
  group = "Aux" as const;
  name = "XM Radio";
  info = false;
  cat: string = "All Categories";
  onCat = true;
  cursor = false;
  sel = 0;
  first = 0;
  catOpen = false;
  catIndex = 0;
  direct: string | null = null;
  presetBank = 0;
  presetSel: number | null = null;
  presetFor = 0; // the channel playing when a preset number was picked
  sub: Sub = null;
  constructor(public app: App, public xm: XmRadio) {}
  title() {
    return this.info ? "Aux – XM Information" : "Aux – XM Radio";
  }
  cursorActive() {
    return this.cursor || this.catOpen || this.direct !== null;
  }
  // The Channel / Category / Presets / Volume levels are the page's own (no Engine / Checklist).
  noFrameKeys() {
    return this.sub !== null && !this.info;
  }
  leave() {
    this.cursor = false;
    this.catOpen = false;
    this.direct = null;
    this.sub = null;
  }
  catList() {
    return ["All Categories", ...CATEGORIES, "Presets"];
  }
  channels(): Channel[] {
    if (this.cat === "Presets") return this.xm.presets.filter((p): p is number => p !== null).map((n) => this.xm.channel(n));
    if (this.cat === "All Categories") return LINEUP;
    return LINEUP.filter((c) => c.cat === this.cat);
  }
  step(d: number) {
    const l = this.channels().length ? this.channels() : LINEUP;
    const i = l.findIndex((c) => c.n === this.xm.ch);
    this.xm.tune(l[(i + d + l.length) % l.length].n);
  }
  stepCat(d: number) {
    const l = this.catList();
    const i = l.indexOf(this.cat);
    // The list shows the category's channels; the active channel plays on.
    this.cat = l[(i + d + l.length) % l.length];
    this.sel = Math.max(0, this.channels().findIndex((c) => c.n === this.xm.ch));
    this.first = 0;
  }
  // ---- softkeys --------------------------------------------------------------------------------------
  softkeys(): Level {
    const xm = this.xm;
    // The sub-levels go back to the top after 45 s without a softkey press.
    if (this.sub && performance.now() - ((this.app.mfd as any).lastSoftkeyAt ?? 0) > 45000) (this.sub = null), (this.direct = null);
    const k = (l: string, p?: () => void, e: Partial<Softkey> = {}) => key(l, p, e);
    const mute = () => k("Mute", () => ((xm.muted = !xm.muted), xm.save()), { on: () => xm.muted });
    const back = k("Back", () => (this.sub = null, this.direct = null));
    const blank = null;
    if (this.info) return [null, null, k("Radio", () => (this.info = false), { on: () => false }), k("Info", undefined, { on: () => true }), null, null, null, null, mute(), null, null, null];
    switch (this.sub) {
      case "channel":
        return [blank, blank, k("CH +", () => this.step(1)), k("CH -", () => this.step(-1)), k("Direct CH", () => ((this.sub = "direct"), (this.direct = ""))), blank, blank, blank, blank, blank, back, blank];
      case "direct": {
        const ks: Level = [];
        for (let i = 0; i < 10; i++) ks.push(k(String(i), () => (this.direct = ((this.direct ?? "") + i).slice(-3))));
        ks.push(back, k("ENT", () => this.enterDirect()));
        return ks;
      }
      case "category":
        return [blank, blank, k("CAT +", () => this.stepCat(1)), k("CAT -", () => this.stepCat(-1)), blank, blank, blank, blank, blank, blank, back, blank];
      case "presets": {
        const ks: Level = [blank, blank];
        for (let i = 0; i < 5; i++) {
          const p = this.presetBank * 5 + i;
          // A preset key picks that number (and plays its channel when it holds one); Set then
          // saves the channel that was playing when the number was picked (PG p413 steps 3-4).
          ks.push(k(`Preset ${p + 1}`, () => {
            if (this.presetSel === null) this.presetFor = xm.ch;
            this.presetSel = p;
            const n = xm.presets[p];
            if (n !== null) xm.tune(n);
          }, { selected: () => this.presetSel === p }));
        }
        ks.push(k("More", () => (this.presetBank = (this.presetBank + 1) % 3)));
        ks.push(k("Set", () => {
          const p = this.presetSel ?? xm.presets.findIndex((x) => x === null);
          const ch = this.presetSel !== null ? this.presetFor : xm.ch;
          if (p >= 0) xm.presets[p] = ch;
          xm.tune(ch);
          this.presetSel = null;
          xm.save();
        }));
        ks.push(blank, back, blank);
        return ks;
      }
      case "volume":
        return [blank, blank, k("VOL -", () => xm.setVolume(xm.volume - 0.05)), k("VOL +", () => xm.setVolume(xm.volume + 0.05)), mute(), blank, blank, blank, blank, blank, back, blank];
    }
    return [
      null,
      null,
      k("Radio", undefined, { on: () => true }),
      k("Info", () => ((this.info = true), this.leave())),
      k("Channel", () => (this.sub = "channel")),
      k("Category", () => (this.sub = "category")),
      k("Presets", () => ((this.sub = "presets"), (this.presetSel = null))),
      k("Volume", () => (this.sub = "volume")),
      mute(),
      null,
      null,
      null,
    ];
  }
  enterDirect() {
    const n = Number(this.direct);
    if (this.direct && LINEUP.some((c) => c.n === n)) this.xm.tune(n);
    this.direct = null;
    this.sub = null;
  }
  menu(): Menu | null {
    return null; // "No Options" [EST]
  }
  // ---- knobs -----------------------------------------------------------------------------------------
  handle(ev: GduEvent): boolean {
    if (ev.kind === "key" && ev.key.startsWith("SK")) return false;
    if (this.info) return false;
    const xm = this.xm;
    if (this.direct !== null) {
      if (ev.kind === "key" && /^CHAR_[0-9]$/.test(ev.key)) return (this.direct = (this.direct + ev.key.slice(5)).slice(-3)), true;
      if (ev.kind === "key" && ev.key === "ENT") return this.enterDirect(), true;
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) return (this.direct = null), (this.sub = null), true;
      return ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER");
    }
    if (this.catOpen) {
      const l = this.catList();
      if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) return (this.catIndex = Math.max(0, Math.min(l.length - 1, this.catIndex + Math.sign(ev.delta)))), true;
      if (ev.kind === "key" && ev.key === "ENT") {
        this.catOpen = false;
        this.cat = l[this.catIndex];
        this.stepCat(0);
        return true;
      }
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) return (this.catOpen = false), true;
      return true;
    }
    // Volume level: the small FMS adjusts the volume (PG p414).
    if (this.sub === "volume" && ev.kind === "knob" && ev.knob === "FMS_INNER" && !this.cursor) return xm.setVolume(xm.volume + 0.05 * Math.sign(ev.delta)), true;
    // FMS push: the cursor highlights the Channels list on the active channel (PG p413).
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      this.cursor = !this.cursor;
      this.onCat = false;
      if (this.cursor) this.sel = Math.max(0, this.channels().findIndex((c) => c.n === xm.ch));
      return true;
    }
    // Without the cursor the FMS knobs select pages, as everywhere.
    if (!this.cursor) return false;
    // With the cursor: the small knob opens the Categories list (PG p413 "Selecting a category"),
    // the large knob scrolls the channels, ENT tunes the highlighted one.
    if (ev.kind === "knob" && ev.knob === "FMS_INNER") {
      this.catOpen = true;
      this.catIndex = Math.max(0, this.catList().indexOf(this.cat));
      return true;
    }
    const l = this.channels();
    if (ev.kind === "knob" && ev.knob === "FMS_OUTER") return (this.sel = Math.max(0, Math.min(l.length - 1, this.sel + Math.sign(ev.delta)))), true;
    if (ev.kind === "key" && ev.key === "ENT") {
      const c = l[this.sel];
      if (c) xm.tune(c.n);
      return true;
    }
    if (ev.kind === "key" && ev.key === "CLR") return (this.cursor = false), true;
    return false;
  }

  // ---- drawing ---------------------------------------------------------------------------------------
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    if (this.info) this.drawInfo(ctx);
    else this.drawRadio(ctx, now);
  }
  private drawRadio(ctx: Ctx, now: number) {
    const xm = this.xm;
    const st = xm.status();
    const c = xm.channel();
    // Active Channel.
    box(ctx, 158, 72, 860, 112, "Active Channel");
    const loading = now < xm.loadingUntil || st === "ACQUIRING";
    const nx = 236;
    if (this.direct !== null) {
      const s = this.direct.padEnd(3, "_");
      rect(ctx, nx - measure(ctx, s, 26, 500) - 4, 86, measure(ctx, s, 26, 500) + 8, 30, UI.cyan);
      text(ctx, s, nx, 102, "#000", 26, "right", 500);
    } else text(ctx, String(c.n), nx, 102, UI.cyan, 26, "right", 500);
    if (st === "FAILED") {
      text(ctx, "--------", nx + 22, 102, UI.cyan, SIZE.body, "left", 500);
    } else if (st !== "OK" && st !== "ACQUIRING") {
      text(ctx, st, 588, 128, UI.amber, SIZE.body, "center", 500);
    } else {
      text(ctx, c.name, nx + 22, 102, UI.cyan, SIZE.body, "left", 500);
      text(ctx, c.cat, 1004, 102, UI.label, SIZE.label, "right");
      if (loading) text(ctx, "LOADING", nx + 22, 135, UI.value, SIZE.label, "left");
      else if (c.offAir) text(ctx, "OFF AIR", nx + 22, 135, UI.value, SIZE.label, "left");
      else {
        const np = xm.nowPlaying(c);
        text(ctx, np ? np[0] : "--------", nx + 22, 135, UI.value, SIZE.label, "left");
        text(ctx, np ? np[1] : "--------", nx + 22, 162, UI.value, SIZE.label, "left");
      }
    }
    // Category and Volume.
    box(ctx, 158, 200, 520, 52, "Category");
    field(ctx, this.cat, 176, 228, { color: UI.cyan, hl: this.cursor && this.onCat && !this.catOpen, weight: 500 });
    box(ctx, 698, 200, 320, 52, "Volume");
    if (xm.muted) text(ctx, "Muted", 858, 228, UI.cyan, SIZE.label, "center", 500);
    else {
      // The level as a bar and a percentage.
      const v = Math.round(xm.volume * 100);
      rect(ctx, 716, 222, 200, 12, undefined, UI.border, 1);
      rect(ctx, 717, 223, 198 * xm.volume, 10, UI.cyan);
      text(ctx, `${v}%`, 1002, 228, UI.cyan, SIZE.label, "right", 500);
    }
    // Channels.
    box(ctx, 158, 268, 860, 460, "Channels");
    const list = this.channels();
    const vis = 17, rh = 25;
    if (this.cursor) this.first = scrollFirst(this.sel, list.length, vis, this.first);
    else this.first = scrollFirst(Math.max(0, list.findIndex((x) => x.n === xm.ch)), list.length, vis, this.first);
    if (!list.length) text(ctx, "No Presets", 588, 320, UI.value, SIZE.label, "center");
    list.slice(this.first, this.first + vis).forEach((x, k) => {
      const i = this.first + k;
      const y = 294 + k * rh;
      const active = x.n === xm.ch;
      const hl = this.cursor && !this.onCat && i === this.sel;
      if (hl) rect(ctx, 166, y - 11, 830, 22, UI.cyan);
      const col = hl ? "#000" : active ? UI.green : UI.value;
      text(ctx, String(x.n), 214, y, col, SIZE.label, "right", 500);
      text(ctx, x.name, 232, y, col, SIZE.label, "left", 500);
      if (st === "OK" || st === "ACQUIRING") {
        const np = x.offAir ? ["OFF AIR", ""] : xm.nowPlaying(x);
        const s = np ? (np[1] ? `${np[0]} – ${np[1]}` : np[0]) : "--------";
        text(ctx, s, 520, y, hl ? "#000" : UI.label, SIZE.small, "left");
      }
    });
    scrollbar(ctx, 1006, 282, 430, list.length, vis, this.first);
    // The Categories list over the page.
    if (this.catOpen) {
      const l = this.catList();
      const x = 176, y = 236, w = 300, rh2 = 24;
      rect(ctx, x, y, w, l.length * rh2 + 10, "#1a1d20", UI.border, 1.5);
      l.forEach((s, i) => {
        const yy = y + 5 + i * rh2 + rh2 / 2;
        if (i === this.catIndex) rect(ctx, x + 4, yy - rh2 / 2 + 1, w - 8, rh2 - 2, UI.cyan);
        text(ctx, s, x + 10, yy, i === this.catIndex ? "#000" : UI.value, SIZE.label, "left");
      });
    }
    void line;
  }
  private drawInfo(ctx: Ctx) {
    const xm = this.xm;
    const st = xm.status();
    const s = this.app.sys;
    const failed = st === "FAILED";
    const sig = (which: number) => {
      if (failed) return "--------";
      if (st === "CHECK ANTENNA" || st === "NO SIGNAL" || st === "UPDATING") return st;
      if (st === "ACQUIRING") return xm.bootS < 6 ? "None" : "Weak";
      return which === 0 ? "Strong" : "Strong";
    };
    const pbox = (x: number, y: number, w: number, title: string, v: string, col: string = UI.cyan) => {
      box(ctx, x, y, w, 50, title);
      text(ctx, v, x + 18, y + 28, col, SIZE.body, "left", 500);
    };
    // [EST] made-up radio IDs.
    pbox(158, 102, 270, "Data Radio ID", failed ? "--------" : "C7J2X4");
    pbox(747, 102, 270, "Audio Radio ID", failed ? "--------" : "0K3VQ8L");
    const warn = (v: string) => (/^[A-Z ]+$/.test(v) && v.length > 4 ? UI.amber : UI.cyan);
    const d = sig(0), a = sig(1);
    pbox(158, 177, 270, "Data Signal Strength", d, warn(d));
    pbox(747, 177, 270, "Audio Signal Strength", a, warn(a));
    const cls = st === "ACTIVATION REQUIRED" ? "ACTIVATION REQUIRED" : failed ? "--------" : "Aviator Pro";
    pbox(158, 251, 860, "Service Class", cls, warn(cls));
    box(ctx, 158, 325, 860, 250, "Weather Products");
    const active = !failed && st !== "ACTIVATION REQUIRED";
    PRODUCTS.forEach((p, i) => {
      const col = Math.floor(i / 6), row = i % 6;
      const x = 178 + col * 219, y = 362 + row * 35;
      if (active) rect(ctx, x - 5, y - 5, 10, 10, "#69b65a");
      text(ctx, p, x + 12, y, active ? UI.cyan : UI.dim, SIZE.label, "left", 500);
    });
    void s;
  }
}
// The receiver's messages in the middle of the Weather Data Link (XM) page (PG p444 Table 8-5; p412:
// "Activation Required" in yellow): no receiver, no signal, no subscription, a subscription being
// detected, the first weather download after power-up.
export function drawXmWeatherStatus(ctx: Ctx, app: App, r: { x: number; y: number; w: number; h: number }) {
  const xm = app.sys.ext.xmRadio as XmRadio | undefined;
  if (!xm) return;
  const st = xm.status();
  let msg = "";
  if (st === "FAILED") msg = app.sys.power.avionics ? "WEATHER DATA LINK FAILED" : "";
  else if (st === "NO SIGNAL" || st === "CHECK ANTENNA") msg = "NO SIGNAL";
  else if (st === "ACTIVATION REQUIRED") msg = "ACTIVATION REQUIRED";
  else if (performance.now() < xm.detectingUntil) msg = "DETECTING ACTIVATION";
  else if (st === "ACQUIRING" || st === "UPDATING") msg = "WAITING FOR DATA...";
  if (!msg) return;
  const w = measure(ctx, msg, SIZE.body, 500) + 24;
  const cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  rect(ctx, cx - w / 2, cy - 16, w, 32, "#000");
  text(ctx, msg, cx, cy, UI.amber, SIZE.body, "center", 500);
}

const PRODUCTS = ["AIRMET", "Canada", "City Forecast", "Cloud Tops", "County Warnings", "Cyclone", "Echo Tops", "Freezing Levels", "Lightning", "METAR", "NEXRAD", "Radar Coverage", "Cell Movement", "SIGMET", "Surface Analysis", "TAF", "TFR", "Winds Aloft", "Icing/SLD", "Turbulence", "AIREPS", "PIREPS"];
