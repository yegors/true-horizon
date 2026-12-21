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
  console.log(`smoke test passed: ${colours.size} colours after 300 frames`);
})().catch(e => fail(e.stack || e));
