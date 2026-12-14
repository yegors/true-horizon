#pragma once
// The panel's own battery, as the board reports it. The BAT socket's cell is charged from USB by a
// TP4059 (2 kOhm on PROG: about 0.5 A). The charger's CHRG and STDBY pins and the cell's voltage,
// through 39k over 100k, go only to the board controller, an STC8H at I2C 0x2F, never to the
// ESP32-P4. The controller keeps a battery block at registers 0x00 to 0x0A, one byte a register,
// least significant byte first (Elecrow's bsp_stc8h1kxx driver; the order checked on the panel):
//   0x00-0x03 ADC pin, mV    0x04-0x07 cell, mV    0x08 charge, %
//   0x09 charger: 0 idle, 1 charging, 2 charged, 3 not charging, 4 error
//   0x0A LED: 0 idle, 1 red (charging), 2 green (charged), 3 off, 4 red blinking (low)
// The byte order is still told from the divider, as the cell must read 1.39 times the pin.
// With USB present the board runs from USB and charges; without it a P-MOSFET hands the board to
// the cell, and both status pins read high ("not charging"). Neither USB nor a fitted cell has a
// signal of its own, and with no cell the controller still says charged, 100 %, green. What
// gives it away is the voltage: R17 (5.1k) feeds the battery line from the USB side, so with
// nothing on it the line floats above anything the 4.2 V charger leaves in a cell. On the bench
// (2026-12-09) no cell read 4.39 to 4.43 V and a charged 4000 mAh LiPo 4.30 to 4.33 V; the
// controller measures against its own 3.3 V supply, which is why both read high.
// On the bench (2026-12-10) no cell read 4.357 to 4.393 V, astride that line: the state flipped between no
// battery and charged about once a minute. Nothing in the socket is now taken at 4.37 V and left below 4.34 V,
// still above a charged cell. And the controller's status pins once read "not charging" for a single poll with
// no cell, which said on battery for 2 s: a new state is taken when two polls in a row agree.
#include <stdint.h>

struct BoardPower {
  enum State : uint8_t { NoReading, NoBattery, Charging, Charged, OnBattery, Idle, Fault };
  static constexpr uint8_t address = 0x2f, blockBytes = 11;
  static constexpr uint32_t pollMs = 2000, staleMs = 5000;
  static constexpr uint16_t floatingMv = 4370;  // At or above, on USB: nothing in the socket.
  static constexpr uint16_t cellBackMv = 4340;  // Below, a cell again: above any charged cell's 4.33 V.
  uint8_t raw[blockBytes] = {};
  bool floating = false;  // The battery line floats: nothing in the socket.
  State shown = NoReading, last = NoReading;  // The state taken; the one the last poll gave.
  uint32_t at = 0;  // When the block last arrived; 0 never.
  uint16_t pinMv = 0, cellMv = 0;
  uint8_t percent = 0, charger = 0xff, led = 0xff;
  bool bigEndian = false;

  static uint32_t word(const uint8_t* b, bool big) {
    return big ? uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3]
               : uint32_t(b[3]) << 24 | uint32_t(b[2]) << 16 | uint32_t(b[1]) << 8 | b[0];
  }
  // A cell and pin pair the divider could have made: one lithium cell, the cell 1.39 times the pin.
  static bool plausible(uint32_t pin, uint32_t cell) {
    return cell >= 1500 && cell <= 5000 && pin * 139 >= cell * 90 && pin * 139 <= cell * 110;
  }
  void take(const uint8_t* block, uint32_t now) {
    for (int i = 0; i < blockBytes; i++) raw[i] = block[i];
    bool little = plausible(word(block, false), word(block + 4, false));
    if (!little && plausible(word(block, true), word(block + 4, true))) bigEndian = true;
    if (little) bigEndian = false;
    uint32_t pin = word(block, bigEndian), cell = word(block + 4, bigEndian);
    pinMv = pin > 65535 ? 65535 : uint16_t(pin);
    cellMv = cell > 65535 ? 65535 : uint16_t(cell);
    percent = block[8] > 100 ? 100 : block[8];
    charger = block[9];
    led = block[10];
    if (cellMv >= floatingMv)
      floating = true;
    else if (cellMv < cellBackMv)
      floating = false;
    State polled = classify();
    if (shown == NoReading || !fresh(now) || polled == last) shown = polled;
    last = polled;
    at = now ? now : 1;
  }
  bool fresh(uint32_t now) const { return at && now - at < staleMs; }
  bool low() const { return led == 4; }
  State state(uint32_t now) const { return fresh(now) ? shown : NoReading; }
  // What one block says, before two polls agree.
  State classify() const {
    if (charger == 3) return OnBattery;  // No USB: the board is running on a cell, so one is there.
    if (floating) return NoBattery;
    switch (charger) {
      case 1: return Charging;
      case 2: return Charged;
      case 0: return Idle;
      default: return Fault;
    }
  }
  static const char* name(State s) {
    const char* names[] = {"No reading", "No battery", "Charging", "Charged", "On battery", "Idle", "Charger fault"};
    return names[s];
  }
  static const char* ledName(uint8_t led) {
    const char* names[] = {"Off", "Red", "Green", "Off", "Red, blinking"};
    return led < 5 ? names[led] : "Unknown";
  }
};
