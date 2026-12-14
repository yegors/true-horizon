#pragma once
// A file onto the SD card over USB, so a new obstacle file or approach pack goes on without
// taking the card out. tools/card-upload.ps1 is the other end. Two links take it:
//
// - The UART bridge (UART0, the socket that programs the panel). About 27 KB/s at 460,800 baud.
//   The blocks are taken from the main loop between frames, 2 KB each: its receive buffer (4 KB,
//   set before Serial.begin) holds a whole block between loop passes.
// - The panel's own USB (the USB 2.0 socket), a second serial port the computer sees beside the
//   drive of UsbDisk.h. No baud: the blocks are 64 KB, in PSRAM, taken by a task of their own
//   (UsbDisk.h), so drawing is not held up. Limited by the card, not the link.
//
//   U<path> <size> <crc32 hex> <baud>\n   path under the card, e.g. obstacles/obstacles.bin
//
// The panel answers "PANEL UPLOAD switching baud=<baud>", then "PANEL UPLOAD ready block=<bytes>"
// at the new baud (the native port ignores the baud), and "PANEL UPLOAD ack <bytes>" to each
// block. The file is written beside its place as <path>.part and moved into place only when
// the whole of it is there and its CRC matches. Five seconds without a byte gives up. Either way
// the panel says so on the link, then the UART goes back to 115200.
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <esp_rom_crc.h>
#include <esp_heap_caps.h>
#include <driver/uart.h>
#include <soc/uart_struct.h>

namespace terraincard {
extern volatile bool reloadObstacles;
extern volatile bool reloadAirspace;
extern const char* status;
}

namespace cardupload {
constexpr size_t uartBlock = 2048, usbBlock = 65536;
constexpr unsigned long baseBaud = 115200;
volatile bool active = false;
bool claimed = false;  // Set by the link that starts a transfer, so only one runs at a time.
Stream* link = &Serial;
bool overUsb = false;
size_t block = uartBlock;
int fd = -1;
// In PSRAM for either link, 64-byte aligned so the SD host's DMA takes it directly. Never from the
// internal DMA pool: with the panel's own USB running, that is in pieces of about 1 KB.
uint8_t* buffer = nullptr;
size_t have = 0, total = 0, size = 0;
uint32_t crc = 0, expected = 0, lastByte = 0, started = 0;
char path[96], part[104];

bool claim() {
  bool expected = false;
  return __atomic_compare_exchange_n(&claimed, &expected, true, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}
void release() {
  __atomic_store_n(&claimed, false, __ATOMIC_RELEASE);
}
// Only the baud: ending and beginning the port again leaves it silent on this core.
//
// Everything is out first: the driver's 2 KB buffer, then the FIFO and the byte on the wire.
// Serial.flush() looks at the FIFO alone, which is empty for a moment whenever the driver's interrupt
// is late to refill it, so the driver is asked. Then the FIFO's pointers are set level. One byte too
// many in it, once, leaves its write pointer one ahead of its count until this is done, and every
// refill after that sends one byte wrong (ConsoleLines.h, 12 December 2026): with it done here, at every
// change of baud, the next pull puts the link right where it took a restart of the panel.
void relink(unsigned long baud) {
  uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(500));
  Serial.flush();
  UART0.conf0_sync.txfifo_rst = 1;
  UART0.reg_update.reg_update = 1;
  while (UART0.reg_update.reg_update) {}
  UART0.conf0_sync.txfifo_rst = 0;
  UART0.reg_update.reg_update = 1;
  while (UART0.reg_update.reg_update) {}
  Serial.updateBaudRate(baud);
}
void finish(const char* error) {
  if (fd >= 0) close(fd);
  fd = -1;
  if (error) unlink(part);
  heap_caps_free(buffer);
  buffer = nullptr;
  active = false;
  // Said on the transfer's link (at its baud, which the other end still listens at); then the
  // UART goes back to the base. The log has it either way.
  char line[160];
  if (error)
    snprintf(line, sizeof(line), "PANEL UPLOAD failed %s at=%u", error, unsigned(total));
  else
    snprintf(line, sizeof(line), "PANEL UPLOAD done path=%s bytes=%u ms=%lu", path, unsigned(total),
             (unsigned long)(millis() - started));
  logNote("%s%s", line, overUsb ? " link=usb" : "");
  if (overUsb) {
    link->printf("%s\n", line);
    link->flush();
  } else {
    delay(100);
    relink(baseBaud);
  }
  release();
}
bool safe(const char* p) {
  if (!*p || *p == '/' || strstr(p, "..")) return false;
  for (; *p; p++)
    if (!isalnum(uint8_t(*p)) && !strchr("._-/", *p)) return false;
  return true;
}
// After 'U' on `from`: read the rest of the header and get ready. `usb` for the panel's own USB.
void start(Stream& from, bool usb) {
  char line[160];
  from.setTimeout(500);
  size_t n = from.readBytesUntil('\n', line, sizeof(line) - 1);
  line[n] = 0;
  unsigned long baud = 0;
  char name[96];
  unsigned long bytes = 0, sum = 0;
  if (sscanf(line, "%95s %lu %lx %lu", name, &bytes, &sum, &baud) != 4 || !safe(name) || !bytes ||
      (!usb && baud != baseBaud && baud != 460800 && baud != 921600)) {
    from.printf("PANEL UPLOAD failed header\n");
    return;
  }
  if (usbdisk::closing || (strcmp(terraincard::status, "READY") && strcmp(terraincard::status, "NO STORE"))) {
    from.printf("PANEL UPLOAD failed card=%s\n", usbdisk::closing ? "USB DISK" : terraincard::status);
    return;
  }
  if (!claim()) {
    from.printf("PANEL UPLOAD failed busy\n");
    return;
  }
  link = &from;
  overUsb = usb;
  block = usb ? usbBlock : uartBlock;
  snprintf(path, sizeof(path), "%s", name);
  snprintf(part, sizeof(part), "/sdcard/%s.part", path);
  // Its folders, if new.
  for (char* s = strchr(part + 8, '/'); s; s = strchr(s + 1, '/')) {
    *s = 0;
    mkdir(part, 0775);
    *s = '/';
  }
  buffer = static_cast<uint8_t*>(heap_caps_aligned_alloc(64, block, MALLOC_CAP_SPIRAM));
  fd = buffer ? open(part, O_WRONLY | O_CREAT | O_TRUNC, 0664) : -1;
  if (fd < 0) {
    int error = errno;
    if (buffer)
      from.printf("PANEL UPLOAD failed open errno=%d\n", error);
    else
      from.printf("PANEL UPLOAD failed memory block=%u\n", unsigned(block));
    heap_caps_free(buffer);
    buffer = nullptr;
    release();
    return;
  }
  size = bytes;
  expected = sum;
  have = total = 0;
  crc = 0;
  started = lastByte = millis();
  active = true;
  from.printf("PANEL UPLOAD switching baud=%lu\n", usb ? baseBaud : baud);
  if (!usb) {
    delay(30);
    relink(baud);
    delay(300);  // The other end reopens at the new baud.
  }
  from.printf("PANEL UPLOAD ready block=%u\n", unsigned(block));
  from.flush();
}
// Each loop pass (UART) or task turn (USB) while a file is coming in.
void service(uint32_t now) {
  int n = link->available();
  if (n > 0) {
    size_t want = (size - total < block ? size - total : block) - have;
    if (size_t(n) > want) n = int(want);
    have += link->readBytes(buffer + have, n);
    lastByte = now;
  }
  size_t want = size - total < block ? size - total : block;
  if (have == want) {
    // In pieces of 16 KB at most: the pod radio shares the card's SD host and waits meanwhile.
    for (size_t at = 0; at < have;) {
      size_t piece = have - at < 16384 ? have - at : 16384;
      if (write(fd, buffer + at, piece) != ssize_t(piece)) return finish("write");
      at += piece;
      if (overUsb && at < have) vTaskDelay(1);
    }
    crc = esp_rom_crc32_le(crc, buffer, have);
    total += have;
    have = 0;
    if (total < size) {
      link->printf("PANEL UPLOAD ack %u\n", unsigned(total));
      link->flush();
      return;
    }
    if (fsync(fd) || close(fd)) {
      fd = -1;
      return finish("close");
    }
    fd = -1;
    if (crc != expected) return finish("crc");
    char final[104];
    snprintf(final, sizeof(final), "/sdcard/%s", path);
    unlink(final);
    if (rename(part, final)) return finish("rename");
    if (!strcmp(path, "obstacles/obstacles.bin") || !strcmp(path, "terrain/obstacles.bin")) terraincard::reloadObstacles = true;
    if (!strcmp(path, "airspace/airspace.bin")) terraincard::reloadAirspace = true;
    return finish(nullptr);
  }
  if (now - lastByte > 5000) finish("timeout");
}
}  // namespace cardupload
