#pragma once
// What goes into the blackbox each frame: the readings as the display shows them, the raw
// sensors under them, and an event and a line of text whenever something changes state: a
// source lost or back, a takeoff, an alert, the panel switched to the simulator. The rates
// are by the clock, not the frame (due()), so the log is the same at 30 fps or 42; under 25 frames
// a second the attitude and the raw motion come once a frame. The receiver's epochs and the pod's
// samples are each written once, as they came.
//
// It also keeps this session's summary (Blackbox.h): when it started, how long it flew, the
// highest altitude and speed, the distance and the alerts. Only live sensors count toward it.
namespace blackbox {

// A source that drops out for a moment is counted, not narrated: its lost note waits a second,
// and the blips shorter than that are summed up once a minute. Every change is still an event.
struct Dropout {
  bool seen = false, told = false;
  uint32_t lostAt = 0, longest = 0, since = 0;
  uint16_t blips = 0;
  char why[44] = "";
};
struct Feed {
  uint32_t attAt = 0, airAt = 0, imuAt = 0, envAt = 0, podAt = 0, navAt = 0, magAt = 0;
  uint16_t podSequence = 0;                  // The pod's sample last written.
  uint32_t podBoot = 0, podUpMs = 0;         // The radio's pod: the number of its start, and how long it had been up.
  bool podBootKnown = false;
  uint8_t podBus = 0;                        // The times the pod had started its sensors' bus again, as last said.
  uint8_t podAir = 0, podPower = 0;          // An MK1-B's airspeed pair and power bits, as last noted.
  char podId[18] = "";
  uint32_t gpsKept = 0, skyAt = 0, gpsAidedAt = 0;  // The receiver's epochs written, its sky, its aiding.
  bool gpsLive = false, gpsIntegrity = false, gpsSoftware = false;
  // Last state seen, for the changes.
  bool started = false, podFresh = false, gpsFix = false, attitude = false, airspeed = false, wasLive = true;
  uint8_t altSource = 0;
  Dropout gpsPosition;  // The position from GPS, rather than last known or dead reckoning.
  GpsLinkWatch gpsLink;
  bool drExpired = false, waasIntegrity = true;
  const char* alertText = nullptr;
  uint8_t alertLevel = 0;
  Panl panel{};
  int baro = -1, baroShown = -1;
  uint32_t baroAt = 0;
  Dropout podLink, attitudeSource, airspeedSource;
  bool aligning = false;  // The attitude filter finding the attitude, shown as ALIGNING: not a dropout.
  uint32_t aligningAt = 0;
  bool directorOn = false, lateralLost = false, verticalLost = false;
  uint8_t escape = 0;
  uint8_t airGround = 0, terrainState = 0;
  bool altimeterAdvised = false;
  uint8_t altimeterWhy = 0;      // Why the setting was last not judged (GpsAltitudeCheck::Silence).
  uint8_t driving = 2;           // Driving mode as last noted; 2 before the first note.
  // The airspace told of: which and how (0 none), since when, whether on screen, and for how long it was.
  uint32_t airKey = 0, airToldAt = 0, airStepAt = 0, airShownMs = 0;
  bool airSeen = false;
  char alertDetail[96] = "";     // The line under the alert shown, as last noted.
  uint32_t alertDetailAt = 0;
  char legTo[8] = "";
  // The summary's flight detection.
  bool airborne = false;
  uint32_t fastSince = 0, slowSince = 0, airborneAt = 0, secondAt = 0;
  bool havePoint = false;
  double pointLat = 0, pointLon = 0;
};
inline Feed feed;

inline float orNan(bool ok, float value) {
  return ok ? value : NAN;
}
// Whether a record kept every `period` ms is due, and its next time: from when it was due, not from when
// the frame came round to it. Taken from the frame's own time, a record asked for every 100 ms was written
// every second frame: 8.4 a second on the flight display of the road test, at 17 frames a
// second, and another rate on every page. A record cannot come more often than the frames do, which is
// what the attitude's and the raw motion's 25 a second get on a page drawn more slowly than that.
inline bool due(uint32_t& at, uint32_t now, uint32_t period) {
  if (now - at < period) return false;
  at = now - at >= 2 * period ? now : at + period;
  return true;
}
inline void copyText(char* out, size_t size, const char* in) {
  memset(out, 0, size);
  if (in) strncpy(out, in, size);
}
// A receiver epoch as its GPS record. Before a fix the receiver still reports a place, its last or a
// guess on the way to a fix (at 3,000 ft and 2 km out, in the road test): none of it is kept.
inline Gps gpsRecord(const GpsEpoch& e) {
  Gps g{};
  g.us = e.receivedUs;
  g.status = e.valid ? e.fixType : 1;
  if (e.timeKnown) {
    g.weekMs = e.timeOfWeek;
    g.week = gpsWeekOf(e.year, e.month, e.day, e.hour, e.minute, e.second, e.timeOfWeek);
  }
  g.sats = e.satellites;
  g.hAcc = orNan(e.valid, e.horizontalM);
  g.lat = e.valid ? e.latitude : 0;
  g.lng = e.valid ? e.longitude : 0;
  g.alt = orNan(e.valid, e.altitudeM);
  g.speed = orNan(e.valid, e.speedMs);
  g.course = orNan(e.valid, e.track);
  g.vAcc = orNan(e.valid, e.verticalM);
  g.fix = uint16_t(e.fixType | e.flags << 8);
  return g;
}
// The receiver's sky as its SKY record (NAV-SAT): in view is a signal heard.
inline Sky skyRecord(const CabinGps& gps, uint64_t us) {
  Sky k{};
  k.us = us;
  for (unsigned i = 0; i < gps.skyCount; i++) {
    const GpsSatellite& sat = gps.sky[i];
    if (!sat.cno) continue;
    auto count = [&](uint8_t& view, uint8_t& used) {
      ++view;
      if (sat.used) ++used;
    };
    switch (sat.gnss) {
      case 0: count(k.gpsView, k.gpsUsed); break;
      case 1: count(k.sbasView, k.sbasUsed); break;
      case 2: count(k.galileoView, k.galileoUsed); break;
      case 3: count(k.beidouView, k.beidouUsed); break;
      default: count(k.otherView, k.otherUsed); break;
    }
    // The four strongest, strongest first.
    uint8_t c = sat.cno;
    for (int j = 0; j < 4; j++)
      if (c > k.strongest[j]) {
        uint8_t was = k.strongest[j];
        k.strongest[j] = c;
        c = was;
      }
  }
  k.flags = uint8_t((gps.corrected ? 1 : 0) | (gps.integrityOn ? 2 : 0));
  return k;
}

inline uint8_t altitudeCode(AltitudeSource s) {
  return s == AltitudeSource::Static ? 1 : s == AltitudeSource::Cabin ? 2 : 0;
}

// Flying, landed, and the figures of the summary. Live sensors only.
inline void trackSummary(uint32_t now, const Shown& s) {
  Feed& f = feed;
  if (!live) return;
  bool gpsFast = gps.hasFix() && gps.knots >= 45, gpsSlow = !gps.hasFix() || gps.knots < 25;
  bool iasFast = s.ias && s.iasKt >= fmaxf(40, aircraft.stallKt * .6f), iasSlow = !s.ias || s.iasKt < 30;
  // Driving (drivingMode, PanelState.h): a car's speed is no flight.
  bool fast = !drivingMode && (iasFast || gpsFast), slow = drivingMode || (iasSlow && gpsSlow);
  f.fastSince = fast ? (f.fastSince ? f.fastSince : now | 1) : 0;
  f.slowSince = slow ? (f.slowSince ? f.slowSince : now | 1) : 0;
  Guard g;
  Summary& c = current;
  c.live = 1;
  if (!f.airborne && f.fastSince && now - f.fastSince >= 3000) {
    f.airborne = true;
    f.airborneAt = now;
    c.flights++;
    summaryDirty = true;
  } else if (f.airborne && f.slowSince && now - f.slowSince >= 20000) {
    f.airborne = false;
    summaryDirty = true;
  }
  if (f.airborne && now - f.secondAt >= 1000) {
    f.secondAt = now;
    c.flightSeconds++;
  }
  if (s.alt && lroundf(s.altFt) > c.maxAltFt) c.maxAltFt = lroundf(s.altFt);
  if (s.ias && s.iasKt > c.maxIasKt) c.maxIasKt = uint16_t(lroundf(s.iasKt));
  if (gps.hasFix() && gps.knots > c.maxGsKt) c.maxGsKt = uint16_t(lroundf(gps.knots));
  // Distance over the ground from fixes, in steps of 100 m or more so a parked receiver's
  // wander adds nothing.
  if (gps.hasFix()) {
    if (!f.havePoint) {
      f.havePoint = true;
      f.pointLat = gps.latitude;
      f.pointLon = gps.longitude;
    }
    float step = roughNm(f.pointLat, f.pointLon, gps.latitude, gps.longitude);
    if (step >= .054f && gps.knots >= 5) {
      c.distanceNm += step;
      f.pointLat = gps.latitude;
      f.pointLon = gps.longitude;
    }
  }
}

// True the first time the source is good, for the caller's own note.
inline bool watchDropout(Dropout& d, bool ok, uint32_t now, const char* name, const char* why) {
  bool first = ok && !d.seen;
  if (first) d.seen = true;
  if (!d.since) d.since = now;
  if (d.seen && !ok && !d.lostAt) {
    d.lostAt = now ? now : 1;
    copyText(d.why, sizeof(d.why) - 1, why);
  }
  if (d.lostAt && !ok && !d.told && now - d.lostAt >= 1000) {
    d.told = true;
    logNote("%s lost (%s)", name, d.why);
  }
  if (ok && d.lostAt) {
    uint32_t gap = now - d.lostAt;
    if (d.told) {
      logNote("%s back after %.1f s", name, gap * .001f);
    } else {
      d.blips++;
      if (gap > d.longest) d.longest = gap;
    }
    d.lostAt = 0;
    d.told = false;
  }
  if (now - d.since >= 60000) {
    if (d.blips)
      logNote("%s dropped out %u times for under a second in the last minute, the longest %lu ms", name,
              unsigned(d.blips), (unsigned long)d.longest);
    d.blips = 0;
    d.longest = 0;
    d.since = now;
  }
  return first;
}

// Each change worth a line in the log, said once, when it happens.
inline void noteChanges(uint32_t now, const Shown& s, const PodStatus& pod) {
  Feed& f = feed;
  if (!f.started) {  // The first frame: what is there now is the starting point, not a change.
    f.started = true;
    f.podFresh = pod.fresh();
    f.gpsFix = gps.hasFix();
    f.attitude = s.att;
    f.airspeed = s.ias;
    f.altSource = altitudeCode(altitudeSource);
    f.wasLive = live;
    f.baro = f.baroShown = baroSetting;
    f.directorOn = director.on;
    f.waasIntegrity = gps.wantIntegrity;
    if (s.placeSource == PositionSource::Last) logNote("Position: last known, until a fix");
    return;
  }
  if (live != f.wasLive) {
    f.wasLive = live;
    event(live ? LiveMode : SimMode);
    logNote(live ? "Live sensors" : "Simulator");
  }
  bool podFresh = pod.fresh();
  if (podFresh != f.podFresh) {
    f.podFresh = podFresh;
    event(podFresh ? PodBack : PodLost);
  }
  // With the signal it last had: a link that fades says so before it goes, and a pod that restarts does not.
  // None is said where none was read: the simulator's pod has no radio.
  char reason[44], signal[20] = "";
  if (pod.signalDbm < 0) snprintf(signal, sizeof(signal), ", signal %d dBm", pod.signalDbm);
  snprintf(reason, sizeof(reason), "disconnect reason %d%s", pod.lastDropReason, signal);
  if (watchDropout(f.podLink, podFresh, now, "Pod link", reason)) logNote("Pod link up, rtt %lu ms%s", (unsigned long)pod.rttMs, signal);
  // The pod itself started again: its replies carry a number it draws at each start (Reply::boot), and the
  // number changed. Not the panel's count of its sessions with the pod, which every new join adds to. Said
  // with how long the pod had been up, of the radio's pod whatever the panel flies by, and not of another
  // pod paired in its place.
  {
    const PodStatus& radio = framePod;
    if (strncmp(radio.paired, f.podId, sizeof(f.podId))) {
      copyText(f.podId, sizeof(f.podId) - 1, radio.paired);
      f.podBootKnown = false;
    }
    if (radio.fresh()) {
      const PodLink::Health& h = radio.reply.health;
      bool restarted = f.podBootKnown && radio.reply.boot != f.podBoot;
      if (restarted) {
        event(PodRestarted, int32_t(f.podUpMs / 1000));
        logNote("Pod restarted: it had been up %lu s", (unsigned long)(f.podUpMs / 1000));
      }
      // The pod keeps no log, so its own account of itself is kept here (PodLink::Health): how each start of
      // it came, how many since power came on were asked for by no one (a watchdog, a panic, a brownout) and
      // where its loop was at the last of those, and each time it had to start its sensors' bus again.
      if (restarted || !f.podBootKnown) {
        unsigned long up = radio.reply.podTxMs / 1000;
        // Each line short enough for one record of text.
        if (!h.sent())
          logNote("Pod: up %lu s; it says nothing of its start", up);
        else
          logNote("Pod: up %lu s, started by %s", up, PodLink::resetName(h.resetReason - 1));
        if (h.sent() && h.unasked())
          logNote("Pod: %u unasked start%s since power, its loop then at %s", unsigned(h.unasked()), h.unasked() == 1 ? "" : "s",
                  PodLink::stepName(h.lastStep()));
        if (h.busRecoveries) logNote("Pod: its sensors' bus fell silent, started again %u times", unsigned(h.busRecoveries));
        f.podBus = h.busRecoveries;
      } else if (h.busRecoveries != f.podBus) {
        f.podBus = h.busRecoveries;
        logNote("Pod: its sensors' bus fell silent, started again %u times", unsigned(h.busRecoveries));
      }
      // An MK1-B's own board (PodLink::Board), each time it changes: which airspeed sensor answers, its cell
      // low or not with the voltage, and its laser's switch. With nothing kept, a flight's log said only that
      // the airspeed or the laser had gone.
      const PodLink::Board& b = radio.reply.board;
      if (b.mk1b()) {
        // Which answers, not whether both do: past the second's range the first alone is as it should be, and
        // every pass through 93 kt would write a line.
        static const char* const air[] = {"neither answers", "the first answers", "the first answers",
                                          "the second answers for the first", "neither: they disagree"};
        static const uint8_t which[] = {0, 1, 1, 2, 3};
        uint8_t power = b.power & (PodLink::LaserPowered | PodLink::CellLow | PodLink::CellRead | PodLink::OnUsb);
        if (restarted || !f.podBootKnown || which[b.airState] != which[f.podAir]) logNote("Pod airspeed sensors: %s", air[b.airState]);
        if (restarted || !f.podBootKnown || power != f.podPower)
          logNote("Pod cell %s%s, laser switch %s", b.cellRead() ? fmt("%.2f V", b.cellVolts()) : "not read",
                  power & PodLink::CellLow ? " low" : "", power & PodLink::LaserPowered ? "on" : "off");
        f.podAir = b.airState;
        f.podPower = power;
      }
      f.podBoot = radio.reply.boot;
      f.podBootKnown = true;
      f.podUpMs = radio.reply.podTxMs;
    }
  }
  {
    char line[256];
    if (f.gpsLink.step(gps, now, line, sizeof(line))) logNote("%s", line);
  }
  bool fix = gps.hasFix();
  if (fix != f.gpsFix) {
    f.gpsFix = fix;
    event(fix ? GpsFix : GpsLost, fix ? gps.fixType : 0);
    if (fix)
      logNote("GPS %s fix, %u satellites", gps.fixType == 2 ? "2D" : "3D", gps.satellites);
    else
      logNote("GPS fix lost (%s)", gps.status());
  }
  // Where the position comes from (Position.h): a fix that flickers indoors is summed once a
  // minute, not noted at every change. Then the WAAS integrity setting.
  const char* instead = s.placeSource == PositionSource::Last            ? "last known position"
                        : s.placeSource == PositionSource::DeadReckoning ? "dead reckoning"
                                                                         : "no position";
  if (watchDropout(f.gpsPosition, s.placeSource == PositionSource::Gps, now, "GPS position", instead))
    logNote("Position from GPS");
  if (positionKeeper.expired != f.drExpired) {
    f.drExpired = positionKeeper.expired;
    if (f.drExpired) logNote("Dead reckoning ran out: no position");
  }
  if (gps.wantIntegrity != f.waasIntegrity) {
    f.waasIntegrity = gps.wantIntegrity;
    logNote(gps.wantIntegrity ? "WAAS integrity on" : "WAAS integrity off");
  }
  // What the receiver was told and what it is (CabinGps.cpp): WAAS integrity in the air, the panel's last
  // position for a receiver that had lost its own, and its software, once.
  if (gps.integrityOn != f.gpsIntegrity) {
    f.gpsIntegrity = gps.integrityOn;
    logNote(gps.integrityOn ? "GPS told to use WAAS integrity" : "GPS told to leave WAAS integrity");
  }
  if (gps.aidedAt != f.gpsAidedAt) {
    f.gpsAidedAt = gps.aidedAt;
    if (gps.aidedAt)
      logNote("GPS given the last known position, %.4f %.4f", gps.aidLatitude, gps.aidLongitude);
  }
  if (gps.software[0] && !f.gpsSoftware) {
    f.gpsSoftware = true;
    logNote("GPS receiver %s", gps.software);
  }
  // The simulator's sensors go through the same processing as the cabin's: their dropouts are
  // recorded alike, so a simulated flight's log reads as a real one's would.
  if (s.att != f.attitude) {
    f.attitude = s.att;
    event(s.att ? AttitudeBack : AttitudeLost);
  }
  if (s.ias != f.airspeed) {
    f.airspeed = s.ias;
    event(s.ias ? AirspeedBack : AirspeedLost);
  }
  // Aligning (AttitudeFilter::aligning) is the filter finding the attitude, which a turn or a hand moving the
  // unit before it has been still 2 s holds off: noted as itself. In the road test it was counted
  // as the attitude dropping out, eight times in a minute, and read as a failing sensor.
  if (s.attAligning != f.aligning) {
    f.aligning = s.attAligning;
    if (f.aligning)
      f.aligningAt = now ? now : 1;
    else if (f.aligningAt)
      logNote("Attitude aligned after %.1f s", (now - f.aligningAt) * .001f);
  }
  if (watchDropout(f.attitudeSource, s.att || s.attAligning, now, "Attitude", "no attitude")) logNote("Attitude up");
  if (watchDropout(f.airspeedSource, s.ias, now, "Airspeed", iasState)) logNote("Airspeed up");
  // With what it was judged by: the speeds and the height then, and the flying speed. On the road test
  // the log gave neither the height (AIR's AGL is the laser's alone) nor the speed that counts as flying,
  // and why a car was airborne 94 s after reaching 50 kt, and not at once, could only be guessed.
  if (uint8_t(airGroundState.state) != f.airGround) {
    f.airGround = uint8_t(airGroundState.state);
    if (airGroundState.state != AirGround::Unknown) {
      char height[24] = "no height";
      if (s.heightSource != HeightSource::None && isfinite(s.heightFt)) snprintf(height, sizeof(height), "height %.0f ft", float(s.heightFt));
      logNote("%s: IAS %.0f kt, GS %.0f kt, %s, flying speed %.0f kt",
              airGroundState.state == AirGround::Airborne ? "Airborne" : "On the ground", orNan(s.ias, s.iasKt),
              orNan(s.gs, s.gsKt), height, airGroundState.flyingKt);
    }
  }
  // Driving mode, at the start whichever way it is and at each change: it decides whether the panel can be
  // airborne and whether the ground ahead is watched. Off, nothing said so, and a drive with it forgotten
  // read as two flights.
  if (uint8_t(drivingMode) != f.driving) {
    f.driving = uint8_t(drivingMode);
    logNote(drivingMode ? "Driving mode on: never airborne, no terrain alerts" : "Driving mode off");
  }
  // The airspace told of (the strip on the flight display, the chip on the map): each telling in its words
  // as it began, whether it is on the screen or waiting under an alert or another page, and its end, with how
  // long it was told and how long of that it was on screen. None of it was in a log: what a drive had been
  // told, and for how long, had to be worked out by replaying it.
  if (airMap && airMap->store) {
    const airspace::Watch& w = airMap->watch;
    bool told = w.on && w.fade > 0, seen = told && airspaceSeen();
    uint32_t key = told ? (w.entry.record << 2 | uint32_t(w.stage)) + 1 : 0;
    if (f.airKey && f.airSeen) f.airShownMs += now - f.airStepAt;
    f.airStepAt = now;
    bool another = !f.airKey || !key || (key - 1) >> 2 != (f.airKey - 1) >> 2;
    auto hidden = []() {
      return alerts.text ? alerts.text : page != Instrument ? "another page is open" : "the director's card, the menu or the glide's word";
    };
    if (key != f.airKey) {
      if (f.airKey && another)
        logNote("Airspace no longer told: told %.1f s, on screen %.1f s", (now - f.airToldAt) * .001f, f.airShownMs * .001f);
      if (another) f.airToldAt = now, f.airShownMs = 0;
      if (key && seen)
        logNote("Airspace told: %s", airMap->saying);
      else if (key)
        logNote("Airspace told, not on screen (%s): %s", hidden(), airMap->saying);
      f.airKey = key;
      f.airSeen = seen;
    } else if (key && seen != f.airSeen) {
      f.airSeen = seen;
      if (seen)
        logNote("Airspace on screen: %s", airMap->saying);
      else
        logNote("Airspace off screen: %s", hidden());
    }
  }
  // Terrain alerting lost or back in the air (TerrainNotice), and why. For the GPS altitude check, by how
  // much: with the GPS and AIR records' two altitudes, what its provisional limit is set from.
  if (uint8_t(terrainNotice.state) != f.terrainState) {
    f.terrainState = uint8_t(terrainNotice.state);
    const GpsAltitudeCheck& c = gpsAltitudeCheck;
    if (terrainNotice.owes("TERRAIN AVAILABLE"))
      logNote("Terrain alerting available");
    else if (terrainNotice.state != TerrainNotice::Available &&
             terrainNotice.why == TerrainNotice::GpsAltitudeDoubted)
      logNote("Terrain alerting not available: GPS altitude %+.0f ft from the altimeter, %s", c.differenceFt,
              c.growing || c.moved
                  ? "moved"
                  : fmt("as if set to %d.%02d", c.impliedSetting / 100, c.impliedSetting % 100));
    else if (terrainNotice.state != TerrainNotice::Available)
      logNote("Terrain alerting %s: %s", terrainNotice.state == TerrainNotice::Failed ? "failed" : "not available",
              TerrainNotice::reason(terrainNotice.why));
  }
  // The altimeter's setting judged off against GPS altitude (CHECK ALTIMETER), by how much and what GPS
  // suggests: the provisional limit is set from these and the two altitudes.
  if (gpsAltitudeCheck.settingOff != f.altimeterAdvised) {
    const GpsAltitudeCheck& c = gpsAltitudeCheck;
    f.altimeterAdvised = c.settingOff;
    if (c.settingOff && c.suggested)
      logNote("Check altimeter: GPS altitude %+.0f ft from it for 30 s, limit %.0f ft, ISA %+.0f C; GPS suggests %d.%02d",
              c.steadyFt, c.limitFt, c.deviationC, c.suggested / 100, c.suggested % 100);
    else if (c.settingOff)
      logNote("Check altimeter: GPS altitude %+.0f ft from it for 30 s, limit %.0f ft, ISA %+.0f C; no setting, good to %d.%02d",
              c.steadyFt, c.limitFt, c.deviationC, c.suggestBound / 100, c.suggestBound % 100);
    else if (c.why != GpsAltitudeCheck::Judging) {
      // Not the same as agreeing: the check has stopped judging, and the setting may be as far off as it was.
      logNote("Altimeter setting no longer judged: %s", GpsAltitudeCheck::reason(c.why));
      // Told, so its end is told too (below), however soon it comes. A reason gone within 5 s left the log
      // saying the setting was not judged when it was, and a CHECK ALTIMETER followed with nothing between.
      f.altimeterWhy = uint8_t(c.why);
    } else if (!isfinite(c.steadyFt))
      logNote("Altimeter setting judged afresh: a new setting, or GPS altitude lost");
    else
      logNote("Altimeter agrees with GPS altitude: %+.0f ft from it, limit %.0f ft", c.steadyFt, c.limitFt);
  }
  // Why the setting is not judged, each change that has held 5 s (few satellites and the geometry flicker):
  // while it is not, no CHECK ALTIMETER can come, and a log that says nothing reads as an altimeter that agrees.
  {
    static uint8_t wanted = 0;
    static uint32_t wantedAt = 0;
    uint8_t why = uint8_t(gpsAltitudeCheck.why);
    if (why != wanted) wanted = why, wantedAt = now;
    if (wanted != f.altimeterWhy && now - wantedAt >= 5000) {
      f.altimeterWhy = wanted;
      if (wanted == GpsAltitudeCheck::Judging)
        logNote("Altimeter setting judged against GPS altitude");
      else
        logNote("Altimeter setting not judged: %s", GpsAltitudeCheck::reason(GpsAltitudeCheck::Silence(wanted)));
    }
  }
  // The flight director's reversions and what ended them, so a log says why the bars changed.
  bool lateralLost = director.on && director.lateralRevertedAt, verticalLost = director.on && director.verticalRevertedAt;
  if (lateralLost != f.lateralLost) {
    f.lateralLost = lateralLost;
    if (director.on) logNote(lateralLost ? "FD lateral source lost: %s" : "FD lateral: %s", director.lateralName());
  }
  if (verticalLost != f.verticalLost) {
    f.verticalLost = verticalLost;
    if (director.on) logNote(verticalLost ? "FD vertical source lost: %s" : "FD vertical: %s", director.verticalName());
  }
  // The escape from the ground ahead, which way it went, and what was selected after it.
  uint8_t escape = director.escaping() ? uint8_t(director.escape) : 0;
  if (escape != f.escape) {
    if (escape == FlightDirector::EscapeClimb)
      logNote("FD terrain escape: climb");
    else if (escape == FlightDirector::EscapeTurn)
      logNote("FD terrain escape: turn %s to %03d", director.escapeSide < 0 ? "left" : "right",
              int(lroundf(director.escapeHeading)) % 360);
    else if (director.on)
      logNote("FD terrain escape over: %s %03d, %d ft", director.lateralName(), int(lroundf(director.selectedHeading)) % 360,
              director.selectedAltitude);
    f.escape = escape;
  }
  uint8_t source = altitudeCode(altitudeSource);
  if (source != f.altSource) {
    f.altSource = source;
    event(AltitudeChange, source);
    logNote("Altitude from %s", altitudeSourceLabel(altitudeSource));
  }
  // The altimeter setting, once the knob has been still for two seconds.
  if (baroSetting != f.baro) {
    f.baro = baroSetting;
    f.baroAt = now;
  } else if (f.baro != f.baroShown && now - f.baroAt >= 2000) {
    f.baroShown = f.baro;
    logNote("Altimeter %d.%02d inHg", f.baro / 100, f.baro % 100);
  }
  if (director.on != f.directorOn) {
    f.directorOn = director.on;
    logNote(director.on ? "Flight director on" : "Flight director off");
  }
  const char* to = leg.active ? leg.to.ident : "";
  if (strncmp(to, f.legTo, sizeof(f.legTo))) {
    copyText(f.legTo, sizeof(f.legTo), to);
    if (*to)
      logNote("%s %s", leg.planIndex >= 0 ? "Leg to" : "Direct to", to);
    else
      logNote("Leg ended");
  }
  // Takeoff and landing, from the summary's detection.
  static bool wasAirborne = false;
  if (f.airborne != wasAirborne) {
    wasAirborne = f.airborne;
    if (f.airborne) {
      event(Takeoff);
      logNote("Takeoff");
    } else {
      uint32_t seconds = (now - f.airborneAt) / 1000;
      event(Landing, int32_t(seconds));
      logNote("Landing after %lu:%02lu", (unsigned long)(seconds / 60), (unsigned long)(seconds % 60));
    }
  }
}

// The line under the alert shown (alertDetail, FlightScreen.h), as a note: at the alert's start, and again
// when its words have changed and 5 s have passed, so the figures an alert stood on (the clearance, the feet
// off the altitude, what GPS suggests) are in the log without a line a frame. The ALRT record has the name alone.
inline void noteAlertDetail(Feed& f, uint32_t now, bool onset) {
  if (!alerts.text) {
    f.alertDetail[0] = 0;
    return;
  }
  const char* d = alertDetail();
  if (!d || !*d || !strcmp(d, f.alertDetail) || (!onset && now - f.alertDetailAt < 5000)) return;
  copyText(f.alertDetail, sizeof(f.alertDetail), d);
  f.alertDetailAt = now;
  logNote("%s: %s", alerts.text, d);
}

// Call once a frame, after prepareFrame(): the display's state is settled then.
inline void recordFrame(uint32_t now) {
  if (!ring.data) return;
  Feed& f = feed;
  const Shown& s = shown;
  // The pod the panel flies by, as the phone is sent: under the simulator, the radio's pod is silent and
  // a session's log had the simulator's flight with no pod in it, so a replay of it never had the static
  // port.
  const PodStatus& pod = live ? framePod : simSensors.pod;
  uint64_t us = micros64();
  noteChanges(now, s, pod);
  trackSummary(now, s);
  {
    Guard g;
    current.seconds = now / 1000;
  }
  if (gps.hasTime() && gps.hasDate()) noteStart(gps.year, gps.month, gps.day, gps.hour, gps.minute, gps.second, now / 1000);

  if (due(f.attAt, now, 40)) {
    Att a{us,
          orNan(s.att, s.bank),
          orNan(s.att, s.pitch),
          orNan(s.hdg, s.heading),
          orNan(s.turn, s.turnRate),
          orNan(s.load, s.g),
          orNan(s.slip, s.slipDeg),
          cabin.ahrsTrust,
          uint8_t(s.hdg && s.headingMagnetic)};
    write<AttType>(a);
  }
  if (due(f.airAt, now, 100)) {
    Air a{us,
          orNan(s.ias, s.iasKt),
          orNan(s.tas, s.tasKt),
          orNan(s.alt, s.altFt),
          orNan(s.vs, s.vsFpm),
          float(s.agl.feet),
          orNan(s.gs, s.gsKt),
          orNan(s.trk, s.track),
          baroSetting * .01f,
          altitudeCode(altitudeSource)};
    write<AirType>(a);
  }
  if (due(f.imuAt, now, 40)) {
    bool acc = freshSample(cabin.accelAt, 550), gyr = freshSample(cabin.gyroAt, 550), mag = freshSample(cabin.fieldAt, 550);
    Imu m{us, {}, {}, {}, cabin.magQuality, cabin.fieldQuality};
    for (int k = 0; k < 3; k++) {
      m.acc[k] = orNan(acc, cabin.accel[k]);
      m.gyr[k] = orNan(gyr, cabin.gyro[k]);
      m.mag[k] = orNan(mag, cabin.field[k]);
    }
    write<ImuType>(m);
  }
  if (due(f.magAt, now, 200)) {
    bool kept = compassInstall.valid(), raw = freshSample(cabin.rawFieldAt, 550);
    Mag g{us,
          orNan(freshSample(cabin.magAt, 550), cabin.magAccuracy),
          fieldCheck.horizontalRatio * 100,
          fieldCheck.verticalRatio * 100,
          uint8_t(fieldCheck.vouched),
          uint8_t(cabinHeading.source),
          fieldCheck.high - fieldCheck.low,
          kept ? installedHeading.degrees : NAN,
          uint8_t(compassSwing && compassSwing->active ? 3 : !kept ? 0 : installedHeading.magnetic ? 2 : 1),
          kept ? installedHeading.horizontalRatio * 100 : NAN,
          kept ? installedHeading.verticalRatio * 100 : NAN,
          {orNan(raw, cabin.rawField[0]), orNan(raw, cabin.rawField[1]), orNan(raw, cabin.rawField[2])}};
    write<MagType>(g);
    const compass::HeadingFusion& h = headingFusion;
    bool air = h.windActive;
    Hdg d{us,
          h.degrees,
          isfinite(h.degrees) ? h.sigma : NAN,
          uint8_t(h.source),
          uint8_t(h.verdict),
          h.compassRaw,
          h.compassCorrected,
          h.gpsHeading,
          h.apart,
          h.compassRef.valid() ? h.compassRef.nis : NAN,
          h.gpsRef.valid() ? h.gpsRef.nis : NAN,
          h.deviationWorst(),
          air ? h.windN : NAN,
          air ? h.windE : NAN,
          air ? h.airKt : NAN};
    write<HdgType>(d);
  }
  // Every receiver epoch once, as it was read: at 5 Hz two can come in one frame, and writing only the
  // frame's latest lost one in fourteen in the road test. From the simulator's receiver or the
  // cabin's, whichever the panel flies by: at a change, from the next one on.
  if (live != f.gpsLive) {
    f.gpsLive = live;
    f.gpsKept = gps.kept;
  }
  if (gps.kept - f.gpsKept > CabinGps::epochCapacity)  // Fallen behind, or a receiver started again.
    f.gpsKept = gps.kept > CabinGps::epochCapacity ? gps.kept - CabinGps::epochCapacity : 0;
  while (f.gpsKept != gps.kept) {
    const GpsEpoch& e = gps.epochs[f.gpsKept++ % CabinGps::epochCapacity];
    write<GpsType>(gpsRecord(e));
    // What else the receiver said of the epoch, which the altimeter setting check and the heading go by: a
    // replay had to make them up, and its PDOP of none kept CHECK ALTIMETER from ever coming.
    write<GpaType>(Gpa{e.receivedUs, e.pdop, e.speedAccuracyMs, e.courseAccuracy, e.climbMs});
  }
  if (gps.skyAt != f.skyAt) {
    f.skyAt = gps.skyAt;
    if (gps.skyAt) write<SkyType>(skyRecord(gps, us));
  }
  // At the barometers' own 10 Hz: kept once a second, a replay drew the pressures between records and
  // its vertical speed was up to 130 fpm off in a fast manoeuvre. 37 bytes a record, about a seventh more
  // log.
  if (due(f.envAt, now, 100)) {
    bool cabinBaro = freshSample(pressure.at, 1200), podBaro = pod.has(PodLink::Pressure);
    Env e{us, orNan(cabinBaro, pressure.hPa), orNan(cabinBaro, pressure.temperatureC),
          orNan(podBaro, pod.reply.pressurePa * .01f), orNan(podBaro, pod.reply.temperatureCentiC * .01f),
          freshSample(light.at, 1000) ? light.counts : uint16_t(0),
          // The SHT41's alone: a stand-in's figure is worked out from the chip temperatures logged beside it.
          orNan(airTemp.source == AirTempSource::Probe, outsideAirC), outsideHumidity};
    write<EnvType>(e);
  }
  // Once for each sample the pod made, ten a second (its sequence moves on with each): the pitot's
  // pressure and counts and the laser's range as the pod read them, none twice and none passed over while
  // the frames come faster than the samples. Twice a second it was, and the airspeed's smoothing and its
  // static port's error could not be worked out again from a log (the road test). And
  // twice a second while no new sample comes, so a silent link is still told. 35 bytes a record, about a
  // tenth more log.
  bool podSample = pod.fresh() && pod.reply.sequence != f.podSequence && now - f.podAt >= 40;
  if (podSample || now - f.podAt >= 500) {
    f.podAt = now;
    f.podSequence = pod.reply.sequence;
    const auto& r = pod.reply;
    bool decoded = pod.pitotDecoded();
    uint8_t sensors = 0;
    for (PodLink::Sensor each : {PodLink::Pressure, PodLink::Range, PodLink::Airspeed, PodLink::AirTemp})
      if (pod.has(each)) sensors |= each;
    // An answer taken in after `now` was read is no age at all: the difference wrapped, and one record in fifty
    // of the road test said 65535 ms with the pod answering twenty times a second.
    uint32_t answered = pod.lastAnswerAt, age = now - answered;
    if (int32_t(age) < 0) age = 0;
    Pod p{us,
          uint8_t(pod.fresh()),
          sensors,
          pod.knownSensors,
          uint16_t(pod.rttMs > 65535 ? 65535 : pod.rttMs),
          uint16_t(pod.outages > 65535 ? 65535 : pod.outages),
          orNan(pod.has(PodLink::Range), r.rangeDm * .1f),
          uint16_t(decoded ? PodLink::pitotCounts(r.diag) : 0),
          orNan(decoded, r.differentialPa),
          r.sequence,
          uint16_t(answered && age < 65535 ? age : 65535),
          int8_t(pod.signalDbm < -128 ? -128 : pod.signalDbm > 0 ? 0 : pod.signalDbm)};
    write<PodType>(p);
  }
  if (due(f.navAt, now, 500)) {
    Nav n{};
    n.us = us;
    n.leg = leg.active ? (leg.planIndex >= 0 ? 2 : 1) : 0;
    if (leg.active) copyText(n.waypoint, sizeof(n.waypoint), leg.to.ident);
    n.nm = orNan(navNow.valid, navNow.nm);
    n.bearing = orNan(navNow.valid, navNow.bearing);
    n.desiredTrack = orNan(navNow.valid, navNow.desiredTrack);
    n.crossTrackNm = orNan(navNow.valid, navNow.crossTrackNm);
    n.director = director.on;
    n.selectedHeading = director.selectedHeading;
    n.selectedAlt = director.selectedAltitude;
    n.selectedVs = int16_t(lroundf(director.rateTarget));  // The rate being flown for: 0 in FLC.
    write<NavType>(n);
  }
  // The alert shown: each change, and the count of each onset for the summary.
  if (alerts.text != f.alertText || uint8_t(alerts.level) != f.alertLevel) {
    bool onset = alerts.text && (!f.alertText || strcmp(alerts.text, f.alertText));
    f.alertText = alerts.text;
    f.alertLevel = uint8_t(alerts.level);
    Alrt a{us, uint8_t(alerts.level), uint8_t(alerts.terrain), {}};
    copyText(a.text, sizeof(a.text), alerts.text);
    write<AlrtType>(a);
    if (onset && live) {
      Guard g;
      if (alerts.level == PanelAlerts::Warning) current.warnings++;
      if (alerts.level == PanelAlerts::Caution) current.cautions++;
    }
    if (onset) f.alertDetail[0] = 0;
    noteAlertDetail(f, now, onset);
  } else
    noteAlertDetail(f, now, false);
  Panl p{us, uint8_t(live), uint8_t(page), uint8_t(tab), uint8_t(paused), uint8_t(brightness), uint8_t(soundLevel)};
  if (memcmp(&p.live, &f.panel.live, sizeof(Panl) - sizeof(p.us))) {
    f.panel = p;
    write<PanlType>(p);
  }
}

// Every three seconds, from the sketch's status line.
inline void recordPerf(float fps, float drawMs, float worstMs, float stepMs, uint32_t heap, uint32_t largest, uint32_t psram) {
  uint32_t worst = writeWorstMs;
  writeWorstMs = 0;
  uint64_t dropped;
  {
    Guard g;
    dropped = ring.dropped;
  }
  Perf p{micros64(), fps, drawMs, worstMs, stepMs, heap, largest, psram, uint32_t(dropped), used(), uint32_t(cardBytes),
         uint16_t(worst > 65535 ? 65535 : worst)};
  write<PerfType>(p);
}
// With it: how the links are, and the chip. A drive's log could not say whether the attitude sensor's lost reports
// were noise, overruns or the sensor's own restarts, nor which of jamming and spoofing the receiver reported.
inline void recordHealth(uint32_t frames, uint32_t rejected, uint32_t overflows, uint32_t ringFull, uint32_t lineErrors,
                         uint32_t ownResets, uint8_t phones, float chipC) {
  write<HlthType>(Hlth{micros64(), frames, rejected, overflows, ringFull, lineErrors, ownResets,
                       uint8_t(gps.securityKnown() ? gps.jamming : 0), uint8_t(gps.securityKnown() ? gps.spoofing : 0), phones, chipC});
}

}  // namespace blackbox
