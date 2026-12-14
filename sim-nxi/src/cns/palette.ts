// Colours sampled from the guide's native screenshots (the EIS strip, the Engine page, the PFD's
// frequency boxes and annunciation window). The shared COL palette in gdu/draw.ts is brighter; the
// engine instruments, the frequency boxes and the alerts use these.
export const P = {
  green: "#67bd46", // bands, active frequencies, airborne transponder
  yellow: "#ffdd2d", // amber/yellow bands and cautions
  red: "#ef4425", // red bands and warnings
  cyan: "#6ee1dc", // titles, pilot-set values, the tuning box arrow
  tuneBox: "#a9dcd9", // the tuning box outline
  white: "#ffffff",
  grey: "#868b8f", // standby frequencies not in the tuning box
  label: "#d9dcde",
  panel: "#272b2b", // the EIS strip and the MFD page background
  box: "#2c3135", // the frequency boxes
  boxTop: "#30363a",
  border: "#62696f",
  hub: "#3c4042",
  dark: "#1d2021",
} as const;
