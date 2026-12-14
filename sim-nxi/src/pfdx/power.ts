// Power and boot of the two displays.
//
// Electric master on: the essential bus powers the PFD, GIA1, the AHRS and the ADC. The key lights
// on the bezels and the audio panel come on for a lamp test, the PFD shows a splash for about 8 s,
// then the flight instruments with their flags: the tapes come up when the ADC finishes its test,
// the attitude and heading when the AHRS has aligned ("AHRS ALIGN: Keep Wings Level"), the GPS
// items when the receivers have a fix. Avionic master on: the MFD boots (8 s splash) and then shows
// the power-up database page (the pages module), which waits for ENT. With the MFD dark the PFD
// reverts and shows the engine strip. [EST: timings, typical of the NXi]
//
// At every power-up the V-speed bugs go off and back to their defaults and the minimums go off;
// the SVT softkeys and the other PFD options are kept.
import type { App } from "../app";

export const SPLASH_S = 8;

export function installPower(app: App) {
  const s = app.sys;
  let prevOn: boolean | null = null;
  let prevAv: boolean | null = null;
  let mfdS = 1000;
  let lampUntil = 0;

  const warm = () => s.sensors.poweredFor >= 999;
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    // The scenario says whether the avionics are already up (warm) or cold and dark.
    prevOn = prevAv = null;
    mfdS = warm() ? 1000 : 0;
    s.power.mfdReady = warm();
    s.power.pfdReady = warm();
    s.power.mfdPoweredS = mfdS;
    s.power.pfdPoweredS = s.sensors.poweredFor;
    app.pfd.poweredS = s.sensors.poweredFor;
  };

  app.updaters.unshift((dt) => {
    const on = !!s.power.on;
    const av = !!(s.power.mainBus ?? s.power.avionics); // the MFD's bus (cns)
    const now = performance.now();
    if (prevOn === false && on) {
      // Power-up: the resets and the lamp test.
      s.refs.powerUpReset();
      lampUntil = now + 1200;
      s.ext.gmaLampTestUntil = now + 2000;
      (s.ext.pfdPowerUp as (() => void) | undefined)?.();
      app.pfd.softkeys.home();
      app.pfd.closeWindow();
    }
    if (prevAv === false && av) {
      mfdS = 0;
      s.power.bootedAt = now;
      s.power.mfdReady = false;
      if (!lampUntil || now > lampUntil) lampUntil = now + 1200;
    }
    prevOn = on;
    prevAv = av;
    if (av) mfdS += dt;
    else {
      mfdS = 0;
      s.power.mfdReady = false;
    }
    if (av && mfdS >= SPLASH_S && !s.power.mfdReady) s.power.mfdReady = true;
    // The MFD draws its splash from performance.now() - bootedAt: keep that in step with sim time
    // (manual clock, pause, time acceleration).
    if (av && !s.power.mfdReady) s.power.bootedAt = now - mfdS * 1000;
    const pfdS = on ? s.sensors.poweredFor : 0;
    app.pfd.poweredS = pfdS;
    s.power.pfdPoweredS = pfdS;
    s.power.mfdPoweredS = mfdS;
    s.power.pfdReady = on && pfdS >= SPLASH_S;
    s.power.lampTest = now < lampUntil && on;
    // The MFD dark or failed: the PFD shows the engine strip (reversionary).
    app.pfd.autoReversion = on && (!av || app.mfd.failed || !s.power.mfdReady);
    if (typeof document !== "undefined") document.body.classList.toggle("nxi-lamptest", !!s.power.lampTest);
  });
}
