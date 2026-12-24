// The showcase page's stills: the panel's WebAssembly build flown without a browser, each
// picture saved as an 800 x 480 PNG. The scenes are the page's tour (index.html), so a picture
// shows what a visitor sees. web/build.py --refresh runs it.
//   node web/refresh/stills.js <panel.wasm> <region (region.py)> <airspace.bin or -> <out folder> <shot,shot,...> [approaches.bin]
// Shots: display director towers airspace engine valley pullup approach (the Seattle region);
// denali, canyon (each with its own region: region.py <store> <out> <south north west east>).
const fs = require("fs"), zlib = require("zlib"), path = require("path");
const TrueHorizon = require("../site/runtime.js");
const [wasmFile, regionFile, airspaceFile, outDir, wanted, approachFile] = process.argv.slice(2);
const W = 800, H = 480;
const ID = { live: 100, page: 101, tab: 102, booting: 103, director: 106, alertLevel: 112, bank: 113, pitch: 114,
  list: 115, profile: 116, menu: 117, gliding: 118, approach: 119, approachFeet: 120, missed: 122, lat: 130, lon: 131, feet: 132, heading: 133, speed: 134,
  power: 135, ground: 136, impact: 137, leg: 139, legLat: 140, legLon: 141 };
const code = c => c.charCodeAt(0);
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
const wrap180 = d => ((d + 540) % 360) - 180;

function png(rgba) {
  const raw = Buffer.alloc((W * 4 + 1) * H);
  for (let y = 0; y < H; y++) {
    raw[y * (W * 4 + 1)] = 0;
    for (let x = 0; x < W; x++) {
      const s = (y * W + x) * 4, d = y * (W * 4 + 1) + 1 + x * 4;
      raw[d] = rgba[s]; raw[d + 1] = rgba[s + 1]; raw[d + 2] = rgba[s + 2]; raw[d + 3] = 255;
    }
  }
  const chunk = (type, data) => {
    const len = Buffer.alloc(4), crc = Buffer.alloc(4), body = Buffer.concat([Buffer.from(type), data]);
    len.writeUInt32BE(data.length);
    crc.writeUInt32BE(zlib.crc32(body) >>> 0);
    return Buffer.concat([len, body, crc]);
  };
  const head = Buffer.alloc(13);
  head.writeUInt32BE(W, 0); head.writeUInt32BE(H, 4); head[8] = 8; head[9] = 6;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", head),
    chunk("IDAT", zlib.deflateSync(raw, { level: 9 })), chunk("IEND", Buffer.alloc(0))]);
}

async function boot() {
  const files = approachFile ? { "approach/approaches.bin": new Uint8Array(fs.readFileSync(approachFile)) } : {};
  const run = await TrueHorizon.start(fs.readFileSync(wasmFile), { files });
  const p = run.panel, memory = run.memory;
  const sim = { p, memory, now: 1000, vs: 0, speedRate: 0, lastFeet: null, lastSpeed: null };
  p.start(sim.now, 20 * 3600 + 14 * 60);
  const hand = run.hand;
  let region = fs.readFileSync(regionFile);
  if (region[0] === 0x1f) region = zlib.gunzipSync(region);
  console.log("region chunks", hand(region, p.regionBuffer, p.regionReady));
  if (airspaceFile !== "-") console.log("airspaces", hand(fs.readFileSync(airspaceFile), p.airspaceBuffer, p.airspaceReady));
  if (approachFile && p.approachOpen) console.log("approach airports", p.approachOpen());
  sim.text = run.text;
  sim.bearing = (lat, lon, [lat2, lon2]) => {
    const r = Math.PI / 180, y = Math.sin((lon2 - lon) * r) * Math.cos(lat2 * r);
    const x = Math.cos(lat * r) * Math.sin(lat2 * r) - Math.sin(lat * r) * Math.cos(lat2 * r) * Math.cos((lon2 - lon) * r);
    return (Math.atan2(y, x) / r + 360) % 360;
  };
  sim.pilot = (dt, want) => {
    const lat = p.get(ID.lat), lon = p.get(ID.lon), heading = p.get(ID.heading);
    const feet = p.get(ID.feet), speed = Math.max(50, p.get(ID.speed));
    let bank = p.get(ID.bank), pitch = p.get(ID.pitch);
    let wantBank = want.bank;
    const course = want.to ? sim.bearing(lat, lon, want.to) : want.heading;
    if (wantBank == null && course != null) wantBank = clamp(wrap180(course - heading) * 1.6, -25, 25);
    if (wantBank != null) bank += clamp(wantBank - bank, -14 * dt, 14 * dt);
    if (want.speed != null) {
      pitch = clamp(pitch + clamp((speed - want.speed) * .12 + sim.speedRate * .5, -3, 3) * dt, -12, 8);
    } else {
      let wantPitch = want.pitch;
      if (wantPitch == null) {
        const vs = want.alt != null ? clamp((want.alt - feet) * (want.vs ? 6 : 2.5) + (want.vs || 0), -1200, 900) : 0;
        const pathAngle = Math.atan(vs / (speed * 101.27)) * 180 / Math.PI;
        wantPitch = clamp(1.2 + pathAngle + (vs - sim.vs) * .004, -12, 15);
      }
      pitch += clamp(wantPitch - pitch, -5 * dt, 5 * dt);
    }
    p.set(ID.bank, bank);
    p.set(ID.pitch, pitch);
    if (want.power != null) p.set(ID.power, want.power);
  };
  // Runs `seconds` of flight at 30 frames a second; `want` is what the pilot holds, or a function of time.
  sim.fly = (seconds, want, until) => {
    const dt = 1 / 30;
    for (let t = 0; t < seconds; t += dt) {
      const feet = p.get(ID.feet), speed = p.get(ID.speed);
      if (sim.lastFeet != null) {
        sim.vs += ((feet - sim.lastFeet) / dt * 60 - sim.vs) * Math.min(1, dt * 3);
        sim.speedRate += ((speed - sim.lastSpeed) / dt - sim.speedRate) * Math.min(1, dt * 2);
      }
      sim.lastFeet = feet; sim.lastSpeed = speed;
      const w = typeof want === "function" ? want(t) : want;
      if (w) sim.pilot(dt, w);
      sim.now += 33;
      p.tick(sim.now);
      if (until && until(t)) return t;
    }
    return seconds;
  };
  sim.tap = (x, y) => { p.touch(0, x, y); sim.fly(.15, sim.hold); p.touch(2, x, y); sim.fly(.15, sim.hold); };
  // Moved, then a second and a half held level there: the panel knows the new place and altitude only
  // once its sensors have reported them (the static port's filter wants three samples), and a leg or the
  // director set before that would start from where it last showed the aircraft.
  sim.at = (lat, lon, feet, heading) => {
    p.origin(lat, lon, feet, heading, 0, 0);
    sim.lastFeet = sim.lastSpeed = null;
    sim.vs = 0;
    sim.fly(1.5, { heading, alt: feet });
  };
  sim.direct = ident => {
    const m = new Uint8Array(memory.buffer, p.identBuffer(), 8);
    m.fill(0);
    m.set(Buffer.from(ident).subarray(0, 7));
    p.directTo(0);
  };
  sim.cmd = (c, arg = 0) => p.command(code(c), arg);
  sim.save = name => {
    const rgba = new Uint8Array(memory.buffer, p.pixels(), W * H * 4);
    fs.writeFileSync(path.join(outDir, name + ".png"), png(rgba));
    console.log("saved", name, "page", p.get(ID.page), "alert", JSON.stringify(sim.text(0)), "feet", Math.round(p.get(ID.feet)),
      "kt", Math.round(p.get(ID.speed)), "hdg", Math.round(p.get(ID.heading)));
  };
  sim.fly(7);  // Power-on.
  return sim;
}

const KBFI = [47.5300, -122.3019];
// Boeing Field's runway 14R: its threshold, the final's true course, and a place on the final `nm` out.
const RW14R = [47.5385, -122.3098], FINAL = 150.3;
function onFinal(nm) {
  const r = Math.PI / 180;
  return [RW14R[0] - nm * Math.cos(FINAL * r) / 60, RW14R[1] - nm * Math.sin(FINAL * r) / 60 / Math.cos(RW14R[0] * r)];
}
const shots = {
  // The flight display on a leg, for the numbered picture.
  async display() {
    const s = await boot();
    s.at(47.455, -121.70, 2800, 118);
    s.direct("4W0");
    s.cmd("F");
    s.fly(26, { heading: 118, alt: 2800 });  // Long enough for the wind to be known: the picture shows its arrow.
    s.save("display");
  },
  async director() {
    const s = await boot();
    s.at(47.600, -122.375, 1400, 146);
    s.direct("KBFI");
    s.cmd("F");
    s.hold = { to: KBFI, alt: 1400 };
    s.cmd("T", 1);
    s.fly(.5, s.hold);
    s.tap(160, 22);  // The heading set, at the strip's left: its sheet.
    s.fly(.5, s.hold);
    s.tap(632, 140);  // Follow leg.
    s.fly(5, s.hold);
    s.save("director");
  },
  async towers() {
    const s = await boot();
    s.at(47.6035, -122.365, 700, 88);
    s.cmd("F");
    s.fly(9, { heading: 88, alt: 700 });
    s.save("obstacle");
  },
  async airspace() {
    const s = await boot();
    s.at(47.713, -122.08, 2500, 200);
    s.cmd("N");
    s.hold = { heading: 200, alt: 2500 };
    s.fly(9, s.hold);
    s.save("airspace");
    s.cmd("V", 1);
    s.fly(5, s.hold);
    s.save("shelves");
  },
  async engine() {
    const s = await boot();
    s.at(47.615, -122.255, 6500, 150);
    s.cmd("F");
    s.fly(1.5, { heading: 150, alt: 6500 });
    s.hold = { heading: 150, speed: 88, power: 0 };
    s.fly(1.5, s.hold);
    s.cmd("E");
    s.fly(4, s.hold);
    s.save("emergency");
    s.tap(540, 156);  // The first field.
    const glide = () => s.p.get(ID.leg) ? { to: [s.p.get(ID.legLat), s.p.get(ID.legLon)], speed: 88, power: 0 } : s.hold;
    s.fly(9, glide);
    s.save("gliding");
    s.cmd("N");
    s.fly(4, glide);
    s.save("glide");
  },
  async valley() {
    const s = await boot();
    s.at(47.455, -121.70, 2800, 118);
    s.cmd("N");
    s.fly(4, { heading: 118, alt: 2800 });
    s.cmd("V", 1);
    s.fly(5, { heading: 118, alt: 2800 });
    s.save("ridge");
  },
  async pullup() {
    const s = await boot();
    s.at(46.856, -121.824, 11000, 92);
    s.cmd("F");
    s.fly(44, { heading: 92, alt: 11000 }, () => s.text(0).includes("PULL UP"));
    s.fly(.8, { heading: 92, alt: 11000 });
    s.save("pullup");
  },
  // The approach into Boeing Field, as the tour flies it: the page, the final joined at the fix before
  // it, then (a cut, as in the tour) the last mile down to the minimums and the missed approach.
  async approach() {
    const s = await boot();
    const power = +(process.env.POWER || .12), log = !!process.env.LOG;
    const final = nm => { const [lat, lon] = onFinal(nm); return [lat, lon, 73 + nm * 318.4 - 15, FINAL]; };
    // Started well outside the final fix (4.8 NM): close to it, the panel adds a point to join at, behind.
    const START = +(process.env.FROM || 6.3);
    s.at(...onFinal(START), 1600, FINAL);
    s.cmd("F");
    s.hold = { heading: FINAL, alt: 1600 };
    s.fly(1.5, s.hold);
    s.cmd("R", 0);
    s.fly(2, s.hold);
    s.cmd("R", 5);
    s.cmd("R", 4);
    s.fly(2.5, s.hold);
    s.save("brief");
    s.cmd("R", 12);
    s.fly(2.5, s.hold);
    s.save("descent");
    s.tap(78, 446);  // Fly, at the foot of the rail.
    let said = "", clock = 0;
    const flown = () => {
      const to = s.p.get(ID.leg) ? [s.p.get(ID.legLat), s.p.get(ID.legLon)] : null, alt = s.p.get(ID.approachFeet);
      const up = s.p.get(ID.missed), down = !up && isFinite(alt) && alt < 1590;  // On the path, which descends 318 ft a mile.
      return { ...(to && !up ? { to } : { heading: FINAL }), alt: isFinite(alt) ? alt : 1600, vs: down ? -s.p.get(ID.speed) * 5.6 : 0, power: up ? 1 : down ? power : .55 };
    };
    const run = (seconds, name) => {
      for (let t = 0; t < seconds; t++, clock++) {
        s.fly(1, flown);
        const a = s.text(0);
        if (a !== said) { said = a; if (log) console.log(clock, "ALERT", JSON.stringify(a)); }
        if (log && clock % 3 === 0) console.log(clock, "ft", Math.round(s.p.get(ID.feet)), "want", Math.round(s.p.get(ID.approachFeet)), "kt", Math.round(s.p.get(ID.speed)),
          "hdg", Math.round(s.p.get(ID.heading)), "missed", s.p.get(ID.missed), "on", s.p.get(ID.approach), "fd", s.p.get(ID.director));
      }
      if (name) s.save(name);
    };
    run(13);
    // A cut: three miles out on the path, then (for the log) the last mile, as the tour's two steps. Put
    // straight on the last mile, 3.5 NM past the final fix, the panel would lead back to the fix.
    s.p.origin(...final(3), 0, -1.5);
    s.lastFeet = s.lastSpeed = null;
    run(2);
    s.cmd("T", 1);
    run(6, "final");
    if (!log) return;  // The rest is the tour's, flown here to check its timing.
    s.p.origin(...final(1.3), 0, -1.5);
    s.lastFeet = s.lastSpeed = null;
    run(2);
    s.cmd("T", 1);
    run(18);
    if (!s.p.get(ID.missed)) s.cmd("R", 3);
    run(8);
  },
  // The three bugs, each set on its own sheet: a speed to climb at, a heading to turn to, an altitude to climb to.
  // Saved as the sheets are met, then the display with all three set, turning and climbing to them.
  async bugs() {
    const s = await boot();
    const [lat, lon, feet, heading] = (process.env.START || "47.475,-121.775,2800,112").split(",").map(Number);
    s.at(lat, lon, feet, heading);
    s.direct("4W0");
    s.cmd("F");
    s.hold = { heading, alt: feet };
    s.fly(12, s.hold);
    s.tap(50, 42);  // SPD, at the head of its tape.
    s.fly(.6, s.hold);
    s.tap(275, 89);  // Current: the speed flown now.
    s.fly(.6, s.hold);
    s.tap(50, 42);
    s.fly(.6, s.hold);
    for (let i = 0; i < 12; i++) { s.tap(157, 255); s.fly(.1, s.hold); }  // -, a knot each.
    s.fly(.5, s.hold);
    s.save("set-speed");
    s.tap(50, 42);
    s.fly(.4, s.hold);
    s.tap(160, 22);  // HDG, at the strip's left.
    s.fly(.6, s.hold);
    s.tap(540, 140);  // Hold: the heading flown now.
    s.fly(.6, s.hold);
    s.tap(160, 22);
    s.fly(.6, s.hold);
    for (let i = 0; i < 10; i++) { s.tap(560, 88); s.fly(.1, s.hold); }  // +, a degree each.
    s.fly(.5, s.hold);
    s.save("set-heading");
    s.tap(160, 22);
    s.fly(.4, s.hold);
    s.tap(745, 42);  // ALT, at the head of its tape.
    s.fly(.6, s.hold);
    s.tap(525, 87);  // +1,000: set, and the sheet shuts.
    s.fly(.6, s.hold);
    s.tap(745, 42);
    s.fly(.8, s.hold);
    s.save("set-altitude");
    s.tap(745, 42);
    // The climb at the sheet's 500 ft/min, then the turn to the heading set.
    const climb = turn => () => ({ heading: heading + turn, alt: s.p.get(ID.feet) + 200 });
    s.fly(+(process.env.CLIMB || 12), climb(0));
    s.fly(+(process.env.ROLL || 1), climb(10));
    s.save("bugs");
  },
  // A right turn with the pod's gyro failed, on the panel's own; then with both failed, on GPS's turn alone.
  async gyros() {
    const s = await boot();
    const fault = (name, does) => {
      for (let i = 0; i < s.p.get(148); i++) if (s.text(150 + i) === name && s.text(250 + i) === does) return s.p.set(150 + i, 1);
      throw new Error(`the panel lists no fault "${name}: ${does}"`);
    };
    s.at(47.475, -121.80, 4200, 110);
    s.cmd("F");
    s.hold = { bank: 22, alt: 4200 };
    s.fly(6, s.hold);
    fault("Pod gyro", "Goes silent");
    s.fly(7, s.hold);  // PANEL ATT comes after 5 s.
    s.save("panel-att");
    fault("Panel gyro", "Goes silent");
    s.fly(4, s.hold);
    s.save("gps-turn");
  },
  // The pages behind the menu, as the panel draws them in the air: Settings' groups and the simulator's page.
  async pages() {
    const s = await boot();
    s.at(47.455, -121.70, 2800, 118);
    s.cmd("F");
    s.hold = { heading: 118, alt: 2800 };
    s.fly(6, s.hold);
    for (const [key, name] of [["2", "aircraft"], ["3", "systems"], ["5", "pod"], ["6", "blackbox"], ["0", "navdata"], ["9", "storage"], ["8", "phone"], ["7", "simulator"], ["U", "menu"]]) {
      s.cmd(key);
      s.fly(1.5, s.hold);
      s.save("page-" + name);
      if (key === "U") s.cmd("F");
    }
  },
  // The outside view toward Seattle's Class B from under its shelves: the walls standing, and the strip telling of it.
  async airview() {
    const s = await boot();
    const [lat, lon, feet, heading] = (process.env.AT || "47.36,-122.05,3500,300").split(",").map(Number);
    s.at(lat, lon, feet, heading);
    s.cmd("F");
    s.hold = { heading, alt: feet };
    for (let i = 0; i < +(process.env.FRAMES || 1); i++) {
      s.fly(+(process.env.FOR || 6), s.hold);
      s.save("airview" + (i ? "-" + i : ""));
    }
  },
  // Looking around: the pages a scene may open, for choosing what to show.
  async look() {
    const s = await boot();
    s.at(...onFinal(5.3), 1600, FINAL);
    s.cmd("F");
    s.hold = { heading: FINAL, alt: 1600 };
    s.fly(2, s.hold);
    s.cmd("R", 0);
    s.fly(1, s.hold);
    s.save("look-nearest");
    s.cmd("R", 1);
    s.fly(1, s.hold);
    s.save("look-airport");
    for (const [i, name] of ["brief", "legs", "profile", "minimums", "missed", "field"].entries()) {
      s.cmd("R", 10 + i);
      s.fly(1, s.hold);
      s.save("look-" + name);
    }
  },
  async denali() {
    const s = await boot();
    s.at(63.20, -150.80, 12500, 215);
    s.cmd("F");
    s.fly(6, { heading: 215, alt: 12500 });
    s.save("denali");
  },
  async canyon() {
    const s = await boot();
    s.at(36.10, -112.12, 4500, 60);
    s.cmd("F");
    s.fly(6, { heading: 60, alt: 4500 });
    s.save("canyon");
  },
};

(async () => {
  fs.mkdirSync(outDir, { recursive: true });
  for (const name of wanted.split(",")) await shots[name]();
})();
