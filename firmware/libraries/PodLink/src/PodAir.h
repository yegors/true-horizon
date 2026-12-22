#pragma once
#include <math.h>
#include <stdint.h>

// What an MK1-B pod makes of its own parts before it answers the panel (hardware/breakout-build, "Pod"). No
// Arduino in here. The desktop checks build it (tests/PodChecks.cpp) and the simulator's pod runs it
// (firmware/panel/SimSensors.h). MK1-B's own firmware has no drivers or link yet (firmware/pod-mk1b): none of
// this has run on the pod, and its figures are to be set from the parts once they are wired.

// MK1-B's two airspeed sensors, on the one pitot and the one static line: the Holybro MS5525DSO over the
// whole range, and the Sensirion SDP33, exact near nothing and out of range past 1,500 Pa (96 kt of
// indicated airspeed). The pod answers with one pressure:
//   Both read, the second in range: the first's, less its zero. The zero is the first's own offset, found
//   against the second while that reads under 300 Pa (the ground, a taxi), slowly, to 150 Pa.
//   The two apart by over 30 Pa and 8 % for 2 s: neither, as one of them is wrong and nothing says which.
//   Held until they agree for 5 s. Out of the second's range meanwhile, still neither.
//   The first silent, or repeating one reading for 5 s: the second's, in its range; none out of it.
//   The second silent or out of range: the first's alone, with nothing to check it. Silent while the two are
//   apart, only after 5 s of it: one reading missed does not end what was found.
// A fault of the plumbing (a blocked pitot, a leak before the tee, a blocked static line) is the same at both
// and is not found here: the panel's IAS DISAGREE, against GPS and the wind, is what finds those.
struct AirspeedPair {
  enum State : uint8_t { None, Both, FirstAlone, SecondAlone, Apart };  // PodLink::AirState over the link.
  static constexpr float secondRangePa = 1400, rangeBandPa = 50;  // In range under 1,400 Pa, out over 1,450.
  static constexpr float apartPa = 30, apartShare = .08f;
  static constexpr uint32_t apartMs = 2000, agreeMs = 5000;
  static constexpr float zeroUnderPa = 300, zeroLimitPa = 150, zeroTauMs = 20000;
  static constexpr unsigned repeatsStuck = 50;  // 5 s of readings, ten a second.

  State state = None;
  float zero = 0;   // The first's offset as the second finds it, Pa.
  float gap = NAN;  // The first less its zero less the second, smoothed over half a second, Pa.
  bool apart = false;
  bool inRange = false;

  void reset() { *this = AirspeedPair{}; }
  // Each reading as it comes, ten a second; NAN for a sensor that did not answer or whose reading failed its
  // checks. Returns the pressure to answer with, NAN for none.
  float update(uint32_t now, float first, float second) {
    uint32_t dt = have ? now - at : 0;
    at = now;
    have = true;
    // A first that repeats itself is not measuring: its noise never leaves two readings the same for long.
    if (isfinite(first)) {
      repeats = first == last ? (repeats < repeatsStuck ? repeats + 1 : repeats) : 0;
      last = first;
    } else {
      repeats = 0;
      last = NAN;
    }
    bool firstOk = isfinite(first) && repeats < repeatsStuck;
    bool secondOk = isfinite(second);
    if (secondOk) inRange = fabsf(second) < secondRangePa + (inRange ? rangeBandPa : 0);
    if (!secondOk) {
      // Nothing left to compare with: whichever was wrong, the one that stopped is not coming back to say.
      // Not for a reading or two missed: those gave the first's back for 2 s each time, apart as it was.
      silentFor += dt;
      if (silentFor >= agreeMs) apart = false;
      apartFor = agreedFor = 0;
      gap = NAN;
      inRange = false;
    } else {
      silentFor = 0;
    }
    if (firstOk && secondOk && inRange) {
      if (fabsf(second) < zeroUnderPa) {
        zero += (first - second - zero) * (1 - expf(-float(dt) / zeroTauMs));
        zero = fmaxf(-zeroLimitPa, fminf(zeroLimitPa, zero));
      }
      float now_ = first - zero - second;
      gap = isfinite(gap) ? gap + (now_ - gap) * (1 - expf(-float(dt) / 500.f)) : now_;
      bool wide = fabsf(gap) > apartPa + apartShare * fabsf(second);
      apartFor = wide ? apartFor + dt : 0;
      agreedFor = wide ? 0 : agreedFor + dt;
      if (apartFor >= apartMs) apart = true;
      if (agreedFor >= agreeMs) apart = false;
      state = apart ? Apart : Both;
      return apart ? NAN : first - zero;
    }
    gap = NAN;
    apartFor = agreedFor = 0;
    if (firstOk) {
      state = apart ? Apart : FirstAlone;
      return apart ? NAN : first - zero;
    }
    if (secondOk && inRange) {
      state = SecondAlone;
      return second;
    }
    state = None;
    return NAN;
  }

 private:
  uint32_t at = 0, apartFor = 0, agreedFor = 0, silentFor = 0;
  bool have = false;
  float last = NAN;
  unsigned repeats = 0;
};

// MK1-B runs from one cell, with an INA228 in its lead and a switch (U2) between the cell and the laser. The
// laser is on only with a cell voltage that was read, at or over 3.5 V (3.6 V to come back on), and never on
// USB power: the rule of hardware/breakout-build ("Firmware the build needs"). Under 3.3 V the computer's own
// supply gives out, and the pod is off until the cell is charged. Ours, to be set from the pack as measured
// under load.
struct CellGuard {
  static constexpr float laserOffV = 3.5f, laserOnV = 3.6f, deadV = 3.3f;
  // Low, and said to the panel (PodLink::CellLow), before the laser goes: under 3.6 V, until it is back
  // over 3.7 V. A lithium cell is at 3.6 V with a tenth or two of its charge left.
  // Ten readings running under it, so the sag of one moment under the laser's load is not a low cell.
  static constexpr float lowV = 3.6f, lowClearV = 3.7f;
  static constexpr unsigned lowReadings = 10;
  bool laser = false, low = false;
  unsigned under = 0;
  // The cell's voltage as the INA228 read it, NAN when it did not answer.
  bool update(float cellV, bool usb) {
    laser = isfinite(cellV) && !usb && cellV >= (laser ? laserOffV : laserOnV);
    if (isfinite(cellV)) {
      under = !usb && cellV < lowV ? (under < lowReadings ? under + 1 : under) : 0;
      low = !usb && (low ? cellV < lowClearV : under >= lowReadings);
    }
    return laser;
  }
  static bool runs(float cellV) { return cellV >= deadV; }
};
