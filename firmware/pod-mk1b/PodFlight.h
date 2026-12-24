#pragma once
// MK1-B's attitude and compass, and its link to the panel: one task reads the gyro, the accelerometer and the
// magnetometer and works out the attitude (PodAttitude.h, the code the simulator flies), and one keeps the access
// point, answers the panel's requests and sends it the attitude 50 times a second (PodLink::AttitudeFrame).
//
// Not here yet: the airspeed, the pressure, the outside air, the laser and the cell. Each reply says so. Without an
// airspeed the attitude is the gyro's alone while the pod turns: good for a minute or two of turning.
#include <Arduino.h>
#include <Preferences.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <PodAttitude.h>
#include <PodLink.h>
#include "PodBoard.h"
#include "PodMotion.h"

namespace pod {

// Mode 0 at 1 MHz: the RM3100's limit, and slow enough for the ICM-45686's loose bench wires.
struct SpiPart {
  SPIClass& spi;
  int cs;
  void read(uint8_t reg, uint8_t* out, size_t count) { exchange(reg | 0x80, nullptr, out, count); }
  void write(uint8_t reg, const uint8_t* in, size_t count) { exchange(reg & 0x7f, in, nullptr, count); }
  void waitUs(uint32_t us) {
    if (us >= 2000) delay((us + 999) / 1000);
    else delayMicroseconds(us);
  }
  void exchange(uint8_t first, const uint8_t* in, uint8_t* out, size_t count) {
    spi.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
    digitalWrite(cs, LOW);
    spi.transfer(first);
    for (size_t i = 0; i < count; i++) {
      uint8_t v = spi.transfer(in ? in[i] : 0);
      if (out) out[i] = v;
    }
    digitalWrite(cs, HIGH);
    spi.endTransaction();
  }
};

portMUX_TYPE frameLock = portMUX_INITIALIZER_UNLOCKED;
PodLink::AttitudeFrame latest{};  // Under frameLock, as what follows.
bool haveFrame = false;
bool compassRead = false;
struct Seen {  // For the console.
  float force[3], rate[3], field[3], bank, pitch;
  bool imu, mag;
} seen{};
uint32_t bootId = 0;
volatile bool airspeedDoubted = false;  // As the panel last asked (PodLink::AirspeedDoubted). For the airspeed to come.
// The buses are this task's while it runs: the console's probe asks it to stand aside.
SemaphoreHandle_t buses = nullptr;

struct Task {
  SPIClass *imuSpi, *magSpi;
};

void motionTask(void* given) {
  Task on = *static_cast<Task*>(given);
  SpiPart imuBus{*on.imuSpi, board::imuCs}, magBus{*on.magSpi, board::magCs};
  static motion::Imu imu;
  static motion::Magnetometer mag;
  static PodAttitudeFilter filter;
  const motion::Axes imuAxes{{board::imuAxes[0], board::imuAxes[1], board::imuAxes[2]}},
      magAxes{{board::magAxes[0], board::magAxes[1], board::magAxes[2]}};
  // The gyro's bias, learned at rest on another day: a pod that starts in the air has it from here.
  Preferences saved;
  bool store = saved.begin("attitude", false);
  float bias[3];
  if (store && saved.getBytes("bias", bias, sizeof(bias)) == sizeof(bias) && isfinite(bias[0]) && isfinite(bias[1]) &&
      isfinite(bias[2]) && fmaxf(fabsf(bias[0]), fmaxf(fabsf(bias[1]), fabsf(bias[2]))) < PodAttitudeFilter::biasMost)
    filter.knownBias(bias);
  float kept[3] = {filter.restBias[0], filter.restBias[1], filter.restBias[2]};
  uint32_t triedImu = 0, triedMag = 0, checkedAt = 0, savedAt = 0, steppedAt = micros(), sentAt = 0, sampleMs = 0;
  uint16_t sequence = 0;
  float force[3] = {}, rate[3] = {}, forceSum[3] = {}, rateSum[3] = {};
  int summed = 0;
  bool first = true;
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, 1);
    xSemaphoreTake(buses, portMAX_DELAY);
    uint32_t us = micros(), ms = millis();
    // One that is not there, or has stopped, is started again every two seconds.
    if ((!imu.up || imu.silent(us)) && (first || ms - triedImu > 2000)) {
      triedImu = ms;
      imu.begin(imuBus);
      us = micros(), ms = millis();
    }
    if ((!mag.up || mag.silent(us)) && (first || ms - triedMag > 2000)) triedMag = ms, mag.begin(magBus);
    first = false;
    if (imu.up && ms - checkedAt > 1000) checkedAt = ms, imu.up = imu.asSet(imuBus);
    if (imu.up && imu.read(imuBus, us)) {
      float f[3], w[3];
      imuAxes.turn(imu.force, f), imuAxes.turn(imu.rate, w);
      for (int i = 0; i < 3; i++) forceSum[i] += f[i], rateSum[i] += w[i];
      summed++;
      sampleMs = ms;
    }
    if (mag.up && ms % 5 == 0) mag.read(magBus, us);
    xSemaphoreGive(buses);
    bool gyro = imu.up && !imu.silent(us), compass = mag.up && !mag.silent(us);
    // The filter at 200 Hz, on the mean of what came since its last step.
    if (gyro && summed && us - steppedAt >= 5000) {
      for (int i = 0; i < 3; i++) force[i] = forceSum[i] / summed, rate[i] = rateSum[i] / summed, forceSum[i] = rateSum[i] = 0;
      summed = 0;
      // No airspeed yet. When there is one it is NAN here while airspeedDoubted.
      filter.update(rate, force, NAN, (us - steppedAt) * 1e-6f);
      steppedAt = us;
    } else if (!gyro) {
      filter.reset();
      summed = 0, steppedAt = us;
      for (int i = 0; i < 3; i++) forceSum[i] = rateSum[i] = 0;
    }
    if (ms - sentAt < 1000 / PodLink::attitudeHz) continue;
    sentAt = ms;
    float field[3];
    magAxes.turn(mag.field, field);
    // A board whose way round is not checked would draw a bank that is not there: it is not sent as good.
    bool sendGyro = gyro && board::imuAxesChecked, sendField = compass && board::magAxesChecked;
    PodLink::AttitudeFrame frame = podAttitudeFrame(filter, sendGyro, rate, force, sendField ? field : nullptr, ++sequence,
                                                    bootId, gyro ? sampleMs : ms);
    portENTER_CRITICAL(&frameLock);
    latest = frame, haveFrame = sendGyro || sendField;
    compassRead = sendField;
    for (int i = 0; i < 3; i++) seen.force[i] = force[i], seen.rate[i] = rate[i], seen.field[i] = field[i];
    seen.bank = filter.bankDeg(), seen.pitch = filter.pitchDeg(), seen.imu = gyro, seen.mag = compass;
    portEXIT_CRITICAL(&frameLock);
    // The bias, when what was learned at rest has moved: at most every ten minutes, to spare the flash.
    if (store && filter.rested && (!savedAt || ms - savedAt > 600000)) {
      float moved = 0;
      for (int i = 0; i < 3; i++) moved = fmaxf(moved, fabsf(filter.restBias[i] - kept[i]));
      if (moved > .0003f) {
        for (int i = 0; i < 3; i++) kept[i] = filter.restBias[i];
        saved.putBytes("bias", kept, sizeof(kept));
        savedAt = ms;
      }
    }
  }
}

// What this pod can say of itself so far. The rest is marked as not there, never as zero.
PodLink::Reply answer(const PodLink::Request& request, uint32_t rxMs) {
  static uint16_t sequence = 0;
  PodLink::Reply r{};
  r.request = request;
  r.version = PodLink::version;
  r.boot = bootId;
  portENTER_CRITICAL(&frameLock);
  bool good = haveFrame && (latest.flags & PodLink::AttitudeGood), field = compassRead;
  portEXIT_CRITICAL(&frameLock);
  r.sensors = uint8_t((good ? PodLink::Attitude : 0) | (field ? PodLink::Compass : 0));
  // No pitot is read, so none can be zeroed: said at once instead of leaving the panel to wait.
  r.zeroId = request.zeroId;
  r.zeroState = request.zeroId ? PodLink::ZeroTimeout : PodLink::ZeroIdle;
  r.differentialPa = r.zeroCounts = r.board.firstPa = r.board.secondPa = NAN;
  r.board.hardware = PodLink::Mk1B;
  r.health.resetReason = uint8_t(esp_reset_reason() + 1);
  r.sequence = ++sequence;
  r.podRxMs = rxMs;
  r.podTxMs = millis();
  return r;
}

void radioTask(void*) {
  WiFi.mode(WIFI_AP);
  uint8_t address[6];
  while (esp_read_mac(address, ESP_MAC_WIFI_SOFTAP) != ESP_OK) delay(500);
  char name[24];
  snprintf(name, sizeof(name), "%s%02X%02X%02X", PodLink::prefix, address[3], address[4], address[5]);
  while (!WiFi.softAP(name, PodLink::networkKey, PodLink::channel, false, 1)) delay(1000);
  WiFiUDP udp;
  while (!udp.begin(PodLink::port)) delay(500);
  Serial.printf("# WiFi pod %s protocol v%u\n", name, PodLink::version);
  IPAddress cabin;
  uint16_t cabinPort = 0, sentSequence = 0;
  uint32_t heardAt = millis();
  bool joined = false;
  for (;;) {
    // A cabin that restarted leaves its association behind: let go after two silent seconds, as MK1's pod does
    // (firmware/pod, servePod).
    bool present = WiFi.softAPgetStationNum() > 0;
    if (present && !joined) heardAt = millis();
    joined = present;
    if (joined && millis() - heardAt >= 2000) {
      esp_wifi_deauth_sta(0);
      heardAt = millis();
      cabinPort = 0;
    }
    if (int size = udp.parsePacket()) {
      uint32_t rxMs = millis();
      PodLink::Request request{};
      int n = udp.read(reinterpret_cast<uint8_t*>(&request), sizeof(request));
      if (size == int(sizeof(request)) && n == size && request.magic == PodLink::magic) {
        heardAt = rxMs;
        cabin = udp.remoteIP(), cabinPort = udp.remotePort();
        airspeedDoubted = request.flags & PodLink::AirspeedDoubted;
        if (udp.beginPacket(cabin, cabinPort)) {
          PodLink::Reply reply = answer(request, rxMs);
          udp.write(reinterpret_cast<const uint8_t*>(&reply), sizeof(reply));
          udp.endPacket();
        }
      }
      udp.clear();
    }
    // The attitude, each frame once, to the cabin that last asked.
    if (cabinPort && joined) {
      portENTER_CRITICAL(&frameLock);
      PodLink::AttitudeFrame frame = latest;
      bool send = haveFrame && frame.sequence != sentSequence;
      portEXIT_CRITICAL(&frameLock);
      if (send && udp.beginPacket(cabin, cabinPort)) {
        sentSequence = frame.sequence;
        udp.write(reinterpret_cast<const uint8_t*>(&frame), sizeof(frame));
        udp.endPacket();
      }
    }
    delay(2);
  }
}

void start(SPIClass& imuSpi, SPIClass& magSpi) {
  static Task task;
  task = {&imuSpi, &magSpi};
  do bootId = esp_random(); while (!bootId);
  buses = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(motionTask, "motion", 8192, &task, 5, nullptr, 1);
  xTaskCreatePinnedToCore(radioTask, "radio", 8192, nullptr, 3, nullptr, 0);
}

// What the gyro, the accelerometer and the magnetometer read in the pod's axes, to check which way round each sits:
// nose up must read a positive pitch, right wing down a positive bank, and level +9.8 on z.
void printMotion() {
  portENTER_CRITICAL(&frameLock);
  Seen s = seen;
  portEXIT_CRITICAL(&frameLock);
  if (s.imu)
    Serial.printf("POD MOTION bank %.1f pitch %.1f force %.2f %.2f %.2f m/s2 rate %.2f %.2f %.2f deg/s%s\n", s.bank, s.pitch,
                  s.force[0], s.force[1], s.force[2], s.rate[0] * 57.29578f, s.rate[1] * 57.29578f, s.rate[2] * 57.29578f,
                  board::imuAxesChecked ? "" : " (axes not checked: not sent)");
  else
    Serial.println("POD MOTION the ICM-45686 is not measuring");
  if (s.mag)
    Serial.printf("POD FIELD %.1f %.1f %.1f uT%s\n", s.field[0], s.field[1], s.field[2],
                  board::magAxesChecked ? "" : " (axes not checked: not sent)");
  else
    Serial.println("POD FIELD the RM3100 is not measuring");
}

}  // namespace pod
