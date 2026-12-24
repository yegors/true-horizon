// Build with a C++17 compiler; no Arduino or attached panel required.
#include "../firmware/panel/PanelAlerts.h"
#include "../firmware/panel/PanelAudio.h"
#include "../firmware/panel/VoiceClips.h"
#include "../firmware/panel/Mount.h"
#include "../firmware/panel/AirInstruments.h"
#include "../firmware/panel/LaserAgl.h"
#include "../firmware/panel/BoardPower.h"
#include "../firmware/panel/TickWatch.h"
#include "../firmware/libraries/PodLink/src/PodLink.h"
#include "../firmware/libraries/PodLink/src/PodAir.h"
#include "../firmware/libraries/PodLink/src/SensorFilters.h"
#include <array>
#include <cassert>
#include <string>
#include <cstring>
#include <cstddef>
#include <initializer_list>

// The two static sources against each other through their learned difference (StaticPair, AirInstruments.h),
// for the altimeter setting check. The pod's port reads 20 ft over the cabin's standing, and more with speed:
// 26 % of the dynamic pressure, as the road test measured the two shares' difference.
// Proves SNS-155.
void staticPairChecks() {
  auto apartFt = [](float iasKt) { return 20 + .26f * StaticPair::dynamicHpa(iasKt) * StaticPair::feetPerHpa(500); };
  // Speeds of a flight: the ramp, a climb at 75 kt, a cruise at 110 kt, back and forth, a minute each.
  auto flightKt = [](uint32_t t) {
    static const float legs[] = {0, 75, 110, 90, 110, 75, 0};
    return legs[(t / 60000) % 7];
  };
  StaticPair pair;
  uint32_t t = 0;
  // Not compared before 20 s of learning.
  for (; t < 19000; t += 100) pair.update(500 + apartFt(0), 500, 0, false, t, 0);
  assert(!pair.compared() && !pair.apart);
  // Learned over the flight's speeds: the share found, and the two agree at any of them.
  for (; t < 30 * 60000; t += 100) {
    float kt = flightKt(t);
    pair.update(500 + apartFt(kt), 500, kt, false, t, 0);
    if (t > 8 * 60000) assert(pair.compared() && !pair.apart && fabsf(pair.residualFt) < 10);
  }
  // At a speed it has not met, 130 kt, the share it learned holds.
  pair.update(500 + apartFt(130), 500, 130, false, t += 100, 0);
  assert(!pair.apart && fabsf(pair.residualFt) < 10);
  // A drift of 20 ft a minute in the pod's sensor at 110 kt: apart in under 3 minutes, while the tape's
  // hand-over, learning its offset in a minute, never once disagrees (ALT DISAGREE).
  AltitudeHandover handover;
  for (int i = 0; i < 600; i++) handover.learn(500 + apartFt(110), 500, i * 100);
  StaticPair drifting = pair;
  uint32_t from = t;
  float apartAt = NAN;
  for (; t - from < 6 * 60000; t += 100) {
    float drift = 20.f * (t - from) / 60000;
    drifting.update(500 + apartFt(110) + drift, 500, 110, handover.disagree, t, 0);
    handover.learn(500 + apartFt(110) + drift, 500, 60000 + (t - from));
    assert(!handover.disagree);
    if (drifting.apart && !isfinite(apartAt)) apartAt = (t - from) / 60000.f;
  }
  assert(isfinite(apartAt) && apartAt < 3 && drifting.apart);
  // Nothing apart is learned: it stays apart while the drift stands, and agrees again once it is gone.
  for (int i = 0; i < 600; i++) drifting.update(500 + apartFt(110) + 120, 500, 110, false, t += 100, 0);
  assert(drifting.apart);
  for (int i = 0; i < 20; i++) drifting.update(500 + apartFt(110), 500, 110, false, t += 100, 0);
  assert(!drifting.apart);
  // A cruise at one speed teaches only the offset: at another speed, the share not yet known is allowed up to
  // half the dynamic pressure, so 75 kt after an hour at 110 is not apart.
  StaticPair cruise;
  for (uint32_t c = 0; c < 60 * 60000; c += 100) cruise.update(500 + apartFt(110), 500, 110, false, c, 0);
  cruise.update(500 + apartFt(75), 500, 75, false, 60 * 60000, 0);
  assert(cruise.compared() && !cruise.apart);
  // ALT DISAGREE stops the learning too, and either source gone is no comparison.
  StaticPair gone = pair;
  gone.update(NAN, 500, 110, false, t += 100, 0);
  assert(!gone.compared() && !gone.apart);
  gone.update(500, 500, NAN, false, t += 100, 0);
  assert(!gone.compared());
  // Compared at one time: climbing 1,500 fpm with the pod's sample 3 s older than the cabin's, the pod reads
  // 75 ft under it, more than the 40 ft and the second of lag allowed: the climb, not the sensor. Not apart,
  // and the climb is not learned from.
  StaticPair climbing = pair;
  uint32_t climbFrom = t;
  for (int i = 0; i < 1200; i++, t += 100) {
    float cabinFt = 500 + 25.f * (t - climbFrom) / 1000;
    climbing.update(cabinFt - 75 + apartFt(90), cabinFt, 90, false, t, 1500, 3000);
    assert(!climbing.apart);
  }
  assert(climbing.sy == pair.sy);
  // A vertical speed not known is not learned from either.
  StaticPair blind = pair;
  blind.update(500 + apartFt(110), 500, 110, false, t += 1000, NAN);
  assert(blind.sy == pair.sy && blind.compared());
  // A first sample taken across a step (a pod's last before the aircraft moved 1,100 ft) does not stand as
  // the fit: the learning starts again, and 20 s later the two are compared and agree.
  StaticPair warming;
  uint32_t w = 0;
  warming.update(500 + 1100, 500, 100, false, w, 0);
  for (w = 1000; w < 25000; w += 100) warming.update(500 + apartFt(100), 500, 100, false, w, 0);
  assert(warming.compared() && !warming.apart && fabsf(warming.residualFt) < 10);
  // Apart for the learning's half hour without ALT DISAGREE: learned afresh, and compared again after 20 s.
  StaticPair stuck = pair;
  uint32_t s = t;
  for (; s - t < 30 * 60000; s += 1000) {
    stuck.update(500 + apartFt(110) + 300, 500, 110, false, s, 0);
    assert(stuck.apart || s - t >= 30 * 60000 - 1000);
  }
  for (uint32_t i = 0; i < 25; i++) stuck.update(500 + apartFt(110) + 300, 500, 110, false, s += 1000, 0);
  assert(stuck.compared() && !stuck.apart);
}

// The watch on the operating system's tick (TickWatch.h): when it counts as stopped, and what it finds changed.
void tickWatchChecks() {
  using namespace tickwatch;
  assert(!still(1000, 0));  // Not ticked yet: nothing to judge.
  assert(!still(1000, 1000) && !still(1000, 1001) && !still(1014, 1000) && still(1015, 1000));
  assert(still(5, 0xfffffff0u) && !still(5, 0xfffffffau));  // Across the clock's wrap.
  assert(lookUs / 1000 + stillMs + lookUs / 1000 < 100);     // Found long before the watchdog's 300 ms.
  assert(!ticked(1001, 1001, 1000) && !ticked(1002, 1001, 1000) && ticked(1002, 1002, 1000));
  Registers good{}, now{};
  for (int i = 0; i < PartCount; i++) good.part[i] = now.part[i] = 0x100u + i;
  assert(!changed(good, now));
  now.part[Config] ^= 1u << 29, now.part[Line1] = 0;
  assert(changed(good, now) == (1u << Config | 1u << Line1));
  for (int i = 0; i <= Failed; i++) assert(cureName(i)[0]);
  // The two counters against the third clock. Each loses one half of its 52 bits, as the chip does it (ESP-IDF issue
  // 18899: 0xb0a5b3de9 to 0xb08000000 and the 299 ms after it), and is told from the others by the two that agree.
  constexpr uint64_t low = (1ull << 26) - 1;
  Clocks was{{0xb0a5b3de9ull, 0xb0a5b3de9ull + 40}, 5000000};
  auto after = [&](uint32_t us) { return Clocks{{was.unit[0] + us * 16ull, was.unit[1] + us * 16ull}, was.ref + us}; };
  for (uint32_t us : {1u, 1000u, 30000u, 4000000u}) assert(jumped(was, after(us)) == NoJump);
  Clocks c = after(1000);
  c.unit[1] = (was.unit[1] & ~low) + 16000;
  assert(jumped(was, c) == TickJumped && strayed(was, c, 1) == -int64_t(was.unit[1] & low));
  assert(c.unit[1] - strayed(was, c, 1) == after(1000).unit[1]);  // What is put back.
  c = after(1000);
  c.unit[0] &= low;
  assert(jumped(was, c) == TimerJumped && strayed(was, c, 0) % (1ll << 26) == 0);
  c.unit[1] &= ~low;
  assert(jumped(was, c) == BothJumped);
  c = after(1000);
  c.unit[0] += 1ull << 33;  // Forward too.
  assert(jumped(was, c) == TimerJumped && strayed(was, c, 0) == 1ll << 33);
  c = after(1000);
  c.ref = 12;  // The third clock's own jump: the two are left alone.
  assert(jumped(was, c) == RefJumped);
  c = after(1000);
  c.unit[0] += 8 * 16, c.unit[1] += 30 * 16;  // Read a little apart.
  assert(jumped(was, c) == NoJump);
  // The tick's own count of what is due: never from a count that has gone back, or a second and more ahead.
  assert(ticksDue(16000, 16000) == 0 && ticksDue(16000, 31999) == 0 && ticksDue(16000, 32000) == 1 && ticksDue(0, 300 * 16000) == 300);
  assert(ticksDue(0xb0a5b3de9ull, 0xb08000000ull) == -1 && ticksDue(16000, 15999) == -1);
  // And a time: from the last right count or a moment after, the guard held off by a write to flash or not.
  assert(believed(was.unit[0], was.unit[0]) && believed(was.unit[0], was.unit[0] + 16000) && believed(was.unit[0], was.unit[0] + 400 * 16000));
  assert(!believed(was.unit[0], was.unit[0] & ~low) && !believed(was.unit[0], was.unit[0] & low));
  assert(!believed(was.unit[0], was.unit[0] + (1ull << 26)) && !believed(was.unit[0], was.unit[0] + (1ull << 33)));
  assert(ticksDue(0, 1000 * 16000) == -1 && ticksDue(0, (1ull << 33) + (1ull << 27)) == -1);
}
int main() {
  staticPairChecks();
  tickWatchChecks();
  PitotIndication pitot;
  uint32_t sample = 0xfffffe00u;
  auto feed = [&](float pa) {
    sample += 100;
    pitot.update(sample, false, true, pa);
  };
  feed(0);
  feed(0);
  feed(0);
  assert(pitot.current(sample) && pitot.knots == 0);
  // Proves part of SNS-068.
  feed(-13);
  feed(-13);
  feed(0);
  assert(pitot.current(sample) && pitot.knots == 0);
  feed(13);
  feed(0);
  feed(-13);
  feed(0);
  assert(pitot.current(sample) && pitot.knots == 0);
  // Proves SNS-063.
  // The tape leaves zero at 20 kt (64.8 Pa) and returns to it under 15 kt (36.5 Pa): two seconds at each
  // pressure, so the filter has settled on it.
  {
    PitotIndication edge;
    uint32_t at = 1000;
    auto hold = [&](float pa) {
      for (int i = 0; i < 20; i++) edge.update(at += 100, false, true, pa);
      return edge.knots;
    };
    assert(hold(63) == 0);
    assert(hold(66) > 20 && hold(66) < 20.3f);
    assert(hold(38) > 15 && hold(38) < 15.4f);
    assert(hold(35) == 0);
    assert(hold(63) == 0);
    // The sensor's own steps near nothing, 6.4 Pa each, as the road test had them at a
    // walk and in town: never a figure, where the old edges gave 8 to 10 kt and zero by turns.
    for (int i = 0; i < 200; i++) {
      edge.update(at += 100, false, true, 6.4f * (i * 7 % 6));  // 0 to 32 Pa, in steps
      assert(edge.knots == 0);
    }
  }
  // Proves part of SNS-062.
  for (int i = 0; i < 10; ++i) feed(1600);
  assert(pitot.knots > 98 && pitot.knots < 100);
  // Proves SNS-065.
  pitot.update(sample + 500, true, false, NAN);
  assert(pitot.current(sample + 649) && !pitot.current(sample + 650));
  // Proves part of SNS-069.
  sample += 700;
  feed(0);
  feed(0);
  feed(0);
  assert(pitot.current(sample) && pitot.knots == 0);
  // Proves part of SNS-068.
  feed(-40);
  assert(pitot.current(sample));
  feed(-40);
  assert(!pitot.current(sample));
  feed(0);
  feed(0);
  feed(0);
  // Proves part of SNS-067.
  pitot.update(sample, false, false, NAN);
  assert(!pitot.current(sample));
  PressureFilter alt;
  for (unsigned t = 100; t <= 900; t += 100) alt.add(t == 600 ? 12000 : 1000, t, 500, 120);
  assert(alt.value == 1000 && !isfinite(alt.add(2000, 1500, 500, 120)));
  alt.add(2000, 1600, 500, 120);
  assert(alt.add(2000, 1700, 500, 120) == 2000);
  // Proves part of SNS-164.
  BarometerSetup setup;
  const uint8_t right[8] = {3, 0, 0, 0, 0, 0, 0x61, 0xdc};  // 16x and 2x, the correction on, standby.
  assert(setup.take(right, 0x61, 0xdc) && setup.holds(right));
  for (int i = 0; i < 8; i++)
    for (int bit = 0; bit < 8; bit++) {
      uint8_t now[8];
      memcpy(now, right, 8);
      now[i] ^= 1 << bit;
      assert(!setup.holds(now) && setup.changed(now) == (i == 7 ? -1 : i));
    }
  const uint8_t uncorrected[8] = {0, 0, 0, 0, 0, 0, 0x61, 0xdc};  // As the bench left one: 225 hPa and 7.6 C.
  assert(!setup.holds(uncorrected) && !setup.take(uncorrected, 0x61, 0xdc));
  const uint8_t busy[8] = {3, 0, 0, 0, 0, 0, 0x61, 0xde};
  assert(!setup.take(busy, 0x61, 0xdc));

  // Proves SNS-081.
  PoseHistory poses;
  poses.add(0xfffffff0u, {});
  poses.add(0x18u, {-.5f, 0, 0, -.8660254f});  // Same rotation as +60 deg about X.
  assert(fabs(poses.downAt(4) - cos(.5235987756)) < 1e-6);
  assert(!isfinite(poses.downAt(25)) && !isfinite(poses.downAt(0xffffffefu)));
  poses.add(300, {});
  assert(!isfinite(poses.downAt(150)));

  // Proves SNS-079.
  PodLink::PodClock clock;
  PodLink::Reply packet{};
  packet.podRxMs = 800;
  packet.podTxMs = 804;
  packet.uartMs = 790;
  packet.periodMs = 100;
  // Proves part of SNS-080.
  packet.probeMs = 80;
  clock.observe(0xfffffff0u, 4, packet.podRxMs, packet.podTxMs);  // 16 ms on the wire across millis wrap.
  assert(clock.synced && clock.bestRtt == 16 && clock.shotTime(packet) == 0xffffffc6u);
  assert(clock.toCabin(800) == 0xfffffff8u);
  clock.observe(100, 350, packet.podRxMs, packet.podTxMs);
  // Proves part of SNS-091.
  assert(clock.bestRtt == 16 && PodLink::rangeLifetime(100) == 350 && PodLink::rangeLifetime(500) == 1250);
  clock.observe(6000, 6010, 5800, 5802);  // A stale best round trip is replaced after 5 s.
  assert(clock.bestRtt == 8 && clock.toCabin(5800) == 6004);

  // Proves part of SNS-096.
  // Protocol v8 wire format and validation.
  static_assert(sizeof(PodLink::Request) == 12 && sizeof(PodLink::Reply) == 132, "wire format");
  static_assert(offsetof(PodLink::Reply, board) == 112 && PodLink::version == 8, "the MK1-B's block is where version 7 put it");
  static_assert(sizeof(PodLink::AttitudeFrame) == 44, "the attitude's frame is version 8's");
  static_assert(int(AirspeedPair::None) == PodLink::AirNone && int(AirspeedPair::Both) == PodLink::AirBoth &&
                    int(AirspeedPair::FirstAlone) == PodLink::AirFirstAlone &&
                    int(AirspeedPair::SecondAlone) == PodLink::AirSecondAlone &&
                    int(AirspeedPair::Apart) == PodLink::AirApart,
                "the pair's state goes over the link as it is");
  static_assert(offsetof(PodLink::Reply, boot) == 16 && offsetof(PodLink::Reply, pressureMs) == 28, "layout");
  static_assert(offsetof(PodLink::Reply, differentialPa) == 60 && offsetof(PodLink::Reply, airTempMs) == 72 &&
                    offsetof(PodLink::Reply, diag) == 80,
                "layout");
  PodLink::Reply wire{};
  wire.version = PodLink::version;
  assert(PodLink::valid(wire));
  wire.sensors = PodLink::Pressure;
  wire.pressurePa = 101325;
  wire.temperatureCentiC = 2150;
  assert(PodLink::valid(wire));
  wire.pressurePa = 20000;
  assert(!PodLink::valid(wire));
  wire.pressurePa = 101325;
  // Proves part of SNS-095.
  wire.version = 5;
  assert(!PodLink::valid(wire));
  wire.version = 6;  // The version before the MK1-B's block: 20 bytes shorter, and not read.
  assert(!PodLink::valid(wire));
  wire.version = PodLink::version;
  // Proves SNS-180.
  // What an MK1-B says of its board: an MK1's zeros are valid and say nothing is read. A kind of pod, a state
  // of the airspeed pair or a power bit this panel does not know, or a cell voltage no cell has, is not.
  {
    PodLink::Reply b = wire;
    assert(PodLink::valid(b) && !b.board.mk1b() && !b.board.cellRead());
    b.board.hardware = PodLink::Mk1B;
    b.board.airState = PodLink::AirApart;
    b.board.power = PodLink::LaserPowered | PodLink::CellRead | PodLink::CellLow;
    b.board.cellMv = 3580;
    assert(PodLink::valid(b) && b.board.mk1b() && b.board.cellRead() && fabsf(b.board.cellVolts() - 3.58f) < 1e-4f);
    b.board.cellMv = 1500;
    assert(!PodLink::valid(b));
    b.board.cellMv = 5500;
    assert(!PodLink::valid(b));
    b.board.cellMv = 5000;
    assert(PodLink::valid(b));
    b.board.cellMv = 1500;
    b.board.power = PodLink::LaserPowered;  // Not read: its figure is not judged.
    assert(PodLink::valid(b));
    b.board.power = 16;
    assert(!PodLink::valid(b));
    // Past the top of the first airspeed sensor's range: at least 206 kt, by the pressure it stops at.
    b.board.power = 0, b.board.flags = PodLink::FirstOverRange, b.board.firstPa = 6895;
    assert(PodLink::valid(b) && fabsf(b.board.atLeastKt() - 206.2f) < .5f);
    b.board.firstPa = INFINITY;  // Past its range, at a pressure no pitot sensor stops at.
    assert(!PodLink::valid(b));
    b.board.firstPa = 500;
    assert(!PodLink::valid(b));
    b.board.firstPa = 6895, b.board.flags = 0;
    assert(!std::isfinite(b.board.atLeastKt()));
    b.board.flags = 2;
    assert(!PodLink::valid(b));
    b.board.flags = 0;
    b.board.power = 0, b.board.airState = 5;
    assert(!PodLink::valid(b));
    b.board.airState = 0, b.board.hardware = 2;
    assert(!PodLink::valid(b));
  }
  wire.sensors = 64;  // No such sensor.
  assert(!PodLink::valid(wire));
  // Proves part of SNS-070.
  // The SHT41 out in the air: a reading inside its range, humidity at most 100 %.
  wire.sensors = PodLink::AirTemp;
  wire.airTempCentiC = -2250;
  wire.humidityCentiPct = 8640;
  assert(PodLink::valid(wire));
  wire.humidityCentiPct = 10001;
  assert(!PodLink::valid(wire));
  wire.humidityCentiPct = 5000;
  wire.airTempCentiC = 9000;
  assert(!PodLink::valid(wire));
  wire.airTempCentiC = 0;
  // Proves part of SNS-070.
  // Its frame: Sensirion's own CRC example (0xBEEF has CRC 0x92), and a reading of 25 C and 50 %.
  const uint8_t beef[] = {0xbe, 0xef};
  assert(PodLink::sht4xCrc(beef) == 0x92);
  uint8_t frame[6] = {0x66, 0x66, 0, 0x72, 0xb0, 0};
  frame[2] = PodLink::sht4xCrc(frame);
  frame[5] = PodLink::sht4xCrc(frame + 3);
  float celsius = NAN, percent = NAN;
  assert(PodLink::decodeSht4x(frame, celsius, percent));
  assert(fabsf(celsius - 25) < .01f && fabsf(percent - 50) < .01f);
  frame[4] ^= 1;  // One bit wrong: the frame is refused.
  assert(!PodLink::decodeSht4x(frame, celsius, percent));
  wire.sensors = 0;
  wire.zeroState = PodLink::ZeroStorage + 1;
  assert(!PodLink::valid(wire));
  wire.zeroState = 0;
  wire.diag.airCount = 5;
  assert(!PodLink::valid(wire));

  // Proves part of SNS-103.
  // Pitot zero handshake: retried until accepted, never repeated after a pod reboot.
  PodLink::ZeroRequest zero;
  assert(zero.outgoing(0) == 0);
  zero.start(7, 1000);
  assert(zero.id == 8 && zero.outgoing(1500) == 8);
  uint8_t podHandled = 7;
  assert(PodLink::startsZero(zero.outgoing(1500), podHandled));
  podHandled = zero.outgoing(1500);
  assert(!PodLink::startsZero(zero.outgoing(1600), podHandled));  // Retry is idempotent.
  zero.observe(podHandled);
  assert(!zero.pending && zero.outgoing(1700) == 0);
  assert(!PodLink::startsZero(zero.outgoing(1800), 0));  // Rebooted pod: nothing re-sent.
  zero.start(255, 2000);
  assert(zero.id == 1);  // Zero is reserved for "no request".
  assert(!zero.expired(4999) && zero.expired(5000) && zero.outgoing(5000) == 0);
  zero.observe(1);
  assert(!zero.pending);  // A late acceptance still clears it.

  // Proves SNS-020, SNS-023.
  // Altitude source: pod static once settled, cabin fallback, never blended.
  assert(fabsf(pressureAltitudeFt(1013.25f)) < .01f);
  assert(fabsf(pressureAltitudeFt(843.07f) - 5000) < 2);
  AltitudeSelector source;
  auto chosen = source.choose(1000, true, 900, 990, true, 901, 995);
  assert(chosen.source == AltitudeSource::Cabin && chosen.hPa == 901);  // Pod not settled yet.
  // Proves SNS-021.
  chosen = source.choose(2999, true, 900, 2990, true, 901, 2995);
  assert(chosen.source == AltitudeSource::Cabin);
  chosen = source.choose(3000, true, 900, 2992, true, 901, 2995);
  assert(chosen.source == AltitudeSource::Static && chosen.hPa == 900 && chosen.at == 2992);
  chosen = source.choose(3100, false, NAN, 0, true, 901, 3095);
  assert(chosen.source == AltitudeSource::Cabin);
  chosen = source.choose(3200, true, 900, 3190, true, 901, 3195);
  assert(chosen.source == AltitudeSource::Cabin);  // Settling restarts after a dropout.
  chosen = source.choose(3300, true, 900, 3290, false, NAN, 0);
  assert(chosen.source == AltitudeSource::Static);  // No cabin sensor: take the pod at once.
  assert(source.choose(3400, false, 900, 0, false, 901, 0).source == AltitudeSource::None);
  assert(!strcmp(altitudeSourceLabel(AltitudeSource::Static), "STATIC"));

  // Proves part of SNS-102.
  // The tape through a weak pod link, climbing at 500 fpm with the cabin sensor reading 30 ft high. Holes in
  // the pod's samples and changes of source never blank the tape, and a change of source does not step it.
  {
    AltitudeFeed feed;
    PressureFilter tape;
    PressureTrend vs;
    auto hPaAt = [](float ft) { return 1013.25f * powf(1 - ft / 145442.2f, 1 / .190263f); };
    uint32_t now = 0xffffd000u;  // Across the millis() wrap.
    float trueFt = 3000, podHpa = NAN, cabinHpa = NAN;
    uint32_t podAt = 0, cabinAt = 0;
    bool podSeen = false, cabinSeen = false;
    unsigned tick = 0;
    int blanks = 0, frames = 0, vsBlanks = 0, labelled = 0, changes = 0;
    float worstStep = 0, worstError = 0, worstVs = 0;
    bool watch = false, blocked = false;
    auto run = [&](uint32_t ms, bool link, bool cabin = true) {
      for (uint32_t end = now + ms; now != end; now += 25) {
        trueFt += 500 / 60.f * .025f;
        if (tick++ % 2 == 0) {
          if (link) podHpa = blocked ? podHpa : hPaAt(trueFt), podAt = now - 20, podSeen = true;
          if (cabin) cabinHpa = hPaAt(trueFt + 30), cabinAt = now - 5, cabinSeen = true;
        }
        float before = tape.value;
        bool podOk = podSeen && uint32_t(now - podAt) < 1000, cabinOk = cabinSeen && uint32_t(now - cabinAt) < 1200;
        changes += feed.update(now, podOk, podHpa, podAt, cabinOk, cabinHpa, cabinAt, tape, vs);
        if (!watch) continue;
        frames++;
        blanks += !isfinite(tape.value);
        vsBlanks += !isfinite(vs.fpm);
        labelled += feed.standingIn();
        if (isfinite(before) && isfinite(tape.value)) worstStep = fmaxf(worstStep, fabsf(tape.value - before));
        if (isfinite(tape.value)) worstError = fmaxf(worstError, fabsf(tape.value - trueFt));
        if (isfinite(vs.fpm)) worstVs = fmaxf(worstVs, fabsf(vs.fpm - 500));
      }
    };
    // Proves part of SNS-022.
    run(2500, false);  // Before the pod links: the cabin sensor, and the tape says so.
    assert(feed.source == AltitudeSource::Cabin && feed.standingIn() && fabsf(tape.value - trueFt - 30) < 2);
    // Proves part of SNS-102.
    // The pod takes over two seconds after it links. Thirty feet is a real step: it is shown, and the tape
    // holds what it had until the static port has given its three samples. It is never blank.
    watch = true;
    run(3000, true);
    assert(feed.source == AltitudeSource::Static && blanks == 0 && fabsf(tape.value - trueFt) < 2);
    assert(worstStep > 25 && !feed.standingIn());
    assert(vsBlanks == 0 && worstVs < 150);  // The vertical speed is carried across the step.
    run(12000, true);  // Long enough to learn how far apart the two read.
    assert(fabsf(feed.handover.cabinOffsetFt + 30) < 1 && fabsf(vs.fpm - 500) < 20);
    blanks = frames = vsBlanks = labelled = changes = 0;
    worstStep = worstError = worstVs = 0;
    // Proves SNS-023.
    // A weak link: replies missing for 0.7 s, then 1.5 s, then 3 s, with a few seconds of link between.
    // Proves SNS-024.
    run(700, false), run(4000, true);
    assert(changes == 0);  // Under a second: the tape waits on the static port.
    run(1500, false), run(4000, true);
    run(3000, false), run(6000, true);
    assert(changes == 4 && feed.source == AltitudeSource::Static);
    assert(blanks == 0 && vsBlanks == 0);          // Neither ever went blank.
    assert(worstStep < 3 && worstError < 15);      // No step; at worst the second of climb a hole hides.
    assert(worstVs < 250);                         // And the vertical speed stayed the climb's.
    assert(labelled == 0 && fabsf(tape.value - trueFt) < 4);  // Too brief to put CABIN STATIC on the tape.
    // Proves SNS-023.
    // Proves part of SNS-022, SNS-102.
    // The pod gone for good: the cabin sensor stands in, corrected, and after three seconds the tape says so.
    // Not at 3.9 s of silence: the three seconds are the cabin sensor's standing in, and the tape holds the
    // pod's reading through the first second. By 4.3 s it does.
    run(3900, false);
    assert(feed.source == AltitudeSource::Cabin && !feed.standingIn());
    run(400, false);
    assert(feed.standingIn());
    run(5600, false);
    assert(feed.standingIn() && blanks == 0 && fabsf(tape.value - trueFt) < 4);
    run(1900, true);  // Back, and settling: it says so until the static port is on the tape again.
    assert(feed.source == AltitudeSource::Cabin && feed.standingIn());
    run(500, true);
    assert(feed.source == AltitudeSource::Static && !feed.standingIn() && blanks == 0);
    // Proves part of SNS-025, SNS-105.
    // The static port blocks while the aircraft climbs: the pod's pressure holds. The two drift apart, and
    // what the cabin sensor is learned to read stays its own, so it is right when it has to stand in.
    blocked = true;
    run(30000, true);
    assert(feed.handover.disagree && fabsf(feed.handover.cabinOffsetFt + 30) < 4);
    blocked = false;
    run(8000, true);
    assert(!feed.handover.disagree && fabsf(feed.handover.cabinOffsetFt + 30) < 4);
    run(10000, false);
    // Both gone: nothing to show.
    watch = false;
    run(1500, false, false);
    assert(feed.source == AltitudeSource::None && !isfinite(tape.value) && !isfinite(vs.fpm));
  }

  AglTracker tracker;
  uint32_t seq = 0, at = 1000;
  auto shot = [&](double ft, double down = 1) {
    at += 100;
    return tracker.update(at + 60, 1, ++seq, at, 350, true, true, true, 1, down, ft * .3048);
  };
  // Proves part of SNS-083.
  double worst = 0;
  for (int i = 0; i < 60; ++i) {
    double actual = shot(100 + (i % 2 ? 1 : -1)).feet;
    if (i > 10) worst = fmax(worst, fabs(actual - 100));
  }
  assert(worst < .5);
  // Proves part of SNS-084.
  auto step = shot(65);
  assert(step.closer && fabs(step.feet - 65) < .01 && !step.marked);
  // Proves part of SNS-078.
  auto duplicate = tracker.update(at + 75, 1, seq, at, 350, true, true, true, 1, 1, 65 * .3048);
  assert(duplicate.closer && duplicate.feet == step.feet);
  // Proves SNS-085.
  assert(fabs(shot(100).feet - 100) < 1);  // Isolated close return.
  assert(shot(74).closer);
  auto confirmed = shot(73);
  assert(!confirmed.closer && fabs(confirmed.feet - 73) < .01);
  // Proves part of SNS-083.
  for (int i = 1; i < 40; ++i) shot(73 + .8 * i);
  assert(fabs(shot(105).feet - 105) < .15);  // Tracks a steady climb.
  // Proves SNS-100.
  // Proves part of SNS-091.
  assert(!isfinite(tracker.update(at + 351, 1, seq, at, 350, true, true, true, 1, 1, 32).feet));
  // Proves part of SNS-091.
  assert(fabs(shot(80).feet - 80) < .01);
  assert(shot(80, .70).tiltLimited);
  assert(!isfinite(tracker.update(at + 80, 1, seq, at, 350, true, true, true, 1, 1, 32).feet));
  assert(shot(250, .75).marked);
  assert(!isfinite(tracker.update(at + 85, 1, seq, at, 350, true, false, true, 1, 1, 0).feet));
  auto reconnect = tracker.update(at + 100, 2, 1, at, 350, true, true, true, 1, 1, 30.48);
  assert(fabs(reconnect.feet - 100) < .001);
  AglTracker futureShot;
  assert(!isfinite(futureShot.update(995, 1, 1, 1000, 350, true, true, true, 1, 1, 30.48).feet));
  assert(fabs(futureShot.update(1001, 1, 1, 1000, 350, true, true, true, 1, 1, 30.48).feet - 100) < .001);
  // Proves SNS-082.
  auto level = projectLaserRange(30.48, laserDownFraction(0, 0));
  assert(fabs(level.feet - 100) < 1e-9 && !level.marked);
  // Proves SNS-087.
  auto threshold = projectLaserRange(60.96, .75);  // Exactly 50 ft of correction.
  assert(fabs(threshold.feet - 150) < 1e-9 && !threshold.marked);
  assert(projectLaserRange(60.97, .75).marked);
  assert(!projectLaserRange(60.95, .75).marked);
  // Proves SNS-123.
  // Or the beam meeting the ground over 150 ft aside: at 1,000 ft, about 8.6 degrees off vertical.
  assert(!projectLaserRange(304.8 / cos(8.4 * M_PI / 180), cos(8.4 * M_PI / 180)).marked);
  assert(projectLaserRange(304.8 / cos(8.8 * M_PI / 180), cos(8.8 * M_PI / 180)).marked);
  // Proves SNS-082.
  auto combined = projectLaserRange(121.92, laserDownFraction(-30, 30));
  assert(fabs(combined.feet - 300) < 1e-8 && combined.marked);
  // Proves SNS-088.
  assert(!laserTiltLimited(laserDownFraction(44.99, 0)));
  assert(laserTiltLimited(laserDownFraction(45, 0)));
  assert(laserTiltLimited(laserDownFraction(0, -45)));
  assert(laserTiltLimited(laserDownFraction(-35, 35)));
  auto inverted = projectLaserRange(10, laserDownFraction(180, 0));
  assert(inverted.tiltLimited && !isfinite(inverted.feet) && !inverted.marked);
  assert(!isfinite(projectLaserRange(10, NAN).feet));
  assert(!isfinite(projectLaserRange(NAN, 1).feet));
  // Measured wall distance stays fixed when only the cabin IMU is tilted.
  auto hallway = projectLaserRange(16.3, laserDownFraction(40, 0));
  assert(fabs(hallway.feet - 40.97) < .02 && !hallway.marked);
  // With both boards rigidly mounted over level terrain, a longer beam path
  // at the same height must recover the original vertical height.
  auto overGround = projectLaserRange(69.19 * .3048, laserDownFraction(40, 0));
  assert(fabs(overGround.feet - 53) < .01);

  // Proves SNS-178.
  // A laser that repeats one range (LaserRepeat), ten shots a second. Its last two arguments: which pressure
  // sensor the altitude is from, and whether at flying speed.
  {
    uint32_t now = 1000, shot = 1;
    // Parked: the range the same for an hour and the pressure drifting 100 ft with the weather. Never doubted.
    LaserRepeat parked;
    for (int i = 0; i < 36000; i++, now += 100) parked.step(1, shot++, 12, 650 + i * 100 / 36000.f, 1, false, now);
    assert(!parked.stuck && parked.repeats == LaserRepeat::shots);
    // Parked, and one pressure reading 70 ft out (a door shut on the cabin), or the altitude handed from one
    // sensor to another 70 ft apart: neither is a climb.
    parked.step(1, shot++, 12, 820, 1, false, now += 100);
    for (int i = 0; i < 100; i++) parked.step(1, shot++, 12, 750, 1, false, now += 100);
    assert(!parked.stuck);
    for (int i = 0; i < 100; i++) parked.step(1, shot++, 12, 825, 2, false, now += 100);
    assert(!parked.stuck);
    // A climb at flying speed with the range the same: not at 50 ft, and not before the range has repeated 20
    // shots and the altitude has stayed 60 ft away for 10; then stuck, until the first range that differs.
    LaserRepeat climb;
    now = 1000, shot = 1;
    for (int i = 0; i < 300; i++, now += 100) climb.step(1, shot++, 2440, 800 + fminf(50, i * 2), 1, true, now);
    assert(!climb.stuck);
    for (int i = 0; i < 9; i++, now += 100) climb.step(1, shot++, 2440, 870, 1, true, now);
    assert(!climb.stuck);  // 70 ft away for nine shots.
    climb.step(1, shot++, 2440, 870, 1, true, now += 100);
    assert(climb.stuck);
    for (int i = 0; i < 50; i++, now += 100) climb.step(1, shot, 2440, 900, 1, true, now);  // No new shot.
    assert(climb.stuck);
    for (int i = 0; i < 600; i++, now += 100) climb.step(1, shot++, 2440, 900, 1, true, now);  // Level again: still stuck.
    assert(climb.stuck);
    climb.step(1, shot++, 2441, 900, 1, true, now += 100);
    assert(!climb.stuck);
    // A climb of 150 fpm: found in the air, where the altitude is counted from where the repeats began (25 s
    // to the 60 ft). The same on the ground is the pressure's drift, counted afresh every 20 s, and is not.
    LaserRepeat slow, drift;
    now = 1000, shot = 1;
    bool found = false;
    for (int i = 0; i < 600; i++, now += 100, shot++) {
      slow.step(1, shot, 2440, 800 + i * .25f, 1, true, now);
      drift.step(1, shot, 12, 800 + i * .25f, 1, false, now);
      found |= slow.stuck;
    }
    assert(found && !drift.stuck);
    // Level over water: the same range, the altimeter within 60 ft.
    LaserRepeat level;
    now = 1000, shot = 1;
    for (int i = 0; i < 600; i++, now += 100) level.step(1, shot++, 2440, 800 + 20 * sinf(i * .05f), 1, true, now);
    assert(!level.stuck);
    // Stuck, then a new session: nothing is carried over.
    for (int i = 0; i < 40; i++, now += 100) level.step(1, shot++, 2440, 800 + i * 5, 1, true, now);
    assert(level.stuck);
    level.step(2, 1, 2440, 1000, 1, true, now);
    assert(!level.stuck && level.repeats == 0);
    // No range (no return): not a repeat.
    LaserRepeat none;
    now = 1000, shot = 1;
    for (int i = 0; i < 100; i++, now += 100) none.step(1, shot++, 0, 800 + i * 5, 1, true, now);
    assert(!none.stuck);
  }

  // Proves SNS-174.
  // A laser return that cannot be the ground: GPS says the ground is over 600 ft and twice the laser's height
  // below. Not believed, GPS in the box and the laser still expected (amber); believed 100 ft inside that.
  {
    HeightKeeper h;
    h.update(1, 3800, 1000);  // A fouled window at 3,800 ft.
    assert(h.laserDoubted && h.source == HeightSource::Gps && h.feet == 3800 && h.laserExpected);
    h.update(1, 800, 1100);
    assert(h.laserDoubted && h.source == HeightSource::Gps);
    // On the ground with GPS 400 ft high, and low over a roof GPS knows nothing of: the laser's.
    HeightKeeper ground;
    ground.update(1, 400, 1000);
    assert(!ground.laserDoubted && ground.source == HeightSource::Laser && ground.feet == 1);
    ground.update(300, 1100, 1100);
    assert(!ground.laserDoubted && ground.source == HeightSource::Laser);
    // The edge: 100 ft of GPS over 300 of laser is 1,200 ft; doubted above, and until under 1,100.
    HeightKeeper edge;
    edge.update(300, 1190, 0);
    assert(!edge.laserDoubted);
    edge.update(300, 1210, 100);
    assert(edge.laserDoubted && edge.source == HeightSource::Gps);
    edge.update(300, 1150, 200);
    assert(edge.laserDoubted);
    edge.update(300, 1090, 300);
    assert(!edge.laserDoubted);
    // A doubted height is not held when the laser then stops: it was never the ground.
    HeightKeeper held;
    held.update(500, 520, 0);
    held.update(1, 2000, 100);
    held.update(NAN, 2000, 200);
    assert(held.source == HeightSource::Gps && held.feet == 2000);
    // With no GPS height there is nothing to doubt it by.
    HeightKeeper alone;
    alone.update(1, NAN, 0);
    assert(!alone.laserDoubted && alone.source == HeightSource::Laser);
  }

  // The AGL box: the laser while it measures, GPS over the terrain when it cannot.
  {
    HeightKeeper h;
    h.update(NAN, NAN, 1000);
    assert(h.source == HeightSource::None && !isfinite(h.feet) && h.laserExpected);
    // Proves part of SNS-028.
    h.update(212.4, 230, 1100);
    assert(h.source == HeightSource::Laser && h.feet == 212.4 && h.laserExpected);
    // Proves SNS-029, SNS-033.
    // A missed shot with GPS to fall back on: the last height holds for a second.
    h.update(NAN, 228, 1500);
    assert(h.source == HeightSource::Laser && h.feet == 212.4);
    h.update(NAN, 226, 2100);
    assert(h.source == HeightSource::Gps && h.feet == 230 && h.laserExpected);  // To 10 ft.
    // Proves SNS-032.
    // Back only after a second of steady returns.
    h.update(205, 224, 2200);
    assert(h.source == HeightSource::Gps);
    h.update(NAN, 224, 2300);
    h.update(204, 224, 2400);
    h.update(203, 224, 3300);
    assert(h.source == HeightSource::Gps);
    h.update(202, 224, 3400);
    assert(h.source == HeightSource::Laser && h.feet == 202);
    // Without GPS, a laser that stops shows nothing at once, as before; one that starts shows.
    h.update(NAN, NAN, 3500);
    assert(h.source == HeightSource::None && !isfinite(h.feet));
    h.update(150, NAN, 3600);
    assert(h.source == HeightSource::Laser);
    // Proves part of SNS-030.
    // GPS standing in with the laser in sight: no longer to be relied on above 3,100 ft, again
    // below 2,900 ft, and unchanged between.
    HeightKeeper climb;
    climb.update(NAN, 3050, 0);
    assert(climb.source == HeightSource::Gps && climb.laserExpected);
    climb.update(NAN, 3150, 100);
    assert(!climb.laserExpected && climb.feet == 3150);
    climb.update(NAN, 2950, 200);
    assert(!climb.laserExpected);
    climb.update(NAN, 2850, 300);
    assert(climb.laserExpected);
    // A laser at the edge of its reach, returning every other shot, leaves GPS in the box.
    climb.update(NAN, 3400, 400);
    for (uint32_t t = 500; t < 5000; t += 100) {
      climb.update(t % 200 ? NAN : 3390, 3400, t);
      assert(climb.source == HeightSource::Gps && !climb.laserExpected);
    }
    // Proves part of SNS-031, SNS-034.
    // GPS lost too: the box empties; GPS on the ground under the terrain store's trees reads 0.
    climb.update(NAN, NAN, 5000);
    assert(climb.source == HeightSource::None && climb.laserExpected);
    climb.update(NAN, -40, 5100);
    assert(climb.source == HeightSource::Gps && climb.feet == 0);
  }
  PressureTrend trend;
  uint32_t t = 0xfffffc00u;
  for (int i = 0; i <= 40; i++, t += 110) {
    trend.add(t, 12000 + i * 1.1f);
    trend.add(t, 12000 + i * 1.1f);  // Repeated display frames and millis wrap.
  }
  assert(fabsf(trend.fpm - 600) < 1);
  t += 1200;  // A hole a weak pod link leaves: the slope goes on.
  trend.add(t, 12000 + 40 * 1.1f + 13.1f);
  assert(fabsf(trend.fpm - 600) < 5);
  t += 1600;
  trend.add(t, 11800);
  assert(!isfinite(trend.fpm));
  for (int i = 1; i <= 35; i++) trend.add(t + i * 100, 11800 - i * .5f);
  assert(fabsf(trend.fpm + 300) < 1);
  for (int i = 36; i <= 75; i++) trend.add(t + i * 100, 11782.5f);
  assert(fabsf(trend.fpm) < 1);
  trend.reset();
  assert(!isfinite(trend.fpm));

  const float B[] = {25, 0, -40};
  HeadingRibbon ribbon;
  assert(ribbon.add(NorthRef::Estimate, 359, 100) == 359);
  float crossing = ribbon.add(NorthRef::Estimate, 1, 140);
  assert(crossing > 359 && crossing < 360 && ribbon.add(NorthRef::Estimate, 1, 140) == crossing);
  assert(ribbon.add(NorthRef::Relative, 75, 150) == 75);
  assert(!isfinite(ribbon.add(NorthRef::Missing, NAN, 160)));
  HeadingRibbon boot;
  boot.add(NorthRef::Estimate, 359, 100, 170, 100);
  for (unsigned t = 140; t < 4140; t += 40) {
    float noisy = (t / 40) % 2 ? 2 : 356;
    boot.add(NorthRef::Estimate, noisy, t, 170, t);
    assert(boot.legend == 359);
  }
  // A gyro-observed turn crosses north immediately, even between compass observations.
  float turned = boot.add(NorthRef::Estimate, 359, 4100, -160, 4140);
  assert(fabsf(turned - 29) < .2f);
  assert(boot.add(NorthRef::Magnetic, 30, 4180, -159, 4180) == 30 && boot.legend == 30);
  Rotation identity;
  assert(fabsf(fieldBearing(identity, identity, B)) < .01f);
  assert(fabsf(fieldBearing(identity, Rotation::aroundZ(-1.5707963f), B) - 90) < .01f);
  Rotation tilt{.5f, 0, 0, .8660254f};
  Rotation tiltedField = tilt.inverse() * Rotation{25, 0, -40, 0} * tilt;
  float field[] = {tiltedField.x, tiltedField.y, tiltedField.z};
  assert(fabsf(remainderf(fieldBearing(tilt, identity, field), 360)) < .01f);
  const float vertical[] = {0, 0, 50};
  assert(!isfinite(fieldBearing(identity, identity, vertical)));
  const float disturbed[] = {124.9f, -63.9f, 24.8f};
  assert(!plausibleField(disturbed) && isfinite(fieldBearing(identity, identity, disturbed)));
  assert(plausibleField(B));
  // Proves SNS-016.
  assert(resolveHeading(9, 2, 10, 1, 12).source == NorthRef::Magnetic);
  assert(resolveHeading(9, 1, 10, 0, 12).source == NorthRef::Estimate);
  assert(resolveHeading(NAN, 0, 84, 1, 12).degrees == 84);
  assert(resolveHeading(9, 0, 10, 0, -2).degrees == 358);
  assert(resolveHeading(NAN, 0, NAN, 0, NAN).source == NorthRef::Missing);
  auto mismatch = resolveHeading(265, 1, 40, 2, -5);
  assert(mismatch.disagreement && mismatch.source == NorthRef::Relative && mismatch.degrees == 355);
  assert(resolveHeading(265, 3, 40, 3, NAN).source == NorthRef::Missing);
  assert(!resolveHeading(355, 2, 5, 2, 0).disagreement);
  // The field the world's model vouched for (FieldCheck) is magnetic over a sensor rating it low, and the
  // sensor's own medium or better still comes first.
  // Proves SNS-125.
  auto vouchedHeading = resolveHeading(9, 0, 84, 1, 12, true);
  assert(vouchedHeading.source == NorthRef::Magnetic && vouchedHeading.fromField && vouchedHeading.degrees == 84);
  assert(!resolveHeading(9, 2, 84, 1, 12, true).fromField && resolveHeading(9, 2, 84, 1, 12, true).degrees == 9);
  assert(resolveHeading(9, 0, NAN, 0, 12, true).source == NorthRef::Relative);
  {
    // Toronto: 18.5 uT across, 50.7 down. Turned at 30 degrees a second, a sample every 50 ms. A sound
    // calibration is vouched for once the turn passes 120 degrees, and not before.
    // Proves SNS-126.
    constexpr float H = 18.5f, Z = 50.7f;
    auto turn = [&](FieldCheck& c, float offsetUt, float fromDeg, float degrees, uint32_t& t) {
      for (float yaw = fromDeg; yaw <= fromDeg + degrees; yaw += 1.5f, t += 50) {
        // A fixed offset across the sensor, turning with it: the horizontal part the model is held to swings
        // with the heading. Across the field at the start, where a single look cannot see it.
        float a = (yaw - fromDeg + 90) * .0174533f;
        float horizontal = sqrtf(H * H + offsetUt * offsetUt + 2 * H * offsetUt * cosf(a));
        c.update(horizontal, Z, H, Z, fmodf(yaw, 360), t);
      }
    };
    uint32_t t = 1000;
    FieldCheck sound;
    turn(sound, 0, 10, 110, t);
    assert(!sound.vouched);
    turn(sound, 0, 120, 20, t);
    assert(sound.vouched);
    // A 4 uT offset reads 2 % from the model where the turn starts and up to 21 % beyond it: never vouched,
    // though it would move the heading 12 degrees.
    FieldCheck offset;
    t = 1000;
    for (int lap = 0; lap < 3; lap++) turn(offset, 4, lap * 360.f, 360, t);
    assert(!offset.vouched);
    // Vouched, then a field off the model (a car's body, a magnet): kept for 3 s, then not, and a fresh turn
    // is needed for it again.
    for (int i = 0; i < 50; i++, t += 50) sound.update(H * 1.3f, Z, H, Z, 130, t);
    assert(sound.vouched);
    for (int i = 0; i < 20; i++, t += 50) sound.update(H * 1.3f, Z, H, Z, 130, t);
    assert(!sound.vouched);
    for (int i = 0; i < 40; i++, t += 50) sound.update(H, Z, H, Z, 130, t);
    assert(!sound.vouched);
    turn(sound, 0, 130, 125, t);
    assert(sound.vouched);
    // No position, no model: nothing to vouch by. The vertical part is held as the horizontal one is.
    FieldCheck nowhere;
    t = 1000;
    for (float yaw = 0; yaw < 360; yaw += 1.5f, t += 50) nowhere.update(H, Z, NAN, NAN, yaw, t);
    assert(!nowhere.vouched);
    FieldCheck steep;
    t = 1000;
    for (float yaw = 0; yaw < 360; yaw += 1.5f, t += 50) steep.update(H, Z * 1.1f, H, Z, yaw, t);
    assert(!steep.vouched);
  }
  // Proves part of SNS-056.
  // Identify each lifted edge starting from each previously saved front.
  // Physical fixture: +X east, +Y north, field points north and down.
  for (int oldEdge = 0; oldEdge < 4; oldEdge++)
    for (int edge = 0; edge < 4; edge++) {
      Mount m;
      m.edge = oldEdge;
      Rotation edgeFrame = Rotation::aroundZ(edge * 1.570796327f);
      Rotation lift = edgeFrame * Rotation{0, -sinf(.2f), 0, cosf(.2f)} * edgeFrame.inverse();
      Rotation before = lift * m.correction();
      float forward = asinf(before.nose().z) * 57.2957795f;
      float left = asinf(2 * (before.y * before.z + before.w * before.x)) * 57.2957795f;
      int selected = Mount::liftedEdge(forward, left);
      assert(selected >= 0);
      m.edge = (m.edge + selected) % 4;
      assert(m.edge == edge);
      Rotation nose = (lift * m.correction()).nose();
      assert(fabsf(asinf(nose.z) - .4f) < .001f);
      float expected = 90.f - edge * 90.f;
      assert(fabsf(remainderf(atan2f(nose.x, nose.y) * 57.2957795f - expected, 360)) < .01f);
      Rotation measured = lift.inverse() * Rotation{0, 24, -42, 0} * lift;
      float sample[] = {measured.x, measured.y, measured.z};
      assert(fabsf(remainderf(fieldBearing(lift, m.correction(), sample) - expected, 360)) < .01f);
    }
  // Proves part of SNS-056.
  assert(Mount::liftedEdge(10, 0) < 0 && Mount::liftedEdge(17, 16) < 0);
  // The alert conditions and their hysteresis. Which single message is shown, and the flight
  // director, legs and GPS parser, are in GuidanceChecks.cpp.
  PanelAlerts cues;
  uint32_t cueAt = 0;
  // Held for `seconds`: a caution's limit must be passed for a second before it is told.
  auto attitude = [&](float roll, float pitch, float seconds = 1.1f) {
    AlertInputs in;
    in.roll = roll, in.pitch = pitch;
    for (uint32_t end = cueAt + uint32_t(seconds * 1000); cueAt <= end; cueAt += 100) cues.update(in, cueAt);
  };
  // Proves ALR-078.
  // A moment past a caution's limit, as a gust takes the nose there, is not told; 5 degrees past it is.
  attitude(0, -11, .5f);
  assert(!cues.low && !cues.text);
  attitude(0, 0);
  attitude(0, -16, 0);
  assert(cues.low && !strcmp(cues.text, "PITCH LOW"));
  attitude(0, 0);
  assert(!cues.low);
  attitude(61, -15);
  assert(cues.limit && cues.low && !strcmp(cues.text, "ROLL LEFT") && cues.level == PanelAlerts::Warning);
  attitude(59, 26);
  assert(cues.limit && cues.high);
  // Proves ALR-075.
  attitude(43, 0);
  assert(cues.bank && !cues.limit && !cues.high && !strcmp(cues.text, "BANK ANGLE"));
  attitude(41, 0);
  assert(!cues.bank && !cues.text && cues.level == PanelAlerts::None);
  attitude(NAN, NAN);
  assert(!cues.bank && !cues.high && !cues.low && !cues.text);

  // Proves part of SNS-056.
  Mount mount;
  Rotation pose = Rotation::aroundZ(.7f) * Rotation{.5f, 0, 0, .8660254f};
  mount.level(pose);
  Rotation corrected = pose * mount.correction();
  assert(mount.valid() && fabsf(corrected.x) < 1e-5f && fabsf(corrected.y) < 1e-5f);
  mount.edge = 1;
  Rotation front = pose * mount.correction();
  assert(fabsf(2 * atan2f(front.z, front.w) - (.7f + 1.5707963f)) < 1e-5f);

  // The alert table (alertSpecs, PanelAlerts.h) against the rules in docs/systems/alerting.md, the code that
  // raises the alerts, the phrases (tools/make_voice.py) and that page's own table.
  {
    auto source = [](const char* path) {
      std::string all;
      if (FILE* f = fopen(path, "rb")) {
        char buf[4096];
        for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;) all.append(buf, n);
        fclose(f);
      }
      assert(!all.empty());
      return all;
    };
    std::string page = source("docs/systems/alerting.md");
    // A cell of a row of the page's table, without the requirement marks and comments after its text.
    auto cell = [](const std::string& row, int index) {
      size_t from = 0;
      for (int i = 0; i <= index; i++) from = row.find('|', from) + 1;
      std::string text = row.substr(from, row.find('|', from) - from);
      for (const char* open : {"<sup>", "<!--"})
        for (size_t at; (at = text.find(open)) != std::string::npos;) {
          size_t close = text.find(*open == '<' && open[1] == 's' ? "</sup>" : "-->", at);
          assert(close != std::string::npos);
          text.erase(at, close + (open[1] == 's' ? 6 : 3) - at);
        }
      while (!text.empty() && text.back() == ' ') text.pop_back();
      return text.substr(text.find_first_not_of(' ') == std::string::npos ? 0 : text.find_first_not_of(' '));
    };
    size_t rowBefore = 0;
    for (const AlertSpec& a : alertSpecs) {
      // Proves ALR-004.
      // The banner: capitals, figures and few signs, short enough to take in at a glance, said once only
      // where it is in the table.
      size_t n = strlen(a.text);
      assert(n >= 3 && n <= 20 && alertSpec(a.text) == &a);
      for (const char* c = a.text; *c; c++)
        assert((*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr(" '/", *c));
      // Proves part of ALR-003.
      // The level follows from the kind: a warning acts, a caution warns, an advisory tells.
      using L = PanelAlerts::Level;
      assert(a.level == (a.kind == AlertSpec::Instruction || a.kind == AlertSpec::Urgent ? L::Warning
                         : a.kind == AlertSpec::Call                                     ? L::Advisory
                                                                                         : L::Caution));
      // Proves ALR-016.
      // Proves part of ALR-020.
      // Told once, a notice leaves a mark that lasts; an advisory is said once.
      assert(a.kind != AlertSpec::Notice || (a.once && a.after));
      assert(a.kind != AlertSpec::Call || a.once);
      // Proves ALR-054, ALR-055, ALR-070, ALR-076, ALR-079, ALR-084, ALR-089, ALR-097.
      // Proves ALR-153.
      // Proves ALR-011, ALR-030, ALR-032, ALR-178, ALR-034, ALR-036, ALR-038, ALR-040.
      // Proves ALR-042, ALR-044, ALR-169, ALR-170, ALR-050, ALR-052, ALR-057, ALR-059.
      // Proves ALR-062, ALR-064, ALR-067, ALR-073, ALR-082, ALR-087, ALR-091, ALR-093.
      // Proves ALR-095, ALR-099, ALR-103, ALR-104, ALR-105, ALR-106, ALR-107, ALR-108.
      // Proves ALR-109, ALR-110, ALR-112.
      // A phrase, between a fifth of a second and three; saying each word of the banner, its abbreviations
      // in full. A height is said as its number.
      const voice::Clip* clip = voice::find(a.text);
      assert(clip && clip->samples > voice::rate / 5 && clip->samples < voice::rate * 3);
      if (!strstr(a.text, " FT")) {
        std::string spoken = clip->spoken;
        for (char& c : spoken) c = char(tolower((unsigned char)c));
        std::string words = a.text;
        for (size_t at = 0; at <= words.size();) {
          size_t stop = words.find(' ', at);
          if (stop == std::string::npos) stop = words.size();
          std::string w = words.substr(at, stop - at);
          for (char& c : w) c = char(tolower((unsigned char)c));
          const char* full = w == "alt"   ? "altitude"
                             : w == "att" ? "attitude"
                             : w == "ias" ? "airspeed"
                             : w == "n/a" ? "not available"
                                          : w.c_str();
          if (spoken.find(full) == std::string::npos) printf("FAIL %s: \"%s\" is not said\n", a.text, full);
          assert(spoken.find(full) != std::string::npos);
          at = stop + 1;
        }
      }
      // Proves ALR-011, ALR-169, ALR-170, ALR-050, ALR-052, ALR-057, ALR-059, ALR-062.
      // Proves ALR-064, ALR-067, ALR-073, ALR-082, ALR-087, ALR-091, ALR-093, ALR-095.
      // Proves ALR-099, ALR-101, ALR-103, ALR-104, ALR-105, ALR-106, ALR-107, ALR-108.
      // Proves ALR-109, ALR-110, ALR-112.
      // Proves ALR-030, ALR-032, ALR-178, ALR-034, ALR-036, ALR-038, ALR-040.
      // Proves part of ALR-027.
      // Proves ALR-042, ALR-044.
      // Proves ALR-004.
      // The page has a row for it, and the rows are in the code's order, which is the order one alert is
      // chosen over another (PanelAlerts::rankOf).
      size_t at = page.find(std::string("| **") + a.text + "** |");
      assert(at != std::string::npos && at > rowBefore);
      rowBefore = at;
      std::string row = page.substr(at, page.find('\n', at) - at);
      // The row's Level is the level and the kind the code gives it, by name.
      const char* level = a.kind == AlertSpec::Instruction ? "Warning, instruction"
                          : a.kind == AlertSpec::Urgent    ? "Warning"
                          : a.kind == AlertSpec::Notice    ? "Caution, notice"
                          : a.kind == AlertSpec::Call      ? "Advisory"
                                                           : "Caution";
      if (cell(row, 1) != level) printf("FAIL %s: the page gives its level as %s\n", a.text, cell(row, 1).c_str());
      assert(cell(row, 1) == level);
      // The row's Said is the phrase as the voice says it, a height's number and a phrase said twice
      // included, and ", once" where the code says it once.
      std::string said = std::string("\"") + clip->spoken + "\"" + (a.once ? ", once" : "");
      if (!strcmp(a.text, "PULL UP")) {
        // One banner, the phrase of its cause (PanelAlerts::spoken): the row gives each, as the voice says it.
        for (const char* key : {"PULL UP", "TERRAIN PULL UP", "OBSTACLE PULL UP"}) {
          const voice::Clip* one = voice::find(key);
          std::string quoted = std::string("\"") + (one ? one->spoken : "") + "\"";
          if (!one || cell(row, 2).find(quoted) == std::string::npos)
            printf("FAIL PULL UP: the page does not give %s's phrase, %s\n", key, quoted.c_str());
          assert(one && cell(row, 2).find(quoted) != std::string::npos);
        }
        continue;
      }
      if (cell(row, 2) != said) printf("FAIL %s: the page gives it as said %s\n", a.text, cell(row, 2).c_str());
      assert(cell(row, 2) == said);
    }
    // Proves ALR-185.
    // The cautions from TAWS and the bank angle say their banner twice in the phrase, TERRAIN and OBSTACLE
    // after "Caution" (TSO-C151c Table 4-1). No other alert does: PULL UP, from TAWS too, is a warning, said
    // once in its phrase and repeated.
    int saidTwice = 0;
    for (const AlertSpec& a : alertSpecs) {
      std::string spoken = voice::find(a.text)->spoken, word = a.text;
      for (char& c : spoken) c = char(tolower((unsigned char)c));
      for (char& c : word) c = char(tolower((unsigned char)c));
      bool twice = false;
      for (const char* name : {"TERRAIN", "OBSTACLE", "TOO LOW", "SINK RATE", "DON'T SINK", "BANK ANGLE"})
        twice |= !strcmp(a.text, name);
      bool caution = !strcmp(a.text, "TERRAIN") || !strcmp(a.text, "OBSTACLE");
      std::string once = (caution ? "caution, " : "") + word + ".";
      if (twice && spoken != once + " " + once) printf("FAIL %s: said \"%s\"\n", a.text, spoken.c_str());
      if (twice) assert(spoken == once + " " + once);
      // Said twice: two sentences, the second the first again.
      size_t stop = spoken.find(". ");
      bool doubled = stop != std::string::npos && spoken.compare(stop + 2, stop, spoken, 0, stop) == 0;
      if (doubled != twice) printf("FAIL %s: said \"%s\"\n", a.text, spoken.c_str());
      assert(doubled == twice);
      saidTwice += twice;
    }
    assert(saidTwice == 6 && std::string(voice::find("PULL UP")->spoken) == "Pull up");
    // Proves ALR-004.
    // Every alert the code raises is in the table: each banner PanelAlerts::decide chooses, and each
    // approach callout.
    std::string alerts = source("firmware/panel/PanelAlerts.h");
    size_t from = alerts.find("void decide("), to = alerts.find("void updateLoad(");
    assert(from != std::string::npos && to > from);
    int raised = 0;
    for (size_t at = from; (at = alerts.find('"', at)) < to;) {
      size_t close = alerts.find('"', at + 1);
      std::string t = alerts.substr(at + 1, close - at - 1);
      at = close + 1;
      if (t == "%d FT") continue;  // The height calls: in the table each.
      if (!alertSpec(t.c_str())) printf("FAIL \"%s\" is raised and not in alertSpecs\n", t.c_str());
      assert(alertSpec(t.c_str()));
      raised++;
    }
    std::string approach = source("firmware/panel/ApproachScreen.h");
    for (size_t at = 0; (at = approach.find("call(\"", at)) != std::string::npos;) {
      size_t close = approach.find('"', at + 6);
      assert(alertSpec(approach.substr(at + 6, close - at - 6).c_str()));
      at = close;
      raised++;
    }
    assert(raised >= 30);
  }
  // Proves ALR-153.
  assert(!voice::find("NOT AN ALERT"));
  // The phrases a banner is said in that are not its own text (PanelAlerts::spoken): each has a clip, under
  // 3 s like the rest. And the clips are the ones the header's checksum was taken of, which the panel checks
  // itself against (the terrain alerting's self-test).
  for (const char* key : {"TERRAIN PULL UP", "OBSTACLE PULL UP"}) {
    const voice::Clip* clip = voice::find(key);
    assert(clip && clip->samples > voice::rate / 5 && clip->samples < voice::rate * 3);
    assert(!alertSpec(key));  // Never a banner.
  }
  assert(strstr(voice::find("TERRAIN")->spoken, "Caution, terrain") && strstr(voice::find("OBSTACLE")->spoken, "Caution, obstacle"));
  assert(strstr(voice::find("TERRAIN PULL UP")->spoken, "Terrain, terrain. Pull up, pull up."));
  assert(voice::intact() && checksum32("123456789", 9) == 0xCBF43926u);

  // What the speaker says about the alert on screen.
  {
    using L = PanelAlerts::Level;
    AlertVoice v;
    bool cut = false, playing = false;
    uint32_t t = 1000;
    auto step = [&](const char* text, L level) { return v.update(text, level, playing, t, cut); };
    // Proves ALR-015.
    // A caution is said once, not again while it plays, and again after ten seconds.
    const char* said = step("BANK ANGLE", L::Caution);
    assert(said && !strcmp(said, "BANK ANGLE") && !cut);
    playing = true;
    t += 500;
    assert(!step("BANK ANGLE", L::Caution));
    playing = false;
    t += 2000;
    assert(!step("BANK ANGLE", L::Caution));
    t = 1000 + 9999;
    assert(!step("BANK ANGLE", L::Caution));
    t = 1000 + 10000;
    assert(step("BANK ANGLE", L::Caution));
    // Proves ALR-014.
    // A warning cuts the caution off, and repeats 0.6 s after each phrase ends.
    // Proves ALR-012.
    playing = true;
    t += 300;
    said = step("ROLL LEFT", L::Warning);
    assert(said && !strcmp(said, "ROLL LEFT") && cut);
    t += 400;
    assert(!step("ROLL LEFT", L::Warning));
    playing = false;
    t += 100;
    assert(!step("ROLL LEFT", L::Warning));  // Ended now.
    t += 599;
    assert(!step("ROLL LEFT", L::Warning));
    t += 1;
    assert(step("ROLL LEFT", L::Warning) && !cut);
    // Proves ALR-151.
    // A caution after a warning that is still being said waits for it to finish.
    playing = true;
    t += 100;
    assert(!step("BANK ANGLE", L::Caution));
    t += 300;
    assert(!step("BANK ANGLE", L::Caution));
    playing = false;
    said = step("BANK ANGLE", L::Caution);
    assert(said && !strcmp(said, "BANK ANGLE") && !cut);
    // Proves ALR-015, ALR-166.
    // Cleared: nothing new. The same caution back within 5 s of being said is not said at once.
    t += 1000;
    assert(!step(nullptr, L::None));
    t += 1000;
    assert(!step("BANK ANGLE", L::Caution));
    // Proves ALR-015.
    // Back a moment under 5 s after it was said, a caution is not said at once, even with another said
    // between; at 5 s it is. Being put right, it is not said again at its 10 s.
    {
      AlertVoice again;
      bool cutIn = false;
      uint32_t at = 50000;
      auto hear = [&](const char* text, L level, bool easing = false) {
        return again.update(text, level, false, at, cutIn, easing);
      };
      assert(hear("AIRSPEED LOW", L::Caution));
      at += 1000;
      assert(!hear(nullptr, L::None));
      at += 1000;
      assert(hear("BANK ANGLE", L::Caution));
      at += 1000;
      assert(!hear(nullptr, L::None));
      at = 50000 + 4999;
      assert(!hear("AIRSPEED LOW", L::Caution));
      assert(!hear(nullptr, L::None));
      at = 50000 + 5000;
      assert(hear("AIRSPEED LOW", L::Caution));
      at += 10000;
      assert(!hear("AIRSPEED LOW", L::Caution, true));
      assert(hear("AIRSPEED LOW", L::Caution, false));
    }
    // Proves ALR-012, ALR-151.
    // Rolling into a spiral: a caution waits for the caution playing, then is said; a warning cuts in, and a
    // new warning cuts in on the one playing.
    t += 20000;
    assert(!step(nullptr, L::None));
    assert(step("PITCH LOW", L::Caution));
    playing = true;
    t += 100;
    assert(!step("BANK ANGLE", L::Caution) && !cut);
    t += 400;
    playing = false;
    said = step("BANK ANGLE", L::Caution);
    assert(said && !strcmp(said, "BANK ANGLE") && !cut);
    playing = true;
    t += 200;
    said = step("ROLL LEFT", L::Warning);
    assert(said && cut);
    t += 300;
    said = step("PULL UP", L::Warning);
    assert(said && !strcmp(said, "PULL UP") && cut);
    playing = false;
    // Proves ALR-105, ALR-106.
    // Height calls are said once each, and a new call takes over from the one before.
    t += 20000;
    assert(!step(nullptr, L::None));
    said = step("50 FT", L::Advisory);
    assert(said && !strcmp(said, "50 FT"));
    playing = true;
    t += 200;
    said = step("40 FT", L::Advisory);
    assert(said && cut);  // Same level: the new call takes over.
    playing = false;
    t += 3000;
    assert(!step("40 FT", L::Advisory));
    // Proves ALR-016, ALR-079.
    // ALTITUDE and GROUND CONTACT are said once.
    assert(step("ALTITUDE", L::Caution));
    t += 20000;
    assert(!step("ALTITUDE", L::Caution));
    // Proves ALR-030.
    assert(step("GROUND CONTACT", L::Warning));
    t += 5000;
    assert(!step("GROUND CONTACT", L::Warning));
    // Proves ALR-016.
    // Proves ALR-064.
    // Proves part of ALR-019.
    // A notice waits for the caution playing, the disagreements as GPS LOST does, and is not said again.
    t += 20000;
    assert(!step(nullptr, L::None));
    assert(step("SINK RATE", L::Caution));
    playing = true;
    t += 300;
    assert(!step("IAS DISAGREE", L::Caution) && !cut);
    t += 300;
    assert(!step("IAS DISAGREE", L::Caution));
    playing = false;
    said = step("IAS DISAGREE", L::Caution);
    assert(said && !strcmp(said, "IAS DISAGREE") && !cut);
    t += 20000;
    assert(!step("IAS DISAGREE", L::Caution));
  }
  for (unsigned i = 1; i < soundLevels; i++) assert(soundLevelGains[i] > soundLevelGains[i - 1]);
  assert(soundLevelGains[0] == 0 && soundLevelGains[soundLevels - 1] <= 1);

  // The panel's battery block: either byte order, told apart by the divider.
  {
    // 4.000 V cell, 2.878 V at the pin (100/139), 76 %, charging, red light.
    uint8_t little[11] = {0x3e, 0x0b, 0, 0, 0xa0, 0x0f, 0, 0, 76, 1, 1};
    uint8_t big[11] = {0, 0, 0x0b, 0x3e, 0, 0, 0x0f, 0xa0, 76, 1, 1};
    BoardPower b;
    uint32_t t = 1000;
    assert(b.state(t) == BoardPower::NoReading);
    b.take(little, t);
    assert(!b.bigEndian && b.cellMv == 4000 && b.pinMv == 2878 && b.percent == 76);
    assert(b.state(t) == BoardPower::Charging);
    BoardPower c;
    c.take(big, t);
    assert(c.bigEndian && c.cellMv == 4000 && c.pinMv == 2878);
    assert(b.state(t + BoardPower::staleMs) == BoardPower::NoReading);
    // On the cell, low: both status pins high, the light blinking.
    little[9] = 3;
    little[10] = 4;
    b.take(little, t += 2000);
    assert(b.state(t) == BoardPower::Charging);  // One poll is not enough to change the state.
    b.take(little, t += 2000);
    assert(b.state(t) == BoardPower::OnBattery && b.low());
    // Blocks read on the panel (2026-12-09). USB and no cell: still "charged", but the line floats
    // to 4.41 V. A charged LiPo in the socket: 4.30 V.
    const uint8_t empty[11] = {0x66, 0x0c, 0, 0, 0x3b, 0x11, 0, 0, 0x64, 2, 2};
    const uint8_t full[11] = {0x18, 0x0c, 0, 0, 0xcf, 0x10, 0, 0, 0x64, 2, 2};
    BoardPower n;
    n.take(empty, t += 2000);
    assert(n.cellMv == 4411 && n.state(t) == BoardPower::NoBattery);
    n.take(full, t += 2000);
    assert(n.cellMv == 4303 && n.state(t) == BoardPower::NoBattery);
    n.take(full, t += 2000);
    assert(n.state(t) == BoardPower::Charged);
    // Blocks read on the panel with no cell (2026-12-10): the line from 4.357 to 4.393 V, astride 4.37, and
    // one poll of the status pins reading "not charging". Each once said charged, or on battery, for a while.
    BoardPower f;
    auto block = [](uint16_t mv, uint8_t charger) {
      uint16_t pin = uint16_t(mv * 100 / 139);
      return std::array<uint8_t, 11>{uint8_t(pin), uint8_t(pin >> 8), 0, 0, uint8_t(mv), uint8_t(mv >> 8), 0, 0,
                                     0x64, charger, 2};
    };
    const uint16_t line[] = {4375, 4371, 4367, 4361, 4357, 4375, 4393, 4367, 4371, 4375, 4361, 4367};
    for (int i = 0; i < 12; i++) {
      f.take(block(line[i], i == 6 ? 3 : 2).data(), t += 2000);
      assert(f.state(t) == BoardPower::NoBattery);
    }
    // A cell put in: once it reads below 4.34 V on two polls, charged.
    f.take(block(4310, 2).data(), t += 2000);
    f.take(block(4310, 2).data(), t += 2000);
    assert(f.state(t) == BoardPower::Charged);
    // A gap in the readings: the next block is taken at once.
    f.take(block(4000, 1).data(), t += BoardPower::staleMs);
    assert(f.state(t) == BoardPower::Charging);
  }
}
