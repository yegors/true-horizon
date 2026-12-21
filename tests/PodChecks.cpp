// MK1-B's bring-up firmware (firmware/pod-mk1b): what it takes each part's answer to mean. The checksums are
// Sensirion's and TE's; a part that is not wired must never read as found, and one whose reply was spoiled on
// the bus must not either.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../firmware/pod-mk1b/PodBoard.h"
#include "../firmware/pod-mk1b/PodIds.h"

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
  printf("MK1-B pod probes: checksums and identities checked.\n");
  return 0;
}
