#pragma once
// The card's set of airports, navaids and fixes (navdata/navdata.bin, tools/navdata.py) installed
// into the panel's own flash, and used from there at every start (NavDataSet.h).
//
// The card is read seconds after power-up, once the pod radio has brought up the SD host
// (TerrainCard.h), and the flight display is lit long before. So a set found on the card is never
// put in use where it lies: the panel copies it into the "navdata" partition (partitions.csv),
// reads it back, and restarts, and the next start takes it from the flash before anything reads
// it. On the ground only, in the first minutes after power-up, and only when it is not the set
// installed already nor older than the one in use. The installed set then outlasts the card.
//
// An install cut short leaves the partition without a whole set: the header is written last,
// after the body, and is checked with the body's CRC at every start. Without a whole set there the
// panel uses the firmware's own.
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include <stdio.h>
#include "NavDataSet.h"

namespace navinstall {
constexpr uint32_t sector = 4096;
constexpr uint32_t windowMs = 120000;  // A set found later than this after power-up waits for the next start.
inline navdata::PackHeader installed{};
inline bool installedValid = false;
constexpr uint8_t mostTries = 2;  // A set whose install has ended the panel this often is not tried again.

// The tries at the card's set that never finished, kept through a restart: an install the panel
// died in would otherwise be started again at every power-up. Cleared once a set is installed.
inline uint8_t triesAt(uint32_t crc, bool add) {
  Preferences p;
  if (!p.begin("navinstall", false)) return 0;
  uint8_t tries = p.getUInt("crc", 0) == crc ? p.getUChar("tries", 0) : 0;
  if (add) {
    p.putUInt("crc", crc);
    p.putUChar("tries", ++tries);
  }
  p.end();
  return tries;
}
inline void triesClear() {
  Preferences p;
  if (p.begin("navinstall", false)) {
    p.clear();
    p.end();
  }
}

inline const esp_partition_t* partition() {
  return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, esp_partition_subtype_t(0x40), "navdata");
}

// From setup(), before anything reads the nav data: the installed set, if it is whole, into PSRAM
// and in use.
inline void boot() {
  const esp_partition_t* p = partition();
  if (!p) {
    logNote("PANEL NAVDATA firmware: no navdata partition");
    return;
  }
  navdata::PackHeader h;
  if (esp_partition_read(p, 0, &h, sizeof(h)) != ESP_OK || !navdata::plausible(h) || sizeof(h) + h.bodyBytes > p->size) {
    logNote("PANEL NAVDATA firmware: none installed");
    return;
  }
  size_t size = sizeof(h) + h.bodyBytes;
  uint32_t started = millis();
  uint8_t* data = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
  if (!data || esp_partition_read(p, 0, data, size) != ESP_OK || !navdata::check(data, size)) {
    free(data);
    installedBad = true;
    logNote("PANEL NAVDATA firmware: the installed set failed its checks");
    return;
  }
  installed = h, installedValid = true;
  if (navdata::builtinNewer(h)) {
    free(data);
    installedShadowed = true;
    logNote("PANEL NAVDATA firmware: newer than the installed %s of %s", h.region, h.airportsDate);
    return;
  }
  navdata::use(data, size);
  logNote("PANEL NAVDATA installed region=\"%s\" airports=%u navaids=%u fixes=%u date=%s bytes=%u ms=%lu", h.region,
          unsigned(h.airports), unsigned(h.navaids), unsigned(h.fixes), h.airportsDate, unsigned(size),
          (unsigned long)(millis() - started));
}

// Positive signs of the ground: a speed that says stopped, and none that says moving. Nothing read
// yet (after a reset in the air, say) is not the ground.
inline bool stopped() {
  bool slowAir = shown.ias && shown.iasKt < 30, fastAir = shown.ias && shown.iasKt >= 30;
  bool slowGround = shown.gs && shown.gsKt < 20, fastGround = shown.gs && shown.gsKt >= 20;
  return (slowAir || slowGround) && !fastAir && !fastGround;
}

inline uint8_t* readCard(size_t size) {
  FILE* f = fopen("/sdcard/navdata/navdata.bin", "rb");
  if (!f) return nullptr;
  uint8_t* data = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
  bool ok = data && fread(data, 1, size, f) == size;
  fclose(f);
  if (!ok || !navdata::check(data, size)) {
    free(data);
    return nullptr;
  }
  return data;
}

// Erases and writes `size` bytes from `data`, the header's sector last, then reads it all back.
inline bool write(const esp_partition_t* p, const uint8_t* data, size_t size) {
  size_t span = (size + sector - 1) / sector * sector;
  if (span > p->size) return false;
  toWrite = uint32_t(size), written = 0;
  if (esp_partition_erase_range(p, 0, sector) != ESP_OK) return false;  // No header: no set, from here on.
  for (size_t at = sector; at < span; at += sector) {
    if (esp_partition_erase_range(p, at, sector) != ESP_OK) return false;
    size_t n = size - at < sector ? size - at : sector;
    if (esp_partition_write(p, at, data + at, n) != ESP_OK) return false;
    written = uint32_t(at + n);
    vTaskDelay(1);  // Each sector stalls the flash for tens of milliseconds: the display between them.
  }
  if (esp_partition_write(p, 0, data, size < sector ? size : sector) != ESP_OK) return false;
  static uint8_t back[512];
  for (size_t at = 0; at < size; at += sizeof(back)) {
    size_t n = size - at < sizeof(back) ? size - at : sizeof(back);
    if (esp_partition_read(p, at, back, n) != ESP_OK || memcmp(back, data + at, n)) return false;
  }
  written = uint32_t(size);
  return true;
}

// Everything that touches the flash, the settings (nvs) included, is done here, on a stack in
// internal memory: the card's task has its stack in PSRAM.
inline void installRun(void*) {
  uint32_t bootAge = millis();
  if (triesAt(cardSet.crc, false) >= mostTries) {  // The panel died in it before.
    phase = Failed;
    logNote("PANEL NAVDATA card: not tried again, %u installs of it did not finish", unsigned(mostTries));
    vTaskDelete(nullptr);
  }
  size_t size = sizeof(navdata::PackHeader) + cardSet.bodyBytes;
  while (!stopped()) {
    if (millis() > windowMs) {
      phase = Late;
      logNote("PANEL NAVDATA card: not installed, the ground was not seen in %lu s", (unsigned long)(windowMs / 1000));
      vTaskDelete(nullptr);
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  const esp_partition_t* p = partition();
  triesAt(cardSet.crc, true);
  phase = Installing;  // The page from here: the card is read first, at about 2 MB/s.
  toWrite = uint32_t(size), written = 0;
  uint8_t* data = p ? readCard(size) : nullptr;
  if (!data) {
    phase = p ? BadFile : Failed;
    logNote(p ? "PANEL NAVDATA card: the set failed its checks as it was read" : "PANEL NAVDATA card: no navdata partition");
    vTaskDelete(nullptr);
  }
  uint32_t started = millis();
  logNote("PANEL NAVDATA installing region=\"%s\" date=%s bytes=%u after %lu ms", cardSet.region, cardSet.airportsDate,
          unsigned(size), (unsigned long)(started - bootAge));
  bool ok = write(p, data, size);
  free(data);
  if (!ok) {
    phase = Failed;
    logNote("PANEL NAVDATA install failed after %lu ms: the firmware's set until a start that installs it",
            (unsigned long)(millis() - started));
    vTaskDelete(nullptr);
  }
  triesClear();
  phase = Restarting;
  logNote("PANEL NAVDATA installed in %lu ms: restarting", (unsigned long)(millis() - started));
  // The blackbox closes its session before the restart, as for USB disk.
  usbdisk::closing = true;
  for (uint32_t waited = 0; !usbdisk::blackboxParked && waited < 5000; waited += 100) vTaskDelay(pdMS_TO_TICKS(100));
  vTaskDelay(pdMS_TO_TICKS(1500));  // The page says so.
  Serial.flush();
  esp_restart();
}

// From the card's task, once the card is mounted: the card's set, and what becomes of it.
inline void fromCard() {
  FILE* f = fopen("/sdcard/navdata/navdata.bin", "rb");
  if (!f) {
    phase = NoFile;
    return;
  }
  navdata::PackHeader h{};
  bool read = fread(&h, 1, sizeof(h), f) == sizeof(h);
  fclose(f);
  if (!read) {
    phase = BadFile;
    logNote("PANEL NAVDATA card: navdata.bin is shorter than its header");
    return;
  }
  cardSet = h;
  Phase next = choose(h, installedValid ? &installed : nullptr);
  if (next == Waiting && millis() > windowMs) next = Late;
  logNote("PANEL NAVDATA card region=\"%s\" date=%s: %s", h.region, h.airportsDate,
          next == BadFile ? "not a whole set" : next == Same ? "installed" : next == Older ? "older than the set in use"
          : next == Late ? "installs at the next start" : "to install on the ground");
  phase = next;
  // Its stack in internal memory, not PSRAM: the flash's erase and write turn the caches off, and the
  // task that asks for them must still reach its stack then (an assert in cache_utils.c otherwise).
  if (next == Waiting && xTaskCreatePinnedToCore(installRun, "navinstall", 6144, nullptr, 1, nullptr, 0) != pdPASS)
    phase = Failed;
}
}  // namespace navinstall
