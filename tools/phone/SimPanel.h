#pragma once
// The panel as a program: its own firmware (firmware/panel) flying its simulator, with the phone
// link attached. The replay tool (replay.cpp) and the desktop checks (tests/PhoneLinkChecks.cpp)
// include this, so each of them talks to the phone exactly as a panel does. The app's native
// library (app/android) includes it too, but only for the panel's readers: it never flies it.
// It builds on the browser's host (web/WebPanel.cpp) and adds nothing of its own to what the
// panel works out.
#include "../../web/WebPanel.cpp"

namespace simpanel {
inline bool drawn = false;  // The last step drew the panel's own screen into `screen`.
// For trying what the panel refuses in flight (replay's --flying): commands are judged as on an
// aircraft's own sensors, in flight, while the simulator goes on flying.
inline bool asAircraft = false;

// Switches the panel on, in its simulator. `utcSeconds` is the time of day its GPS reports.
inline bool begin(uint32_t now, int utcSeconds) {
  start(now, utcSeconds);
  command('M', 0);  // The simulator, not the bench.
  return phonelink::begin();
}
// The simulator's own clock: the UTC time of day its GPS reports at its start, on the day the
// firmware's simulator always uses (2026-12-07).
inline void setClock(int utcSeconds) { simStartUnix = 1796601600 + utcSeconds; }
// One pass of the panel's loop (WebPanel.cpp tick, panel.ino loop). With `draw`, the panel's own
// screen is drawn too, for comparing the two displays side by side.
inline void step(uint32_t now, bool draw) {
  if (!now) now = 1;
  float dt = fminf(.15f, (now - hostMillis) * .001f);
  hostMillis = now;
  touchHeld(now);
  serviceControls(now);
  {
    bool wasLive = live, wasFlying = positionKeeper.flying;
    if (asAircraft) live = positionKeeper.flying = true;
    phonelink::service(now);
    live = wasLive;
    positionKeeper.flying = wasFlying;
  }
  feedBench(now, dt);
  if (!live && !paused) {
    fitSimulator();
    feedGround(dt);
    while (dt > .02f) {
      flight.step(.02f);
      dt -= .02f;
    }
    flight.step(dt);
  }
  takeReadings(now);
  region::impact = flight.crashed;
  observeGesture();
  prepareFrame(now);
  drawn = draw;
  if (draw) drawPage();
  // The panel speaks its alerts; a host may play them (speech.serial changes with each).
  const char* phrase;
  bool interrupt;
  if ((phrase = alertVoice.update(alerts.text, alerts.level, soundPlaying(), now, interrupt)) &&
      spokenLevel(soundLevel, alerts.level, phrase))
    if (!sayPhrase(alerts.spoken(phrase), interrupt)) playChime();
  phonelink::capture(now);
}
// A region of terrain (web/refresh/region.py's layout, not gzipped). The bytes are copied.
inline int loadRegion(const uint8_t* data, size_t size) {
  uint8_t* to = regionBuffer(uint32_t(size));
  if (!to) return -1;
  memcpy(to, data, size);
  return regionReady();
}
// No region: the panel without a card.
inline void clearRegion() { regionClear(); }
// Told where the store just published came from: the bytes the host holds, which the phone link
// may send on to the phone as a panel sends its card's file (PhoneLink.h, packs).
inline int airspaceTaken() {
  int count = airspaceReady();
  __atomic_store_n(&airspace::image.bytes, uint32_t(0), __ATOMIC_RELEASE);
  if (count > 0) {
    airspace::image.path = nullptr;
    airspace::image.memory = airspaceBlob;
    __atomic_store_n(&airspace::image.bytes, uint32_t(airspaceBytes), __ATOMIC_RELEASE);
  }
  return count;
}
inline int loadAirspace(const uint8_t* data, size_t size) {
  uint8_t* to = airspaceBuffer(uint32_t(size));
  if (!to) return -1;
  memcpy(to, data, size);
  return airspaceTaken();
}
// The approach pack at `<root>/approach/approaches.bin`. The number of airports, or -1.
inline int loadApproaches(const char* root) {
  return approachpack::open(root) ? int(approachpack::pack.count) : -1;
}
}  // namespace simpanel
