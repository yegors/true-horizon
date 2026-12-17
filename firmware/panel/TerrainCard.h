#pragma once
// The terrain store on the SD card. A task of its own mounts the card and then reads the
// chunks the flight display asks for, so drawing never waits for the card.
//
// The card is on slot 0 of the P4's SD host, one bit wide (CLK 43, CMD 44, D0 39; DAT1 and
// DAT2 go only to pull-ups). Slot 1 of the same host carries the pod radio's link to the C6,
// which brings the host up from its own task at start-up. So the card is mounted only once
// the radio has answered, the host is never initialised twice at once, and it is never shut
// down, not even when the card fails: that would take the radio down with it.
#include <driver/sdmmc_host.h>
#include <sdmmc_cmd.h>
#include <esp_vfs_fat.h>
#include <diskio_impl.h>
#include <diskio_sdmmc.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <freertos/queue.h>
#include <sys/stat.h>
#include "TerrainPack.h"
#include "NavDataInstall.h"

namespace terraincard {
const char* status = "WAIT";  // WAIT, NO CARD, NO STORE, READY.
uint32_t mountedAt = 0;
QueueHandle_t requests = nullptr;
uint8_t* bounce = nullptr;       // Internal memory the host's DMA reaches.
// A read holds the host about 2 ms, then lets the radio in. Small: the buffer comes from the
// internal DMA memory the display's band copies also need, and there is little of it.
constexpr size_t piece = 4096;

int cardKhz = 0;  // The clock the card runs at, once mounted.
// The card and its drive, for USB disk (UsbDisk.h), which hands the raw sectors to a computer.
sdmmc_card_t card;
char drive[3] = "";
// The card's sectors, moved without asking the heap for anything. The stock driver takes 512 bytes of
// internal DMA memory, in one piece, for every read or write whose buffer is not itself such memory:
// every directory and table sector, and every file read into PSRAM. With the radios up that memory is
// in pieces of a few hundred bytes (9 KB free, the largest 548 bytes, measured as the card mounted),
// the driver said "not enough mem", and the panel ran with no terrain, approaches or recording. So
// those sectors go through one buffer taken at start-up, and nothing is asked for afterwards.
namespace sectors {
// One sector a command, as the stock driver did. The radio shares the card's bus, and what it has to
// send waits in internal memory while a command holds the bus (RadioRoom.h). With four sectors a
// command and 14 KB of that memory left, the panel restarted as the card's stores loaded. Not tried
// again since the bands were made smaller and 78 KB is left.
constexpr unsigned perMove = 1;
uint8_t* buffer = nullptr;
inline bool reachable(const void* p) { return esp_ptr_internal(p) && esp_ptr_dma_capable(p) && !(uintptr_t(p) & 63); }
DSTATUS ready(unsigned char) { return 0; }
DRESULT read(unsigned char, unsigned char* to, uint32_t sector, unsigned count) {
  if (reachable(to)) return sdmmc_read_sectors(&card, to, sector, count) == ESP_OK ? RES_OK : RES_ERROR;
  for (unsigned done = 0; done < count;) {
    unsigned n = count - done < perMove ? count - done : perMove;
    if (sdmmc_read_sectors(&card, buffer, sector + done, n) != ESP_OK) return RES_ERROR;
    memcpy(to + done * 512u, buffer, n * 512u);
    done += n;
  }
  return RES_OK;
}
DRESULT write(unsigned char, const unsigned char* from, uint32_t sector, unsigned count) {
  if (reachable(from)) return sdmmc_write_sectors(&card, from, sector, count) == ESP_OK ? RES_OK : RES_ERROR;
  for (unsigned done = 0; done < count;) {
    unsigned n = count - done < perMove ? count - done : perMove;
    memcpy(buffer, from + done * 512u, n * 512u);
    if (sdmmc_write_sectors(&card, buffer, sector + done, n) != ESP_OK) return RES_ERROR;
    done += n;
  }
  return RES_OK;
}
DRESULT control(unsigned char, unsigned char command, void* out) {
  switch (command) {
    case CTRL_SYNC: return RES_OK;
    case GET_SECTOR_COUNT: *static_cast<LBA_t*>(out) = LBA_t(card.csd.capacity); return RES_OK;
    case GET_SECTOR_SIZE: *static_cast<WORD*>(out) = WORD(card.csd.sector_size); return RES_OK;
    case CTRL_TRIM: return RES_OK;  // Freed sectors are left as they are.
    default: return RES_ERROR;
  }
}
const ff_diskio_impl_t driver = {ready, ready, read, write, control};
}  // namespace sectors
bool mount() {
  if (sdmmc_host_init() != ESP_OK) return false;  // ESP_OK as well when the radio brought it up.
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.clk = GPIO_NUM_43;
  slot.cmd = GPIO_NUM_44;
  slot.d0 = GPIO_NUM_39;
  slot.d1 = slot.d2 = slot.d3 = slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
  slot.width = 1;
  slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
  if (sdmmc_host_init_slot(SDMMC_HOST_SLOT_0, &slot) != ESP_OK) return false;
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.slot = SDMMC_HOST_SLOT_0;
  host.max_freq_khz = SDMMC_FREQ_DEFAULT;  // 20 MHz.
  host.flags = SDMMC_HOST_FLAG_1BIT;
  if (sdmmc_card_init(&host, &card) != ESP_OK) return false;
  cardKhz = card.real_freq_khz;
  BYTE number = 0xff;
  if (ff_diskio_get_drive(&number) != ESP_OK || number == 0xff) return false;
  if (card.csd.sector_size != 512 || !sectors::buffer) return false;
  ff_diskio_register(number, &sectors::driver);
  char* name = drive;
  name[0] = char('0' + number), name[1] = ':', name[2] = 0;
  // Every open row of the store (terrainpack::openRows), and room for the obstacle and runway
  // tables and a file coming in over USB. The tables live in PSRAM.
  static_assert(terrainpack::openRows + 4 <= 16, "Room for every open row file");
  esp_vfs_fat_conf_t conf = {"/sdcard", name, 16};
  FATFS* fs = nullptr;
  if (esp_vfs_fat_register_cfg(&conf, &fs) != ESP_OK) return false;
  return f_mount(fs, name, 1) == FR_OK;
}
// Where a slow read spends its time: opening the row's file, and the longest piece.
uint32_t pieceAt = 0, pieceWorst = 0, openMicros = 0;
void pause() {
  uint32_t now = micros();
  if (now - pieceAt > pieceWorst) pieceWorst = now - pieceAt;
  vTaskDelay(1);
  pieceAt = micros();
}
// A sealed store's table, index or heights failed their checksum (terrainpack::faulty): TERRAIN FAIL, once.
void noteFault() {
  if (!terrainpack::faulty || __atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE)) return;
  terrain::storeFault = terrainpack::faulty;
  __atomic_store_n(&terrain::storeFailed, true, __ATOMIC_RELEASE);
  logNote("PANEL TERRAIN store=bad sum=\"%s\"", terrainpack::faulty);
}
// What this task last read into each slot of the display's cache, as only it knows: the slot's own
// level, row and column may be moved by the display before its heights are, and the phone must
// never be sent one chunk's heights under another's name.
struct Held {
  int level = -1;
  long row = 0, col = 0;
  bool land = false;
  uint32_t sum = 0;  // Its heights' CRC-32, from a sealed store's sums; 0 when not known.
};
Held held[terrain::cachedChunks];
void readChunk(terrain::Chunk* c) {
  Held& h = held[c - terrain::cache];
  h.level = -1;
  uint32_t t = micros();
  terrainpack::rowFile(c->level, c->row);
  openMicros = micros() - t;
  pieceWorst = 0;
  pieceAt = micros();
  uint32_t sum = 0;
  switch (terrainpack::read(c->level, c->row, c->col, c->heights, bounce, piece, pause, &sum)) {
    case terrainpack::Read: h = {c->level, c->row, c->col, true, sum}; terrain::settle(c, true); break;
    case terrainpack::Water: h = {c->level, c->row, c->col, false, 0}; terrain::settle(c, false); break;
    case terrainpack::Failed: __atomic_store_n(&c->state, uint8_t(terrain::Empty), __ATOMIC_RELEASE); break;
  }
}
// ---- The phone's ground (PhoneLink.h, ground) ----------------------------------------------------
// Set by the sketch: the phone's work, done here between the display's reads (phonelink::ground::work:
// 0 nothing to do, 1 a chunk made, 2 chunks wanted that must wait).
int (*phoneWork)(uint32_t now, bool displayQuiet) = nullptr;
uint32_t storeTag = 0;  // Which store is on the card, for the phone. 0 until it is open.
// The two tables' files as the phone fetches them, measured when they are loaded: the drawing loop,
// which serves packs, must not wait on the card to learn their size.
uint32_t runwayFileBytes = 0, obstacleFileBytes = 0, obstacleGeneration = 0;
inline uint32_t fileBytes(const char* path) {
  struct stat st;
  return stat(path, &st) == 0 && st.st_size > 16 ? uint32_t(st.st_size) : 0;
}
// The display has asked for a chunk while the phone's was being read: it goes first.
bool displayWaiting() { return requests && uxQueueMessagesWaiting(requests) > 0; }
// One chunk for the phone: from the display's cache when it holds it, else from the card when
// `cardToo`. phonewire::GroundKind: 0 heights, 1 water, 2 failed; 255 when it is on the card only.
// `sum`: the heights' CRC-32 when a sealed store's sums gave it, else 0.
uint8_t readForPhone(int level, long row, long col, int16_t* out, bool cardToo, bool& card, uint32_t& sum) {
  card = false;
  sum = 0;
  for (int i = 0; i < terrain::cachedChunks; i++) {
    const Held& h = held[i];
    if (h.level != level || h.row != row || h.col != col) continue;
    if (!h.land) return 1;
    memcpy(out, terrain::cache[i].heights, terrainpack::chunkBytes);
    sum = h.sum;
    return 0;
  }
  if (__atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE)) return 2;
  if (!cardToo) return 255;
  card = true;
  pieceWorst = 0;
  pieceAt = micros();
  terrainpack::Result r = terrainpack::read(level, row, col, out, bounce, piece, pause, &sum);
  noteFault();
  return r == terrainpack::Read ? 0 : r == terrainpack::Water ? 1 : 2;
}
// Called by the flight display, on the drawing core: queue the chunk and return at once.
void request(terrain::Chunk* c) {
  __atomic_store_n(&c->state, uint8_t(terrain::Loading), __ATOMIC_RELEASE);
  if (xQueueSend(requests, &c, 0) != pdTRUE) __atomic_store_n(&c->state, uint8_t(terrain::Empty), __ATOMIC_RELEASE);
}
// terrain/obstacles.bin into PSRAM, in place of any loaded before (which is kept: the worker may
// still be reading it).
unsigned obstacleCount = 0;
volatile bool reloadObstacles = false;  // A new file, from CardUpload.h.
// While the screen goes out over USB ('!'), which a line from this task would break.
volatile bool quiet = false;
void loadObstacles() {
  unsigned n = 0;
  const void* data = terrainpack::loadObstacles(n);
  if (!data) return;
  obstacleCount = n;
  char path[64];
  snprintf(path, sizeof(path), "/sdcard/%s", terrainpack::obstaclePath);
  obstacleFileBytes = fileBytes(path);
  storage::report.tablesInTerrain[0] = !strncmp(terrainpack::obstaclePath, "terrain/", 8);
  storage::report.obstaclesDate[0] = 0;
  if (FILE* info = fopen("/sdcard/obstacles/info.txt", "r")) {
    char line[64];
    while (fgets(line, sizeof(line), info)) sscanf(line, "dof %11s", storage::report.obstaclesDate);
    fclose(info);
  }
  obstacleGeneration++;
  auto* set = new terrain::Obstacles{static_cast<const terrain::Obstacle*>(data), n};
  __atomic_store_n(&terrain::obstacleSet, set, __ATOMIC_RELEASE);
}
// airspace/airspace.bin, whole, into PSRAM (Airspace.h). One loaded before is kept, like the
// obstacles: the display may still be drawing from it.
unsigned airspaceCount = 0;
volatile bool reloadAirspace = false;  // A new file, from CardUpload.h.
void airspacePause() {
  vTaskDelay(1);  // The radio shares the host.
}
void loadAirspace() {
  const airspace::Store* s = airspace::load("/sdcard", terrain::mapMalloc, airspacePause);
  if (!s) return;
  airspaceCount = s->count;
  airspace::publish(s);
}
// What is on the card, for Settings, Storage (StorageReport.h): the card's size, what is free, and each
// folder's files and bytes. A directory entry carries its file's size, so nothing is opened: the
// whole store of some 750 files is a few dozen sectors. One folder under another, three deep at most.
namespace census {
constexpr int depthMost = 3;
FF_DIR dirs[depthMost];
FILINFO entry;
char path[160];
void folder(size_t used, int depth, uint64_t& bytes, uint32_t& files) {
  if (f_opendir(&dirs[depth], path) != FR_OK) return;
  while (f_readdir(&dirs[depth], &entry) == FR_OK && entry.fname[0]) {
    if (!(entry.fattrib & AM_DIR)) {
      bytes += entry.fsize;
      files++;
    } else if (depth + 1 < depthMost) {
      int n = snprintf(path + used, sizeof(path) - used, "/%s", entry.fname);
      if (n > 0 && used + size_t(n) < sizeof(path)) folder(used + n, depth + 1, bytes, files);
      path[used] = 0;
    }
  }
  f_closedir(&dirs[depth]);
  vTaskDelay(1);  // The radio shares the bus.
}
void take() {
  storage::Report r = storage::report;  // What the stores said of themselves stays.
  for (int i = 0; i < storage::parts; i++) r.bytes[i] = r.files[i] = 0;
  uint64_t total = 0, free = 0;
  if (esp_vfs_fat_info("/sdcard", &total, &free) == ESP_OK) r.totalBytes = total, r.freeBytes = free;
  snprintf(path, sizeof(path), "%s", drive);
  size_t root = strlen(path);
  if (f_opendir(&dirs[0], path) == FR_OK) {
    static const char* const names[] = {"terrain", "approach", "airspace", "LOGS", "navdata", "obstacles", "aircraft"};  // storage::Part's order.
    static_assert(sizeof(names) / sizeof(*names) == storage::Other, "a folder for each part but Other");
    while (f_readdir(&dirs[0], &entry) == FR_OK && entry.fname[0]) {
      int part = storage::Other;
      for (int i = 0; i < storage::Other; i++)
        if (!strcasecmp(entry.fname, names[i])) part = i;
      if (!(entry.fattrib & AM_DIR)) {
        r.bytes[storage::Other] += entry.fsize;
        r.files[storage::Other]++;
        continue;
      }
      int n = snprintf(path + root, sizeof(path) - root, "/%s", entry.fname);
      if (n > 0 && root + size_t(n) < sizeof(path)) folder(root + n, 1, r.bytes[part], r.files[part]);
      path[root] = 0;
    }
    f_closedir(&dirs[0]);
  }
  r.card = r.measured = true;
  storage::report = r;
}
}  // namespace census
void run(void*) {
  uint32_t started = millis();
  while (!readPodStatus().radioReadyAt && millis() - started < 8000) vTaskDelay(pdMS_TO_TICKS(50));
  if (!bounce || !mount()) {
    navinstall::phase = navinstall::NoCard;
    status = "NO CARD";
    logNote("PANEL TERRAIN card=none");
    usbdisk::terrainParked = true;
    vTaskDelete(nullptr);
  }
  navinstall::fromCard();  // Airports, navaids and fixes: their own folder, installed into the flash.
  profiles::scan("/sdcard");  // The aircraft profiles in aircraft/, for Settings, Aircraft.
  // Approaches are their own file: they work without the terrain store.
  bool approaches = approachpack::open("/sdcard");
  if (approaches) {
    storage::Report& r = storage::report;
    r.approachAirports = approachpack::pack.count;
    snprintf(r.faaCycle, sizeof(r.faaCycle), "%s", approachpack::pack.header.faaCycle);
    snprintf(r.capEdition, sizeof(r.capEdition), "%s", approachpack::pack.header.capEdition);
    snprintf(r.approachBuilt, sizeof(r.approachBuilt), "%s", approachpack::pack.header.built);
  }
  logNote("PANEL APPROACH %s airports=%u cifp=%s cap=%s", approaches ? "ok" : "none", unsigned(approachpack::pack.count),
          approachpack::pack.header.faaCycle, approachpack::pack.header.capEdition);
  if (!terrainpack::open("/sdcard")) {
    // An info.txt that is not a store this panel reads is a store that fails its checks.
    FILE* info = fopen("/sdcard/terrain/info.txt", "r");
    bool bad = info != nullptr;
    if (bad) {
      fclose(info);
      terrain::storeFault = "the store's description";
      __atomic_store_n(&terrain::storeFailed, true, __ATOMIC_RELEASE);
    }
    status = "NO STORE";
    census::take();
    logNote(bad ? "PANEL TERRAIN card=ok store=bad" : "PANEL TERRAIN card=ok store=none");
    usbdisk::terrainParked = true;  // Never reads the card again.
    usbdisk::cardMounted = true;
    vTaskDelete(nullptr);
  }
  terrain::base = terrainpack::store.base;
  unsigned runways = 0;
  terrain::runways = static_cast<const terrain::Runway*>(terrainpack::loadRunways(runways));  // Into PSRAM.
  terrain::runwayCount = runways;
  char runwayFile[64];
  snprintf(runwayFile, sizeof(runwayFile), "/sdcard/%s", terrainpack::runwayPath);
  runwayFileBytes = runways ? fileBytes(runwayFile) : 0;
  storage::report.tablesInTerrain[1] = !strncmp(terrainpack::runwayPath, "terrain/", 8);
  loadObstacles();
  loadAirspace();
  storage::report.terrain = true;
  storage::report.baseArcsec = terrainpack::store.base;
  storage::report.levels = terrainpack::store.levels;
  storage::report.tiles = terrainpack::store.tiles;
  snprintf(storage::report.built, sizeof(storage::report.built), "%s", terrainpack::store.built);
  storage::report.obstacles = obstacleCount;
  storage::report.runways = runways;
  storage::report.obstacleBytes = obstacleFileBytes;
  storage::report.runwayBytes = runwayFileBytes;
  census::take();
  mountedAt = millis();
  status = "READY";
  usbdisk::cardMounted = true;
  logNote("PANEL TERRAIN card=ok khz=%d store=%.0fs levels=%d tiles=%u built=%s sums=%s runways=%u obstacles=%u airspace=%u at=%lu",
                cardKhz, terrainpack::store.base, terrainpack::store.levels, terrainpack::store.tiles,
                terrainpack::store.built, terrainpack::store.sealed ? "crc32" : "none", runways, obstacleCount,
                airspaceCount, (unsigned long)mountedAt);
  terrain::sealed = terrainpack::store.sealed;
  terrain::checkStore = terrainpack::checkTables;
  {
    // The store's name for the phone: its description, and a sealed store's list of files. Another
    // store on the card has another, and the phone keeps the chunks of each apart.
    const terrainpack::Store& st = terrainpack::store;
    uint32_t tag = checksum32(&st.base, sizeof(st.base));
    tag = checksum32(&st.levels, sizeof(st.levels), tag);
    tag = checksum32(st.built, sizeof(st.built), tag);
    tag = checksum32(&st.tiles, sizeof(st.tiles), tag);
    tag = checksum32(&st.sealed, sizeof(st.sealed), tag);
    if (terrainpack::listed) tag = checksum32(terrainpack::listed, size_t(terrainpack::listedCount) * 8, tag);
    __atomic_store_n(&storeTag, tag ? tag : 1u, __ATOMIC_RELEASE);
  }
  noteFault();  // A table that failed its sum.
  __atomic_store_n(&terrain::fetch, &request, __ATOMIC_RELEASE);  // The display may ask from now on.
  uint32_t reported = millis(), displayAskedAt = 0;
  int phone = 0;
  for (;;) {
    // USB disk: the card is going to a computer. Off it for good: the panel restarts after.
    if (usbdisk::closing) {
      usbdisk::terrainParked = true;
      for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }
    terrain::Chunk* c = nullptr;
    // The display's reads first, always. The phone's between them: at once after a chunk made, soon
    // when some must wait, and the usual quarter second when it wants nothing.
    // A tick at least: the terrain worker below this task gets the core between two chunks.
    TickType_t wait = phone == 1 ? 1 : pdMS_TO_TICKS(phone == 2 ? 20 : 250);
    if (xQueueReceive(requests, &c, wait) != pdTRUE) {
      c = nullptr;
      uint32_t now = millis();
      if (phoneWork && !usbdisk::closing) {
        // The phone's work below everything else on this core while it lasts: the attitude
        // sensor, the radios and the display's terrain builder all come first. The card is read
        // as before; it is the packing that would otherwise hold them up.
        UBaseType_t was = uxTaskPriorityGet(nullptr);
        vTaskPrioritySet(nullptr, tskIDLE_PRIORITY);
        phone = phoneWork(now, !displayAskedAt || now - displayAskedAt >= 500);
        vTaskPrioritySet(nullptr, was);
      } else {
        phone = 0;
      }
    } else {
      displayAskedAt = millis();
      if (!displayAskedAt) displayAskedAt = 1;
      uint32_t t = micros();
      readChunk(c);
      noteFault();
      t = micros() - t;
      if (t > 400000 && !quiet && !usbdisk::closing)
        logNote("PANEL TERRAIN slow read L%d %ld,%ld %lu ms open_ms=%lu piece_worst_ms=%lu", c->level, c->row,
                      c->col, (unsigned long)(t / 1000), (unsigned long)(openMicros / 1000),
                      (unsigned long)(pieceWorst / 1000));
    }
    if (storage::refresh) {
      storage::refresh = false;
      storage::report.obstacles = obstacleCount;
      storage::report.obstacleBytes = obstacleFileBytes;
      census::take();
    }
    if (reloadObstacles) {
      reloadObstacles = false;
      loadObstacles();
      noteFault();
      logNote("PANEL TERRAIN obstacles=%u reloaded", obstacleCount);
    }
    if (reloadAirspace) {
      reloadAirspace = false;
      loadAirspace();
      logNote("PANEL TERRAIN airspace=%u reloaded", airspaceCount);
    }
    if (millis() - reported >= 10000 && !quiet) {
      reported = millis();
      // Per build on the worker: the windows, the vertices and the lists. Per frame drawn with
      // terrain: turning the mesh to the attitude and sorting it, and the fill of every band.
      uint32_t frames = terrain::timedFrames ? terrain::timedFrames : 1, builds = terrain::builds ? terrain::builds : 1;
      Serial.printf("PANEL TERRAIN reads=%lu fails=%lu checked=%lu rereads=%lu mb=%.1f active=%d level=%d..%d triangles=%d drawn=%d runways=%d "
                    "obstacles=%d masts=%d "
                    "build_ms=%.2f build_worst_ms=%.1f builds=%lu place_ms=%.2f fill_ms=%.2f frames=%lu\n"
                    "PANEL TERRAIN parts refresh_ms=%.2f vertex_ms=%.2f list_ms=%.2f band_fill_ms=%.2f filled=%lu "
                    "kpixels=%lu internal_kb=%u largest_kb=%u dma_kb=%u\n",
                    (unsigned long)terrainpack::reads, (unsigned long)terrainpack::failures,
                    (unsigned long)terrainpack::checked, (unsigned long)terrainpack::rereads,
                    terrainpack::bytesRead / 1e6f, terrain::active, terrain::fineLevel, terrain::coarseLevel,
                    terrain::triangleCount, terrain::drawnTriangles, terrain::runwaysShown, terrain::obstaclesShown,
                    terrain::mastCount,
                    terrain::buildMicros / 1000.f / builds, terrain::buildWorstMicros / 1000.f, (unsigned long)terrain::builds,
                    terrain::placeMicros / 1000.f / frames, terrain::drawMicros / 1000.f / frames,
                    (unsigned long)terrain::timedFrames, terrain::refreshMicros / 1000.f / builds,
                    terrain::vertexMicros / 1000.f / builds, terrain::listMicros / 1000.f / builds,
                    terrain::fillMicros / 1000.f / frames, (unsigned long)(terrain::filled / frames),
                    (unsigned long)(terrain::pixels / frames / 1000),
                    unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                    unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
                    unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) / 1024));
      // The glide's share of the worker: a whole sweep (the fields and the area), the most one
      // request spent on it, and the ground heights a sweep read.
      if (glide::sweeps)
        Serial.printf("PANEL GLIDE sweeps=%lu sweep_ms=%.2f request_worst_ms=%.2f samples=%lu\n", (unsigned long)glide::sweeps,
                      glide::sweepMicros / 1000.f / glide::sweeps, glide::sweepWorstMicros / 1000.f,
                      (unsigned long)(glide::sweepSamples / glide::sweeps));
      glide::sweepMicros = glide::sweepWorstMicros = glide::sweeps = glide::sweepSamples = 0;
      terrain::buildWorstMicros = terrain::buildMicros = terrain::builds = terrain::refreshMicros = terrain::vertexMicros = terrain::listMicros = 0;
      terrain::placeMicros = terrain::drawMicros = terrain::timedFrames = 0;
      terrain::fillMicros = terrain::filled = terrain::pixels = 0;
    }
  }
}
// The second core fills every other strip of the terrain in each band, while the drawing core
// fills the rest, and waits for it. Above the card and the worker.
TaskHandle_t helper = nullptr;
SemaphoreHandle_t helperDone = nullptr;
void helperRun(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    terrain::fillStrips(terrain::helped, 0);
    xSemaphoreGive(helperDone);
  }
}
void helpStart(int l, int t, int r, int b) {
  terrain::helped = {l, t, r, b, 0, 0};
  xTaskNotifyGive(helper);
}
void helpWait() {
  xSemaphoreTake(helperDone, portMAX_DELAY);
}
// The worker: each frame's request, the newest only, worked out on the second core while the
// drawing core draws the frame before. Below the fill and the card, which it gives way to.
QueueHandle_t work = nullptr;
void post(const terrain::Request& q) {
  xQueueOverwrite(work, &q);
}
// Each request's parts (terrain::part): how long each took, and once the request has run 100 ms a tick's
// pause between them, so the idle task has its turn and the task watchdog is fed however long a request runs.
// One that runs 2 s says where it is then, in the lines a restart keeps; one over a second says its parts
// after.
struct PartTime {
  const char* name;
  uint32_t micros;
};
constexpr int partsKept = 12;
constexpr uint32_t pauseAfterMicros = 100000, tellAtMicros = 2000000, slowMicros = 1000000;
PartTime partTimes[partsKept];
int partCount = 0;
const char* partNow = nullptr;
uint32_t requestAt = 0, partAt = 0, pausedAt = 0;
bool toldLong = false;
void endPart(uint32_t now) {
  if (!partNow) return;
  int i = 0;
  while (i < partCount && partTimes[i].name != partNow) i++;
  if (i == partCount && partCount < partsKept) partTimes[partCount++] = {partNow, 0};
  if (i < partCount) partTimes[i].micros += now - partAt;
  partAt = now;
}
void onPart(const char* name) {
  uint32_t now = micros();
  endPart(now);
  partNow = name;
  if (!toldLong && now - requestAt >= tellAtMicros) {
    toldLong = true;
    logNote("PANEL TERRAIN a request has run %lu ms, now in its %s",
            (unsigned long)((now - requestAt) / 1000), name);
  }
  if (now - pausedAt >= pauseAfterMicros) {
    vTaskDelay(1);
    pausedAt = micros();
  }
}
void workRun(void*) {
  for (;;) {
    terrain::Request q;
    if (xQueueReceive(work, &q, portMAX_DELAY) != pdTRUE) continue;
    partCount = 0;
    partNow = "start";
    toldLong = false;
    requestAt = partAt = pausedAt = micros();
    terrainWork(q);
    uint32_t now = micros();
    endPart(now);
    partNow = nullptr;
    if (now - requestAt > slowMicros && !quiet) {
      char parts[200];
      int used = 0;
      for (int i = 0; i < partCount && used < int(sizeof(parts)) - 24; i++)
        used += snprintf(parts + used, sizeof(parts) - used, "%s%s %lu", i ? ", " : "", partTimes[i].name,
                         (unsigned long)(partTimes[i].micros / 1000));
      logNote("PANEL TERRAIN slow request %lu ms, its parts in ms: %s",
              (unsigned long)((now - requestAt) / 1000), parts);
    }
    vTaskDelay(1);
  }
}
// From setup(), once the pod radio has been started.
void begin() {
  // The reads' buffer now, while internal memory is still in large pieces. Taken after the radios
  // were up, with the phone's network beside the pod's, no block of 4 KB was left and the card was
  // never mounted (PANEL TERRAIN card=none with a card in the slot).
  bounce = static_cast<uint8_t*>(heap_caps_aligned_alloc(64, piece, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
  sectors::buffer = static_cast<uint8_t*>(heap_caps_aligned_alloc(64, sectors::perMove * 512, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
  requests = xQueueCreate(48, sizeof(terrain::Chunk*));
  // Above the worker, which would otherwise keep it from the card: its reads wait on the card,
  // not the processor.
  // Its stack in PSRAM too: it waits on the card and never writes the flash.
  if (requests) xTaskCreatePinnedToCoreWithCaps(run, "terrain", 6144, nullptr, 2, nullptr, 0, MALLOC_CAP_SPIRAM);
  work = xQueueCreate(1, sizeof(terrain::Request));
  // Just above the idle task: it takes whatever the second core has spare, sleeping a tick after
  // each request, and between its parts once one has run 100 ms (onPart), so the idle task has its turn. Not
  // at the idle task's own level: that task waits for an interrupt each turn, and would take half of the
  // worker's.
  if (work && xTaskCreatePinnedToCoreWithCaps(workRun, "terrain_work", 8192, nullptr, 1, nullptr, 0,
                                              MALLOC_CAP_SPIRAM) == pdPASS) {
    terrain::partHook = onPart;
    terrain::post = post;
  }
  helperDone = xSemaphoreCreateBinary();
  // Its stack in PSRAM: internal memory is short, and the fill keeps its work in registers.
  if (helperDone &&
      xTaskCreatePinnedToCoreWithCaps(helperRun, "terrain_fill", 4096, nullptr, 3, &helper, 0, MALLOC_CAP_SPIRAM) == pdPASS) {
    terrain::helpStart = helpStart;
    terrain::helpWait = helpWait;
  }
}
}  // namespace terraincard
