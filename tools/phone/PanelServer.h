#pragma once
// The simulated panel on a UDP socket: what PhoneRadio.cpp does on the panel, for the replay tool.
// A phone that says a signed hello is streamed to, at its address.
//
// It listens on this computer alone unless told another address. The simulated panel's pairing is
// the same in every copy of this repository, so anything it is given to serve (an approach pack,
// an airspace store) would otherwise be there for any computer on the network to fetch.
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "SimPanel.h"

namespace panelserver {
inline int fd = -1;
inline sockaddr_in phone{};
inline bool adopted = false;
inline uint8_t in[1500], out[1500];

// Faults, for trying what the phone does about them (replay's --drop and --corrupt). Off unless set.
inline int dropPercent = 0;   // Of every hundred datagrams, in or out, about this many are lost.
inline int corruptEvery = 0;  // Every nth piece of a pack or of the ground leaves with one bit changed.
inline uint32_t dropped = 0, corrupted = 0, pieces = 0;
inline uint32_t dice = 2463534242u;
inline bool lost() {
  if (dropPercent <= 0) return false;
  dice ^= dice << 13, dice ^= dice >> 17, dice ^= dice << 5;
  if (int(dice % 100) >= dropPercent) return false;
  dropped++;
  return true;
}

// Opens the panel's port on one of this computer's addresses: "127.0.0.1" is reachable only from
// this machine (the replay tool unless told otherwise), "0.0.0.0" is every network it is on.
inline bool open(uint16_t port, const char* address = "127.0.0.1") {
  sockaddr_in me{};
  me.sin_family = AF_INET;
  me.sin_port = htons(port);
  if (inet_pton(AF_INET, address, &me.sin_addr) != 1) return false;
  fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return false;
  int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  if (bind(fd, reinterpret_cast<sockaddr*>(&me), sizeof(me)) < 0 || fcntl(fd, F_SETFL, O_NONBLOCK) < 0) {
    ::close(fd);
    fd = -1;
    return false;
  }
  adopted = false;
  return true;
}
inline void close() {
  if (fd >= 0) ::close(fd);
  fd = -1;
  adopted = false;
}
// Everything waiting is taken in and answered; everything due is sent.
inline void pump(uint32_t now) {
  if (fd < 0) return;
  for (;;) {
    sockaddr_in from{};
    socklen_t length = sizeof(from);
    ssize_t n = recvfrom(fd, in, sizeof(in), 0, reinterpret_cast<sockaddr*>(&from), &length);
    if (n <= 0) break;
    if (lost()) continue;
    bool adopt = false;
    bool fromPhone = adopted && from.sin_addr.s_addr == phone.sin_addr.s_addr && from.sin_port == phone.sin_port;
    size_t reply = phonelink::receive(in, size_t(n), now, out, sizeof(out), adopt, fromPhone);
    if (adopt) {
      phone = from;
      adopted = true;
    }
    if (reply && !lost()) sendto(fd, out, reply, 0, reinterpret_cast<sockaddr*>(&from), length);
  }
  if (!adopted) return;
  for (size_t n; (n = phonelink::next(out, sizeof(out), now));) {
    bool piece = (n == sizeof(phonewire::Chunk) && out[3] == phonewire::Type::Chunk) ||
                 (n == sizeof(phonewire::GroundPiece) && out[3] == phonewire::Type::GroundPiece);
    if (piece && corruptEvery > 0 && ++pieces % uint32_t(corruptEvery) == 0) {
      // In its data, after its CRC was worked out: near the end of a pack's piece, as it always
      // was, and at the start of a piece of ground, which is often short (the last of a chunk).
      out[out[3] == phonewire::Type::Chunk ? n - 7 : n - 1024 + 3] ^= 0x10;
      corrupted++;
    }
    if (!lost()) sendto(fd, out, n, 0, reinterpret_cast<sockaddr*>(&phone), sizeof(phone));
  }
}
}  // namespace panelserver
