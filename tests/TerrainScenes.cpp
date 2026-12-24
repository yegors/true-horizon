// Synthetic vision on the desktop. Needs a terrain store built by tools/terrain.py; the
// scenes are in North America, so the full store (or one holding their tiles) shows them all.
//   TerrainScenes <store root, holding terrain/> [<output folder> [<airspace root, holding airspace/>]]
// The airspace scenes use the small store in tests/data unless another is given.
// Reuses RenderScreens' sample inputs and checks: every scene must stay inside the frame and
// come out the same drawn in bands as drawn whole.
#define main renderScreensMain
#include "RenderScreens.cpp"
#undef main
#include <chrono>
#include "../firmware/panel/TerrainPack.h"

// The panel reads the card in a task of its own; here the read happens at once.
void readNow(terrain::Chunk* c) {
  terrain::settle(c, terrainpack::read(c->level, c->row, c->col, c->heights) == terrainpack::Read);
}
double frameMs(int frames) {
  auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < frames; i++) paint();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / frames;
}
// A quarter second on, with every sensor having sent again in that time.
void later() {
  hostMillis += 300;
  uint32_t now = millis();
  cabin.poseAt = cabin.accelAt = cabin.turnAt = cabin.gyroAt = cabin.fieldAt = cabin.magAt = now;
  cabin.linearAt = cabin.gravityAt = now;
  pressure.at = light.at = now;
  gps.updated = gps.lastByte = now;
  hostPod.receivedAt = now;
}
const char* sceneAlert = nullptr;  // The alert the scene raised, once the panel had stepped.
// Cruising on the cabin sensors somewhere else: GPS position and altitude, magnetic heading.
void terrainScene(const char* name, double latitude, double longitude, float altitudeFt, float magnetic, float bank,
                  float pitch) {
  liveCruise();
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.altitudeFt = altitudeFt;
  altitudeTape.value = altitudeFt - baroOffsetFt;
  cabin.bank = bank;
  cabin.pitch = pitch;
  cabinHeading.degrees = magnetic;
  headingRibbon.legend = int(lroundf(magnetic)) % 360;
  show();  // Works out the variation at the new place.
  gps.track = fmodf(magnetic + north.variation + 360, 360);
  show();
  // Each frame steps the panel. Past the quarter second an alert waits before it shows:
  later();
  show();
  sceneAlert = alerts.text;
  if (!terrain::active) {
    printf("FAIL %s: no terrain drawn\n", name);
    failures++;
  }
  terrain::pixels = 0;
  double with = frameMs(20);
  unsigned filled = terrain::pixels / 20;
  auto reader = terrain::fetch;
  terrain::fetch = nullptr;
  double without = frameMs(20);
  terrain::fetch = reader;
  show();  // Without terrain the alerts it raised have gone: they take their quarter second again.
  later();
  show();
  // The three parts: the worker's build, placing the mesh at the attitude, and the fill.
  double buildMs = 0, placeMs = 0, fillMs = 0;
  {
    Attitude att(cabin.bank, cabin.pitch);
    terrain::Request q;
    q.valid = q.view = true;
    q.latitude = latitude;
    q.longitude = longitude;
    q.altitude = gps.altitudeFt * .3048f;
    q.heading = gps.track;
    q.pitch = cabin.pitch;
    q.at = frameNow;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; i++) terrainWork(q);
    auto t1 = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; i++) terrain::place(att, frameNow);
    auto t2 = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; i++) terrain::draw();
    auto t3 = std::chrono::steady_clock::now();
    buildMs = std::chrono::duration<double, std::milli>(t1 - t0).count() / 20;
    placeMs = std::chrono::duration<double, std::milli>(t2 - t1).count() / 20;
    fillMs = std::chrono::duration<double, std::milli>(t3 - t2).count() / 20;
    show();
  }
  printf("%-24s build %.2f ms  place %.2f ms  fill %.2f ms  vertices in view %d  mesh %d of %d placed\n", "", buildMs,
         placeMs, fillMs, terrain::verticesInView, terrain::front ? terrain::front->vertexCount : 0,
         terrain::vertexCount);
  printf("%-24s %5.0f ft %03.0f T  levels %d-%d  %5d triangles, %5d drawn %6u px  %.2f ms (%.2f without)  runways %d signs %d\n",
         name, altitudeFt, gps.track, terrain::fineLevel, terrain::coarseLevel, terrain::triangleCount,
         terrain::drawnTriangles, filled, with, without, terrain::runwaysShown, terrain::signCount);
  printf("%-24s obstacles %d near, %d drawn\n", "", terrain::obstaclesShown, terrain::mastCount);
  save(name);
}

// On a leg to `to`, cruising toward it: every name in the outside view stands clear of every
// other, the waypoint is named once (over the beacon, or on its post when the flight director
// is on and the beacon has no name; there at most once, as the post's name gives way to the
// director's box), its post is up or not as `posted` says, and `absent` has
// no sign: the aerodrome the waypoint stands on, or one whose name would lie on another.
void namedOnce(const char* name, double latitude, double longitude, float altitudeFt, float trueHeading, const Waypoint& to,
               bool posted, const char* absent, bool directed = false) {
  liveCruise();
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.altitudeFt = altitudeFt;
  altitudeTape.value = altitudeFt - baroOffsetFt;
  cabin.bank = 0;
  cabin.pitch = 0;
  show();  // Works out the variation at the new place.
  cabinHeading.degrees = fmodf(trueHeading - north.variation + 360, 360);
  headingRibbon.legend = int(lroundf(cabinHeading.degrees)) % 360;
  gps.track = trueHeading;
  show();
  flyDirect(to, -1);
  if (directed) director.engage(directorInputs());
  for (int i = 0; i < 3; i++) {
    later();
    show();
  }
  const terrain::BeaconName& b = terrain::beaconName;
  bool beaconNamed = navNow.valid && b.on;
  int posts = 0, named = 0, meets = 0;
  bool stray = false;
  for (int i = 0; i < terrain::signCount; i++) {
    const terrain::Sign& g = terrain::signs[i];
    int x = int(lroundf(g.topX)), y = int(lroundf(g.topY)) - 9, half = textWidth(b13s, g.ident) / 2;
    bool own = g.navigation && !strcmp(g.ident, to.ident);
    posts += own;
    named += own && g.named;
    stray = stray || (absent && !strcmp(g.ident, absent));
    if (!g.named) continue;
    if (beaconNamed && terrain::namesMeet(x, y, half, b.x, b.y, b.halfWidth, 0)) meets++;
    for (int j = 0; j < i; j++) {
      const terrain::Sign& h = terrain::signs[j];
      meets += h.named &&
               terrain::namesMeet(x, y, half, int(lroundf(h.topX)), int(lroundf(h.topY)) - 9, textWidth(b13s, h.ident) / 2, 0);
    }
  }
  printf("%-24s signs %d, the waypoint's post %d, named on it %d, over the beacon %d, names meeting %d%s", name,
         terrain::signCount, posts, named, beaconNamed, meets, "\n");
  bool once = directed ? named + beaconNamed <= 1 : named + beaconNamed == 1;
  if (!terrain::active || !navNow.valid || meets || stray || posts != (posted ? 1 : 0) || !once || beaconNamed == directed) {
    printf("FAIL %s: %s%s", name,
           meets ? "two names stand on each other" : stray ? "a sign is up that should not be"
           : !once ? "the waypoint is not named exactly once" : "the scene is not as meant", "\n");
    failures++;
  }
  save(name);
  if (directed) director.disengage();
  resetNavigation();
}

// The moving map over the store: flown there on the cabin sensors, opened, and stepped until
// the worker has built the picture under it.
// `before` is called once the map is open, `after` once its picture is built, with a few frames after it.
void mapScene(const char* name, double latitude, double longitude, float altitudeFt, float magnetic, int range,
              MapUp up, bool profile = false, void (*before)() = nullptr, void (*after)() = nullptr) {
  liveCruise();
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.altitudeFt = altitudeFt;
  altitudeTape.value = altitudeFt - baroOffsetFt;
  cabin.bank = cabin.pitch = 0;
  cabinHeading.degrees = magnetic;
  headingRibbon.legend = int(lroundf(magnetic)) % 360;
  show();
  airspaceMoved();  // Put here, not flown here: nothing was gone into, and the last scene's airspace is not behind this one.
  gps.track = fmodf(magnetic + north.variation + 360, 360);
  mapState.profileOpen = profile;
  act(OpenMap, 0);
  mapState.range = range;
  setMapUp(up);
  if (before) before();
  int steps = 0;
  auto start = std::chrono::steady_clock::now();
  for (; steps < 400 && page == MapPage; steps++) {
    later();
    show();
    const terrain::MapPicture* p = terrain::picture;
    // Three seconds at least, for the scale to ease and the clearance to be told.
    if (steps >= 10 && p && p->complete && p->serial == mapState.serial && terrain::profile) break;
  }
  double builtMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  sceneAlert = alerts.text;
  if (page != MapPage) {  // A warning took the page back.
    save(name);
    return;
  }
  if (steps == 400) {
    printf("FAIL %s: the map picture never completed\n", name);
    failures++;
  }
  if (after) {
    after();
    for (int i = 0; i < 3; i++) {
      later();
      show();
    }
  }
  double ms = frameMs(20);
  printf("%-24s %5.0f ft %03.0f T  %d NM  built in %d frames (%.0f ms)  frame %.2f ms\n",
         name, altitudeFt, gps.track, mapRanges[range], steps + 1, builtMs, ms);
  save(name);
  act(CloseMap, 0);
  show();
}
// ---- Airspace -------------------------------------------------------------------------------
// What the scene drew of the airspace and said of it, and what it was expected to say: `says` is
// words the heads-up must hold, "" for nothing said, null for no opinion.
void airspaceTold(const char* name, const char* says, bool sheet = false) {
  const airspace::Store& s = *airMap->store;
  printf("%-24s airspace: %u around, %u segments, %u ahead; says: %s\n", "", airMap->aroundCount, airMap->segCount,
         airMap->passageCount, airMap->watch.on ? airMap->saying : "nothing");
  for (unsigned i = 0; i < airMap->passageCount; i++) {
    const airspace::Passage& p = airMap->passages[i];
    const airspace::Record& r = s.records[p.record];
    char spoken[64];
    airspace::spoken(s, r, spoken, sizeof(spoken));
    printf("%-26s%-34s %6s to %-9s %5.1f to %.1f NM%s\n", "", spoken, airHundreds(r, false), airHundreds(r, true), p.from[0],
           p.to[0], p.count > 1 ? " and again" : "");
  }
  bool ok = !says || (*says ? airMap->watch.on && strstr(airMap->saying, says) : !airMap->watch.on);
  if (!ok) {
    printf("FAIL %s: the heads-up was to say \"%s\"\n", name, says);
    failures++;
  }
  if (!airMap->segCount) {
    printf("FAIL %s: no airspace drawn\n", name);
    failures++;
  }
  if (sheet != airspaceSheetOpen()) {
    printf("FAIL %s: the airspace sheet is %s\n", name, sheet ? "shut" : "open");
    printf("     a place chosen: %d, tap %d of %d\n", int(mapState.selected), airMap->tapIndex, airMap->tapCount);
    failures++;
  }
}
// What a map frame costs with the airspace and without, the prepare step and the drawing apart.
void airspaceCost(const char* name, double latitude, double longitude, float altitudeFt, float magnetic, int range, MapUp up,
                  bool profile) {
  liveCruise();
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.altitudeFt = altitudeFt;
  altitudeTape.value = altitudeFt - baroOffsetFt;
  cabinHeading.degrees = magnetic;
  show();
  gps.track = fmodf(magnetic + north.variation + 360, 360);
  mapState.profileOpen = profile;
  act(OpenMap, 0);
  mapState.range = range;
  setMapUp(up);
  const airspace::Store* store = airspace::store();
  auto settle = [&] {
    for (int steps = 0; steps < 400; steps++) {
      later();
      show();
      const terrain::MapPicture* p = terrain::picture;
      if (steps >= 10 && p && p->complete && p->serial == mapState.serial && terrain::profile) break;
    }
  };
  auto timed = [&](double& prepareMs, double& drawMs) {
    constexpr int n = 200;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; i++) prepareMap(millis());
    auto t1 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; i++)
      for (int top = 0; top < H; top += 80) {  // In bands, as the panel draws.
        Clip clip(0, top, W, 80);
        drawMap();
      }
    auto t2 = std::chrono::steady_clock::now();
    prepareMs = std::chrono::duration<double, std::milli>(t1 - t0).count() / n;
    drawMs = std::chrono::duration<double, std::milli>(t2 - t1).count() / n;
  };
  double prepareWith, drawWith, prepareWithout, drawWithout;
  settle();
  unsigned around = airMap->aroundCount, segments = airMap->segCount, ahead = airMap->passageCount;
  timed(prepareWith, drawWith);
  airspace::publish(nullptr);
  settle();
  timed(prepareWithout, drawWithout);
  airspace::publish(store);
  printf("%-24s %2d NM  %3u airspaces, %4u segments, %2u ahead: prepare %.3f ms (%.3f without), draw %.3f ms (%.3f without), "
         "airspace %.3f ms a frame\n",
         name, mapRanges[range], around, segments, ahead, prepareWith, prepareWithout, drawWith, drawWithout,
         prepareWith - prepareWithout + drawWith - drawWithout);
  act(CloseMap, 0);
  show();
}
// On the flight display, the map never opened: the heads-up is worked out all the same, and said
// under the middle of the outside view. `says` as for airspaceTold.
void airspaceFlight(const char* name, double latitude, double longitude, float altitudeFt, float magnetic, const char* says,
                    void (*before)() = nullptr) {
  liveCruise();
  attitudeChain = AttitudeChain{};  // The attitude is set here, not read: which sensor the scene before was on is not this one's.
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.altitudeFt = altitudeFt;
  altitudeTape.value = altitudeFt - baroOffsetFt;
  cabin.bank = cabin.pitch = 0;
  cabinHeading.degrees = magnetic;
  headingRibbon.legend = int(lroundf(magnetic)) % 360;
  show();
  airspaceMoved();  // Put here, not flown here: nothing was gone into, and the last scene's airspace is not behind this one.
  gps.track = fmodf(magnetic + north.variation + 360, 360);
  if (before) before();
  for (int i = 0; i < 14; i++) {  // Four seconds: the track swung round from the last scene's, and the 1.5 s waited.
    later();
    show();
  }
  sceneAlert = alerts.text;
  printf("%-24s %5.0f ft %03.0f T  flight display, %u ahead; says: %s%s\n", name, altitudeFt, gps.track, airMap->awayCount,
         airMap->watch.on ? airMap->saying : "nothing", airspaceOnFlight() ? "" : " (not shown)");
  bool ok = page == Instrument && (*says ? airMap->watch.on && strstr(airMap->saying, says) && airspaceOnFlight() == !alerts.text
                                         : !airMap->watch.on && !airspaceOnFlight());
  if (!ok) {
    printf("FAIL %s: the heads-up was to say \"%s\" on the flight display\n", name, says);
    failures++;
  }
  save(name);
}
// What the heads-up costs away from the map: a search, a frame at four searches a second in
// frames 25 ms apart, and its line drawn in bands. Before it there was none of it.
void airspaceFlightCost(const char* name) {
  uint32_t start = hostMillis;
  auto timed = [&](int n, uint32_t step, auto&& each) {
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; i++) {
      hostMillis += step;
      frameNow = millis();
      each();
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
  };
  double search = timed(200, 250, [] { airspaceAway(millis()); });
  double frame = timed(400, 25, [] { airspaceAway(millis()); });
  double draw = timed(200, 0, [] {
    for (int top = 0; top < H; top += 80) {
      Clip clip(0, top, W, 80);
      drawAirspaceLine();
    }
  });
  hostMillis = start;
  frameNow = millis();
  printf("%-24s flight display, %2u ahead: a search %.3f ms, %.4f ms a frame at four a second; the line drawn %.3f ms\n", name,
         airMap->awayCount, search, frame, draw);
}
void airspaceScenes(const char* root) {
  const airspace::Store* store = airspace::load(root);
  if (!store) {
    printf("FAIL no airspace store under %s\n", root);
    failures++;
    return;
  }
  airspace::publish(store);
  printf("%u airspaces, effective %u to %u\n", store->count, store->effective, store->expires);
  // East of Pitt Meadows at 1,400 ft, westbound for its control zone: the word comes on the chip.
  mapScene("airspace-pitt-meadows", 49.215, -122.560, 1400, 254, 3, TrackUp);
  airspaceTold("airspace-pitt-meadows", "Pitt Meadows Class C in");
  // The same with the profile open: the zone stands on the ground ahead, the shelves of the
  // terminal area beyond it.
  mapScene("airspace-pitt-meadows-profile", 49.215, -122.560, 1400, 254, 3, TrackUp, true);
  airspaceTold("airspace-pitt-meadows-profile", "Pitt Meadows Class C in");
  // The whole of Vancouver's terminal area, north up, from 3,500 ft inside it: nothing is said
  // of airspace the aircraft is already in.
  mapScene("airspace-vancouver", 49.120, -122.880, 3500, 285, 4, NorthUp, true);
  airspaceTold("airspace-vancouver", "");
  // Over Langley at 2,200 ft, above its zone and under the terminal area's 2,500 ft shelf, level:
  // passing under, and nothing to say. Then the director asked for 4,500 ft: climbing into it.
  mapScene("airspace-under-shelf", 49.100, -122.560, 2200, 254, 3, TrackUp, true);
  airspaceTold("airspace-under-shelf", "");
  mapScene("airspace-climbing-into", 49.100, -122.560, 2200, 254, 3, TrackUp, true, [] {
    director.engage(directorInputs());
    director.setAltitude(4500);
  });
  airspaceTold("airspace-climbing-into", "Climbing into Vancouver Class C in");
  director.disengage();
  // Seattle from the north-east at 2,500 ft, under the outer shelves of its Class B and heading
  // for the one that comes down to 2,000 ft.
  mapScene("airspace-seattle", 47.718, -122.135, 2500, 200, 4, TrackUp, true);
  airspaceTold("airspace-seattle", "Seattle Class B in");
  mapScene("airspace-seattle-chip", 47.718, -122.135, 2500, 200, 4, TrackUp);
  airspaceTold("airspace-seattle-chip", "Seattle Class B in");
  // A tap inside the Class B by Seattle-Tacoma: the sheet, and its outline in ice.
  mapScene("airspace-seattle-sheet", 47.450, -122.200, 4500, 180, 3, NorthUp, false, nullptr, [] {
    // A place under the finger is chosen before any airspace, so the first spot clear of one.
    const double spots[][2] = {{47.400, -122.370}, {47.500, -122.380}, {47.360, -122.300}, {47.530, -122.250}, {47.420, -122.450}};
    for (auto& spot : spots) {
      float x, y;
      mapFrame.at(spot[0], spot[1], x, y);
      tap(int(x), int(y));
      if (airspaceSheetOpen()) break;
      act(MapCloseSheet, 0);
      later();
      show();
    }
  });
  airspaceTold("airspace-seattle-sheet", nullptr, true);
  act(MapCloseSheet, 0);
  // Toward the Yakima firing range's restricted areas from the south-west at 4,500 ft.
  mapScene("airspace-restricted", 46.594, -120.522, 4500, 45, 4, TrackUp, true);
  airspaceTold("airspace-restricted", "Restricted area R-6714");
  mapScene("airspace-restricted-chip", 46.594, -120.522, 4500, 45, 3, TrackUp);
  airspaceTold("airspace-restricted-chip", "Restricted area R-6714");
  // Inland, where only Canada's own sources reach: Calgary from the north-west at 6,500 ft, for
  // the shelves of its terminal area, and the whole of it north up. Only with a store that goes there.
  bool inland = false;
  airspace::within(*store, 51120000, -114010000, 51120000, -114010000, [&](uint32_t, const airspace::Record&) { inland = true; });
  if (inland) {
    mapScene("airspace-calgary", 51.420, -114.750, 6500, 110, 4, TrackUp, true);
    airspaceTold("airspace-calgary", "Calgary Class C in");
    mapScene("airspace-calgary-north", 51.120, -114.200, 5000, 80, 5, NorthUp);
    airspaceTold("airspace-calgary-north", nullptr);
  } else
    printf("%-24s no airspace at Calgary in this store: the inland scenes are left out\n", "");
  // What it costs: the busiest of these, and a quiet one.
  airspaceCost("cost-vancouver", 49.120, -122.880, 3500, 285, 4, NorthUp, true);
  airspaceCost("cost-vancouver-far", 49.120, -122.880, 3500, 285, 5, TrackUp, false);
  airspaceCost("cost-pitt-meadows", 49.215, -122.560, 1400, 254, 3, TrackUp, true);
  airspaceCost("cost-seattle", 47.718, -122.135, 2500, 200, 4, TrackUp, true);
  airspaceCost("cost-seattle-shut", 47.718, -122.135, 2500, 200, 4, TrackUp, false);
}
// The same heads-up on the flight display, the map never opened. Last of all, so the scenes
// before are as they were before it.
void airspaceFlightScenes(const char* root) {
  const airspace::Store* store = airspace::load(root);
  if (!store) return;  // airspaceScenes has said so.
  airspace::publish(store);
  airspaceFlight("airspace-flight", 49.215, -122.560, 1400, 254, "Pitt Meadows Class C in");
  airspaceFlightCost("cost-flight-pitt-meadows");
  airspaceFlight("airspace-flight-climbing", 49.100, -122.560, 2200, 254, "Climbing into Vancouver Class C in", [] {
    director.engage(directorInputs());
    director.setAltitude(4500);
  });
  director.disengage();
  airspaceFlight("airspace-flight-restricted", 46.594, -120.522, 4500, 45, "Restricted area R-6714");
  airspaceFlightCost("cost-flight-restricted");
  airspaceFlight("airspace-flight-vancouver", 49.120, -122.880, 3500, 285, "");
  airspaceFlightCost("cost-flight-vancouver");
  airspace::publish(nullptr);
}
// The path ahead against the store, as the alerts see it.
void expect(bool ok, const char* what, const terrain::Ahead& a) {
  printf("%s %-58s caution %5.0f s  warning %5.0f s%s\n", ok ? "ok  " : "FAIL", what, a.cautionS, a.warningS,
         a.obstacle ? "  (a mast)" : a.known ? "" : "  (not all in memory)");
  if (!ok) failures++;
}
Shown flying(double latitude, double longitude, float altitudeFt, float track, float knots, float fpm) {
  Shown s = shown;
  s.sim = false;
  s.position = s.trk = s.gs = s.gpsAlt = s.vs = true;
  s.turn = false;
  s.latitude = latitude;
  s.longitude = longitude;
  s.gpsAltFt = altitudeFt;
  s.track = track;
  s.gsKt = knots;
  s.vsFpm = fpm;
  return s;
}
void lookAheadChecks() {
  uint32_t now = 100000;
  // In the air since before the first look, so no lift-off starts a departure.
  airGroundState.state = AirGround::Airborne;
  terrain::phasing = terrain::Phasing{};
  // Each look is worked out at once here, against windows refreshed for it.
  auto ahead = [&](const Shown& s) { return terrainAhead(s, now += 3000); };
  // Level at 16,400 ft toward Denali's south face from 3 km out: the slope rises into the path
  // about 2 km on, a caution and then a warning well inside the minute.
  terrain::Ahead level = ahead(flying(63.042, -151.007, 16400, 0, 100, 0));
  expect(level.known && level.cautionS <= 40 && level.warningS <= 40, "Level into Denali's south face", level);
  // Climbing 1,000 ft a minute on the same line: the slope still wins, later.
  terrain::Ahead a = ahead(flying(63.042, -151.007, 16400, 0, 100, 1000));
  expect(a.known && a.warningS > level.warningS && a.warningS <= 60, "The same, climbing 1,000 ft a minute", a);
  // Cruising over Toronto and over Lake Ontario: nothing.
  a = ahead(flying(43.70, -79.40, 3500, 0, 120, 0));
  expect(a.known && !isfinite(a.cautionS), "Cruising over Toronto at 3,500 ft", a);
  a = ahead(flying(43.50, -79.20, 1000, 90, 120, -300));
  expect(a.known && !isfinite(a.cautionS), "Descending over Lake Ontario at 1,000 ft", a);
  // At 700 ft from the Pitt Meadows flats toward the foothills: the caution comes first.
  a = ahead(flying(49.250, -122.600, 700, 30, 150, 0));
  expect(a.known && a.cautionS <= 40 && a.warningS > a.cautionS, "At 700 ft from the Pitt Meadows flats toward the foothills", a);
  // A low final into Pitt Meadows, 1 NM out at 150 ft and 600 ft a minute down: levelled off it
  // would come within 100 ft of the ground, inside a mile of the field, its own ground, and raises
  // nothing. The same path with no aerodrome there would.
  a = ahead(flying(49.2165, -122.685, 150, 260, 90, -600));
  expect(a.known && !isfinite(a.cautionS), "A low final into Pitt Meadows", a);
  a = terrain::lookAhead(49.2165, -122.685, 150 * .3048f, 260, 0, 90 * .5144f, -600 * .3048f / 60, nullptr, 0);
  expect(a.known && a.cautionS <= 40, "The same path without the aerodrome kept out", a);
  // Rolling for take-off: too slow to look. Lifting off at 100 kt before the climb shows: no
  // alert near the field below 400 ft, though the level path meets the shore past it.
  a = ahead(flying(49.2165, -122.700, 20, 260, 40, 0));
  expect(!isfinite(a.cautionS), "Take-off roll at 40 kt", a);
  a = ahead(flying(43.6275, -79.3962, 262, 250, 100, 0));
  expect(a.known && !isfinite(a.cautionS), "Lifting off Billy Bishop at 100 kt", a);
  // Level at 2,750 ft toward the tallest Cedar Hill mast, 2,549 ft at its top, from 1.2 NM
  // out over ground near 800 ft, in cruise: the mast, not the ground, comes within 250 ft and
  // raises a caution, and no warning. At 2,650 ft, 100 ft over its top: a caution again, and still
  // no warning. Level, the warning is the path itself meeting the mast; the recovery margins are
  // for a descent (Table B asks only for a caution in level flight). At 2,850 ft, 300 ft over it,
  // and turned away from it: nothing.
  a = ahead(flying(32.59806, -96.94694, 2750, 225, 110, 0));
  expect(a.known && a.cautionS <= 40 && a.obstacle && !isfinite(a.warningS) && a.phase == clearance::Cruise,
         "Level 200 ft over a Cedar Hill mast's top, in cruise", a);
  a = ahead(flying(32.59806, -96.94694, 2650, 225, 110, 0));
  expect(a.known && a.cautionS <= 40 && a.obstacle && !isfinite(a.warningS) && a.phase == clearance::Cruise,
         "Level 100 ft over its top", a);
  a = ahead(flying(32.59806, -96.94694, 2850, 225, 110, 0));
  expect(a.known && !isfinite(a.cautionS), "Level 300 ft over its top", a);
  a = ahead(flying(32.59806, -96.94694, 2650, 45, 110, 0));
  expect(a.known && !isfinite(a.cautionS), "The same, turned away from the masts", a);
  // Below its top: a warning, as the path reaches it about 39 s on.
  a = ahead(flying(32.59806, -96.94694, 2300, 225, 110, 0));
  expect(a.known && a.warningS <= 40 && a.obstacle, "Below a Cedar Hill mast's top", a);
  // The corridor in a turn (TSO-C151c Appendix 1 section 3.1: the search "should expand as necessary to
  // accommodate turning flight"). A standard-rate turn to the right at 110 kt, 100 ft over the top of the
  // tallest Cedar Hill mast, which stands outside the turn 175 m off the path's line 20 s on: beyond the
  // 147 m a mast is looked for there in straight flight, within the 203 m of a turn at 3 degrees a second.
  // Worked out here against every second of the path, so that only the widening can raise it; and the same
  // with the mast 235 m off, beyond both, raises nothing.
  if (const terrain::Obstacles* set = terrain::obstacleSet) {
    const terrain::Obstacle* tallest = nullptr;
    for (unsigned i = 0; i < set->count; i++) {
      const terrain::Obstacle& o = set->data[i];
      if (fabsf(o.latitude - 32.585f) < .05f && fabsf(o.longitude + 96.96f) < .06f &&
          (!tallest || (o.top & 0x7fff) > (tallest->top & 0x7fff)))
        tallest = &o;
    }
    const float speed = 110 * .5144f, turn = 3, track = 0, perDegree = 111320;
    float topFt = tallest ? float(tallest->top & 0x7fff) : NAN, altitudeFt = topFt + 100;
    for (float off : {175.f, 235.f}) {
      // The path as the look-ahead walks it, a point each second; the mast `off` to the left of the 20th.
      float north[61], east[61], n = 0, e = 0;
      for (int t = 1; t <= 60; t++) {
        float h = (track + fminf(90, turn * t)) * .0174533f;
        north[t] = n += speed * cosf(h);
        east[t] = e += speed * sinf(h);
      }
      float h20 = (track + turn * 20) * .0174533f, mastNorth = north[20] + off * sinf(h20), mastEast = east[20] - off * cosf(h20);
      double latitude = (tallest ? tallest->latitude : 0) - mastNorth / perDegree,
             longitude = (tallest ? tallest->longitude : 0) - mastEast / (perDegree * cos(latitude * 0.017453292519943295));
      // Which reach holds this mast, and whether any other mast within 250 ft of the altitude is in the wider.
      bool straightHolds = false, turnHolds = false, another = false;
      for (unsigned i = 0; tallest && i < set->count; i++) {
        const terrain::Obstacle& o = set->data[i];
        if (fabs(o.latitude - latitude) > .2 || (o.top & 0x7fff) < altitudeFt - 260) continue;
        float on = float(o.latitude - latitude) * perDegree,
              oe = float(o.longitude - longitude) * perDegree * cosf(float(latitude) * .0174533f);
        for (int t = 1; t <= 60; t++) {
          float d = hypotf(on - north[t], oe - east[t]);
          bool inStraight = d < fmaxf(60 + speed * t * .05f, speed * .6f) + 30, inTurn = d < fmaxf(60 + speed * t * .10f, speed * .6f) + 30;
          if (&o == tallest)
            straightHolds |= inStraight, turnHolds |= inTurn;
          else
            another |= inTurn;
        }
      }
      Shown turning = flying(latitude, longitude, altitudeFt, track, 110, 0);
      turning.turn = true;
      turning.turnRate = turn;
      a = ahead(turning);
      a = ahead(turning);
      char what[96];
      snprintf(what, sizeof(what), "In a 3 deg/s turn, a mast %.0f m outside the path 20 s on (straight reach 147 m, turning 203 m)", off);
      if (off < 200)
        expect(tallest && !straightHolds && turnHolds && !another && a.known && a.cautionS <= 40 && a.obstacle, what, a);
      else
        expect(tallest && !straightHolds && !turnHolds && !another && a.known && !isfinite(a.cautionS), what, a);
    }
  }
  // Level north at 100 kt toward the CN Tower, 2,055 ft at its top, among downtown Toronto's towers, at
  // 1,500 ft from 0.8, 0.5 and 0.3 NM out: the tower, not the buildings short of it, is what is met.
  for (float nm : {.8f, .5f, .3f}) {
    a = ahead(flying(43.6425 - nm / 60, -79.3871, 1500, 0, 100, 0));
    char what[64];
    snprintf(what, sizeof(what), "Level at 1,500 ft %.1f NM short of the CN Tower", nm);
    expect(a.known && a.cautionS <= 40 && a.warningS <= 30 && a.obstacle, what, a);
  }
  // The left base for Billy Bishop's 26, 1 NM out and 0.6 NM south of the centreline at 700 ft, 80 kt and
  // 550 fpm down, toward downtown's towers past the final: the path turns down the final it is joining, and
  // raises nothing (terrain::joiningFinal). Level there it is not a base, and the towers are met within the
  // minute.
  a = ahead(flying(43.62694, -79.36279, 700, 341, 80, -550));
  expect(a.known && !isfinite(a.cautionS), "On the left base for Billy Bishop's 26", a);
  // Half a second on, the baro's vertical speed reading 260 fpm down: the base is still joined
  // (Flights: cytz-circuit). Not the first look: 260 fpm down alone does not make a base.
  a = terrainAhead(flying(43.62694, -79.36279, 700, 341, 80, -260), now += 500);
  expect(a.known && !isfinite(a.cautionS), "On the same base, its descent read 260 fpm for a moment", a);
  a = ahead(flying(43.62694, -79.36279, 700, 341, 80, -260));
  expect(a.known && a.cautionS <= 60 && a.obstacle, "The same, at 260 fpm down from the first look", a);
  a = ahead(flying(43.62694, -79.36279, 700, 341, 80, 0));
  expect(a.known && a.cautionS <= 60 && a.obstacle, "The same, level at 700 ft", a);
}

// ---- The clearance by phase of flight: TSO-C151c Appendix 3, Class C -------------------------
// The phase worked out from the runway store, and the alerts of Appendix 3's tests. Over the
// flat water of Lake Ontario south of Billy Bishop (CYTZ, 251 ft): cruise flying away from it
// and 10.6 NM out flying toward it, landing 2.5 NM out flying toward it. And at the south rim of
// the Grand Canyon by its airport (KGCN, 6,609 ft), where the phase goes by the height over
// the runway, not over the sea.
void clearanceChecks() {
  using namespace clearance;
  uint32_t now = 400000;
  airGroundState.state = AirGround::Airborne;
  terrain::phasing = terrain::Phasing{};
  auto ahead = [&](double latitude, double longitude, float altitudeFt, float track, float knots, float fpm) {
    return terrainAhead(flying(latitude, longitude, altitudeFt, track, knots, fpm), now += 3000);
  };
  auto alerted = [](const terrain::Ahead& a) { return a.cautionS <= 40 || a.warningS <= 20; };
  char what[96];
  struct Where {
    const char* name;
    double latitude, longitude;
    float track, knots;
    Phase phase;
    float groundFt;  // The highest ground in the minute ahead, measured level and high.
  };
  Where cruise{"cruise", 43.50, -79.38, 180, 150, Cruise, 0};
  Where inbound{"cruise, 10.6 NM from the runway", 43.45, -79.38, 0, 150, Cruise, 0};
  Where landing{"landing", 43.585, -79.40, 0, 120, Landing, 0};
  // The rim crossed from the canyon toward the airport, and from the plateau away from it.
  Where rimIn{"cruise, the Grand Canyon's south rim, inbound", 36.075, -112.12, 180, 150, Cruise, 0},
      rimOut{"cruise, the Grand Canyon's south rim, outbound", 36.04, -112.12, 0, 150, Cruise, 0};
  for (Where* w : {&cruise, &inbound, &landing, &rimIn, &rimOut}) {
    terrain::Ahead a = ahead(w->latitude, w->longitude, 12000, w->track, w->knots, 0);
    w->groundFt = 12000 - a.clearanceM / .3048f;
  }
  // Level flight. Appendix 3's Table B: 240 ft over the cell alerts and 340 ft, or 50 ft under that, does
  // not, at 100, 150 and 200 kt. Table F, as written: 150 ft alerts on the way in to land, 250 ft does not.
  // And the figures exactly: a foot under 250 and 150 ft alerts, 10 ft over does not.
  struct Level {
    Where* where;
    float knots, mustFt, noneFt;
  };
  const Level levels[] = {{&cruise, 100, 240, 290},  {&cruise, 150, 240, 290},  {&cruise, 200, 240, 290},
                          {&cruise, 150, 250, 260},  {&cruise, 250, 250, 340},  {&inbound, 100, 240, 290},
                          {&inbound, 150, 250, 260}, {&inbound, 200, 240, 340}, {&landing, 100, 150, 250},
                          {&landing, 120, 150, 160}, {&landing, 140, 150, 250}, {&landing, 160, 150, 250},
                          {&rimIn, 150, 250, 260},   {&rimOut, 150, 250, 260}};
  for (const Level& l : levels) {
    const Where& w = *l.where;
    // The figures exactly: a foot under is within it.
    terrain::Ahead a = ahead(w.latitude, w.longitude, w.groundFt + l.mustFt - 1, w.track, l.knots, 0);
    snprintf(what, sizeof(what), "Level %.0f ft over the ground, %s, %.0f kt", l.mustFt, w.name, l.knots);
    expect(a.known && a.phase == w.phase && a.cautionS <= 40 && !(a.warningS <= 20), what, a);
    a = ahead(w.latitude, w.longitude, w.groundFt + l.noneFt, w.track, l.knots, 0);
    snprintf(what, sizeof(what), "Level %.0f ft over the ground, %s, %.0f kt", l.noneFt, w.name, l.knots);
    expect(a.known && a.phase == w.phase && !alerted(a), what, a);
  }
  // Level below each phase's descending figure, as low flying by sight is, over flat water: the caution,
  // and no warning. There is no descent to recover from, and nothing ahead the path meets.
  for (Where* w : {&cruise, &inbound, &landing}) {
    float low = w == &landing ? 80 : 150;
    terrain::Ahead a = ahead(w->latitude, w->longitude, w->groundFt + low, w->track, 150, 0);
    snprintf(what, sizeof(what), "Level %.0f ft over the ground, %s: no warning", low, w->name);
    expect(a.known && a.phase == w->phase && a.cautionS <= 40 && !(a.warningS <= 20), what, a);
  }
  // The step at the traffic area: 240 ft over the lake is too low 6 NM out, and not 4 NM out.
  {
    terrain::Ahead a = ahead(43.6259 - 6 / 60.0, -79.3976, landing.groundFt + 240, 0, 120, 0);
    expect(a.known && a.phase == Cruise && a.cautionS <= 40, "Level 240 ft over the lake 6 NM out", a);
    a = ahead(43.6259 - 4 / 60.0, -79.3976, landing.groundFt + 240, 0, 120, 0);
    expect(a.known && a.phase == Landing && !alerted(a), "Level 240 ft over the lake 4 NM out", a);
  }

  // Descending, Appendix 3's Tables A and E: by the height in column E the warning is up, so that
  // levelling off still keeps 200 or 100 ft; and a level-off led by 10 % of the vertical speed, as by
  // hand, to 500 ft in cruise and 250 ft landing (§4.2, §4.3) raises nothing on the way down or through
  // the pull. Nor does column F's own height.
  struct Descent {
    Where* where;
    float fpm, warningFt, cautionFt, levelFt;  // Columns A, E and F, and where the level-off ends.
  };
  const Descent descents[] = {{&cruise, 500, 226, 550, 500},  {&cruise, 1000, 254, 600, 500},
                              {&cruise, 2000, 317, 800, 500}, {&inbound, 1000, 254, 600, 500},
                              {&landing, 500, 109, 300, 250}, {&landing, 750, 114, 325, 250},
                              {&landing, 1000, 121, 350, 250}};
  for (const Descent& d : descents) {
    const Where& w = *d.where;
    terrain::Ahead a = ahead(w.latitude, w.longitude, w.groundFt + d.warningFt, w.track, w.knots, -d.fpm);
    snprintf(what, sizeof(what), "%s, %.0f fpm down at %.0f ft: the warning", w.name, d.fpm, d.warningFt);
    expect(a.known && a.phase == w.phase && a.warningS <= 20, what, a);
    // Between the panel's own two heights: the caution alone.
    Margins m = margins(w.phase, true);
    float between = (cautionHeightFt(m, -d.fpm) + warningHeightFt(m, -d.fpm)) / 2;
    a = ahead(w.latitude, w.longitude, w.groundFt + between, w.track, w.knots, -d.fpm);
    snprintf(what, sizeof(what), "%s, %.0f fpm down at %.0f ft: the caution, no warning", w.name, d.fpm, between);
    expect(a.known && a.cautionS <= 40 && !(a.warningS <= 20), what, a);
    // The level-off by hand: begun 10 % of the rate above the level, at a quarter g. Checked
    // on the way down, 2, 4, 6 and 8 s before it, and at each quarter of the pull.
    float sink = d.fpm / 60, pull = .25f * 32.174f, stop = sink / pull, from = d.levelFt + d.fpm * .1f;
    bool quiet = true;
    terrain::Ahead worst;
    for (int k = -4; k <= 4; k++) {
      float s = fmaxf(0, k * stop / 4), before = k < 0 ? -k * 2 * sink : 0;
      float heightFt = from + before - (sink * s - .5f * pull * s * s);
      a = ahead(w.latitude, w.longitude, w.groundFt + heightFt, w.track, w.knots, -(d.fpm - pull * s * 60));
      if (quiet) worst = a;
      if (alerted(a) || !a.known) quiet = false;
    }
    snprintf(what, sizeof(what), "%s, %.0f fpm down, level-off led by 10 %% to %.0f ft", w.name, d.fpm, d.levelFt);
    expect(quiet, what, worst);
    // Nor in column F's own case.
    a = ahead(w.latitude, w.longitude, w.groundFt + d.cautionFt, w.track, w.knots, -d.fpm);
    snprintf(what, sizeof(what), "%s, %.0f fpm down at %.0f ft, column F", w.name, d.fpm, d.cautionFt);
    expect(a.known && !alerted(a), what, a);
  }

  // Take-off (Appendix 3 §1.1, Note 1 of the alternate Table 3.1.1): after a lift-off from Billy
  // Bishop, south over the lake 2.5 NM out and so past the field's own keep-out: an alert within
  // 100 ft of the water, none at 150 or above 250 ft. Then 1,000 ft above the runway the take-off is over.
  {
    airGroundState.state = AirGround::Ground;
    ahead(43.6275, -79.3962, 255, 250, 20, 0);
    airGroundState.state = AirGround::Airborne;
    ahead(43.6275, -79.3962, 300, 250, 90, 500);
    terrain::Ahead a = ahead(landing.latitude, landing.longitude, landing.groundFt + 90, 180, 100, 0);
    expect(a.known && a.phase == Takeoff && a.cautionS <= 40, "Take-off: level 90 ft over the lake", a);
    a = ahead(landing.latitude, landing.longitude, landing.groundFt + 150, 180, 100, 0);
    expect(a.known && a.phase == Takeoff && !alerted(a), "Take-off: level 150 ft over the lake", a);
    a = ahead(landing.latitude, landing.longitude, landing.groundFt + 260, 180, 100, -400);
    expect(a.known && a.phase == Takeoff && !alerted(a), "Take-off: 260 ft over the lake, 400 fpm down", a);
    a = ahead(landing.latitude, landing.longitude, 251 + 1010, 180, 100, 0);
    expect(a.known && a.phase == Cruise, "Take-off: 1,010 ft above the runway, over", a);
    a = ahead(landing.latitude, landing.longitude, landing.groundFt + 150, 180, 100, 0);
    expect(a.known && a.phase == Cruise && a.cautionS <= 40, "Then level 150 ft over the lake: cruise", a);
  }
  // The phase goes by the height over the runway: 850 ft over KGCN's, at 7,460 ft, 4 NM out
  // and closing, is the landing; 1,050 ft over it is not.
  terrain::Ahead a = ahead(36.03, -112.13, 6609 + 850, 180, 120, 0);
  expect(a.phase == Landing, "Landing phase 850 ft over a field at 6,609 ft", a);
  a = ahead(36.03, -112.13, 6609 + 980, 180, 120, 0);
  expect(a.phase == Landing, "Landing held 980 ft over it, within the 100 ft it is held by", a);
  a = ahead(36.03, -112.13, 6609 + 1050, 180, 120, 0);
  expect(a.phase == Cruise, "Cruise 1,050 ft over it, above the landing's 1,000 ft", a);
  a = ahead(36.03, -112.13, 6609 + 950, 180, 120, 0);
  expect(a.phase == Cruise, "And still cruise back at 950 ft: the landing begins at 900", a);

  // What the look-ahead costs on this machine: a minute ahead over the lake and at Denali,
  // and the lookup of the nearest threshold done every 2 s.
  {
    auto time = [](const char* name, auto&& f) {
      constexpr int n = 2000;
      auto start = std::chrono::steady_clock::now();
      for (int i = 0; i < n; i++) f();
      printf("cost %-40s %6.2f us\n", name,
             std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / n);
    };
    ahead(63.042, -151.007, 16400, 0, 100, 0);
    time("look-ahead, level into Denali", [] {
      volatile float s = terrain::lookAhead(63.042, -151.007, 16400 * .3048f, 0, 0, 100 * .5144f, 0, nullptr, 0).cautionS;
      (void)s;
    });
    ahead(43.50, -79.38, 1000, 180, 250, 0);
    time("look-ahead, a minute over the lake", [] {
      volatile float s = terrain::lookAhead(43.50, -79.38, 1000 * .3048f, 180, 0, 250 * .5144f, 0, nullptr, 0).cautionS;
      (void)s;
    });
    time("nearest runway threshold, Toronto", [] {
      volatile float s = terrain::nearestThreshold(43.50, -79.38).nm;
      (void)s;
    });
  }
  terrain::phasing = terrain::Phasing{};
}

// ---- The engine-out glide -------------------------------------------------------------------
#include "TerrainAccidents.h"
void check(bool ok, const char* what) {
  if (ok) return;
  printf("FAIL %s\n", what);
  failures++;
}
// The GPS track and groundspeed a heading and the airspeed give in a wind.
void glideTrack(float magnetic, float windFrom, float windKt) {
  float heading = (magnetic + north.variation) * terrain::degree, to = (windFrom + 180) * terrain::degree;
  float tas = shown.tas ? shown.tasKt : 118;
  float n = tas * cosf(heading) + windKt * cosf(to), e = tas * sinf(heading) + windKt * sinf(to);
  gps.knots = sqrtf(n * n + e * e);
  gps.track = fmodf(atan2f(e, n) / terrain::degree + 360, 360);
}
// Cruising somewhere on the cabin sensors in a wind, long enough for the panel to have learned
// it: the GPS track and groundspeed are the heading and airspeed with the wind added.
void glideCruise(double latitude, double longitude, float altitudeFt, float magnetic, float windFrom, float windKt) {
  liveCruise();
  *glide::panel = glide::Panel();
  *glide::sweep = glide::Sweep();
  leg = ActiveLeg{};
  director.disengage();
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.altitudeFt = altitudeFt;
  altitudeTape.value = altitudeFt - baroOffsetFt;
  cabin.bank = cabin.pitch = 0;
  cabinHeading.degrees = magnetic;
  headingRibbon.legend = int(lroundf(magnetic)) % 360;
  page = Instrument;
  show();
  glideTrack(magnetic, windFrom, windKt);
  for (int i = 0; i < 100; i++) {
    later();
    show();
  }
}
// Steps the map until its picture and a whole glide sweep over read ground are in.
void settleGlideMap(const char* name) {
  int steps = 0;
  for (; steps < 400 && page == MapPage; steps++) {
    later();
    show();
    const terrain::MapPicture* p = terrain::picture;
    const glide::Result& r = *glide::result;
    if (steps >= 14 && p && p->complete && p->serial == mapState.serial && terrain::profile && glide::panel->known && r.reach &&
        !r.partial && glide::panel->areaLit >= 1)
      break;
  }
  check(steps < 400 && page == MapPage, fmt("%s: the map and the glide's area never settled", name));
}
// What the glide costs: the worker's sweep, and the map frame with and without its layer.
void glideCost(const char* name) {
  // The sweep again, by the clock, in the shares the panel's worker takes it in.
  using Clock = std::chrono::steady_clock;
  glide::Sweep sweep;
  terrain::GlideGround ground;
  glide::Ask ask = glide::ask;
  ask.want = ask.reach = true;
  glide::sweepSamples = 0;
  double all = 0, worst = 0;
  int requests = 0;
  for (bool done = false; !done && requests < 100; requests++) {
    auto start = Clock::now();
    done = sweep.step(ask, ground, 16);
    double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    all += ms;
    worst = ms > worst ? ms : worst;
  }
  unsigned samples = glide::sweepSamples;
  double with = frameMs(40);
  bool area = glide::panel->area;
  float lit = glide::panel->areaLit;
  glide::panel->area = false;
  glide::panel->areaLit = 0;
  double without = frameMs(40);
  glide::panel->area = area;
  glide::panel->areaLit = lit;
  show();
  printf("%-26s sweep %.2f ms over %d requests, worst %.2f ms, %u ground samples, step %.0f m  map frame %.2f ms, %.2f without the area\n",
         name, all, requests, worst, samples, sweep.stepNm * 1852, with, without);
}
float reachToward(float trueBearing) {
  return glide::result->reachNm[int(lroundf(fmodf(trueBearing + 360, 360) / (360.f / glide::radials))) % glide::radials];
}
void glideTerrainScenes() {
  const glide::Panel& panel = *glide::panel;
  // North of Pitt Meadows at 4,500 ft in a 15 kt westerly: flat valley to the south and east,
  // the Coast Mountains to the north. The area leans downwind and stops at the mountains.
  glideCruise(49.262, -122.745, 4500, 164, 270, 15);
  check(positionKeeper.windKnown() && fabsf(remainderf(positionKeeper.windFrom() - 270, 360)) < 12 &&
            fabsf(positionKeeper.windKt() - 15) < 4,
        "glide: the wind was not learned");
  act(OpenMap, 0);
  mapState.range = 2;
  setMapUp(NorthUp);
  mapState.profileOpen = false;
  settleGlideMap("glide-reach-pitt-meadows");
  {
    const glide::Result& r = *glide::result;
    float still = (4500 - 1000) * 9.7f / 6076.12f;
    printf("glide over Pitt Meadows: reach south-east %.1f, south %.1f, south-west %.1f, north %.1f NM (still air over flat ground %.1f); "
           "wind %03.0f at %.0f kt; best %s, %ld ft\n",
           reachToward(120), reachToward(180), reachToward(240), reachToward(0), still, positionKeeper.windFrom(),
           positionKeeper.windKt(), panel.anyField ? airportIdent(panel.best.airport) : "none", lroundf(panel.best.spare.ft));
    check(r.terrain && reachToward(120) > reachToward(240) + .5f, "glide: the area does not lean downwind");
    check(reachToward(0) < reachToward(180) - 1, "glide: the mountains to the north do not cut the area");
    check(panel.inReach && !strcmp(airportIdent(panel.best.airport), "CYPK") && panel.reaches(uint16_t(airportIndex("CYPK"))),
          "glide: Pitt Meadows is not the field in reach from over it");
    check(nearest.known && nearest.glideFt >= 0, "glide: the nearest aerodrome is not tagged as reached");
  }
  glideCost("glide-reach-pitt-meadows");
  save("glide-reach-pitt-meadows");
  // Emergency opens on the fields and declares nothing; back is the page it came from. The map
  // has the whole screen and no menu, so the page is opened as its key would.
  act(OpenEmergency, 0);
  later();
  show();
  later();
  show();
  check(page == Emergency && !panel.active && panel.offer[0] != glide::noAirport, "glide: Emergency did not open on the fields");
  save("emergency-pitt-meadows");
  press(CloseEmergency);  // Close, top right as on every page.
  later();
  show();
  check(page == MapPage && !panel.active && !leg.active && !director.on, "glide: back from Emergency is not the map");
  act(CloseMap, 0);

  // In the valley of the upper Pitt at 3,000 ft, still air: ridges on both sides. The area is
  // the valley floor, not a circle.
  glideCruise(49.380, -122.535, 3000, 340, 0, 0);
  act(OpenMap, 0);
  mapState.range = 2;
  setMapUp(NorthUp);
  mapState.profileOpen = false;
  settleGlideMap("glide-valley-ridge");
  {
    float least = 1e9f, most = 0;
    for (int i = 0; i < glide::radials; i++) {
      least = fminf(least, glide::result->reachNm[i]);
      most = fmaxf(most, glide::result->reachNm[i]);
    }
    printf("glide in the valley: reach from %.1f to %.1f NM round the compass; best %s, %ld ft\n", least, most,
           panel.anyField ? airportIdent(panel.best.airport) : "none", panel.anyField ? lroundf(panel.best.spare.ft) : 0);
    check(most > 2.5f * fmaxf(least, .2f) && least < 1.5f, "glide: the ridges do not cut the area in the valley");
  }
  glideCost("glide-valley-ridge");
  save("glide-valley-ridge");
  act(CloseMap, 0);

  // A glide declared from the map: north-east of Pitt Meadows at 5,500 ft, heading away.
  glideCruise(49.262, -122.615, 5500, 40, 250, 12);
  act(OpenMap, 0);
  mapState.range = 3;
  setMapUp(NorthUp);
  mapState.profileOpen = false;
  settleGlideMap("glide-declared");
  act(OpenEmergency, 0);
  later();
  show();
  later();
  show();
  int fields = 0;
  while (fields < glide::Panel::offers && panel.offer[fields] != glide::noAirport) fields++;
  check(page == Emergency && fields > 0 && panel.inReach, "glide: no field is offered north-east of Pitt Meadows");
  uint16_t chosen = panel.offer[0];
  float offered = panel.best.spare.ft;
  save("emergency-fields");
  press(GlideTo, 0);  // The first row: the best field.
  check(page == MapPage && panel.active && leg.active && !strcmp(leg.to.ident, airportIdent(chosen)) && leg.planIndex < 0,
        "glide: the first row did not declare the glide to the best field");
  check(director.on && director.vertical == FlightDirector::Glide, "glide: the director is not holding best glide");
  // No words: the field and the height to spare are the bar's.
  check(!panel.notice[0], "glide: the declaration wrote what the bar says");
  printf("glide declared to %s (offered with %ld ft)\n", leg.to.ident, lroundf(offered));
  later();
  show();
  save("glide-declared-said");
  check(mapState.up == TrackUp && !mapState.profileOpen && !mapState.panned, "glide: the map was not set for the glide");
  check(director.lateral == FlightDirector::Nav, "glide: the director is not following the leg to the field");
  // Turned toward the field and settled on the speed, as the pilot would: the turn's cost goes.
  float before = panel.now.spare.ft;
  cabinHeading.degrees = fmodf(panel.now.bearing - north.variation + 360, 360);
  headingRibbon.legend = int(lroundf(cabinHeading.degrees)) % 360;
  liveIas = 88;
  show();
  glideTrack(cabinHeading.degrees, 250, 12);
  settleGlideMap("glide-declared");
  for (int i = 0; i < 20; i++) {
    later();
    show();
  }
  check(panel.active && panel.judged && panel.now.spare.ft > before + 200, "glide: turning toward the field did not give the turn's height back");
  check(director.speedTarget == aircraft.glideKt && panel.onSpeed, "glide: the bars are not for best glide");
  check(fabsf(panel.spareFt - panel.now.spare.ft) < 150 && fmodf(panel.spareFt, 50) == 0, "glide: the figure shown is not the margin in round numbers");
  check(terrain::profile && fabsf(remainderf(terrain::profile->bearing - panel.now.bearing, 360)) < 2 &&
            terrain::profile->rangeNm >= panel.now.nm && terrain::profile->rangeNm < panel.now.nm * 1.6f + 1,
        "glide: the profile is not cut along the line to the field");
  glideCost("glide-declared-map");
  save("glide-declared-map");
  // The profile, in the map's place: the glide's path to the field over the ground.
  act(MapProfile, 2);
  later();
  show();
  check(mapState.profileOpen && profileBox.y == sideBox.y, "glide: PROFILE did not put the profile in the map's place");
  save("glide-declared-profile");
  act(MapProfile, 1);
  later();
  show();
  check(!mapState.profileOpen, "glide: MAP did not bring the map back");
  // Emergency while gliding: the field, up to two others in reach, and End glide.
  act(OpenEmergency, 0);
  later();
  show();
  later();
  show();
  check(page == Emergency && panel.active && panel.offer[0] != chosen && panel.offer[1] != chosen &&
            panel.offer[2] == glide::noAirport,
        "glide: Emergency while gliding does not offer the other fields");
  save("emergency-gliding-map");
  press(CloseEmergency);
  later();
  show();
  // The same glide on the flight display.
  act(CloseMap, 0);
  for (int i = 0; i < 6; i++) {
    later();
    show();
  }
  check(page == Instrument && panel.active && targetAt(altitudeSheet.x + 20, 200) < 0, "glide: the altitude tape still sets a target");
  save("glide-declared-flight");
  // End glide puts back what was there: no leg, the director off, the map as it was.
  menuTo(menuEmergency);
  later();
  show();
  later();
  show();
  press(GlideEnd);  // In the head, beside Close.
  later();
  show();
  check(!panel.active && !leg.active && !director.on && mapState.up == NorthUp && !mapState.profileOpen && mapState.range == 3,
        "glide: End glide did not put things back");
}

// ---- Flown into rising ground ---------------------------------------------------------------
// Not posed: the simulator flies, and the panel knows only what its sensors tell it, through the
// same processing as in the air (the GPS's fixes, the baro, the IMU and the pod, with their noise,
// lag and link holes, in a light wind). Level up the valley toward its wall, as a pilot who has not
// seen it would fly. Each alert is logged as it first shows, with the truth at that moment.
struct TerrainEvent {
  const char* text;
  float seconds, heightFt, warningS;  // When, and the panel's seconds to 50 ft off the ground.
};
std::vector<TerrainEvent> terrainEvents;
float flownS = 0;  // How long the last flight lasted.
// Flies until `seconds` have gone or the aircraft has hit; `escape` pulls up at full power once
// PULL UP shows. Returns the events.
void flyIntoTerrain(const char* name, double latitude, double longitude, float altitudeFt, float trueHeading,
                    float seconds, bool escape) {
  terrainEvents.clear();
  Mount kept = mount;
  mount = Mount{};
  startSim(latitude, longitude, 1000, trueHeading);
  flySim(1500);  // The first picture of the ground under it places the aircraft over it.
  flight.altitude = altitudeFt * flight.foot;
  flight.placeOver(flight.ground, false);
  flySim(20000);  // The sensors and their filters settle on the new altitude.
  const char* was = nullptr;
  float climbFrom = NAN;
  uint32_t t = 0;
  for (; t < uint32_t(seconds * 1000) && !flight.crashed; t += 20) {
    hostMillis += 20;
    uint32_t now = millis();
    feedSimGround(now, .02f);
    flight.step(.02f);
    takeReadings(now);
    if (t % 5000 == 0)
      printf("%-24s %5.1f s  %5.0f ft over the ground, %5.0f ft MSL, %s%s", name, t * .001f, flight.height / flight.foot,
             flight.altitude / flight.foot, alerts.text ? alerts.text : "no alert", "\n");
    if (t % 60) continue;
    prepareFrame(now);
    if (alerts.text && (!was || strcmp(alerts.text, was))) {
      const terrain::Mesh* m = terrain::front;
      float ahead = m && m->looked ? m->ahead.warningS : NAN;
      terrainEvents.push_back({alerts.text, t * .001f, flight.height / flight.foot, ahead});
      printf("%-24s %5.1f s  %-16s %5.0f ft over the ground, %5.0f ft MSL, laser %5.0f, IAS %3.0f, warning point %4.1f s "
             "ahead, %s%s",
             name, t * .001f, alerts.text, flight.height / flight.foot, flight.altitude / flight.foot,
             shown.agl.feet, shown.iasKt, ahead, m ? clearance::phaseName(m->ahead.phase) : "-", "\n");
      if (!strcmp(alerts.text, "PULL UP")) {
        drawPage();
        save(name);
      }
    }
    was = alerts.text;
    if (escape && was && !strcmp(was, "PULL UP") && !isfinite(climbFrom)) {
      climbFrom = flight.altitude / flight.foot;
      flight.throttle = 1;
      flight.commandBank = 0;
      flight.commandPitch = 12;
    }
  }
  flownS = t * .001f;
  printf("%-24s %s after %.1f s, %.0f ft over the ground%s", name, flight.crashed ? "hit the ground" : "still flying",
         t * .001f, flight.height / flight.foot, "\n");
  mount = kept;
}
// Flown with the flight director on and a pilot who follows it: the bank and pitch it asks for, full power
// while it escapes the ground ahead, cruise power otherwise. What it chose, when, and how close the ground came.
struct DirectorFlight {
  uint8_t escape = 0;  // The first escape's kind.
  int8_t side = 0;
  int escapes = 0;
  float startedS = NAN, endedS = NAN, leastFt = INFINITY;
  bool hit = false, turned = false;  // Turned: an escape was, or became, the half turn.
  float slowestKt = INFINITY;  // The least airspeed in an escape.
  int otherSide = 0;           // Frames the half turn asked the other side's bank, before its last 30 degrees.
  int sides = 0;               // Half turns begun on a side other than the first's within the same escape.
};
// How the air and the pilot differ from the plain case: a wind (from, knots); a start slower than cruise; and a
// pilot who banks the wrong way, 30 degrees against the half turn, for `wrongWayS` as it begins, then follows.
struct DirectorAir {
  float windFrom = 0, windKt = NAN, startKt = NAN, wrongWayS = 0;  // NAN: the model's own wind, its cruise.
  float holdS = 0;  // For the pictures: the pilot holds the attitude that long into the first escape.
};
// `ignoreTurnS`: the pilot holds the wings level that long into the first half turn, for the pictures of the
// box calling for it.
DirectorFlight flyDirector(const char* name, double latitude, double longitude, float altitudeFt, float trueHeading,
                           float seconds, float ignoreTurnS = 0, DirectorAir air = {}) {
  DirectorFlight r;
  Mount kept = mount;
  mount = Mount{};
  startSim(latitude, longitude, 1000, trueHeading);
  // The gusts from the same start every flight: carried on from the scenes before, each flight's turbulence
  // was theirs, and fd-escape-wall-tailwind's slowest speed moved from 84 kt to 76 with what had run first.
  const FlightModel fresh;
  flight.seed = fresh.seed, flight.sideSeed = fresh.sideSeed;
  flySim(1500);
  flight.altitude = altitudeFt * flight.foot;
  flight.placeOver(flight.ground, false);
  if (isfinite(air.windKt)) flight.setWind(air.windFrom, air.windKt);
  flySim(20000);
  if (isfinite(air.startKt)) flight.forward = air.startKt * flight.knot;
  director.engage(directorInputs());
  bool saved = false, savedTurn = false;
  float turnAt = NAN;
  uint8_t was = 0;
  int8_t sideWas = 0;
  float bankWas = 0;
  for (uint32_t t = 0; t < uint32_t(seconds * 1000) && !flight.crashed; t += 20) {
    hostMillis += 20;
    uint32_t now = millis();
    feedSimGround(now, .02f);
    flight.step(.02f);
    takeReadings(now);
    bool holding = isfinite(r.startedS) && t * .001f < r.startedS + air.holdS;
    if (director.valid && !holding) {
      bool turnNow = isfinite(turnAt);
      flight.commandBank = turnNow && t * .001f < turnAt + ignoreTurnS ? 0
                           : turnNow && t * .001f < turnAt + air.wrongWayS ? -30.f * director.escapeSide
                                                                          : director.bankTarget;
      flight.commandPitch = director.pitchTarget;
    }
    flight.throttle = director.escaping() ? 1 : flight.cruiseThrottle;
    r.leastFt = fminf(r.leastFt, flight.height / flight.foot);
    if (director.escaping()) {
      r.slowestKt = fminf(r.slowestKt, flight.ias);
      FdInputs in = directorInputs();
      if (director.escape == FlightDirector::EscapeTurn && isfinite(in.heading)) {
        float toGo = director.escapeToGo(in.heading);
        if (toGo > 35 && toGo < 325 && director.bankTarget * director.escapeSide < 0 &&
            fabsf(director.bankTarget) > fabsf(bankWas) + .01f)
          r.otherSide++;
        if (sideWas && director.escapeSide != sideWas) r.sides++;
        sideWas = director.escapeSide;
      }
    } else
      sideWas = 0;
    bankWas = director.bankTarget;
    if (t % 60) continue;
    prepareFrame(now);
    uint8_t now8 = director.escaping() ? uint8_t(director.escape) : 0;
    bool escaping = now8;
    if (escaping && now8 != was) {
      r.escapes += !was;
      r.turned |= director.escape == FlightDirector::EscapeTurn;
      if (!r.escape) r.escape = director.escape, r.side = director.escapeSide, r.startedS = t * .001f;
      const terrain::Ahead& a = lastAhead;
      printf("%-24s %5.1f s  escape: %s%s, %5.0f ft over the ground, climb clears %5.0f ft, left %5.0f, right %5.0f%s", name,
             t * .001f, director.escape == FlightDirector::EscapeTurn ? "turn " : "climb",
             director.escape == FlightDirector::EscapeTurn ? (director.escapeSide < 0 ? "left" : "right") : "",
             flight.height / flight.foot, a.climbClearM / .3048f, a.leftClearM / .3048f, a.rightClearM / .3048f, "\n");
    }
    if (!escaping && was) {
      if (!isfinite(r.endedS)) r.endedS = t * .001f;
      printf("%-24s %5.1f s  escape over: %s %03d, %d ft selected, %5.0f ft over the ground%s", name, t * .001f,
             director.lateralName(), int(lroundf(director.selectedHeading)) % 360, director.selectedAltitude,
             flight.height / flight.foot, "\n");
    }
    if (now8 == FlightDirector::EscapeTurn && was != now8) turnAt = t * .001f;
    was = now8;
    if (air.holdS > 0 && isfinite(r.startedS) && fabsf(t * .001f - r.startedS - (air.holdS - .2f)) < .03f) {
      drawPage();
      char heldName[64];
      snprintf(heldName, sizeof(heldName), "%s-unflown", name);
      save(heldName);
    }
    // The pictures: four seconds into the first escape, the box and the cards amber; and into the first turn.
    if (escaping && !saved && t * .001f >= r.startedS + 4) {
      drawPage();
      save(name);
      saved = true;
    }
    for (float at : {.36f, 1.5f, 2.5f, ignoreTurnS - .16f, ignoreTurnS + 1.2f})
      if (ignoreTurnS > 0 && now8 == FlightDirector::EscapeTurn && fabsf(t * .001f - turnAt - at) < .03f) {
        drawPage();
        char turnName[64];
        snprintf(turnName, sizeof(turnName), "%s-unflown-%d", name, int(lroundf(at * 10)));
        save(turnName);
      }
    if (now8 == FlightDirector::EscapeTurn && !savedTurn && t * .001f >= turnAt + 6) {
      drawPage();
      char turnName[64];
      snprintf(turnName, sizeof(turnName), "%s-turn", name);
      save(turnName);
      savedTurn = true;
    }
  }
  r.hit = flight.crashed;
  printf("%-24s %s after %.0f s; the ground at least %.0f ft below, %.0f kt the slowest in an escape%s", name,
         r.hit ? "hit the ground" : "still flying", seconds, r.leastFt, r.slowestKt, "\n");
  director.disengage();
  mount = kept;
  return r;
}
// When `text` first showed, in seconds of the flight; NAN if it never did.
float terrainSaidAt(const char* text) {
  for (auto& e : terrainEvents)
    if (!strcmp(e.text, text)) return e.seconds;
  return NAN;
}
int main(int argc, char** argv) {
  if (argc < 2) {
    puts("usage: TerrainScenes <store root> [<output folder> | accidents]   (accidents: only the accident cases)");
    return 2;
  }
  if (!terrainpack::open(argv[1])) {
    printf("no terrain store under %s\n", argv[1]);
    return 2;
  }
  bool onlyAccidents = argc > 2 && !strcmp(argv[2], "accidents");
  if (argc > 2 && !onlyAccidents) folder = argv[2];
  for (int i = 0; i < guard; i++) memory[i] = memory[guard + W * H + i] = 0xdead;
  frame = memory + guard;
  loadPanelSettings();
  frameRate = 42;
  terrain::base = terrainpack::store.base;
  unsigned runways = 0;
  terrain::runways = static_cast<const terrain::Runway*>(terrainpack::loadRunways(runways));
  terrain::runwayCount = runways;
  printf("%u runways\n", runways);
  unsigned obstacles = 0;
  if (const void* data = terrainpack::loadObstacles(obstacles))
    terrain::obstacleSet = new terrain::Obstacles{static_cast<const terrain::Obstacle*>(data), obstacles};
  printf("%u obstacles\n", obstacles);
  terrain::fetch = readNow;
  if (onlyAccidents) {
    accidentCases();
    return failures != 0;
  }
  // The panel reads a chunk in pieces through a small buffer, from the start of its sector:
  // the same bytes as one read of the whole chunk.
  {
    std::vector<int16_t> whole(terrainpack::chunkSide * terrainpack::chunkSide), pieces(whole.size());
    std::vector<uint8_t> bounce(4096);
    const long places[][3] = {{0, 217, 470}, {1, 108, 235}, {3, 27, 58}, {7, 1, 3}, {0, 200, 300}, {2, 60, 120}};
    int compared = 0;
    for (const auto& p : places) {
      auto a = terrainpack::read(int(p[0]), p[1], p[2], whole.data());
      std::fill(pieces.begin(), pieces.end(), int16_t(0x5555));
      auto b = terrainpack::read(int(p[0]), p[1], p[2], pieces.data(), bounce.data(), bounce.size());
      if (a != b || (a == terrainpack::Read && whole != pieces)) {
        printf("FAIL chunk L%ld %ld,%ld read in pieces differs\n", p[0], p[1], p[2]);
        failures++;
      }
      compared += a == terrainpack::Read;
    }
    printf("%d chunks read in pieces match\n", compared);
  }
  // Departing Pitt Meadows toward Golden Ears, and low over Pitt Lake with ridges above.
  terrainScene("terrain-pitt-meadows", 49.205, -122.700, 2500, 20, 0, 1.5f);
  terrainScene("terrain-pitt-lake-low", 49.300, -122.620, 1200, 15, -15, 1);
  terrainScene("terrain-final", 49.2120, -122.640, 1000, 232, 0, -3);  // Three miles out, a little south of 26L.
  terrainScene("terrain-coast-mountains", 49.080, -122.600, 9500, 345, 0, 0);
  // Toronto from over the lake, and from the ground at Billy Bishop.
  terrainScene("terrain-toronto", 43.580, -79.380, 1800, 340, 8, 0);
  terrainScene("terrain-toronto-runway", 43.6275, -79.3962, 262, 260, 0, 0);
  // Across the continent: these need the North America store, and render as sea without it.
  terrainScene("terrain-banff", 51.120, -115.400, 7500, 300, 0, 0);
  terrainScene("terrain-denali", 62.700, -150.800, 11500, 0, 0, 0);
  terrainScene("terrain-grand-canyon", 36.020, -112.300, 8500, 60, 10, 0);
  terrainScene("terrain-juneau", 58.280, -134.380, 2500, 295, -10, 0);  // Up Gastineau Channel.
  terrainScene("terrain-mexico-city", 19.300, -99.000, 10500, 120, 0, 0);
  // Toward the Cedar Hill masts south-west of Dallas at 2,000 ft: the tallest stand higher than
  // the aircraft, in red; the shorter ones in amber.
  terrainScene("terrain-obstacles", 32.640, -96.880, 2000, 225, 0, 0);
  if (terrain::mastCount < 3) {
    printf("FAIL terrain-obstacles: %d masts drawn\n", terrain::mastCount);
    failures++;
  }
  // Low in a valley, heading for its wall: the terrain warning, and the ground the aircraft
  // cannot clear turns red.
  terrainScene("terrain-warning", 49.380, -122.535, 1200, 74, 0, 0);
  if (!sceneAlert || strcmp(sceneAlert, "PULL UP")) {
    printf("FAIL terrain-warning: the alert is %s\n", sceneAlert ? sceneAlert : "none");
    failures++;
  }
  // Cruising high over the same valley: no alert.
  terrainScene("terrain-clear", 49.380, -122.535, 6500, 74, 0, 0);
  if (sceneAlert) {
    printf("FAIL terrain-clear: the alert is %s\n", sceneAlert);
    failures++;
  }
  {
    // Each sets the airborne state its looks need; the scenes after it go on from the panel's own.
    AirGround kept = airGroundState;
    lookAheadChecks();
    clearanceChecks();
    accidentCases();
    airGroundState = kept;
  }
  // Names in the outside view. Direct to Bandera, 6.7 NM ahead: the beacon on the horizon and
  // the strip's post are on the same bearing, and its name was drawn by both, one on the other.
  // On the final into Boeing Field the leg ends at the runway's threshold, which stands on the
  // aerodrome: its name and the aerodrome's were drawn on each other. And over 40 NM out, before
  // the waypoint has a sign, the beacon's name keeps the name of a strip on the same bearing,
  // Bandera 11 NM ahead, off it: at 5,500 ft, as the pass ahead is TERRAIN at 4,600, 1,400 ft over the
  // ground, and the escape it begins takes the beacon's name away with the director's box.
  {
    auto airport = [](const char* ident) {
      for (unsigned i = 0; i < navdata::airportCount; i++)
        if (!strcmp(navdata::airports[i].ident, ident)) return airportWaypoint(i);
      printf("FAIL names: no %s in the navigation data\n", ident);
      failures++;
      return Waypoint{};
    };
    namedOnce("names-direct-strip", 47.455, -121.70, 2800, 104, airport("4W0"), true, nullptr);
    Waypoint threshold{};
    strcpy(threshold.ident, "RW14R");
    threshold.latitude = 47.5385;
    threshold.longitude = -122.3098;
    threshold.elevationFt = 18;
    threshold.kind = FixPoint;
    namedOnce("names-final-threshold", 47.6036, -122.3648, 1530, 150.3f, threshold, true, "KBFI");
    namedOnce("names-far-waypoint", 47.455, -121.70, 2800, 297, airport("KBFI"), true, nullptr);
    // With the flight director on the beacon has no name, and the post has it.
    namedOnce("names-directed", 47.6036, -122.3648, 1530, 150.3f, threshold, true, "KBFI", true);
    namedOnce("names-beyond-signs", 47.3501, -121.2738, 5500, 284.3f, airport("KBFI"), false, "4W0");
  }
  // The moving map and the profile: out of Pitt Meadows toward Golden Ears, low in the same
  // valley as the warning, and north-up over Toronto and the lake.
  mapScene("map-pitt-meadows", 49.205, -122.700, 2500, 20, 3, TrackUp);
  mapScene("map-pitt-meadows-profile", 49.205, -122.700, 2500, 20, 3, TrackUp, true);
  // Low in the valley the warning is raised and the map gives way to the attitude.
  mapScene("map-valley-low", 49.380, -122.535, 1200, 74, 2, TrackUp);
  if (!sceneAlert || page != Instrument) {
    printf("FAIL map-valley-low: the map stayed over a warning\n");
    failures++;
  }
  // High enough to clear it by a little: the ridge ahead is tight.
  // With the profile shut its caution is a chip at the foot of the map, with the pick.
  mapScene("map-valley-tight", 49.380, -122.535, 3000, 74, 2, TrackUp);
  mapScene("map-valley-tight-profile", 49.380, -122.535, 3000, 74, 2, TrackUp, true);
  mapScene("map-coast-mountains", 49.080, -122.600, 9500, 345, 4, NorthUp, true);
  mapScene("map-toronto", 43.580, -79.380, 1800, 340, 3, NorthUp);
  glideTerrainScenes();
  airspaceScenes(argc > 3 ? argv[3] : "tests/data");
  airspace::publish(nullptr);  // The scenes after this are as they were before there was airspace.
  // Flown, not posed: out of Pitt Meadows level at 1,200 ft toward Golden Ears, the ground rising
  // from the valley floor into the mountains, and the pilot not looking.
  flyIntoTerrain("flown-into-terrain", 49.215, -122.690, 1200, 36, 400, false);
  {
    // The caution in time to think, the warning in time to climb: as far ahead of the ground as
    // the look-ahead promises, with the GPS's lag and the wind in it.
    float caution = terrainSaidAt("TERRAIN"), warning = terrainSaidAt("PULL UP");
    if (!flight.crashed || !(flownS - caution >= 30) || !(flownS - warning >= 15) || !(caution < warning)) {
      printf("FAIL flown-into-terrain: TERRAIN at %.1f s, PULL UP at %.1f s, %s at %.1f s%s", caution, warning,
             flight.crashed ? "hit" : "still flying", flownS, "\n");
      failures++;
    }
  }
  // The same, with the pilot pulling up at full power the moment PULL UP shows: it clears, and the
  // panel says so by going quiet, then calls the speed the steep climb has cost.
  flyIntoTerrain("flown-escape", 49.215, -122.690, 1200, 36, 260, true);
  if (flight.crashed || !isfinite(terrainSaidAt("PULL UP"))) {
    printf("FAIL flown-escape: %s%s", flight.crashed ? "hit the ground despite the climb" : "no PULL UP", "\n");
    failures++;
  }
  // The flight director on, holding 1,200 ft on the same line toward Golden Ears: the ground ahead takes it
  // off the altitude held, the pilot follows, and it never meets the ground.
  {
    DirectorFlight f = flyDirector("fd-escape-golden-ears", 49.215, -122.690, 1200, 36, 400);
    if (f.hit || !f.escape || !(f.leastFt > 150) || f.otherSide || f.sides) {
      printf("FAIL fd-escape-golden-ears: %s, %d escapes, the ground %.0f ft below at least%s",
             f.hit ? "hit the ground" : "still flying", f.escapes, f.leastFt, "\n");
      failures++;
    }
  }
  // Low in the valley toward its wall. The climb first, as the manual's rate clears what it can see; the
  // wall beyond it does not clear, and the climb becomes the half turn, to the side with room.
  {
    flyDirector("fd-turn-called", 49.366, -122.610, 1200, 74, 100, 5.5f);  // Only for its pictures.
    DirectorFlight f = flyDirector("fd-escape-valley-wall", 49.366, -122.610, 1200, 74, 240);
    if (f.hit || !f.turned || !(f.leastFt > 100) || f.otherSide || f.sides) {
      printf("FAIL fd-escape-valley-wall: %s, %s, the ground %.0f ft below at least%s", f.hit ? "hit the ground" : "still flying",
             f.turned ? "turned" : "never turned", f.leastFt, "\n");
      failures++;
    }
  }
  // Proves ALR-194.
  // The same wall in the air and with the pilots that make an escape hard: a 25 kt wind behind, toward the wall,
  // and one across from the left; a start at 75 kt, slow; and a pilot who banks the wrong way for 8 s as the
  // half turn begins, then follows the box. Each clears, the half turn never asks the other side's bank before
  // its last 30 degrees nor changes side, and no escape is flown slower than 1.2 times the stall.
  {
    struct Case {
      const char* name;
      DirectorAir air;
    } cases[] = {{"fd-escape-wall-tailwind", {254, 25, NAN, 0}},
                 {"fd-escape-wall-crosswind", {344, 25, NAN, 0}},
                 {"fd-escape-wall-slow", {0, NAN, 75, 0}},
                 {"fd-escape-wall-wrong-way", {0, NAN, NAN, 8}}};
    for (auto& c : cases) {
      DirectorFlight f = flyDirector(c.name, 49.366, -122.610, 1200, 74, 240, 0, c.air);
      if (f.hit || !(f.leastFt > 100) || f.otherSide || f.sides || !(f.slowestKt >= 1.2f * aircraft.stallKt - 1)) {
        printf("FAIL %s: %s, the ground %.0f ft below at least, %d frames the other side, %d changes of side, %.0f kt%s", c.name,
               f.hit ? "hit the ground" : "still flying", f.leastFt, f.otherSide, f.sides, f.slowestKt, "\n");
        failures++;
      }
    }
  }
  // For the pictures only: the climb called and not yet flown, the marker below the box and the chevrons up to it.
  {
    DirectorAir held;
    held.holdS = 3;
    flyDirector("fd-climb-called", 49.215, -122.690, 1200, 36, 160, 0, held);
  }
  // A box canyon: Indian Arm, a fjord a mile wide with walls to 4,000 ft, north up it at 1,000 ft toward its
  // head. Neither side has room for much and the climb does not clear the head: the escape is still flown,
  // and the box followed keeps the aircraft off the walls.
  {
    DirectorFlight f = flyDirector("fd-escape-canyon", 49.330, -122.915, 1000, 0, 300);
    if (f.hit || !f.escape || !(f.leastFt > 100) || f.otherSide || f.sides) {
      printf("FAIL fd-escape-canyon: %s, %d escapes, the ground %.0f ft below at least, %d frames the other side%s",
             f.hit ? "hit the ground" : "still flying", f.escapes, f.leastFt, f.otherSide, "\n");
      failures++;
    }
  }
  // A turn escape under way when the simulator is put somewhere else: the ground it was leaving is
  // not there, and no escape is left over at the new place.
  {
    director.engage(directorInputs());
    director.beginTurn(directorInputs(), 1, millis());
    bool was = director.escaping();
    Waypoint there{};
    there.latitude = 47.527;
    there.longitude = -122.300;
    there.elevationFt = 21;
    jumpTo(there);
    printf("fd-escape-jump            escaping %d before the jump, %d after%s", was, director.escaping(), "\n");
    if (!was || director.escaping()) {
      printf("FAIL fd-escape-jump: %s%s", was ? "the escape came along to the new place" : "no escape to begin with", "\n");
      failures++;
    }
    director.disengage();
  }
  // Starts near a mountain field: 1,500 ft over Golden's field is below the slopes around it, so
  // once the terrain is read, the simulator is lifted to 1,000 ft over the highest ground within
  // 1 NM, and is still well clear of the ground after 6 s toward the field.
  {
    int golden = -1;
    for (unsigned i = 0; i < navdata::airportCount; i++)
      if (!strcmp(navdata::airports[i].ident, "CYGE")) golden = int(i);
    if (golden < 0) {
      puts("FAIL near-start: no CYGE in the navigation data");
      failures++;
    } else {
      Waypoint field = airportWaypoint(unsigned(golden));
      // The spots from three seeds, handed to startNear() as its draws: the clock it mixes in on
      // the panel would make them depend on the frames before.
      const uint32_t seeds[] = {7919u, 104729u, 15485863u};
      int lifted = 0, starts = 0;
      float worstSettled = INFINITY, worstFlown = INFINITY;
      for (uint32_t seed : seeds) {
        nearSeed = seed;
        for (int k = 0; k < 8; k++, starts++) {
          float u = nearRandom(), v = nearRandom();
          // From a flight already under way somewhere lower, as on the panel: its receiver goes on
          // reporting the place left for a quarter of a second after the start, and the terrain
          // asked for then is that place's, not the start's.
          startSim(field.latitude, field.longitude, 1000, 0);
          for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
          flySim(1000);
          startNear(field, u, v);
          float startFt = flight.altitude / flight.foot;
          for (uint32_t waited = 0; simSettling && waited < 6000; waited += 20) flySim(20);
          // Settled: its height over the highest ground within 1 NM, read here every 50 m.
          double lat = simLatitudeNow(), lon = simLongitudeNow();
          double perLon = 1 / (111320.0 * cos(lat * 0.017453292519943295));
          float highest = -INFINITY;
          for (int i = -37; i <= 37; i++)
            for (int j = -37; j <= 37; j++)
              if (i * i + j * j <= 37 * 37) {
                float h = terrain::heightAt(lat + i * 50 / 111320.0, lon + j * 50 * perLon);
                if (isfinite(h)) highest = fmaxf(highest, h);
              }
          DirectLeg d = directLeg(lat, lon, field.latitude, field.longitude);
          float clear = (flight.altitude - highest) / flight.foot, msl = flight.altitude / flight.foot;
          flySim(6000);  // Then 6 s toward the field, 300 m over the ground.
          float flown = flight.height / flight.foot;
          printf("near-start CYGE %u/%d: %.1f NM out, %4.0f ft MSL, %4.0f ft over the highest ground within 1 NM, "
                 "%4.0f ft over the ground 6 s on%s", seed, k, d.nauticalMiles, msl, clear, flown, "\n");
          if (simSettling || !(d.nauticalMiles > 1.49 && d.nauticalMiles < 4.81) || !(msl >= startFt - 1) ||
              !(clear > 995) || !(flown > 950)) {
            printf("FAIL near-start: seed %u start %d, %.0f ft over the highest ground, %.0f ft over the ground 6 s on%s",
                   seed, k, clear, flown, "\n");
            failures++;
          }
          lifted += msl > startFt + 100;
          worstSettled = fminf(worstSettled, clear);
          worstFlown = fminf(worstFlown, flown);
        }
      }
      printf("near-start CYGE: %d of %d starts lifted; at worst %.0f ft over the highest ground within 1 NM, %.0f ft "
             "over the ground 6 s on%s", lifted, starts, worstSettled, worstFlown, "\n");

      // The simulator's ground is its own, whatever the panel believes. With the receiver
      // jammed, the panel reckons on from its last fix at Pitt Meadows, 250 NM away, while the simulator
      // starts near Golden: it must still be lifted clear of the slopes there, and then fly a
      // minute toward the field on the ground under it, read here from the store's finest
      // samples at its true place.
      auto trueGround = [](double latitude, double longitude) {
        double per = 3600 / terrain::base, r = (90 - latitude) * per, c = (longitude + 180) * per;
        long i = long(floor(r)), j = long(floor(c));
        float fr = float(r - i), fc = float(c - j);
        auto h = [](long a, long b) { return terrain::metres(terrain::sample(0, a, b)); };
        return (h(i, j) * (1 - fc) + h(i, j + 1) * fc) * (1 - fr) + (h(i + 1, j) * (1 - fc) + h(i + 1, j + 1) * fc) * fr;
      };
      for (int k = 0; k < 3; k++) {
        startSim(49.215, -122.690, 1500, 90);
        for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
        flySim(1000);
        simSensors.faults.jammed = true;
        flySim(3000);
        nearSeed = 4242u + 977u * k;
        float u = nearRandom(), v = nearRandom();
        startNear(field, u, v);
        for (uint32_t waited = 0; simSettling && waited < 6000; waited += 20) flySim(20);
        double lat = simLatitudeNow(), lon = simLongitudeNow(), perLon = 1 / (111320.0 * cos(lat * 0.017453292519943295));
        float highest = -INFINITY;
        for (int i = -37; i <= 37; i++)
          for (int j = -37; j <= 37; j++)
            if (i * i + j * j <= 37 * 37) highest = fmaxf(highest, trueGround(lat + i * 50 / 111320.0, lon + j * 50 * perLon));
        float clear = (flight.altitude - highest) / flight.foot;
        float shownNm = float(directLeg(positionKeeper.latitude, positionKeeper.longitude, lat, lon).nauticalMiles);
        float worst = 0;
        for (int s = 0; s < 60 && !flight.crashed; s++) {
          flySim(1000);
          worst = fmaxf(worst, fabsf(flight.ground - trueGround(simLatitudeNow(), simLongitudeNow())) / flight.foot);
        }
        printf("near-start CYGE jammed %d: the panel %.0f NM from the truth, %4.0f ft over the highest ground within 1 NM, "
               "its ground at worst %.0f ft off the truth over a minute, %s%s",
               k, shownNm, clear, worst, flight.crashed ? "hit the ground" : "still flying", "\n");
        if (simSettling || !(shownNm > 100) || !(clear > 995) || !(worst < 30)) {
          printf("FAIL near-start jammed %d: %.0f ft over the highest ground, its ground %.0f ft off the truth%s", k, clear,
                 worst, "\n");
          failures++;
        }
        simSensors.faults.jammed = false;
      }

      // The card answers late: nothing of the place is in memory, and for the first second of
      // a start over Golden's field no chunk is read, so a coarser level, here sea level,
      // stands in for the finest samples. The simulator must wait for its ground: on the panel
      // a start took sea level for it and flew 214 ft over Toronto instead of 650, and over
      // Golden it would have been put 1,575 ft under the field.
      {
        static uint32_t cardReadyAt;
        auto slow = [](terrain::Chunk* c) {
          if (int32_t(millis() - cardReadyAt) >= 0) readNow(c);
        };
        for (terrain::Chunk& c : terrain::cache) {
          c.level = -1;
          c.state = terrain::Empty;
        }
        for (terrain::Chunk*& last : terrain::lastChunk) last = nullptr;
        auto reader = terrain::fetch;
        terrain::fetch = slow;
        cardReadyAt = millis() + 1000;
        startSim(field.latitude, field.longitude, 1000, 0);
        flySim(4000);
        terrain::fetch = reader;
        float off = fabsf(flight.ground - trueGround(simLatitudeNow(), simLongitudeNow())) / flight.foot;
        float over = flight.height / flight.foot;
        printf("slow-card start: %.0f ft over the ground, its ground %.0f ft off the truth, %s%s", over, off,
               flight.crashed ? "hit the ground" : "still flying", "\n");
        if (flight.crashed || !(off < 30) || !(fabsf(over - 1000) < 150)) {
          printf("FAIL slow-card start: the simulator took a stand-in for its ground%s", "\n");
          failures++;
        }
      }
    }
  }
  simLatitude = 43.6, simLongitude = -79.4;
  // The simulator's flight scene over Toronto, now over terrain.
  simulatorFlight();
  show();
  save("terrain-simulator");
  // The panel's second core takes strips off the same counter: the same frame, pixel for pixel.
  {
    std::vector<uint16_t> alone(frame, frame + W * H);
    terrain::helpStart = [](int l, int t, int r, int b) {
      terrain::helped = {l, t, r, b, 0, 0};
      terrain::fillStrips(terrain::helped, 0);
    };
    terrain::helpWait = [] {};
    show();
    terrain::helpStart = nullptr;
    terrain::helpWait = nullptr;
    if (!std::equal(alone.begin(), alone.end(), frame)) {
      puts("FAIL the frame differs when the strips are shared between two cores");
      failures++;
    }
  }
  airspaceFlightScenes(argc > 3 ? argv[3] : "tests/data");
  if (failures) return 1;
  puts("Terrain scenes rendered inside the frame, the same in bands as whole.");
  return 0;
}
