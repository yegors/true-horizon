#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
// Storage that keeps what it is given for as long as the program runs, so the checks can
// switch the panel "off and on" and see what it remembers.
struct Preferences {
  static std::map<std::string, std::vector<uint8_t>>& store() {
    static std::map<std::string, std::vector<uint8_t>> kept;
    return kept;
  }
  bool begin(const char*, bool) { return true; }
  size_t putBytes(const char* key, const void* data, size_t n) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    store()[key].assign(bytes, bytes + n);
    return n;
  }
  bool remove(const char* key) { return store().erase(key) > 0; }
  size_t getBytesLength(const char* key) { return store().count(key) ? store()[key].size() : 0; }
  size_t getBytes(const char* key, void* out, size_t n) {
    if (!store().count(key) || store()[key].size() != n) return 0;
    memcpy(out, store()[key].data(), n);
    return n;
  }
  size_t putUChar(const char* key, uint8_t v) { return putBytes(key, &v, 1); }
  size_t putUShort(const char* key, uint16_t v) { return putBytes(key, &v, 2); }
  size_t putBool(const char* key, bool v) { return putBytes(key, &v, 1); }
  uint8_t getUChar(const char* key, uint8_t fallback) { return getBytes(key, &fallback, 1), fallback; }
  uint16_t getUShort(const char* key, uint16_t fallback) { return getBytes(key, &fallback, 2), fallback; }
  bool getBool(const char* key, bool fallback) { return getBytes(key, &fallback, 1), fallback; }
};
