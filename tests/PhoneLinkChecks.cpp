// The phone link, checked on the desktop: the signing against its published vectors, the stream
// against what the panel's own screens read and every datagram of it against the signature the app
// holds it to, the commands against what they must and must not do,
// and the example packets in tests/data/phone, which the app's own checks read too
// (app/android: WireTest). Run by tests/run.sh and tests/run.ps1:
//
//   PhoneLinkChecks tests/data/phone            check
//   PhoneLinkChecks tests/data/phone --write    write the example packets again, after a change
//                                               to tools/phonelink.py
#include <Arduino.h>
#include <Preferences.h>
#include <assert.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#define PHONELINK_BUILD "Dec  9 2026 12:00:00"
#include "../tools/phone/SimPanel.h"

using namespace phonewire;
namespace sign = phonesign;

static std::string folder;
static uint32_t now = 1000;
static uint32_t session = 0, counter = 0, fetchCounter = 0;
static bool fromPhone = true;  // What the radio's task says of each datagram: from the address the stream goes to.
static uint8_t out[1500], reply[1500];
static uint8_t known[16];  // The secret both sides' example packets are signed under: 000102...0f.
constexpr uint32_t knownSession = 0xCAFEF00D;  // And the session their stream is signed in.

static std::string hex(const uint8_t* p, size_t n) {
  std::string s;
  char b[3];
  for (size_t i = 0; i < n; i++) snprintf(b, sizeof(b), "%02x", p[i]), s += b;
  return s;
}
static void signing() {
  uint8_t digest[32];
  sign::Sha256 a;
  a.add("abc", 3);
  a.finish(digest);
  assert(hex(digest, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  sign::Sha256 b;  // Two blocks.
  const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  b.add(two, strlen(two));
  b.finish(digest);
  assert(hex(digest, 32) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  // RFC 4231, test cases 1 and 2.
  uint8_t key[20];
  memset(key, 0x0b, sizeof(key));
  sign::hmac(key, 20, "Hi There", 8, digest);
  assert(hex(digest, 32) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
  sign::hmac(reinterpret_cast<const uint8_t*>("Jefe"), 4, "what do ya want for nothing?", 28, digest);
  assert(hex(digest, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
}

// ---- What the panel sends, as the app checks it ---------------------------------------------------
// The check written out from the page (docs/systems/phone-link.md, Signing) with plain HMAC, and not
// with the panel's own seal: the session's key is the HMAC under the pairing secret of "THS1" and the
// session's number, and a message's last 8 bytes are the first 8 of the HMAC under that key of every
// byte before them.
static bool streamSigned(const uint8_t* secret, uint32_t ofSession, const void* message, size_t n) {
  if (n <= sign::macBytes) return false;
  uint8_t text[8] = {'T', 'H', 'S', '1'}, key[32], full[32];
  memcpy(text + 4, &ofSession, 4);
  sign::hmac(secret, sign::keyBytes, text, sizeof(text), key);
  sign::hmac(key, sizeof(key), message, n - sign::macBytes, full);
  return !memcmp(full, static_cast<const uint8_t*>(message) + n - sign::macBytes, sign::macBytes);
}
// A welcome is taken when the pairing secret signed it and it names the hello the phone last said.
static bool welcomeTaken(const uint8_t* secret, const Welcome& w, uint32_t nonceSaid) {
  return sign::signedBy(secret, &w, sizeof(w) - sign::macBytes, w.mac) && w.nonce == nonceSaid;
}
static bool bare(const uint8_t* mac) {
  static const uint8_t none[sign::macBytes] = {};
  return !memcmp(mac, none, sizeof(none));
}
// An example of the stream, signed again under the key both sides' checks know.
template <class T>
static T knownSigned(T m) {
  uint8_t raw[sign::streamKeyBytes];
  sign::streamKey(known, knownSession, raw);
  sign::Keyed key;
  key.set(raw, sizeof(raw));
  key.sign(&m, sizeof(m) - sign::macBytes, m.mac);
  assert(streamSigned(known, knownSession, &m, sizeof(m)));
  return m;
}
static void streamSigning() {
  // The key made ready (Keyed) gives the HMAC the plain function gives, at every length about a block's edge.
  uint8_t key[32], data[300], plain[32], ready[32];
  for (int i = 0; i < 32; i++) key[i] = uint8_t(7 * i + 1);
  for (int i = 0; i < 300; i++) data[i] = uint8_t(i * 31 + 5);
  for (size_t keyLength : {size_t(4), size_t(16), size_t(20), size_t(32)}) {
    sign::Keyed k;
    k.set(key, keyLength);
    for (size_t n = 0; n <= sizeof(data); n++) {
      sign::hmac(key, keyLength, data, n, plain);
      k.hmac(data, n, ready);
      assert(!memcmp(plain, ready, 32));
    }
  }
  sign::Keyed jefe;  // RFC 4231, test case 2.
  jefe.set(reinterpret_cast<const uint8_t*>("Jefe"), 4);
  jefe.hmac("what do ya want for nothing?", 28, ready);
  assert(hex(ready, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
  // The vector the app's WireTest holds its own signing to: the key of session 0xCAFEF00D under the
  // secret 00 01 .. 0f, and the tag of the twelve bytes "TRUE HORIZON" under it.
  for (int i = 0; i < 16; i++) known[i] = uint8_t(i);
  sign::streamKey(known, knownSession, key);
  assert(hex(key, 32) == "5458988d4a75389254fc76f13bf7e53b64292df46eb66cf204ad35ca46872f11");
  uint8_t vector[12 + sign::macBytes];
  memcpy(vector, "TRUE HORIZON", 12);
  sign::Keyed k;
  k.set(key, sizeof(key));
  k.sign(vector, 12, vector + 12);
  assert(hex(vector + 12, 8) == "1f6e3d34ccd2caef");
  assert(streamSigned(known, knownSession, vector, sizeof(vector)) && k.signedBy(vector, 12, vector + 12));
  assert(!streamSigned(known, knownSession + 1, vector, sizeof(vector)));  // Another session: another key.
  vector[12] ^= 1;
  assert(!k.signedBy(vector, 12, vector + 12));
}

template <class T>
static void head(T& m, uint8_t type) {
  phonelink::header(m, type);
}
static size_t send(const void* message, size_t n, bool& adopt) {
  return phonelink::receive(static_cast<const uint8_t*>(message), n, now, reply, sizeof(reply), adopt, fromPhone);
}
// One hello, with the number the panel asked for (0 in the first). What the panel answered.
static Hello lastHello;  // As it was sent, signature and all: for sending again as a stranger would.
static uint32_t helloNonce = 0x5EED0000;
static Welcome helloWith(const uint8_t* secret, const char* name, uint32_t challenge) {
  Hello h{};
  head(h, Type::Hello);
  h.nonce = ++helloNonce;  // A new one for each hello, as the app's are.
  h.challenge = challenge;
  snprintf(h.phoneName, sizeof(h.phoneName), "%s", name);
  sign::sign(secret, &h, sizeof(h) - sign::macBytes, h.mac);
  lastHello = h;
  bool adopt;
  size_t n = send(&h, sizeof(h), adopt);
  assert(n == sizeof(Welcome));
  Welcome w;
  memcpy(&w, reply, sizeof(w));
  assert(adopt == (w.result == Result::Done));
  // It names this hello. Signed by the panel's pairing secret when the hello was; a refusal for the
  // wrong secret is bare, and gives no session.
  assert(w.nonce == h.nonce);
  if (w.result == Result::BadSignature)
    assert(bare(w.mac) && !w.session && !welcomeTaken(secret, w, h.nonce) && !welcomeTaken(phonelink::pairing.secret, w, h.nonce));
  else
    assert(welcomeTaken(phonelink::pairing.secret, w, h.nonce) && !welcomeTaken(phonelink::pairing.secret, w, h.nonce - 1));
  return w;
}
// Says hello as the app does: once to be given a number, and again with it.
static Welcome hello(const uint8_t* secret, const char* name) {
  Welcome w = helloWith(secret, name, 0);
  if (w.result != Result::Challenge) return w;
  assert(w.challenge && !w.session && !phonelink::shared->phoneNamed);
  return helloWith(secret, name, w.challenge);
}
static void ping() {
  Ping p{};
  head(p, Type::Ping);
  p.appMs = now + 777;
  p.nonce = now * 2654435761u + 1;
  bool adopt;
  size_t n = send(&p, sizeof(p), adopt);
  assert(n == sizeof(Pong));
  Pong pong;
  memcpy(&pong, reply, sizeof(pong));
  assert(pong.appMs == now + 777 && pong.panelMs == now && pong.header.type == Type::Pong && pong.nonce == p.nonce);
  // Signed for the session that is on; bare when the panel has none.
  if (phonelink::shared->session)
    assert(streamSigned(phonelink::pairing.secret, phonelink::shared->session, &pong, sizeof(pong)));
  else
    assert(bare(pong.mac));
}
// What was sent in one pass, by type.
struct Seen {
  int count[256] = {};
  Flight flight{};
  Nav nav{};
  Path path{};
  Glide glide{};
  Status status{};
  AlertDetail alert{};
  Procedure procedure{};
  Words words{};
  Ack ack{};
  bool acked = false;
  Pack pack[4] = {};
  std::vector<Chunk> chunks;
  std::vector<GroundPiece> grounds;
  GroundStore store{};
  int mostChunksAPass = 0;
};
static Seen seen;
static long sealed = 0;  // Datagrams of the stream held to the app's check as they left.
static void drain(const phonelink::Pose* pose = nullptr) {
  int chunks = 0;
  for (size_t n; (n = phonelink::next(out, sizeof(out), now, pose));) {
    Header h;
    memcpy(&h, out, sizeof(h));
    assert(h.magic == magic && h.version == version && h.size == n);
    seen.count[h.type]++;
    // Everything the panel sends is signed in the session that is on, but the pieces of a file and of the
    // ground, which are held to a hash that is signed.
    if (h.type != Type::Chunk && h.type != Type::GroundPiece) {
      assert(streamSigned(phonelink::pairing.secret, phonelink::shared->session, out, n));
      sealed++;
    }
    switch (h.type) {
      case Type::Flight: assert(n == sizeof(Flight)), memcpy(&seen.flight, out, n); break;
      case Type::Nav: assert(n == sizeof(Nav)), memcpy(&seen.nav, out, n); break;
      case Type::Path: assert(n == sizeof(Path)), memcpy(&seen.path, out, n); break;
      case Type::Glide: assert(n == sizeof(Glide)), memcpy(&seen.glide, out, n); break;
      case Type::Status: assert(n == sizeof(Status)), memcpy(&seen.status, out, n); break;
      case Type::AlertDetail: assert(n == sizeof(AlertDetail)), memcpy(&seen.alert, out, n); break;
      case Type::Procedure: assert(n == sizeof(Procedure)), memcpy(&seen.procedure, out, n); break;
      case Type::Words: assert(n == sizeof(Words)), memcpy(&seen.words, out, n); break;
      case Type::Ack: assert(n == sizeof(Ack)), memcpy(&seen.ack, out, n), seen.acked = true; break;
      case Type::Pack: {
        Pack p;
        assert(n == sizeof(Pack)), memcpy(&p, out, n);
        assert(p.kind < 4);
        seen.pack[p.kind] = p;
        break;
      }
      case Type::Chunk: {
        Chunk c;
        assert(n == sizeof(Chunk)), memcpy(&c, out, n);
        seen.chunks.push_back(c);
        chunks++;
        break;
      }
      case Type::GroundPiece: {
        GroundPiece g;
        assert(n == sizeof(GroundPiece)), memcpy(&g, out, n);
        seen.grounds.push_back(g);
        chunks++;
        break;
      }
      case Type::GroundStore: assert(n == sizeof(GroundStore)), memcpy(&seen.store, out, n); break;
      default: assert(!"a type the panel does not send");
    }
  }
  if (chunks > seen.mostChunksAPass) seen.mostChunksAPass = chunks;
}
// The panel's loop and the radio's task, for `ms`: a pass every 20 ms, a ping every 250.
static void run(uint32_t ms, bool pings = true) {
  for (uint32_t end = now + ms; now < end; now += 20) {
    if (pings && now % 240 < 20 && session) ping();
    simpanel::step(now, false);
    drain();
  }
}
static Command make(uint16_t command) {
  Command c{};
  head(c, Type::Command);
  c.session = session;
  c.counter = ++counter;
  c.command = command;
  c.x = c.y = NAN;
  c.latitude = c.longitude = NAN;
  return c;
}
// Sends a command and runs the panel until it is answered. The answer.
static Ack order(Command c, const uint8_t* secret = nullptr) {
  sign::sign(secret ? secret : phonelink::pairing.secret, &c, sizeof(c) - sign::macBytes, c.mac);
  seen.acked = false;
  bool adopt;
  size_t n = send(&c, sizeof(c), adopt);
  if (n) {  // Refused at the door.
    assert(n == sizeof(Ack));
    Ack a;
    memcpy(&a, reply, sizeof(a));
    // Signed for the session the command named, so the phone of a session that ended believes it. Told to
    // someone without the secret, it is bare: there is no key the two share.
    if (a.result == Result::BadSignature)
      assert(bare(a.mac));
    else
      assert(streamSigned(phonelink::pairing.secret, c.session, &a, sizeof(a)));
    return a;
  }
  run(60);
  assert(seen.acked && seen.ack.counter == c.counter && seen.ack.command == c.command);
  return seen.ack;
}

static std::string fileBytes(const std::string& path) {
  FILE* f = fopen(path.c_str(), "rb");
  assert(f);
  std::string have;
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f));) have.append(buffer, n);
  fclose(f);
  return have;
}
// Asks for pieces of a pack: `count` of them from `first`, or the ones `bits` names.
static Fetch fetchOf(uint8_t kind, uint32_t tag, uint32_t first, int count) {
  Fetch f{};
  head(f, Type::Fetch);
  f.session = session;
  f.kind = kind;
  f.tag = tag;
  f.first = first;
  f.counter = ++fetchCounter;
  for (int i = 0; i < count && i < 128; i++) f.want[i >> 3] |= uint8_t(1 << (i & 7));
  return f;
}
static void ask(Fetch f, const uint8_t* secret = nullptr) {
  sign::sign(secret ? secret : phonelink::pairing.secret, &f, sizeof(f) - sign::macBytes, f.mac);
  bool adopt;
  assert(!send(&f, sizeof(f), adopt));  // Never answered with a datagram of its own.
}
// Fetches a whole pack as the app does, a window of 128 pieces at a time, and holds every piece to
// its check. The file as the phone would have put it together.
static std::string fetchAll(uint8_t kind, const Pack& p) {
  std::string got(p.bytes, char(0));
  uint32_t pieces = (p.bytes + p.chunkBytes - 1) / p.chunkBytes;
  std::vector<bool> have(pieces, false);
  for (uint32_t first = 0; first < pieces; first += 128) {
    int count = int(pieces - first < 128 ? pieces - first : 128);
    seen.chunks.clear();
    ask(fetchOf(kind, p.tag, first, count));
    for (int pass = 0; pass < 400 && int(seen.chunks.size()) < count; pass++) run(20);
    assert(int(seen.chunks.size()) == count);
    for (const Chunk& c : seen.chunks) {
      assert(c.kind == kind && c.tag == p.tag && c.index >= first && c.index < first + uint32_t(count) && !have[c.index]);
      uint32_t at = c.index * p.chunkBytes;
      assert(c.bytes == (p.bytes - at < p.chunkBytes ? p.bytes - at : p.chunkBytes));
      assert(c.crc == sign::crc32(c.data, c.bytes));
      memcpy(&got[at], c.data, c.bytes);
      have[c.index] = true;
    }
  }
  return got;
}
static std::string sha(const std::string& bytes) {
  uint8_t digest[32];
  sign::Sha256 h;
  h.add(bytes.data(), bytes.size());
  h.finish(digest);
  return hex(digest, 32);
}
// Runs the panel until the pack says `state`, for 20 seconds at most.
static void until(uint8_t kind, uint8_t state) {
  for (int pass = 0; pass < 1000 && seen.pack[kind].state != state; pass++) run(20);
  assert(seen.pack[kind].state == state);
}

static bool sameFile(const std::string& path, const std::string& want) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  std::string have;
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f));) have.append(buffer, n);
  fclose(f);
  // A text file checked out on Windows ends its lines CR LF (git's autocrlf): read from Linux on the same
  // folder, every example then failed as "the message changed". The text has no CR of its own; the bytes
  // of a packet or a chunk are compared as they are.
  if (path.size() > 4 && path.compare(path.size() - 4, 4, ".txt") == 0) have.erase(std::remove(have.begin(), have.end(), '\r'), have.end());
  return have == want;
}
static void writeFile(const std::string& path, const std::string& bytes) {
  FILE* f = fopen(path.c_str(), "wb");
  assert(f);
  fwrite(bytes.data(), 1, bytes.size(), f);
  fclose(f);
}
template <class T>
static std::string dumped(const T& m) {
  std::string path = folder + "/dump.tmp";
  FILE* f = fopen(path.c_str(), "wb");
  assert(f);
  dump(m, f);
  fclose(f);
  f = fopen(path.c_str(), "rb");
  std::string text;
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f));) text.append(buffer, n);
  fclose(f);
  remove(path.c_str());
  return text;
}
// One example packet: its bytes in <name>.bin and every field as text in <name>.txt. The check
// reads the bytes back and must write the same text; the app's reader is held to the same pair.
static int examples = 0;
template <class T>
static void example(const char* name, const T& m, bool write) {
  std::string bin = folder + "/" + name + ".bin", txt = folder + "/" + name + ".txt";
  if (write) {
    writeFile(bin, std::string(reinterpret_cast<const char*>(&m), sizeof(m)));
    writeFile(txt, dumped(m));
  }
  FILE* f = fopen(bin.c_str(), "rb");
  if (!f) {
    printf("FAIL %s is missing: run PhoneLinkChecks %s --write\n", bin.c_str(), folder.c_str());
    exit(1);
  }
  T read{};
  size_t n = fread(&read, 1, sizeof(read), f);
  bool more = fgetc(f) != EOF;
  fclose(f);
  if (n != sizeof(read) || more || read.header.size != sizeof(read) || !sameFile(txt, dumped(read))) {
    printf("FAIL %s does not read back as %s: the message changed. Run tools/phonelink.py, then PhoneLinkChecks %s --write\n",
           bin.c_str(), txt.c_str(), folder.c_str());
    exit(1);
  }
  examples++;
}

// ---- Ground: the terrain store, chunk by chunk ---------------------------------------------------
// A small region: level 7 and level 6 one chunk of land each, level 5 one chunk of water, the rest
// nothing (outside every box). Heights a ridge and a lake, so the codec has both to pack.
static std::vector<uint8_t> smallRegion(std::vector<int16_t>& l7, std::vector<int16_t>& l6) {
  std::vector<uint8_t> b;
  auto u32 = [&](uint32_t v) { b.insert(b.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); };
  b.insert(b.end(), {'G', 'N', 'C', 'W'});
  u32(1), u32(8);
  // Level 7 chunk (2, 7), level 6 (5, 14), level 5 (10, 28) water.
  int32_t box[8][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {10, 28, 1, 1}, {5, 14, 1, 1}, {2, 7, 1, 1}};
  for (auto& l : box)
    for (int32_t v : l) u32(uint32_t(v));
  u32(uint32_t(-1));  // Level 5: water.
  u32(1);             // Level 6: chunk 1.
  u32(0);             // Level 7: chunk 0.
  u32(2);
  l7.assign(65536, 0), l6.assign(65536, 0);
  for (int y = 0; y < 256; y++)
    for (int x = 0; x < 256; x++) {
      int ridge = 600 + int(400 * sin(x * .05) * cos(y * .03)) + (x * y) % 7 * 2;
      l7[y * 256 + x] = int16_t((ridge & ~1) | ((x - 128) * (x - 128) + (y - 40) * (y - 40) < 300 ? 1 : 0));
      l6[y * 256 + x] = int16_t((900 + (x ^ y) % 50 * 2) & ~1);
    }
  // Stored less the planar prediction, as region.py writes it.
  for (auto* h : {&l7, &l6})
    for (int y = 0; y < 256; y++)
      for (int x = 0; x < 256; x++) {
        const auto& c = *h;
        int32_t pred = y == 0 ? (x ? c[x - 1] : 0) : x == 0 ? c[(y - 1) * 256] : c[y * 256 + x - 1] + c[(y - 1) * 256 + x] - c[(y - 1) * 256 + x - 1];
        int16_t v = int16_t(c[y * 256 + x] - pred);
        b.insert(b.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 2);
      }
  u32(2);  // Two runways, one obstacle.
  for (int i = 0; i < 64; i++) b.push_back(uint8_t(i * 3));
  u32(1);
  for (int i = 0; i < 12; i++) b.push_back(uint8_t(200 - i));
  u32(0);
  return b;
}
static uint32_t wantCounter = 0;
static Want wantOf(uint32_t store, std::initializer_list<Wanted> items) {
  Want w{};
  head(w, Type::Want);
  w.session = session;
  w.counter = ++wantCounter;
  w.store = store;
  for (const Wanted& i : items) w.items[w.count++] = i;
  return w;
}
static void askFor(Want w, const uint8_t* secret = nullptr) {
  sign::sign(secret ? secret : phonelink::pairing.secret, &w, sizeof(w) - sign::macBytes, w.mac);
  bool adopt;
  assert(!send(&w, sizeof(w), adopt));
}
static Wanted chunk(int level, int row, int col, int first = 0, uint64_t mask = 0) {
  Wanted w{};
  w.level = uint8_t(level), w.row = uint16_t(row), w.col = uint16_t(col), w.first = uint8_t(first);
  memcpy(w.mask, &mask, 8);
  return w;
}
// The chunk's signature as the app checks it (phone-link.md, Ground).
static bool signedChunk(const GroundPiece& g, const std::string& packed) {
  uint8_t text[60] = {'T', 'H', 'G', '1', g.level, g.kind, 0, 0};
  memcpy(text + 8, &g.row, 2), memcpy(text + 10, &g.col, 2), memcpy(text + 12, &g.store, 4);
  memcpy(text + 16, &g.total, 4), memcpy(text + 20, &g.sum, 4);
  sign::Sha256 h;
  h.add(packed.data(), packed.size());
  h.finish(text + 24);
  uint8_t mac[8];
  sign::sign(phonelink::pairing.secret, text, sizeof(text), mac);
  return !memcmp(mac, g.mac, 8);
}
struct Assembled {
  uint8_t kind = 255;
  std::string packed;
  std::vector<bool> have;
  GroundPiece first{};
};
// Every GroundPiece piece seen, put together by chunk, each piece held to its check.
static std::map<uint64_t, Assembled> assemble() {
  std::map<uint64_t, Assembled> all;
  for (const GroundPiece& g : seen.grounds) {
    assert(g.crc == sign::crc32(g.data, g.bytes));
    Assembled& a = all[uint64_t(g.level) << 40 | uint64_t(g.row) << 20 | g.col];
    if (a.kind == 255) a.kind = g.kind, a.packed.assign(g.total, 0), a.have.assign(g.pieces, false), a.first = g;
    assert(g.kind == a.kind && g.total == a.first.total && g.pieces == a.first.pieces && !memcmp(g.mac, a.first.mac, 8));
    assert(g.index < g.pieces && !a.have[g.index]);
    uint32_t at = g.index * 1024u;
    assert(g.bytes == (g.total > at ? std::min<uint32_t>(1024, g.total - at) : 0));
    memcpy(&a.packed[at], g.data, g.bytes);
    a.have[g.index] = true;
  }
  return all;
}
static void runUntilQuiet(int most = 400) {
  for (int pass = 0; pass < most; pass++) {
    size_t before = seen.grounds.size();
    run(20);
    if (pass > 10 && seen.grounds.size() == before && !seen.store.waiting) break;
  }
}
static void ground(bool write) {
  std::vector<int16_t> l7, l6;
  std::vector<uint8_t> region = smallRegion(l7, l6);
  // No region: no store, and a Want is answered by nothing.
  run(2100);
  assert(seen.store.state == StoreState::NoStore && !seen.store.tag);
  seen.grounds.clear();
  askFor(wantOf(0, {chunk(7, 2, 7)}));
  run(500);
  assert(seen.grounds.empty());

  assert(simpanel::loadRegion(region.data(), region.size()) == 2);
  run(2100);
  GroundStore st = seen.store;
  assert(st.state == StoreState::Ready && st.tag && st.levels == 8 && st.base == 3 && !(st.flags & StoreFlag::Sparing));
  assert(st.header.type == Type::GroundStore);
  example("store", knownSigned(st), write);

  // Land, land, water, a chunk outside every box, and one no store can have.
  seen.grounds.clear();
  askFor(wantOf(st.tag, {chunk(7, 2, 7), chunk(6, 5, 14), chunk(5, 10, 28), chunk(0, 1000, 2000), chunk(7, 60000, 3)}));
  runUntilQuiet();
  auto all = assemble();
  assert(all.size() == 5);
  // In the order asked: the first chunk's pieces all come before the second's.
  assert(seen.grounds.front().level == 7 && seen.grounds.front().row == 2);
  int16_t heights[65536], half[65536];
  for (auto* want : {&l7, &l6}) {
    bool seven = want == &l7;
    const Assembled& a = all[uint64_t(seven ? 7 : 6) << 40 | uint64_t(seven ? 2 : 5) << 20 | (seven ? 7 : 14)];
    assert(a.kind == GroundKind::Heights && a.first.store == st.tag);
    for (bool b : a.have) assert(b);
    assert(a.packed.size() < 131072 / 2);  // Packed, and well.
    assert(signedChunk(a.first, a.packed));
    assert(terraincodec::decode(reinterpret_cast<const uint8_t*>(a.packed.data()), a.packed.size(), heights, half));
    assert(!memcmp(heights, want->data(), sizeof(heights)) && a.first.sum == sign::crc32(heights, sizeof(heights)));
    std::string tampered = a.packed;
    tampered[tampered.size() / 2] ^= 4;
    assert(!signedChunk(a.first, tampered));
  }
  const Assembled& water = all[uint64_t(5) << 40 | uint64_t(10) << 20 | 28];
  assert(water.kind == GroundKind::Water && water.first.pieces == 1 && !water.first.total && signedChunk(water.first, ""));
  assert(all[uint64_t(0) << 40 | uint64_t(1000) << 20 | 2000].kind == GroundKind::Refused);
  assert(all[uint64_t(7) << 40 | uint64_t(60000) << 20 | 3].kind == GroundKind::Refused);
  {
    // The example: a piece of level 6's chunk, signed under the known secret, and the whole chunk
    // packed beside it, so the app's check can sign it as the panel does (app/android: WireTest).
    const Assembled& a = all[uint64_t(6) << 40 | uint64_t(5) << 20 | 14];
    GroundPiece g{};
    for (const GroundPiece& each : seen.grounds)
      if (each.level == 6 && each.index == 1) g = each;
    assert(g.level == 6 && g.pieces > 1);
    uint8_t text[60] = {'T', 'H', 'G', '1', g.level, g.kind, 0, 0};
    memcpy(text + 8, &g.row, 2), memcpy(text + 10, &g.col, 2), memcpy(text + 12, &g.store, 4);
    memcpy(text + 16, &g.total, 4), memcpy(text + 20, &g.sum, 4);
    sign::Sha256 h;
    h.add(a.packed.data(), a.packed.size());
    h.finish(text + 24);
    sign::sign(known, text, sizeof(text), g.mac);
    example("ground", g, write);
    std::string packedPath = folder + "/ground-packed.dat";
    if (write) writeFile(packedPath, a.packed);
    if (!sameFile(packedPath, a.packed)) {
      printf("FAIL %s is not the chunk the example is a piece of: run PhoneLinkChecks %s --write\n", packedPath.c_str(), folder.c_str());
      exit(1);
    }
  }
  // Asked again, the same list is not sent again: each chunk once a Want, and a Want once.
  size_t had = seen.grounds.size();
  run(1000);
  assert(seen.grounds.size() == had);
  Want again = wantOf(st.tag, {chunk(7, 2, 7)});
  askFor(again);
  runUntilQuiet();
  size_t pieces7 = all[uint64_t(7) << 40 | uint64_t(2) << 20 | 7].have.size();
  assert(seen.grounds.size() == had + pieces7);
  // The same datagram once more, or one under the wrong secret: refused.
  had = seen.grounds.size();
  {
    bool adopt;
    assert(!send(&again, sizeof(again), adopt));
    uint8_t wrong[16];
    memcpy(wrong, phonelink::pairing.secret, 16);
    wrong[0] ^= 1;
    askFor(wantOf(st.tag, {chunk(7, 2, 7)}), wrong);
  }
  run(600);
  assert(seen.grounds.size() == had);
  // Only the pieces named: 1 and 3 of level 7's.
  seen.grounds.clear();
  askFor(wantOf(st.tag, {chunk(7, 2, 7, 1, 0b101)}));
  runUntilQuiet();
  assert(seen.grounds.size() == 2 && seen.grounds[0].index == 1 && seen.grounds[1].index == 3);
  // Another store's chunks are not sent.
  seen.grounds.clear();
  askFor(wantOf(st.tag ^ 0x100, {chunk(7, 2, 7)}));
  run(600);
  assert(seen.grounds.empty());
  // A long list is sent in turn, and a new list in the middle of a chunk goes on with it.
  seen.grounds.clear();
  askFor(wantOf(st.tag, {chunk(6, 5, 14), chunk(7, 2, 7)}));
  for (int pass = 0; pass < 200 && seen.grounds.size() < 3; pass++) run(20);
  askFor(wantOf(st.tag, {chunk(6, 5, 14), chunk(7, 2, 7)}));
  runUntilQuiet();
  auto twice = assemble();  // Asserts no piece came twice.
  assert(twice.size() == 2);
  {
    Want w = wantOf(st.tag, {chunk(7, 2, 7), chunk(6, 5, 14, 3, 0xF0)});
    w.header.sequence = 4;
    w.session = 0xCAFEF00D;
    w.counter = 9;
    w.store = 0x5EA11AB1;
    sign::sign(known, &w, sizeof(w) - sign::macBytes, w.mac);
    example("want", w, write);
  }

  // ---- The edges, with the store's reader stood in for -------------------------------------------
  {
    static int reads = 0;
    static bool failing = false, cardOnly = false;
    auto realRead = phonelink::ground::read;
    // With `cardOnly`, level 7's row 3 is on the card only; level 3 chunks are water from the display's cache; the rest
    // as the region has them. `failing`: the card fails.
    phonelink::ground::read = [](int level, long row, long col, int16_t* out, bool cardToo, bool& card, uint32_t& sum) -> uint8_t {
      sum = 0;
      card = false;
      if (level == 3) return GroundKind::Water;
      if (cardOnly && level == 7 && row == 3 && !cardToo) return phonelink::ground::onCardOnly;
      reads++;
      uint8_t kind = failing ? uint8_t(GroundKind::Failed) : regionstore::read(level, row, col, out, cardToo, card, sum);
      card = true;
      return kind;
    };
    auto piecesOf = [](int level, int row, int col) {
      int n = 0;
      for (const GroundPiece& g : seen.grounds) n += g.level == level && g.row == row && g.col == col;
      return n;
    };
    // A chunk the card could not give: said so once, and read again when asked again.
    failing = true;
    seen.grounds.clear();
    askFor(wantOf(st.tag, {chunk(6, 4, 14)}));
    runUntilQuiet();
    assert(seen.grounds.size() == 1 && seen.grounds[0].kind == GroundKind::Failed);
    failing = false;
    int before = reads;
    seen.grounds.clear();
    askFor(wantOf(st.tag, {chunk(6, 4, 14)}));
    runUntilQuiet();
    assert(reads == before + 1 && !seen.grounds.empty() && seen.grounds[0].kind != GroundKind::Failed);
    // More chunks than slots in one list: all of them, without asking again.
    seen.grounds.clear();
    Want many = wantOf(st.tag, {});
    for (int i = 0; i < 12; i++) many.items[many.count++] = chunk(3, 1, i);
    askFor(many);
    runUntilQuiet();
    assert(seen.grounds.size() == 12);
    // Paired afresh: a chunk still held is signed under the new secret, not the old.
    uint8_t old[16];
    memcpy(old, phonelink::pairing.secret, 16);
    phonelink::pairing.secret[5] ^= 0x40;
    seen.grounds.clear();
    askFor(wantOf(st.tag, {chunk(6, 4, 14)}));
    runUntilQuiet();
    {
      auto fresh = assemble();
      const Assembled& a = fresh[uint64_t(6) << 40 | uint64_t(4) << 20 | 14];
      assert(!a.packed.empty() || a.kind != GroundKind::Heights);
      assert(signedChunk(a.first, a.packed));
    }
    memcpy(phonelink::pairing.secret, old, 16);
    // In flight: the card at most every 1.5 s, and a chunk that needs it does not hold up one the
    // display's cache has.
    simpanel::asAircraft = true;
    run(2100);
    cardOnly = true;
    assert(seen.store.flags & StoreFlag::Sparing);
    seen.grounds.clear();
    askFor(wantOf(st.tag, {chunk(6, 7, 14)}));  // Read from the card now.
    run(200);
    assert(piecesOf(6, 7, 14) >= 1);
    seen.grounds.clear();
    askFor(wantOf(st.tag, {chunk(7, 3, 7), chunk(3, 2, 0)}));
    run(600);
    assert(piecesOf(3, 2, 0) == 1 && !piecesOf(7, 3, 7));
    runUntilQuiet();
    assert(piecesOf(7, 3, 7) == 1);
    cardOnly = false;
    simpanel::asAircraft = false;
    run(300);
    // The display asks while one is being read for the phone: it is put aside, and packed after
    // without reading it again.
    static int waits = 0;
    phonelink::ground::displayWaiting = [] { return waits-- > 0; };
    waits = 1;
    before = reads;
    seen.grounds.clear();
    askFor(wantOf(st.tag, {chunk(6, 5, 14)}));  // Land: water is not put aside, it costs nothing to pack.
    runUntilQuiet();
    assert(reads == before + 1 && waits < 0 && !seen.grounds.empty());
    phonelink::ground::displayWaiting = nullptr;
    phonelink::ground::read = realRead;
  }

  // The store's runways and obstacles are packs, as the region holds them with the store's header.
  Command c = make(Cmd::PackOpen);
  c.a = PackKind::Runways;
  assert(order(c).result == Result::Done);
  until(PackKind::Runways, PackState::Ready);
  Pack rw = seen.pack[PackKind::Runways];
  std::string runways = fetchAll(PackKind::Runways, rw);
  assert(runways.size() == 16 + 64 && !memcmp(runways.data(), "GNCR", 4) && uint8_t(runways[16 + 5]) == 15);
  assert(hex(rw.hash, 32) == sha(runways) && !*rw.built);
  c = make(Cmd::PackClose);
  c.a = PackKind::Runways;
  assert(order(c).result == Result::Done);
  c = make(Cmd::PackOpen);
  c.a = PackKind::Obstacles;
  assert(order(c).result == Result::Done);
  until(PackKind::Obstacles, PackState::Ready);
  std::string obstacles = fetchAll(PackKind::Obstacles, seen.pack[PackKind::Obstacles]);
  assert(obstacles.size() == 16 + 12 && !memcmp(obstacles.data(), "GNCO", 4) && uint8_t(obstacles[16]) == 200);
  c = make(Cmd::PackClose);
  c.a = PackKind::Obstacles;
  assert(order(c).result == Result::Done);

  // The region gone: no store, and nothing more sent.
  simpanel::clearRegion();
  seen.grounds.clear();
  askFor(wantOf(st.tag, {chunk(7, 2, 7)}));
  run(2100);
  assert(seen.grounds.empty() && seen.store.state == StoreState::NoStore);
}

int main(int argc, char** argv) {
  folder = argc > 1 ? argv[1] : "tests/data/phone";
  bool write = argc > 2 && !strcmp(argv[2], "--write");
  signing();
  streamSigning();

  // ---- Pairing: made at the first start, kept, renewed by Forget -------------------------------
  assert(simpanel::begin(now, 19 * 3600 + 41 * 60));
  phonelink::Pairing first = phonelink::pairing;
  char code[160], name[24];
  phonelink::pairingText(code, sizeof(code));
  phonelink::network(name, sizeof(name));
  assert(strlen(first.id) == 6 && strlen(first.password) == 16 && !first.phone[0]);
  assert(!strncmp(name, "TH-Panel-", 9) && strlen(name) == 13 && !strcmp(name + 9, first.id + 2));
  assert(!strncmp(code, "TH1:TH-Panel-", 13) && strlen(code) == 4 + 13 + 1 + 16 + 1 + 32 + 1 + 6);
  phonelink::loadPairing();  // Power off and on: the same network and secret.
  assert(!memcmp(phonelink::pairing.secret, first.secret, 16) && !strcmp(phonelink::pairing.password, first.password));
  phonelink::forget();
  assert(strcmp(phonelink::pairing.password, first.password) && memcmp(phonelink::pairing.secret, first.secret, 16));
  assert(!strcmp(phonelink::pairing.id, first.id) && phonelink::pairing.generation == first.generation + 1);
  const uint8_t* secret = phonelink::pairing.secret;

  // ---- Nothing is sent to a phone that has not said hello --------------------------------------
  run(500, false);
  for (int c : seen.count) assert(!c);
  uint8_t wrong[16];
  memcpy(wrong, secret, 16);
  wrong[3] ^= 1;
  Welcome refused = hello(wrong, "Stranger");
  assert(refused.result == Result::BadSignature && !refused.session && !phonelink::streaming(now));
  assert(!phonelink::pairing.phone[0]);

  // ---- Hello: a session, the phone's name kept, the stream begins -----------------------------
  Welcome w = hello(secret, "Pixel 9 Pro");
  assert(w.result == Result::Done && w.session && !strcmp(w.panelId, first.id) && w.panelMs == now);
  session = w.session;
  {
    // The welcome is what gives the app its session, so the app takes one only as welcomeTaken does: signed
    // by the pairing secret, and naming the hello the app last said. One made up, one with its session
    // changed on the way, and the panel's own from an earlier hello all give no session.
    uint32_t said = lastHello.nonce;
    assert(welcomeTaken(secret, w, said));
    Welcome forged = w;
    forged.session ^= 0x10;  // Changed on the way.
    assert(!welcomeTaken(secret, forged, said));
    forged = w;
    forged.result = Result::Challenge;
    assert(!welcomeTaken(secret, forged, said));
    forged = w;
    sign::sign(wrong, &forged, sizeof(forged) - sign::macBytes, forged.mac);  // Made by someone without the secret.
    assert(!welcomeTaken(secret, forged, said));
    forged = w;
    memset(forged.mac, 0, sizeof(forged.mac));  // And one with no signature at all.
    assert(!welcomeTaken(secret, forged, said));
    // Recorded, and sent to the app when it says hello another time: the app's hello has another number.
    assert(!welcomeTaken(secret, w, said + 1));
    forged = w;
    forged.nonce = said + 1;  // The number changed to suit: no longer what the panel signed.
    assert(!welcomeTaken(secret, forged, said + 1));
  }
  run(100);
  assert(!strcmp(phonelink::pairing.phone, "Pixel 9 Pro"));
  phonelink::loadPairing();
  assert(!strcmp(phonelink::pairing.phone, "Pixel 9 Pro"));  // Stored by the drawing loop.
  assert(hello(secret, "Pixel 9 Pro").session == session);   // Said again within the session: the same one.
  {
    // The hello that was welcomed, sent again by someone who recorded it: not welcomed, and the
    // stream stays where it is. Its number was used once.
    bool adopt;
    Hello recorded = lastHello;
    assert(send(&recorded, sizeof(recorded), adopt) == sizeof(Welcome) && !adopt);
    Welcome again;
    memcpy(&again, reply, sizeof(again));
    assert(again.result == Result::Challenge && !again.session && again.challenge && again.challenge != recorded.challenge);
    // The number serves for two seconds, however many hellos ask: none of them can change it under the phone.
    assert(helloWith(secret, "Pixel 9 Pro", 0).challenge == again.challenge);
    assert(send(&recorded, sizeof(recorded), adopt) == sizeof(Welcome) && !adopt);
    // A number of the right phone, said too late, is not taken either.
    run(phonelink::challengeMs);
    Welcome late = helloWith(secret, "Pixel 9 Pro", again.challenge);
    assert(late.result == Result::Challenge && late.challenge != again.challenge);
    assert(helloWith(secret, "Pixel 9 Pro", late.challenge).session == session);
    // An app that speaks another version is told so, and nothing else of it is read.
    Hello other = lastHello;
    other.header.version = version + 1;
    assert(send(&other, sizeof(other), adopt) == sizeof(Welcome) && !adopt);
    memcpy(&again, reply, sizeof(again));
    assert(again.result == Result::BadVersion && !again.session && again.header.version == version);
    assert(phonelink::quality(now).otherVersion == version + 1);
    // It is said for ten seconds, not for ever: any device on the network can send one such hello.
    assert(phonelink::quality(now + 9000).otherVersion == version + 1 && !phonelink::quality(now + 10000).otherVersion);
    assert(phonelink::quality(now - 5).otherVersion == version + 1);  // Read with a clock a moment behind the radio's.
    Ping ping{};
    head(ping, Type::Ping);
    ping.header.version = version + 1;
    assert(!send(&ping, sizeof(ping), adopt));
  }

  // ---- The stream: its rates, and that it says what the screens read --------------------------
  origin(47.600, -122.375, 2500, 146, 0, 0);
  seen = Seen{};
  run(2000);
  assert(seen.count[Type::Flight] >= 99 && seen.count[Type::Flight] <= 101);  // 50 a second.
  assert(seen.count[Type::Nav] == 4 && seen.count[Type::Status] == 2 && seen.count[Type::Glide] == 2);
  assert(seen.count[Type::AlertDetail] >= 4 && seen.count[Type::Path] >= 4);
  {
    const Flight& f = seen.flight;
    const Shown& s = shown;
    uint32_t all = Valid::Attitude | Valid::Heading | Valid::Ias | Valid::Tas | Valid::Gs | Valid::Track | Valid::Altitude | Valid::Vs |
                   Valid::Load | Valid::Turn | Valid::Position | Valid::Place | Valid::GpsAltitude | Valid::Clock | Valid::Course |
                   Valid::View | Valid::TrueHeading | Valid::Marker;
    assert((f.valid & all) == all);
    assert(f.bank == s.bank && f.pitch == s.pitch && f.heading == s.heading && f.iasKt == s.iasShownKt && f.altFt == s.altFt);
    assert(f.vsFpm == s.vsFpm && f.gsKt == s.gsKt && f.track == s.track && f.load == s.g && f.tasKt == s.tasKt);
    assert(f.headingLegend == s.legend && f.baro == baroSetting && f.latitude == phonelink::e7(s.latitude));
    assert(fabs(f.latitude * 1e-7 - s.latitude) < 1e-6 && fabs(f.longitude * 1e-7 - s.longitude) < 1e-6);
    assert(f.viewAltitudeM == terrainAltitudeFt(s) * .3048f && f.trueHeading == trueHeadingOf(s));
    assert((f.state & State::Sim) && (f.chips & Chip::Sim) && !(f.state & State::Paused));
    assert(f.ageAttitude < 60 && f.ageGps < 400 && f.ageAltitude < 400 && f.ageLoad < 60);
    assert(!strcmp(f.iasWord, "LIVE") && f.frameMs <= f.panelMs && f.panelMs - f.frameMs < 40);
    assert(f.alertLevel == (alerts.text ? uint8_t(alerts.level) : 0) && !(f.fdFlags & Fd::On));
    assert(seen.status.profile[0] == aircraft.stallKt && seen.status.profile[13] == aircraft.vyKt && seen.status.streamHz >= 49);
    assert(!strcmp(seen.status.aircraftName, "Diamond DA40 NG") && !strcmp(seen.status.phoneName, "Pixel 9 Pro"));
    assert(seen.nav.planCount == 0 && !(seen.nav.leg & Leg::Active) && (seen.nav.leg & Leg::NearestKnown));
    assert(seen.path.count == 0 && seen.procedure.count == 0);
  }
  // Rolling: the rate is the roll's, so the app can draw between messages.
  flight.commandBank = 30;
  run(700);
  assert(seen.flight.bankRate > 5 && seen.flight.bankRate < 60 && seen.flight.bank > 3);
  flight.commandBank = 0;
  run(3000);
  assert(fabsf(seen.flight.bankRate) < 2);

  // ---- The newest attitude from the sensor itself, between frames ------------------------------
  {
    phonelink::Pose pose;
    pose.fresh = true;
    pose.bank = 12.5f;
    pose.pitch = -3.25f;
    pose.turnRate = 1.5f;
    pose.load = 1.1f;
    pose.poseAt = pose.accelAt = now - 4;
    bool was = live;
    simpanel::step(now, false);
    phonelink::shared->m.sim = false;  // As on the aircraft's own sensors.
    phonelink::schedule.flight = 0;
    drain(&pose);
    assert(seen.flight.bank == 12.5f && seen.flight.pitch == -3.25f && seen.flight.ageAttitude == 4 && (seen.flight.valid & Valid::Attitude));
    pose.poseAt = now - 600;  // The sensor went quiet: no attitude, whatever the last frame thought.
    phonelink::schedule.flight = 0;
    drain(&pose);
    assert(!(seen.flight.valid & Valid::Attitude));
    assert(live == was);
    now += 20;
    run(100);
  }

  // ---- What the panel sends is signed ----------------------------------------------------------
  // Every datagram above passed the app's check as it left (drain). What that check refuses:
  {
    assert(sealed > 300);
    run(40);
    Flight f = seen.flight;
    assert(streamSigned(secret, session, &f, sizeof(f)));
    // Changed on the way: any one byte of it, the header and its sequence among them.
    for (size_t at = 0; at < sizeof(f); at++) {
      Flight changed = f;
      reinterpret_cast<uint8_t*>(&changed)[at] ^= 0x04;
      assert(!streamSigned(secret, session, &changed, sizeof(changed)));
    }
    // Made up by someone on the network: without the secret there is no key, and none at all is no tag.
    Flight forged = f;
    forged.bank = 60;
    uint8_t theirs[32];
    sign::Keyed k;
    sign::streamKey(wrong, session, theirs);
    k.set(theirs, sizeof(theirs));
    k.sign(&forged, sizeof(forged) - sign::macBytes, forged.mac);
    assert(!streamSigned(secret, session, &forged, sizeof(forged)) && streamSigned(wrong, session, &forged, sizeof(forged)));
    memset(forged.mac, 0, sizeof(forged.mac));
    assert(!streamSigned(secret, session, &forged, sizeof(forged)));
    sign::sign(secret, &forged, sizeof(forged) - sign::macBytes, forged.mac);  // The pairing secret itself is not the stream's key.
    assert(!streamSigned(secret, session, &forged, sizeof(forged)));
    // Of another session: the same bytes are not signed there.
    assert(!streamSigned(secret, session + 1, &f, sizeof(f)) && !streamSigned(secret, 0, &f, sizeof(f)));
    // One message's tag does not serve the next: the count and the panel's clock are in what is signed, so
    // an old message sent again says it is old.
    run(20);
    Flight next = seen.flight;
    assert(next.header.sequence == uint16_t(f.header.sequence + 1) && next.panelMs > f.panelMs);
    assert(memcmp(next.mac, f.mac, sizeof(f.mac)));
    Flight swapped = next;
    memcpy(swapped.mac, f.mac, sizeof(f.mac));
    assert(!streamSigned(secret, session, &swapped, sizeof(swapped)));
    // A tag is of its own type of message: the same bytes under another type are not signed.
    AlertDetail asOther = seen.alert;
    assert(streamSigned(secret, session, &asOther, sizeof(asOther)));
    asOther.header.type = Type::Words;
    assert(!streamSigned(secret, session, &asOther, sizeof(asOther)));
    // The answers: a pong carries the ping's number back, and is signed (ping()); an ack is signed.
    assert(streamSigned(secret, session, &seen.status, sizeof(seen.status)) && streamSigned(secret, session, &seen.nav, sizeof(seen.nav)));
  }

  // ---- Commands --------------------------------------------------------------------------------
  Command c = make(Cmd::SetBaro);
  c.a = 3002;
  Ack a = order(c);
  assert(a.result == Result::Done && baroSetting == 3002);
  run(60);
  assert(seen.flight.baro == 3002);
  // The same command arriving again (its answer was lost) is answered again and not done again.
  c = make(Cmd::SetSpeed);
  c.a = 100;
  a = order(c);
  assert(a.result == Result::Done && director.speedSet() && director.selectedSpeed == 100);
  director.clearSpeed();
  sign::sign(secret, &c, sizeof(c) - sign::macBytes, c.mac);
  bool adopt;
  size_t n = send(&c, sizeof(c), adopt);
  assert(n == sizeof(Ack) && !memcmp(reply, &a, sizeof(a)) && !director.speedSet());
  // An answer is signed, the first time and again: one made up completes no command in the app.
  assert(streamSigned(secret, session, &a, sizeof(a)) && streamSigned(secret, session, reply, n));
  {
    Ack forged = a;
    forged.result = Result::Refused;
    assert(!streamSigned(secret, session, &forged, sizeof(forged)));
    forged = a;
    forged.counter++;  // Recorded, and offered as the answer to the next command.
    assert(!streamSigned(secret, session, &forged, sizeof(forged)));
  }
  // An older one is refused.
  Command old = make(Cmd::SetBaro);
  old.counter = counter - 2;
  counter--;
  old.a = 2950;
  assert(order(old).result == Result::Stale && baroSetting == 3002);
  // Not signed with this panel's secret, or from another session: refused, nothing done.
  c = make(Cmd::SetBaro);
  c.a = 2950;
  assert(order(c, wrong).result == Result::BadSignature && baroSetting == 3002);
  counter--;
  c = make(Cmd::SetBaro);
  c.a = 2950;
  c.session = session + 1;
  assert(order(c).result == Result::BadSession && baroSetting == 3002);
  counter--;
  // Out of range, and a command that does not exist.
  c = make(Cmd::SetBaro);
  c.a = 9999;
  a = order(c);
  assert(a.result == Result::Refused && a.note[0] && baroSetting == 3002);
  assert(order(make(999)).result == Result::Unknown);
  // The director's targets, each set on its own: a heading, an altitude, a rate, a speed. No switch first.
  assert(!director.on);
  c = make(Cmd::SetHeading);
  c.x = 270;
  assert(order(c).result == Result::Done && director.selectedHeading == 270 && director.lateral == FlightDirector::Heading);
  c = make(Cmd::SetAltitude);
  c.a = 4500;
  assert(order(c).result == Result::Done && director.selectedAltitude == 4500);
  c = make(Cmd::SetRate);
  c.a = 700;
  assert(order(c).result == Result::Done && director.selectedRate == 700 && !director.levelChange);
  c.counter = ++counter;
  c.a = 0;
  assert(order(c).result == Result::Done && director.levelChange);
  // The speed: set, a pick from the profile, cleared; out of range refused, a target that does not exist unknown.
  c = make(Cmd::Pick);
  c.a = phonewire::Pick::SpeedClimb;
  assert(order(c).result == Result::Done && director.selectedSpeed == aircraft.climbKt);
  c = make(Cmd::Clear);
  c.a = 2;
  assert(order(c).result == Result::Done && !director.speedSet() && director.lateralSet() && director.verticalSet());
  c = make(Cmd::SetSpeed);
  c.a = 0;
  a = order(c);
  assert(a.result == Result::Refused && a.note[0] && !director.speedSet());
  c = make(Cmd::Clear);
  c.a = 3;
  assert(order(c).result == Result::Unknown);
  c = make(Cmd::SetSpeed);
  c.a = 95;
  assert(order(c).result == Result::Done && director.selectedSpeed == 95);
  run(3000);
  assert((seen.flight.fdFlags & Fd::On) && seen.flight.selectedAltitude == 4500 && seen.flight.selectedHeading == 270);
  assert(seen.flight.selectedSpeed == 95 && director.speedTarget == 95);
  assert(seen.flight.fdVertical == director.vertical && seen.flight.bankTarget == director.bankTarget);
  // The director's notch on the turn cue's scale goes as the heading strip draws it: the one
  // function works it out for both (directorTurn). Here the director asks for a turn to 270.
  {
    DirectorTurn asked = directorTurn(shown, turnCue);
    assert(isfinite(asked.wanted) && fabsf(asked.wanted) > 1 && asked.show > .9f);
    assert(seen.flight.turnWanted == asked.wanted && seen.flight.turnWantedShow == phonelink::unit(asked.show));
    assert(bool(seen.flight.turnFlags & TurnFlag::Met) == asked.met);
    // And each case of it, with the panel's state set by hand and put back after.
    auto keptDirector = director;
    auto keptCue = turnCue;
    auto keptShown = shown;
    float keptPresence = guidance.presence;
    Flight f{};
    phonelink::Stamps at{};
    auto fill = [&] {
      f = Flight{};
      phonelink::fillFlight(f, at, now);
    };
    director.valid = true, director.bankTarget = 15, guidance.presence = 1;
    shown.tas = true, shown.tasKt = 100;
    turnCue.rate = 3, turnCue.presence = 1;
    fill();  // 1091 x tan 15 / 100 kt: 2.92 degrees a second, and the bar is within 0.45 of it.
    assert(fabsf(f.turnWanted - 2.9233f) < .001f && f.turnWantedShow == 255 && (f.turnFlags & TurnFlag::Met));
    turnCue.rate = 2.4f;
    fill();
    assert(f.turnWantedShow == 255 && !(f.turnFlags & TurnFlag::Met));
    turnCue.rate = 3, turnCue.presence = .4f;  // A bar that is fading is not on the notch.
    fill();
    assert(!(f.turnFlags & TurnFlag::Met));
    turnCue.presence = 1, director.bankTarget = -15;
    fill();  // To the left: the sign goes with it.
    assert(fabsf(f.turnWanted + 2.9233f) < .001f && f.turnWantedShow == 255 && !(f.turnFlags & TurnFlag::Met));
    director.bankTarget = 3.1f;
    fill();  // 0.59 degrees a second: the notch is part-way in.
    assert(fabsf(f.turnWanted - .5909f) < .001f && f.turnWantedShow == 123);
    guidance.presence = .5f;
    fill();  // The director's marks fading: the notch with them.
    assert(f.turnWantedShow == 61);
    guidance.presence = 1, director.bankTarget = 1, turnCue.rate = .2f;
    fill();  // Too small a turn to mark: the rate is told, the notch is not drawn and nothing is met.
    assert(fabsf(f.turnWanted - .1904f) < .001f && f.turnWantedShow == 0 && !(f.turnFlags & TurnFlag::Met));
    director.bankTarget = 15, shown.tas = false, shown.gs = true, shown.gsKt = 80;
    fill();  // No airspeed: the groundspeed stands in.
    assert(fabsf(f.turnWanted - 3.6541f) < .001f && f.turnWantedShow == 255);
    shown.gsKt = 30;
    fill();  // Too slow to mean anything.
    assert(isnan(f.turnWanted) && f.turnWantedShow == 0 && !(f.turnFlags & TurnFlag::Met));
    shown.gs = false;
    fill();
    assert(isnan(f.turnWanted) && f.turnWantedShow == 0);
    shown.tas = true, shown.tasKt = 100, director.valid = false;
    fill();  // No attitude to steer from: the director asks for nothing.
    assert(isnan(f.turnWanted) && f.turnWantedShow == 0 && !(f.turnFlags & TurnFlag::Met));
    director = keptDirector, turnCue = keptCue, shown = keptShown, guidance.presence = keptPresence;
    // All three held: the link as the panel eases it, and the count of their moments, which the phone blooms on.
    HeldCue keptHeld = targetsHeld;
    targetsHeld.linked = .5f, targetsHeld.moments = 255;
    fill();
    assert(f.heldLinked == 128 && f.heldMoments == 255);
    float heads[3] = {1, 1, 0};
    targetsHeld = HeldCue{};
    targetsHeld.moments = 255;
    targetsHeld.step(heads, false, .05f, now);
    heads[HeldCue::Altitude] = .15f;  // Won, while the other two are held: the moment, and the count wraps.
    assert(targetsHeld.step(heads, false, .05f, now + 50));
    fill();
    assert(f.heldMoments == 0);
    targetsHeld = keptHeld;
    // The box as drawBox draws it: its recovery fade, its green and how near the marker is, each the panel's own.
    BoxCue keptBox = boxCue;
    boxCue.upset = .5f, boxCue.lock.lit = .25f, boxCue.dx = 40, boxCue.dy = 0, boxCue.lock.on = false;
    fill();
    assert(f.boxUpset == 128 && f.boxLit == 64 && f.boxNear == phonelink::unit(boxCue.nearness()) && f.boxNear > 0 && f.boxNear < 255);
    boxCue.lock.on = true;
    fill();
    assert(f.boxNear == 255);
    // In a recovery the turn notch goes with the box (ALR-115): the phone is told it gone.
    director.valid = true, director.bankTarget = 15, guidance.presence = 1, shown.tas = true, shown.tasKt = 100;
    boxCue.upset = 1;
    fill();
    assert(f.turnWantedShow == 0 && f.boxUpset == 255);
    boxCue = keptBox, director = keptDirector, shown = keptShown;
    // The rings from the box and the glow on a head: each told by its age as the message leaves, at the
    // moments drawBox and drawHead draw them.
    {
      auto keptEditor = editor;
      auto ages = [&](uint32_t later) {
        fill();
        phonelink::flightAges(f, at, now + later);
      };
      boxCue.escape = 0, boxCue.ringAt = 0, editor.flash = NoEditor, editor.flashAt = 0;
      ages(7);
      assert(f.ringKind == Ring::NoRing && f.ringAge == 65535 && f.escapeAge == 0xffffffffu && !f.ringShow);
      assert(f.headGlow == HeadGlow::NoGlow && f.headGlowAge == 65535);
      // An escape begun 100 ms ago: its first ring, whatever else, the marker in the box or out.
      boxCue.escape = 1, boxCue.lock.lit = 1, director.escapeAt = now - 100;
      ages(7);
      assert(f.escapeAge == 107 && f.ringKind == Ring::Escape && f.ringAge == 107 && f.ringShow == 255);
      // 800 ms in the ring has gone (it lasts 700): none until the next, 1.3 s after the first.
      director.escapeAt = now - 800;
      ages(0);
      assert(f.escapeAge == 800 && f.ringKind == Ring::NoRing && f.ringAge == 65535);
      // 1.4 s in, the marker out of the box: the second ring, 100 ms old. Half held, it is half as strong.
      boxCue.lock.lit = 0, director.escapeAt = now - 1400;
      ages(0);
      assert(f.escapeAge == 1400 && f.ringKind == Ring::Escape && f.ringAge == 100 && f.ringShow == 255);
      boxCue.lock.lit = .5f;
      ages(3);
      assert(f.ringKind == Ring::Escape && f.ringAge == 103 && f.ringShow == 128);
      // Held in the box: no more rings, and the escape's age still counts for the chevrons' beat.
      boxCue.lock.lit = 1;
      ages(0);
      assert(f.ringKind == Ring::NoRing && f.escapeAge == 1400);
      // A long escape: its age goes on past what 16 bits hold, so the rings keep their time.
      boxCue.lock.lit = 0, director.escapeAt = now - (100 * 1300 + 250);
      ages(0);
      assert(f.escapeAge == 130250 && f.ringKind == Ring::Escape && f.ringAge == 250);
      // The escape over: one green ring, for 750 ms.
      boxCue.escape = 0, boxCue.ringAt = now - 50;
      ages(5);
      assert(f.escapeAge == 0xffffffffu && f.ringKind == Ring::Green && f.ringAge == 55 && f.ringShow == 255);
      boxCue.ringAt = now - 750;
      ages(0);
      assert(f.ringKind == Ring::NoRing && f.ringAge == 65535);
      // Both at once: the newer is told.
      boxCue.escape = 1, director.escapeAt = now - 100, boxCue.ringAt = now - 30;
      ages(0);
      assert(f.ringKind == Ring::Green && f.ringAge == 30 && f.escapeAge == 100);
      boxCue.ringAt = now - 300;
      ages(0);
      assert(f.ringKind == Ring::Escape && f.ringAge == 100);
      // A head's glow: which head, and since when, for as long as the panel draws it.
      boxCue.escape = 0, boxCue.ringAt = 0;
      editor.flash = AltitudeEditor, editor.flashAt = now - 40;
      ages(2);
      assert(f.headGlow == HeadGlow::Altitude && f.headGlowAge == 42);
      editor.flash = HeadingEditor;
      ages(0);
      assert(f.headGlow == HeadGlow::Heading);
      editor.flash = SpeedEditor;
      ages(0);
      assert(f.headGlow == HeadGlow::Speed && f.headGlowAge == 40);
      editor.flashAt = now - 1800;
      ages(0);
      assert(f.headGlow == HeadGlow::NoGlow && f.headGlowAge == 65535);
      editor = keptEditor, boxCue = keptBox, director = keptDirector;
    }
    // The speed tape's trend bar: told only while drawn, with its figure and its tone.
    shown.ias = true, shown.iasKt = shown.iasShownKt = 100, shown.iasPill = true, shown.iasTrendKt = 9;
    fill();
    assert((f.valid & Valid::SpeedTrend) && f.speedTrendKt == 9 && f.speedTrendTone == Tone::Ink);
    shown.iasKt = shown.iasShownKt = aircraft.stallKt * 1.2f + 2, shown.iasTrendKt = -6;  // Heading under 1.2 times the stall.
    fill();
    assert((f.valid & Valid::SpeedTrend) && f.speedTrendTone == Tone::Amber);
    shown.iasPill = false;
    fill();
    assert(!(f.valid & Valid::SpeedTrend) && f.speedTrendKt == 0);
    // The OAT cell under the speed column, as drawOutsideAir writes it: a figure only for a temperature measured,
    // in amber for a stand-in's; dashes for a stand-in never compared with the SHT41, and for the standard day.
    {
      AirTempFeed keptAir = ::airTemp;
      float keptC = outsideAirC;
      const char* keptStandIn = airTempStandIn;
      ::airTemp.source = AirTempSource::Probe, ::airTemp.standardDay = false, outsideAirC = -3.4f, airTempStandIn = nullptr;
      fill();
      assert((f.airTemp & AirTemp::Measured) && !(f.airTemp & AirTemp::Amber) && f.outsideAirC10 == -34);
      ::airTemp.source = AirTempSource::PodChip, ::airTemp.chipLearned = false, airTempStandIn = "OAT POD BOX";
      fill();
      assert(!(f.airTemp & (AirTemp::Measured | AirTemp::Amber)));
      ::airTemp.chipLearned = true;
      fill();
      assert((f.airTemp & AirTemp::Measured) && (f.airTemp & AirTemp::Amber));
      ::airTemp.standardDay = true;
      fill();
      assert(!(f.airTemp & (AirTemp::Measured | AirTemp::Amber)));
      ::airTemp = keptAir, outsideAirC = keptC, airTempStandIn = keptStandIn;
    }
    shown = keptShown;
    // The chips the panel stacks on the outside view, each its own bit: the heading's, the inhibit, the landing.
    auto keptVerdict = headingFusion.verdict;
    bool keptInhibit = terrainInhibit, keptLanding = landingHere.on;
    shown.hdg = true;
    headingFusion.verdict = compass::HeadingFusion::Disagree;
    fill();
    assert((f.chips & Chip::HdgDisagree) && !(f.chips & (Chip::HdgGps | Chip::HdgCompass)));
    headingFusion.verdict = compass::HeadingFusion::GpsOut;
    terrainInhibit = true, landingHere.on = true;
    fill();
    assert((f.chips & Chip::HdgCompass) && !(f.chips & Chip::HdgDisagree) && (f.chips & Chip::TerrainInhibit) && (f.chips & Chip::LandingHere));
    headingFusion.verdict = keptVerdict, terrainInhibit = keptInhibit, landingHere.on = keptLanding, shown = keptShown;
    // DRIVING, the top right's with SIM: in a car the phone shows it, and no wind, as the panel does.
    assert(!(f.chips & Chip::Driving));
    drivingMode = true;
    fill();
    assert(f.chips & Chip::Driving);
    drivingMode = false;
    fill();
    assert(!(f.chips & Chip::Driving));
    // The heading box's tag: GPS when the heading is magnetic by the GPS track alone, as the panel writes it.
    auto keptHeading = cabinHeading;
    shown.hdg = true, cabinHeading.source = NorthRef::Magnetic, cabinHeading.gps = true;
    fill();
    assert(f.headingSource == HeadingSource::Gps);
    cabinHeading.gps = false;
    fill();
    assert(f.headingSource == HeadingSource::Magnetic);
    cabinHeading = keptHeading, shown = keptShown;
    fill();
    assert(!(f.chips & (Chip::HdgDisagree | Chip::HdgGps | Chip::HdgCompass | Chip::TerrainInhibit | Chip::LandingHere)));
  }
  assert(seen.path.count > 10 && seen.path.bornMs == tunnel.bornAt && seen.path.halfM == tunnelHalfM);
  // ---- Words: what the panel writes on its flight display, sent as the screens compose it ------
  {
    // Heading 270, 4,500 ft and 95 kt set: the three heads, as the display writes them.
    assert(seen.count[Type::Words] > 0 && !(seen.words.flags & WordsFlag::Gliding));
    assert(!(seen.words.flags & (WordsFlag::Boot | WordsFlag::ViewWaiting)) && !seen.words.viewLine[0] && !seen.words.bootHeadline[0]);
    {
      const Head& sp = seen.words.speedHead[0];
      const Head& hd = seen.words.headingHead[0];
      const Head& al = seen.words.altitudeHead[0];
      assert(!strcmp(sp.label, "SPD") && !strcmp(sp.value, "95") && sp.labelTone == Tone::Dim && sp.valueTone == Tone::Reaching);
      assert(!strcmp(hd.label, "HDG") && !strcmp(hd.value, "270" DEG) && hd.labelTone == Tone::Dim && hd.valueTone == Tone::Reaching);
      assert(!strcmp(al.label, "ALT") && !strcmp(al.value, "4,500") && al.labelTone == Tone::Dim && al.valueTone == Tone::Reaching);
      // The track at the strip's right end, as the TRK head writes it.
      const Head& tr = seen.words.trackHead[0];
      assert(!strcmp(tr.label, "TRK") && !strcmp(tr.value, trackHead().value) && tr.labelTone == Tone::Dim && tr.valueTone == Tone::Ink);
      // No leg yet: the bar is the nearest aerodrome and where the position comes from, which
      // is the Nav message's own two lines, now with their tones.
      assert(seen.words.barLeft == BarLeft::Nearest && !strncmp(seen.words.barLabel, "NEAREST", 7) && seen.words.barTitle[0]);
      assert(strstr(seen.words.barWhere, " NM") && seen.words.barTitleTone == Tone::Ink && seen.words.barWhereTone == Tone::Dim);
      // Nothing at the bar's right: the GPS is the panel's chip on the outside view (17 December 2026: it was a
      // block at the bar's right). The Nav message still says where the position comes from.
      assert(seen.words.barRight == BarRight::Nothing && !seen.words.barLine[0]);
      assert(!strncmp(seen.nav.positionLine, "GPS 3D", 6));
      // The GPS chip instead, as the panel draws it: a 3D fix is the satellite in ink and the count, no words.
      assert((seen.words.gpsFlags & GpsFlag::Shown) && (seen.words.gpsFlags & GpsFlag::Count) && !seen.words.gpsWords[0]);
      assert(seen.words.gpsTone == Tone::Ink && seen.words.gpsCount == gps.satellites && seen.words.gpsCount > 0);
      assert(!(seen.words.gpsFlags & GpsFlag::Sbas) == !gps.corrected);
      // The altimeter card's GPS key, as the card has it (SNS-166).
      assert(seen.words.baroGps == gpsCardSetting());
      // Each row of the alert list timed under its chip's bit, from when it came up (here TERRAIN N/A: the simulated
      // panel has no terrain store); the simulator's chips not timed.
      for (int i = 0; i < 16; i++) {
        const char* row = nullptr;
        const FlightChips c = flightChips(shown);
        for (const char* r : {c.attitude, c.heading, c.position, c.terrain, c.inhibit, c.landing})
          if (r && seen.words.chipSince[i]) row = r;
        assert(!seen.words.chipSince[i] || ((seen.flight.chips >> i) & 1));
        assert(!seen.words.chipSince[i] || (row && alertLog.openOne(row, false)));
      }
      assert(seen.words.chipSince[7] && !seen.words.chipSince[4] && !seen.words.chipSince[5]);
      // And the nearest few, the first of them the one in barTitle.
      assert(seen.words.barNearCount >= 1 && seen.words.barNearCount <= 4 && !strcmp(seen.words.barNear[0].ident, seen.words.barTitle));
      assert(seen.words.barNear[0].miles[0] && strstr(seen.words.barNear[0].bearing, DEG));
    }
    // It goes twice a second when nothing changes, and never more than five times a second.
    int had = seen.count[Type::Words];
    run(10000);
    assert(seen.count[Type::Words] - had >= 20 && seen.count[Type::Words] - had <= 52);
    // A change goes at once: a new heading is in its head within a third of a second.
    c = make(Cmd::SetHeading);
    c.x = 280;
    assert(order(c).result == Result::Done);
    run(300);
    assert(!strcmp(seen.words.headingHead[0].value, "280" DEG));
    c = make(Cmd::SetHeading);
    c.x = 270;
    assert(order(c).result == Result::Done);
    run(300);
    assert(!strcmp(seen.words.headingHead[0].value, "270" DEG));

    // Each case the display can write, with the panel's state set by hand and put back after. The
    // words come from the functions the display draws from; these hold them to what it writes.
    auto keptDirector = director;
    auto keptGuidance = guidance;
    auto keptShown = shown;
    auto keptNav = navNow;
    auto keptLeg = leg;
    auto keptGlide = *glide::panel;
    auto keptAlerts = alerts;
    bool keptLive = live, keptBooting = booting, keptAttention = blackbox::attention;
    uint32_t keptStarted = bootStartedAt;
    const char* keptHeadline = bootHeadline;
    const char* keptHint = bootHint;
    Tint keptColour = bootColour;
    Words w{};
    auto fill = [&] { phonelink::fillWords(w, now); };
    const Head& sp = w.speedHead[0];
    const Head& hd = w.headingHead[0];
    const Head& al = w.altitudeHead[0];
    glide::panel->active = false;
    alerts.offAltitude = false;
    uint32_t old = frameNow - FlightDirector::revertFlashMs - 1;  // A reversion past its flashing.

    // Away from the ground ahead, turning: the heads keep what was set; the alert and the box say the rest.
    director.escape = FlightDirector::EscapeTurn, director.escapeSide = 1, director.escapeHeading = 280;
    director.vertical = FlightDirector::Altitude;
    shown.hdg = true, shown.heading = 190, shown.ias = true, shown.iasKt = shown.iasShownKt = aircraft.climbKt - 12;
    fill();
    assert(!strcmp(hd.value, "270" DEG) && !strcmp(al.value, "4,500"));
    director.escape = FlightDirector::NoEscape;
    shown = keptShown;

    // The leg lost: wings level, amber, flashing while it is new; the head's label with it.
    director.lateral = FlightDirector::Roll, director.lateralWas = FlightDirector::Nav, director.lateralRevertedAt = old;
    fill();
    assert(!strcmp(hd.label, "NAV") && hd.labelTone == Tone::Amber);
    director.lateralRevertedAt = frameNow ? frameNow : 1;
    fill();
    assert(hd.labelTone == Tone::Flashing);
    // Following a leg: NAV and the leg's course, both magenta.
    director.lateral = FlightDirector::Nav, director.lateralRevertedAt = 0;
    leg.active = true, leg.direct = false;
    snprintf(leg.to.ident, sizeof(leg.to.ident), "ALPHA");
    navNow.valid = true, navNow.desiredTrack = 152, navNow.crossTrackNm = -1.26f, navNow.reckoned = true, navNow.eteMin = 2.5f;
    guidance.power = GuidanceCue::PowerRight;
    fill();
    assert(!strcmp(hd.label, "NAV") && hd.labelTone == Tone::Magenta && hd.valueTone == Tone::Magenta);
    assert(!strcmp(hd.value, fmt("%s" DEG "%s", heading3(north.shown(152)), north.suffix())));

    // No air data: the bars hold the pitch. The altitude's label amber, what was set still there.
    director.vertical = FlightDirector::Pitch, director.verticalWas = FlightDirector::Altitude, director.verticalRevertedAt = old;
    fill();
    assert(!strcmp(al.label, "ALT") && al.labelTone == Tone::Amber && al.valueTone == Tone::Ice && !strcmp(al.value, "4,500"));
    // FLC without its airspeed: by the rate, flashing while new.
    director.vertical = FlightDirector::VerticalSpeed, director.verticalWas = FlightDirector::LevelChange;
    director.verticalRevertedAt = frameNow ? frameNow : 1;
    fill();
    assert(al.labelTone == Tone::Flashing);
    director.verticalRevertedAt = 0, director.verticalWas = FlightDirector::nothingToResume;
    fill();
    assert(al.labelTone == Tone::Dim);
    // The approach's path gone with the GPS: the head's label says so, and the bar where the path's own words are.
    {
      auto keptFlown = flown;
      director.vertical = FlightDirector::Altitude;
      flown.flyer.active = true, flown.flyer.missed = false, flown.guide = approach::Guidance{}, flown.guide.onFinal = true, flown.pathLost = true;
      flown.minimumsAt = 0;
      snprintf(flown.minimums, sizeof(flown.minimums), "DA 440");
      fill();
      assert(al.labelTone == Tone::Amber);
      assert(w.barRight == BarRight::OnPath && !strcmp(w.barHead, "PATH") && w.barHeadTone == Tone::Amber && !strcmp(w.barLine, "Lost " DOT " no GPS") &&
             w.barLineTone == Tone::Amber && !strcmp(w.barSideHead, "MINIMUMS") && !strcmp(w.barSide, "DA 440"));
      // Down the path: PATH in magenta over the missed approach's altitude, set ahead.
      flown.pathLost = false;
      director.vertical = FlightDirector::Glidepath, director.selectedAltitude = 3000;
      fill();
      assert(!strcmp(al.label, "PATH") && al.labelTone == Tone::Magenta && !strcmp(al.value, "3,000") && al.valueTone == Tone::Ice);
      flown = keptFlown;
      director.selectedAltitude = 4500;
    }

    // The engine out: GLIDE in the altitude's head, whose tap is the emergency page, and the bar is the one
    // figure that matters.
    glide::panel->active = true, glide::panel->onSpeed = false, glide::panel->spareFt = 1234, glide::panel->judged = false;
    director.vertical = FlightDirector::Glide;
    shown.ias = true, shown.iasKt = shown.iasShownKt = aircraft.glideKt - 11;
    navNow.valid = true, navNow.nm = 12.34f, navNow.bearing = NAN, navNow.reckoned = false, navNow.turn = -12.4f, navNow.eteMin = NAN;
    shown.clock = false;
    fill();
    assert((w.flags & WordsFlag::Gliding) && !strcmp(al.label, "ALT") && !strcmp(al.value, "GLIDE") && al.valueTone == Tone::Ink);
    assert(w.barLeft == BarLeft::Leg && !strcmp(w.barTitle, "ALPHA") && w.barTitleTone == Tone::Magenta && !strcmp(w.barWhere, "12.3 NM") && !strcmp(w.barWhen, "TURN 12" DEG " L"));
    assert(w.barRight == BarRight::Glide && !strcmp(w.barFigure, "1,234") && !strcmp(w.barUnit, "FT TO SPARE") && w.barFigureTone == Tone::Green && !w.barLine[0]);
    assert(!strcmp(w.barDetail, fmt("BEST GLIDE %.0f KT", aircraft.glideKt)) && w.barDetailTone == Tone::Dim);
    glide::panel->spareFt = -640, glide::panel->onSpeed = true;
    fill();
    assert(!strcmp(w.barFigure, "640") && !strcmp(w.barUnit, "FT SHORT") && w.barFigureTone == Tone::Amber);
    glide::panel->spareFt = NAN, shown.ias = false;
    fill();
    assert(!w.barFigure[0] && !w.barUnit[0] && !strcmp(w.barLine, "GLIDING") && w.barLineTone == Tone::Magenta);
    // Proves SNS-041, SNS-045.
    // Proves part of SNS-051.
    // On dead reckoning the GPS chip says so, and the bar keeps the leg's progress (17 December 2026: the bar
    // said DR in its place, as the chip does).
    navNow.reckoned = true, glide::panel->spareFt = 1234, shown.placeUncertaintyNm = .42f;
    PositionSource placeBefore = shown.placeSource;
    shown.placeSource = PositionSource::DeadReckoning;
    fill();
    assert(w.barRight != BarRight::Lines || strncmp(w.barLine, "DR ", 3));
    assert(!strcmp(gpsChip(shown).words, "DR " PLUSMINUS "0.4 NM") && gpsChip(shown).tint.tone == Tone::Amber);
    // The phone is sent the chip's own words and tone, without the count: the position is not the GPS's.
    assert(!strcmp(w.gpsWords, "DR " PLUSMINUS "0.4 NM") && w.gpsTone == Tone::Amber && (w.gpsFlags & GpsFlag::Shown) &&
           !(w.gpsFlags & (GpsFlag::Count | GpsFlag::Sbas)));
    // The alert list's DR row, timed from when the alert log saw it come up, under DR's own bit.
    alertLog.step(shown, frameNow - 4000, nullptr, tint::Ice, flightChips(shown));
    fill();
    assert(w.chipSince[1] == frameNow - 4000 && Chip::DeadReckoning == 1u << 1);
    assert(!w.chipSince[4] && !w.chipSince[5]);  // SIM and SIM PAUSED: not the list's.
    shown.placeSource = placeBefore;
    *glide::panel = keptGlide;
    glide::panel->active = false;
    director.vertical = FlightDirector::Altitude;

    // Proves part of SNS-043.
    // The bar while a leg is flown: its progress, the waypoint after, and the time to it.
    navNow.reckoned = false, navNow.alongNm = 5, navNow.eteMin = 10;
    leg.lengthNm = 20, leg.planIndex = -1;
    shown.clock = true, shown.hour = 14, shown.minute = 22, shown.second = 0, shown.placeSource = PositionSource::Last;
    fill();
    assert(w.barRight == BarRight::Progress && w.barProgress == 191 && !strcmp(w.barHead, "FROM LAST POSITION") && !strcmp(w.barSideHead, "ETE"));
    assert(w.barSide[0] && w.barSideTone == Tone::Ink && !w.barThen[0] && !strcmp(w.barWhen, "ETA 14:32Z") && !strcmp(w.barSide, "10:00"));
    navNow.eteMin = NAN, shown.placeSource = PositionSource::Gps;
    fill();
    assert(!w.barHead[0] && w.barSideTone == Tone::Faint && !strcmp(w.barWhen, "TURN 12" DEG " L"));
    // Flown past the waypoint with nothing after it: said in place of the time to it and of its progress.
    navNow.passed = true, navNow.desiredTrack = 152;
    fill();
    assert(!strcmp(w.barWhen, "PASSED") && w.barRight == BarRight::Lines && !strcmp(w.barLine, "PAST ALPHA") && w.barLineTone == Tone::Magenta &&
           !strncmp(w.barDetail, "On along its course, ", 21) && strlen(w.barDetail) > 23 && w.barDetailTone == Tone::Dim);
    navNow.passed = false;
    // Proves SNS-047.
    // No position to steer from, and none at all.
    navNow.valid = false;
    fill();
    assert(w.barLeft == BarLeft::Leg && w.barRight == BarRight::Lines && !strcmp(w.barLine, "NO POSITION") && w.barLineTone == Tone::Amber &&
           !strcmp(w.barDetail, "Figures from the last position") && !w.barWhen[0]);
    navNow.nm = NAN;
    fill();
    assert(w.barLeft == BarLeft::LegWaiting && w.barRight == BarRight::Nothing && !strcmp(w.barWhere, "WAITING FOR A POSITION") && w.barWhereTone == Tone::Amber &&
           !strcmp(w.barTitle, "ALPHA"));

    // With no attitude: the view waits while the panel starts, says so once the attitude is late, and
    // is the ATTITUDE caution after six seconds. The bar is the start-up until the checks settle.
    shown.att = false, live = true, booting = true;
    bootHeadline = "ALIGNING ATTITUDE", bootHint = "The attitude filter settles in about two seconds.", bootColour = tint::Ice;
    bootStartedAt = frameNow - 500;
    fill();
    assert((w.flags & WordsFlag::ViewWaiting) && !w.viewLine[0] && !w.viewDetail[0]);
    assert((w.flags & WordsFlag::Boot) && w.barLeft == BarLeft::Blank && w.barRight == BarRight::Nothing && !w.barTitle[0]);
    assert(!strcmp(w.bootHeadline, "ALIGNING ATTITUDE") && !strcmp(w.bootHint, "The attitude filter settles in about two seconds.") && w.bootTone == Tone::Ice);
    for (int i = 0; i < checkCount; i++) assert(w.bootChecks[i] == uint8_t(checks[i].state));
    bootStartedAt = frameNow - 2000;
    fill();
    assert((w.flags & WordsFlag::ViewWaiting) && !strcmp(w.viewLine, "ATTITUDE ALIGNING") && w.viewTone == Tone::Ice);
    bootStartedAt = frameNow - 7000;
    attitudeChain.podExpected = true;
    fill();
    assert(!strcmp(w.viewDetail, "No attitude from the pod or the panel"));
    attitudeChain.podExpected = false;
    fill();
    assert(!(w.flags & WordsFlag::ViewWaiting) && !strcmp(w.viewLine, "ATTITUDE") && !strcmp(w.viewDetail, "No data from the cabin attitude sensor") && w.viewTone == Tone::Amber);
    assert(!(w.flags & WordsFlag::ViewAligning));
    // While ATTITUDE FAIL says it, the flag gives way, on the phone as on the panel.
    {
      const PanelAlerts was = alerts;
      alerts.text = alertSpec("ATTITUDE FAIL")->text;
      alerts.level = PanelAlerts::Caution;
      fill();
      assert(!(w.flags & (WordsFlag::ViewWaiting | WordsFlag::ViewAligning)) && !w.viewLine[0] && !w.viewDetail[0]);
      alerts = was;
    }
    // Restarted in a turn: the attitude is there and still being found. Aligning, in ice, not a failure.
    shown.attAligning = true;
    fill();
    assert((w.flags & WordsFlag::ViewAligning) && !(w.flags & WordsFlag::ViewWaiting) && !strcmp(w.viewLine, "ATTITUDE ALIGNING") &&
           !strcmp(w.viewDetail, "Turning " DOT " fly the standby until the horizon returns") && w.viewTone == Tone::Ice);
    shown.attAligning = false;
    bootHeadline = "CHECK SYSTEMS", bootColour = tint::Amber;
    fill();
    assert(!strcmp(w.bootHeadline, "CHECK SYSTEMS") && w.bootTone == Tone::Amber);
    shown.att = true, booting = false;
    fill();
    assert(!w.viewLine[0] && !(w.flags & WordsFlag::Boot) && !w.bootHeadline[0] && w.barLeft != BarLeft::Blank);
    // The recorder's dot.
    blackbox::attention = false;
    fill();
    assert(!(w.flags & WordsFlag::Recorder));
    blackbox::attention = true;
    fill();
    assert(w.flags & WordsFlag::Recorder);
    // Nothing set: three heads with nothing in them.
    director.disengage();
    fill();
    assert(!strcmp(sp.label, "SPD") && !strcmp(hd.label, "HDG") && !strcmp(al.label, "ALT") && !sp.value[0] && !hd.value[0] && !al.value[0]);
    assert(sp.valueTone == Tone::Faint);
    // Nothing is cut short: the longest of each fits its field.
    director = keptDirector, guidance = keptGuidance, shown = keptShown, navNow = keptNav, leg = keptLeg, *glide::panel = keptGlide, alerts = keptAlerts;
    live = keptLive, booting = keptBooting, blackbox::attention = keptAttention, bootStartedAt = keptStarted;
    bootHeadline = keptHeadline, bootHint = keptHint, bootColour = keptColour;
    run(300);
  }
  // Direct to an aerodrome the panel knows, by its identifier and place; never to one it does not.
  c = make(Cmd::DirectTo);
  c.a = AirportPoint;
  snprintf(c.text, sizeof(c.text), "KBFI");
  c.latitude = 47.53;
  c.longitude = -122.30;
  assert(order(c).result == Result::Done && leg.active && !strcmp(leg.to.ident, "KBFI") && leg.direct);
  run(600);
  assert((seen.nav.leg & Leg::Active) && !strcmp(seen.nav.toIdent, "KBFI") && fabsf(seen.nav.nm - navNow.nm) < .05f && seen.nav.toLatitude == phonelink::e7(leg.to.latitude));
  // The bar turns to the leg: the waypoint in magenta, how far and which way, and its progress.
  assert(seen.words.barLeft == BarLeft::Leg && !strcmp(seen.words.barTitle, "KBFI") && seen.words.barTitleTone == Tone::Magenta && strstr(seen.words.barWhere, " NM " DOT " "));
  assert(seen.words.barRight == BarRight::Progress && !strcmp(seen.words.barSideHead, "ETE") && seen.words.barSide[0] && seen.words.barWhen[0]);
  c = make(Cmd::DirectTo);
  c.a = AirportPoint;
  snprintf(c.text, sizeof(c.text), "KBFI");
  c.latitude = 40;  // Not where KBFI is.
  c.longitude = -100;
  a = order(c);
  assert(a.result == Result::Refused && !strcmp(a.note, "Not in the panel's database"));
  c = make(Cmd::DirectTo);
  c.a = UserPoint;
  c.latitude = 47.2;
  c.longitude = -122.1;
  assert(order(c).result == Result::Done && fabs(leg.to.latitude - 47.2) < 1e-9);
  assert(order(make(Cmd::EndRoute)).result == Result::Done && !leg.active);
  // No approach data here: said plainly.
  c = make(Cmd::FlyApproach);
  snprintf(c.text, sizeof(c.text), "KBFI");
  a = order(c);
  assert(a.result == Result::Refused && !strcmp(a.note, "No approach data on the card"));
  assert(order(make(Cmd::GoAround)).result == Result::Refused);
  // The simulator's own controls.
  c = make(Cmd::SimPause);
  c.a = 1;
  assert(order(c).result == Result::Done && paused);
  run(100);
  assert((seen.flight.state & State::Paused) && (seen.flight.chips & Chip::SimPaused));
  c.counter = ++counter;
  c.a = 0;
  assert(order(c).result == Result::Done && !paused);
  c = make(Cmd::SimFault);
  c.a = 4;  // The pod stops answering.
  c.b = 1;
  assert(order(c).result == Result::Done);
  run(4000);
  assert(!(seen.flight.valid & Valid::Ias) && strcmp(seen.flight.iasWord, "LIVE") && (seen.status.simFaults & 16));
  c.counter = ++counter;
  c.b = 0;
  assert(order(c).result == Result::Done);
  run(4000);
  assert(seen.flight.valid & Valid::Ias);
  assert(phonelink::quality(now).connected && phonelink::quality(now).flightsPerSecond >= 49 && phonelink::quality(now).pingsPerSecond >= 3);

  // ---- The example packets -------------------------------------------------------------------
  c = make(Cmd::Pick);  // An alert up, a leg flown, the director on: packets with something in every part.
  c.a = PickLevel;
  order(c);
  c = make(Cmd::DirectTo);
  c.a = AirportPoint;
  snprintf(c.text, sizeof(c.text), "KSEA");
  c.latitude = 47.45;
  c.longitude = -122.31;
  assert(order(c).result == Result::Done);
  flight.commandBank = 50;
  run(4000);
  assert(seen.flight.alertLevel && seen.flight.alertText[0] && !strcmp(seen.alert.text, seen.flight.alertText));
  // The stream's examples are signed again under the secret both sides' checks know, 000102...0f, in the
  // session 0xCAFEF00D: the app's WireTest holds its own check of the stream to them.
  example("flight", knownSigned(seen.flight), write);
  {
    // With airspace told of, as it is a minute short of a control zone: something in every cell of the strip.
    Nav shownNav = seen.nav;
    shownNav.airspace = Airspace::Visible | Airspace::Close | Airspace::Told | Airspace::Gate | Airspace::Stale;
    shownNav.airspaceFade = 255;
    snprintf(shownNav.airspaceText, sizeof(shownNav.airspaceText), "Pitt Meadows Class C in 1.9 NM " DOT " up to 2,500 ft " DOT " 126.30");
    snprintf(shownNav.airspaceTag, sizeof(shownNav.airspaceTag), "CLASS C");
    snprintf(shownNav.airspaceName, sizeof(shownNav.airspaceName), "Pitt Meadows");
    snprintf(shownNav.airspaceWhenLabel, sizeof(shownNav.airspaceWhenLabel), "AHEAD " DOT " 1.9 NM");
    snprintf(shownNav.airspaceWhen, sizeof(shownNav.airspaceWhen), "0:55");
    snprintf(shownNav.airspaceTop, sizeof(shownNav.airspaceTop), "2,500");
    snprintf(shownNav.airspaceFloor, sizeof(shownNav.airspaceFloor), "SFC");
    snprintf(shownNav.airspaceLastLabel, sizeof(shownNav.airspaceLastLabel), "TOWER");
    snprintf(shownNav.airspaceLast, sizeof(shownNav.airspaceLast), "126.30");
    shownNav.airspaceRecord = 61;
    shownNav.airspaceGateLatitude = 492163000;
    shownNav.airspaceGateLongitude = -1226342000;
    shownNav.airspaceGateFt = 1400;
    example("nav", knownSigned(shownNav), write);
  }
  example("path", knownSigned(seen.path), write);
  example("glide", knownSigned(seen.glide), write);
  example("status", knownSigned(seen.status), write);
  example("alert", knownSigned(seen.alert), write);
  example("procedure", knownSigned(seen.procedure), write);
  example("words", knownSigned(seen.words), write);
  example("ack", knownSigned(a), write);
  // What the app sends, under the same secret.
  Hello h{};
  head(h, Type::Hello);
  h.header.sequence = 1;
  h.nonce = 0x01020304;
  h.challenge = 0x0A0B0C0D;
  snprintf(h.phoneName, sizeof(h.phoneName), "Pixel 9 Pro");
  sign::sign(known, &h, sizeof(h) - sign::macBytes, h.mac);
  example("hello", h, write);
  Command k{};
  head(k, Type::Command);
  k.header.sequence = 7;
  k.session = 0xCAFEF00D;
  k.counter = 12;
  k.command = Cmd::DirectTo;
  k.a = 1;
  k.b = -1;
  k.x = 270.5f;
  k.y = NAN;
  k.latitude = 47.53;
  k.longitude = -122.30;
  snprintf(k.text, sizeof(k.text), "KBFI");
  sign::sign(known, &k, sizeof(k) - sign::macBytes, k.mac);
  example("command", k, write);
  assert(sign::signedBy(known, &k, sizeof(k) - sign::macBytes, k.mac));
  Ping p{};
  head(p, Type::Ping);
  p.appMs = 123456;
  p.nonce = 0x0C0FFEE0;
  example("ping", p, write);
  Pong pong{};
  head(pong, Type::Pong);
  pong.appMs = 123456;
  pong.panelMs = 654321;
  pong.nonce = p.nonce;
  example("pong", knownSigned(pong), write);
  // The welcome to the example hello: its number, the known session, and the known secret's signature.
  Welcome welcome = hello(secret, "Pixel 9 Pro");
  welcome.panelMs = 654321;
  welcome.session = knownSession;
  welcome.nonce = h.nonce;
  sign::sign(known, &welcome, sizeof(welcome) - sign::macBytes, welcome.mac);
  assert(welcomeTaken(known, welcome, h.nonce));
  example("welcome", welcome, write);

  // ---- Silence: the phone stops asking, the panel stops sending -------------------------------
  seen = Seen{};
  run(phonelink::silenceMs - 400, false);
  assert(seen.count[Type::Flight] > 100);
  Flight recorded = seen.flight;  // By someone listening, to send again in a later session.
  run(500, false);  // Across the three seconds.
  seen = Seen{};
  run(1000, false);
  for (int count : seen.count) assert(!count);
  assert(!phonelink::quality(now).connected);
  // And a command from the session that ended is not carried out, once another has begun.
  now += 10;
  uint32_t was = session;
  session = hello(secret, "Pixel 9 Pro").session;
  assert(session && session != was);
  c = make(Cmd::SetBaro);
  c.session = was;
  c.a = 2950;
  assert(order(c).result == Result::BadSession && baroSetting == 3002);
  {
    // What was recorded of the session that ended is not signed in the one that began: sent to the app
    // now, a Flight message, an answer or a pong of then is dropped.
    assert(streamSigned(secret, was, &recorded, sizeof(recorded)) && !streamSigned(secret, session, &recorded, sizeof(recorded)));
    run(40);
    assert(streamSigned(secret, session, &seen.flight, sizeof(seen.flight)) && !streamSigned(secret, was, &seen.flight, sizeof(seen.flight)));
    // After Forget phone nothing more is signed with the old pairing: the key is made again from the new.
    phonelink::Pairing kept = phonelink::pairing;
    uint8_t old[16];
    memcpy(old, secret, 16);
    phonelink::forget();
    seen = Seen{};
    phonelink::schedule.flight = 0;
    assert(phonelink::next(out, sizeof(out), now) == sizeof(Flight));
    assert(!streamSigned(old, session, out, sizeof(Flight)) && streamSigned(secret, session, out, sizeof(Flight)));
    {
      phonelink::Guard g;
      phonelink::pairing = kept;  // The pairing as it was, for the rest of these checks.
    }
    phonelink::storePairing();
    phonelink::schedule.flight = 0;
    assert(phonelink::next(out, sizeof(out), now) == sizeof(Flight) && streamSigned(secret, session, out, sizeof(Flight)));
  }

  // ---- Packs: the card's small files, fetched by the phone -----------------------------------
  assert(sign::crc32("123456789", 9) == 0xCBF43926u);  // The CRC-32 check value.
  run(4200);
  assert(seen.pack[0].header.magic && seen.pack[0].state == PackState::Absent && seen.pack[1].state == PackState::Absent && !seen.pack[0].bytes);
  c = make(Cmd::PackOpen);
  c.a = PackKind::Airspace;
  a = order(c);
  assert(a.result == Result::Refused && !strcmp(a.note, "No airspace store on the card"));
  std::string airspaceFile = fileBytes(folder + "/../airspace/airspace.bin"), approachFile = fileBytes(folder + "/../approach/approaches.bin");
  assert(simpanel::loadAirspace(reinterpret_cast<const uint8_t*>(airspaceFile.data()), airspaceFile.size()) > 0);
  assert(simpanel::loadApproaches((folder + "/..").c_str()) > 0);
  seen = Seen{};
  run(4200);
  assert(seen.pack[0].state == PackState::Present && seen.pack[0].bytes == airspaceFile.size() && seen.pack[0].effective > 20200000 &&
         seen.pack[0].expires > seen.pack[0].effective && seen.pack[0].chunkBytes == 1024 && !seen.pack[0].tag);
  assert(seen.pack[1].state == PackState::Present && seen.pack[1].bytes == approachFile.size() && seen.pack[1].built[0]);
  assert(seen.chunks.empty());
  // Pieces asked for before the pack is open: none come.
  ask(fetchOf(PackKind::Airspace, 0, 0, 8));
  run(200);
  assert(seen.chunks.empty());
  // What says only that a file is there is signed as the rest of the stream is, and carries no number of
  // the phone's: nothing is fetched on its word.
  assert(streamSigned(secret, session, &seen.pack[0], sizeof(Pack)) && !seen.pack[0].opener);
  // Opened: read through for its hash, then ready. The hash is the file's, and the panel signs for
  // it, with the phone's own number for this open in what is signed.
  c = make(Cmd::PackOpen);
  c.a = PackKind::Airspace;
  c.b = 0x5EED1234 << 1;
  assert(order(c).result == Result::Done);
  until(PackKind::Airspace, PackState::Ready);
  Pack ready = seen.pack[0];
  assert(hex(ready.hash, 32) == sha(airspaceFile) && !memcmp(&ready.tag, ready.hash, 4) && ready.bytes == airspaceFile.size());
  assert(ready.opener == uint32_t(c.b) && streamSigned(secret, session, &ready, sizeof(ready)));
  assert(!streamSigned(wrong, session, &ready, sizeof(ready)) && !streamSigned(secret, was, &ready, sizeof(ready)));
  {
    Pack changed = ready;  // Another file's hash under the panel's signature is not signed by it.
    changed.hash[7] ^= 1;
    assert(!streamSigned(secret, session, &changed, sizeof(changed)));
  }
  assert(seen.chunks.empty());  // Nothing until asked.
  // Opened again while it is open: the phone's new number, and nothing else changes.
  c = make(Cmd::PackOpen);
  c.a = PackKind::Airspace;
  c.b = 0x0BADF00D << 1;
  assert(order(c).result == Result::Done);
  run(600);
  assert(seen.pack[0].state == PackState::Ready && seen.pack[0].opener == uint32_t(c.b) && seen.pack[0].tag == ready.tag);
  ready = seen.pack[0];
  assert(streamSigned(secret, session, &ready, sizeof(ready)));
  // Asked for by a stranger, for another file, or from a session that ended: nothing comes.
  ask(fetchOf(PackKind::Airspace, ready.tag, 0, 8), wrong);
  ask(fetchOf(PackKind::Airspace, ready.tag ^ 1, 0, 8));
  ask(fetchOf(PackKind::Approaches, ready.tag, 0, 8));
  {
    Fetch f = fetchOf(PackKind::Airspace, ready.tag, 0, 8);
    f.session = was;
    ask(f);
  }
  run(400);
  assert(seen.chunks.empty());
  // A request that is the phone's own, sent from another address, or sent a second time by someone
  // who recorded it: nothing comes, and neither counts as hearing the phone.
  {
    Fetch f = fetchOf(PackKind::Airspace, ready.tag, 0, 4);
    sign::sign(secret, &f, sizeof(f) - sign::macBytes, f.mac);
    bool adopt;
    uint32_t refusedBefore = phonelink::shared->refused, fetchesBefore = phonelink::shared->fetches;
    fromPhone = false;
    assert(!send(&f, sizeof(f), adopt));
    fromPhone = true;
    run(200);
    assert(seen.chunks.empty() && phonelink::shared->refused == refusedBefore + 1 && phonelink::shared->fetches == fetchesBefore);
    assert(!send(&f, sizeof(f), adopt));  // The phone's own, the first time: taken.
    run(200);
    assert(seen.chunks.size() == 4 && phonelink::shared->fetches == fetchesBefore + 1);
    seen.chunks.clear();
    uint32_t provedAt = phonelink::shared->signedAt;
    now += 40;
    assert(!send(&f, sizeof(f), adopt));  // The same datagram again.
    run(200);
    assert(seen.chunks.empty() && phonelink::shared->fetches == fetchesBefore + 1 && phonelink::shared->signedAt == provedAt);
    // The app shut and opened again says hello again, in the same session, and counts its requests
    // from wherever its new run starts. The hello proved it is the phone, now: the count is taken.
    assert(hello(secret, "Pixel 9 Pro").session == session);
    fetchCounter = 0;
    ask(fetchOf(PackKind::Airspace, ready.tag, 0, 2));
    run(200);
    assert(seen.chunks.size() == 2 && phonelink::shared->fetches == fetchesBefore + 2);
    seen.chunks.clear();
  }
  // The radio's task reads the clock after the drawing loop has read it. A request stamped a few
  // milliseconds into that loop's future is "just now", not 49 days ago: the phone is still
  // listening and the pack stays open.
  {
    uint32_t heardWas = phonelink::shared->heardAt, provedWas = phonelink::shared->signedAt, activeWas = phonelink::packs::activeAt;
    phonelink::shared->heardAt = phonelink::shared->signedAt = now + 7;
    phonelink::packs::activeAt = now - phonelink::packs::idleCloseMs - 5000;  // Only the phone's word keeps it open.
    assert(phonelink::since(now, now + 7) == 0 && phonelink::since(now + 7, now) == 7);
    assert(phonelink::streaming(now) && phonelink::quality(now).connected);
    assert(phonelink::ageOf(now + 7, now) == 0);
    phonelink::packs::serve(now);
    assert(phonelink::packs::open == PackKind::Airspace && phonelink::packs::state[0].state == PackState::Ready);
    phonelink::shared->heardAt = heardWas;
    phonelink::shared->signedAt = provedWas;
    phonelink::packs::activeAt = activeWas;
  }
  // The whole file, every piece checked: what arrives is the file, and the flight stream keeps its rate.
  seen = Seen{};
  uint32_t began = now;
  std::string got = fetchAll(PackKind::Airspace, ready);
  assert(got == airspaceFile && sha(got) == hex(ready.hash, 32));
  assert(seen.mostChunksAPass == 1);  // Never two together.
  assert(seen.count[Type::Flight] >= int((now - began) / 20) - 1);
  // Two pieces of it, and one past its end: the two.
  {
    Fetch f = fetchOf(PackKind::Airspace, ready.tag, 0, 0);
    f.want[0] = 1 << 3;
    f.want[4] = 1 << 0;  // Piece 32, the last: 692 bytes.
    f.want[5] = 1 << 0;  // Piece 40: there is none.
    seen.chunks.clear();
    ask(f);
    run(400);
    assert(seen.chunks.size() == 2 && seen.chunks[0].index == 3 && seen.chunks[1].index == 32 && seen.chunks[1].bytes == airspaceFile.size() - 32 * 1024);
    example("chunk", seen.chunks[1], write);
    f = fetchOf(PackKind::Airspace, ready.tag, 128, 128);  // All past its end.
    seen.chunks.clear();
    ask(f);
    run(200);
    assert(seen.chunks.empty());
  }
  // A new request replaces the one before: what was read for the old one is not sent.
  seen.chunks.clear();
  ask(fetchOf(PackKind::Airspace, ready.tag, 0, 30));
  run(40);
  ask(fetchOf(PackKind::Airspace, ready.tag, 20, 2));
  seen.chunks.clear();
  run(400);
  assert(seen.chunks.size() == 2 && seen.chunks[0].index == 20 && seen.chunks[1].index == 21);
  // In flight, on the aircraft's own sensors: closed at once, said why, and not opened.
  {
    bool wasLive = live, wasFlying = positionKeeper.flying;
    ask(fetchOf(PackKind::Airspace, ready.tag, 0, 30));
    live = true;
    positionKeeper.flying = true;
    phonelink::packs::serve(now);
    char note[40] = "";
    c = make(Cmd::PackOpen);
    c.a = PackKind::Airspace;
    assert(phonelink::execute(c, note, sizeof(note), now) == Result::Refused && !strcmp(note, "Not while flying"));
    // Nor is the instrument taken off the aircraft's sensors from the phone.
    c.command = Cmd::Simulator;
    c.a = 1;
    assert(phonelink::execute(c, note, sizeof(note), now) == Result::Refused && !strcmp(note, "Not while flying") && live);
    // A panel that has just started and knows no speed at all cannot say it is on the ground (it
    // may have been restarted in the air): not yet. With a speed known it can; and a panel that
    // still knows none after 30 s is on a desk.
    positionKeeper.flying = false;
    bool tasWas = shown.tas, gsWas = shown.gs;
    uint32_t startedWas = phonelink::packs::startedAt;
    shown.tas = shown.gs = false;
    phonelink::packs::startedAt = now - 1000;
    c.command = Cmd::PackOpen;
    c.a = PackKind::Airspace;
    assert(phonelink::execute(c, note, sizeof(note), now) == Result::Refused && !strcmp(note, "Not yet: the panel has just started"));
    assert(phonelink::packs::refusal(now + phonelink::packs::settleMs - 1001) && !phonelink::packs::refusal(now + phonelink::packs::settleMs - 1000));
    shown.gs = true;  // A groundspeed, below flying speed.
    assert(!phonelink::packs::refusal(now));
    shown.gs = false;
    shown.tas = true;
    assert(!phonelink::packs::refusal(now));
    positionKeeper.flying = true;  // And the speed says flying: refused however long the panel has run.
    assert(!strcmp(phonelink::packs::refusal(now + 3600000), "Not while flying"));
    shown.tas = tasWas;
    shown.gs = gsWas;
    phonelink::packs::startedAt = startedWas;
    counter--;
    live = wasLive;
    positionKeeper.flying = wasFlying;
    seen.chunks.clear();
    run(600);
    assert(seen.chunks.empty() && seen.pack[0].state == PackState::Stopped && !strcmp(seen.pack[0].note, "Not while flying") && !seen.pack[0].tag);
    assert(!seen.pack[0].opener);  // The phone's number only while it is Ready.
  }
  c = make(Cmd::PackClose);
  c.a = PackKind::Airspace;
  assert(order(c).result == Result::Done);
  until(PackKind::Airspace, PackState::Present);
  // The approach pack, from its file. Opening one closes the other.
  c = make(Cmd::PackOpen);
  c.a = PackKind::Approaches;
  assert(order(c).result == Result::Done);
  until(PackKind::Approaches, PackState::Ready);
  Pack approaches = seen.pack[1];
  assert(hex(approaches.hash, 32) == sha(approachFile) && approaches.bytes == approachFile.size());
  assert(fetchAll(PackKind::Approaches, approaches) == approachFile);
  {
    Pack shownPack = approaches;  // Signed again under the key both sides' checks know.
    shownPack.header.sequence = 3;
    shownPack.panelMs = 654321;
    shownPack.opener = 0x5EED1234;
    example("pack", knownSigned(shownPack), write);
  }
  // Opened again: its hash is known, so it is ready at once. Asked to read it afresh: it does.
  c = make(Cmd::PackOpen);
  c.a = PackKind::Approaches;
  assert(order(c).result == Result::Done);
  run(40);
  assert(phonelink::packs::state[1].state == PackState::Ready && phonelink::packs::state[1].tag == approaches.tag);
  c = make(Cmd::PackOpen);
  c.a = PackKind::Approaches;
  c.b = 1;
  sign::sign(secret, &c, sizeof(c) - sign::macBytes, c.mac);
  assert(!send(&c, sizeof(c), adopt));
  simpanel::step(now, false);  // One pass: 32 KB of its 50 read through.
  assert(phonelink::packs::state[1].state == PackState::Preparing && phonelink::packs::state[1].prepared == phonelink::packs::prepareBytesAPass);
  until(PackKind::Approaches, PackState::Ready);
  assert(seen.pack[1].tag == approaches.tag);
  // A pack is kept open by what the phone signs, not by pings, which anyone on the network can
  // send, nor by a request recorded and sent again. Left with only those, it is closed.
  {
    Fetch f = fetchOf(PackKind::Approaches, approaches.tag, 0, 2);
    sign::sign(secret, &f, sizeof(f) - sign::macBytes, f.mac);
    bool adopt;
    assert(!send(&f, sizeof(f), adopt));
    for (int second = 0; second < int(phonelink::packs::idleCloseMs / 1000) + 1; second++) {
      assert(phonelink::packs::open == PackKind::Approaches);
      run(1000);
      assert(!send(&f, sizeof(f), adopt));  // The recorded one, each second.
    }
    run(200);
    assert(phonelink::quality(now).connected);  // The pings kept the stream coming all the while.
    assert(phonelink::packs::open < 0 && seen.pack[1].state == PackState::Present);
  }
  // And pings from another address do not keep the stream coming either.
  {
    uint32_t sessionWas = session;
    fromPhone = false;
    run(phonelink::silenceMs + 200);
    fromPhone = true;
    assert(!phonelink::quality(now).connected);
    session = hello(secret, "Pixel 9 Pro").session;
    assert(session && session != sessionWas);
    fetchCounter = 0;  // A new session: the panel counts its requests from the start.
  }
  // A large file read through on a slow panel: one pass a second, so the reading takes longer than
  // the 30 s after which a pack nobody asks about is closed. It is not left half done: the reading
  // is the panel's own work and counts. Broken off by the phone and opened again, it goes on from
  // where it was; it does not start again.
  {
    std::string big(80 * phonelink::packs::prepareBytesAPass + 123, char(0));
    for (size_t i = 0; i < big.size(); i++) big[i] = char(i * 131 + i / 4099);
    std::string bigPath = folder + "/big.tmp";
    writeFile(bigPath, big);
    char pathWas[sizeof(approachpack::pack.path)];
    memcpy(pathWas, approachpack::pack.path, sizeof(pathWas));
    snprintf(approachpack::pack.path, sizeof(approachpack::pack.path), "%s", bigPath.c_str());
    c = make(Cmd::PackOpen);
    c.a = PackKind::Approaches;
    c.b = 6;
    assert(order(c).result == Result::Done);
    phonelink::packs::State& big1 = phonelink::packs::state[1];
    uint32_t began = now;
    for (int pass = 0; pass < 12; pass++) {
      now += 1000;
      ping();
      simpanel::step(now, false);
      drain();
    }
    assert(big1.state == PackState::Preparing && big1.prepared >= 12 * phonelink::packs::prepareBytesAPass && big1.prepared < big.size());
    uint32_t far = big1.prepared;
    c = make(Cmd::PackClose);  // The phone stops.
    c.a = PackKind::Approaches;
    assert(order(c).result == Result::Done);
    assert(phonelink::packs::open < 0);
    c = make(Cmd::PackOpen);  // And comes back.
    c.a = PackKind::Approaches;
    c.b = 8;
    sign::sign(secret, &c, sizeof(c) - sign::macBytes, c.mac);
    bool adopt;
    assert(!send(&c, sizeof(c), adopt));
    simpanel::step(now, false);
    assert(big1.state == PackState::Preparing && big1.prepared == far + phonelink::packs::prepareBytesAPass);
    c = make(Cmd::PackOpen);  // Opened once more while it is being read: it reads on.
    c.a = PackKind::Approaches;
    c.b = 10;
    sign::sign(secret, &c, sizeof(c) - sign::macBytes, c.mac);
    assert(!send(&c, sizeof(c), adopt));
    simpanel::step(now, false);
    assert(big1.state == PackState::Preparing && big1.prepared == far + 2 * phonelink::packs::prepareBytesAPass);
    while (big1.state == PackState::Preparing && now - began < 240000) {
      now += 1000;
      ping();
      simpanel::step(now, false);
      drain();
    }
    assert(big1.state == PackState::Ready && now - began > phonelink::packs::idleCloseMs + 5000);
    assert(hex(big1.hash, 32) == sha(big) && big1.opener == 10);
    c = make(Cmd::PackClose);
    c.a = PackKind::Approaches;
    assert(order(c).result == Result::Done);
    memcpy(approachpack::pack.path, pathWas, sizeof(pathWas));
    remove(bigPath.c_str());
  }
  c = make(Cmd::PackOpen);
  c.a = 4;
  assert(order(c).result == Result::Unknown);

  // ---- Airspace: what is told of, cell by cell -----------------------------------------------
  // Proves part of ASP-049.
  // The phone is sent the strip the panel draws, not a sentence to take apart: each cell as the panel has it,
  // which airspace it is in the store the phone has a copy of, and where the path goes into it.
  {
    const airspace::Store* store = airspace::store();
    assert(store && store->sealed);
    // East of Pitt Meadows at 1,400 ft, westbound for its control zone.
    origin(49.215, -122.560, 1400, 269, 0, 0);
    seen = Seen{};
    run(6000);
    const Nav& n = seen.nav;
    const AirTold& t = airMap->told;
    assert(airMap->watch.on && airMap->watch.stage != airspace::In);
    assert((n.airspace & Airspace::Told) && !(n.airspace & Airspace::KeepOut) && !(n.airspace & Airspace::Inside) && n.airspaceFade == 255);
    assert(bool(n.airspace & Airspace::Visible) == !alerts.text);
    assert(!strcmp(n.airspaceTag, "CLASS C") && !strcmp(n.airspaceName, "Pitt Meadows"));
    assert(!strncmp(n.airspaceWhenLabel, "AHEAD " DOT " ", 9) && strstr(n.airspaceWhenLabel, " NM") && strchr(n.airspaceWhen, ':'));
    assert(!strcmp(n.airspaceTop, "2,500") && !strcmp(n.airspaceFloor, "SFC"));
    assert(!strcmp(n.airspaceLastLabel, "TOWER") && !strcmp(n.airspaceLast, "126.30"));
    // And nothing of it differs from what the panel draws.
    assert(!strcmp(n.airspaceTag, t.tag) && !strcmp(n.airspaceName, t.name) && !strcmp(n.airspaceWhenLabel, t.whenLabel) &&
           !strcmp(n.airspaceWhen, t.when) && !strcmp(n.airspaceTop, t.top) && !strcmp(n.airspaceFloor, t.floor) &&
           !strcmp(n.airspaceLastLabel, t.lastLabel) && !strcmp(n.airspaceLast, t.last) && !strcmp(n.airspaceText, airMap->saying));
    assert(bool(n.airspace & Airspace::Close) == t.close && bool(n.airspace & Airspace::Stale) == t.stale);
    // The phone stands airspace in its outside view while the panel does, and not while the pilot has it off there.
    assert(seen.status.settings & Setting::AirspaceView);
    showAirspaceView = false;
    run(3000);
    assert(!(seen.status.settings & Setting::AirspaceView) && (seen.nav.airspace & Airspace::Told));
    showAirspaceView = true;
    run(3000);
    assert(seen.status.settings & Setting::AirspaceView);
    // The airspace itself, by its number in the store, and where the path goes into it: on its edge, west of the aircraft.
    assert(n.airspaceRecord == airMap->watch.entry.record && n.airspaceRecord < store->count);
    const airspace::Record& zone = store->records[n.airspaceRecord];
    assert(!strcmp(airspace::words(*store, zone, airspace::Name), "Pitt Meadows") && airspace::controlled(zone.kind));
    assert(n.airspace & Airspace::Gate);
    int32_t gateLatitude = n.airspaceGateLatitude / 10, gateLongitude = n.airspaceGateLongitude / 10;
    assert(gateLongitude < int32_t(simLongitudeNow() * 1e6) && abs(gateLatitude - int32_t(simLatitudeNow() * 1e6)) < 20000);
    assert(airspace::edgeNm(*store, zone, gateLatitude, gateLongitude) < .15f && fabsf(n.airspaceGateFt - shown.altFt) < 300);
    // Toward the Yakima firing range's restricted areas at 4,500 ft: to keep out of, and when it is in use.
    origin(46.594, -120.522, 4500, 45, 0, 0);
    seen = Seen{};
    run(6000);
    assert(airMap->watch.on && (n.airspace & Airspace::Told) && (n.airspace & Airspace::KeepOut) && (n.airspace & Airspace::Gate));
    assert(!strcmp(n.airspaceTag, "RESTRICTED") && !strncmp(n.airspaceName, "R-6714", 6) && !strcmp(n.airspaceLastLabel, "IN USE") && n.airspaceLast[0]);
    assert(airspace::keepOut(store->records[n.airspaceRecord].kind));
    // Without the store nothing is told, and nothing of the last telling is left in the message.
    airspace::publish(nullptr);
    seen = Seen{};
    run(3000);
    assert(!n.airspace && !n.airspaceFade && !n.airspaceText[0] && !n.airspaceTag[0] && !n.airspaceName[0] && !n.airspaceWhen[0] && !n.airspaceRecord &&
           !n.airspaceGateLatitude);
    airspace::publish(store);
  }
  ground(write);
  {
    Fetch f = fetchOf(PackKind::Approaches, 0x11223344, 256, 0);
    f.header.sequence = 9;
    f.session = 0xCAFEF00D;
    f.counter = 77;
    f.want[0] = 0xff;
    f.want[15] = 0x80;
    sign::sign(known, &f, sizeof(f) - sign::macBytes, f.mac);
    example("fetch", f, write);
  }

  printf("PhoneLinkChecks: signing, pairing, stream (%ld datagrams held to their signature), commands, packs and %d example packets%s\n",
         sealed, examples, write ? " (written)" : "");
  return 0;
}
