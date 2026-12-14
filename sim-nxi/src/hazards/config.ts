// The hazard equipment fitted to this aircraft, from sys.equipment (sys/equipment.ts) at install: the
// user's Canadian DA40 NG has a GTX 345R (ADS-B In with CSA; FIS-B is not broadcast in Canada),
// the GDL 69A SXM (SiriusXM weather, XM Canada coverage), Connext weather through the GSR 56 Iridium
// transceiver, Terrain-SVT with the SVT option, no TAS and no Stormscope. What is not fitted is
// hidden, as the unit hides it. A change of equipment reloads the page.
import type { Equipment } from "../sys/equipment";

export const HAZ = {
  traffic: "adsb" as "tis" | "tas" | "adsb" | "tas+adsb",
  xm: true, // SiriusXM weather
  fisb: false, // FIS-B weather through the GTX 345R's UAT receiver (US only)
  connext: true, // Connext weather over Iridium
  weather: "xm" as "xm" | "fisb" | "cnxt" | null, // the source the system starts with
  stormscope: false,
  tas: false,
  terrainSvt: true, // Terrain-SVT (FLTA alerts); false = Terrain Proximity (no alerts)
  region: "CA" as "CA" | "US",
};

export function configureHazards(e: Equipment) {
  HAZ.traffic = e.transponder === "GTX 345R" ? "adsb" : "tis";
  HAZ.xm = !!e.siriusXm;
  HAZ.fisb = !!e.fisB && e.transponder === "GTX 345R";
  HAZ.connext = !!e.connext;
  HAZ.weather = HAZ.xm ? "xm" : HAZ.connext ? "cnxt" : HAZ.fisb ? "fisb" : null;
  HAZ.stormscope = false;
  HAZ.tas = false;
  HAZ.terrainSvt = !!e.svt;
  HAZ.region = e.region;
}
