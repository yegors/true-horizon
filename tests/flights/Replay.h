#pragma once
// Replays (tools/replay.sh): a blackbox the panel recorded, its sensors' records fed back through the
// panel's processing at the times they came, as the cabin's sensors and the pod's replies, and every
// monitor above watching. What the panel does with them now is the flight's timeline; what it did then
// is the log's own (tools/blackbox.py replay writes both), and tools/flightdiff.py sets them side by side.
//
// What the log holds decides what is replayed. The attitude is the attitude sensor's processing as the
// panel showed it (ATT, at the frame rate), set as the cabin sensor's output: the log keeps the raw
// reports only at the frame rate, too few for ImuProcessing. GPS fixes are whole (GPS), at their 5 Hz. The
// cabin and pod static pressures (ENV) are kept at the sensors' 10 Hz; an older log's, once a second, are
// drawn between its records. The pod's replies are rebuilt from what the log says of them: its sensors, the pitot counts and
// the laser (POD, twice a second), the airspeed (AIR), and the holes in the link: a POD record's age of
// the last answer, and each time the panel then lost the airspeed or the pod, from as long before as it
// then held a reading (the airspeed for 650 ms before db91d8e, the pod for 3.5 s) until it was back.
//   .build/Flights <terrain> <out> - replay=<out>/<name>.feed[,...]
namespace replay {

struct Record {
  uint32_t ms;
  std::string type;
  std::vector<std::string> values;
};
struct Feed {
  std::map<std::string, std::map<std::string, int>> columns;  // Each type's fields, by name.
  std::vector<Record> records;
  std::vector<std::pair<uint32_t, uint32_t>> holes;  // No pod reply from the first to the second, log ms.
  float get(const Record& r, const char* field) const {
    auto t = columns.find(r.type);
    if (t == columns.end()) return NAN;
    auto f = t->second.find(field);
    if (f == t->second.end() || f->second >= int(r.values.size())) return NAN;
    return strtof(r.values[f->second].c_str(), nullptr);
  }
  // In full: a GPS time of week in milliseconds is past a float's 24 bits.
  double getWhole(const Record& r, const char* field) const {
    auto t = columns.find(r.type);
    if (t == columns.end()) return NAN;
    auto f = t->second.find(field);
    if (f == t->second.end() || f->second >= int(r.values.size())) return NAN;
    return strtod(r.values[f->second].c_str(), nullptr);
  }
  bool has(const char* type, const char* field) const {
    auto t = columns.find(type);
    return t != columns.end() && t->second.count(field);
  }
  bool load(const std::string& file) {
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
      std::vector<std::string> parts;
      size_t at = 0;
      for (size_t tab; (tab = line.find('\t', at)) != std::string::npos; at = tab + 1)
        parts.push_back(line.substr(at, tab - at));
      parts.push_back(line.substr(at));
      if (parts.size() < 2) continue;
      if (parts[0][0] == '#') {
        auto& c = columns[parts[0].substr(1)];
        for (size_t i = 1; i < parts.size(); i++) c[parts[i]] = int(i - 1);
        continue;
      }
      records.push_back({uint32_t(strtoul(parts[0].c_str(), nullptr, 10)), parts[1],
                         std::vector<std::string>(parts.begin() + 2, parts.end())});
    }
    // The holes the log shows.
    uint32_t lostAt = 0, podLostAt = 0;
    bool lost = false, podLost = false;
    for (auto& r : records) {
      if (r.type == "POD" && get(r, "Conn") > 0 && get(r, "Age") >= 100)
        holes.push_back({r.ms - uint32_t(get(r, "Age")), r.ms});
      if (r.type != "EV") continue;
      int id = int(get(r, "Id"));
      if (id == 19) lost = true, lostAt = r.ms;  // Airspeed lost (tools/blackbox.py EVENTS).
      if (id == 20 && lost) lost = false, holes.push_back({lostAt > 650 ? lostAt - 650 : 0, r.ms});
      if (id == 12) podLost = true, podLostAt = r.ms;  // Pod lost.
      if (id == 13 && podLost)
        podLost = false, holes.push_back({podLostAt > 3500 ? podLostAt - 3500 : 0, r.ms});
    }
    return !records.empty();
  }
  bool inHole(uint32_t ms) const {
    for (auto& h : holes)
      if (ms >= h.first && ms < h.second) return true;
    return false;
  }
  // A field of the records of `type` at `ms`, drawn straight between the one before and the one after that
  // hold it. A record without it is the panel's then not having it (a hole in the link, which the holes
  // replay), not the sensor's: the sensor's own reading went on.
  float between(const char* type, const char* field, uint32_t ms) const {
    const Record *before = nullptr, *after = nullptr;
    for (auto& r : records) {
      if (r.type != type || !isfinite(get(r, field))) continue;
      if (r.ms <= ms)
        before = &r;
      else {
        after = &r;
        break;
      }
    }
    if (!before) return NAN;
    float a = get(*before, field);
    if (!after) return a;
    float b = get(*after, field), k = float(ms - before->ms) / float(after->ms - before->ms);
    return isfinite(a) && isfinite(b) ? a + (b - a) * k : NAN;
  }
};

Feed feed;
size_t next = 0;
uint32_t base = 0;  // The host's millis() at the log's start.
PodReplies replies;
PodLink::Reply latest{};
uint32_t nextExchange = 0, nextSample = 0;
bool linkUp = false, airspeedOn = false, rangeOn = false;
float iasKt = NAN, rangeM = NAN, gpsAltM = NAN, gsKt = NAN;
uint32_t gpsAltAt = 0;
double gpsAltGms = NAN;  // The receiver's time of that altitude, ms of the week, from a log that has it.
uint16_t pitotCounts = 0;
// Then and now: the panel's altitude and vertical speed as recorded, against what it shows now.
float thenAlt = NAN, thenVs = NAN, thenIas = NAN, worstAltFt = 0, worstVsFpm = 0;
int altCompared = 0, iasThenLost = 0, iasNowLost = 0, sourceThen = 0, sourceNow = 0;

FILE* air = nullptr;  // <output folder>/<name>-air.tsv: then and now, at each AIR record.
uint32_t logMs(uint32_t now) {
  return now - base;
}
void apply(const Record& r, uint32_t now) {
  const Feed& f = feed;
  if (r.type == "ATT") {
    float roll = f.get(r, "Roll"), pitch = f.get(r, "Pitch"), yaw = f.get(r, "Yaw");
    if (isfinite(roll) && isfinite(pitch)) {
      hand.bank = roll;
      hand.pitch = pitch;
      hand.poseAt = hand.accelAt = hand.gyroAt = now;
      hand.totalG = isfinite(f.get(r, "G")) ? f.get(r, "G") : 1;
      hand.ahrsTrust = f.get(r, "Trust");
      if (isfinite(f.get(r, "Turn"))) hand.turnRate = f.get(r, "Turn"), hand.turnAt = now;
      // An aircraft on its wheels sits within 10 degrees of level in roll and 15 in pitch (a tailwheel's
      // is 12): a panel tilted past that is being handled on the bench, and the ground monitor is not for it.
      flight.wheels = fabsf(roll) < 10 && fabsf(pitch) < 15 && !(gsKt >= 30);
    }
    if (isfinite(yaw)) {
      hand.yaw = hand.magnetic = yaw;
      hand.magHorizontal = true;
      hand.magAt = now;
      if (f.get(r, "HdgM") < 1) hand.magQuality = 0;
    }
  } else if (r.type == "IMU") {
    const char* names[] = {"AccX", "AccY", "AccZ", "GyrX", "GyrY", "GyrZ"};
    for (int k = 0; k < 3; k++) {
      if (isfinite(f.get(r, names[k]))) hand.accel[k] = f.get(r, names[k]);
      if (isfinite(f.get(r, names[k + 3]))) hand.gyro[k] = f.get(r, names[k + 3]);
    }
    hand.magQuality = uint8_t(f.get(r, "MagQ"));
    hand.fieldQuality = uint8_t(f.get(r, "FldQ"));
  } else if (r.type == "GPS") {
    int status = int(f.get(r, "Status"));
    CabinGps& g = cabinGps;
    g.bytes += 100, g.lastByte = now, g.frames++;
    g.packets++, g.updated = now;
    // A log with the receiver's own fields (Fix) has its time of week in GMS, each epoch's own; an older
    // one has the frame's whole UTC second there, and the times the records were written are the epochs'.
    bool own = f.has("GPS", "Fix");
    double gms = f.getWhole(r, "GMS");
    g.epoch = own && gms > 0 ? uint32_t(gms) : now;
    g.valid = status >= 2;
    g.fixType = uint8_t(status >= 2 ? status : 0);
    g.fixFlags = own ? uint8_t(int(f.get(r, "Fix")) >> 8) : uint8_t(g.valid);
    g.satellites = uint8_t(f.get(r, "NSats"));
    g.latitude = f.get(r, "Lat");
    g.longitude = f.get(r, "Lng");
    float altM = f.get(r, "Alt"), speed = f.get(r, "Spd");
    // The climb between this epoch and the last: by the receiver's clock where the log has it, as two
    // epochs read in one frame were written at one time.
    double ms = own && gms > 0 && isfinite(gpsAltGms) ? fmod(gms - gpsAltGms + 604800000.0, 604800000.0)
                                                      : double(now - gpsAltAt);
    g.climbFpm = isfinite(gpsAltM) && isfinite(altM) && g.valid && ms > 0
                     ? float((altM - gpsAltM) / .3048f * 60000.0 / ms)
                     : 0;
    gpsAltM = altM, gpsAltAt = now, gpsAltGms = own && gms > 0 ? gms : NAN;
    g.altitudeFt = altM / .3048f;
    g.knots = speed * 1.943844f;
    g.track = f.get(r, "GCrs");
    g.courseAccuracy = speed > 1 ? 5 : 180;
    g.horizontalAccuracyM = f.get(r, "HAcc");
    g.verticalAccuracyFt = f.get(r, "VAcc") / .3048f;
    g.speedAccuracyKt = .2f;
    // The receiver's dilution of precision, which the altimeter setting check does not judge over 3: the
    // GPA record's, which follows (below). A log from before that record has none: not a number, which the
    // check takes as nothing to go by, where the receiver's 0 (none given yet) silenced CHECK ALTIMETER for
    // the whole of a replay.
    if (!f.has("GPA", "PDop")) g.pdop = NAN;
    gsKt = g.valid ? g.knots : NAN;
    flight.forward = g.valid ? speed : 0;
    g.keepEpoch(ubxReadUs());
  } else if (r.type == "POD") {
    // The sensors the pod has (Known): which of them the panel then had (Sens) is the holes' to say.
    linkUp = f.get(r, "Conn") > 0;
    int sensors = int(f.get(r, "Known"));
    airspeedOn = sensors & PodLink::Airspeed;
    rangeOn = sensors & PodLink::Range;
    if (isfinite(f.get(r, "Range"))) rangeM = f.get(r, "Range");
    if (f.get(r, "Ptot") > 0) pitotCounts = uint16_t(f.get(r, "Ptot"));
  } else if (r.type == "AIR") {
    float ias = f.get(r, "IAS");
    if (isfinite(ias)) iasKt = ias;
    thenIas = ias, thenAlt = f.get(r, "Alt"), thenVs = f.get(r, "VS");
    int baro = isfinite(f.get(r, "Baro")) ? int(lroundf(f.get(r, "Baro") * 100)) : 0;
    if (baro >= minBaro && baro <= maxBaro && baro != baroSetting) {
      baroSetting = draftBaro = baro;
      baroOffsetFt = altitudeOffset(baro);
    }
    flight.ias = isfinite(ias) ? ias : 0;
    if (isfinite(thenVs)) flight.vertical = thenVs * flight.foot / 60;
    if (isfinite(thenAlt)) flight.altitude = thenAlt * flight.foot;
    if (isfinite(f.get(r, "AGL"))) flight.height = f.get(r, "AGL") * flight.foot;
    // Then against now, as the last frame showed them, once both have had 10 s to settle.
    float alt = shown.alt ? shown.altFt : NAN, vs = shown.vs ? shown.vsFpm : NAN;
    if (r.ms >= 10000 && isfinite(thenAlt) && isfinite(alt)) {
      worstAltFt = fmaxf(worstAltFt, fabsf(thenAlt - alt));
      altCompared++;
    }
    if (r.ms >= 10000 && isfinite(thenVs) && isfinite(vs)) worstVsFpm = fmaxf(worstVsFpm, fabsf(thenVs - vs));
    if (air)
      fprintf(air, "%.1f\t%.0f\t%.0f\t%.0f\t%.0f\t%.1f\t%.1f\n", r.ms * .001f, thenAlt, alt, thenVs, vs, ias,
              shown.ias ? shown.iasKt : NAN);
  } else if (r.type == "GPA") {
    // The rest of the epoch the GPS record before it gave, as the receiver said it.
    CabinGps& g = cabinGps;
    g.pdop = f.get(r, "PDop");
    g.speedAccuracyKt = f.get(r, "SAcc") * 1.943844f;
    g.courseAccuracy = f.get(r, "CAcc");
    g.climbFpm = f.get(r, "VSpd") / .00508f;
  } else if (r.type == "MSG" && !r.values.empty()) {
    // Driving mode as the log says it was (each start and change; an older log says so only when it was on):
    // it decides whether the panel can be airborne at all.
    const std::string& m = r.values.back();
    if (m.find("Driving mode on") != std::string::npos || m.find("DRIVING on") != std::string::npos) drivingMode = true;
    if (m.find("Driving mode off") != std::string::npos) drivingMode = false;
  } else if (r.type == "PANL") {
    int p = int(f.get(r, "Page"));
    if (p >= Instrument && p <= Approaches) page = Page(p);
    int volume = int(f.get(r, "Vol"));  // What is said is the speaker's setting's.
    if (volume >= 0 && volume < int(soundLevels)) soundLevel = unsigned(volume);
  } else if (r.type == "EV") {
    sourceThen += int(f.get(r, "Id")) == 18;
    iasThenLost += int(f.get(r, "Id")) == 19;
  }
}
// The pod's sampler, ten times a second, and its replies, every 40 ms the link carries them.
// The sampler runs up to each exchange before it is answered, so no reply carries a sample from after it
// was sent (an airspeed from the future reads as one 49 days old).
void sampleUntil(uint32_t until) {
  while (int32_t(until - nextSample) >= 0) {
    uint32_t at = nextSample;
    nextSample += 100;
    float hPa = feed.between("ENV", "PPrs", logMs(at)), c = feed.between("ENV", "PTmp", logMs(at));
    if (isfinite(hPa)) {
      latest.sensors |= PodLink::Pressure;
      latest.pressurePa = uint32_t(lroundf(hPa * 100));
      latest.temperatureCentiC = int16_t(lroundf((isfinite(c) ? c : 15) * 100));
      latest.pressureMs = at;
    }
    latest.diag.airCount = 4;
    latest.diag.airBytes[0] = uint8_t(pitotCounts >> 8 & 63);
    latest.diag.airBytes[1] = uint8_t(pitotCounts);
    latest.pitotReadMs = at;
    if (airspeedOn && isfinite(iasKt)) {
      latest.sensors |= PodLink::Airspeed;
      latest.airspeedCentiKt = uint16_t(lroundf(fmaxf(0, iasKt) * 100));
      latest.airspeedMs = at;
    } else {
      latest.sensors &= ~PodLink::Airspeed;
    }
    latest.sensors = (latest.sensors & ~PodLink::Range) | (rangeOn && isfinite(rangeM) ? PodLink::Range : 0);
    latest.diag.laser = rangeOn && isfinite(rangeM) ? PodLink::Measured : PodLink::NoReturn;
    latest.diag.laserCount = 8;
    latest.rangeDm = isfinite(rangeM) ? uint16_t(lroundf(rangeM * 10)) : 0;
    latest.uartMs = at;
    latest.periodMs = 100;
    ++latest.shotSequence;
    ++latest.sequence;
  }
}
void stepPod(uint32_t now) {
  while (int32_t(now - nextExchange) >= 0) {
    uint32_t at = nextExchange;
    nextExchange += 40;
    sampleUntil(at - 9);
    if (!linkUp || feed.inHole(logMs(at))) continue;
    PodLink::Reply reply = latest;
    reply.podRxMs = at - 6;
    reply.podTxMs = at - 5;
    notePodAnswer(hostPod, at);
    bool advanced = false;
    bool newSession = replies.observe(reply, at - 9, at, advanced);
    publishPodReply(hostPod, replies.clock, reply, newSession, advanced, at);
  }
  if (hostPod.connected && hostPod.lastAnswerAt && now - hostPod.lastAnswerAt >= 6000) {
    hostPod.connected = false;
    hostPod.receivedAt = 0;
  }
  sampleUntil(now);
}
// Each step of the panel's loop: the records due, then the sensors' readings as the cabin's.
void step(uint32_t now) {
  while (next < feed.records.size() && base + feed.records[next].ms <= now) apply(feed.records[next++], now);
  float hPa = feed.between("ENV", "CPrs", logMs(now));
  if (isfinite(hPa) && now % 100 < 20) {
    cabinPressure.hPa = hPa;
    cabinPressure.temperatureC = feed.between("ENV", "CTmp", logMs(now));
    cabinPressure.altitudeFt = pressureAltitudeFt(hPa);
    cabinPressure.at = now;
  }
  stepPod(now);
}
// What the panel notes now that the log notes of itself then: the airspeed lost and back, and the
// altitude's source (SENSOR lines, beside tools/blackbox.py's).
bool hadIas = false;
AltitudeSource hadSource = AltitudeSource::None;
uint32_t nextPicture = 30000;  // A frame every 30 s of the log, besides each alert's first.
std::string airspaceWas;       // The airspace last told of, without its distance, which counts down.
void eachFrame() {
  // The airspace told of, each change (AIRSPACE lines): the log does not keep what its panel told.
  if (airMap && airMap->store) {
    std::string told = airMap->watch.fade > 0 ? std::string(airMap->saying) : "";
    std::string key = told.substr(0, told.find(" in "));
    key = key.substr(0, key.find(" \xC2\xB7 nearest edge"));
    if (key != airspaceWas) note("AIRSPACE", told.empty() ? std::string("-") : told);
    airspaceWas = key;
  }
  if (logMs(millis()) >= nextPicture && !snapping) {
    char what[16];
    snprintf(what, sizeof(what), "at-%03us", unsigned(nextPicture / 1000));
    nextPicture += 30000;
    snap(what);
  }
  bool ias = isfinite(liveIas);
  if (ias != hadIas) {
    if (!ias) iasNowLost++;
    note("SENSOR", ias ? "airspeed back" : "airspeed lost");
  }
  hadIas = ias;
  if (altitudeSource != hadSource && altitudeSource != AltitudeSource::None) {
    sourceNow++;
    note("SENSOR", std::string("altitude from ") + altitudeSourceLabel(altitudeSource));
  }
  if (altitudeSource != AltitudeSource::None) hadSource = altitudeSource;
}

void run(const std::string& file) {
  feed = Feed{};
  if (!feed.load(file)) {
    printf("FAIL %s: no records in %s\n", name.c_str(), file.c_str());
    failures++;
    return;
  }
  // As the panel was: live, on its own sensors, nothing learned yet.
  startSim(0, 0, 0, 0);
  live = true;
  sourceChanged();
  mount = Mount{};
  hand = CabinImu{};
  cabinGps = CabinGps{};
  drivingMode = false;
  cabinPressure = CabinPressure{};
  hostPod = PodStatus{};
  snprintf(hostPod.paired, sizeof(hostPod.paired), "%s", "5E:00:00:00:51:4D");
  hostPod.ready = true;
  latest = PodLink::Reply{};
  latest.version = PodLink::version;
  latest.boot = 0x51310001u;
  latest.zeroCounts = 8192;
  latest.zeroState = PodLink::ZeroSaved;
  replies = PodReplies{};
  flight.wheels = true;
  flight.forward = 0;
  next = 0;
  nextPicture = 30000;
  hadIas = false;
  hadSource = AltitudeSource::None;
  thenAlt = thenVs = thenIas = iasKt = rangeM = gpsAltM = gsKt = NAN;
  gpsAltGms = NAN;
  worstAltFt = worstVsFpm = 0;
  altCompared = iasThenLost = iasNowLost = sourceThen = sourceNow = 0;
  base = millis();
  nextExchange = nextSample = base;
  t0 = base * .001f;
  hostPod.radioReadyAt = hostPod.selectedAt = base;
  flights::eachFrame = replay::eachFrame;
  // The test store's airspace (Toronto's, tests/data): a log from elsewhere is told nothing, as without one.
  if (const airspace::Store* store = airspace::load("tests/data/toronto")) airspace::publish(store);
  airspaceWas.clear();
  if (!folderOut.empty() && (air = fopen((folderOut + "/" + name + "-air.tsv").c_str(), "w")))
    fprintf(air, "s\talt then\talt now\tvs then\tvs now\tias then\tias now\n");
  replaying = step;
  // To the log's last record: the pictures taken on the way fly on with it, so the loop is told when.
  uint32_t last = feed.records.back().ms;
  fly(last * .001f + 60, [last] { return logMs(millis()) >= last; });
  replaying = nullptr;
  flights::eachFrame = nullptr;
  if (air) fclose(air), air = nullptr;
  int thenAlerts = 0, nowAlerts = 0;
  for (auto& r : feed.records)
    thenAlerts += r.type == "ALRT" && !r.values.empty() && !r.values.back().empty();
  for (auto& e : events) nowAlerts += e.kind == "ALERT" && e.what != "-";
  printf(
      "REPLAY %s: %.0f s; alerts then %d, now %d; airspeed lost then %d, now %d; altitude source changed "
      "then %d, "
      "now %d; after 10 s the altitude within %.0f ft of then (%d records), the vertical speed within %.0f "
      "fpm\n",
      name.c_str(), feed.records.back().ms * .001f, thenAlerts, nowAlerts, iasThenLost, iasNowLost,
      sourceThen, sourceNow, worstAltFt, altCompared, worstVsFpm);
}

}  // namespace replay
