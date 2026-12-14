#pragma once
// What the chip's own software prints: ESP-IDF's drivers (at error level), the Arduino core, the ROM.
//
// Those lines went straight into the UART's transmit FIFO, a character at a time, past the serial driver,
// which fills the same FIFO from its 2 KB buffer in an interrupt. Neither knows of the other: each reads
// how much room there is and then writes. A character that lands while the driver is filling takes the
// FIFO one over its 128. Its write pointer is then one ahead of its count, for good, and at every refill
// (118 bytes, when 10 are left) the newest byte is written over the oldest still waiting. On
// 12 December 2026 the panel's text had one byte in every 118 wrong, each the byte due 128 places later,
// from some moment in a log's send until the panel was restarted: no piece of a log passed its check, and
// nothing could be pulled.
//
// So the serial driver is the only thing that writes to the FIFO. The chip's lines are held here and
// printed by the loop like every other line, as PANEL CHIP, which also keeps them in the blackbox: a
// driver's complaint about the card or the radio was never recorded before. CardUpload.h's relink() sets
// the FIFO's pointers level at every change of baud, so one over, however it came, does not outlast the
// next pull.
#include <esp_log.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>
#include "BlackboxNote.h"

namespace consolelines {
constexpr uint32_t capacity = 2048;  // A power of two.
char held[capacity];
volatile uint32_t put = 0, taken = 0, lost = 0;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

// One character, from any context: the ROM's printf and the core's log come a character at a time, some
// of it from interrupts and with the flash cache off.
void IRAM_ATTR keep(char c) {
  portENTER_CRITICAL_SAFE(&lock);
  if (put - taken < capacity)
    held[put++ & (capacity - 1)] = c;
  else
    lost = lost + 1;
  portEXIT_CRITICAL_SAFE(&lock);
}
// A line of ESP-IDF's log, in the task that wrote it. Never waits on the port.
int line(const char* format, va_list args) {
  char text[192];
  int n = vsnprintf(text, sizeof(text), format, args);
  if (n <= 0) return 0;
  if (n >= int(sizeof(text))) {
    n = sizeof(text) - 1;
    text[n - 1] = '\n';
  }
  portENTER_CRITICAL_SAFE(&lock);
  for (int i = 0; i < n; i++) {
    if (put - taken < capacity)
      held[put++ & (capacity - 1)] = text[i];
    else
      lost = lost + 1;
  }
  portEXIT_CRITICAL_SAFE(&lock);
  return n;
}
// After Serial.begin(): from here on nothing but the serial driver writes to the port.
void begin() {
  esp_log_set_vprintf(line);
  esp_rom_install_channel_putc(1, keep);
  esp_rom_install_channel_putc(2, nullptr);
}
// Each loop pass: the whole lines held, out through the log. A few at most a pass.
void service() {
  static char text[200];
  static size_t used = 0;
  for (int budget = 600; budget > 0 && taken != put; budget--) {
    portENTER_CRITICAL(&lock);
    char c = held[taken & (capacity - 1)];
    taken = taken + 1;
    portEXIT_CRITICAL(&lock);
    if (c == '\r') continue;
    bool end = c == '\n';
    if (end || used == sizeof(text) - 1) {
      text[used] = 0;
      if (used) logNote("PANEL CHIP %s", text);
      used = 0;
      if (end) continue;
    }
    text[used++] = c >= ' ' && c < 127 ? c : '?';
  }
  if (lost) {
    portENTER_CRITICAL(&lock);
    uint32_t n = lost;
    lost = 0;
    portEXIT_CRITICAL(&lock);
    logNote("PANEL CHIP %lu characters of its lines not kept", (unsigned long)n);
  }
}
}  // namespace consolelines
