#pragma once
// Start-up. There is no start-up screen: the flight display lights in its first second
// (PowerOn, FlightScreen.h) and each instrument joins it when its own source is valid. Nine
// checks follow the sensors as they come up and are reported in the navigation bar until they
// have all settled. The checks themselves are never timed for show.

// Acquiring is settled but not finished: a GPS receiver that is working and has no fix yet.
enum CheckState : uint8_t { Pending, Working, Passed, Acquiring, Attention, Failed };
struct Check {
  const char* name;
  CheckState state;
  char detail[40];
};
constexpr int checkCount = 9;
Check checks[checkCount] = {{"Display"},   {"Attitude"}, {"Cabin static"}, {"Compass"},   {"GPS"},
                            {"Pod link"}, {"Laser"},    {"Pitot"},        {"Pod static"}};
const char *bootHeadline = "", *bootHint = "";
Tint bootColour{};  // The headline's: ice while starting, green when ready, amber when something needs a look.
char bootHintText[64];
// A restart nobody asked for is told: the picture went and came back, and the pilot should know that it was the
// panel and not the aircraft, and whether it keeps doing so. In amber, in place of the checks' headline, until
// they have settled and restartToldMs more. After that Settings' amber dot and the Blackbox tab have it.
constexpr uint32_t restartToldMs = 8000;
bool startedByFault() {
  return blackbox::boot.restarts && blackbox::abnormal(blackbox::boot.previousEnd);
}
const char* restartLine() {
  return fmt("%s " DOT " %lu since power-on", blackbox::endName(blackbox::boot.previousEnd), (unsigned long)blackbox::boot.restarts);
}

void startBoot(uint32_t now) {
  bootStartedAt = now ? now : 1;
  bootReadyAt = firstPoseAt = 0;
  booting = true;
  attitudeArrival = speedArrival = altitudeArrival = heightArrival = Arrival{};
}
void evaluateStartup(uint32_t now) {
  uint32_t t = now - bootStartedAt;
  const PodStatus& pod = framePod;
  auto set = [&](int i, CheckState state, const char* detail) {
    checks[i].state = state;
    snprintf(checks[i].detail, sizeof(checks[i].detail), "%s", detail);
  };
  // After `patience` ms a check that is still working becomes a caution or a failure.
  auto waiting = [&](int i, uint32_t patience, CheckState late, const char* working, const char* lateText) {
    if (t < patience)
      set(i, Working, working);
    else
      set(i, late, lateText);
  };
  set(0, gt ? Passed : Attention, gt ? "3 buffers " DOT " touch ready" : "Touch controller not found");
  {
    bool pose = freshSample(cabin.poseAt, 500);
    if (pose && !firstPoseAt) firstPoseAt = now ? now : 1;
    if (!pose)
      waiting(1, 6000, Failed, "Waiting for the IMU", "No data from the IMU");
    else if (now - firstPoseAt < 2000)  // The filter's own fast-alignment period (Ahrs.h).
      set(1, Working, "Settling");
    else
      set(1, Passed, "Aligned");
  }
  if (freshSample(pressure.at, 1200))
    set(2, Passed, fmt("%.2f hPa", pressure.hPa));
  else
    waiting(2, 5000, Failed, "Waiting for a sample", "No data");
  {
    const char* quality = fmt("quality %d/3", int(cabin.magQuality));
    switch (cabinHeading.source) {
      case NorthRef::Magnetic: set(3, Passed, fmt("Magnetic " DOT " %s", quality)); break;
      case NorthRef::Estimate: waiting(3, 6000, Attention, "Sampling the field", fmt("Estimated " DOT " %s", quality)); break;
      case NorthRef::Relative: waiting(3, 6000, Attention, "Sampling the field", "No north " DOT " relative only"); break;
      default: waiting(3, 6000, Failed, "Waiting for the IMU", "No heading");
    }
  }
  if (gps.hasFix())
    set(4, Passed, fmt("%s " DOT " %u satellites", gps.fixType == 2 ? "2D fix" : "3D fix", gps.satellites));
  else if (gps.fresh())
    set(4, Acquiring, fmt("Searching " DOT " %u satellites", gps.satellites));
  else
    waiting(4, 5000, Failed, "Receiver starting", "No data from the receiver");
  bool podUp = pod.fresh();
  if (!*pod.paired)
    set(5, Attention, "No pod paired");
  else if (pod.incompatible)
    set(5, Failed, "Version mismatch");
  else if (podUp)
    set(5, Passed, fmt("v%u " DOT " %lu ms " DOT " %s", pod.reply.version, (unsigned long)pod.rttMs,
                       pod.synchronized ? "clock synced" : "syncing clock"));
  else
    waiting(5, 12000, Attention, fmt("Seeking pod %s", strlen(pod.paired) > 9 ? pod.paired + 8 : pod.paired),
            "Pod not found");
  // The three pod sensors wait for the link, and get five seconds once it is up.
  bool podSettled = checks[5].state >= Passed;
  uint32_t session = podUp ? now - pod.sessionAt : 0;
  auto podSensor = [&](int i, PodLink::Sensor sensor) {
    if (!podSettled)
      set(i, Pending, "Waiting for the pod");
    else if (!podUp)
      set(i, Attention, "No pod");
    else if (session < 5000)
      set(i, Working, "Starting");
    else
      set(i, Attention, pod.unavailable(sensor));
  };
  if (pod.has(PodLink::Range))
    set(6, Passed, fmt("Return %.1f m", pod.reply.rangeDm * .1f));
  else if (podUp && pod.rangeCurrent() && pod.reply.diag.laser == PodLink::NoReturn)
    set(6, Passed, "Ranging " DOT " nothing in range");
  else
    podSensor(6, PodLink::Range);
  if (pod.has(PodLink::Airspeed)) {
    float knots = pod.reply.airspeedCentiKt * .01f;
    if (isfinite(pod.reply.zeroCounts))
      set(7, Passed, fmt("Zero %.0f " DOT " %.0f kt", pod.reply.zeroCounts, knots));
    else
      set(7, Attention, fmt("No zero saved " DOT " %.0f kt", knots));
  } else
    podSensor(7, PodLink::Airspeed);
  if (altitudeSource == AltitudeSource::Static)
    set(8, Passed, fmt("%.2f hPa", pod.reply.pressurePa * .01f));
  else if (pod.has(PodLink::Pressure))
    set(8, Working, "Settling");
  else if (podSettled && !podUp)
    set(8, Attention, "Using cabin static");
  else
    podSensor(8, PodLink::Pressure);

  int busy = -1, cautions = 0, failures = 0;
  for (int i = 0; i < checkCount; i++) {
    if (checks[i].state <= Working && busy < 0) busy = i;
    cautions += checks[i].state == Attention;
    failures += checks[i].state == Failed;
  }
  bootColour = tint::Ice;
  if (busy >= 0) {
    static const char* headlines[checkCount] = {"STARTING",             "ALIGNING ATTITUDE",    "STARTING",
                                                "SAMPLING COMPASS",     "STARTING GPS",         "LINKING SENSOR POD",
                                                "POD SENSORS STARTING", "POD SENSORS STARTING", "POD STATIC SETTLING"};
    static const char* hints[checkCount] = {"",
                                            "The attitude filter settles in about two seconds.",
                                            "Waiting for the cabin pressure sensor.",
                                            "Heading is estimated until the field is sampled.",
                                            "Waiting for the GPS receiver.",
                                            "Airspeed, laser and static come from the pod.",
                                            "Waiting for the first laser reply.",
                                            "Waiting for a pitot reading.",
                                            "Altitude moves to pod static once it is steady."};
    bootHeadline = headlines[busy];
    bootHint = hints[busy];
    bootReadyAt = 0;
  } else {
    if (!bootReadyAt) bootReadyAt = now ? now : 1;
    bootHeadline = cautions || failures ? "CHECK SYSTEMS" : "READY";
    bootColour = cautions || failures ? tint::Amber : tint::Green;
    if (!cautions && !failures)
      bootHint = checks[4].state == Acquiring ? "GPS is still finding satellites." : "All systems available.";
    else {
      int used = 0;
      bootHintText[0] = 0;
      for (int i = 0, listed = 0; i < checkCount && used < int(sizeof(bootHintText)) - 1; i++)
        if (checks[i].state >= Attention)
          used += snprintf(bootHintText + used, sizeof(bootHintText) - used, "%s%s", listed++ ? ", " : "", checks[i].name);
      bootHint = bootHintText;
    }
  }
  // The bar goes back to navigation shortly after the last check settles: at once when all is
  // well, after a few seconds when something needs a look. Never later than 25 s.
  bool trouble = cautions || failures;
  uint32_t stays = startedByFault() ? restartToldMs : trouble ? 5000 : 1400;
  if (startedByFault()) {
    bootHeadline = "PANEL RESTARTED";
    bootColour = tint::Amber;
    snprintf(bootHintText, sizeof(bootHintText), "%s", restartLine());
    bootHint = bootHintText;
  }
  if ((bootReadyAt && now - bootReadyAt > stays) || t > 25000) booting = false;
}
// Start-up, reported where navigation will be: what the panel is waiting for, and one
// segment for each of the nine systems.
void drawBootStatus() {
  constexpr int x0 = navLeft + navPad, right = navLeft + navWidth - navPad;
  constexpr int segment = 14, gap = 4, total = checkCount * segment + (checkCount - 1) * gap;
  int done = 0;
  for (const Check& c : checks) done += c.state >= Passed;
  bool trouble = bootReadyAt && bootColour != good;
  if (!bootReadyAt)
    iconWorking(x0 + 7, barUpperBase + 1, ice, frameNow);
  else if (trouble)
    iconCaution(x0 + 7, barUpperBase + 1, amber);
  else
    iconCheck(x0 + 7, barUpperBase + 1, good);
  text(b15s, x0 + 26, barUpperBase, bootHeadline, bootColour, Left, 1.5f);
  // The hint in the room left of the checks: a size down when it is longer, then cut with three dots, never sliced
  // through a letter (the nav panel beside the clock is 480 px).
  {
    int room = right - total - 16 - (x0 + 26);
    if (textWidth(b13, bootHint) <= room)
      text(b13, x0 + 26, barLowerBase, bootHint, dim);
    else
      textFit(b12, x0 + 26, barLowerBase, room, bootHint, dim);
  }
  int sx = right - total;
  label(sx, barUpperBase, trouble ? "TAP FOR DETAILS" : "SYSTEMS", trouble ? amber : dim);
  text(k14, right, barUpperBase, fmt("%d/%d", done, checkCount), dim, Right);
  for (int i = 0; i < checkCount; i++) {
    int x = sx + i * (segment + gap);
    switch (checks[i].state) {
      case Pending: rounded(x, barLowerBase - 7, segment, 4, 2, white, 4); break;
      case Working:
      case Acquiring: {
        // A slow pulse: this one is being worked on.
        unsigned phase = (frameNow / 40 + i * 5) % 32;
        rounded(x, barLowerBase - 7, segment, 4, 2, ice, 10 + (phase < 16 ? phase : 31 - phase));
        break;
      }
      case Passed: rounded(x, barLowerBase - 7, segment, 4, 2, ink, 26); break;
      case Attention: rounded(x, barLowerBase - 7, segment, 4, 2, amber); break;
      case Failed: rounded(x, barLowerBase - 7, segment, 4, 2, danger); break;
    }
  }
}
