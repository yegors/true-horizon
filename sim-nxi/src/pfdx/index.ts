// PFD instruments beyond the frame: SVT, alerters, windows, boot, transponder keys, reversionary.
import type { App } from "../app";
import type { GduEvent } from "../gdu/events";
import type { Ctx } from "../gdu/draw";
import { Svt } from "./svt/index";
import { installAlerter } from "./alerter";
import { installPower } from "./power";
import { installXpdr } from "./xpdr";
import { referencesWindow } from "./windows/tmr";
import { setupMenuWindow, applyBacklight } from "./windows/menu";

export function install(app: App) {
  const s = app.sys;
  const pfd = app.pfd;
  // Synthetic vision only where it is installed; without it the PFD is the plain blue-over-brown
  // unit (no SVT softkey, no flight path marker, the standard pitch scale).
  const hasSvt = s.equipment.svt;
  pfd.svt = hasSvt ? new Svt(app) : null;
  // The navigation status box's left field (turn advisories, the leg symbols) is the PFD's own.
  s.ext.pfdDrawsNavStatusLeft = true;
  installPower(app);
  installAlerter(app);
  installXpdr(app);
  s.ext.pfdWindows.tmr = () => referencesWindow(app);
  s.ext.pfdWindows.menu = () => setupMenuWindow(app);
  applyBacklight(app);

  // Marker beacon lamps: lit while the beacon's keying is on.
  app.afterStep.push(() => {
    const m = s.nav.marker;
    pfd.status.marker = s.power.on && m.kind && m.keyed ? m.kind : null;
  });

  // The engine strip in reversionary mode comes from the MFD's EIS.
  pfd.eisDraw = (ctx: Ctx, now: number) => app.mfd.eis?.draw(ctx, now, true);

  // Reversionary on the MFD: the same PFD format, on the MFD's own canvases (its own SVT), with
  // the MFD's bezel driving the PFD's softkeys and windows.
  const mfd = app.mfd;
  let mfdSvt: Svt | null = null;
  const drawScreen = mfd.drawScreen.bind(mfd);
  mfd.drawScreen = (ctx: Ctx, now: number) => {
    if (!mfd.reversionary || !s.power.mfdReady) return drawScreen(ctx, now);
    if (hasSvt) mfdSvt ??= new Svt(app, mfd);
    pfd.render(ctx, now, { gl: mfd.gl, svt: mfdSvt, reversionary: true });
  };
  const mfdEvent = mfd.event.bind(mfd);
  mfd.event = (ev: GduEvent) => {
    if (!mfd.reversionary || !s.power.mfdReady || !(s.power.mainBus ?? s.power.avionics) || mfd.failed) return mfdEvent(ev);
    return pfd.route(ev);
  };
}
