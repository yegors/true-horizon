#pragma once
// Signing for the phone link (docs/systems/phone-link.md): SHA-256 and HMAC-SHA-256, as FIPS 180-4
// and RFC 2104 give them. A command from the phone carries the first 8 bytes of the HMAC of the
// whole message under the pairing secret, so only a phone that scanned this panel's code can
// command it. What the panel sends is signed the same way under a key of the session's own, at
// the foot of this file, so only this panel can tell that phone what to show. Written out here, with no library, so the panel, the desktop checks and the app's
// simulated panel all sign with the same few lines. tests/PhoneLinkChecks.cpp holds it to the
// published test vectors.
#include <stdint.h>
#include <string.h>

namespace phonesign {
struct Sha256 {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint8_t block[64];
  uint64_t bytes = 0;

  static uint32_t rotr(uint32_t v, int n) { return v >> n | v << (32 - n); }
  void compress() {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
        0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
        0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
        0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
        0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
      w[i] = uint32_t(block[4 * i]) << 24 | uint32_t(block[4 * i + 1]) << 16 | uint32_t(block[4 * i + 2]) << 8 | block[4 * i + 3];
    for (int i = 16; i < 64; i++) {
      uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
      uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
      uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      hh = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
  }
  void add(const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; i++) {
      block[bytes++ & 63] = p[i];
      if (!(bytes & 63)) compress();
    }
  }
  void finish(uint8_t out[32]) {
    uint64_t bits = bytes * 8;
    uint8_t one = 0x80, zero = 0;
    add(&one, 1);
    while ((bytes & 63) != 56) add(&zero, 1);
    uint8_t length[8];
    for (int i = 0; i < 8; i++) length[i] = uint8_t(bits >> (56 - 8 * i));
    add(length, 8);
    for (int i = 0; i < 8; i++)
      for (int j = 0; j < 4; j++) out[4 * i + j] = uint8_t(h[i] >> (24 - 8 * j));
  }
};

// CRC-32 as zip and Ethernet have it (reflected, polynomial 0xEDB88320): the check on each piece of
// a file sent to the phone. `crc` is the result so far, 0 at the start.
inline uint32_t crc32(const void* data, size_t n, uint32_t crc = 0) {
  static const uint32_t nibble[16] = {0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
                                      0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
  const uint8_t* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  for (size_t i = 0; i < n; i++) {
    crc ^= p[i];
    crc = nibble[crc & 15] ^ (crc >> 4);
    crc = nibble[crc & 15] ^ (crc >> 4);
  }
  return ~crc;
}

constexpr size_t keyBytes = 16, macBytes = 8;

inline void hmac(const uint8_t* key, size_t keyLength, const void* data, size_t n, uint8_t out[32]) {
  uint8_t pad[64] = {};
  memcpy(pad, key, keyLength <= 64 ? keyLength : 64);  // Keys here are 16 bytes: never hashed down.
  for (uint8_t& b : pad) b ^= 0x36;
  uint8_t inner[32];
  Sha256 first;
  first.add(pad, 64);
  first.add(data, n);
  first.finish(inner);
  for (uint8_t& b : pad) b ^= 0x36 ^ 0x5c;
  Sha256 second;
  second.add(pad, 64);
  second.add(inner, 32);
  second.finish(out);
}
// The signature a message carries: the HMAC of every byte before it.
inline void sign(const uint8_t key[keyBytes], const void* message, size_t n, uint8_t mac[macBytes]) {
  uint8_t full[32];
  hmac(key, keyBytes, message, n, full);
  memcpy(mac, full, macBytes);
}
// Compared without stopping at the first difference, so the time taken says nothing of where it is.
inline bool signedBy(const uint8_t key[keyBytes], const void* message, size_t n, const uint8_t mac[macBytes]) {
  uint8_t want[macBytes];
  sign(key, message, n, want);
  uint8_t differ = 0;
  for (size_t i = 0; i < macBytes; i++) differ |= want[i] ^ mac[i];
  return differ == 0;
}

// ---- The stream's key -------------------------------------------------------------------------
// What the panel sends is signed too, 50 Flight messages a second among it, under a key of the
// session's own: the HMAC, under the pairing secret, of "THS1" and the session's number (little-
// endian). A message signed in one session is then not signed in any other, with no byte of the
// session in it. The key is all 32 bytes of that HMAC.
constexpr size_t streamKeyBytes = 32;
inline void streamKey(const uint8_t secret[keyBytes], uint32_t session, uint8_t out[streamKeyBytes]) {
  uint8_t text[8] = {'T', 'H', 'S', '1', uint8_t(session), uint8_t(session >> 8), uint8_t(session >> 16), uint8_t(session >> 24)};
  hmac(secret, keyBytes, text, sizeof(text), out);
}
// A key made ready to sign many messages. HMAC begins each of its two hashes with a block made of
// the key alone. Those two blocks are hashed here, once, so a message costs its own bytes and one
// block more: seven blocks for a Flight message in place of nine. The result is the same HMAC.
struct Keyed {
  Sha256 inner, outer;
  void set(const uint8_t* key, size_t keyLength) {
    uint8_t pad[64] = {};
    memcpy(pad, key, keyLength <= 64 ? keyLength : 64);
    for (uint8_t& b : pad) b ^= 0x36;
    inner = Sha256();
    inner.add(pad, 64);
    for (uint8_t& b : pad) b ^= 0x36 ^ 0x5c;
    outer = Sha256();
    outer.add(pad, 64);
  }
  void hmac(const void* data, size_t n, uint8_t out[32]) const {
    uint8_t digest[32];
    Sha256 first = inner;
    first.add(data, n);
    first.finish(digest);
    Sha256 second = outer;
    second.add(digest, 32);
    second.finish(out);
  }
  // The tag a message of the stream ends with: the first 8 bytes of the HMAC of every byte before it.
  void sign(const void* message, size_t n, uint8_t mac[macBytes]) const {
    uint8_t full[32];
    hmac(message, n, full);
    memcpy(mac, full, macBytes);
  }
  bool signedBy(const void* message, size_t n, const uint8_t mac[macBytes]) const {
    uint8_t want[macBytes];
    sign(message, n, want);
    uint8_t differ = 0;
    for (size_t i = 0; i < macBytes; i++) differ |= want[i] ^ mac[i];
    return differ == 0;
  }
};
}  // namespace phonesign
