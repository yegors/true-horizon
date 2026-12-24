// Desktop checks for the cabin attitude filter. Build with any C++17 compiler.
#include "../firmware/panel/Ahrs.h"
#include "../firmware/panel/GpsAttitude.h"
#include "../firmware/panel/ImuProcessing.h"
#include "../firmware/panel/AttitudeChain.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <utility>

// Unlike assert(), active in optimized builds.
#define CHECK(condition)                                                                 \
  do {                                                                                   \
    if (!(condition)) {                                                                  \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
      std::exit(1);                                                                      \
    }                                                                                    \
  } while (0)

uint32_t hostMillis = 0;

namespace {
constexpr float rad = 0.017453292519943295f;
constexpr float g = AttitudeFilter::gravity;

Rotation about(float x, float y, float z, float angle) {
  float s = sinf(angle / 2);
  return {x * s, y * s, z * s, cosf(angle / 2)};
}

// Same extraction as CabinSensors.cpp: bank about the nose, pitch of the nose.
float bankOf(const Rotation& a) {
  return atan2f(2 * (a.y * a.z + a.w * a.x), 1 - 2 * (a.x * a.x + a.y * a.y)) / rad;
}
float pitchOf(const Rotation& a) {
  Rotation nose = a.nose();
  return atan2f(nose.z, hypotf(nose.x, nose.y)) / rad;
}

// Aircraft (or car) state in aircraft axes: +X nose, +Y left, +Z up.
struct Truth {
  Rotation aircraft;  // World from aircraft.
  float rate[3];      // rad/s
  float force[3];     // Specific force, m/s^2
};

// Coordinated level flight. Bank rolls in at a constant rate, then holds.
// Turn rate follows g tan(bank) / V. Right bank (positive) turns clockwise.
struct CoordinatedTurn {
  float targetBank, speed, rollSeconds;
  float heading = 0;
  Truth step(float t, float dt) {
    float progress = rollSeconds > 0 ? fminf(1, fmaxf(0, t / rollSeconds)) : 1;
    float bank = targetBank * rad * progress;
    float rollRate = t > 0 && t < rollSeconds ? targetBank * rad / rollSeconds : 0;
    float turnRate = speed > 0 ? -g * tanf(bank) / speed : 0;
    heading += turnRate * dt;
    Rotation yaw = about(0, 0, 1, heading);
    Rotation aircraft = yaw * about(1, 0, 0, bank);
    Rotation turn = rotateVector(aircraft.inverse(), 0, 0, turnRate);
    Rotation velocity = rotateVector(yaw, speed, 0, 0);
    Rotation force = rotateVector(aircraft.inverse(), -turnRate * velocity.y, turnRate * velocity.x, g);
    return {aircraft, {turn.x + rollRate, turn.y, turn.z}, {force.x, force.y, force.z}};
  }
};

// A car circling on flat ground: lateral acceleration with no bank.
struct CarCircle {
  float speed, turnRate;
  float heading = 0;
  Truth step(float t, float dt) {
    float rate = t > 0 ? turnRate : 0;
    heading += rate * dt;
    return {about(0, 0, 1, heading), {0, 0, rate}, {0, rate * speed, g}};
  }
};

struct Run {
  float worstBank = 0, finalBank = 0, finalPitch = 0;
};

// An aircraft circling at a steady true airspeed and bank in a steady wind, as its GPS receiver
// reports it five times a second, against an attitude shown by `shownBank` (NAN for the truth).
struct GpsCircle {
  float tasKt, bank, windFromDeg = 0, windKt = 0;
  float shownBank = NAN, shownPitch = 0, slip = 0, climbFpm = 0;
  bool frozenVelocity = false;
  // The worst bank from groundspeed times the track rate, and from true airspeed times it.
  float worstGpsError = 0, worstAirTrackError = 0;
  float firstDisagree = -1;                         // Seconds, -1 if never.
  bool everChecked = false;
  GpsAttitude check;
  void fly(float seconds, float heading = 10) {
    const float tas = tasKt * 0.514444f, rate = g * tanf(bank * rad) / tas;  // rad/s, right positive.
    const float wind = windKt * 0.514444f;
    const float windNorth = -wind * cosf(windFromDeg * rad), windEast = -wind * sinf(windFromDeg * rad);
    float h = heading * rad, lastTrack = NAN;
    uint32_t solutions = 0, epoch = 604800000 - 3000;  // Across the end of the GPS week.
    GpsAttitudeInputs in;
    in.gps = in.flying = true;
    in.climbFpm = climbFpm;
    float frozenKt = NAN, frozenTrack = NAN;
    uint32_t noise = 12345;
    for (int ms = 0; ms <= int(seconds * 1000); ms += 40) {  // Frames at 25 Hz.
      h += rate * .04f;
      if (ms % 200 == 0) {
        // A receiver's few centimetres a second of noise: never the same velocity twice.
        noise = noise * 1664525u + 1013904223u;
        float jitter = ((noise >> 8) / 16777216.f - .5f) * .04f;
        float north = tas * cosf(h) + windNorth + jitter, east = tas * sinf(h) + windEast - jitter;
        float kt = hypotf(north, east) / 0.514444f, track = fmodf(atan2f(east, north) / rad + 720, 360);
        if (frozenVelocity && ms >= 10000) {
          if (!isfinite(frozenKt)) frozenKt = kt, frozenTrack = track;
          kt = frozenKt, track = frozenTrack;
        }
        if (isfinite(lastTrack) && ms > 5000 && !frozenVelocity) {
          float trackRate = remainderf(track - lastTrack, 360) * rad / .2f;
          float fromAir = atanf(tas * trackRate / g) / rad;
          worstAirTrackError = fmaxf(worstAirTrackError, fabsf(fromAir - bank));
        }
        lastTrack = track;
        in.groundKt = kt;
        in.trackDeg = track;
        in.solutions = ++solutions;
        in.epochMs = epoch = (epoch + 200) % 604800000;
      }
      in.bank = isfinite(shownBank) ? shownBank : bank;
      in.pitch = shownPitch;
      in.slipDeg = slip;
      check.update(in, uint32_t(ms + 1000), .04f);
      if (check.checking) {
        everChecked = true;
        worstGpsError = fmaxf(worstGpsError, fabsf(check.bank - bank));
      }
      if (check.disagree && firstDisagree < 0) firstDisagree = ms * .001f;
    }
  }
};

// An aircraft over the ground at a steady speed, straight or turning as `bankTo` last set it, against a shown
// attitude that can be changed between calls. Frames at 25 Hz; a solution five times a second, reported two
// frames after its epoch, as the receiver's comes about 70 ms after it.
struct GpsPath {
  float groundKt = 100, climbFpm = 0, shownBank = 0, shownPitch = 0;
  bool gps = true;
  GpsAttitude check;
  uint32_t ms = 0, solutions = 0;
  float turnDps = 0, track = 0, measured = 0, reported = 0;
  // The path of a coordinated turn at this bank, and the bank shown.
  void bankTo(float bank) { shownBank = bank, turnDps = g * tanf(bank * rad) / (groundKt * 0.514444f) / rad; }
  void fly(float seconds) {
    GpsAttitudeInputs in;
    in.flying = true;
    for (uint32_t end = ms + uint32_t(seconds * 1000 + .5f); ms < end; ms += 40) {
      track += turnDps * .04f;
      if (ms % 200 == 0) measured = track;
      if (ms % 200 == 80) ++solutions, reported = measured;
      in.gps = gps, in.solutions = solutions, in.epochMs = solutions * 200;
      // A hundredth of a degree of noise: never the same velocity twice.
      in.groundKt = groundKt, in.climbFpm = climbFpm, in.trackDeg = reported + (solutions % 2) * .01f;
      in.bank = shownBank, in.pitch = shownPitch;
      check.update(in, ms + 1000, .04f);
    }
  }
};

// 100 Hz simulation of a sensor installed with mount (sensor from aircraft).
// Three seconds of level, still alignment precede t = 0.
template <typename Profile>
Run simulate(Profile profile, float seconds, float speedInput, Rotation mount,
             const float* gyroBias = nullptr) {
  AttitudeFilter filter;
  Run run;
  const float dt = 0.01f;
  for (int i = -300; i < int(seconds / dt); i++) {
    float t = i * dt;
    Truth truth = profile.step(t, dt);
    Rotation gyro = rotateVector(mount, truth.rate[0], truth.rate[1], truth.rate[2]);
    Rotation force = rotateVector(mount, truth.force[0], truth.force[1], truth.force[2]);
    float gs[3] = {gyro.x, gyro.y, gyro.z};
    if (gyroBias) {
      for (int k = 0; k < 3; k++) gs[k] += gyroBias[k];
    }
    float fs[3] = {force.x, force.y, force.z};
    filter.update(gs, fs, t < 0 ? 0 : speedInput, mount, dt);
    if (t < 0) continue;
    Rotation estimate = filter.q * mount;
    run.worstBank = fmaxf(run.worstBank, fabsf(bankOf(estimate) - bankOf(truth.aircraft)));
    run.finalBank = bankOf(estimate);
    run.finalPitch = pitchOf(estimate);
  }
  return run;
}
}  // namespace

int main() {
  const Rotation straight{};
  const float speed = 100 * 0.514444f;  // 100 kt

  // Proves part of SNS-001.
  // Level and still: aligns to zero and holds.
  Run level = simulate(CoordinatedTurn{0, 0, 0}, 60, 0, straight);
  CHECK(fabsf(level.finalBank) < 0.1f && fabsf(level.finalPitch) < 0.1f);

  // A constant gyro bias is learned instead of becoming a standing tilt error.
  const float bias[3] = {0.3f * rad, -0.2f * rad, 0.1f * rad};
  Run biased = simulate(CoordinatedTurn{0, 0, 0}, 600, 0, straight, bias);
  std::printf("gyro bias: final bank %.2f pitch %.2f\n", biased.finalBank, biased.finalPitch);
  CHECK(fabsf(biased.finalBank) < 0.5f && fabsf(biased.finalPitch) < 0.5f);

  // Converges from a wrong initial tilt (checks the correction sign).
  {
    AttitudeFilter filter;
    float up[3] = {0, 0, g}, zero[3] = {0, 0, 0};
    filter.update(zero, up, 0, straight, 0.01f);
    filter.q = about(1, 0, 0, 20 * rad);
    for (int i = 0; i < 500; i++) filter.update(zero, up, 0, straight, 0.01f);
    CHECK(fabsf(bankOf(filter.q)) < 1.0f);
  }

  // Proves part of SNS-002.
  // Three minutes in a 15 degree bank. Gating cannot reject the 1.035 g force, so the turn's push is
  // removed with the speed; with none ever seen (after a still start) the accelerometer is not used while
  // turning, and the gyro holds the bank. Either way the wings do not drift level.
  Run compensated = simulate(CoordinatedTurn{15, speed, 3}, 180, speed, straight);
  Run uncompensated = simulate(CoordinatedTurn{15, speed, 3}, 180, 0, straight);
  std::printf("15 deg turn: worst error %.2f with speed, %.2f without\n", compensated.worstBank,
              uncompensated.worstBank);
  CHECK(compensated.worstBank < 1.0f);
  CHECK(uncompensated.worstBank < 1.0f);
  // Proves part of SNS-002.
  // A speed that came and went: the push is then taken for gravity, and the wings drift level. The failure
  // the speed exists to prevent.
  {
    AttitudeFilter filter;
    CoordinatedTurn turn{15, speed, 3};
    const float dt = 0.01f;
    float worst = 0;
    for (int i = -300; i < 18000; i++) {
      float t = i * dt;
      Truth truth = turn.step(t, dt);
      filter.update(truth.rate, truth.force, t < 0 && t > -1 ? speed : 0, straight, dt);
      if (t >= 0) worst = fmaxf(worst, fabsf(bankOf(filter.q) - bankOf(truth.aircraft)));
    }
    std::printf("15 deg turn, speed lost: worst error %.2f\n", worst);
    CHECK(worst > 5.0f);
  }

  // Steep 45 degree turn for two minutes.
  Run steep = simulate(CoordinatedTurn{45, speed, 5}, 120, speed, straight);
  std::printf("45 deg turn: worst error %.2f\n", steep.worstBank);
  CHECK(steep.worstBank < 1.5f);

  // Proves part of SNS-002.
  // The accelerometer is trusted less the further the force left is from 1 g, either way, and far from it not
  // at all.
  {
    AttitudeFilter filter;
    float zero[3] = {0, 0, 0};
    // A force held 1.5 s: the gate judges it averaged over 0.1 s.
    auto trustAt = [&](float gs) {
      float force[3] = {0, 0, g * gs};
      for (int i = 0; i < 150; i++) filter.update(zero, force, 0, straight, 0.01f);
      return filter.trust;
    };
    trustAt(1);  // Aligns.
    float whole = trustAt(1), less = trustAt(1.04f), lesser = trustAt(1.08f);
    CHECK(whole > .999f && less < whole - .1f && lesser < less - .1f && lesser > 0 && trustAt(1.3f) == 0);
    CHECK(trustAt(.96f) < whole - .1f && trustAt(.92f) < trustAt(.96f) - .1f && trustAt(.7f) == 0);
  }
  // Proves part of SNS-002.
  // A car's ride, still level: 0.066 g of vibration on each axis, as in the road test, where the
  // trust judged sample by sample fell to nothing one sample in sixteen. Averaged, it stays up, and the
  // levelling holds the attitude.
  {
    AttitudeFilter filter;
    float zero[3] = {0, 0, 0};
    uint32_t seed = 7;
    auto noise = [&]() {
      float sum = 0;
      for (int k = 0; k < 12; k++) {
        seed = seed * 1664525u + 1013904223u;
        sum += (seed >> 8) * (1.f / 16777216.f);
      }
      return sum - 6;  // About normal, unit spread.
    };
    int low = 0, samples = 0;
    for (int i = 0; i < 6000; i++) {  // 60 s at 100 Hz.
      float force[3] = {.066f * g * noise(), .066f * g * noise(), g + .066f * g * noise()};
      filter.update(zero, force, 0, straight, 0.01f);
      if (i >= 500) {
        samples++;
        low += filter.trust < .5f;
      }
    }
    std::printf("a car's ride: trust under a half %.2f%% of the time, bank %.2f pitch %.2f\n", 100.f * low / samples,
                bankOf(filter.q), pitchOf(filter.q));
    CHECK(low < samples / 100 && fabsf(bankOf(filter.q)) < .5f && fabsf(pitchOf(filter.q)) < .5f);
  }
  // So the same turn without a speed, steep: a 45 degree bank pulls 1.41 g, which is not taken for down, and
  // the bank holds on the gyro where the 15 degree turn's 1.035 g drew the wings level.
  Run pulled = simulate(CoordinatedTurn{45, speed, 5}, 120, 0, straight);
  std::printf("45 deg turn without speed: worst error %.2f\n", pulled.worstBank);
  CHECK(pulled.worstBank < 3.0f);

  // Proves part of SNS-002.
  // Ground speed instead of TAS (20 % low, e.g. into wind) leaves 20 % of the
  // 0.27 g turn force: an equilibrium error near atan(0.054) = 3.1 degrees.
  Run windy = simulate(CoordinatedTurn{15, speed, 3}, 180, speed * 0.8f, straight);
  std::printf("15 deg turn, speed 20%% low: worst error %.2f\n", windy.worstBank);
  CHECK(windy.worstBank < 4.0f);

  // Car circling a car park: lateral acceleration must not appear as bank.
  Run car = simulate(CarCircle{10, 0.3f}, 60, 10, straight);
  std::printf("car circle: worst bank %.2f\n", car.worstBank);
  CHECK(car.worstBank < 0.5f);

  // Sensor installed rotated and tilted: compensation goes through the mount.
  Rotation mount = about(0, 0, 1, -90 * rad) * about(0, 1, 0, 10 * rad);
  Run mounted = simulate(CoordinatedTurn{15, speed, 3}, 120, speed, mount);
  std::printf("rotated mount: worst error %.2f\n", mounted.worstBank);
  CHECK(mounted.worstBank < 1.0f);

  // True airspeed equals indicated at sea level and is higher aloft.
  CHECK(fabsf(trueAirspeed(100, 1013.25f) - 100) < 0.2f);
  float aloft = trueAirspeed(100, 843.1f);  // About 5,000 ft.
  CHECK(aloft > 106 && aloft < 109);

  // Proves SNS-073.
  // The outside air from the pod's SHT41. At 5,000 ft on a day 15 C colder than standard (-10 C), 120 kt
  // indicated: the sensor reads warmer by the air it slows, and the panel gives back the still air's
  // temperature and the true airspeed that temperature makes, not the standard day's.
  {
    const float hPa = 843.1f, still = -10, ias = 120;
    float tas = ias * sqrtf(1.225f / (hPa * 100 / (287.053f * (still + 273.15f))));
    float ms = tas * 0.514444f, probe = still + airRecovery * ms * ms / (2 * 1005.f);
    OutsideAir air = outsideAir(ias, hPa, probe);
    std::printf("outside air: probe %.2f C -> %.2f C, TAS %.1f kt (standard day %.1f)\n", probe, air.celsius,
                air.tasKt, trueAirspeed(ias, hPa));
    // Proves SNS-074.
    CHECK(probe - still > 1.5f && probe - still < 2.5f);
    CHECK(fabsf(air.celsius - still) < 0.02f && fabsf(air.tasKt - tas) < 0.05f);
    // The 0.8 itself: a sensor that picks up eight tenths of the heat reads 1.66 C warm here, and that is
    // what is taken off.
    float eightTenths = still + 0.8f * ms * ms / (2 * 1005.f);
    CHECK(fabsf(eightTenths - still - 1.66f) < 0.02f);
    CHECK(fabsf(outsideAir(ias, hPa, eightTenths).celsius - still) < 0.02f);
    CHECK(trueAirspeed(ias, hPa) - air.tasKt > 2);  // Colder than standard: denser, slower.
    // Proves SNS-117.
    // No reading: the standard day, as before. Standing still: the reading is the air's.
    OutsideAir none = outsideAir(ias, hPa, NAN);
    CHECK(none.tasKt == trueAirspeed(ias, hPa) && !isfinite(none.celsius));
    OutsideAir still0 = outsideAir(NAN, hPa, 21.5f);
    CHECK(still0.celsius == 21.5f && !isfinite(still0.tasKt));

    // Proves SNS-114, SNS-115, SNS-116.
    // The same flight with the SHT41 lost (AirTempFeed). The pod's chip reads 6 C over the SHT41 and the
    // cabin's 31 C over the still air. Learned over two minutes beside the SHT41, each gives back the still
    // air when it stands in; the SHT41 back is taken again after 2 s, not at once.
    float chip = probe + 6, cabin = still + 31;
    AirTempFeed feed;
    uint32_t t = 1000;
    for (; t < 121000; t += 100) feed.update(t, ias, hPa, probe, chip, cabin);
    CHECK(feed.source == AirTempSource::Probe && !feed.standardDay && !feed.standingIn(true));
    CHECK(fabsf(feed.celsius - still) < 0.02f && fabsf(feed.tasKt(ias) - tas) < 0.05f);
    feed.update(t += 100, ias, hPa, NAN, chip, cabin);
    std::printf("outside air: pod box stands in at %.2f C, TAS %.1f kt\n", feed.celsius, feed.tasKt(ias));
    CHECK(feed.source == AirTempSource::PodChip && feed.standingIn(true) && !feed.standingIn(false));
    CHECK(fabsf(feed.celsius - still) < 0.05f && fabsf(feed.tasKt(ias) - tas) < 0.1f);
    feed.update(t += 100, ias, hPa, NAN, NAN, cabin);
    std::printf("outside air: cabin stands in at %.2f C, TAS %.1f kt\n", feed.celsius, feed.tasKt(ias));
    CHECK(feed.source == AirTempSource::Cabin && !feed.standardDay);
    CHECK(fabsf(feed.celsius - still) < 0.05f && fabsf(feed.tasKt(ias) - tas) < 0.1f);
    feed.update(t += 100, ias, hPa, NAN, NAN, NAN);
    CHECK(feed.source == AirTempSource::None && feed.standardDay && !isfinite(feed.celsius));
    CHECK(fabsf(feed.tasKt(ias) - trueAirspeed(ias, hPa)) < 0.01f);
    feed.update(t += 100, ias, hPa, probe, chip, cabin);
    CHECK(feed.source == AirTempSource::PodChip);  // Back, but not yet for long enough.
    for (uint32_t end = t + 2000; t < end;) feed.update(t += 100, ias, hPa, probe, chip, cabin);
    CHECK(feed.source == AirTempSource::Probe);
    CHECK(!isfinite(feed.tasKt(NAN)));  // No airspeed, no true airspeed.
    feed.update(t += 100, ias, NAN, probe, chip, cabin);
    CHECK(!isfinite(feed.ratio));  // No pressure either.

    // Proves SNS-179.
    // The SHT41 doubted. Beside the pod's box for two minutes, 6 C under it; then it reads 20 C warm, and the
    // box has not moved. After 3 s of that, not before, the box stands in, corrected, and the temperature
    // given is the still air's again; nothing is learned from the SHT41 from its first wrong reading.
    {
      auto steady = [&](AirTempFeed& f, uint32_t& at, float seconds, float probeNow, float chipNow) {
        for (uint32_t end = at + uint32_t(seconds * 1000); at < end;) f.update(at += 100, ias, hPa, probeNow, chipNow, cabin);
      };
      AirTempFeed doubt;
      uint32_t at = 1000;
      steady(doubt, at, 120, probe, chip);
      CHECK(doubt.source == AirTempSource::Probe && !doubt.probeDoubted);
      steady(doubt, at, 2.9f, probe + 20, chip);
      CHECK(!doubt.probeDoubted && fabsf(doubt.chipOffsetC - 6) < 0.01f);  // One reading, or 2.9 s of them, is not it.
      steady(doubt, at, .2f, probe + 20, chip);
      std::printf("outside air: an SHT41 reading 20 C warm is doubted, %.2f C given for %.2f\n", doubt.celsius, still);
      CHECK(doubt.probeDoubted && doubt.source == AirTempSource::PodChip && fabsf(doubt.celsius - still) < 0.05f);
      steady(doubt, at, 60, probe + 20, chip);
      CHECK(doubt.probeDoubted && fabsf(doubt.chipOffsetC - 6) < 0.01f);  // Nothing learned from it meanwhile.
      // Back to 6 C out is not back: within half the limit, 4 C, for 2 s.
      steady(doubt, at, 10, probe + 6, chip);
      CHECK(doubt.probeDoubted);
      steady(doubt, at, 1.9f, probe + 3, chip);
      CHECK(doubt.probeDoubted);
      steady(doubt, at, .3f, probe + 3, chip);
      CHECK(!doubt.probeDoubted && doubt.source == AirTempSource::Probe);
      // The limit is 8 C in steady flight: 7 is not doubted, 9 is.
      AirTempFeed edge;
      at = 1000;
      steady(edge, at, 120, probe, chip);
      steady(edge, at, 5, probe + 7, chip);
      CHECK(!edge.probeDoubted);
      AirTempFeed past;
      at = 1000;
      steady(past, at, 120, probe, chip);
      steady(past, at, 5, probe + 9, chip);
      CHECK(past.probeDoubted);
      // A slow change, the box warming 10 C in 10 minutes as in the sun: followed, never doubted.
      bool ever = false;
      for (int i = 0; i < 6000; i++) {
        doubt.update(at += 100, ias, hPa, probe, chip + i / 600.f, cabin);
        ever |= doubt.probeDoubted;
      }
      CHECK(!ever && doubt.source == AirTempSource::Probe);
      // A descent of 6,000 fpm from 12,000 ft to 3,000 at 2 C a thousand feet, the box following over three
      // minutes: the SHT41 is right and the box is behind, by up to 14 C, and it is not doubted. In one of
      // 1,000 fpm the limit has grown by 3 C, no more: 13 C out is doubted there.
      auto pressureAt = [](float ft) { return 1013.25f * powf(1 - ft / 145366.45f, 1 / .190284f); };
      auto descend = [&](float fpm, float wrongBy, float& behind) {
        AirTempFeed f;
        uint32_t t = 1000;
        float altFt = 12000, airC = -9, boxC = airC + 6;
        for (int i = 0; i < 1200; i++) f.update(t += 100, ias, pressureAt(altFt), airC, boxC, NAN);
        bool doubted = false;
        behind = 0;
        for (int i = 0; i < 900; i++) {
          altFt -= fpm / 600, airC += fpm / 600 * .002f;
          boxC += (airC + 6 - boxC) * (.1f / 180);
          f.update(t += 100, ias, pressureAt(altFt), airC + (i > 600 ? wrongBy : 0), boxC, NAN);
          doubted |= f.probeDoubted;
          behind = fmaxf(behind, airC + 6 - boxC);
        }
        return doubted;
      };
      float behind = 0, unused = 0;
      CHECK(!descend(6000, 0, behind) && behind > 8);
      std::printf("outside air: in a 6,000 fpm descent the box is %.1f C behind the SHT41, which is not doubted\n", behind);
      CHECK(descend(1000, 13, unused) && !descend(1000, 0, unused));
      // The speed going from 100 kt to 300 at once: the air the SHT41 slows warms it 10 C more, the box not
      // yet, and it is not doubted.
      AirTempFeed fast;
      at = 1000;
      steady(fast, at, 120, probe, chip);
      float ram = sq(trueAirspeed(300, hPa) * .514444f) / 2010 - sq(trueAirspeed(100, hPa) * .514444f) / 2010;
      bool doubtedFast = false;
      for (int i = 0; i < 100; i++) {
        fast.update(at += 100, i ? 300 : ias, hPa, probe + ram, chip, cabin);
        doubtedFast |= fast.probeDoubted;
      }
      CHECK(ram > 9 && !doubtedFast);
      // Nothing to doubt it by, or nothing to doubt: no box, and the doubt ends when the SHT41 stops reading.
      AirTempFeed alone;
      alone.update(1000, ias, hPa, probe, NAN, cabin);
      for (uint32_t t = 1100; t < 6000; t += 100) alone.update(t, ias, hPa, probe + 20, NAN, cabin);
      CHECK(!alone.probeDoubted && alone.source == AirTempSource::Probe);
      steady(past, at, .2f, NAN, chip);
      CHECK(!past.probeDoubted);
      // A minute and more without the SHT41 (the pod off, its box cooled): what was learned beside it is not
      // kept, and it is not doubted when it is back 7 C from where the box and it were.
      AirTempFeed back;
      at = 1000;
      steady(back, at, 120, probe, chip);
      steady(back, at, 61, NAN, NAN);
      steady(back, at, 10, probe, chip + 9);
      CHECK(!back.probeDoubted && back.source == AirTempSource::Probe && fabsf(back.chipOffsetC - 15) < 1);
      // Away for a few seconds only, the offset stands, and the same 9 C is doubted.
      AirTempFeed blink;
      at = 1000;
      steady(blink, at, 120, probe, chip);
      steady(blink, at, 5, NAN, NAN);
      steady(blink, at, 10, probe, chip + 9);
      CHECK(blink.probeDoubted);
    }

    // Never an SHT41 since power-on: the pod's chip as it reads, warm; the cabin's shown but not flown by.
    AirTempFeed bare;
    bare.update(1000, ias, hPa, NAN, chip, cabin);
    CHECK(bare.source == AirTempSource::PodChip && !bare.chipLearned && bare.celsius > still + 5);
    bare.update(1100, ias, hPa, NAN, NAN, cabin);
    CHECK(bare.source == AirTempSource::Cabin && bare.standardDay && bare.celsius == cabin);
    CHECK(fabsf(bare.tasKt(ias) - trueAirspeed(ias, hPa)) < 0.01f);
    // An SHT41 first heard after a stand-in has been in use is taken at once: there is nothing to doubt yet.
    bare.update(1200, ias, hPa, probe, chip, cabin);
    CHECK(bare.source == AirTempSource::Probe);
  }

  // Proves SNS-005.
  // The bank from GPS velocity alone: circles at 100 kt, still air.
  for (float bank : {15.f, 30.f, 45.f, -45.f, 60.f}) {
    GpsCircle c{100, bank};
    c.fly(60);
    std::printf("GPS bank, %.0f deg circle in still air: worst error %.2f\n", bank, c.worstGpsError);
    CHECK(c.everChecked && c.worstGpsError < 0.5f && c.firstDisagree < 0);
  }
  // Proves SNS-006.
  // In 40 kt of wind at 90 kt TAS, from every side as the circle goes round: within the drift's
  // cosine, 3.1 degrees, of the truth. TAS times the track rate would be far worse.
  for (float bank : {15.f, 30.f, 45.f}) {
    GpsCircle c{90, bank, 250, 40};
    c.fly(120);
    std::printf("GPS bank, %.0f deg circle in 40 kt wind: worst error %.2f (TAS x track rate %.1f)\n", bank,
                c.worstGpsError, c.worstAirTrackError);
    CHECK(c.everChecked && c.worstGpsError < 3.5f && c.firstDisagree < 0);
    CHECK(c.worstAirTrackError > 2 * c.worstGpsError);
  }
  // Proves part of SNS-010.
  // A shown bank frozen level in a 30 degree turn, or 15 degrees short of a 45 degree one:
  // apart from the first moment the check has settled, a disagreement 5 s later.
  {
    GpsCircle frozen{100, 30};
    frozen.shownBank = 0;
    frozen.fly(30);
    GpsCircle drifted{90, 45, 250, 40};
    drifted.shownBank = 30;
    drifted.fly(30);
    std::printf("GPS bank: frozen level disagrees after %.1f s, 15 deg short after %.1f s\n",
                frozen.firstDisagree,
                drifted.firstDisagree);
    CHECK(frozen.firstDisagree > 7 && frozen.firstDisagree < 9);
    CHECK(drifted.firstDisagree > 7 && drifted.firstDisagree < 9);
  }
  // Inverted on the display, upright in fact: across the wrap at 180.
  {
    GpsCircle tumbled{100, 0};
    tumbled.shownBank = 179;
    tumbled.fly(20);
    CHECK(tumbled.firstDisagree > 0);
  }
  // Proves SNS-007.
  // A slip: the wings down 15 degrees and the path straight, with the ball out by as much.
  {
    GpsCircle slip{80, 0};
    slip.shownBank = 15;
    slip.slip = 15;
    slip.fly(30);
    CHECK(slip.everChecked && slip.firstDisagree < 0);
  }
  // Proves SNS-008.
  // A nose shown 25 degrees down in level flight: outside the band the angle of attack allows.
  // Shown 10 degrees up in a 1,000 fpm descent at 100 kt is inside it.
  {
    GpsCircle low{100, 0};
    low.shownPitch = -25;
    low.fly(20);
    CHECK(low.firstDisagree > 0);
    GpsCircle flare{100, 0};
    flare.shownPitch = 10;
    flare.climbFpm = -1000;
    flare.fly(20);
    CHECK(flare.everChecked && flare.firstDisagree < 0);
  }
  // Proves SNS-013.
  // A receiver that repeats its velocity is not believed: frozen level in a turn after 10 s, the
  // check stops rather than calling the attitude wrong.
  {
    GpsCircle stuck{100, 30};
    stuck.frozenVelocity = true;
    stuck.fly(40);
    CHECK(stuck.firstDisagree < 0 && !stuck.check.checking);
  }
  // A velocity that turns 90 degrees between two solutions, as a simulator jump does: a break,
  // not a turn. Smoothing starts again and nothing is said.
  {
    GpsAttitude check;
    GpsAttitudeInputs in;
    in.gps = in.flying = true;
    in.groundKt = 100;
    in.climbFpm = in.bank = in.pitch = 0;
    float worst = 0;
    for (uint32_t i = 1; i <= 100; i++) {
      in.trackDeg = (i < 40 ? 0 : 90) + (i % 2) * .01f;
      in.solutions = i;
      in.epochMs = i * 200;
      for (int f = 0; f < 5; f++) {
        check.update(in, i * 200 + f * 40, .04f);
        if (check.checking) worst = fmaxf(worst, fabsf(check.bankError));
      }
    }
    CHECK(check.checking && worst < 1 && !check.disagree);
  }
  // Proves part of SNS-011, SNS-012.
  // Too slow over the ground, or on the ground: no check.
  {
    GpsCircle slow{45, 30};
    slow.shownBank = 0;
    slow.fly(30);
    CHECK(!slow.everChecked && slow.firstDisagree < 0);
    GpsCircle landed{100, 30};
    landed.shownBank = 0;
    landed.fly(20);
    CHECK(landed.check.disagree);
    GpsAttitudeInputs ground;
    landed.check.update(ground, 30000, .04f);
    CHECK(!landed.check.disagree && !landed.check.checking);
  }
  // Proves SNS-008.
  // The band's edges, about the path and not the horizon. Level: 14 degrees down is inside and 16 outside, 29
  // up inside and 31 outside. Climbing or descending at 1,000 fpm and 100 kt the path is 5.6 degrees up or
  // down, and the edges go with it.
  {
    auto outside = [](float climbFpm, float pitch) {
      GpsPath p;
      p.climbFpm = climbFpm, p.shownPitch = pitch;
      p.fly(15);
      CHECK(p.check.checking);
      return p.check.disagree;
    };
    CHECK(!outside(0, -14) && outside(0, -16) && !outside(0, 29) && outside(0, 31));
    CHECK(!outside(1000, -8) && outside(1000, -11) && !outside(1000, 34) && outside(1000, 37));
    CHECK(!outside(-1000, -19) && outside(-1000, -22) && !outside(-1000, 23) && outside(-1000, 26));
  }
  // Proves part of SNS-010.
  // The 12 degrees and the 5 s. Straight and level over the ground, a bank shown 11 degrees off is never a
  // disagreement; 13 degrees off is one 5 s after the two are first apart, not 4.8 s after.
  {
    GpsPath within;
    within.shownBank = 11;
    within.fly(30);
    CHECK(within.check.checking && !within.check.apart && !within.check.disagree);
    GpsPath off;
    off.shownBank = -13;
    while (!off.check.apart && off.ms < 10000) off.fly(.04f);
    off.fly(4.8f);
    CHECK(off.check.apart && !off.check.disagree);
    off.fly(.4f);
    CHECK(off.check.disagree);
    // Proves part of SNS-011.
    // The 8 degrees and the 3 s. Back to 9 degrees off the disagreement stays; at 7 degrees it ends 3 s after
    // the two are together, not 2.8 s after. Then 11 degrees off is not one again.
    off.shownBank = -9;
    off.fly(20);
    CHECK(off.check.apart && off.check.disagree);
    off.shownBank = -7;
    while (off.check.apart && off.ms < 60000) off.fly(.04f);
    off.fly(2.8f);
    CHECK(!off.check.apart && off.check.disagree);
    off.fly(.4f);
    CHECK(!off.check.disagree);
    off.shownBank = -11;
    off.fly(20);
    CHECK(!off.check.disagree);
  }
  // Proves part of SNS-012.
  // The 50 kt and the 3 s of settling. At 49 kt over the ground nothing is checked, at 51 kt it is; the check
  // begins 3 s after the second solution, the first there is a change of velocity from: not at 3.2 s from the
  // start, and by 3.4 s. Without a fix to judge by there is none, whatever is shown.
  {
    GpsPath slow, fast, noFix;
    slow.groundKt = 49, fast.groundKt = 51, slow.shownBank = fast.shownBank = noFix.shownBank = 30;
    noFix.gps = false;
    slow.fly(30), noFix.fly(30);
    CHECK(!slow.check.checking && !slow.check.disagree && !noFix.check.checking && !noFix.check.disagree);
    fast.fly(3.2f);
    CHECK(!fast.check.checking);
    fast.fly(.2f);
    CHECK(fast.check.checking);
    fast.fly(27);
    CHECK(fast.check.disagree);
  }
  // Proves SNS-014.
  // While it cannot check, a disagreement already found stays: with the fix lost, under 50 kt over the ground,
  // or with no attitude shown, for half a minute each. It ends only when the check, running again, has seen
  // the two together for its 3 s.
  {
    GpsPath found;
    found.shownBank = 30;
    found.fly(15);
    CHECK(found.check.checking && found.check.disagree);
    found.gps = false;
    found.fly(30);
    CHECK(!found.check.checking && found.check.disagree);
    found.gps = true, found.groundKt = 40;
    found.fly(30);
    CHECK(!found.check.checking && found.check.disagree);
    found.groundKt = 100, found.shownBank = NAN;
    found.fly(30);
    CHECK(!found.check.checking && found.check.disagree);
    found.shownBank = 0;  // Right again: checked after its settling, and ended 3 s on.
    found.fly(3);
    CHECK(found.check.disagree);
    found.fly(4);
    CHECK(found.check.checking && !found.check.disagree);
  }
  // Proves SNS-009.
  // Both sides smoothed over a second, the shown one 0.25 s longer.
  {
    // The shown side: a bank stepping 10 degrees has gone 63 % of the way 1.25 s on.
    GpsPath shown;
    shown.fly(6);
    shown.shownBank = 10;
    shown.fly(1.24f);
    CHECK(shown.check.bankError > 6.0f && shown.check.bankError < 6.6f);
    // The GPS side: the path beginning a 30 degree turn, its acceleration is 63 % there after five solutions,
    // a second: a bank of 20 degrees.
    GpsPath path;
    path.fly(6);
    path.bankTo(30);
    path.fly(1.2f);
    CHECK(fabsf(path.check.bank - 20.05f) < .7f);
    path.fly(10);
    CHECK(fabsf(path.check.bank - 30) < .3f);
    // So a roll does not part them: rolling steadily at 10 degrees a second from a 40 degree turn one way to
    // the other, the two are within 1.6 degrees through level and never apart. The shown side without its
    // 0.25 s runs 2.9 degrees ahead there, and with 0.5 s 3.3 behind.
    GpsPath roll;
    roll.bankTo(-40);
    roll.fly(10);
    float worstLevel = 0, worst = 0;
    for (float bank = -40; bank <= 40; bank += 10 * .04f) {
      roll.bankTo(bank);
      roll.fly(.04f);
      CHECK(roll.check.checking && !roll.check.apart);
      worst = fmaxf(worst, fabsf(roll.check.bankError));
      if (fabsf(bank) < 8) worstLevel = fmaxf(worstLevel, fabsf(roll.check.bankError));
    }
    std::printf("GPS bank, rolling at 10 deg/s: worst error %.2f through level, %.2f in all\n", worstLevel, worst);
    CHECK(worstLevel < 1.6f && worst < 4);
    // A quick roll into a 45 degree turn, 30 degrees a second, does not either.
    GpsPath quick;
    quick.fly(6);
    for (int i = 0; i < 250; i++) {
      quick.bankTo(fminf(45, 30 * i * .04f));
      quick.fly(.04f);
      CHECK(quick.check.checking && !quick.check.apart);
    }
    CHECK(fabsf(quick.check.bankError) < .5f);
  }

  // Aligning (AttitudeFilter::aligning): no horizon while the attitude found may be a turn's push.
  // Proves SNS-124.
  {
    // On the bench, still at power-on and never a speed: rocked 30 degrees either way at half a hertz,
    // over 50 deg/s at the middle, it never says aligning again and the bank stays right.
    AttitudeFilter filter;
    const float dt = 0.01f, zero[3] = {0, 0, 0}, up[3] = {0, 0, g};
    for (int i = 0; i < 300; i++) filter.update(zero, up, 0, straight, dt);
    CHECK(filter.foundStill && !filter.aligning());
    float worst = 0;
    bool everAligning = false;
    for (int i = 0; i < 2000; i++) {
      float t = i * dt, w = 2 * 3.14159265f * 0.5f, angle = 30 * rad * sinf(w * t);
      Rotation pose = about(1, 0, 0, angle);
      Rotation force = rotateVector(pose.inverse(), 0, 0, g);
      float gyro[3] = {30 * rad * w * cosf(w * t), 0, 0}, accel[3] = {force.x, force.y, force.z};
      filter.update(gyro, accel, 0, straight, dt);
      everAligning |= filter.aligning();
      worst = fmaxf(worst, fabsf(bankOf(filter.q) - angle / rad));
    }
    std::printf("bench rocking: worst bank error %.2f, aligning %d\n", worst, everAligning);
    CHECK(!everAligning && worst < 2);
  }
  // Proves SNS-124.
  {
    // Restarted in a 25 degree turn with no speed: aligning while it turns. Rolled out straight and held 3 s,
    // the attitude is found, and the next turn keeps its horizon, right.
    struct Schedule {
      float speed, heading = 0;
      static float bankAt(float t) {  // 25 deg to 40 s, out at 10 deg/s, straight to 50 s, then 20 deg right.
        return t < 40 ? 25 : t < 42.5f ? 25 - (t - 40) * 10 : t < 50 ? 0 : fminf(20, (t - 50) * 10);
      }
      Truth step(float t, float dt) {
        float bank = bankAt(t) * rad, rollRate = (bankAt(t + dt) - bankAt(t)) * rad / dt;
        float turnRate = -g * tanf(bank) / speed;
        heading += turnRate * dt;
        Rotation yaw = about(0, 0, 1, heading);
        Rotation aircraft = yaw * about(1, 0, 0, bank);
        Rotation turn = rotateVector(aircraft.inverse(), 0, 0, turnRate);
        Rotation velocity = rotateVector(yaw, speed, 0, 0);
        Rotation force = rotateVector(aircraft.inverse(), -turnRate * velocity.y, turnRate * velocity.x, g);
        return {aircraft, {turn.x + rollRate, turn.y, turn.z}, {force.x, force.y, force.z}};
      }
    } flight{speed};
    AttitudeFilter filter;
    const float dt = 0.01f;
    bool shownInTurn = false, aligningAfter = false;
    float worstAfter = 0;
    for (int i = 0; i < 9000; i++) {  // 90 s.
      float t = i * dt;
      Truth truth = flight.step(t, dt);
      filter.update(truth.rate, truth.force, 0, straight, dt);
      if (t > 1 && t < 40) shownInTurn |= !filter.aligning();
      if (t >= 46) {
        aligningAfter |= filter.aligning();
        worstAfter = fmaxf(worstAfter, fabsf(bankOf(filter.q) - bankOf(truth.aircraft)));
      }
    }
    std::printf("restart in a turn, rolled out: worst bank error after %.2f, aligning after %d\n", worstAfter,
                aligningAfter);
    CHECK(!shownInTurn && !aligningAfter && worstAfter < 3);
  }

  // Proves part of SNS-056.
  // The mount set while the sensor streams (the Calibrate keys): the stream is not lost, so the BNO085 task
  // does not restart the sensor and its filter at every tap, as it did three times in the road
  // test. Silent for 1.2 s, it is (2.2 s until 15 December 2026, when a drive's 7 s without an attitude had
  // the sensor's stream missed late and its reset sent twice before it was woken).
  {
    ImuProcessor p;
    uint32_t now = 1;
    bool lostWhileStreaming = false;
    Mount turned{};
    for (int i = 0; i < 800; i++, now += 10) {  // 8 s at 100 Hz.
      // With a sensor's noise, a step of its reports either way: reports the same a hundred times running
      // are a sensor that has stopped measuring, and are dropped (SNS-170, below). They were all the same
      // here until that was a fault.
      float noise = (i % 3 - 1) / 256.f;
      p.accelerometer(noise, 0, g, uint64_t(now) * 1000, now);
      p.gyroscope(noise, 0, 0, uint64_t(now) * 1000, now);
      if (i % 150 == 75) {  // A tap, and the task looking before the next sample.
        turned.edge = (turned.edge + 1) % 4;
        p.setMount(turned);
        lostWhileStreaming |= imuStreamLost(p.read(), now + 1, 0);
      }
      lostWhileStreaming |= imuStreamLost(p.read(), now, 0);
    }
    bool lostAfter = imuStreamLost(p.read(), now + 1300, 0);
    bool earlyAfter = imuStreamLost(p.read(), now + 1100, 0);
    std::printf("mount set five times while streaming: stream lost %d; silent 1.1 s %d, 1.3 s %d\n",
                lostWhileStreaming, earlyAfter, lostAfter);
    CHECK(!lostWhileStreaming && !earlyAfter && lostAfter);
  }

  // Proves SNS-170.
  // A sensor that repeats itself: both its accelerometer and its gyro the same a hundred times running. Its
  // reports are dropped from then, so its attitude ages out and its stream is taken for lost, as when it is
  // silent; one report that differs and it is read again. One of the two repeating is not enough.
  {
    ImuProcessor p;
    uint32_t now = 1;
    auto feed = [&](int reports, bool accelMoves, bool gyroMoves) {
      for (int i = 0; i < reports; i++, now += 10) {
        float noise = (i % 3 - 1) / 256.f;
        p.accelerometer(accelMoves ? noise : 0, 0, g, uint64_t(now) * 1000, now);
        p.gyroscope(gyroMoves ? noise : 0, 0, 0, uint64_t(now) * 1000, now);
      }
    };
    feed(300, true, true);
    CHECK(!p.repeating() && p.read().poseAt && !imuStreamLost(p.read(), now, 0));
    feed(300, true, false);  // The gyro alone, as one reading nothing at rest might.
    CHECK(!p.repeating() && !imuStreamLost(p.read(), now, 0));
    feed(99, false, false);
    CHECK(!p.repeating());
    feed(10, false, false);
    CHECK(p.repeating());
    uint32_t stoppedAt = p.read().accelAt;
    feed(130, false, false);  // 1.3 s more of the same.
    CHECK(p.read().accelAt == stoppedAt && imuStreamLost(p.read(), now, 0));
    feed(3, true, true);
    CHECK(!p.repeating() && p.read().accelAt > stoppedAt);
  }

  // Proves SNS-172.
  // Reports missing for over half a second. Up to 2 s the attitude is kept and settled again, fast: here the
  // unit is level before and banked 20 degrees after, and is shown so within a second where one carried on
  // was pulled right over the filter's 8 s. Longer, nothing is kept, and it is found from the accelerometer
  // at the first report.
  {
    ImuProcessor p;
    uint32_t now = 1;
    auto feed = [&](int reports, float bankDeg) {
      for (int i = 0; i < reports; i++, now += 10) {
        float noise = (i % 3 - 1) / 256.f, b = bankDeg * rad;
        p.accelerometer(noise, g * sinf(b), g * cosf(b), uint64_t(now) * 1000, now);
        p.gyroscope(noise, 0, 0, uint64_t(now) * 1000, now);
      }
    };
    feed(500, 0);
    CHECK(p.read().poseAt && fabsf(p.read().bank) < 1);
    now += 400;  // Under half a second: carried on.
    feed(1, 0);
    uint32_t poseAt = p.read().poseAt;
    CHECK(poseAt == now - 10);
    now += 600;
    feed(1, 20);
    CHECK(p.read().poseAt == now - 10 && fabsf(p.read().bank) < 2);  // Kept: still the old one.
    feed(150, 20);
    std::printf("back after 0.6 s, banked 20 degrees: bank %.1f after 1.5 s\n", p.read().bank);
    CHECK(fabsf(fabsf(p.read().bank) - 20) < 2);
    now += 2500;
    feed(1, 0);
    // Nothing of the old attitude: what is shown is found from this report's accelerometer.
    std::printf("back after 2.5 s, level: bank %.1f at the first report\n", p.read().bank);
    CHECK(p.read().poseAt == now - 10 && fabsf(p.read().bank) < 2);
    // The sensor's times alone stepping ahead, the panel's going on as they were: not a gap.
    feed(300, 0);
    uint64_t ahead = 4295000000ull;
    for (int i = 0; i < 5; i++, now += 10) {
      p.accelerometer(0, g * sinf(20 * rad), g * cosf(20 * rad), uint64_t(now) * 1000 + ahead, now);
      p.gyroscope(0, 0, 0, uint64_t(now) * 1000 + ahead, now);
    }
    CHECK(fabsf(p.read().bank) < 2);  // Neither started afresh nor settled fast on those reports.
  }
  // The same in a turn of 45 degrees, 1.41 g, where the accelerometer alone cannot find gravity: 0.6 s lost,
  // and the attitude is there at the next report and stays within 3 degrees. Started afresh, there was none
  // for as long as the turn went on.
  {
    ImuProcessor p;
    p.setMount(Mount{});
    const float speed = 100 * .514444f, bank = 45 * rad, dt = .01f;
    float heading = 0, blank = 0, worst = 0;
    uint32_t now = 1000, seed = 7;
    auto noise = [&] { return ((seed = seed * 1664525u + 1013904223u) >> 8 & 0xffff) / 32768.f - 1; };
    auto feed = [&](int reports, bool established) {
      for (int i = 0; i < reports; i++, now += 10) {
        // Level for 3 s, as an attitude found before the turn is; then rolled in over 5 s.
        float b = established ? bank : bank * fmaxf(0, fminf(1, (i * dt - 3) / 5)), turnRate = -g * tanf(b) / speed;
        heading += turnRate * dt;
        Rotation yaw = about(0, 0, 1, heading), aircraft = yaw * about(1, 0, 0, b);
        Rotation turn = rotateVector(aircraft.inverse(), 0, 0, turnRate);
        Rotation velocity = rotateVector(yaw, speed, 0, 0);
        Rotation force = rotateVector(aircraft.inverse(), -turnRate * velocity.y, turnRate * velocity.x, g);
        p.setSpeed(speed, now, speed, 0, speed);
        p.accelerometer(force.x + .02f * noise(), force.y + .02f * noise(), force.z + .02f * noise(),
                        uint64_t(now) * 1000, now);
        p.gyroscope(turn.x + .002f * noise(), turn.y + .002f * noise(), turn.z + .002f * noise(),
                    uint64_t(now) * 1000 + 400, now);
        if (!established) continue;
        CabinImu shown = p.read();
        if (!shown.poseAt || now - shown.poseAt >= 500 || shown.aligning)
          blank += dt;
        else
          worst = fmaxf(worst, fabsf(fabsf(shown.bank) - 45));
      }
    };
    feed(3300, false);
    now += 600;
    heading += -g * tanf(bank) / speed * .6f;
    feed(3000, true);
    std::printf("0.6 s lost in a 45 degree turn: %.1f s with no attitude after, the bank within %.1f degrees\n", blank,
                worst);
    CHECK(blank < .1f && worst < 3);
  }

  // Proves SNS-171.
  // A gyro beyond correction. Level at 100 kt with a pitch rate of 4 degrees a second that is not there:
  // the turn's push worked out from it is not in the accelerometer, which is refused while it reads one g,
  // and after 4 s the attitude is not the aircraft's. Only with a speed that is borne out: without, or in a
  // turn that is flown and given a speed twice too fast, never. With the rate gone it is the aircraft's again.
  {
    const float dt = 0.01f, level[3] = {0, 0, g}, none[3] = {0, 0, 0}, pitching[3] = {0, 4 * rad, 0};
    auto run = [&](const float* gyro, bool checked, float seconds, AttitudeFilter& filter) {
      float beyondAt = NAN;
      filter.speedChecked = checked;
      for (int i = 0; i < seconds / dt; i++) {
        filter.update(gyro, level, speed, straight, dt);
        if (filter.beyond && !std::isfinite(beyondAt)) beyondAt = i * dt;
      }
      return beyondAt;
    };
    AttitudeFilter filter;
    CHECK(!std::isfinite(run(none, true, 5, filter)));
    float found = run(pitching, true, 10, filter);
    std::printf("gyro pitching 4 deg/s, level at speed: beyond correction after %.1f s\n", found);
    CHECK(found >= 4.3f && found < 5.3f && filter.beyond);
    float cleared = run(none, true, 1, filter);
    CHECK(filter.beyond && cleared == 0);  // Not at once.
    run(none, true, 5, filter);
    CHECK(!filter.beyond);
    AttitudeFilter unchecked;
    run(none, false, 5, unchecked);
    CHECK(!std::isfinite(run(pitching, false, 30, unchecked)));
    // The bias at its limit: a roll rate of 4 degrees a second that is not there pushes no one into the seat
    // and is learned as a bias, to the limit of 2; held there 3 s, it is beyond correction whatever the speed.
    AttitudeFilter rolling;
    const float roll[3] = {4 * rad, 0, 0};
    run(none, false, 5, rolling);
    float pinned = run(roll, false, 120, rolling);
    std::printf("gyro rolling 4 deg/s: beyond correction after %.1f s\n", pinned);
    CHECK(pinned > 3 && pinned < 60);
    // A steady 25 degree turn, flown, with the speed given twice too fast and not borne out: refused all the
    // way round, and never beyond.
    AttitudeFilter turning;
    turning.speedChecked = false;
    float bank = 25 * rad, turnRate = -g * tanf(bank) / speed, heading = 0;
    bool everBeyond = false;
    for (int i = 0; i < 6000; i++) {
      heading += turnRate * dt;
      Rotation yaw = about(0, 0, 1, heading), aircraft = yaw * about(1, 0, 0, bank);
      Rotation turn = rotateVector(aircraft.inverse(), 0, 0, turnRate);
      Rotation velocity = rotateVector(yaw, speed, 0, 0);
      Rotation force = rotateVector(aircraft.inverse(), -turnRate * velocity.y, turnRate * velocity.x, g);
      const float rate[3] = {turn.x, turn.y, turn.z}, accel[3] = {force.x, force.y, force.z};
      turning.update(rate, accel, 2 * speed, straight, dt);
      everBeyond |= turning.beyond;
    }
    CHECK(!everBeyond);
    // The same turn with the speed right and borne out: explained by the rates, never refused.
    AttitudeFilter flown;
    flown.speedChecked = true;
    float worst = 0;
    heading = 0;
    for (int i = 0; i < 6000; i++) {
      heading += turnRate * dt;
      Rotation yaw = about(0, 0, 1, heading), aircraft = yaw * about(1, 0, 0, bank);
      Rotation turn = rotateVector(aircraft.inverse(), 0, 0, turnRate);
      Rotation velocity = rotateVector(yaw, speed, 0, 0);
      Rotation force = rotateVector(aircraft.inverse(), -turnRate * velocity.y, turnRate * velocity.x, g);
      const float rate[3] = {turn.x, turn.y, turn.z}, accel[3] = {force.x, force.y, force.z};
      flown.update(rate, accel, speed, straight, dt);
      worst = fmaxf(worst, flown.refusedFor);
    }
    CHECK(!flown.beyond && worst < .5f);
    // A gyro that is right, and a nose that moves faster than the path follows. The rates push one way and
    // then the other, the path bears neither out, and the average sees nothing: never beyond, and never near
    // it. Judged report by report, each of these was beyond correction within 12 s.
    //   nod: a pitch of `degrees` at `hz`, the path following through a lag of `lag` seconds (the wing's lift;
    //   100 s is a car on its springs, the road flat).  swing: a yaw the same, the path straight (a Dutch roll).
    auto nod = [&](float mps, float degrees, float hz, float lag, bool swing) {
      AttitudeFilter f;
      f.speedChecked = true;
      float path = 0, most = 0;
      uint32_t seed = 12345;
      auto noise = [&] { return ((seed = seed * 1664525u + 1013904223u) >> 8 & 0xffff) / 32768.f - 1; };
      for (int i = 0; i < 13000; i++) {
        float t = i * dt - 10, w = 2 * float(M_PI) * hz;  // 10 s of level flight first.
        float angle = t > 0 ? degrees * rad * sinf(w * t) : 0, rate = t > 0 ? degrees * rad * w * cosf(w * t) : 0;
        float gyro[3] = {.002f * noise(), .002f * noise(), .002f * noise()}, accel[3] = {0, 0, g};
        if (swing) {
          gyro[2] += rate;
        } else {
          float turning = (angle - path) / lag;  // The path's own rate: what pushes into the seat.
          path += turning * dt;
          float ax = -mps * turning * sinf(path), az = mps * turning * cosf(path) + g;
          gyro[1] -= rate;  // +Y is left: nose up is negative.
          accel[0] = ax * cosf(angle) + az * sinf(angle);
          accel[2] = -ax * sinf(angle) + az * cosf(angle);
        }
        for (float& a : accel) a += .02f * g * noise();
        f.update(gyro, accel, mps, straight, dt);
        most = fmaxf(most, f.refusedFor);
        if (f.beyond) return float(INFINITY);
      }
      return most;
    };
    const float kt = .514444f;
    float nods[] = {nod(100 * kt, 1, .7f, .5f, false), nod(100 * kt, .5f, 1.2f, .5f, false),
                    nod(150 * kt, .5f, .7f, .5f, false), nod(150 * kt, 2, .3f, .5f, false),
                    nod(29, 1, 1, 100, false),           nod(120 * kt, 3, .5f, 0, true),
                    nod(150 * kt, 5, .3f, 0, true)};
    for (float most : nods) {
      std::printf("a nodding or swinging nose, the gyro right: refused for %.2f s at most of %.0f\n", most,
                  AttitudeFilter::refusedSeconds);
      CHECK(most < AttitudeFilter::refusedSeconds / 2);
    }
  }

  // Proves SNS-162.
  // A sensor that stops: woken through its receive line before the next session when it said nothing or did not
  // answer its reset, and only then; and the steps to an attitude add up to under 3 s.
  CHECK(imuWakeNext(false, true) && imuWakeNext(false, false) && imuWakeNext(true, false) && !imuWakeNext(true, true));
  CHECK(imuRecoveryMs < 3000 && imuLostMs > 700);  // Over 0.7 s: the reports are asked for again first.

  // Proves part of SNS-165.
  // The BNO085 task given a pass on one tick in three (the rest taken by tasks of its priority), the sensor
  // sending 380 frames a second of 23 bytes into the port's 4,096-byte buffer for a minute: taking every
  // frame waiting, the buffer never holds more than a pass's worth; taking one a pass, as before, it fills
  // within seconds.
  {
    auto run = [](bool all) {
      int waiting = 0, worst = 0, full = 0;
      double owed = 0;
      for (int tick = 0; tick < 60000; tick++) {
        owed += 380 / 1000.0;
        for (; owed >= 1; owed -= 1)
          if ((waiting + 1) * 23 <= 4096)
            waiting++;
          else
            full++;
        if (tick % 3) continue;
        auto takeOne = [&] { return waiting > 0 ? (waiting--, true) : false; };
        if (all)
          imuTakeWaiting(takeOne);
        else
          takeOne();
        worst = std::max(worst, waiting);
      }
      return std::make_pair(worst, full);
    };
    auto every = run(true), one = run(false);
    std::printf(
        "sensor frames at a pass in three ticks: every frame waiting, worst %d left and %d lost; one a pass, "
        "%d and %d\n",
        every.first, every.second, one.first, one.second);
    CHECK(every.second == 0 && every.first <= 2 && one.second > 0);
  }

  // Proves SNS-185.
  // The radio's task runs on the other core, and dates a frame up to a few milliseconds after the time the drawing
  // loop's step began with. Such a frame is new and not old: the pod's attitude is kept, with no change of source.
  for (int ahead : {-3, 0, 1, 3}) {
    AttitudeChain chain;
    PodStatus pod{};
    pod.knownSensors = PodLink::Attitude | PodLink::Compass;
    pod.attitude.flags = PodLink::AttitudeGood | PodLink::FieldGood;
    pod.attitude.pose[3] = 32767;
    for (uint32_t now = 100000; now < 130000; now += 17) {
      pod.attitudeAt = now + ahead, ++pod.attitudeFrames;
      pod.attitude.rate[0] = int16_t(pod.attitudeFrames % 7);
      CabinImu panel{};
      panel.rawPose = Rotation{0, 0, 0, 1};
      panel.poseAt = now + ahead;
      CabinImu shown = chain.step(pod, Mount{}, true, panel, Mount{}, 0, 0, 0, now);
      CHECK(chain.source == AttitudeChain::Pod && chain.switches == 1);
      CHECK(!chain.chip(now) && int32_t(now - shown.poseAt) >= 0 && now - shown.poseAt < 10);
    }
  }

  std::puts("AHRS checks passed");
  return 0;
}
