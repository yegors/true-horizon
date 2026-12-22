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
  printf("MK1-B pod probes: checksums and identities checked. Its airspeed pair and its cell guard checked.\n");
  return 0;
}
