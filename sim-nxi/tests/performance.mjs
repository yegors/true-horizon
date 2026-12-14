// The DA40 NG's performance against its flight manual (AFM section 5), measured on the simulator
// core itself (simcore.wasm, no page): ISA, calm air, 1310 kg, over sea-level ground. A small
// pitch autopilot of our own flies each case through the servo inputs (altitude hold for level
// flight, speed on the elevator for climbs and glides), so the numbers are the aircraft's and
// not the GFC 700's. Prints Markdown tables (the performance page in sim-nxi/docs is made from them) and fails
// when a held figure is out of its tolerance.
//
//   node sim-nxi/tests/performance.mjs [simcore.wasm] [--before other.wasm] [--json out.json]
//
// The wasm defaults to the one build.py compiles (.build/simcore.wasm). With --before, a second
// core (an older build) is measured too and shown beside it.
import fs from "fs";
import path from "path";
import { fileURLToPath } from "url";

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const opt = (name) => {
  const i = args.indexOf(name);
  if (i < 0) return null;
  const v = args[i + 1];
  args.splice(i, 2);
  return v;
};
const beforePath = opt("--before");
const jsonPath = opt("--json");
const wasmPath = args[0] ?? path.join(here, "..", "..", ".build", "simcore.wasm");
const source = fs.readFileSync(path.join(here, "..", "core", "SimCore.cpp"), "utf8");
const enumNames = (e) =>
  source
    .match(new RegExp("enum " + e + " \\{([\\s\\S]*?)\\};"))[1]
    .replace(/\/\/.*/g, "")
    .split(",")
    .map((s) => s.trim())
    .filter(Boolean);
const C = Object.fromEntries(enumNames("Control").map((n, i) => [n, i]));
const S = Object.fromEntries(enumNames("State").map((n, i) => [n, i]));
const FT = 0.3048;

async function measure(file) {
  const { instance } = await WebAssembly.instantiate(fs.readFileSync(file), {});
  const x = instance.exports;
  x._initialize?.();
  let ctl, st;
  const views = () => {
    ctl = new Float32Array(x.memory.buffer, x.controls(), x.controlCount());
    st = new Float64Array(x.memory.buffer, x.state(), x.stateCount());
  };
  const get = (n) => st[S[n]];
  const set = (n, v) => (ctl[C[n]] = v);
  const step = (dt) => x.step(dt);

  // A fresh aircraft, level at `kias` (or on its wheels), full tanks, calm ISA air.
  function fresh(feet, kias, { ground = false, running = true, flaps = 0 } = {}) {
    x.init(2026.9);
    views();
    set("WWindKt", 0);
    set("WGusts", 0);
    set("CFlapSwitch", flaps);
    x.setFuel(14, 14, 0, 0);
    x.place(47.5, -122.3, feet, 0, kias, ground ? 1 : 0, running ? 1 : 0);
    views();
    set("CPowerLever", x.leverAfterPlace());
    set("CServos", ground ? 0 : 1);
    set("CServoBank", 0);
    set("CServoPitch", get("Pitch"));
  }
  // Our autopilot: the pitch servo from the altitude (hold) or the airspeed (speed on the elevator).
  function autopilot(mode, target, seed) {
    let integ = seed ?? get("Pitch");
    return (dt) => {
      let pitch;
      if (mode === "alt") {
        const vs = get("VerticalFpm"), wantVs = Math.max(-500, Math.min(500, (target - get("AltitudeFt")) * 1.5));
        integ += (wantVs - vs) * dt * 0.0006;
        pitch = integ + (wantVs - vs) * 0.004;
      } else {
        const e = get("Ias") - target;
        integ = Math.max(-15, Math.min(20, integ + e * dt * 0.06));
        pitch = integ + e * 0.5;
      }
      set("CServoPitch", Math.max(-15, Math.min(20, pitch)));
    };
  }
  // Level at a power setting: the true airspeed it settles at (the last 100 of 700 s).
  function level(feet, pct) {
    fresh(feet, pct > 70 ? 125 : 95);
    set("CPowerLever", pct / 100);
    const ap = autopilot("alt", feet), dt = 0.05, sum = { tas: 0, ias: 0, ff: 0, n: 0 };
    let stallWarning = false;
    for (let t = 0; t < 700; t += dt) {
      ap(dt);
      step(dt);
      stallWarning ||= get("StallWarning") > 0;
      if (t > 600) {
        sum.tas += get("Tas");
        sum.ias += get("Ias");
        sum.ff += get("FuelFlow");
        sum.n++;
      }
    }
    if (get("Crashed") || Math.abs(get("AltitudeFt") - feet) > 100) return { tas: NaN, stallWarning };
    return { tas: sum.tas / sum.n, ias: sum.ias / sum.n, ff: sum.ff / sum.n, stallWarning };
  }
  // Climbing at a speed: the rate through `feet` +- 250.
  function climb(feet, ias, pct, flaps) {
    fresh(Math.max(300, feet - 1200), ias, { flaps });
    set("CPowerLever", pct / 100);
    const ap = autopilot("ias", ias), dt = 0.05;
    let a = null;
    for (let t = 0; t < 1200; t += dt) {
      ap(dt);
      step(dt);
      const alt = get("AltitudeFt");
      if (!a && alt >= feet - 250) a = [t, alt];
      if (a && alt >= feet + 250) return { roc: ((alt - a[1]) / (t - a[0])) * 60 };
    }
    return { roc: NaN };
  }
  // Gliding at a speed (engine stopped, or at idle): the distance over the height lost through `feet` +- 500.
  function glide(ias, { running = false, feet = 6000 } = {}) {
    fresh(feet + 1500, ias, { running });
    set("CPowerLever", 0);
    const ap = autopilot("ias", ias), dt = 0.05;
    let a = null, dist = 0;
    for (let t = 0; t < 1500; t += dt) {
      ap(dt);
      step(dt);
      const alt = get("AltitudeFt");
      if (!a && alt <= feet + 500) a = [t, alt];
      if (a) dist += ((get("GroundSpeedKt") * 1852) / 3600) * dt;
      if (a && alt <= feet - 500) return { ld: dist / ((a[1] - alt) * FT), vs: ((alt - a[1]) / (t - a[0])) * 60, rpm: get("EngRpm") };
    }
    return { ld: NaN };
  }
  // Power off, slowing about 1 kt/s (banked, if asked): the indicated speed at the stall and at the warning.
  function stall(flaps, bank) {
    fresh(5000, 90, { flaps });
    set("CPowerLever", 0);
    set("CServoBank", bank);
    let pitch = get("Pitch"), warn = NaN;
    const dt = 0.02;
    for (let t = 0; t < 400; t += dt) {
      const before = get("Ias");
      step(dt);
      pitch = Math.max(-10, Math.min(30, pitch + ((get("Ias") - before) / dt + 1) * dt * 1.5));
      set("CServoPitch", pitch);
      if (Number.isNaN(warn) && get("StallWarning")) warn = get("Ias");
      if (get("Stalled")) return { stall: get("Ias"), warn };
    }
    return { stall: NaN, warn };
  }
  // Take-off, flaps T/O, MAX after 10 s on the brakes; rotate at 67 KIAS, climb at 72 to 50 ft.
  function takeoff(paFt = 0) {
    fresh(0, 0, { ground: true, flaps: 1 });
    if (paFt) {
      // Higher ground through a lower sea-level pressure and a colder day: the air of `paFt` ISA.
      set("WSeaLevelHpa", 1013.25 * Math.pow(1 - 2.25577e-5 * paFt * FT, 5.25588));
      set("WIsaDev", -0.0065 * paFt * FT);
      x.place(47.5, -122.3, 0, 0, 0, 1, 1);
      views();
    }
    set("CParkingBrake", 1);
    set("CPowerLever", 1);
    for (let i = 0; i < 200; i++) step(0.05);
    set("CParkingBrake", 0);
    const e0 = get("EastM"), n0 = get("NorthM"), dt = 0.02;
    let roll = NaN, ap = null, rotate = false;
    for (let t = 0; t < 120; t += dt) {
      if (!ap) {
        rotate ||= get("Ias") >= 67;
        set("CElevator", rotate ? 0.6 : 0);
      }
      step(dt);
      const dist = Math.hypot(get("EastM") - e0, get("NorthM") - n0);
      if (!ap && !get("OnGround")) {
        roll = dist;
        set("CElevator", 0);
        set("CServos", 1);
        set("CServoPitch", get("Pitch"));
        ap = autopilot("ias", 72, 8);
      }
      if (ap) {
        ap(dt);
        if (get("HeightFt") >= 50) return { roll, d50: dist };
      }
    }
    return { roll, d50: NaN };
  }
  // Landing from 50 ft at 77 KIAS, flaps LDG, idle; a flare from 70 ft, full brakes on the ground.
  function landing() {
    fresh(1000, 77, { flaps: 2 });
    set("CPowerLever", 0);
    const hold = autopilot("alt", 1000);
    for (let i = 0; i < 300; i++) {
      hold(0.05);
      step(0.05);
    }
    x.place(47.5, -122.3, 300, 0, 77, 0, 1);
    views();
    set("CServos", 1);
    set("CPowerLever", 0);
    const ap = autopilot("ias", 77), dt = 0.02;
    let e0 = NaN, n0 = NaN, air = NaN, flare = null, touchKt = NaN;
    for (let t = 0; t < 200; t += dt) {
      const h = get("HeightFt"), vs = get("VerticalFpm");
      if (Number.isNaN(air)) {
        if (h > 70 && flare === null) ap(dt);
        else {
          flare ??= ctl[C.CServoPitch];
          const wantVs = -Math.max(25, h * 9);
          flare += (wantVs - vs) * 0.003 * dt;
          set("CServoPitch", Math.max(-8, Math.min(12, flare + (wantVs - vs) * 0.008)));
        }
      }
      step(dt);
      if (Number.isNaN(e0) && get("HeightFt") <= 50) {
        e0 = get("EastM");
        n0 = get("NorthM");
      }
      const d = Number.isNaN(e0) ? 0 : Math.hypot(get("EastM") - e0, get("NorthM") - n0);
      if (Number.isNaN(air) && get("OnGround")) {
        air = d;
        touchKt = get("Ias");
        set("CServos", 0);
        set("CBrakeLeft", 1);
        set("CBrakeRight", 1);
      }
      if (!Number.isNaN(air) && get("GroundSpeedKt") < 0.5) return { air, roll: d - air, touchKt, crashed: get("Crashed") };
    }
    return { air, roll: NaN, touchKt, crashed: get("Crashed") };
  }

  return {
    level: LEVEL.map(([ft, p]) => level(ft, p)),
    climb: CLIMB.map(([ft, ias, pct, flaps]) => climb(ft, ias, pct, flaps)),
    glideSweep: SWEEP.map((v) => glide(v)),
    glideAlt: GLIDE_ALT.map((ft) => glide(88, { feet: ft })),
    idleGlide: [80, 88, 96].map((v) => glide(v, { running: true })),
    stall: STALL.map(([f, b]) => stall(f, b)),
    takeoff: TAKEOFF.map((ft) => takeoff(ft)),
    landing: landing(),
  };
}

// The cases, with the AFM's figures (DA 40 NG AFM Doc. 6.01.15-E, section 5; ISA, 1310 kg).
const LEVEL = [[2000, 92, 136], [2000, 45, 96], [4000, 92, 138], [4000, 75, 127], [4000, 60, 114], [4000, 45, 97], [8000, 75, 131], [8000, 60, 118],
  [12000, 92, 149], [12000, 45, 100], [16000, 92, 154], [16000, 60, 126], [16000, 50, 111]];
// [feet, KIAS, power %, flaps, AFM ft/min, held]. At 1000 ft the AFM figure is between its SL and 2000 ft rows.
const CLIMB = [[1000, 88, 92, 0, 648, 1], [4000, 88, 92, 0, 633, 1], [8000, 88, 92, 0, 609, 1], [12000, 88, 92, 0, 581, 1], [16000, 88, 92, 0, 561, 1],
  [1000, 72, 92, 1, 621, 1], [4000, 72, 92, 1, 597, 1], [10000, 72, 92, 1, 533, 1],
  [1000, 77, 100, 2, 382, 1], [4000, 77, 100, 2, 364, 0], [10000, 77, 100, 2, 315, 0]];
const SWEEP = [75, 80, 85, 88, 92, 96, 100, 110];
const GLIDE_ALT = [2000, 4000, 8000, 12000];
const STALL = [[0, 0, 66], [1, 0, 62], [2, 0, 60], [0, 30, 68], [0, 45, 74]];
const TAKEOFF = [0, 5000, 10000];
const TAKEOFF_AFM = { 0: [397, 590], 5000: [519, 745], 10000: [729, 1000] };

const after = await measure(wasmPath);
const before = beforePath ? await measure(beforePath) : null;
if (jsonPath) fs.writeFileSync(jsonPath, JSON.stringify({ after, before }, null, 1));

const fmt = (v, d = 0) => (v === undefined || v === null || Number.isNaN(v) ? "n/a" : v.toFixed(d));
const signed = (v, d = 1) => (Number.isNaN(v) ? "n/a" : (v >= 0 ? "+" : "") + v.toFixed(d));
const lines = [];
const failures = [];
const table = (title, head) => {
  lines.push("", `### ${title}`, "", `| ${head.join(" | ")} |`, `|${head.map(() => "---").join("|")}|`);
};
const row = (cells) => lines.push(`| ${cells.join(" | ")} |`);
const cols = (name) => (before ? ["Condition", "AFM", "Before", "Sim", name] : ["Condition", "AFM", "Sim", name]);
const put = (cond, afm, b, a, err) => row(before ? [cond, afm, b, a, err] : [cond, afm, a, err]);

table("Level flight, KTAS (AFM 5.3.11)", cols("Error, kt"));
LEVEL.forEach(([ft, p, afm], i) => {
  const a = after.level[i].tas, err = a - afm;
  const b = before ? (Number.isNaN(before.level[i].tas) ? "cannot hold level" : fmt(before.level[i].tas)) : "";
  put(`${p} %, ${ft} ft`, afm, b, fmt(a), signed(err));
  if (!(Math.abs(err) <= 3)) failures.push(`level ${p} % ${ft} ft: ${fmt(a, 1)} KTAS, AFM ${afm}`);
});
table("Climb, ft/min (AFM 5.3.8, 5.3.9, 5.3.14)", cols("Error"));
CLIMB.forEach(([ft, ias, pct, flaps, afm, held], i) => {
  const a = after.climb[i].roc, err = (a - afm) / afm;
  const what = ["cruise climb, flaps UP", "take-off climb, flaps T/O", "go-around, flaps LDG, MAX"][flaps];
  put(`${ias} KIAS ${what}, ${ft} ft${held ? "" : " (not held)"}`, afm, before ? fmt(before.climb[i].roc) : "", fmt(a), `${err >= 0 ? "+" : ""}${fmt(err * 100, 1)} %`);
  if (held && !(Math.abs(err) <= 0.1)) failures.push(`climb ${ias} KIAS flaps ${flaps} ${ft} ft: ${fmt(a)} ft/min, AFM ${afm}`);
});
// Best glide: the top of a parabola through the best sweep point and its neighbours.
const bestGlide = (sweep) => {
  const pts = SWEEP.map((v, i) => [v, sweep[i].ld]).filter(([, l]) => !Number.isNaN(l));
  let i = pts.reduce((m, p, j) => (p[1] > pts[m][1] ? j : m), 0);
  i = Math.min(Math.max(i, 1), pts.length - 2);
  const [[x0, y0], [x1, y1], [x2, y2]] = pts.slice(i - 1, i + 2);
  const d = (x0 - x1) * (x0 - x2) * (x1 - x2);
  const a = (x2 * (y1 - y0) + x1 * (y0 - y2) + x0 * (y2 - y1)) / d;
  const b = (x2 * x2 * (y0 - y1) + x1 * x1 * (y2 - y0) + x0 * x0 * (y1 - y2)) / d;
  return -b / (2 * a);
};
table("Glide, engine stopped, propeller windmilling, flaps UP (AFM 3.1.2, 5.3.15)", cols("Error"));
{
  const a = bestGlide(after.glideSweep);
  put("Best glide speed, KIAS (6000 ft)", 88, before ? fmt(bestGlide(before.glideSweep)) : "", fmt(a), signed(a - 88));
  if (!(Math.abs(a - 88) <= 3)) failures.push(`best glide ${fmt(a, 1)} KIAS, AFM 88`);
  GLIDE_ALT.forEach((ft, i) => {
    const l = after.glideAlt[i].ld, err = (l - 9.7) / 9.7;
    put(`Glide ratio at 88 KIAS, ${ft} ft`, "9.7", before ? fmt(before.glideAlt[i].ld, 1) : "", fmt(l, 1), `${err >= 0 ? "+" : ""}${fmt(err * 100, 1)} %`);
    if (!(Math.abs(err) <= 0.1)) failures.push(`glide ratio ${fmt(l, 2)} at ${ft} ft, AFM 9.7`);
  });
}
lines.push("", "Glide ratio against speed at 6000 ft" + (before ? " (before / sim)" : "") + ": " +
  SWEEP.map((v, i) => `${v} KIAS ${before ? fmt(before.glideSweep[i].ld, 2) + " / " : ""}${fmt(after.glideSweep[i].ld, 2)}`).join(", ") + ".");
lines.push("", "At idle with the engine running: " + [80, 88, 96].map((v, i) => `${v} KIAS ${fmt(after.idleGlide[i].ld, 1)}`).join(", ") +
  `. Windmilling RPM at 88 KIAS: ${fmt(after.glideAlt[0].rpm)}.`);
table("Stall, KIAS, power off (AFM 5.3.5)", cols("Error, kt"));
const flapName = ["UP", "T/O", "LDG"];
STALL.forEach(([f, bank, afm], i) => {
  const a = after.stall[i].stall;
  put(`Flaps ${flapName[f]}, ${bank} deg bank`, afm, before ? fmt(before.stall[i].stall, 1) : "", fmt(a, 1), signed(a - afm));
  if (!(Math.abs(a - afm) <= 2)) failures.push(`stall flaps ${flapName[f]} ${bank} deg: ${fmt(a, 1)} KIAS, AFM ${afm}`);
});
lines.push("", "Stall warning on at: " + STALL.map(([f, bank], i) => `flaps ${flapName[f]} ${bank} deg ${fmt(after.stall[i].warn)}`).join(", ") + " KIAS.");
table("Take-off and landing, m (AFM 5.3.7, 5.3.12; not held: they depend on the pilot)", cols("Error"));
const pct = (a, afm) => `${a >= afm ? "+" : ""}${fmt(((a - afm) / afm) * 100, 1)} %`;
TAKEOFF.forEach((ft, i) => {
  const [roll, d50] = TAKEOFF_AFM[ft], a = after.takeoff[i], b = before?.takeoff[i];
  put(`Take-off ground roll, ${ft} ft`, roll, b ? fmt(b.roll) : "", fmt(a.roll), pct(a.roll, roll));
  put(`Take-off over 50 ft, ${ft} ft`, d50, b ? fmt(b.d50) : "", fmt(a.d50), pct(a.d50, d50));
});
{
  const a = after.landing, b = before?.landing;
  put(`Landing, 50 ft to touchdown (touching down at ${fmt(a.touchKt)} KIAS), sea level`, 332, b ? fmt(b.air) : "", fmt(a.air), pct(a.air, 332));
  put("Landing ground roll, full braking, sea level", 318, b ? fmt(b.roll) : "", fmt(a.roll), pct(a.roll, 318));
}
table("Fuel flow, US gal/h (AFM 5.3.2)", ["Power", "AFM", "Sim"]);
const ffAfm = { 92: 8.3, 75: 6.6, 60: 5.1, 50: 4.4, 45: 4.0 };
const seen = new Set();
LEVEL.forEach(([, p], i) => {
  if (seen.has(p)) return;
  seen.add(p);
  row([`${p} %`, ffAfm[p], fmt(after.level[i].ff, 1)]);
});
console.log(lines.join("\n"));
console.log(failures.length ? `\n${failures.length} figure(s) out of tolerance:\n  ${failures.join("\n  ")}` : "\nEvery held figure is within its tolerance.");
process.exit(failures.length ? 1 : 0);
