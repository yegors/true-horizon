// The simulated panel on UDP, for working on the True Horizon app without a panel (tools/phone/README.md,
// docs/systems/phone-link.md). It is the panel's own firmware flying its simulator (SimPanel.h)
// behind the socket PanelServer.h opens: one pass of the panel's loop every 8 ms. The phone
// link takes in and sends every 4 ms, as the panel's radio task does (PhoneRadio.cpp), so the
// flight message leaves every 20 ms: 50 a second.
//
//   replay [--port 42086] [--region <file>] [--airspace <file>] [--approaches <folder>]
//          [--at <latitude>,<longitude>,<feet>,<true heading>] [--listen <address>] [--seconds <n>]
//          [--drop <percent>] [--corrupt <n>] [--flying] [--flying-after <seconds>] [--hands]
//
//   --region      A terrain region in web/refresh/region.py's layout, not gzipped. The ones in
//                 web/data are gzipped: gunzip -c web/data/terrain.bin > .build/terrain.bin
//   --airspace    An airspace store, such as web/data/airspace.bin.
//   --approaches  The folder that holds approach/approaches.bin, such as tests/data.
//   --at          Where the simulator starts, in flight. Seattle when not given.
//   --listen      The address of this computer to answer on. Without it, 127.0.0.1: this computer
//                 only. Any other (0.0.0.0 is every network it is on) puts what the tool was given
//                 to serve within reach of other computers, so the pairing is then made new for
//                 the run, from the system's random numbers, and printed: only who reads it here
//                 can connect.
//   --seconds     Stop after that long. Otherwise it runs until Ctrl+C.
//   --drop        Lose about that many of every hundred datagrams, in and out.
//   --corrupt     Change one bit of every nth piece of a pack as it leaves.
//   --flying      Judge commands as an aircraft's own panel in flight does: no pack is sent.
//   --flying-after  The same, from that many seconds after the start: a fetch under way is stopped.
//
// Built by tests/run.sh, which gives the compiler's flags. POSIX sockets: Linux, macOS and WSL.
#include <Arduino.h>
#include <Preferences.h>
#include <signal.h>
#include <time.h>
#include <string>
#include <vector>

#include "PanelServer.h"

static volatile sig_atomic_t stopping = 0;
static void stop(int) { stopping = 1; }

static uint32_t clockBase = 0;
static uint32_t clockMs() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return uint32_t(uint64_t(t.tv_sec) * 1000 + uint64_t(t.tv_nsec) / 1000000) - clockBase;
}
static bool readFile(const char* path, std::vector<uint8_t>& bytes) {
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  uint8_t buffer[65536];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f));) bytes.insert(bytes.end(), buffer, buffer + n);
  fclose(f);
  return true;
}
static int usage() {
  fprintf(stderr, "replay [--port 42086] [--region <file>] [--airspace <file>] [--approaches <folder>]\n"
                  "       [--at <latitude>,<longitude>,<feet>,<true heading>] [--listen <address>] [--seconds <n>]\n"
                  "       [--drop <percent>] [--corrupt <n>] [--flying] [--flying-after <seconds>] [--hands]\n");
  return 2;
}

int main(int argc, char** argv) {
  int port = phonewire::port, seconds = 0, flyingAfter = 0;
  bool hands = false;
  const char *regionPath = nullptr, *airspacePath = nullptr, *approachRoot = nullptr;
  // Over Seattle, heading down Puget Sound.
  double latitude = 47.62, longitude = -122.26;
  float feet = 5500, heading = 152;
  const char* listen = "127.0.0.1";
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
    if (a == "--local") continue;  // What it always does now, unless --listen says otherwise.
    if (a == "--flying") {
      simpanel::asAircraft = true;
      continue;
    }
    if (a == "--hands") {
      hands = true;
      continue;
    }
    if (!value) return usage();
    i++;
    if (a == "--port") port = atoi(value);
    else if (a == "--seconds") seconds = atoi(value);
    else if (a == "--listen") listen = value;
    else if (a == "--region") regionPath = value;
    else if (a == "--airspace") airspacePath = value;
    else if (a == "--approaches") approachRoot = value;
    else if (a == "--drop") panelserver::dropPercent = atoi(value);
    else if (a == "--corrupt") panelserver::corruptEvery = atoi(value);
    else if (a == "--flying-after") flyingAfter = atoi(value);
    else if (a == "--at") {
      if (sscanf(value, "%lf,%lf,%f,%f", &latitude, &longitude, &feet, &heading) != 4) return usage();
    } else
      return usage();
  }
  if (port < 1 || port > 65535 || seconds < 0 || fabs(latitude) > 90 || fabs(longitude) > 180) return usage();
  if (panelserver::dropPercent < 0 || panelserver::dropPercent > 90 || panelserver::corruptEvery < 0) return usage();
  setvbuf(stdout, nullptr, _IOLBF, 0);  // A line at a time, into a pipe or a file too.

  // The simulator's clock starts in the early afternoon where it flies, so an outside view lit by
  // the sun is in daylight wherever --at is.
  int utcSeconds = int(fmod(fmod(13.6 - longitude / 15, 24) + 24, 24) * 3600);
  simpanel::setClock(utcSeconds);
  // Switched on a second into its own clock.
  clockBase = clockMs() - 1000;
  if (!simpanel::begin(clockMs(), utcSeconds)) {
    fprintf(stderr, "replay: the panel did not start\n");
    return 1;
  }
  if (regionPath) {
    std::vector<uint8_t> bytes;
    if (!readFile(regionPath, bytes)) {
      fprintf(stderr, "replay: cannot read %s\n", regionPath);
      return 1;
    }
    if (bytes.size() > 2 && bytes[0] == 0x1f && bytes[1] == 0x8b) {
      fprintf(stderr, "replay: %s is gzipped. Unzip it first: gunzip -c %s > .build/region.bin\n", regionPath, regionPath);
      return 1;
    }
    int chunks = simpanel::loadRegion(bytes.data(), bytes.size());
    if (chunks < 0) {
      fprintf(stderr, "replay: %s is not a terrain region\n", regionPath);
      return 1;
    }
    printf("REPLAY region=%s chunks=%d\n", regionPath, chunks);
  }
  if (airspacePath) {
    std::vector<uint8_t> bytes;
    int count = readFile(airspacePath, bytes) ? simpanel::loadAirspace(bytes.data(), bytes.size()) : -1;
    if (count < 0) {
      fprintf(stderr, "replay: %s is not an airspace store\n", airspacePath);
      return 1;
    }
    printf("REPLAY airspace=%s airspaces=%d\n", airspacePath, count);
  }
  if (approachRoot) {
    int airports = simpanel::loadApproaches(approachRoot);
    if (airports < 0) {
      fprintf(stderr, "replay: no approach pack at %s/approach/approaches.bin\n", approachRoot);
      return 1;
    }
    printf("REPLAY approaches=%s airports=%d\n", approachRoot, airports);
  }
  origin(latitude, longitude, feet, heading, 0, 0);

  bool local = !strcmp(listen, "127.0.0.1");
  if (!local) {
    // Within reach of other computers: not under the pairing every copy of this repository knows.
    uint8_t random[sizeof(phonelink::pairing.secret) + 16];
    FILE* f = fopen("/dev/urandom", "rb");
    bool got = f && fread(random, 1, sizeof(random), f) == sizeof(random);
    if (f) fclose(f);
    if (!got) {
      fprintf(stderr, "replay: no random numbers for a pairing of its own (/dev/urandom); not listening beyond this computer\n");
      return 1;
    }
    static const char letters[] = "abcdefghjkmnpqrstuvwxyz23456789";
    memcpy(phonelink::pairing.secret, random, sizeof(phonelink::pairing.secret));
    for (int i = 0; i < 16; i++) phonelink::pairing.password[i] = letters[random[sizeof(phonelink::pairing.secret) + i] % (sizeof(letters) - 1)];
  }
  if (!panelserver::open(uint16_t(port), listen)) {
    fprintf(stderr, "replay: cannot open UDP port %d on %s\n", port, listen);
    return 1;
  }
  char code[160];
  phonelink::pairingText(code, sizeof(code));
  printf("REPLAY port=%d %s at=%.4f,%.4f,%.0f,%.0f\n", port, local ? "this computer only" : listen, latitude, longitude,
         double(feet), double(heading));
  if (!local) printf("REPLAY a pairing made for this run: only who has it can connect\n");
  printf("REPLAY pairing=%s\n", code);
  if (panelserver::dropPercent || panelserver::corruptEvery || simpanel::asAircraft)
    printf("REPLAY faults: drop=%d%% corrupt=every %d flying=%d\n", panelserver::dropPercent, panelserver::corruptEvery, simpanel::asAircraft);

  signal(SIGINT, stop);
  signal(SIGTERM, stop);
  uint32_t began = clockMs(), statusAt = began + 1000;
  // Passes are timed from the clock, not from the end of the last: a pass that ran long is not
  // added to every one after it, and a flight message due in 20 ms is sent in 20, not 24.
  constexpr int64_t passNs = 4 * 1000000;
  auto clockNs = [] {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
  };
  int64_t due = clockNs();
  for (uint32_t pass = 0; !stopping; pass++) {
    uint32_t now = clockMs();
    if (seconds && now - began >= uint32_t(seconds) * 1000) break;
    if (flyingAfter > 0 && !simpanel::asAircraft && now - began >= uint32_t(flyingAfter) * 1000) {
      simpanel::asAircraft = true;
      printf("REPLAY flying from now\n");
    }
    // A pilot who flies the flight director's box, and gives full power in a terrain escape: the bank and
    // the pitch the box asks for are what the simulator is asked for.
    if (hands && director.on) {
      flight.commandBank = director.bankTarget;
      flight.commandPitch = director.pitchTarget;
      if (director.escaping()) flight.throttle = 1;
    }
    if (!(pass & 1)) simpanel::step(now, false);
    panelserver::pump(now);
    if (int32_t(now - statusAt) >= 0) {
      statusAt += 1000;
      phonelink::LinkQuality q = phonelink::quality(now);
      const phonelink::ground::State* g = phonelink::ground::state;
      printf("PANEL PHONE connected=%d flights_s=%lu pings_s=%lu gap_ms=%lu commands=%lu refused=%lu sent=%lu pieces=%lu chunks=%lu dropped=%lu phone=%s\n",
             q.connected, (unsigned long)q.flightsPerSecond, (unsigned long)q.pingsPerSecond, (unsigned long)q.longestGapMs,
             (unsigned long)q.commands, (unsigned long)q.refused, (unsigned long)q.sent, (unsigned long)q.pieces,
             (unsigned long)(g ? g->served : 0), (unsigned long)panelserver::dropped,
             *phonelink::pairing.phone ? phonelink::pairing.phone : "-");
    }
    due += passNs;
    int64_t wait = due - clockNs();
    if (wait < -10 * passNs) due = clockNs();  // The computer slept, or was stopped: start counting again.
    if (wait > 0) {
      timespec nap{time_t(wait / 1000000000), long(wait % 1000000000)};
      nanosleep(&nap, nullptr);
    }
  }
  panelserver::close();
  return 0;
}
