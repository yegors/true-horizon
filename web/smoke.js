// A smoke test of the built pages (.build/web): the program loads through runtime.js with every WASI
// call it imports answered, takes the showcase's terrain, and draws frames that are not blank.
//   node web/smoke.js [.build/web]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const site = path.resolve(process.argv[2] || path.join(__dirname, "..", ".build", "web"));
const TrueHorizon = require(path.join(site, "runtime.js"));

function fail(why) {
  console.error("SMOKE FAILED: " + why);
  process.exit(1);
}

// A stray closing tag in a gallery can end the shared wrapper for every section below it.
function checkLayout(html) {
  const main = html.match(/<main\b[^>]*>[\s\S]*?<\/main>/i);
  if (!main) fail("index.html is missing the main content");
  const stack = [];
  const markup = main[0].replace(/<!--[\s\S]*?-->/g, "");
  for (const [, close, tag] of markup.matchAll(/<(\/?)(main|section|article|div|table|details)\b[^>]*>/gi)) {
    const name = tag.toLowerCase();
    if (!close) stack.push(name);
    else if (stack.pop() !== name) fail("index.html has a misplaced </" + name + "> in main");
  }
  if (stack.length) fail("index.html has an unclosed <" + stack.pop() + "> in main");
}

(async () => {
  for (const page of ["index.html", "bench/index.html"]) {
    const html = fs.readFileSync(path.join(site, page), "utf8");
    if (page === "index.html") checkLayout(html);
    if (!html.includes("runtime.js")) fail(`${page} does not load runtime.js`);
  }
  const run = await TrueHorizon.start(fs.readFileSync(path.join(site, "panel.wasm")));
  if (run.missing.length) fail("runtime.js does not provide WASI " + run.missing.join(", "));
  const { panel } = run;
  let now = 1000;
  panel.start(now, 12 * 3600);
  const terrain = path.join(site, "terrain.txt");
  if (fs.existsSync(terrain)) {
    const region = zlib.gunzipSync(Buffer.from(fs.readFileSync(terrain, "utf8"), "base64"));
    const chunks = run.hand(region, panel.regionBuffer, panel.regionReady);
    if (chunks <= 0) fail("the program did not take the terrain region");
    console.log(`terrain region: ${chunks} chunks`);
  }
  for (let i = 0; i < 300; i++) panel.tick((now += 33));
  const rgba = run.pixels(), colours = new Set();
  for (let i = 0; i < rgba.length; i += 4) colours.add((rgba[i] << 16) | (rgba[i + 1] << 8) | rgba[i + 2]);
  if (colours.size < 50) fail(`the frame has ${colours.size} colours: blank?`);
  // The Faults tab is built from the panel's own list: every fault has a name, what it does and a group.
  const text = at => {
    const m = new Uint8Array(run.memory.buffer);
    let end = at;
    while (m[end]) end++;
    return Buffer.from(m.subarray(at, end)).toString();
  };
  const faults = panel.get(148), groups = panel.get(149), seen = new Set();
  if (faults < 9 || groups < 1) fail(`the panel lists ${faults} faults in ${groups} groups`);
  for (let g = 0; g < groups; g++) if (!text(panel.text(350 + g))) fail(`fault group ${g} has no name`);
  for (let i = 0; i < faults; i++) {
    const group = panel.get(250 + i);
    if (!text(panel.text(150 + i)) || !text(panel.text(250 + i))) fail(`fault ${i} has no name`);
    if (!(group >= 0 && group < groups)) fail(`fault ${i} is in group ${group}`);
    seen.add(group);
    const normal = panel.get(350 + i);
    panel.set(150 + i, normal ? 0 : 1);
    if (panel.get(150 + i) === normal) fail(`fault ${i} was not set`);
    panel.set(150 + i, normal);
    if (panel.get(150 + i) !== normal) fail(`fault ${i} was not put back`);
  }
  if (seen.size !== groups) fail("a fault group is empty");
  // The Faults tab's keys to the panel's own pages (WebPanel.cpp): the simulator's page with a group's tab
  // open, and the group's sensor in Settings, Systems, or the Sensor pod page for the pod's.
  const PAGE = 101, TAB = 102, SIMULATOR = 7, SETTINGS = 1, SYSTEMS = 2, POD = 4, code = c => c.charCodeAt(0);
  for (let g = 0; g < groups; g++) {
    panel.command(code("z"), g);
    if (panel.get(PAGE) !== SIMULATOR || panel.get(460) !== g) fail(`the simulator's page did not open at group ${g}`);
    const row = panel.get(450 + g);
    panel.command(code("y"), row);
    if (panel.get(PAGE) !== SETTINGS || panel.get(TAB) !== (row < 0 ? POD : SYSTEMS)) fail(`group ${g} has no page for its sensor`);
    panel.tick((now += 33));
  }
  panel.command(code("z"), groups);  // A group that is not there: the page opens, its tab stays.
  if (panel.get(460) !== groups - 1) fail("a group past the last was taken");
  panel.command(code("F"), 0);
  console.log(`smoke test passed: ${colours.size} colours after 300 frames, ${faults} faults in ${groups} groups`);
})().catch(e => fail(e.stack || e));
