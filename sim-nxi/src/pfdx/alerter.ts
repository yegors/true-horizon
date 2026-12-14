// The PFD's own alerting, run every frame after the simulator steps: the altitude alerter, the
// minimums (BARO / TEMP COMP), LOW ALT, the baro transition alert, GPS LOI / GPS INTEG OK, the
// unusual-attitude declutter, and the GPS -> LOC CDI switch. The results go to pfd.status.
import type { App } from "../app";
import { COL } from "../gdu/draw";

// TEMP COMP: the minimums corrected for a cold airport (ICAO's correction over the height above
// the airport, with the airport's deviation from ISA).
export function tempCompensated(mdaFt: number, airportElevFt: number, tempC: number): number {
  const h = mdaFt - airportElevFt;
  if (h <= 0) return mdaFt;
  const isaAtAirport = 15 - 0.00198 * airportElevFt;
  const dev = isaAtAirport - tempC;
  if (dev <= 0) return mdaFt; // only cold temperatures are corrected
  const corr = (h * dev) / (273 + tempC - 0.5 * 0.00198 * (h + airportElevFt));
  return Math.floor(mdaFt + corr);
}

export function installAlerter(app: App) {
  const s = app.sys;
  const pfd = app.pfd;
  const st = pfd.status;
  // Altitude alerter.
  let lastSel = NaN;
  let alertState: "none" | "within1000" | "within200" | "captured" | "deviation" = "none";
  let flashUntil = 0; // sim seconds
  // Minimums.
  let minsArmed = false;
  let minsReached = false;
  let minsVoiced = false;
  let lastSource = "OFF";
  let lastMda = NaN;
  let lastApproach = false;
  // LOW ALT.
  let lowAltSince = -1;
  // Baro transition.
  let baroFlashing = false;
  let baroAltArmed = false; // below the altitude alert's band
  let baroLvlArmed = false; // above the level alert's band
  let lastBaro = NaN;
  let lastStd = false;
  // GPS.
  let loiShown = false;
  let integOkUntil = -1;
  // Unusual attitude.
  let unusual = false;
  let lastAutoSlew = false;

  const reset = () => {
    lastSel = NaN;
    alertState = "none";
    minsArmed = minsReached = minsVoiced = false;
    lowAltSince = -1;
    loiShown = false;
    integOkUntil = -1;
    unusual = false;
    baroFlashing = false;
    baroAltArmed = baroLvlArmed = false;
  };
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    reset();
  };
  s.ext.pfdPowerUp = reset;

  app.afterStep.push(() => {
    const t = s.time.sim;
    const sen = s.sensors;
    const air = sen.air;
    const att = sen.att;
    const onGround = sen.onGround;

    // ---- Unusual attitude: declutter beyond +30/-20 pitch or 65 bank, restore inside +25/-15, 60.
    if (att.valid) {
      if (!unusual && (att.pitch > 30 || att.pitch < -20 || Math.abs(att.roll) > 65)) {
        unusual = true;
        // The removed functions' softkeys are disabled at the top level: a sub-level goes back there.
        if (pfd.softkeys.stack.length) pfd.softkeys.home();
      }
      else if (unusual && att.pitch < 25 && att.pitch > -15 && Math.abs(att.roll) < 60) unusual = false;
    } else unusual = false;
    st.unusual = unusual;
    if (unusual && pfd.window && pfd.window.id !== "alerts") pfd.closeWindow();

    // ---- Altitude alerter -------------------------------------------------------------------------
    const sel = s.refs.selectedAltitude;
    const alt = air.alt;
    const dev = Math.abs(alt - sel);
    if (sel !== lastSel) {
      // A new selected altitude resets the alerter.
      if (!isNaN(lastSel)) flashUntil = 0;
      lastSel = sel;
      alertState = dev < 200 ? "captured" : "none";
      if (dev >= 200 && dev < 1000 && air.valid) {
        alertState = "within1000";
        flashUntil = t + 5;
      }
    } else if (air.valid) {
      switch (alertState) {
        case "none":
          if (dev < 1000) {
            alertState = "within1000";
            flashUntil = t + 5;
          }
          break;
        case "within1000":
          if (dev < 200) {
            alertState = "within200";
            flashUntil = t + 5;
            if (!onGround) s.audio.tone("alt-alert");
          } else if (dev > 1100) alertState = "none";
          break;
        case "within200":
          // The deviation alert is for leaving the altitude once it has been reached (PG p70).
          if (dev <= 50) alertState = "captured";
          else if (dev > 200) alertState = "within1000";
          break;
        case "captured":
          if (dev > 200) {
            alertState = "deviation";
            flashUntil = t + 5;
            if (!onGround) s.audio.tone("alt-alert");
          }
          break;
        case "deviation":
          if (dev < 200) {
            alertState = "captured";
            flashUntil = 0;
          }
          break;
      }
    }
    s.refs.altAlertState = alertState;
    st.selAltStyle = alertState === "within1000" ? "inverse" : alertState === "within200" ? "cyanBlack" : alertState === "deviation" ? "amber" : "normal";
    st.selAltFlash = t < flashUntil;

    // ---- Minimums ---------------------------------------------------------------------------------
    const r = s.refs;
    const g = s.fms.guidance;
    if (r.minimumsSource !== lastSource || r.minimumsFt !== lastMda || (g.approachActive && !lastApproach)) {
      // A new setting or a newly activated approach re-arms the alert.
      minsArmed = minsReached = minsVoiced = false;
      lastSource = r.minimumsSource;
      lastMda = r.minimumsFt;
    }
    lastApproach = g.approachActive;
    if (r.minimumsSource === "OFF" || !air.valid) st.minimums = null;
    else {
      let mda = r.minimumsFt;
      const comp = r.minimumsSource === "TEMP COMP";
      if (comp) {
        // The destination's elevation and the temperature entered for it.
        const dest = g.destination as any;
        if (dest?.ident) {
          r.minimumsAirport = dest.ident;
          r.minimumsAirportElevFt = dest.elev ?? 0;
        }
        mda = tempCompensated(r.minimumsFt, r.minimumsAirportElevFt, r.minimumsTempC);
      }
      const above = alt - mda;
      if (!onGround && above >= 150) minsArmed = true;
      if (minsArmed && !minsReached && above <= 0) {
        minsReached = true;
        if (!minsVoiced) {
          minsVoiced = true;
          s.audio.say("Minimums, minimums");
        }
      }
      if (minsReached && above >= 50) {
        // Climbing away after reaching the minimums: alerting off until re-armed.
        minsArmed = false;
      }
      const base: string = comp ? COL.magenta : COL.cyan;
      let color: string = COL.cyan, bug = base;
      if (minsArmed && minsReached && above < 50) {
        color = bug = COL.yellow;
      } else if (minsArmed && above <= 100) {
        color = bug = "#fff";
      }
      st.minimums = { label: comp ? "COMP" : "BARO", ft: mda, color, bugColor: bug, boxVisible: above <= 2500, bugVisible: true };
    }

    // ---- LOW ALT ------------------------------------------------------------------------------------
    {
      const plan = s.fms.plan();
      const leg = plan.legs[plan.activeIndex];
      const ter = s.ext.terrainAnnunciation?.();
      const terOff = !s.ext.terrainAnnunciation || (ter && /TER (INH|N\/A|FAIL)/.test(ter.text));
      const gp = g.glidepath && g.approachActive && sen.gps.sbas;
      const fafAlt = leg?.isFaf && leg.altitude ? leg.altitude.ft : null;
      const low = !!(gp && terOff && fafAlt != null && alt <= fafAlt - 164 && air.valid);
      if (low && lowAltSince < 0) lowAltSince = t;
      if (!low) lowAltSince = -1;
      st.lowAlt = low ? { flash: t - lowAltSince < 5 } : null;
    }

    // ---- Baro transition alert (PG p53) -------------------------------------------------------------
    // Altitude alert: climbing through 200 ft below the transition altitude with a local setting.
    // Level alert: descending through 200 ft above the transition level on standard. Either flashes
    // the barometric setting until the pilot changes it; each is armed again once well clear of its
    // band (400 ft). Each has its own On/Off on Aux - System Setup 1.
    {
      const set = s.settings.sys;
      const baroChanged = sen.baro !== lastBaro || sen.baroStd !== lastStd;
      lastBaro = sen.baro;
      lastStd = sen.baroStd;
      if (baroChanged) baroFlashing = false;
      if (air.valid) {
        const altOn = set.baroTransitionAltOn ?? set.baroTransitionAlerts;
        const lvlOn = set.baroTransitionLevelOn ?? set.baroTransitionAlerts;
        const altTrig = set.baroTransitionAlt - 200;
        const lvlTrig = set.baroTransitionLevel * 100 + 200;
        const press = air.altPressure;
        if (alt < altTrig - 200) baroAltArmed = true;
        if (press > lvlTrig + 200) baroLvlArmed = true;
        if (baroAltArmed && alt >= altTrig) {
          baroAltArmed = false;
          if (altOn && !sen.baroStd) baroFlashing = true;
        }
        if (baroLvlArmed && press <= lvlTrig) {
          baroLvlArmed = false;
          if (lvlOn && sen.baroStd) baroFlashing = true;
        }
        if (!altOn && !lvlOn) baroFlashing = false;
      }
      st.baroFlash = baroFlashing;
    }

    // ---- GPS LOI / GPS INTEG OK ------------------------------------------------------------------
    {
      const gps = sen.gps;
      // Also with RAIM predicted unavailable on final: the approach held inactive (fms raimLoi).
      const loi = sen.poweredFor > sen.adcInitSeconds && (!gps.valid || gps.dr || !!s.ext.raimLoi);
      if (loiShown && !loi) integOkUntil = t + 5;
      loiShown = loi;
      st.gpsLoi = loi;
      st.gpsIntegOk = !loi && t < integOkUntil;
    }

    // ---- CDI: GPS to LOC on an ILS or LOC approach -----------------------------------------------
    const slew = g.autoSlewToLoc && !lastAutoSlew;
    lastAutoSlew = g.autoSlewToLoc;
    if (slew && s.cdi.source === "GPS" && g.approachLocFrequency) {
      const f = Math.round(g.approachLocFrequency * 100);
      const i = s.radios.nav.findIndex((n) => Math.round(n.active * 100) === f);
      if (i >= 0) {
        if (g.approachVlocCourse != null) s.refs.selectedCourse[i] = Math.round(g.approachVlocCourse) || 360;
        s.cdi.set(i === 0 ? "NAV1" : "NAV2");
      }
    }
  });
}
