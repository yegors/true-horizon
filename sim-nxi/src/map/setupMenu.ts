// The Map Settings window (MENU > Map Settings, PG p132-149, Fig 5-8): a Group field (Map, Weather,
// Traffic, Aviation, Airspace, Airways, Land, VSD) and the group's rows, each an On/Off field and/or a
// range, time or choice field. It opens with the cursor on the Group field; ENT there goes to the
// group's first field. The large FMS knob moves between fields; the small knob:
//   - On/Off and other fields drawn between arrows: steps the value (clockwise On, anticlockwise Off,
//     PG p180), the arrows green where a value lies that way;
//   - the group, orientation, range and other choice fields: shows the list of choices, the knob moves
//     in it, ENT selects (PG p140 steps 6-8);
//   - times (look-forward, time out, fuel reserve): entered digit by digit (PG p135 step 9).
// ENT accepts and moves the cursor to the next field (PG p145 step 7); CLR closes a list or undoes an
// entry; the FMS knob push closes the window. Window at x 725-1010, y 60-735.
import type { App } from "../app";
import type { GduEvent } from "../gdu/events";
import { COL, Ctx, SIZE, line, poly, rect, roundRect, text } from "../gdu/draw";
import { MapSettings, rangeParts } from "../sys/settings";
import { NumberEdit } from "../pages/fields";
import { scrollFirst, scrollbar } from "../pages/ui";
import { GROUP_ITEMS, GROUP_ORDER, setupOf, rangeChoices } from "./setup";
import { HAZ } from "../hazards/config";

interface Field {
  // The values the field can take (shown in its list, or stepped through), and which one it has.
  choices(): string[];
  index(): number;
  set(i: number): void;
  // Drawn between arrows: the small knob steps the value instead of showing a list.
  arrows?: boolean;
  // A time entered digit by digit: digits, the value as the digits, and the value from them.
  time?: { width: number; get(): number; set(v: number): void; fmt(v: number): string };
}

function fmtRange(nm: number): string {
  return rangeParts(nm).join("");
}

export class MapSetupWindow {
  open = false;
  group = 0;
  cursor = 0; // 0 = the Group field, then the fields of the rows
  // The open choice list: its field and highlighted entry.
  list: { field: Field | "group"; index: number; first: number } | null = null;
  // A time being entered.
  edit: NumberEdit | null = null;
  constructor(private app: App) {}

  show() {
    this.open = true;
    this.cursor = 0;
    this.list = null;
    this.edit = null;
  }
  close() {
    this.open = false;
    this.list = null;
    this.edit = null;
    this.app.sys.settings.save();
  }

  private m(): MapSettings {
    return this.app.sys.settings.mfdMap;
  }

  // Each row: label plus one or two fields.
  rows(): { label: string; fields: Field[]; indent?: boolean }[] {
    const m = this.m();
    const st = setupOf(m);
    const onOff = (get: () => boolean, set: (v: boolean) => void): Field => ({ choices: () => ["Off", "On"], index: () => (get() ? 1 : 0), set: (i) => set(i === 1), arrows: true });
    const pick = <T>(values: readonly T[], labels: (v: T) => string, get: () => T, set: (v: T) => void, arrows = false): Field => ({
      choices: () => values.map(labels),
      index: () => Math.max(0, values.indexOf(get())),
      set: (i) => set(values[i]),
      arrows,
    });
    const rangeOf = (get: () => number, set: (v: number) => void, max: number, min = 0.5): Field => {
      const ch = rangeChoices(max, min);
      return {
        choices: () => ch.map(fmtRange),
        index: () => {
          const i = ch.findIndex((r) => r >= get() - 1e-6);
          return i < 0 ? ch.length - 1 : i;
        },
        set: (i) => set(ch[i]),
      };
    };
    const rangeF = (key: string, max: number, min = 0.5): Field => rangeOf(() => st.range[key], (v) => (st.range[key] = v), max, min);
    const minutes = (get: () => number, set: (v: number) => void, width: number): Field => ({
      choices: () => [`${get()}min`],
      index: () => 0,
      set: () => {},
      time: { width, get, set: (v) => set(Math.min(10 ** width - 1, v)), fmt: (v) => `${v}min` },
    });
    const g = GROUP_ORDER[this.group];
    if (g === "Map") {
      const orient = ["NORTH UP", "TRACK UP", "HDG UP"] as const;
      const orientLabel = { "NORTH UP": "North up", "TRACK UP": "Track up", "HDG UP": "HDG up" } as const;
      const tvTimes = [30, 60, 120, 300, 600, 1200] as const;
      const tvLabel = (s: number) => (s < 120 ? `${s} sec` : `${s / 60} min`);
      const az = ["MFD", "PFD", "ALL"] as const;
      const azTarget = () => (m.autoZoom === "OFF" ? ((m as any).autoZoomTarget ?? "ALL") : m.autoZoom) as (typeof az)[number];
      return [
        { label: "Orientation", fields: [pick(orient, (o) => orientLabel[o], () => m.orientation, (v) => (m.orientation = v))] },
        {
          label: "North Up Above",
          fields: [
            onOff(() => m.autoNorthUpAboveNm !== null, (v) => (m.autoNorthUpAboveNm = v ? st.range.northUpAbove : null)),
            rangeOf(() => st.range.northUpAbove, (v) => {
              st.range.northUpAbove = v;
              if (m.autoNorthUpAboveNm !== null) m.autoNorthUpAboveNm = v;
            }, 1000, 1),
          ],
        },
        {
          label: "Terrain Display",
          fields: [
            pick(["Off", "Topo"] as const, (v) => v, () => (m.topo || m.terrain === "REL" ? "Topo" : "Off"), (v) => {
              m.topo = v === "Topo";
              m.terrain = m.topo ? "TOPO" : "OFF";
            }, true),
            rangeOf(() => m.topoRangeNm, (v) => (m.topoRangeNm = v), 1000, 1),
          ],
        },
        { label: "Topo Scale", fields: [onOff(() => m.topoScale, (v) => (m.topoScale = v))] },
        { label: "Obstacle Data", fields: [onOff(() => st.on.obstacle, (v) => (st.on.obstacle = v)), rangeF("obstacle", 50, 0.5)] },
        {
          label: "Auto Zoom",
          fields: [
            onOff(() => m.autoZoom !== "OFF", (v) => (m.autoZoom = v ? azTarget() : "OFF")),
            pick(az, (v) => ({ MFD: "MFD", PFD: "PFD", ALL: "All" })[v], azTarget, (v) => {
              (m as any).autoZoomTarget = v;
              if (m.autoZoom !== "OFF") m.autoZoom = v;
            }),
          ],
        },
        { label: "Max Look FWD", indent: true, fields: [minutes(() => st.autoZoomMaxMin, (v) => (st.autoZoomMaxMin = v), 3)] },
        { label: "Min Look FWD", indent: true, fields: [minutes(() => st.autoZoomMinMin, (v) => (st.autoZoomMinMin = v), 2)] },
        { label: "Time Out", indent: true, fields: [minutes(() => st.autoZoomTimeoutMin, (v) => (st.autoZoomTimeoutMin = v), 2)] },
        {
          label: "Track Vector",
          fields: [onOff(() => m.trackVector, (v) => (m.trackVector = v)), pick(tvTimes, tvLabel, () => m.trackVectorSeconds as (typeof tvTimes)[number], (v) => (m.trackVectorSeconds = v))],
        },
        { label: "Select ALT Arc", fields: [onOff(() => m.selAltArc, (v) => (m.selAltArc = v))] },
        { label: "Wind Vector", fields: [onOff(() => m.windVector, (v) => (m.windVector = v))] },
        {
          label: "Fuel Range (RSV)",
          fields: [
            onOff(() => m.fuelRing, (v) => (m.fuelRing = v)),
            {
              choices: () => [fmtHm(m.fuelReserveMin)],
              index: () => 0,
              set: () => {},
              // H+MM as three digits.
              time: { width: 3, get: () => Math.floor(m.fuelReserveMin / 60) * 100 + (m.fuelReserveMin % 60), set: (v) => (m.fuelReserveMin = Math.floor(v / 100) * 60 + Math.min(59, v % 100)), fmt: (v) => fmtHm(Math.floor(v / 100) * 60 + Math.min(59, v % 100)) },
            },
          ],
        },
        { label: "Field of View", fields: [onOff(() => m.fieldOfView, (v) => (m.fieldOfView = v))] },
      ];
    }
    if (g === "Traffic") {
      return [
        { label: "Traffic", fields: [onOff(() => m.traffic, (v) => (m.traffic = v)), rangeF("traffic", 250, 1)] },
        // All Traffic, TA/PA, TA Only (PG p336; the ADS-B traffic has Proximity Advisories).
        { label: "Traffic Mode", fields: [pick(["ALL", "TA/PA", "TA ONLY"] as const, (v) => ({ ALL: "All Traffic", "TA/PA": "TA/PA", "TA ONLY": "TA Only" })[v], () => st.trafficMode, (v) => (st.trafficMode = v))] },
        { label: "Traffic Labels", fields: [onOff(() => st.on.trafficLabels, (v) => (st.on.trafficLabels = v)), rangeF("trafficLabels", 250, 1)] },
      ];
    }
    if (g === "Weather") {
      const rows: { label: string; fields: Field[]; indent?: boolean }[] = [];
      for (const it of GROUP_ITEMS.Weather) {
        if (it.key === "stormscope" && !HAZ.stormscope) continue; // not fitted: no row
        const f: Field[] = [];
        if (it.key === "wxNexrad") f.push(onOff(() => m.nexrad, (v) => (m.nexrad = v)));
        else if (it.key === "wxLightning") f.push(onOff(() => m.lightning, (v) => (m.lightning = v)));
        else if (it.key === "wxMetar") f.push(onOff(() => m.metar, (v) => (m.metar = v)));
        else f.push(onOff(() => st.on[it.key], (v) => (st.on[it.key] = v)));
        if (it.range) f.push(rangeF(it.key, it.range.max, 1));
        rows.push({ label: it.label, fields: f });
      }
      rows.push({ label: "NEXRAD Region", fields: [pick(["US", "CNDA"] as const, (v) => v, () => st.nexradRegion, (v) => (st.nexradRegion = v))] });
      return rows;
    }
    // Aviation, Airspace, Airways, Land, VSD: from the item table.
    return GROUP_ITEMS[g].map((it) => {
      const f: Field[] = [];
      if (it.onOff) f.push(onOff(() => st.on[it.key], (v) => (st.on[it.key] = v)));
      if (it.range) f.push(rangeF(it.key, it.range.max, it.range.def < 1 ? Math.min(it.range.def, 0.5) : 1));
      return { label: it.label, fields: f };
    });
  }

  private flat() {
    const out: Field[] = [];
    for (const r of this.rows()) for (const f of r.fields) out.push(f);
    return out;
  }
  private field(): Field | null {
    return this.cursor === 0 ? null : this.flat()[this.cursor - 1] ?? null;
  }
  private moveOn() {
    this.cursor = Math.min(this.flat().length, this.cursor + 1);
  }
  private listChoices(): string[] {
    if (!this.list) return [];
    return this.list.field === "group" ? GROUP_ORDER : this.list.field.choices();
  }

  handle(ev: GduEvent): boolean {
    if (!this.open) return false;
    const save = () => this.app.sys.settings.save();
    // A choice list: either knob moves in it, ENT selects and moves on, CLR closes it.
    if (this.list) {
      const L = this.list;
      if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
        L.index = Math.max(0, Math.min(this.listChoices().length - 1, L.index + Math.sign(ev.delta)));
        return true;
      }
      if (ev.kind === "key" && ev.key === "ENT") {
        this.list = null;
        if (L.field === "group") {
          if (L.index !== this.group) this.group = L.index;
          this.cursor = Math.min(1, this.flat().length);
        } else {
          L.field.set(L.index);
          save();
          this.moveOn();
        }
        return true;
      }
      if (ev.kind === "key" && ev.key === "CLR") {
        this.list = null;
        return true;
      }
      if (ev.kind === "key" && ev.key === "FMS_PUSH") {
        this.close();
        return true;
      }
      return ev.kind === "knob" ? false : true;
    }
    // A time being entered.
    if (this.edit) {
      const e = this.edit;
      const f = this.field();
      if (ev.kind === "knob" && ev.knob === "FMS_INNER") {
        e.digits![e.pos] = (e.digits![e.pos] + Math.sign(ev.delta) + 10) % 10;
        return true;
      }
      if (ev.kind === "knob" && ev.knob === "FMS_OUTER") {
        e.pos = Math.max(0, Math.min(e.digits!.length - 1, e.pos + Math.sign(ev.delta)));
        return true;
      }
      if (ev.kind === "key" && ev.key === "ENT") {
        f?.time?.set(e.value());
        this.edit = null;
        save();
        this.moveOn();
        return true;
      }
      if (ev.kind === "key" && ev.key === "CLR") {
        this.edit = null;
        return true;
      }
      if (ev.kind === "key" && ev.key === "FMS_PUSH") {
        this.close();
        return true;
      }
      return ev.kind === "knob" ? false : true;
    }
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        const n = this.flat().length;
        this.cursor = Math.max(0, Math.min(n, this.cursor + Math.sign(ev.delta)));
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        if (this.cursor === 0) {
          this.list = { field: "group", index: this.group, first: 0 };
          return true;
        }
        const f = this.field();
        if (!f) return true;
        if (f.time) {
          this.edit = new NumberEdit(f.time.width);
          this.edit.start(f.time.get());
        } else if (f.arrows) {
          const i = f.index(), j = Math.max(0, Math.min(f.choices().length - 1, i + Math.sign(ev.delta)));
          if (j !== i) {
            f.set(j);
            save();
          }
        } else this.list = { field: f, index: f.index(), first: 0 };
        return true;
      }
      return false;
    }
    if (ev.key === "ENT") {
      // On the Group field ENT goes to the group's first field (PG p132 step 3, p145 step 4).
      this.moveOn();
      return true;
    }
    if (ev.key === "FMS_PUSH" || ev.key === "CLR" || ev.key === "MENU") {
      this.close();
      return true;
    }
    return false;
  }

  draw(ctx: Ctx, now: number) {
    if (!this.open) return;
    const x = 725, y = 60, w = 287;
    const rows = this.rows();
    const rowH = 19;
    const h = Math.min(675, 96 + rows.length * rowH + 30);
    roundRect(ctx, x, y, w, h, 6, "rgba(28,32,38,0.97)", "#8f9aa6", 2);
    text(ctx, "Map Settings", x + w / 2, y + 14, "#fff", SIZE.small, "center", 500);
    // Group box.
    roundRect(ctx, x + 8, y + 30, w - 16, 36, 4, "#000", "#6f7a86", 1);
    text(ctx, "Group", x + 16, y + 38, "#fff", 11, "left", 500);
    const gname = GROUP_ORDER[this.group];
    const sel0 = this.cursor === 0;
    if (sel0) rect(ctx, x + 14, y + 47, 70, 17, COL.cyan);
    text(ctx, gname, x + 18, y + 56, sel0 ? "#000" : COL.cyan, SIZE.small, "left", 500);
    // Rows.
    roundRect(ctx, x + 8, y + 72, w - 16, rows.length * rowH + 10, 4, "#000", "#6f7a86", 1);
    let k = 1;
    let listAt: { x: number; y: number } | null = this.list?.field === "group" ? { x: x + 14, y: y + 66 } : null;
    rows.forEach((r, i) => {
      const ry = y + 86 + i * rowH;
      text(ctx, r.label, x + (r.indent ? 28 : 16), ry, "#fff", 12, "left", 500);
      // Fields right-aligned: the last one at the right edge, an On/Off before it.
      const n = r.fields.length;
      r.fields.forEach((f, j) => {
        const sel = this.cursor === k;
        k++;
        const right = n === 2 && j === 0 ? x + w - 82 : x + w - 18;
        const editing = sel && this.edit && f.time;
        const v = editing ? this.edit!.text() : f.choices()[f.index()] ?? "";
        const tw = v.length * 7.2 + 6;
        const fx = right - tw;
        if (sel && !editing) rect(ctx, fx - 2, ry - 8, tw + 4, 16, COL.cyan);
        if (editing) {
          // The digits, the one under the cursor inverse.
          const e = this.edit!;
          const unit = f.time!.width === 3 && r.label.startsWith("Fuel") ? "" : "min";
          let cx = right - (unit ? 22 : 0) - e.digits!.length * 8;
          e.digits!.forEach((d, di) => {
            if (di === e.pos) rect(ctx, cx - 1, ry - 8, 9, 16, COL.cyan);
            text(ctx, String(d), cx + 4, ry, di === e.pos ? "#000" : COL.cyan, 13, "center", 500);
            cx += 8;
          });
          if (unit) text(ctx, unit, right, ry, COL.cyan, 13, "right", 500);
        } else {
          const isRange = /NM$|FT$/.test(v) && /\d/.test(v);
          if (isRange) {
            const unit = v.slice(-2), num = v.slice(0, -2);
            text(ctx, num, right - 15, ry, sel ? "#000" : COL.cyan, 13, "right", 500);
            text(ctx, unit, right, ry + 2, sel ? "#000" : COL.cyan, 9, "right", 500);
          } else text(ctx, v, right, ry, sel ? "#000" : COL.cyan, 13, "right", 500);
        }
        if (f.arrows) {
          // Green toward a value the small knob can reach, grey at the end (Fig 5-8).
          const i0 = f.index(), nC = f.choices().length;
          const lx = fx - 9, rx = right + 7;
          poly(ctx, [lx + 3, ry - 5, lx + 3, ry + 5, lx - 3, ry], i0 > 0 ? COL.green : "#5a6064");
          poly(ctx, [rx - 3, ry - 5, rx - 3, ry + 5, rx + 3, ry], i0 < nC - 1 ? COL.green : "#5a6064");
        }
        if (this.list && this.list.field !== "group" && sel) listAt = { x: Math.min(fx - 4, x + w - 120), y: ry + 10 };
      });
    });
    line(ctx, x + 8, y + h - 24, x + w - 8, y + h - 24, "#56606a", 1);
    text(ctx, "Press FMS Knob To Return", x + w / 2, y + h - 12, "#fff", 12, "center", 500);
    if (this.list && listAt) this.drawList(ctx, listAt as { x: number; y: number });
    void now;
  }
  // The pop-up list of a field's choices, below the field.
  private drawList(ctx: Ctx, at: { x: number; y: number }) {
    const L = this.list!;
    const ch = this.listChoices();
    const rows = Math.min(10, ch.length), rh = 18;
    const lw = Math.max(70, ...ch.map((c) => c.length * 7.4 + 24));
    const lx = Math.min(at.x, 1010 - lw), lh = rows * rh + 8;
    const ly = Math.min(at.y, 735 - lh);
    roundRect(ctx, lx, ly, lw, lh, 4, "#0d1012", "#dfe4e6", 1.5);
    L.first = scrollFirst(L.index, ch.length, rows, L.first);
    ch.slice(L.first, L.first + rows).forEach((c, k) => {
      const i = L.first + k;
      const yy = ly + 4 + k * rh + rh / 2;
      if (i === L.index) rect(ctx, lx + 3, yy - rh / 2 + 1, lw - 12, rh - 1, COL.cyan);
      text(ctx, c, lx + 8, yy, i === L.index ? "#000" : COL.cyan, 13, "left", 500);
    });
    scrollbar(ctx, lx + lw - 7, ly + 4, rows * rh, ch.length, rows, L.first);
  }
}

function fmtHm(min: number): string {
  return `${Math.floor(min / 60)}+${String(min % 60).padStart(2, "0")}`;
}
