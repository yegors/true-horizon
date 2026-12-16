#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <Wire.h>
#include <bmp5_defs.h>
#include <driver/gpio.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>
#include <PodLink.h>
#include <FirmwareVersion.h>
#include <SensorFilters.h>
#include <Preferences.h>

// Shared snapshot. The laser task, the sampling loop and the UDP server each
// touch it only while holding frameLock.
PodLink::Reply latest{};
portMUX_TYPE frameLock = portMUX_INITIALIZER_UNLOCKED;
bool zeroRequested = false;  // UDP server -> loop handoff, under frameLock.
constexpr unsigned pitotLifetimeMs = PitotIndication::lifetime;
constexpr unsigned airLifetimeMs = 3000;  // The SHT41 is read once a second.
PitotIndication pitotTape;

// ---- Staying alive ---------------------------------------------------------------------------
// The pod is on a wing with no switch: nothing is there to unplug it. During testing a pod left on
// answered the cabin for 275 s with no sensor in its replies, until it was unplugged: its sampling loop
// had stopped (its sequence moved on only with the laser's restarts) while this file's radio task went on
// answering. Where it had stopped is not known. So:
//   - the loop and the radio task are watched (the chip's task watchdog): one that does not come round in
//     8 s restarts the pod, and the pod that starts then says why and where the loop was;
//   - the I2C bus is cleared by hand at each start, and again while the barometer and the pitot both stay
//     silent: a sensor left holding the data line in the middle of a byte lets go after nine clocks;
//   - a laser silent for a while has its serial port closed and opened again;
//   - what this start was and what was done goes to the cabin in every reply (PodLink::Health), and so
//     into its blackbox. The pod keeps no log of its own.
// Kept through a restart, lost with the power.
RTC_NOINIT_ATTR uint32_t keptMark;
RTC_NOINIT_ATTR uint8_t keptRestarts, keptStep, keptLastStep;
constexpr uint32_t keptMagic = 0x31444f50;  // "POD1"
constexpr uint32_t watchMs = 8000;
uint8_t busRecoveries;
inline void at(PodLink::LoopStep step) {
  keptStep = step;
}
void startWatch() {
  esp_task_wdt_config_t watch{};
  watch.timeout_ms = watchMs;
  watch.idle_core_mask = 1;  // Core 0's idle task, as the core watches it already.
  watch.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&watch) != ESP_OK) esp_task_wdt_init(&watch);
}
PodLink::Health startHealth() {
  int reason = int(esp_reset_reason());
  if (keptMark != keptMagic || reason == ESP_RST_POWERON) {
    keptMark = keptMagic;
    keptRestarts = keptLastStep = 0;
  } else if (PodLink::unaskedReset(reason)) {
    if (keptRestarts < 15) keptRestarts++;
    keptLastStep = keptStep <= PodLink::StepWait ? keptStep : 0;
  }
  keptStep = PodLink::StepNone;
  Serial.printf("# start: %s; %u not asked for since power on, the last with the loop at %s\n", PodLink::resetName(reason),
                unsigned(keptRestarts), PodLink::stepName(PodLink::LoopStep(keptLastStep)));
  return {uint8_t(reason + 1), uint8_t(keptRestarts | keptLastStep << 4), 0};
}

// Copy the snapshot and clear anything that has gone stale since it was sampled.
PodLink::Reply snapshotFor(const PodLink::Request& request, uint32_t rxMs) {
  portENTER_CRITICAL(&frameLock);
  if (PodLink::startsZero(request.zeroId, latest.zeroId)) {
    latest.zeroId = request.zeroId;
    latest.zeroState = PodLink::ZeroCollecting;
    zeroRequested = true;
  }
  PodLink::Reply reply = latest;
  portEXIT_CRITICAL(&frameLock);
  reply.request = request;
  reply.podRxMs = rxMs;
  reply.podTxMs = millis();
  uint32_t now = reply.podTxMs;
  if (now - reply.pressureMs >= 1000) reply.sensors &= ~PodLink::Pressure;
  if (now - reply.airTempMs >= airLifetimeMs) reply.sensors &= ~PodLink::AirTemp;
  if (now - reply.pitotReadMs > pitotLifetimeMs) {
    reply.diag.airCount = 0;
    reply.differentialPa = NAN;
  }
  if (now - reply.airspeedMs >= pitotLifetimeMs) {
    reply.sensors &= ~PodLink::Airspeed;
    reply.airspeedCentiKt = 0;
  }
  if (now - reply.uartMs > PodLink::rangeLifetime(reply.periodMs)) {
    reply.sensors &= ~PodLink::Range;
    reply.rangeDm = 0;
    if (reply.diag.laser != PodLink::InvalidFrame) {
      reply.diag.laser = PodLink::Silent;
      reply.diag.laserCount = 0;
    }
  }
  return reply;
}

// Bench fade, from USB 'm' and a digit: requests are dropped unanswered and unheard until this
// time, as if the radio path had faded both ways. Beacons and the association are kept.
volatile uint32_t muteUntil = 0;
bool muted() {
  return int32_t(muteUntil - millis()) > 0;
}

void servePod(void*) {
  WiFi.mode(WIFI_AP);
  uint8_t address[6];
  while (esp_read_mac(address, ESP_MAC_WIFI_SOFTAP) != ESP_OK) delay(500);
  char name[24];
  snprintf(name, sizeof(name), "%s%02X%02X%02X", PodLink::prefix, address[3], address[4], address[5]);
  while (!WiFi.softAP(name, PodLink::networkKey, PodLink::channel, false, 1)) delay(1000);
  WiFiUDP udp;
  while (!udp.begin(PodLink::port)) delay(500);
  Serial.printf("# WiFi pod %s protocol v%u\n", name, PodLink::version);
  // A cabin that restarts leaves its association behind. The access point then makes the
  // returning cabin wait about a second and a half while it checks the old one is gone. A
  // cabin asks for data many times a second, so one that has been joined and silent for two
  // seconds is let go, and its next association is a clean one.
  constexpr uint32_t silentMs = 2000;
  uint32_t heardAt = millis();
  bool joined = false;
  esp_task_wdt_add(nullptr);  // Watched from here on: a radio task that stops answering restarts the pod.
  for (;;) {
    esp_task_wdt_reset();
    bool present = WiFi.softAPgetStationNum() > 0;
    if (present && !joined) heardAt = millis();
    joined = present;
    // In a real fade the release would not reach the cabin either, which then learns of it from
    // the pod's answer to its first frame afterwards. A bench fade releases it as it ends.
    if (joined && !muted() && millis() - heardAt >= silentMs) {
      esp_wifi_deauth_sta(0);
      heardAt = millis();
      Serial.println("# WiFi cabin silent: association released");
    }
    int size = udp.parsePacket();
    if (size && muted()) {
      udp.clear();
    } else if (size) {
      uint32_t rxMs = millis();
      heardAt = rxMs;
      PodLink::Request request{};
      int n = udp.read(reinterpret_cast<uint8_t*>(&request), sizeof(request));
      bool ours = size == int(sizeof(request)) && n == size && request.magic == PodLink::magic;
      if (ours && udp.beginPacket(udp.remoteIP(), udp.remotePort())) {
        PodLink::Reply reply = snapshotFor(request, rxMs);
        udp.write(reinterpret_cast<const uint8_t*>(&reply), sizeof(reply));
        udp.endPacket();
      }
      udp.clear();
    }
    delay(10);
  }
}

constexpr int laserRx = 16, laserTx = 17;
constexpr uint8_t shot[] = {0x55, 0xaa, 0x88, 0xff, 0xff, 0xff, 0xff, 0x84};
constexpr uint8_t standby = BMP5_DEEP_DISABLE_MSK | (BMP5_ODR_10_HZ << BMP5_ODR_POS);
uint8_t bmpAddress;
constexpr int bmpSda = 21, bmpScl = 22;

bool readReg(uint8_t addr, uint8_t reg, uint8_t* out, uint8_t count) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) || Wire.requestFrom(addr, count) != count) return false;
  return Wire.readBytes(out, count) == count;
}

bool writeReg(uint8_t addr, uint8_t reg, uint8_t value) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

void inspectPressureBus() {
  Serial.printf("# I2C idle D21=%d D22=%d\n", gpio_get_level(GPIO_NUM_21), gpio_get_level(GPIO_NUM_22));
  unsigned responders = 0;
  for (uint8_t addr = 8; addr < 120; addr++) {
    esp_task_wdt_reset();  // On a dead bus each address waits out its time.
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() != 0) continue;
    responders++;
    Serial.printf("# I2C ACK 0x%02x\n", addr);
    if (addr != 0x46 && addr != 0x47) continue;
    // All its registers but the FIFO's data (0x29), reading which takes from it: 16 a line.
    for (unsigned row = 0; row < 8; row++) {
      Serial.printf("# regs %02x:", row * 16);
      for (unsigned i = 0; i < 16; i++) {
        uint8_t value;
        bool got = row * 16 + i != 0x29 && readReg(addr, uint8_t(row * 16 + i), &value, 1);
        if (got) Serial.printf(" %02x", value);
        else Serial.print(" --");
      }
      Serial.println();
    }
  }
  Serial.printf("# I2C responders=%u\n", responders);
  if (responders) return;
  // Check for crossed data/clock jumpers, then restore the normal pin assignment.
  Wire.end();
  if (Wire.begin(bmpScl, bmpSda, 100000)) {
    for (uint8_t addr : {0x47, 0x46}) {
      uint8_t id;
      if (readReg(addr, BMP5_REG_CHIP_ID, &id, 1)) Serial.printf("# reversed 0x%02x ID=%02x\n", addr, id);
    }
    Wire.end();
  }
  Wire.begin(bmpSda, bmpScl, 100000);
  Serial.println("# I2C normal pins restored");
}

// Nine clocks and a stop by hand, with the bus's own driver off the pins: a sensor that was cut off in the
// middle of a byte holds the data line low until it has been clocked to the byte's end.
void clearBus() {
  pinMode(bmpSda, INPUT_PULLUP);
  pinMode(bmpScl, OUTPUT_OPEN_DRAIN);
  digitalWrite(bmpScl, HIGH);
  delayMicroseconds(5);
  for (int i = 0; i < 9; i++) {
    digitalWrite(bmpScl, LOW);
    delayMicroseconds(5);
    digitalWrite(bmpScl, HIGH);
    delayMicroseconds(5);
  }
  // The stop: the data line taken low with the clock low, then let rise with the clock high.
  digitalWrite(bmpScl, LOW);
  delayMicroseconds(5);
  pinMode(bmpSda, OUTPUT_OPEN_DRAIN);
  digitalWrite(bmpSda, LOW);
  delayMicroseconds(5);
  digitalWrite(bmpScl, HIGH);
  delayMicroseconds(5);
  digitalWrite(bmpSda, HIGH);
  delayMicroseconds(5);
  pinMode(bmpSda, INPUT_PULLUP);
  pinMode(bmpScl, INPUT_PULLUP);
}

BarometerSetup barometer;
uint8_t findBarometer() {
  for (uint8_t addr : {0x47, 0x46}) {
    uint8_t id;
    if (!readReg(addr, BMP5_REG_CHIP_ID, &id, 1) || id != BMP585_CHIP_ID) continue;
    // From its own defaults each time: a setting gone wrong is not one of the two set here.
    writeReg(addr, BMP5_REG_CMD, BMP5_SOFT_RESET_CMD);
    delayMicroseconds(BMP5_DELAY_US_SOFT_RESET + 1000);
    if (!writeReg(addr, BMP5_REG_ODR_CONFIG, standby)) continue;
    delayMicroseconds(BMP5_DELAY_US_STANDBY);
    uint8_t osr = BMP5_PRESS_EN_MSK | (BMP5_OVERSAMPLING_16X << BMP5_PRESS_OS_POS) | BMP5_OVERSAMPLING_2X;
    uint8_t now[BarometerSetup::count];
    if (writeReg(addr, BMP5_REG_OSR_CONFIG, osr) && readReg(addr, BarometerSetup::first, now, sizeof(now)) &&
        barometer.take(now, osr, standby))
      return addr;
  }
  return 0;
}

bool samplePressure(float& pressure, float& temperature, PodLink::Diagnostics& diag) {
  if (!bmpAddress) bmpAddress = findBarometer();
  if (!bmpAddress || !writeReg(bmpAddress, BMP5_REG_ODR_CONFIG, standby | BMP5_POWERMODE_FORCED))
    return false;
  delay(65);  // Allow the forced conversion to finish before reading the coherent six-byte snapshot.
  uint8_t setup[BarometerSetup::count];
  auto& data = diag.bmpBytes;
  if (!readReg(bmpAddress, BarometerSetup::first, setup, sizeof(setup))) return false;
  int wrong = barometer.changed(setup);
  if (wrong >= 0)
    Serial.printf("# barometer setting %02x was %02x for %02x: reset and set up again\n", BarometerSetup::first + wrong,
                  setup[wrong], barometer.given[wrong]);
  if (!barometer.holds(setup) ||
      !readReg(bmpAddress, BMP5_REG_TEMP_DATA_XLSB, data, sizeof(data)))
    return false;
  diag.bmpAddress = bmpAddress;
  int32_t rawT = data[0] | (data[1] << 8) | (data[2] << 16);
  temperature = (rawT - ((rawT & 0x800000) ? 0x1000000 : 0)) / 65536.f;
  pressure = (data[3] | (data[4] << 8) | (data[5] << 16)) / 6400.f;
  return pressure >= 300 && pressure <= 1250;
}

// Keep the UART parser running across polls so an unsolicited startup frame can
// be captured even before the first range request or between two measurements.
uint8_t laserWindow[8], laserUsed;
uint8_t bootSeen, bootStatus, bootError;
PodLink::AngleResult angleState = PodLink::NotQueried;
uint8_t angleStatus, angleHigh, angleLow;
uint32_t angleAt;

bool consumeLaser(uint8_t byte) {
  if (laserUsed == 8) {
    memmove(laserWindow, laserWindow + 1, 7);
    laserUsed = 7;
  }
  laserWindow[laserUsed++] = byte;
  if (laserUsed != 8 || laserWindow[0] != 0x55 || laserWindow[1] != 0xaa) return false;
  uint8_t sum = 0;
  for (int i = 0; i < 7; i++) sum += laserWindow[i];
  if (sum != laserWindow[7]) return false;
  if (laserWindow[2] == 0x80 && laserWindow[4] == 0 && laserWindow[5] == 0) {
    bootSeen = 1;
    bootStatus = laserWindow[3];
    bootError = laserWindow[6];
    angleState = PodLink::NotQueried;
  }
  laserUsed = 0;
  return true;
}

// Preserve up to eight actual received bytes even if a reply is truncated or corrupt.
bool queryLaser(const uint8_t* command, uint16_t timeout, uint8_t* result, uint8_t& count) {
  while (Serial2.available()) consumeLaser(Serial2.read());
  count = 0;
  Serial2.write(command, 8);
  uint32_t start = millis();
  while (millis() - start < timeout) {
    if (!Serial2.available()) {
      delay(1);
      continue;
    }
    uint8_t byte = Serial2.read();
    if (count == 8) {
      memmove(result, result + 1, 7);
      count = 7;
    }
    result[count++] = byte;
    if (consumeLaser(byte)) {
      if (laserWindow[2] == command[2] && laserWindow[4] == 0xff) {
        memcpy(result, laserWindow, 8);
        count = 8;
        return true;
      }
      // A valid frame addressed to a different command is not a corrupt reply.
      count = 0;
    }
  }
  return false;
}

void copyLaserDiagnostics(PodLink::Diagnostics& d) {
  d.bootSeen = bootSeen;
  d.bootStatus = bootStatus;
  d.bootError = bootError;
  d.angleState = angleState;
  d.angleStatus = angleStatus;
  d.angleHigh = angleHigh;
  d.angleLow = angleLow;
}

void publishShot(uint32_t rx, unsigned period, uint16_t probeMs) {
  uint16_t dm = (laserWindow[5] << 8) | laserWindow[6];
  bool ok = laserWindow[3] == 1 && dm != 0 && dm != 0xffff;
  portENTER_CRITICAL(&frameLock);
  latest.diag.laser = ok ? PodLink::Measured : PodLink::NoReturn;
  latest.diag.laserCount = 8;
  memcpy(latest.diag.laserBytes, laserWindow, 8);
  copyLaserDiagnostics(latest.diag);
  latest.rangeDm = ok ? dm : 0;
  latest.sensors = (latest.sensors & ~PodLink::Range) | (ok ? PodLink::Range : 0);
  ++latest.shotSequence;
  latest.uartMs = rx;
  latest.periodMs = period;
  latest.probeMs = probeMs;
  ++latest.sequence;
  portEXIT_CRITICAL(&frameLock);
}

void streamLaser(void*) {
  constexpr uint8_t stop[] = {0x55, 0xaa, 0x8e, 0xff, 0xff, 0xff, 0xff, 0x8a};
  constexpr uint8_t continuous[] = {0x55, 0xaa, 0x89, 0xff, 0xff, 0xff, 0xff, 0x85};
  constexpr uint8_t angle[] = {0x55, 0xaa, 0x8a, 0xff, 0xff, 0xff, 0xff, 0x86};
  unsigned silentRounds = 0;
  for (;;) {
    // A laser with nothing to say for eight rounds of this (26 s): its serial port is closed and opened
    // again, in case it is the port that has stopped hearing.
    if (silentRounds && silentRounds % 8 == 0) {
      Serial2.end();
      delay(20);
      Serial2.begin(115200, SERIAL_8N1, laserRx, laserTx);
      Serial.println("# laser silent: its serial port opened again");
    }
    uint8_t bytes[8]{}, count;
    queryLaser(stop, 250, bytes, count);
    uint32_t start = millis();
    bool probe = queryLaser(shot, 1000, bytes, count);
    uint16_t latency = probe ? uint16_t(millis() - start) : 0;
    Serial.printf("# laser probe_ms=%u status=%d\n", latency, probe ? int(bytes[3]) : -1);
    bool gotAngle = queryLaser(angle, 250, bytes, count);
    angleState = !gotAngle ? PodLink::NoAngleReply : bytes[3] == 1 ? PodLink::AngleValid : PodLink::AngleFailed;
    angleStatus = bytes[3];
    angleHigh = bytes[5];
    angleLow = bytes[6];
    angleAt = millis();
    Serial2.write(continuous, sizeof(continuous));
    uint32_t last = millis();
    bool first = true;
    unsigned period = 500;
    uint8_t lastBytes[8]{}, used = 0;
    while (millis() - last < 1700) {
      if (angleState == PodLink::AngleValid && millis() - angleAt >= 4000) {
        Serial2.write(angle, sizeof(angle));
        angleAt = millis();
        angleState = PodLink::NoAngleReply;
      }
      if (!Serial2.available()) {
        delay(1);
        continue;
      }
      uint8_t byte = Serial2.read();
      if (used == 8) {
        memmove(lastBytes, lastBytes + 1, 7);
        used = 7;
      }
      lastBytes[used++] = byte;
      if (!consumeLaser(byte)) continue;
      uint8_t cmd = laserWindow[2];
      if (cmd == 0x8a && laserWindow[4] == 0xff) {
        angleStatus = laserWindow[3];
        angleHigh = laserWindow[5];
        angleLow = laserWindow[6];
        angleState = angleStatus == 1 ? PodLink::AngleValid : PodLink::AngleFailed;
      }
      if (cmd != 0x89 || laserWindow[4] != 0xff) {
        used = 0;
        continue;
      }
      uint32_t rx = millis();
      if (!first) period = (3 * period + min(uint32_t(1000), rx - last) + 2) / 4;
      last = rx;
      first = false;
      used = 0;
      silentRounds = 0;
      publishShot(rx, period, latency);
    }
    silentRounds++;
    // Silence: report what (if anything) arrived, then restart the laser.
    portENTER_CRITICAL(&frameLock);
    latest.sensors &= ~PodLink::Range;
    latest.rangeDm = 0;
    ++latest.sequence;
    latest.diag.laser = used ? PodLink::InvalidFrame : PodLink::Silent;
    latest.diag.laserCount = used;
    memcpy(latest.diag.laserBytes, lastBytes, used);
    portEXIT_CRITICAL(&frameLock);
  }
}

// SHT41 out in the air, at 0x44 on the same bus. Asked once a second and read on a later loop, so
// the loop never waits for its 8 ms conversion and the sensor barely warms itself. Optional: with
// none fitted, the pod simply never reports AirTemp.
constexpr uint8_t sht41Address = 0x44, sht41Measure = 0xfd;  // High repeatability, no heater.
bool airAsked;
uint32_t airAskedAt;
bool sampleAir(uint32_t now, float& celsius, float& percent) {
  bool got = false;
  if (airAsked && now - airAskedAt >= 10) {
    airAsked = false;
    uint8_t frame[6];
    got = Wire.requestFrom(sht41Address, uint8_t(sizeof(frame))) == sizeof(frame) &&
          Wire.readBytes(frame, sizeof(frame)) == sizeof(frame) && PodLink::decodeSht4x(frame, celsius, percent) &&
          celsius >= -45 && celsius <= 85;
  }
  if (!airAsked && now - airAskedAt >= 1000) {
    Wire.beginTransmission(sht41Address);
    Wire.write(sht41Measure);
    airAsked = Wire.endTransmission() == 0;
    airAskedAt = now;
  }
  return got;
}

void samplePitot(PodLink::Diagnostics& diag) {
  constexpr uint8_t address = 0x28;
  Wire.requestFrom(address, uint8_t(sizeof(diag.airBytes)));
  while (Wire.available() && diag.airCount < sizeof(diag.airBytes))
    diag.airBytes[diag.airCount++] = Wire.read();
}

Preferences pitotPrefs;
float pitotZero = NAN;
uint32_t zeroStarted;
uint32_t zeroSampleAt;
unsigned zeroSamples, zeroSum, zeroMin, zeroMax;

void setZeroState(PodLink::ZeroState state) {
  portENTER_CRITICAL(&frameLock);
  latest.zeroState = state;
  latest.zeroCounts = pitotZero;
  portEXIT_CRITICAL(&frameLock);
}

void startPitotZero() {
  zeroStarted = millis();
  zeroSamples = zeroSum = zeroMax = 0;
  zeroMin = 16383;
  setZeroState(PodLink::ZeroCollecting);
  Serial.println("# Pitot zero: collecting still-air samples");
}

// Only an explicit still-air calibration changes the reference. Never auto-zero on boot.
void collectPitotZero(const PodLink::Diagnostics& d) {
  if (!zeroStarted) return;
  if (millis() - zeroStarted > 10000) {
    Serial.println("# Pitot zero: timed out");
    zeroStarted = 0;
    setZeroState(PodLink::ZeroTimeout);
    return;
  }
  if (d.airCount != 4 || d.airBytes[0] >> 6) return;
  if (zeroSamples && millis() - zeroSampleAt < 200) return;
  zeroSampleAt = millis();
  unsigned count = PodLink::pitotCounts(d);
  zeroMin = min(zeroMin, count);
  zeroMax = max(zeroMax, count);
  zeroSum += count;
  if (++zeroSamples != 16) return;
  zeroStarted = 0;
  float candidate = zeroSum / 16.f;
  if (zeroMax - zeroMin > 24 || fabsf(candidate - 8192) > 320) {
    Serial.println("# Pitot zero: pressure unstable or outside zero window");
    setZeroState(PodLink::ZeroUnstable);
  } else if (pitotPrefs.putFloat("zero", candidate) == sizeof(float)) {
    pitotZero = candidate;
    Serial.printf("# Pitot zero saved: %.2f counts\n", candidate);
    setZeroState(PodLink::ZeroSaved);
  } else {
    Serial.println("# Pitot zero: storage unavailable");
    setZeroState(PodLink::ZeroStorage);
  }
}

void setup() {
  Serial.begin(115200);
  Serial.printf("\n# True Horizon pod %s\n", firmware::full);
  if (pitotPrefs.begin("pitot", false)) pitotZero = pitotPrefs.getFloat("zero", NAN);
  PodLink::Health health = startHealth();
  Serial2.begin(115200, SERIAL_8N1, laserRx, laserTx);
  clearBus();
  Wire.begin(bmpSda, bmpScl, 100000);
  delay(300);
  latest.version = PodLink::version;
  latest.boot = esp_random();
  latest.health = health;
  latest.zeroCounts = pitotZero;
  latest.differentialPa = NAN;
  startWatch();  // Before the tasks, which join it.
  xTaskCreate(streamLaser, "laser_rx", 4096, nullptr, 2, nullptr);
  xTaskCreate(servePod, "pod_server", 6144, nullptr, 1, nullptr);
  Serial.println("cycle_ms,laser_status,slant_range_m,bmp_status,pressure_hpa,temp_c,air_c,rh_pct");
  esp_task_wdt_add(nullptr);  // This task runs loop() next: watched from here on.
}

// The bus started again: its driver off, the lines cleared by hand, its driver on, and every sensor on it
// looked for afresh. While the barometer and the pitot both stay silent (the SHT41 is optional, and one
// sensor silent alone is that sensor's fault, not the bus's): after a second, then at 5 s, 10 s, 20 s, 40 s
// and each minute, so a pod with no sensor fitted is not always at it.
uint32_t busSilentAt, busTriedAt, busWaitMs;
void watchBus(bool silent, uint32_t now) {
  if (!silent) {
    busSilentAt = 0;
    return;
  }
  if (!busSilentAt) {
    busSilentAt = busTriedAt = now ? now : 1;
    busWaitMs = 1000;
  }
  if (now - busTriedAt < busWaitMs) return;
  busTriedAt = now;
  busWaitMs = busWaitMs < 5000 ? 5000 : busWaitMs < 40000 ? busWaitMs * 2 : 60000;
  Wire.end();
  clearBus();
  Wire.begin(bmpSda, bmpScl, 100000);
  bmpAddress = 0;
  airAsked = false;
  if (busRecoveries < 255) busRecoveries++;
  Serial.printf("# I2C silent for %lu ms: bus cleared and started again (%u)\n", (unsigned long)(now - busSilentAt),
                unsigned(busRecoveries));
}

// On the bench: what a bad connector, a burst of interference or a sensor that hangs does to the sensor bus. From a
// task of its own, and while the loop is at a step that uses the bus, so that it falls in the middle of transfers: one
// line or both are pulled low for 2 us to 200 ms. The pad itself is held, so that the line stays low whatever the bus
// driver does with the pin, as it would with another chip holding it.
volatile bool disturbing = false;
void disturbBus(void*) {
  const gpio_num_t pins[] = {gpio_num_t(bmpSda), gpio_num_t(bmpScl)};
  const uint32_t signals[] = {I2CEXT0_SDA_OUT_IDX, I2CEXT0_SCL_OUT_IDX};
  uint32_t until = millis() + 20000, pulls = 0;
  while (int32_t(millis() - until) < 0) {
    // Until a transfer may be under way, then a moment into it.
    uint32_t from = micros();
    while (!(keptStep == PodLink::StepBarometer || keptStep == PodLink::StepPitot || keptStep == PodLink::StepOutsideAir) &&
           micros() - from < 150000) {}
    delayMicroseconds(esp_random() % 1200);
    uint32_t roll = esp_random();
    int lines = roll % 3;  // The data, the clock, both.
    // One in four outlasts the driver's own limit, 50 ms, more often than not.
    uint32_t us = roll >> 8 & 3 ? 2 + (roll >> 12) % 300 : 1000 + (roll >> 12) % 199000;
    for (int i = 0; i < 2; i++) {
      if (lines != 2 && lines != i) continue;
      gpio_set_level(pins[i], 0);
      esp_rom_gpio_connect_out_signal(pins[i], SIG_GPIO_OUT_IDX, false, false);
      gpio_hold_en(pins[i]);
      // Behind the hold the pin is the bus controller's again.
      esp_rom_gpio_connect_out_signal(pins[i], signals[i], false, false);
      gpio_set_level(pins[i], 1);
    }
    delayMicroseconds(us);
    for (int i = 0; i < 2; i++)
      if (lines == 2 || lines == i) gpio_hold_dis(pins[i]);
    pulls++;
    delay(1);
  }
  Serial.printf("# sensor bus disturbed %lu times in 20 s; started again %u times\n", (unsigned long)pulls, unsigned(busRecoveries));
  disturbing = false;
  vTaskDelete(nullptr);
}
bool readCommands() {
  bool inspect = false;
  static bool fadeNext = false;  // 'm' was the last byte: a digit of seconds follows.
  static bool busNext = false;   // 'b' was the last byte: '!' disturbs the sensor bus for 20 s.
  static bool hangNext = false;  // 'w' was the last byte: '!' stops the loop, to see the watchdog start the pod again.
  // No more bytes in one pass than a line holds: a serial line with noise on it is not to keep the loop here.
  for (int taken = 0; taken < 64 && Serial.available(); taken++) {
    int command = Serial.read();
    if (fadeNext && command >= '1' && command <= '9') {
      muteUntil = millis() + uint32_t(command - '0') * 1000;
      Serial.printf("# WiFi bench fade %c s\n", command);
    }
    if (hangNext && command == '!') {
      Serial.printf("# loop stopped on purpose: the watchdog restarts the pod in %lu s\n", (unsigned long)(watchMs / 1000));
      for (;;) delay(100);
    }
    hangNext = command == 'w';
    if (busNext && command == '!' && !disturbing) {
      Serial.println("# sensor bus disturbed on purpose for 20 s");
      disturbing = xTaskCreatePinnedToCore(disturbBus, "disturb", 3072, nullptr, 2, nullptr, 0) == pdPASS;
    }
    busNext = command == 'b';
    if (command == 'h')
      Serial.printf("# health: start %s; %u not asked for since power on, the last with the loop at %s; I2C bus started again %u times\n",
                    PodLink::resetName(latest.health.resetReason - 1), unsigned(latest.health.unasked()),
                    PodLink::stepName(latest.health.lastStep()), unsigned(busRecoveries));
    fadeNext = command == 'm';
    if (command == 'i') inspect = true;
    if (command == 'z') startPitotZero();
  }
  portENTER_CRITICAL(&frameLock);
  bool remote = zeroRequested;
  zeroRequested = false;
  portEXIT_CRITICAL(&frameLock);
  if (remote) startPitotZero();
  return inspect;
}

void printMatek(const PodLink::Diagnostics& diag) {
  Serial.printf("# Matek bytes=%u", diag.airCount);
  if (diag.airCount == sizeof(diag.airBytes)) {
    Serial.printf(" raw=%02x %02x %02x %02x", diag.airBytes[0], diag.airBytes[1], diag.airBytes[2],
                  diag.airBytes[3]);
    Serial.printf(" status=%u", diag.airBytes[0] >> 6);
    Serial.printf(" pressure_counts=%u temp_counts=%u", PodLink::pitotCounts(diag),
                  PodLink::pitotTempCounts(diag));
  }
  Serial.println();
}

// The last two columns are the SHT41's latest reading, empty while it has none.
void printCsvRow(uint32_t start, PodLink::LaserResult result, uint16_t range, bool bmpOk, float pressure,
                 float temperature, bool airOk, float airC, float airPct) {
  const char* labels[] = {"timeout", "ok", "no_return", "bad_frame"};
  Serial.printf("%lu,%s,", (unsigned long)start, labels[result]);
  if (result == PodLink::Measured) Serial.print(range * .1f, 1);
  if (bmpOk)
    Serial.printf(",ok,%.2f,%.2f", pressure, temperature);
  else
    Serial.print(",missing_or_invalid,,");
  if (airOk)
    Serial.printf(",%.2f,%.1f\n", airC, airPct);
  else
    Serial.println(",,");
}

void loop() {
  esp_task_wdt_reset();
  at(PodLink::StepCommands);
  bool inspect = readCommands();
  if (inspect) inspectPressureBus();
  uint32_t start = millis();
  float pressure = NAN, temperature = NAN;
  PodLink::Diagnostics diag{};
  at(PodLink::StepBarometer);
  bool bmpOk = samplePressure(pressure, temperature, diag);
  if (!bmpOk) bmpAddress = 0;
  at(PodLink::StepPitot);
  samplePitot(diag);
  collectPitotZero(diag);
  unsigned airStatus = diag.airCount == 4 ? diag.airBytes[0] >> 6 : 3;
  unsigned counts = PodLink::pitotCounts(diag);
  // Type A, +/-1 psi across 80% of 14 bits. Bench probe pressure drives counts down.
  float q = (pitotZero - counts) * (2.f * 6894.757f / (0.8f * 16383.f));
  bool pressureOk = !zeroStarted && isfinite(q) && airStatus == 0 && counts >= 1638 && counts <= 14746;
  bool missed = !zeroStarted && (diag.airCount != 4 || airStatus == 2);
  uint32_t now = millis();
  pitotTape.update(now, missed, pressureOk, q);
  if (inspect) printMatek(diag);
  bmpOk = bmpOk && isfinite(temperature) && temperature >= -40 && temperature <= 85;
  float airC = NAN, airPct = NAN;
  at(PodLink::StepOutsideAir);
  bool airNew = sampleAir(now, airC, airPct);
  if (inspect) Serial.printf("# SHT41 %s\n", airNew ? "read" : airAsked ? "converting" : "no reply");
  watchBus(!bmpOk && diag.airCount != sizeof(diag.airBytes), now);

  at(PodLink::StepPublish);
  portENTER_CRITICAL(&frameLock);
  latest.health.busRecoveries = busRecoveries;
  if (pitotTape.current(now)) {
    latest.sensors |= PodLink::Airspeed;
    latest.airspeedCentiKt = lroundf(pitotTape.knots * 100);
    latest.airspeedMs = pitotTape.goodAt;
  } else {
    latest.sensors &= ~PodLink::Airspeed;
    latest.airspeedCentiKt = 0;
  }
  latest.sensors = (latest.sensors & ~PodLink::Pressure) | (bmpOk ? PodLink::Pressure : 0);
  if (bmpOk) {
    latest.pressurePa = lroundf(pressure * 100);
    latest.temperatureCentiC = lroundf(temperature * 100);
    latest.pressureMs = now;
  }
  if (airNew) {
    latest.sensors |= PodLink::AirTemp;
    latest.airTempCentiC = lroundf(airC * 100);
    latest.humidityCentiPct = lroundf(airPct * 100);
    latest.airTempMs = now;
  } else if (now - latest.airTempMs >= airLifetimeMs) {
    latest.sensors &= ~PodLink::AirTemp;
  }
  bool airOk = latest.sensors & PodLink::AirTemp;
  float shownC = latest.airTempCentiC * .01f, shownPct = latest.humidityCentiPct * .01f;
  latest.diag.bmpAddress = diag.bmpAddress;
  memcpy(latest.diag.bmpBytes, diag.bmpBytes, 6);
  latest.diag.airCount = diag.airCount;
  memcpy(latest.diag.airBytes, diag.airBytes, 4);
  latest.differentialPa = pressureOk ? q : NAN;
  latest.pitotReadMs = now;
  ++latest.sequence;
  auto result = latest.diag.laser;
  uint16_t range = latest.rangeDm;
  bool rangeStale = millis() - latest.uartMs > PodLink::rangeLifetime(latest.periodMs);
  if (result != PodLink::InvalidFrame && rangeStale) result = PodLink::Silent;
  portEXIT_CRITICAL(&frameLock);

  at(PodLink::StepReport);
  printCsvRow(start, result, range, bmpOk, pressure, temperature, airOk, shownC, shownPct);
  // Approximately 10 Hz whether or not the BMP completed its 65 ms conversion.
  at(PodLink::StepWait);
  uint32_t elapsed = millis() - start;
  delay(elapsed < 100 ? 100 - elapsed : 1);
}
