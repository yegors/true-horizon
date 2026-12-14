// The DA40 NG's figures the displays use: airspeed markings (AFM section 2, as in True Horizon's
// aircraft profile, docs/systems/aircraft-profile.md) and the fuel system.
export const Da40ng = {
  vs0: 60, // bottom of the white arc: stall, flaps LDG
  vs1: 66, // bottom of the green arc: stall, flaps UP
  vfeLdg: 98, // top of the white arc (flaps LDG)
  vfeTo: 110, // flaps T/O (AFM 2.3)
  vno: 130, // top of the green arc
  vne: 172, // red line
  va: 116,
  glide: 88,
  usableFuelGal: 28, // two wing tanks, 14 each (long-range tanks add 5 each)
};
