#pragma once
// The blackbox on the panel itself: the ring in PSRAM, the session files on the SD card, the
// crash trail in low-power memory, the core dump, and the USB stream and download.
//
// On the card, each session is a file in LOGS named by when it started and its number,
// LOGS/2025-01-01_1200Z_123.BIN, numbered on from the highest there (Blackbox.h, fileName). It opens
// as LOGS/00000123.BIN, the date not yet known, and is renamed once the GPS has given it; a crash's
// core dump is kept beside the session it ended, under its name and ending .CORE. LOGS/INDEX.DAT
// holds a 64-byte summary per session (Blackbox.h), so the list opens at once. When the card
// has less than 2 GB free the oldest sessions are deleted at start-up; nothing outside LOGS is
// ever touched.
//
// A task of its own writes the file, about once a second in 4 KB pieces, and syncs it every
// five seconds, so a power cut loses at most the last few seconds. It waits for the terrain
// task to mount the card: they share it, and the SD host with the pod radio.
//
// USB, in serviceUsb():
//   R            stream every record live as GBX lines, at the present baud; R again stops it
//   R<baud>\n    the same at 460800 (the panel answers, then changes baud)
//   l            the recorder's state and the recent sessions, as PANEL BBOX lines
//   K            mark this moment in the log
//   Y<n>[,<baud>[,<offset>]]\n   send session n's file as GBF lines; tools/blackbox.py pull
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <esp_system.h>
#include <esp_core_dump.h>
#include <esp_partition.h>
#include <esp_vfs_fat.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_cache.h>

namespace blackboxcard {
using namespace blackbox;

// Set while the recording task writes or syncs the card: the display's underrun check notes it (panel.ino).
volatile bool cardBusy = false;
constexpr uint32_t ringBytes = 1024 * 1024;  // About five minutes at the usual rates.
constexpr size_t piece = 4096;               // One card write: the host is busy about 2 ms.
constexpr uint64_t minimumFreeBytes = 2ull << 30;
constexpr int indexSlots = 512;
uint8_t* header = nullptr;  // The self-description, built once, PSRAM.

// ---- The crash trail ------------------------------------------------------------------------------
// The last lines logged and how long the session had run, in memory that keeps its contents
// through a crash, a watchdog or a brownout reset (not a power-off). The next start reads it.
struct Trail {
  uint32_t magic, session, seconds;
  uint32_t restarts;  // Since power-on, not asked for (BootInfo).
  uint32_t next;
  char lines[6][64];
  Unrecorded unrecorded;  // Restarts since power-on that no session has recorded (Blackbox.h).
  uint32_t crc;
};
constexpr uint32_t trailMagic = 0x334C5254;  // "TRL3"
RTC_NOINIT_ATTR Trail trailMemory;
portMUX_TYPE trailLock = portMUX_INITIALIZER_UNLOCKED;
uint32_t trailCrc(const Trail& t) {
  return crc32(reinterpret_cast<const uint8_t*>(&t), offsetof(Trail, crc));
}
void keepLine(const char* line) {
  if (!strncmp(line, "PANEL ", 5)) line += 5;
  portENTER_CRITICAL(&trailLock);
  Trail& t = trailMemory;
  char* slot = t.lines[t.next % 6];
  strncpy(slot, line, 63);
  slot[63] = 0;
  t.next = (t.next + 1) % 6;
  t.crc = trailCrc(t);
  portEXIT_CRITICAL(&trailLock);
}
// Once a second from the loop.
void tick(uint32_t now) {
  portENTER_CRITICAL(&trailLock);
  trailMemory.seconds = now / 1000;
  trailMemory.session = session;
  trailMemory.crc = trailCrc(trailMemory);
  portEXIT_CRITICAL(&trailLock);
}

// ---- The log across a restart ---------------------------------------------------------------------
// Blackbox.h, "The log's last seconds". Ten times a second the loop copies what is new to the buffer, sees it out
// of the cache into the memory itself, and writes down how far it has got.
RTC_NOINIT_ATTR Held heldMemory;
uint8_t* bounce = nullptr;   // Internal memory the card's DMA reaches.
uint8_t* heldLog = nullptr;  // The buffer. Until this session has its file it holds the last one's.
Held salvaged{};             // What is in it from the session before; no bytes: nothing.
const char* heldLost = nullptr;  // Why there is nothing, when there should have been.
volatile uint64_t syncedRing = none;  // What the card has for certain: a place in the ring, and in the file.
volatile uint32_t syncedBytes = 0;
portMUX_TYPE syncLock = portMUX_INITIALIZER_UNLOCKED;
void markSynced() {
  uint64_t at;
  {
    Guard g;
    at = ring.card;
  }
  portENTER_CRITICAL(&syncLock);
  syncedRing = at;
  syncedBytes = uint32_t(cardBytes);
  portEXIT_CRITICAL(&syncLock);
}
void holdLog(uint32_t now) {
  static uint32_t last = 0, count = 0, crc = 0;
  static uint64_t from = none;
  if (!heldLog || !session || now - last < 100) return;
  last = now;
  uint64_t synced, head, tail;
  uint32_t bytes;
  portENTER_CRITICAL(&syncLock);
  synced = syncedRing, bytes = syncedBytes;
  portEXIT_CRITICAL(&syncLock);
  {
    Guard g;
    head = ring.head, tail = ring.tail;
  }
  // A card that has fallen this far behind is in trouble the log tells of; nothing is held for it.
  if (synced == none || synced < tail || head - synced > heldCapacity) return;
  if (from != synced) {  // The card has more: what is held starts again from there.
    heldMemory.magic = 0;
    from = synced, count = crc = 0;
  }
  uint32_t had = count;
  uint8_t some[28 * 8];
  while (count < uint32_t(head - from)) {
    uint32_t n = uint32_t(head - from) - count;
    if (n > sizeof(some)) n = sizeof(some);
    detail::copyOut(from + count, some, n);  // Behind the ring's newest and ahead of its oldest: nothing writes here.
    heldPut(heldLog, count, some, n);
    crc = esp_rom_crc32_le(crc, some, n);
    count += n;
  }
  if (count == had) return;
  uint32_t first = heldPlace(had) & ~63u, end = (heldPlace(count - 1) + 64) & ~63u;
  esp_cache_msync(heldLog + first, end - first, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
  Held h{};
  h.magic = heldMagic, h.session = session, h.memory = heldLog, h.count = count, h.fileBytes = bytes, h.dataCrc = crc;
  snprintf(h.file, sizeof(h.file), "%s", currentFile);
  h.crc = heldCrc(h);
  heldMemory = h;
}
// At the start: the buffer, and what the session before left in it.
void takeHeld() {
  heldLog = static_cast<uint8_t*>(heap_caps_aligned_alloc(64, heldBytes, MALLOC_CAP_SPIRAM));
  const Held& h = heldMemory;
  if (heldLog && h.magic == heldMagic) {
    static char why[96];
    if (heldSound(h, heldLog))
      salvaged = h;
    else {
      snprintf(why, sizeof(why), "session %lu, %lu bytes at %p, now %p", (unsigned long)h.session, (unsigned long)h.count, h.memory,
               heldLog);
      heldLost = why;
    }
  }
  heldMemory.magic = 0;
}
// Into the file of the session that ended, from where the card had it for certain. Once the card is in, before
// that file is given its name and before this session has a number, from when the buffer is its own.
void putSalvage() {
  if (!salvaged.count) return;
  char path[13 + sizeof(salvaged.file)];
  snprintf(path, sizeof(path), "/sdcard/LOGS/%s", salvaged.file);
  int fd = open(path, O_WRONLY);
  bool ok = fd >= 0 && lseek(fd, off_t(salvaged.fileBytes), SEEK_SET) == off_t(salvaged.fileBytes);
  for (uint32_t done = 0; ok && done < salvaged.count;) {
    uint32_t n = salvaged.count - done < piece ? salvaged.count - done : piece;
    heldGet(heldLog, done, bounce, n);
    ok = write(fd, bounce, n) == ssize_t(n);
    done += n;
  }
  if (fd >= 0) ok = !fsync(fd) && ok, close(fd);
  logNote("PANEL BBOX the last %lu bytes of session %lu %s", (unsigned long)salvaged.count, (unsigned long)salvaged.session,
          ok ? "kept through the restart and added to its file" : "could not be added to its file");
  salvaged.count = 0;
}

const char* reasonName(uint8_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_USB: return "USB";
    case ESP_RST_JTAG: return "JTAG";
    case ESP_RST_PWR_GLITCH: return "power glitch";
    case ESP_RST_CPU_LOCKUP: return "CPU lockup";
    default: return "unknown";
  }
}
// How the session before ended, from how this one started.
End endFor(uint8_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return PowerOff;
    case ESP_RST_BROWNOUT:
    case ESP_RST_PWR_GLITCH: return Brownout;
    case ESP_RST_PANIC:
    case ESP_RST_CPU_LOCKUP: return Crash;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return Watchdog;
    case ESP_RST_SW: return Restart;
    case ESP_RST_EXT:
    case ESP_RST_USB:
    case ESP_RST_JTAG: return Reset;
    default: return Unknown;
  }
}

// ---- Start-up: before anything else is logged ------------------------------------------------------
bool corePending = false;
uint32_t storedBoots = 0, storedCrashes = 0, storedBrownouts = 0;
void begin() {
  // Taken here, first, while internal memory is whole: once the radios are up no 4 KB block is left
  // (see terraincard::begin), and the recorder then kept its minutes in memory only.
  bounce = static_cast<uint8_t*>(heap_caps_aligned_alloc(64, piece, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
  uint8_t* memory = static_cast<uint8_t*>(heap_caps_malloc(ringBytes, MALLOC_CAP_SPIRAM));
  header = static_cast<uint8_t*>(heap_caps_malloc(headerCapacity, MALLOC_CAP_SPIRAM));
  if (!memory || !header) return;  // Without PSRAM there is no blackbox; the panel runs on.
  takeHeld();  // What the session before had not got onto the card.
  blackbox::begin(memory, ringBytes);

  BootInfo& b = boot;
  b.reason = uint8_t(esp_reset_reason());
  b.previousEnd = endFor(b.reason);
  Trail& t = trailMemory;
  static char lastLines[6][64];  // Oldest first: what the last session said before it ended badly.
  int lastCount = 0;
  static Unrecorded carried{};  // Ends before the last one that no session recorded.
  if (t.magic == trailMagic && t.crc == trailCrc(t)) {
    if (b.previousEnd != PowerOff && t.unrecorded.count <= Unrecorded::kept) carried = t.unrecorded;
    b.previousSession = t.session;
    if (b.previousEnd != PowerOff) b.restarts = t.restarts + abnormal(b.previousEnd);
    b.previousSeconds = t.seconds;
    if (abnormal(b.previousEnd)) {
      for (int i = 0; i < 6; i++) {
        const char* line = t.lines[(t.next + i) % 6];
        if (*line) memcpy(lastLines[lastCount++], line, 64);
      }
      if (lastCount) strncpy(b.lastWords, lastLines[lastCount - 1], sizeof(b.lastWords) - 1);
    }
  }
  // Where the loop was (PanelState.h): its frame's part, or its step.
  static char where[280] = "";
  if (abnormal(b.previousEnd) && loopWhere.magic == loopWhereMagic)
    snprintf(where, sizeof(where),
             "frame %lu, step %d, part %d; loop last stepped at %lu ms, the other core last ran at %lu ms; last action %u (%u) at %lu ms; "
             "ticks at %lu and %lu ms, idle at %lu and %lu ms (core 0, core 1)",
             (unsigned long)loopWhere.frame, loopWhere.step, loopWhere.part, (unsigned long)loopWhere.loopMs,
             (unsigned long)loopWhere.otherCoreMs, unsigned(loopWhere.action), unsigned(loopWhere.actionArg),
             (unsigned long)loopWhere.actionMs, (unsigned long)loopWhere.tickMs[0], (unsigned long)loopWhere.tickMs[1],
             (unsigned long)loopWhere.idleMs[0], (unsigned long)loopWhere.idleMs[1]);
  loopWhere = LoopWhere{};
  loopWhere.magic = loopWhereMagic, loopWhere.part = -1;
  if (!b.restarts) b.restarts = abnormal(b.previousEnd);  // The trail did not survive, or this is the first.
  memset(&t, 0, sizeof(t));
  t.magic = trailMagic;
  t.restarts = b.restarts;
  t.crc = trailCrc(t);
  trail = keepLine;

  // The crashed program's own account. It is how the last session ended only when the reset says
  // that session panicked. After a power-on the dump is older (a crash the card never took, or
  // another program's): it is recorded and kept, but the last session is not called a crash.
  if (esp_core_dump_image_check() == ESP_OK) {
    static esp_core_dump_summary_t summary;  // Over 300 bytes: not on the setup stack.
    if (esp_core_dump_get_summary(&summary) == ESP_OK) {
      b.crashed = b.previousEnd == Crash || b.previousEnd == Watchdog;
      strncpy(b.crashTask, summary.exc_task, sizeof(b.crashTask) - 1);
      b.crashPc = summary.exc_pc;
      b.crashRa = summary.ex_info.ra;
      Crsh c{micros64(), {}, summary.exc_pc, summary.ex_info.ra, summary.ex_info.sp, summary.ex_info.mcause,
             summary.ex_info.mtval, {}};
      memcpy(c.task, summary.exc_task, sizeof(c.task));
      memcpy(c.sha, summary.app_elf_sha256, sizeof(c.sha));
      write<CrshType>(c);
    }
    corePending = true;
  }

  Preferences store;
  if (store.begin("blackbox", false)) {
    storedBoots = store.getUInt("boots", 0) + 1;
    store.putUInt("boots", storedBoots);
    if (b.previousEnd == Crash || b.previousEnd == Watchdog) store.putUInt("crashes", storedCrashes = store.getUInt("crashes", 0) + 1);
    else storedCrashes = store.getUInt("crashes", 0);
    if (b.previousEnd == Brownout) store.putUInt("brownouts", storedBrownouts = store.getUInt("brownouts", 0) + 1);
    else storedBrownouts = store.getUInt("brownouts", 0);
    store.end();
  }
  b.boots = storedBoots;
  attention = abnormal(b.previousEnd);

  writeBoot(0);
  event(Started, b.reason);
  current.resetReason = b.reason;
  logNote("PANEL BBOX start reason=%s boots=%lu", reasonName(b.reason), (unsigned long)b.boots);
  if (heldLost && b.previousEnd != PowerOff) logNote("PANEL BBOX the last seconds did not survive the restart: %s", heldLost);
  if (b.restarts) logNote("PANEL BBOX restarts not asked for since power on: %lu", (unsigned long)b.restarts);
  for (int i = 0; i < carried.count; i++) {
    const Unrecorded::End& e = carried.end[i];
    if (*e.task)
      logNote("PANEL BBOX an earlier restart no session recorded: %s after %lu s, in task %s at pc=0x%08lx",
              endName(e.end), (unsigned long)e.seconds, e.task, (unsigned long)e.pc);
    else
      logNote("PANEL BBOX an earlier restart no session recorded: %s after %lu s", endName(e.end),
              (unsigned long)e.seconds);
  }
  // This start's account of the last end is waiting too, until this session is on the card (recording).
  {
    Unrecorded now = carried;
    Unrecorded::End e{b.previousEnd, b.previousSeconds, {}, b.crashed ? b.crashPc : 0};
    if (b.crashed) strncpy(e.task, b.crashTask, sizeof(e.task) - 1);
    now.add(e);
    portENTER_CRITICAL(&trailLock);
    trailMemory.unrecorded = now;
    trailMemory.crc = trailCrc(trailMemory);
    portEXIT_CRITICAL(&trailLock);
  }
  if (b.previousSession)
    logNote("PANEL BBOX previous session %lu ran %lu s, ended: %s", (unsigned long)b.previousSession,
            (unsigned long)b.previousSeconds, endName(b.previousEnd));
  for (int i = 0; i < lastCount; i++) logNote("PANEL BBOX before it ended: %s", lastLines[i]);
  if (*where) logNote("PANEL BBOX the loop was at %s (PanelState.h: LoopStep, PerfTimer)", where);
  if (*b.crashTask)
    logNote("PANEL BBOX %s in task %s at pc=0x%08lx ra=0x%08lx", b.crashed ? "crash" : "older crash dump",
            b.crashTask, (unsigned long)b.crashPc, (unsigned long)b.crashRa);
}

// ---- The card ---------------------------------------------------------------------------------------
int fileFd = -1, indexFd = -1;
constexpr size_t folderLength = 13;  // "/sdcard/LOGS/"
constexpr size_t pathCapacity = folderLength + fileNameCapacity;
char filePath[pathCapacity];

void pathOf(char* out, size_t size, const char* name) {
  snprintf(out, size, "/sdcard/LOGS/%s", name);
}
// A file beside this one, of another kind: LOGS/<the same name>.CORE.
void beside(char* out, size_t size, const char* path, const char* kind) {
  const char* dot = strrchr(path, '.');
  snprintf(out, size, "%.*s.%s", int(dot ? dot - path : strlen(path)), path, kind);
}
bool readSlot(uint32_t n, Summary& s) {
  return indexFd >= 0 && lseek(indexFd, off_t(n % indexSlots) * 64, SEEK_SET) >= 0 && read(indexFd, &s, 64) == 64 &&
         s.magic == summaryMagic && s.session == n;
}
bool writeSlot(const Summary& s) {
  if (indexFd < 0) return false;
  bool ok = lseek(indexFd, off_t(s.session % indexSlots) * 64, SEEK_SET) >= 0 && write(indexFd, &s, 64) == 64;
  return fsync(indexFd) == 0 && ok;
}
bool sessionFile(const char* name, uint32_t& n) {
  return fileSession(name, "BIN", n);
}
// The name session n's recording has on the card, in either form; false when it is not there. Under its
// number alone it is found at once, otherwise by reading the folder. The index is not asked: this is
// called from the loop as well (a send), and the index's file is the card writer's alone.
bool findName(uint32_t n, char* name, size_t size) {
  Summary plain{};
  plain.session = n;
  fileName(name, size, plain, "BIN");
  char path[pathCapacity];
  pathOf(path, sizeof(path), name);
  struct stat st;
  if (!stat(path, &st)) return true;
  DIR* d = opendir("/sdcard/LOGS");
  if (!d) return false;
  bool found = false;
  while (dirent* e = readdir(d)) {
    uint32_t k;
    if (!sessionFile(e->d_name, k) || k != n || strlen(e->d_name) >= size) continue;
    snprintf(name, size, "%s", e->d_name);
    found = true;
    break;
  }
  closedir(d);
  return found;
}
// The highest and lowest session numbers on the card, and how many there are.
int scan(uint32_t& lowest, uint32_t& highest) {
  lowest = UINT32_MAX;
  highest = 0;
  int count = 0;
  DIR* d = opendir("/sdcard/LOGS");
  if (!d) return 0;
  while (dirent* e = readdir(d)) {
    uint32_t n;
    if (!sessionFile(e->d_name, n)) continue;
    count++;
    if (n < lowest) lowest = n;
    if (n > highest) highest = n;
  }
  closedir(d);
  return count;
}
uint64_t freeBytes() {
  uint64_t total = 0, free = 0;
  return esp_vfs_fat_info("/sdcard", &total, &free) == ESP_OK ? free : 0;
}
// Session n's recording under this name, its core dump (under the same name, or the number alone from
// before the names had dates), and its summary.
void forget(uint32_t n, const char* name) {
  char path[pathCapacity], core[pathCapacity];
  pathOf(path, sizeof(path), name);
  unlink(path);
  beside(core, sizeof(core), path, "CORE");
  unlink(core);
  snprintf(core, sizeof(core), "/sdcard/LOGS/%08lu.CORE", (unsigned long)n);
  unlink(core);
  Summary empty{};
  empty.session = n;  // Magic left zero: the slot reads as unused.
  if (indexFd >= 0 && lseek(indexFd, off_t(n % indexSlots) * 64, SEEK_SET) >= 0) write(indexFd, &empty, 64);
}
void forget(uint32_t n) {
  char name[fileNameCapacity];
  if (findName(n, name, sizeof(name))) forget(n, name);
}
// The date in a session's name, once its summary has it: LOGS/00000123.BIN becomes
// LOGS/2025-01-01_1200Z_123.BIN, and a core dump beside it goes with it. `path` is the file as it is
// now and is left as the file's path, moved or not. The file must be closed. True when it has the name.
bool nameByDate(const Summary& s, char* path, size_t size) {
  char name[fileNameCapacity], dated[pathCapacity], core[pathCapacity], datedCore[pathCapacity];
  fileName(name, sizeof(name), s, "BIN");
  pathOf(dated, sizeof(dated), name);
  if (!strcmp(dated, path)) return true;
  if (!s.year || rename(path, dated)) return false;
  beside(core, sizeof(core), path, "CORE");
  beside(datedCore, sizeof(datedCore), dated, "CORE");
  rename(core, datedCore);  // If there is one.
  snprintf(path, size, "%s", dated);
  return true;
}
// The recent sessions for the list, newest first: the highest numbers in the folder but this session's.
void loadRecent() {
  uint32_t top[sessionCapacity];
  static char names[sessionCapacity][fileNameCapacity];
  int n = 0;
  if (DIR* d = opendir("/sdcard/LOGS")) {
    while (dirent* e = readdir(d)) {
      uint32_t k;
      if (!sessionFile(e->d_name, k) || k == session || strlen(e->d_name) >= fileNameCapacity) continue;
      int at = n;
      while (at > 0 && top[at - 1] < k) at--;
      if (at >= sessionCapacity) continue;
      if (n < sessionCapacity) n++;
      for (int i = n - 1; i > at; i--) {
        top[i] = top[i - 1];
        memcpy(names[i], names[i - 1], fileNameCapacity);
      }
      top[at] = k;
      snprintf(names[at], fileNameCapacity, "%s", e->d_name);
    }
    closedir(d);
  }
  Summary list[sessionCapacity];
  char path[pathCapacity];
  struct stat st;
  for (int i = 0; i < n; i++) {
    Summary& s = list[i];
    if (!readSlot(top[i], s)) {  // A file without a summary: from before the index, or the index was lost.
      s = freshSummary();
      s.session = top[i];
      s.end = Unknown;
    }
    pathOf(path, sizeof(path), names[i]);
    s.bytes = stat(path, &st) ? 0 : uint32_t(st.st_size);
  }
  sessionCount = 0;
  memcpy(sessions, list, sizeof(Summary) * n);
  memcpy(sessionFiles, names, sizeof(names));
  sessionCount = n;
}
// The core dump the crash left, beside the session it ended, then erased so it is told once.
void keepCoreDump(uint32_t previous) {
  size_t address = 0, size = 0;
  if (esp_core_dump_image_get(&address, &size) != ESP_OK || !size) return;
  const esp_partition_t* part =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
  if (!part) return;
  // Beside the session it ended, under its name; this session's, when the one before is not known.
  char name[fileNameCapacity], bin[pathCapacity], path[pathCapacity];
  if (!previous || !findName(previous, name, sizeof(name))) snprintf(name, sizeof(name), "%s", filePath + folderLength);
  pathOf(bin, sizeof(bin), name);
  beside(path, sizeof(path), bin, "CORE");
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0664);
  if (fd < 0) return;
  bool ok = true;
  for (size_t at = 0; at < size && ok; at += piece) {
    size_t n = size - at < piece ? size - at : piece;
    ok = esp_partition_read(part, address - part->address + at, bounce, n) == ESP_OK && write(fd, bounce, n) == ssize_t(n);
  }
  ok = fsync(fd) == 0 && ok;
  close(fd);
  if (!ok) return;
  esp_core_dump_image_erase();
  logNote("PANEL BBOX core dump kept as %s (%u bytes)", path + 8, unsigned(size));
}
void cardFault(const char* what) {
  int error = errno;
  cardStop();
  if (fileFd >= 0) close(fileFd);
  fileFd = -1;
  state = CardError;
  attention = true;
  event(CardFault, error);
  logNote("PANEL BBOX card %s failed errno=%d: recording to memory only", what, error);
}
bool writeAll(const uint8_t* data, size_t n) {
  while (n) {
    size_t take = n < piece ? n : piece;
    memcpy(bounce, data, take);
    uint32_t t = millis();
    if (write(fileFd, bounce, take) != ssize_t(take)) return false;
    t = millis() - t;
    if (t > writeWorstMs) writeWorstMs = t;
    cardBytes = cardBytes + take;
    data += take;
    n -= take;
    vTaskDelay(1);  // Let the terrain reads and the radio in between pieces.
  }
  return true;
}
// Open this session's file: number it, make room, finish the last session's summary.
bool openSession() {
  mkdir("/sdcard/LOGS", 0775);
  indexFd = open("/sdcard/LOGS/INDEX.DAT", O_RDWR | O_CREAT, 0664);
  uint32_t lowest, highest;
  int count = scan(lowest, highest);
  uint32_t previous = highest;
  putSalvage();
  // The session before: how it ended, and how long it ran if the trail knows better.
  Summary last;
  bool known = count && readSlot(previous, last);
  if (known && last.end == Running) {
    last.end = boot.previousEnd;
    if (boot.previousSession == previous && boot.previousSeconds > last.seconds) last.seconds = boot.previousSeconds;
    if (boot.crashed) last.crashPc = boot.crashPc;
    writeSlot(last);
  }
  // And its name, if it ended before it was given the one with its date (or the rename was refused): only
  // the session before, so a card of logs from before the names had dates is not gone through.
  char name[fileNameCapacity], path[pathCapacity];
  if (known && last.year && findName(previous, name, sizeof(name))) {
    pathOf(path, sizeof(path), name);
    nameByDate(last, path, sizeof(path));
  }
  // Room: the oldest go first, never the last one, at most fifty at a time.
  for (int k = 0; k < 50 && count > 1 && freeBytes() < minimumFreeBytes; k++) {
    forget(lowest);
    event(Deleted, int32_t(lowest));
    logNote("PANEL BBOX deleted session %lu for room", (unsigned long)lowest);
    count = scan(lowest, highest);
  }
  uint32_t n = highest + 1;
  Summary opening{};
  opening.session = n;  // No date yet: the number alone.
  fileName(name, sizeof(name), opening, "BIN");
  pathOf(filePath, sizeof(filePath), name);
  fileFd = open(filePath, O_WRONLY | O_CREAT | O_TRUNC, 0664);
  if (fileFd < 0) return false;
  uint32_t headerBytes = buildHeader(header, headerCapacity);
  cardBytes = 0;
  if (!writeAll(header, headerBytes)) return false;
  session = n;
  {
    Guard g;
    current.session = n;
  }
  cardStart();  // Everything held since power-on goes in first.
  snprintf(currentFile, sizeof(currentFile), "%s", name);
  state = Recording;
  cardFreeMb = uint32_t(freeBytes() >> 20);
  event(CardReady, int32_t(n));
  logNote("PANEL BBOX recording session %lu to %s, %lu MB free", (unsigned long)n, filePath + 8,
          (unsigned long)cardFreeMb);
  // What the start said of the restarts before it is in this session now (cardStart): none is waiting.
  portENTER_CRITICAL(&trailLock);
  trailMemory.unrecorded = Unrecorded{};
  trailMemory.crc = trailCrc(trailMemory);
  portEXIT_CRITICAL(&trailLock);
  if (corePending) keepCoreDump(previous);
  loadRecent();
  return true;
}
// A write that fails is tried again from where the file ends: the records stay in the ring until
// they are on the card. A card that keeps failing for 30 s is given up.
uint32_t failingSince = 0, retriedAt = 0, cardRetries = 0;
bool reopen() {
  if (fileFd >= 0) close(fileFd);
  fileFd = open(filePath, O_WRONLY);
  if (fileFd >= 0 && lseek(fileFd, off_t(cardBytes), SEEK_SET) == off_t(cardBytes)) return true;
  if (fileFd >= 0) close(fileFd);
  fileFd = -1;
  return false;
}
void trouble(const char* what, uint32_t now) {
  int error = errno;
  cardRetries++;
  if (!failingSince) failingSince = now ? now : 1;
  if (now - failingSince >= 30000) {
    errno = error;
    cardFault(what);
    return;
  }
  event(CardFault, error);
  logNote("PANEL BBOX card %s failed errno=%d, trying again", what, error);
  retriedAt = now;
  reopen();
}
void storeSummary() {
  Summary s;
  {
    Guard g;
    s = current;
  }
  s.bytes = uint32_t(cardBytes);
  writeSlot(s);
}
// This session's file gets its name once the GPS has given the date: synced, closed, renamed and opened
// again where it ended. A rename the card refuses (the file is being sent over USB just then) is tried
// again every ten seconds for a minute; after that the next start-up gives the name. Either way the
// recording goes on in the file as it is then named.
bool named = false;
uint32_t nameTriedAt = 0;
int nameTries = 0;
void nameSession(uint32_t now) {
  Summary s;
  {
    Guard g;
    s = current;
  }
  if (!s.year || !s.session) return;
  nameTriedAt = now;
  cardBusy = true;
  fsync(fileFd);
  close(fileFd);
  fileFd = -1;
  if (nameByDate(s, filePath, sizeof(filePath))) {
    named = true;
    snprintf(currentFile, sizeof(currentFile), "%s", filePath + folderLength);
    logNote("PANEL BBOX session %lu is %s", (unsigned long)s.session, filePath + 8);
  } else if (++nameTries >= 6) {
    named = true;
    logNote("PANEL BBOX session %lu keeps the name %s: rename failed errno=%d", (unsigned long)s.session, filePath + 8, errno);
  }
  if (!reopen()) trouble("open", now);
  cardBusy = false;
}
// Every session but this one. The names are gathered first and deleted after, in batches,
// rather than deleting from a directory while reading it.
void deleteAll() {
  constexpr int batchSize = 32;
  static uint32_t batch[batchSize];
  static char names[batchSize][fileNameCapacity];
  int deleted = 0;
  for (int round = 0; round < 256; round++) {
    int n = 0;
    if (DIR* d = opendir("/sdcard/LOGS")) {
      while (dirent* e = readdir(d)) {
        uint32_t k;
        if (n >= batchSize || !sessionFile(e->d_name, k) || k == session || strlen(e->d_name) >= fileNameCapacity) continue;
        snprintf(names[n], fileNameCapacity, "%s", e->d_name);
        batch[n++] = k;
      }
      closedir(d);
    }
    if (!n) break;
    for (int i = 0; i < n; i++) forget(batch[i], names[i]);
    deleted += n;
  }
  if (indexFd >= 0) fsync(indexFd);
  sessionCount = 0;
  logNote("PANEL BBOX deleted %d sessions", deleted);
}

// USB disk (UsbDisk.h): the card is going to a computer. Everything held goes into the file, the
// file and the index are closed, and the writer stays off the card: the panel restarts after.
// What is recorded from here on stays in memory.
void park() {
  for (int k = 0; k < 64 && fileFd >= 0; k++) {
    uint32_t n = cardPeek(bounce, piece);
    if (!n) break;
    if (write(fileFd, bounce, n) != ssize_t(n)) break;
    cardTook(n);
    cardBytes = cardBytes + n;
  }
  storeSummary();
  if (fileFd >= 0) {
    fsync(fileFd);
    close(fileFd);
  }
  fileFd = -1;
  if (indexFd >= 0) {
    fsync(indexFd);
    close(indexFd);
  }
  indexFd = -1;
  logNote("PANEL BBOX session %lu closed for USB disk, %lu bytes", (unsigned long)session, (unsigned long)cardBytes);
  usbdisk::blackboxParked = true;
  for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
}

void run(void*) {
  while (!strcmp(terraincard::status, "WAIT")) vTaskDelay(pdMS_TO_TICKS(100));
  if (!strcmp(terraincard::status, "NO CARD") || !bounce) {
    state = MemoryOnly;
    logNote("PANEL BBOX no card: the last minutes are kept in memory only");
    usbdisk::blackboxParked = true;
    vTaskDelete(nullptr);
  }
  if (!openSession()) {
    cardFault("open");
    usbdisk::blackboxParked = true;
    vTaskDelete(nullptr);
  }
  uint32_t lastWrite = millis(), syncedAt = millis(), storedAt = 0, freeAt = millis();
  bool unsynced = false;
  if (!fsync(fileFd)) markSynced();
  storeSummary();
  for (;;) {
    uint32_t now = millis();
    if (usbdisk::closing) park();
    uint32_t pending = cardPending();
    if (state == Recording && fileFd < 0 && now - retriedAt >= 1000) {
      retriedAt = now;
      if (!reopen()) trouble("open", now);
    }
    if (fileFd >= 0 && (pending >= 16384 || (pending && now - lastWrite >= 1000))) {
      cardBusy = true;
      while (pending) {
        uint32_t n = cardPeek(bounce, piece);
        if (!n) break;
        uint32_t t = millis();
        if (write(fileFd, bounce, n) != ssize_t(n)) {
          trouble("write", now);
          break;
        }
        if (failingSince) {
          logNote("PANEL BBOX card writing again after %lu ms", (unsigned long)(now - failingSince));
          failingSince = 0;
        }
        t = millis() - t;
        if (t > writeWorstMs) writeWorstMs = t;
        cardTook(n);
        cardBytes = cardBytes + n;
        pending -= n < pending ? n : pending;
        vTaskDelay(1);
      }
      cardBusy = false;
      lastWrite = now;
      unsynced = true;
    }
    if (fileFd >= 0 && !named && current.year && now - nameTriedAt >= 10000) nameSession(now);
    if (fileFd >= 0 && unsynced && now - syncedAt >= 5000) {
      cardBusy = true;
      if (fsync(fileFd)) trouble("sync", now);
      else markSynced();
      cardBusy = false;
      syncedAt = now;
      unsynced = false;
    }
    if (summaryDirty || now - storedAt >= 15000) {
      summaryDirty = false;
      storedAt = now;
      storeSummary();
    }
    if (now - freeAt >= 60000) {
      freeAt = now;
      cardFreeMb = uint32_t(freeBytes() >> 20);
    }
    if (deleteRequested) {
      deleteRequested = false;
      deleteAll();
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}
void startWriter() {
  if (ring.data) xTaskCreatePinnedToCore(run, "blackbox", 8192, nullptr, 2, nullptr, 0);
}

// ---- USB ----------------------------------------------------------------------------------------------
namespace usb {
char line[lineCapacity];
uint8_t chunk[lineBytes];
uint32_t sequence = 0, headerAt = 0, headerBytes = 0;
bool streamOn = false;
// A file going out: its descriptor, where it is, and how big it is.
int sendFd = -1;
uint32_t sendSession = 0, sendAt = 0, sendSize = 0, sendBaud = 0;
bool sendingCore = false;  // The file going is the session's core dump, not its recording.

uint32_t readBaud(uint32_t fallback) {
  char text[16];
  Serial.setTimeout(150);
  size_t n = Serial.readBytesUntil('\n', text, sizeof(text) - 1);
  text[n] = 0;
  unsigned long baud = strtoul(text, nullptr, 10);
  return baud == 115200 || baud == 230400 || baud == 460800 ? uint32_t(baud) : fallback;
}
void stopStream() {
  if (!streamOn) return;
  streamOn = false;
  streamStop();
  streaming = false;
  event(StreamOff);
  Serial.printf("PANEL BBOX stream off lost=%lu\n", (unsigned long)ring.lost);
  if (streamBaud != cardupload::baseBaud) {
    delay(50);
    cardupload::relink(cardupload::baseBaud);
  }
  streamBaud = 0;
}
// After 'R': on at the baud asked for, or off if it was on.
void toggleStream() {
  uint32_t baud = readBaud(cardupload::baseBaud);
  if (streamOn) return stopStream();
  if (!ring.data) {
    Serial.printf("PANEL BBOX stream unavailable\n");
    return;
  }
  headerBytes = buildHeader(header, headerCapacity);
  headerAt = 0;
  sequence = 0;
  Serial.printf("PANEL BBOX stream on baud=%lu session=%lu\n", (unsigned long)baud, (unsigned long)session);
  if (baud != cardupload::baseBaud) {
    delay(30);
    cardupload::relink(baud);
    delay(300);  // The other end reopens at the new baud.
  }
  streamBaud = baud;
  streamStart();
  streamOn = streaming = true;
  // What a reader joining now needs: the session and how it started, and the stream's own event.
  writeBoot(session);
  event(StreamOn, int32_t(baud));
}
// Every loop pass: as many lines as the port's buffer has room for, never waiting on it.
void serviceStream() {
  if (!streamOn) return;
  while (Serial.availableForWrite() >= lineCapacity) {
    uint32_t n;
    const uint8_t* p = chunk;
    if (headerAt < headerBytes) {
      n = headerBytes - headerAt < lineBytes ? headerBytes - headerAt : lineBytes;
      p = header + headerAt;
      headerAt += n;
    } else if (!(n = streamTake(chunk, lineBytes))) {
      return;
    }
    int k = streamLine(line, sequence++, p, n);
    Serial.write(reinterpret_cast<const uint8_t*>(line), k);
  }
}
void finishSend(const char* error) {
  if (sendFd >= 0) close(sendFd);
  sendFd = -1;
  if (error)
    Serial.printf("PANEL BBOX send failed %s at=%lu\n", error, (unsigned long)sendAt);
  else
    Serial.printf("PANEL BBOX sent session=%lu bytes=%lu\n", (unsigned long)sendSession, (unsigned long)sendAt);
  if (!error && !sendingCore) event(Downloaded, int32_t(sendSession));  // The recording itself.
  if (sendBaud != cardupload::baseBaud) {
    delay(100);
    cardupload::relink(cardupload::baseBaud);
  }
}
// A byte from the computer while the link runs fast for a send or a stream: the computer sends nothing then,
// so it has gone back to the base rate (a reader stopped and started again), or it is noise. Either way what
// came is not a command. The panel went on sending at 460800 for as long as the file lasted, a reader
// at 115200 meanwhile reached it as noise, and any byte of that noise was a bench command: on
// 11 December one put the panel into USB disk mode, which closed the recording, and restarted it seven
// minutes later. Now the send or stream ends, what came is thrown away, and the link is back at the base rate.
bool hostSpokeOnFastLink() {
  bool sending = sendFd >= 0 && sendBaud != cardupload::baseBaud;
  bool stream = streamOn && streamBaud != cardupload::baseBaud;
  if (!(sending || stream) || !Serial.available()) return false;
  uint32_t began = millis(), quietFrom = began;
  while (millis() - quietFrom < 50 && millis() - began < 500) {  // Until 50 ms pass with nothing more.
    if (Serial.available()) {
      while (Serial.available()) Serial.read();
      quietFrom = millis();
    }
    delay(1);
  }
  if (sending)
    finishSend("interrupted");
  else
    stopStream();
  return true;
}
// USB disk: the card is going to a computer.
void abortSend() {
  if (sendFd >= 0) finishSend("usb disk");
}
// After 'Y': <session>[,<baud>[,<offset>[,CORE]]]. With CORE, the crash's core dump kept beside the session
// (LOGS/<session>.CORE) in place of its recording: every task's stack, for a watchdog's cause.
void startSend() {
  char text[48], kind[5] = "BIN";
  Serial.setTimeout(300);
  size_t got = Serial.readBytesUntil('\n', text, sizeof(text) - 1);
  text[got] = 0;
  unsigned long n = 0, baud = cardupload::baseBaud, offset = 0;
  if (sscanf(text, "%lu,%lu,%lu,%4s", &n, &baud, &offset, kind) < 1 || (baud != 115200 && baud != 230400 && baud != 460800) ||
      (strcmp(kind, "BIN") && strcmp(kind, "CORE"))) {
    Serial.printf("PANEL BBOX send failed request\n");
    return;
  }
  if (sendFd >= 0) finishSend("replaced");
  stopStream();
  // The file as it is named on the card: its recording, or the core dump beside that (from before the names
  // had dates, under the number alone whatever the recording is called now).
  char name[fileNameCapacity] = "", path[pathCapacity] = "";
  struct stat st;
  bool card = (state == Recording || state == CardError) && !usbdisk::closing;
  if (card && findName(uint32_t(n), name, sizeof(name))) {
    pathOf(path, sizeof(path), name);
    if (strcmp(kind, "BIN")) {
      char bin[pathCapacity];
      snprintf(bin, sizeof(bin), "%s", path);
      beside(path, sizeof(path), bin, kind);
      if (stat(path, &st)) snprintf(path, sizeof(path), "/sdcard/LOGS/%08lu.%s", n, kind);
    }
  }
  sendFd = *path ? open(path, O_RDONLY) : -1;
  if (sendFd < 0 || fstat(sendFd, &st) || lseek(sendFd, off_t(offset), SEEK_SET) < 0) {
    if (sendFd >= 0) close(sendFd);
    sendFd = -1;
    Serial.printf("PANEL BBOX send failed open session=%lu\n", n);
    return;
  }
  sendSession = uint32_t(n);
  sendingCore = !strcmp(kind, "CORE");
  sendSize = uint32_t(st.st_size);
  sendAt = uint32_t(offset);
  sendBaud = uint32_t(baud);
  Serial.printf("PANEL BBOX send session=%lu bytes=%lu from=%lu baud=%lu name=%s\n", n, (unsigned long)sendSize, offset, baud,
                path + folderLength);
  if (baud != cardupload::baseBaud) {
    delay(30);
    cardupload::relink(baud);
    delay(300);
  }
}
void serviceSend() {
  if (sendFd < 0) return;
  // A few lines a pass: each read may wait on the card, and the frame should not.
  for (int k = 0; k < 6 && Serial.availableForWrite() >= lineCapacity; k++) {
    ssize_t n = read(sendFd, chunk, lineBytes);
    if (n < 0) return finishSend("read");
    if (n == 0) return finishSend(nullptr);
    int len = streamLine(line, sendAt, chunk, uint32_t(n));
    line[0] = 'G', line[1] = 'B', line[2] = 'F';  // GBF <offset> ...: a file, not the live stream.
    Serial.write(reinterpret_cast<const uint8_t*>(line), len);
    sendAt += uint32_t(n);
  }
}
void printSummary(const char* tag, const Summary& s, const char* file) {
  char start[24] = "-";
  if (s.year)
    snprintf(start, sizeof(start), "%04u-%02u-%02uT%02u:%02u:%02uZ", s.year, s.month, s.day, s.hour, s.minute, s.second);
  Serial.printf("PANEL BBOX %s session=%lu start=%s seconds=%lu flight_s=%lu flights=%u max_alt_ft=%ld max_ias_kt=%u "
                "max_gs_kt=%u nm=%.1f warnings=%u cautions=%u marks=%u bytes=%lu end=%s name=%s\n",
                tag, (unsigned long)s.session, start, (unsigned long)s.seconds, (unsigned long)s.flightSeconds, s.flights,
                s.maxAltFt == INT32_MIN ? -1L : long(s.maxAltFt), s.maxIasKt, s.maxGsKt, s.distanceNm, s.warnings,
                s.cautions, s.marks, (unsigned long)s.bytes, endName(s.end), *file ? file : "-");
}
void printStatus() {
  static const char* const states[] = {"starting", "recording", "memory_only", "card_error"};
  uint64_t dropped, lost;
  {
    Guard g;
    dropped = ring.dropped;
    lost = ring.lost;
  }
  Serial.printf("PANEL BBOX state=%s session=%lu file=%s bytes=%llu ring_used=%lu ring_size=%lu records=%lu dropped=%llu "
                "stream=%s lost=%llu card_free_mb=%lu write_worst_ms=%lu retries=%lu\n",
                states[state], (unsigned long)session, session ? filePath + 8 : "-", (unsigned long long)cardBytes,
                (unsigned long)used(), (unsigned long)ring.size, (unsigned long)ring.records,
                (unsigned long long)dropped, streamOn ? "on" : "off", (unsigned long long)lost,
                (unsigned long)cardFreeMb, (unsigned long)writeWorstMs, (unsigned long)cardRetries);
  const BootInfo& b = boot;
  Serial.printf("PANEL BBOX boot reason=%s boots=%lu crashes=%lu brownouts=%lu previous=%lu previous_end=%s crash_task=%s "
                "crash_pc=0x%08lx\n",
                reasonName(b.reason), (unsigned long)b.boots, (unsigned long)storedCrashes, (unsigned long)storedBrownouts,
                (unsigned long)b.previousSession, endName(b.previousEnd), b.crashed ? b.crashTask : "-",
                (unsigned long)b.crashPc);
  Summary s;
  {
    Guard g;
    s = current;
  }
  s.bytes = uint32_t(cardBytes);
  printSummary("current", s, currentFile);
  for (int i = 0; i < sessionCount; i++) printSummary("past", sessions[i], sessionFiles[i]);
}
}  // namespace usb
}  // namespace blackboxcard
