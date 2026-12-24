// MK1-B's bring-up firmware (firmware/pod-mk1b): what it takes each part's answer to mean. The checksums are
// Sensirion's and TE's; a part that is not wired must never read as found, and one whose reply was spoiled on
// the bus must not either.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "../firmware/pod-mk1b/PodBoard.h"
#include "../firmware/pod-mk1b/PodIds.h"
#include "../firmware/libraries/PodLink/src/PodAir.h"
#include "../firmware/libraries/PodLink/src/PodAttitude.h"
#include "../firmware/pod-mk1b/PodMotion.h"

namespace {
// A pretend part: 256 registers, and for the ICM-45686 those behind its 16-bit address. What the drivers write is
// kept as the makers' drivers say it is; it says nothing of the real parts.
struct FakePart {
  uint8_t reg[256] = {}, inner[65536] = {};
  bool imu = true, there = true, deaf = false;
  uint16_t at = 0;
  void read(uint8_t r, uint8_t* out, size_t n) {
    for (size_t i = 0; i < n; i++) out[i] = !there ? 0xff : imu && r == 0x7e ? inner[at] : reg[uint8_t(r + i)];
  }
  void write(uint8_t r, const uint8_t* in, size_t n) {
    if (!there || deaf) return;
    if (imu && r == 0x7c) {
      at = uint16_t(in[0] << 8 | in[1]);
      if (n > 2) inner[at] = in[2];
      return;
    }
    if (imu && r == 0x7f && (in[0] & 2)) {
      for (int i = 0; i < 0x72; i++) reg[i] = 0;
      return;
    }
    for (size_t i = 0; i < n; i++) reg[uint8_t(r + i)] = in[i];
  }
  void waitUs(uint32_t) {}
  void put(uint8_t r, int16_t v, bool highFirst) {
    reg[r] = uint8_t(highFirst ? v >> 8 : v), reg[r + 1] = uint8_t(highFirst ? v : v >> 8);
  }
};
bool near(float a, float b, float by) { return fabsf(a - b) <= by; }

// An aircraft flown by its bank and pitch in a coordinated turn, and what a gyro and an accelerometer in it read.
struct Flown {
  PodAttitudeFilter filter;
  float bank = 0, pitch = 0, speed = 55, dBank = 0;  // Radians, m/s.
  float bias[3] = {0, 0, 0};
  int n = 0;
  float worst = 0;
  void fly(float seconds, float toBankDeg, bool aided, float faultX = 0, float along = 0) {
    constexpr float dt = .005f, g = PodAttitudeFilter::g;
    float to = toBankDeg / PodAttitudeFilter::degrees;
    for (float t = 0; t < seconds; t += dt, n++) {
      dBank = fmaxf(-.35f, fminf(.35f, (to - bank) * 2));
      bank += dBank * dt;
      speed += along * dt;
      float turn = g * tanf(bank) / speed;  // To the right.
      float w[3] = {dBank, -turn * sinf(bank), -turn * cosf(bank)};
      // Up in the pod's axes, and the turn's own push, which leaves the force straight through the floor.
      float f[3] = {along, 0, g / cosf(bank)};
      float shake = .02f * ((n * 7919) % 13 - 6);
      for (int i = 0; i < 3; i++) w[i] += bias[i] + shake * .01f, f[i] += shake;
      w[0] += faultX;
      filter.update(w, f, aided ? speed : NAN, dt);
      if (!filter.aligning()) worst = fmaxf(worst, fabsf(filter.bankDeg() - bank * PodAttitudeFilter::degrees));
    }
  }
};
}  // namespace

int main() {
  // The one-boost harness uses GPIO4 for the battery switch. GPIO17 no longer controls laser power.
  static_assert(board::laserEnable == 4 && board::laserShot == 21);
  static_assert(board::laserTx == 15 && board::laserRx == 16 && board::watchdogKick == 2);
  static_assert(board::usbSense == 5 && board::cellSense == 6);
  using namespace podids;
  // Sensirion's CRC-8, by the example in the SHT4x datasheet (4.4).
  const uint8_t beef[] = {0xbe, 0xef};
  assert(sensirionCrc(beef, 2) == 0x92);
  // A reply of two words with their CRCs reads; one byte spoiled does not.
  uint8_t reply[6] = {0xbe, 0xef, 0x92, 0x12, 0x34, 0};
  reply[5] = sensirionCrc(reply + 3, 2);
  uint16_t words[2];
  assert(sensirionWords(reply, 2, words) && words[0] == 0xbeef && words[1] == 0x1234);
  reply[4] ^= 0x01;
  assert(!sensirionWords(reply, 2, words));
  // An empty bus reads all ones, whose CRC is not 0xFF: never a serial number.
  const uint8_t ones[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
  assert(!sensirionWords(ones, 2, words));

  // The identities: the SDP33 by its product number whatever its revision byte; not the SDP31 or SDP32.
  assert(sdp33Is(0x03010384) && sdp33Is(0x03010301) && !sdp33Is(0x03010184) && !sdp33Is(0x03010284));
  assert(inaIs(0x5449, 0x2281) && inaIs(0x5449, 0x2280) && !inaIs(0x5449, 0x2271) && !inaIs(0xffff, 0x2281));
  assert(bmpIs(0x51) && bmpIs(0x50) && !bmpIs(0x60) && !bmpIs(0xff));

  // The MS5525DSO's PROM: a PROM whose last word carries its CRC is good, one with any bit changed is not,
  // and an empty bus (all ones, or all zeros) never is. No PROM from the part itself is to hand yet: the CRC
  // is the routine TE gives for the MS5611 and PX4 uses for this part, to be confirmed on the real one.
  uint16_t prom[8] = {0x0000, 0x8a2b, 0x7c11, 0x4f03, 0x3b9a, 0x6e21, 0x1d45, 0x5a30};
  prom[7] = uint16_t((prom[7] & 0xfff0) | msPromCrc(prom));
  assert(msPromGood(prom));
  for (int word = 1; word < 8; word++)
    for (int bit = 0; bit < 16; bit++) {
      if (word == 7 && bit < 8) continue;  // The CRC's own byte: its low bits are what is checked against.
      uint16_t spoiled[8];
      memcpy(spoiled, prom, sizeof(prom));
      spoiled[word] ^= uint16_t(1 << bit);
      assert(!msPromGood(spoiled));
    }
  uint16_t empty[8], zeros[8] = {};
  for (uint16_t& w : empty) w = 0xffff;
  assert(!msPromGood(empty) && !msPromGood(zeros));
  // Proves SNS-176.
  // MK1-B's two airspeed sensors into the one pressure the pod answers with (PodAir.h). Readings ten a second;
  // the first's vary by its noise, here a pascal either way.
  {
    auto wobble = [](int i) { return (i % 3 - 1) * 1.f; };
    // Agreeing in the second's range: the first's. Out of it (over 1,450 Pa): the first's alone.
    AirspeedPair p;
    uint32_t now = 0;
    float out = NAN;
    for (int i = 0; i < 50; i++, now += 100) out = p.update(now, 1000 + wobble(i), 1000);
    assert(p.state == AirspeedPair::Both && fabsf(out - 1000) < 2);
    for (int i = 0; i < 50; i++, now += 100) out = p.update(now, 1620 + wobble(i), 1500);
    assert(p.state == AirspeedPair::FirstAlone && fabsf(out - 1620) < 2);
    // The first silent: the second's in its range, nothing out of it.
    for (int i = 0; i < 10; i++, now += 100) out = p.update(now, NAN, 1500);
    assert(p.state == AirspeedPair::None && !std::isfinite(out));
    for (int i = 0; i < 10; i++, now += 100) out = p.update(now, NAN, 1100);
    assert(p.state == AirspeedPair::SecondAlone && out == 1100);
    // The second silent: the first's alone.
    for (int i = 0; i < 10; i++, now += 100) out = p.update(now, 1100 + wobble(i), NAN);
    assert(p.state == AirspeedPair::FirstAlone && fabsf(out - 1100) < 2);
    // Neither: nothing.
    out = p.update(now, NAN, NAN);
    assert(p.state == AirspeedPair::None && !std::isfinite(out));

    // Apart by a quarter in range: neither after 2 s, and not before. Held out of the second's range, and
    // until they have agreed for 5 s.
    AirspeedPair apart;
    now = 0;
    for (int i = 0; i < 15; i++, now += 100) out = apart.update(now, 1100 + wobble(i), 825);
    assert(apart.state == AirspeedPair::Both && std::isfinite(out));
    for (int i = 0; i < 15; i++, now += 100) out = apart.update(now, 1100 + wobble(i), 825);
    assert(apart.state == AirspeedPair::Apart && !std::isfinite(out));
    for (int i = 0; i < 30; i++, now += 100) out = apart.update(now, 1700 + wobble(i), 1500);
    assert(apart.state == AirspeedPair::Apart && !std::isfinite(out));
    for (int i = 0; i < 40; i++, now += 100) out = apart.update(now, 1100 + wobble(i), 1100);
    assert(apart.state == AirspeedPair::Apart);
    for (int i = 0; i < 20; i++, now += 100) out = apart.update(now, 1100 + wobble(i), 1100);
    assert(apart.state == AirspeedPair::Both && fabsf(out - 1100) < 2);
    // Apart, and the second misses a reading: still neither. Silent for 5 s: the first's alone.
    for (int i = 0; i < 30; i++, now += 100) out = apart.update(now, 1100 + wobble(i), 825);
    assert(apart.state == AirspeedPair::Apart);
    out = apart.update(now += 100, 1100, NAN);
    assert(apart.state == AirspeedPair::Apart && !std::isfinite(out));
    for (int i = 0; i < 10; i++, now += 100) out = apart.update(now, 1100 + wobble(i), 825);
    assert(apart.state == AirspeedPair::Apart && !std::isfinite(out));
    for (int i = 0; i < 49; i++, now += 100) out = apart.update(now, 1100 + wobble(i), NAN);
    assert(apart.state == AirspeedPair::Apart);
    for (int i = 0; i < 3; i++, now += 100) out = apart.update(now, 1100 + wobble(i), NAN);
    assert(apart.state == AirspeedPair::FirstAlone && fabsf(out - 1100) < 2);
    // A gust's worth, 8 % and 30 Pa: not apart.
    AirspeedPair close;
    now = 0;
    for (int i = 0; i < 100; i++, now += 100) out = close.update(now, 1100 + wobble(i), 1000);
    assert(close.state == AirspeedPair::Both);

    // The first repeating one reading for 5 s is not measuring: the second's in range, nothing out of it,
    // and the first's again as soon as it moves.
    AirspeedPair stuck;
    now = 0;
    for (int i = 0; i < 49; i++, now += 100) out = stuck.update(now, 1620, 1500);
    assert(stuck.state == AirspeedPair::FirstAlone);
    for (int i = 0; i < 5; i++, now += 100) out = stuck.update(now, 1620, 1500);
    assert(stuck.state == AirspeedPair::None && !std::isfinite(out));
    for (int i = 0; i < 5; i++, now += 100) out = stuck.update(now, 1620, 1140);
    assert(stuck.state == AirspeedPair::SecondAlone && out == 1140);
    out = stuck.update(now, 1141, 1140);
    assert(stuck.state == AirspeedPair::Both);

    // The first's zero 100 Pa out, at rest: found against the second within two minutes, and the answer is
    // nothing moving (2 Pa is 3 kt; the tape comes alive at 20). Without the second it reads 25 kt at rest.
    AirspeedPair zero;
    now = 0;
    for (int i = 0; i < 1200; i++, now += 100) out = zero.update(now, 100 + wobble(i), 0);
    assert(zero.state == AirspeedPair::Both && fabsf(zero.zero - 100) < 2 && fabsf(out) < 3);
    // Never learned in flight, where the two differ by their scales and not their zeros.
    float kept = zero.zero;
    for (int i = 0; i < 600; i++, now += 100) zero.update(now, 1100 + wobble(i), 1040);
    assert(zero.zero == kept);
    // No more than 150 Pa is taken for a zero: past it the two are apart.
    AirspeedPair far;
    now = 0;
    for (int i = 0; i < 1200; i++, now += 100) out = far.update(now, 400 + wobble(i), 0);
    assert(far.zero == AirspeedPair::zeroLimitPa && far.state == AirspeedPair::Apart && !std::isfinite(out));
  }

  // Proves SNS-177.
  // MK1-B's laser switch by its cell (PodAir.h): on from 3.6 V, off under 3.5 V, off with no voltage read and
  // off on USB; the computer runs down to 3.3 V.
  {
    CellGuard g;
    assert(!g.update(3.55f, false));  // Not on until 3.6 V.
    assert(g.update(3.9f, false) && g.update(3.55f, false));
    assert(!g.update(3.49f, false) && !g.update(3.55f, false) && g.update(3.6f, false));
    assert(!g.update(NAN, false) && g.update(3.9f, false) && !g.update(3.9f, true));
    assert(CellGuard::runs(3.3f) && !CellGuard::runs(3.29f));
    // Low, and said so, before the laser goes: under 3.6 V until back over 3.7 V; never on USB; and with no
    // voltage read it stays as it was.
    CellGuard low;
    low.update(3.9f, false);
    assert(!low.low);
    // Ten readings running under 3.6 V: nine, or nine and a sag's end, are not it.
    for (int i = 0; i < 9; i++) low.update(3.59f, false);
    assert(!low.low);
    low.update(3.62f, false);
    for (int i = 0; i < 9; i++) low.update(3.59f, false);
    assert(!low.low);
    low.update(3.59f, false);
    assert(low.low && low.laser);  // Told while the laser is still on.
    low.update(3.69f, false);
    assert(low.low);  // Until 3.7 V.
    low.update(NAN, false);
    assert(low.low);
    low.update(3.7f, false);
    assert(!low.low);
    for (int i = 0; i < 20; i++) low.update(3.4f, true);
    assert(!low.low);
  }
  // Proves SNS-191.
  // The gyro and accelerometer as they are set up and read, in either byte order; not there, not taking what it is
  // told, stopped, or restarted under it, there is no reading.
  for (bool highFirst : {false, true}) {
    static FakePart part;
    part = FakePart{};
    part.reg[0x72] = 0xe9;
    part.inner[0xa267] = highFirst ? 2 : 0, part.inner[0xa4ac] = 0x50, part.inner[0xa583] = 0xf8;
    motion::Imu imu;
    assert(imu.silent(0) && imu.begin(part) && imu.up);
    assert(part.reg[0x10] == 0x0f && part.reg[0x1b] == 0x17 && part.reg[0x1c] == 0x27);
    assert(part.inner[0xa4ac] == 0x52 && part.inner[0xa583] == 0xfa);  // The rest of each register left as it was.
    assert(!imu.read(part, 1000));                                     // All zeros: nothing measured yet.
    const int16_t raw[6] = {-2048, 1024, 2048, 3277, -3277, 16384};
    for (int i = 0; i < 6; i++) part.put(uint8_t(2 * i), raw[i], highFirst);
    assert(imu.read(part, 2000));
    assert(near(imu.force[0], -9.807f, .01f) && near(imu.force[1], 4.903f, .01f) && near(imu.force[2], 9.807f, .01f));
    assert(near(imu.rate[0] * 57.296f, 100, .1f) && near(imu.rate[1] * 57.296f, -100, .1f) && near(imu.rate[2] * 57.296f, 500, .1f));
    assert(!imu.read(part, 4000) && !imu.silent(90000) && imu.silent(103000));  // The same bytes again: not a reading.
    part.put(0, -32768, highFirst);
    assert(!imu.read(part, 104000));  // Its mark for no reading.
    assert(imu.asSet(part));
    part.reg[0x10] = 0;  // It lost its power for a moment.
    assert(!imu.asSet(part));
    part.there = false;
    assert(!imu.read(part, 105000) && !imu.begin(part) && !imu.up);
    part.there = true, part.deaf = true;
    assert(!imu.begin(part));
  }
  {
    static FakePart part;
    part = FakePart{};
    part.imu = false;
    motion::Magnetometer mag;
    assert(mag.silent(0) && mag.begin(part));
    assert(part.reg[1] == 0x71 && part.reg[0x0b] == 0x95 && part.reg[5] == 0 && part.reg[6] == 200 && part.reg[10] == 200);
    assert(!mag.read(part, 1000));  // Nothing ready.
    const int32_t raw[3] = {1500, -1500, -3750};
    for (int i = 0; i < 3; i++)
      for (int k = 0; k < 3; k++) part.reg[0x24 + 3 * i + k] = uint8_t(raw[i] >> (16 - 8 * k));
    part.reg[0x34] = 0x80;
    assert(mag.read(part, 2000) && near(mag.field[0], 20, .01f) && near(mag.field[1], -20, .01f) && near(mag.field[2], -50, .01f));
    assert(!mag.silent(200000) && mag.silent(203000));
    for (int i = 0; i < 9; i++) part.reg[0x24 + i] = 0;
    assert(!mag.read(part, 204000));  // No field at all is not a field.
    part.there = false;
    assert(!mag.read(part, 205000) && !mag.begin(part));
  }
  // The boards' axes are a turn and never a mirror image, and are not marked as checked before a bench has.
  {
    motion::Axes a{{-2, 1, 3}};
    float in[3] = {1, 2, 3}, out[3];
    a.turn(in, out);
    assert(a.proper() && out[0] == -2 && out[1] == 1 && out[2] == 3);
    assert(!(motion::Axes{{1, -2, 3}}.proper()) && !(motion::Axes{{1, 1, 3}}.proper()) && !(motion::Axes{{0, 2, 3}}.proper()));
    assert((motion::Axes{{board::imuAxes[0], board::imuAxes[1], board::imuAxes[2]}}.proper()));
    assert((motion::Axes{{board::magAxes[0], board::magAxes[1], board::magAxes[2]}}.proper()));
  }

  // Proves SNS-192.
  // The pod's attitude, in steady turns both ways with its airspeed, a minute in each; without one, a minute's
  // turn on the gyro alone; and a take-off's push, which is not a climb.
  {
    Flown a;
    a.bias[0] = .004f, a.bias[1] = -.003f;
    a.fly(20, 0, true);
    for (float bank : {25.f, -25.f, 45.f, -45.f, 0.f}) a.fly(60, bank, true);
    assert(a.worst < 2.5f && !a.filter.beyond() && a.filter.aided());
    assert(near(a.filter.bias[0], .004f, .001f) && near(a.filter.bias[1], -.003f, .0015f));
    Flown alone;
    alone.fly(30, 0, false);
    alone.fly(60, 25, false);
    alone.fly(20, 0, false);
    assert(alone.worst < 3 && !alone.filter.beyond() && !alone.filter.aided());
    Flown push;
    push.speed = 1;
    push.fly(20, 0, false);
    // 0.2 g along the runway for 20 s: no airspeed under 20 kt, and then one that takes the push out.
    for (int i = 0; i < 20; i++) {
      push.fly(1, 0, true, 0, 2.f);
      assert(fabsf(push.filter.pitchDeg()) < 1.5f);
    }
    // With no airspeed at all, as MK1-B is until its airspeed is read, up to 5 degrees nose up by the end of it, and
    // gone within 20 s of the push.
    Flown none;
    none.speed = 1;
    none.fly(20, 0, false);
    none.fly(20, 0, false, 0, 2.f);
    assert(fabsf(none.filter.pitchDeg()) < 5);
    none.fly(20, 0, false);
    assert(fabsf(none.filter.pitchDeg()) < .5f);
  }
  // A roll rate that is not there, 4 degrees a second: found to be more than can be corrected, and not sent as good.
  // A sensor that repeats itself has no attitude, and has one again once it measures.
  {
    Flown bad;
    bad.fly(20, 0, true);
    bad.fly(20, 0, true, .07f);
    assert(bad.filter.beyond());
    const float none[3] = {0, 0, 0};
    PodLink::AttitudeFrame f = podAttitudeFrame(bad.filter, true, none, none, nullptr, 1, 7, 100);
    assert(!(f.flags & PodLink::AttitudeGood) && (f.flags & PodLink::GyroBeyond));
    Flown stuck;
    stuck.fly(10, 0, true);
    const float w[3] = {.01f, 0, 0}, up[3] = {0, 0, 9.8f};
    for (int i = 0; i < 150; i++) stuck.filter.update(w, up, 55, .005f);
    assert(!stuck.filter.ready);
    stuck.fly(5, 0, true);
    assert(stuck.filter.ready && !stuck.filter.aligning());
  }
  // The bias learned at rest, about the vertical too, kept through a restart of the filter.
  {
    PodAttitudeFilter p;
    const float drift[3] = {.002f, -.001f, .005f}, up[3] = {.1f, .05f, 9.8f};
    for (int i = 0; i < 6000; i++) {
      float w[3], f[3], n = .0005f * ((i * 7919) % 13 - 6);
      for (int k = 0; k < 3; k++) w[k] = drift[k] + n, f[k] = up[k] + n;
      p.update(w, f, NAN, .005f);
    }
    assert(p.rested);
    p.reset();
    for (int k = 0; k < 3; k++) assert(near(p.bias[k], drift[k], .0003f));
  }

  // Proves SNS-193.
  // The frame it goes in: read back as sent, and refused with any one bit of it changed, or of another version.
  {
    Flown a;
    a.fly(20, 20, true);
    const float rate[3] = {.1f, -.2f, .3f}, force[3] = {.5f, -.25f, 9.8f}, field[3] = {18.5f, -3.2f, -45.1f};
    PodLink::AttitudeFrame f = podAttitudeFrame(a.filter, true, rate, force, field, 12, 99, 5000);
    assert(PodLink::valid(f) && f.sequence == 12 && f.boot == 99 && f.sampleMs == 5000);
    assert(f.flags == (PodLink::AttitudeGood | PodLink::AirspeedAided | PodLink::FieldGood));
    assert(near(f.field[2] * .01f, -45.1f, .01f) && near(f.force[2] * .005f, 9.8f, .01f) && near(f.pose[3] / 32767.f, a.filter.q[3], 1e-4f));
    for (unsigned bit = 0; bit < sizeof(f) * 8; bit++) {
      PodLink::AttitudeFrame spoiled = f;
      reinterpret_cast<uint8_t*>(&spoiled)[bit / 8] ^= uint8_t(1 << bit % 8);
      assert(!PodLink::valid(spoiled));
    }
    PodLink::AttitudeFrame old = f;
    PodLink::seal(old);
    old.version = PodLink::version - 1, old.check = PodLink::attitudeCheck(old);
    assert(!PodLink::valid(old));
    // A gyro that does not answer: no attitude in it, and the field still there.
    f = podAttitudeFrame(a.filter, false, rate, force, field, 13, 99, 5020);
    assert(PodLink::valid(f) && f.flags == PodLink::FieldGood + PodLink::AirspeedAided);
  }
  printf("MK1-B pod: checksums and identities, its airspeed pair and cell guard, its motion drivers on a pretend part, its attitude and its link frame checked.\n");
  return 0;
}
