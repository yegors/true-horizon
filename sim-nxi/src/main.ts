// The page: loads the simulator core, the navigation database and the terrain, builds the bezels and
// the displays, and runs the frame loop. window.nxi is the scripting API (api.ts).
import { SimCore } from "./sim/core";
import { loadNavDb, inflate } from "./nav/navdb";
import { App } from "./app";
import { buildGdu, buildGma, GDU_W, GDU_H, GMA_W } from "./ui/bezel";
import { installGlobals, audioPanel, audioLights } from "./sys/globals";
import { Controls } from "./ui/controls";
import { installModules } from "./modules";
import { installApi } from "./api";
import { Instructor } from "./ui/instructor";
import { installTyping } from "./ui/typing";
import { scenarios } from "./scenarios";

const status = (t: string) => {
  const e = document.getElementById("loading-text");
  if (e) e.textContent = t;
};

async function fetchBytes(url: string): Promise<Uint8Array> {
  const r = await fetch(url);
  if (!r.ok) throw new Error(`${url}: ${r.status}`);
  return new Uint8Array(await r.arrayBuffer());
}

async function main() {
  status("Starting the simulator core…");
  await document.fonts.load("500 20px Roboto");
  const sim = await SimCore.load("simcore.wasm");
  status("Loading the navigation database…");
  const db = await loadNavDb("data/navdb-pnw.bin");
  status("Loading terrain…");
  try {
    const region = await inflate(await fetchBytes("data/terrain.bin"));
    if (!sim.loadRegion(region)) console.warn("terrain region refused");
  } catch (e) {
    console.warn("no terrain", e);
  }

  const app = new App(sim, db);
  // ?utc=2026-12-10T19:00:00Z fixes the session's clock. The date and hour drive the sun, the season's
  // temperature (and so performance) and the weather's age, so scripted A/B runs pin it to be repeatable.
  const utc = Date.parse(new URLSearchParams(location.search).get("utc") ?? "");
  if (Number.isFinite(utc)) app.startUtc = utc;
  // Layout: PFD, audio panel, MFD, side by side, scaled to the window.
  const panel = document.getElementById("panel")!;
  const gap = 18;
  const width = GDU_W * 2 + GMA_W + gap * 2;
  const height = GDU_H + 110;
  panel.style.width = `${width}px`;
  panel.style.height = `${height}px`;
  const pfdB = buildGdu(panel, 0, "PFD", (t, ev) => app.send(t === "BOTH" ? "BOTH" : t, ev));
  const gma = buildGma(panel, GDU_W + gap, (k) => audioPanel(app, k));
  const mfdB = buildGdu(panel, GDU_W + gap * 2 + GMA_W, "MFD", (t, ev) => app.send(t === "BOTH" ? "BOTH" : t, ev));
  app.mount(pfdB.screen, mfdB.screen);
  installGlobals(app);
  const controls = new Controls(app, panel, GDU_H + 8, width);
  installModules(app);
  const instructor = new Instructor(app, controls);
  installApi(app, controls, instructor);
  installTyping(app, pfdB.root, mfdB.root);

  // Fit the panel to the window; V cycles the view (both, PFD, MFD).
  let view = 0;
  const fit = () => {
    const stage = document.getElementById("stage")!;
    const sw = stage.clientWidth - (document.getElementById("instructor")!.hidden ? 0 : 380), sh = stage.clientHeight;
    let x0 = 0, w = width;
    if (view === 1) w = GDU_W;
    if (view === 2) {
      x0 = GDU_W + gap * 2 + GMA_W;
      w = GDU_W;
    }
    const scale = Math.min(sw / w, sh / height);
    panel.style.transform = `scale(${scale}) translate(${-x0}px, 0)`;
    panel.style.position = "absolute";
    panel.style.left = `${(sw - w * scale) / 2}px`;
    panel.style.top = `${(sh - height * scale) / 2}px`;
  };
  window.addEventListener("resize", fit);
  document.getElementById("btn-view")!.onclick = () => {
    view = (view + 1) % 3;
    fit();
  };
  (window as any).__fit = fit;
  (window as any).__setView = (v: number) => {
    view = v;
    fit();
  };
  fit();

  // Start where the URL says, or ready for take-off at Boeing Field.
  const params = new URLSearchParams(location.search);
  const start = scenarios[params.get("scenario") ?? ""] ?? scenarios["kbfi-runway"];
  start.apply(app, controls);

  document.getElementById("loading")!.classList.add("done");
  let last = performance.now();
  const loop = (now: number) => {
    const dt = (now - last) / 1000;
    last = now;
    if (!(window as any).__manualClock) {
      controls.poll(dt);
      app.frame(dt);
      app.draw(now);
      instructor.refresh();
    }
    // The audio panel's lamps follow its keys even with the clock stopped (scripted runs).
    const lights = audioLights(app);
    for (const [k, el] of gma.lights) el.classList.toggle("on", !!lights[k]);
    requestAnimationFrame(loop);
  };
  requestAnimationFrame(loop);
}

main().catch((e) => {
  console.error(e);
  const el = document.getElementById("loading-text");
  if (el) el.textContent = "The simulator could not start: " + (e?.message ?? e);
});
