// What the bezels, the audio panel, the keyboard and the scripting API send to the displays.
export type KnobId =
  | "NAV_VOL" | "NAV_OUTER" | "NAV_INNER" | "HDG" | "ALT_OUTER" | "ALT_INNER"
  | "COM_VOL" | "COM_OUTER" | "COM_INNER" | "CRS" | "BARO" | "FMS_OUTER" | "FMS_INNER"
  | "RANGE" | "PAN_X" | "PAN_Y";
export type KeyId =
  | "DIRECT" | "FPL" | "CLR" | "CLR_HOLD" | "MENU" | "PROC" | "ENT" | "FMS_PUSH" | "RANGE_PUSH"
  | "HDG_PUSH" | "CRS_PUSH" | "ALT_PUSH" | "NAV_SWAP" | "COM_SWAP" | "COM_SWAP_HOLD" | "NAV_PUSH" | "COM_PUSH"
  | "NAV_VOL_PUSH" | "COM_VOL_PUSH"
  | "SK1" | "SK2" | "SK3" | "SK4" | "SK5" | "SK6" | "SK7" | "SK8" | "SK9" | "SK10" | "SK11" | "SK12"
  | "AP" | "FD" | "AFCS_HDG" | "AFCS_ALT" | "AFCS_NAV" | "VNV" | "APR" | "BC" | "VS" | "FLC" | "NOSE_UP" | "NOSE_DN";

export type GduEvent = { kind: "knob"; knob: KnobId; delta: number } | { kind: "key"; key: KeyId };

export const SOFTKEYS: KeyId[] = ["SK1", "SK2", "SK3", "SK4", "SK5", "SK6", "SK7", "SK8", "SK9", "SK10", "SK11", "SK12"];
