// The G1000 NXi's system messages for the LRUs (Pilot's Guide Appendix A, "Message Advisories"): the
// displays, GIAs and their COM/NAV/GPS/glideslope, the AHRS and air data, the engine airframe unit,
// the audio panel, the transponder (GTX 345R/335R), the SiriusXM receiver (GDL 69A), the Iridium
// transceiver (GSR 56), the GFC 700 and ESP, the stormscope, SVT and traffic.
//
// Each message shows while its condition holds: what the simulator can produce sets it by itself
// (a failed transponder, GPS, air data computer or magnetometer, a failed audio panel, a stuck
// microphone, a low bus voltage, a lost crosstalk, leaving the terrain region...); everything else can
// be shown from the instructor station (ext.sysMsgInject, a set of message ids), so every message in
// the guide can be seen. Some injected faults also do what the fault does (GDL 69 FAIL loses the XM
// weather, GSR1 FAIL the Iridium services, GFC MANIFEST the autopilot, G/S FAIL the glideslope).
// Texts are the guide's, including its typos.
import type { App } from "../app";
import type { Equipment } from "../sys/equipment";

export interface SysMsg {
  id: string; // unique; also the instructor's key
  group: string; // the instructor's grouping
  text: string; // "SHORT – detail", exactly as the guide prints it
  equip?(e: Equipment): boolean; // only on airplanes with this equipment
  auto?(app: App): boolean; // the simulator's own condition
}

// Faults the instructor sets that the cns module owns (other failures live with their systems).
export interface CnsFaults {
  gdl69: boolean; // the GDL 69A SXM data link receiver
  gsr56: boolean; // the GSR 56 Iridium transceiver
  adsbTraffic: boolean; // the GTX 345R's ADS-B In traffic function
  gs1: boolean;
  gs2: boolean;
}

const has345 = (e: Equipment) => e.transponder === "GTX 345R";
const sens = (app: App) => app.sys.sensors.fail;
const xpdrUp = (app: App) => !app.sys.radios.xpdrFailed && !sens(app).xpdr;
const faults = (app: App) => app.sys.ext.cnsFaults as CnsFaults;
const volts = (app: App) => app.sys.sim.get("BusVolts");
// A stuck push-to-talk: the alert comes when the transmitter times out, after 35 s (PG p125).
const stuckPtt = (app: App, i: number) => app.sys.power.on && !!app.sys.ext.stuckMic && (app.sys.ext.stuckMicFor ?? 0) >= 35 && app.sys.radios.comMic === i;
// The GDUs reduce power below about 20 V. [EST]
const lowVolts = (app: App) => app.sys.power.on && volts(app) < 20.5;

export const SYS_MSGS: SysMsg[] = [
  // Displays.
  { id: "CNFG MODULE", group: "Displays", text: "CNFG MODULE – PFD1 configuration module is inoperative." },
  { id: "FAILED PATH", group: "Displays", text: "FAILED PATH – A data path has failed." },
  { id: "MANIFEST MFD1", group: "Displays", text: "MANIFEST – MFD1 software mismatch, communication halted." },
  { id: "MANIFEST PFD1", group: "Displays", text: "MANIFEST – PFD1 software mismatch, communication halted." },
  { id: "MFD FAN FAIL", group: "Displays", text: "MFD FAN FAIL – The cooling fan for the MFD is inoperative.." },
  { id: "MFD1 CONFIG", group: "Displays", text: "MFD1 CONFIG – MFD1 config error.  Config service req’d." },
  { id: "MFD1 COOLING", group: "Displays", text: "MFD1 COOLING – MFD1 has poor cooling.  Reducing power usage." },
  { id: "MFD1 SERVICE", group: "Displays", text: "MFD1 SERVICE – MFD1 needs service.  Return unit for repair." },
  { id: "MFD1 KEYSTK", group: "Displays", text: "MFD1 KEYSTK – MFD1 ENT is stuck." }, // [key name]: the key [EST: its spelling]
  { id: "MFD1 VOLTAGE", group: "Displays", text: "MFD1 VOLTAGE – MFD1 has low voltage.  Reducing power usage", auto: (a) => lowVolts(a) && !!a.sys.power.mainBus },
  { id: "PFD1 CONFIG", group: "Displays", text: "PFD1 CONFIG – PFD1 config error.  Config service req’d." },
  { id: "PFD1 COOLING", group: "Displays", text: "PFD1 COOLING – PFD1 has poor cooling.  Reducing power usage." },
  { id: "PFD FAN FAIL", group: "Displays", text: "PFD FAN FAIL – The cooling fan for the PFD is inoperative." },
  { id: "PFD1 KEYSTK", group: "Displays", text: "PFD1 KEYSTK – PFD1 ENT is stuck." },
  { id: "PFD1 SERVICE", group: "Displays", text: "PFD1 SERVICE – PFD1 needs service.  Return unit for repair." },
  { id: "PFD1 VOLTAGE", group: "Displays", text: "PFD1 VOLTAGE – PFD1 has low voltage.  Reducing power usage", auto: lowVolts },
  { id: "SW MISMATCH", group: "Displays", text: "SW MISMATCH – GDU software version mismatch.  Xtalk is off." },
  // A failed or unpowered display: the other one loses its crosstalk. [EST: the trigger]
  { id: "XTALK ERROR", group: "Displays", text: "XTALK ERROR – A flight display crosstalk error has occurred.", auto: (a) => a.sys.power.on && (a.mfd.failed || a.pfd.failed || (!a.sys.power.mainBus && (a.sys.power.pfdPoweredS ?? 0) > 20)) },
  // GIAs: audio, COM, NAV, glideslope, GPS.
  { id: "AUDIO MANIFEST", group: "GIA 63W", text: "AUDIO MANIFEST - Audio software mismatch, communication halted." },
  { id: "COM1 CONFIG", group: "GIA 63W", text: "COM1 CONFIG – COM1 config error.  Config service req’d." },
  { id: "COM1 PTT", group: "GIA 63W", text: "COM1 PTT – COM1 push-to-talk key is stuck.", auto: (a) => stuckPtt(a, 0) },
  { id: "COM1 RMT XFR", group: "GIA 63W", text: "COM1 RMT XFR – COM1 remote transfer key is stuck." },
  { id: "COM1 SERVICE", group: "GIA 63W", text: "COM1 SERVICE – COM1 needs service.  Return unit for repair.", auto: (a) => a.sys.radios.com[0].fault },
  { id: "COM1 TEMP", group: "GIA 63W", text: "COM1 TEMP – COM1 over temp.  Reducing transmitter power." },
  { id: "COM2 CONFIG", group: "GIA 63W", text: "COM2 CONFIG – COM2 config error.  Config service req’d." },
  { id: "COM2 PTT", group: "GIA 63W", text: "COM2 PTT – COM2 push-to-talk key is stuck.", auto: (a) => stuckPtt(a, 1) },
  { id: "COM2 RMT XFR", group: "GIA 63W", text: "COM2 RMT XFR – COM2 remote transfer key is stuck." },
  { id: "COM2 SERVICE", group: "GIA 63W", text: "COM2 SERVICE – COM2 needs service.  Return unit for repair.", auto: (a) => a.sys.radios.com[1].fault },
  { id: "COM2 TEMP", group: "GIA 63W", text: "COM2 TEMP – COM2 over temp.  Reducing transmitter power." },
  { id: "G/S1 FAIL", group: "GIA 63W", text: "G/S1 FAIL – G/S1 is inoperative.", auto: (a) => faults(a).gs1 },
  { id: "G/S1 SERVICE", group: "GIA 63W", text: "G/S1 SERVICE – G/S1 needs service.  Return unit for repair." },
  { id: "G/S2 FAIL", group: "GIA 63W", text: "G/S2 FAIL – G/S2 is inoperative.", auto: (a) => faults(a).gs2 },
  { id: "G/S2 SERVICE", group: "GIA 63W", text: "G/S2 SERVICE – G/S2 needs service.  Return unit for repair." },
  { id: "GIA FAN FAIL", group: "GIA 63W", text: "GIA FAN FAIL – The cooling fan for the GIAs is inoperative." },
  { id: "GIA1 CONFIG AUDIO", group: "GIA 63W", text: "GIA1 CONFIG – GIA1 audio config error.  Config service req’d." },
  { id: "GIA1 CONFIG", group: "GIA 63W", text: "GIA1 CONFIG – GIA1 config error.  Config service req’d." },
  // Cold soak: OAT below -40 °C with the avionics just powered. [EST]
  { id: "GIA1 COOLING LOW", group: "GIA 63W", text: "GIA1 COOLING – GIA1 temperature too low.", auto: (a) => a.sys.power.on && a.sys.sim.get("OatC") < -40 },
  { id: "GIA1 COOLING", group: "GIA 63W", text: "GIA1 COOLING – GIA1 over temperature." },
  { id: "GIA1 MANIFEST", group: "GIA 63W", text: "GIA1 MANIFEST – GIA1 software mismatch, communication halted." },
  { id: "GIA1 SERVICE", group: "GIA 63W", text: "GIA1 SERVICE – GIA1 needs service.  Return the unit for repair." },
  { id: "GIA2 CONFIG AUDIO", group: "GIA 63W", text: "GIA2 CONFIG – GIA2 audio config error.  Config service req’d." },
  { id: "GIA2 CONFIG", group: "GIA 63W", text: "GIA2 CONFIG – GIA2 config error.  Config service req’d." },
  { id: "GIA2 COOLING", group: "GIA 63W", text: "GIA2 COOLING – GIA2 over temperature." },
  { id: "GIA2 COOLING LOW", group: "GIA 63W", text: "GIA2 COOLING – GIA2 temperature too low.", auto: (a) => a.sys.power.avionics && a.sys.sim.get("OatC") < -40 },
  { id: "GIA2 MANIFEST", group: "GIA 63W", text: "GIA2 MANIFEST – GIA2 software mismatch, communication halted." },
  { id: "GIA2 SERVICE", group: "GIA 63W", text: "GIA2 SERVICE – GIA2 needs service.  Return the unit for repair." },
  { id: "GPS1 SERVICE", group: "GIA 63W", text: "GPS1 SERVICE – GPS1 needs service.  Return unit for repair." },
  { id: "GPS2 SERVICE", group: "GIA 63W", text: "GPS2 SERVICE – GPS2 needs service.  Return unit for repair." },
  { id: "HW MISMATCH 1", group: "GIA 63W", text: "HW MISMATCH – GIA hardware mismatch.  GIA1 communication halted." },
  { id: "HW MISMATCH 2", group: "GIA 63W", text: "HW MISMATCH – GIA hardware mismatch.  GIA2 communication halted." },
  { id: "NAV1 RMT XFR", group: "GIA 63W", text: "NAV1 RMT XFR – NAV1 remote transfer key is stuck." },
  { id: "NAV1 SERVICE", group: "GIA 63W", text: "NAV1 SERVICE – NAV1 needs service.  Return unit for repair.", auto: (a) => a.sys.radios.nav[0].fault },
  { id: "NAV2 RMT XFR", group: "GIA 63W", text: "NAV2 RMT XFR – NAV2 remote transfer key is stuck." },
  { id: "NAV2 SERVICE", group: "GIA 63W", text: "NAV2 SERVICE – NAV2 needs service.  Return unit for repair.", auto: (a) => a.sys.radios.nav[1].fault },
  { id: "INVALID ADM", group: "GIA 63W", text: "INVALID ADM – Invalid ADM: ATN communication halted." },
  // AHRS, magnetometer, air data.
  { id: "ADC1 SERVICE", group: "AHRS and air data", text: "ADC1 SERVICE – ADC1 needs service.  Return unit for repair." },
  { id: "ADC2 SERVICE", group: "AHRS and air data", text: "ADC2 SERVICE – ADC1 needs service.  Return unit for repair." }, // sic; one GDC 72 on the DA40 NG
  { id: "AHRS1 CAL", group: "AHRS and air data", text: "AHRS1 CAL – AHRS1 calibration version error. Srvc req’d." },
  { id: "AHRS1 GPS BACKUP", group: "AHRS and air data", text: "AHRS1 GPS – AHRS1 using backup GPS source." },
  { id: "AHRS1 GPS NONE", group: "AHRS and air data", text: "AHRS1 GPS – AHRS1 not receiving any GPS information.", auto: (a) => a.sys.power.on && sens(a).gps && !sens(a).ahrs },
  { id: "AHRS1 GPS NO BACKUP", group: "AHRS and air data", text: "AHRS1 GPS – AHRS1 not receiving backup GPS information." },
  { id: "AHRS1 GPS NO-GPS", group: "AHRS and air data", text: "AHRS1 GPS – AHRS1 operating exclusively in no-GPS mode." },
  { id: "AHRS1 SRVC", group: "AHRS and air data", text: "AHRS1 SRVC – AHRS1 Magnetic-field model needs update." },
  { id: "AHRS1 TAS", group: "AHRS and air data", text: "AHRS1 TAS – AHRS1 not receiving airspeed.", auto: (a) => a.sys.power.on && sens(a).adc && !sens(a).ahrs },
  { id: "GDC1 MANIFEST", group: "AHRS and air data", text: "GDC1 MANIFEST – GDC1 software mismatch, communication halted." },
  // Beyond the AHRS's magnetic limits (about 72° N, 70° S). [EST: the limits]
  { id: "GEO LIMITS", group: "AHRS and air data", text: "GEO LIMITS – AHRS1 too far North/South, no magnetic compass.", auto: (a) => a.sys.power.on && (a.sys.sim.get("Latitude") > 72 || a.sys.sim.get("Latitude") < -70) },
  { id: "GMU1 MANIFEST", group: "AHRS and air data", text: "GMU1 MANIFEST – GMU1 software mismatch, communication halted." },
  { id: "GRS1 MANIFEST", group: "AHRS and air data", text: "GRS1 MANIFEST – GRS1 software mismatch, communication halted." },
  { id: "HDG FAULT", group: "AHRS and air data", text: "HDG FAULT – AHRS1 magnetometer fault has occurred.", auto: (a) => a.sys.power.on && sens(a).magnetometer && !sens(a).ahrs },
  // Engine airframe unit.
  { id: "GEA1 CONFIG", group: "GEA 71", text: "GEA1 CONFIG – GEA1 config error.  Config service req’d." },
  { id: "GEA1 MANIFEST", group: "GEA 71", text: "GEA1 MANIFEST – GEA1 software mismatch, communication halted." },
  // Audio panel.
  { id: "GMA1 CONFIG", group: "GMA 1347", text: "GMA1 CONFIG – GMA1 config error.  Config service req’d." },
  { id: "GMA1 FAIL", group: "GMA 1347", text: "GMA1 FAIL – GMA1 is inoperative.", auto: (a) => a.sys.power.avionics && !!a.sys.ext.gmaFailed },
  { id: "GMA1 MANIFEST", group: "GMA 1347", text: "GMA1 MANIFEST – GMA1 software mismatch, communication halted." },
  { id: "GMA1 SERVICE", group: "GMA 1347", text: "GMA1 SERVICE – GMA1 needs service.  Return unit for repair." },
  // Transponder.
  { id: "GTX MANIFEST", group: "Transponder", text: "GTX MANIFEST – GTX software mismatch, communication halted." },
  { id: "XPDR1 ADS-B 1090", group: "Transponder", equip: has345, text: "XPDR1 ADS-B 1090 – Datalink: ADS-B 1090 receiver has failed." },
  { id: "XPDR1 ADS-B FAIL", group: "Transponder", text: "XPDR1 ADS-B FAIL – Transponder: XPDR1 is unable to transmit ADS-B messages." },
  // ADS-B Out without a position: the GPS receivers have failed.
  { id: "XPDR1 ADS-B NO POS", group: "Transponder", text: "XPDR1 ADS-B NO POS – Transponder: ADS-B is not transmitting position.", auto: (a) => a.sys.power.on && xpdrUp(a) && sens(a).gps && a.sys.radios.xpdrMode !== "STBY" },
  { id: "XPDR1 ADS-B TRFC", group: "Transponder", equip: has345, text: "XPDR1 ADS-B TRFC – Transponder: ADS-B traffic has failed", auto: (a) => a.sys.power.on && xpdrUp(a) && faults(a).adsbTraffic },
  { id: "XPDR1 ADS-B UAT", group: "Transponder", equip: has345, text: "XPDR1 ADS-B UAT – Datalink: ADS-B in UAT receiver has failed." },
  { id: "XPDR1 CONFIG", group: "Transponder", text: "XPDR1 CONFIG – XPDR1 config error. Config service req’d." },
  { id: "XPDR1 CSA FAIL", group: "Transponder", equip: has345, text: "XPDR1 CSA FAIL - Traffic: ADS-B In traffic alerting has failed." },
  { id: "XPDR1 FAIL", group: "Transponder", text: "XPDR1 FAIL – XPDR1 is inoperative.", auto: (a) => a.sys.power.on && !xpdrUp(a) },
  { id: "XPDR1 FAULT", group: "Transponder", equip: has345, text: "XPDR1 FAULT – Datalink: ADSB-B in has failed." },
  { id: "XPDR1 FIS-B WX", group: "Transponder", equip: (e) => e.fisB, text: "XPDR1 FIS-B WX – Datalink: FIS-B Weather has failed." },
  { id: "XPDR1 OVER TEMP", group: "Transponder", text: "XPDR1 OVER TEMP - Transponder: Transponder over temp." },
  // ADS-B Out without pressure altitude: the air data computer has failed.
  { id: "XPDR1 PRES ALT", group: "Transponder", text: "XPDR1 PRES ALT –Transponder: ADS-B no pressure altitude.", auto: (a) => a.sys.power.on && xpdrUp(a) && sens(a).adc && a.sys.radios.xpdrMode !== "STBY" },
  { id: "XPDR1 SRVC", group: "Transponder", text: "XPDR1 SRVC – XPDR1 needs service. Return unit for repair." },
  // Cold soak below -45 °C. [EST]
  { id: "XPDR1 UNDER TEMP", group: "Transponder", text: "XPDR1 UNDER TEMP - Transponder: Transponder under temp.", auto: (a) => a.sys.power.on && xpdrUp(a) && a.sys.sim.get("OatC") < -45 },
  // Data links.
  { id: "GDL69 CONFIG", group: "Data links", equip: (e) => e.siriusXm, text: "GDL69 CONFIG – GDL 69 config error.  Config service req’d." },
  { id: "GDL69 FAIL", group: "Data links", equip: (e) => e.siriusXm, text: "GDL69 FAIL – GDL 69 has failed.", auto: (a) => a.sys.power.avionics && faults(a).gdl69 },
  { id: "GDL69 MANIFEST", group: "Data links", equip: (e) => e.siriusXm, text: "GDL69 MANIFEST – GDL software mismatch, communication halted." },
  { id: "GSR1 FAIL", group: "Data links", equip: (e) => e.connext, text: "GSR1 FAIL – GSR1 has failed.", auto: (a) => a.sys.power.avionics && faults(a).gsr56 },
  // Autopilot and ESP.
  { id: "GFC MANIFEST", group: "GFC 700 and ESP", equip: (e) => e.afcs, text: "GFC MANIFEST – GFC software mismatch, communication halted." },
  { id: "ESP CONFIG", group: "GFC 700 and ESP", equip: (e) => e.esp, text: "ESP CONFIG – ESP config error. Config service req’d." },
  // ESP needs attitude and airspeed: without the ADC its IAS protection is lost, without the AHRS all of it.
  { id: "ESP DEGRADE", group: "GFC 700 and ESP", equip: (e) => e.esp, text: "ESP DEGRADE – ESP IAS mode is inoperative.", auto: (a) => a.sys.power.avionics && a.sys.ext.espEnabled !== false && sens(a).adc && !sens(a).ahrs },
  { id: "ESP FAIL", group: "GFC 700 and ESP", equip: (e) => e.esp, text: "ESP FAIL – ESP is inoperative.", auto: (a) => a.sys.power.avionics && a.sys.ext.espEnabled !== false && sens(a).ahrs },
  // Other sensors.
  { id: "STRMSCP FAIL", group: "Other", text: "STRMSCP FAIL – Stormscope has failed." }, // no WX-500 on this airplane: from the list only
  { id: "SVT DISABLED REGION", group: "Other", equip: (e) => e.svt, text: "SVT DISABLED – Out of available terrain region.", auto: (a) => a.sys.power.on && !inTerrainRegion(a) },
  { id: "SVT DISABLED RES", group: "Other", equip: (e) => e.svt, text: "SVT DISABLED – Terrain DB resolution too low." },
  // The traffic device (the GTX 345R's ADS-B In) gives no data: the transponder has failed.
  { id: "TRAFFIC FAIL", group: "Other", equip: has345, text: "TRAFFIC FAIL – Traffic device has failed.", auto: (a) => a.sys.power.on && !xpdrUp(a) },
  // Databases and SD cards (added by the pages module; PG Appendix A p451-456). The database update
  // simulation on Aux - Databases raises the DB MISMATCH ones itself (ext.dbMismatch).
  { id: "DATA LOST", group: "Databases and cards", text: "DATA LOST – Pilot stored data was lost.  Recheck settings." },
  { id: "DB CHANGE PROC", group: "Databases and cards", text: "DB CHANGE – Database changed.  Verify user modified procedures." },
  { id: "DB CHANGE AWY", group: "Databases and cards", text: "DB CHANGE – Database changed.  Verify stored airways." },
  { id: "DB MISMATCH NAV", group: "Databases and cards", text: "DB MISMATCH – Navigation database mismatch.  Xtalk is off.", auto: (a) => !!a.sys.ext.dbMismatch?.nav },
  { id: "DB MISMATCH OBS", group: "Databases and cards", text: "DB MISMATCH – Obstacle database mismatch.", auto: (a) => !!a.sys.ext.dbMismatch?.obstacle },
  { id: "DB MISMATCH SBY", group: "Databases and cards", text: "DB MISMATCH – Standby Navigation database mismatch.", auto: (a) => !!a.sys.ext.dbMismatch?.standby },
  { id: "DB MISMATCH TER", group: "Databases and cards", text: "DB MISMATCH – Terrain database mismatch.", auto: (a) => !!a.sys.ext.dbMismatch?.terrain },
  { id: "MFD1 CARD 1 ERR", group: "Databases and cards", text: "MFD1 CARD 1 ERR – Card 1 is invalid." },
  { id: "MFD1 CARD 1 REM", group: "Databases and cards", text: "MFD1 CARD 1 REM – Card 1 was removed.  Reinsert card." },
  { id: "MFD1 CARD 2 ERR", group: "Databases and cards", text: "MFD1 CARD 2 ERR – Card 2 is invalid." },
  { id: "MFD1 CARD 2 REM", group: "Databases and cards", text: "MFD1 CARD 2 REM – Card 2 was removed.  Reinsert card." },
  { id: "MFD1 DB ERR APDIR", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 Airport Directory database error exists." },
  { id: "MFD1 DB ERR BASEMAP", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 basemap database error exists." },
  { id: "MFD1 DB ERR CHARTVIEW", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 Chartview database error exists.", equip: () => false }, // no ChartView on this airplane
  { id: "MFD1 DB ERR FLITECHARTS", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 FliteCharts database error exists." },
  { id: "MFD1 DB ERR MULTI", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 multiple database errors exists." },
  { id: "MFD1 DB ERR NAV", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 navigation database error exists." },
  { id: "MFD1 DB ERR OBS", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 obstacle database error exists." },
  { id: "MFD1 DB ERR OBS MISSING", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 obstacle database missing." },
  { id: "MFD1 DB ERR SAFETAXI", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 Safe Taxi database error exists." },
  { id: "MFD1 DB ERR TER", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 terrain database error exists." },
  { id: "MFD1 DB ERR TER MISSING", group: "Databases and cards", text: "MFD1 DB ERR – MFD1 terrain database missing." },
  { id: "PFD1 CARD 1 ERR", group: "Databases and cards", text: "PFD1 CARD 1 ERR – Card 1 is invalid." },
  { id: "PFD1 CARD 1 REM", group: "Databases and cards", text: "PFD1 CARD 1 REM – Card 1 was removed.  Reinsert card." },
  { id: "PFD1 CARD 2 ERR", group: "Databases and cards", text: "PFD1 CARD 2 ERR – Card 2 is invalid." },
  { id: "PFD1 CARD 2 REM", group: "Databases and cards", text: "PFD1 CARD 2 REM – Card 2 was removed.  Reinsert card." },
  { id: "PFD1 DB ERR BASEMAP", group: "Databases and cards", text: "PFD1 DB ERR – PFD1 basemap database error exists." },
  { id: "PFD1 DB ERR MULTI", group: "Databases and cards", text: "PFD1 DB ERR – PFD1 multiple database errors exists." },
  { id: "PFD1 DB ERR NAV", group: "Databases and cards", text: "PFD1 DB ERR – PFD1 navigation database error exists." },
  { id: "PFD1 DB ERR OBS MISSING", group: "Databases and cards", text: "PFD1 DB ERR – PFD1 obstacle database missing." },
  { id: "PFD1 DB ERR SAFETAXI", group: "Databases and cards", text: "PFD1 DB ERR – PFD1 Safe Taxi database error exists." },
  { id: "PFD1 DB ERR TER", group: "Databases and cards", text: "PFD1 DB ERR – PFD1 terrain database error exists." },
  { id: "PFD1 DB ERR TER MISSING", group: "Databases and cards", text: "PFD1 DB ERR – PFD1 terrain database missing." },
];

// Outside the terrain region the core returns its "no data" water everywhere: sample around the
// aircraft every few seconds, as the SVT does.
let regionAt = -1e9, regionIn = true;
function inTerrainRegion(app: App): boolean {
  const s = app.sys;
  if (!s.sim.hasTerrain) return true; // no terrain loaded at all: the SVT reports that itself
  const now = s.time.sim;
  if (Math.abs(now - regionAt) < 5) return regionIn;
  regionAt = now;
  const lat = s.sim.get("Latitude"), lon = s.sim.get("Longitude");
  const n = 6;
  const g = s.sim.grid(lat + 0.15, lon - 0.2, 0.05, 0.07, n, n);
  let any = false;
  for (let i = 0; i < n * n; i++) if (!(g[i] <= -999.5 && g[i] >= -1000.5)) any = true;
  regionIn = any;
  return regionIn;
}

export function installSysMsgs(app: App) {
  const s = app.sys;
  const eq = s.equipment;
  const inject = (s.ext.sysMsgInject ??= new Set<string>()) as Set<string>;
  s.ext.cnsFaults ??= { gdl69: false, gsr56: false, adsbTraffic: false, gs1: false, gs2: false } as CnsFaults;
  const list = SYS_MSGS.filter((m) => !m.equip || m.equip(eq));
  s.ext.sysMsgCatalogue = list;
  // What an injected fault does beyond its message.
  let applied = { gdl: false, gsr: false, gfc: false, tfc: false, svtRes: false };
  const effects = () => {
    const f = faults(app);
    const gdl = f.gdl69 || inject.has("GDL69 FAIL") || inject.has("GDL69 MANIFEST");
    if (gdl !== applied.gdl) s.ext.wxLinkFail?.(gdl);
    const gsr = f.gsr56 || inject.has("GSR1 FAIL");
    s.ext.iridiumFailed = gsr;
    const gfc = inject.has("GFC MANIFEST");
    if (gfc !== applied.gfc) s.ext.afcsFailures = { ...(s.ext.afcsFailures ?? {}), afcs: gfc };
    // The traffic display: no data with the transponder failed, or the ADS-B In function failed.
    const tfc = !xpdrUp(app) || f.adsbTraffic || inject.has("XPDR1 ADS-B TRFC") || inject.has("XPDR1 FAULT") || inject.has("TRAFFIC FAIL");
    if (tfc !== applied.tfc) s.ext.trafficFail?.(tfc);
    const svtRes = inject.has("SVT DISABLED RES");
    if (svtRes !== applied.svtRes && app.pfd.svt) (app.pfd.svt as any).failed = svtRes;
    // The glideslope receivers.
    s.radios.nav[0].gsFailed = f.gs1 || inject.has("G/S1 FAIL");
    s.radios.nav[1].gsFailed = f.gs2 || inject.has("G/S2 FAIL");
    applied = { gdl, gsr, gfc, tfc, svtRes };
  };
  app.afterStep.push(() => {
    effects();
    // The PFD posts nothing until it has booted (the alerting system clears itself while it boots).
    const ready = s.power.on && (s.power.pfdReady ?? true);
    for (const m of list) {
      const on = ready && (inject.has(m.id) || !!m.auto?.(app));
      if (on) s.alerts.post(`sys:${m.id}`, m.text, "message");
      else s.alerts.clear(`sys:${m.id}`);
    }
  });
}
