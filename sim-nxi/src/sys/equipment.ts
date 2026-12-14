// How this G1000 NXi is equipped. The options differ between airplanes (the pilot's guide marks them),
// and the displays show only what is installed: a GTX 335R has no ADS-B In, so there is no CSA and no
// FIS-B; without the GDL 69A there is no XM weather or radio; and so on. The default is the user's own
// DA40 NG (Canadian registered): GTX 345R, SiriusXM, SVT with ESP and the GFC 700, Connext over
// Iridium. The instructor station changes it, and the choice persists.

export type Transponder = "GTX 335R" | "GTX 345R";
export type Region = "CA" | "US";

export interface Equipment {
  transponder: Transponder; // the 345R adds ADS-B In: traffic with CSA, and FIS-B in the US
  siriusXm: boolean; // GDL 69A SXM: XM weather and XM radio
  fisB: boolean; // FIS-B weather through the 345R's UAT receiver: only where it is broadcast (US)
  svt: boolean; // synthetic vision, with Terrain-SVT alerting
  afcs: boolean; // GFC 700 autopilot and flight director
  esp: boolean; // ESP, needs the GFC 700
  connext: boolean; // GSR 56 Iridium: Connext weather, phone and SMS
  region: Region; // where the airplane is registered and flown: XM Canada coverage, FIS-B availability
}

export const DEFAULT_EQUIPMENT: Equipment = {
  transponder: "GTX 345R",
  siriusXm: true,
  fisB: false,
  svt: true,
  afcs: true,
  esp: true,
  connext: true,
  region: "CA",
};

const KEY = "nxi.equipment";

export function loadEquipment(): Equipment {
  let e: Equipment = { ...DEFAULT_EQUIPMENT };
  try {
    const saved = JSON.parse(localStorage.getItem(KEY) ?? "null");
    if (saved && typeof saved === "object") e = { ...e, ...saved };
  } catch {
    // A damaged entry: the defaults.
  }
  return normalise(e);
}

export function saveEquipment(e: Equipment) {
  localStorage.setItem(KEY, JSON.stringify(normalise(e)));
}

// The combinations that cannot exist: ESP without the autopilot, FIS-B without ADS-B In or outside
// the US.
export function normalise(e: Equipment): Equipment {
  const n = { ...e };
  if (!n.afcs) n.esp = false;
  if (n.transponder !== "GTX 345R" || n.region !== "US") n.fisB = false;
  return n;
}
