#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include "CabinSensors.h"
#include "BlackboxNote.h"
#include "LaserAgl.h"
#include "Ahrs.h"
#include "ImuProcessing.h"
#include <SensorFilters.h>
#include <Adafruit_BMP5xx.h>
#include <Adafruit_BNO08x.h>
#include <Wire.h>

namespace {
// What is made of the reports is ImuProcessing.h's, shared with the simulator. This file talks
// to the sensor: its link, its start-up, its commands.
ImuProcessor processor;
portMUX_TYPE imuLock = portMUX_INITIALIZER_UNLOCKED;  // saveRequested, between the loop and this task.
bool resetSeen;
bool saveRequested;
uint8_t packet[SH2_HAL_MAX_TRANSFER_IN + 1];
unsigned used;
bool inside, escaped;
ImuStart start;

// SH-2 command requests and responses (reference manual sections 6.3 and 6.4).
// The library waits indefinitely for these two ACKs. Keep them asynchronous so
// even a lost calibration ACK cannot stop attitude acquisition or recovery.
enum class ImuCommand : uint8_t { None = 0, Save = 6, Calibrate = 7 };
ImuCommand pendingCommand;
uint8_t controlChannel = 0xff, nextControlSeq, commandSeq;
uint32_t commandAt, calibrationAt;
bool calibrationReady;
// The magnetometer's own calibration, wanted (the loop, setMagnetometerSelfCalibration) and last sent.
volatile bool wantMagCalibration = true;
bool sentMagCalibration = true;

void finishCommand(bool ok) {
  if (pendingCommand == ImuCommand::Save)
    processor.setCompassSave(ok ? 2 : -1);
  else if (pendingCommand == ImuCommand::Calibrate)
    calibrationReady = ok;
  if (pendingCommand == ImuCommand::Calibrate)
    logNote("PANEL IMU command=7 %s (magnetometer self-calibration %s)", ok ? "ack" : "failed",
            sentMagCalibration ? "on" : "off");
  else
    logNote("PANEL IMU command=%u %s", unsigned(pendingCommand), ok ? "ack" : "failed");
  pendingCommand = ImuCommand::None;
}
// The sensor's account of its last reset is in its product ID (SH-2 6.3.1): asked for after each one it
// announces, without waiting for the answer, as the commands above.
bool resetCauseWanted = false, resetUnasked = false;
void takeProductId(const uint8_t* frame, unsigned len) {
  if (!resetCauseWanted || frame[2] != controlChannel || (frame[1] & 0x80) || len < 4 + 16 || frame[4] != 0xf8) return;
  resetCauseWanted = false;
  start.resetCause = frame[5];
  if (resetUnasked) logNote("PANEL IMU the sensor started again by itself: %s", imuResetName(frame[5]));
  resetUnasked = false;
}
void checkCommandResponse(const uint8_t* frame, unsigned len) {
  takeProductId(frame, len);
  if (pendingCommand == ImuCommand::None || frame[2] != controlChannel || (frame[1] & 0x80)) return;
  // The BNO085 can batch command replies and Get Feature Responses.
  for (unsigned i = 4; i < len;) {
    if (frame[i] == 0xfc && len - i >= 17) {
      i += 17;
      continue;
    }
    if (frame[i] != 0xf1 || len - i < 16) return;
    if (frame[i + 2] == uint8_t(pendingCommand) && frame[i + 3] == commandSeq) {
      finishCommand(frame[i + 5] == 0);
      return;
    }
    i += 16;
  }
}

// Full SHTP UART. Keep partial frames between polls and discard oversize or malformed input.
int readPacket(sh2_Hal_t*, uint8_t* out, unsigned capacity, uint32_t* timestamp) {
  // Return to the recovery loop even if a noisy UART supplies garbage continuously.
  for (int queued = Serial1.available(); queued > 0; --queued) {
    uint8_t c = Serial1.read();
    start.bytes++;
    if (c == 0x7e) {
      unsigned n = used;
      bool valid = inside && !escaped && n >= 5 && packet[0] == 1 && n - 1 <= capacity &&
                   ((packet[1] | (packet[2] << 8)) & 0x7fff) == n - 1;
      if (inside && n && !valid) start.rejected++;
      inside = true;
      escaped = false;
      used = 0;
      if (valid) {
        start.frames++;
        if (!start.heardAt) start.heardAt = millis();
        memcpy(out, packet + 1, n - 1);
        *timestamp = micros();
        checkCommandResponse(out, n - 1);
        return n - 1;
      }
    } else if (inside) {
      if (!escaped && c == 0x7d) {
        escaped = true;
        continue;
      }
      if (escaped) c ^= 0x20;
      escaped = false;
      if (used < sizeof(packet))
        packet[used++] = c;
      else
        inside = false;
    }
  }
  return 0;
}
void byteOut(uint8_t c) {
  if (imuPortCheck) imuPortCheck();
  Serial1.write(c);
  delayMicroseconds(200);
}
int writePacket(sh2_Hal_t*, uint8_t* data, unsigned len) {
  // Learn the advertised control channel from the library's first Set Feature.
  // Both library and asynchronous writes share its on-wire sequence counter.
  if (controlChannel == 0xff && len > 4 && data[4] == 0xfd) {
    controlChannel = data[2];
    nextControlSeq = data[3];
  }
  byteOut(0x7e);
  byteOut(1);
  for (unsigned i = 0; i < len; i++) {
    uint8_t c = (i == 3 && data[2] == controlChannel) ? nextControlSeq++ : data[i];
    if (c == 0x7e || c == 0x7d) {
      byteOut(0x7d);
      c ^= 0x20;
    }
    byteOut(c);
  }
  byteOut(0x7e);
  return len;
}
void startCommand(ImuCommand cmd, uint32_t now) {
  uint8_t frame[16] = {16, 0, controlChannel, 0, 0xf2, ++commandSeq, uint8_t(cmd)};
  if (cmd == ImuCommand::Calibrate) {
    // Configure ME Calibration (SH-2 6.4.6.1): P0 accelerometer, P1 gyroscope, P2 magnetometer, P3 0
    // (configure). The accelerometer's always; the magnetometer's until an installation calibration is kept.
    sentMagCalibration = wantMagCalibration;
    frame[7] = 1;
    frame[9] = sentMagCalibration ? 1 : 0;
    calibrationAt = now;
  }
  pendingCommand = cmd;
  commandAt = now;
  writePacket(nullptr, frame, sizeof(frame));
}
int openPort(sh2_Hal_t* hal) {
  inside = escaped = false;
  used = 0;
  controlChannel = 0xff;
  for (int queued = Serial1.available(); queued > 0; --queued) Serial1.read();
  uint8_t reset[] = {5, 0, 1, 0, 1};
  writePacket(hal, reset, sizeof(reset));
  return 0;
}
void closePort(sh2_Hal_t*) {}
uint32_t timeUs(sh2_Hal_t*) {
  return micros();
}
sh2_Hal_t transport = {openPort, closePort, readPacket, writePacket, timeUs};

void resetAcquisition() {
  if (pendingCommand != ImuCommand::None) finishCommand(false);
  controlChannel = 0xff;
  calibrationReady = false;
  calibrationAt = 0;
  processor.reset();
}
void resetEvent(void*, sh2_AsyncEvent_t* e) {
  if (e->eventId == SH2_RESET) {
    resetAcquisition();
    resetSeen = true;
    if (!start.announcedAt) start.announcedAt = millis();
  }
}
void onSample(void*, sh2_SensorEvent_t* event) {
  sh2_SensorValue_t v;
  if (sh2_decodeSensorEvent(&v, event) != SH2_OK) return;
  const uint32_t now = millis();
  switch (v.sensorId) {
    case SH2_ACCELEROMETER: {
      const auto& a = v.un.accelerometer;
      processor.accelerometer(a.x, a.y, a.z, v.timestamp, now);
      break;
    }
    case SH2_MAGNETIC_FIELD_CALIBRATED: {
      const auto& f = v.un.magneticField;
      processor.magneticField(f.x, f.y, f.z, v.status, now);
      break;
    }
    case SH2_MAGNETIC_FIELD_UNCALIBRATED: {
      const auto& f = v.un.magneticFieldUncal;
      processor.magneticUncalibrated(f.x, f.y, f.z, now);
      break;
    }
    case SH2_GRAVITY: {
      const auto& a = v.un.gravity;
      processor.gravity(a.x, a.y, a.z, now);
      break;
    }
    case SH2_LINEAR_ACCELERATION: {
      const auto& a = v.un.linearAcceleration;
      processor.linear(a.x, a.y, a.z, now);
      break;
    }
    case SH2_GYROSCOPE_CALIBRATED: {
      const auto& g = v.un.gyroscope;
      processor.gyroscope(g.x, g.y, g.z, v.timestamp, now);
      break;
    }
    case SH2_ROTATION_VECTOR: {
      const auto& q = v.un.rotationVector;
      processor.rotation(true, q.i, q.j, q.k, q.real, v.status, now, q.accuracy);
      break;
    }
    case SH2_GAME_ROTATION_VECTOR: {
      const auto& q = v.un.gameRotationVector;
      processor.rotation(false, q.i, q.j, q.k, q.real, v.status, now);
      break;
    }
  }
}
bool enableImuReports() {
  sh2_SensorConfig_t cfg = {};
  bool sent = true;
  for (auto id : {SH2_GAME_ROTATION_VECTOR, SH2_ROTATION_VECTOR, SH2_ACCELEROMETER, SH2_GYROSCOPE_CALIBRATED,
                  SH2_MAGNETIC_FIELD_CALIBRATED, SH2_MAGNETIC_FIELD_UNCALIBRATED, SH2_LINEAR_ACCELERATION,
                  SH2_GRAVITY}) {
    // The attitude filter integrates gyro and accelerometer at 100 Hz. The BNO's own
    // game rotation vector is kept slower for comparison only.
    switch (id) {
      case SH2_ACCELEROMETER:
      case SH2_GYROSCOPE_CALIBRATED: cfg.reportInterval_us = 10000; break;
      case SH2_MAGNETIC_FIELD_CALIBRATED:
      case SH2_MAGNETIC_FIELD_UNCALIBRATED: cfg.reportInterval_us = 20000; break;
      case SH2_ROTATION_VECTOR: cfg.reportInterval_us = 40000; break;
      default: cfg.reportInterval_us = 100000; break;
    }
    if (sh2_setSensorConfig(id, &cfg) != SH2_OK) sent = false;
  }
  return sent;
}
void openImuUart() {
  // The driver's own state and its buffer in internal memory for this one port: its interrupt reads both,
  // thousands of times a second, and from PSRAM each could wait on the display's reads.
  heap_caps_malloc_extmem_enable(16384);
  Serial1.setRxBufferSize(4096);
  Serial1.begin(3000000, SERIAL_8N1, 48, 47);
  heap_caps_malloc_extmem_enable(512);  // As setup left it.
  // At 3 Mbaud the port's 128 bytes fill in 0.43 ms. The core empties them at 120, which leaves 27 us to
  // get there: less than the radio's locks hold this core for. At 32 there are 320 us.
  Serial1.setRxFIFOFull(32);
  Serial1.onReceiveError([](hardwareSerial_error_t e) {
    if (e == UART_FIFO_OVF_ERROR) start.overflows++;
    else if (e == UART_BUFFER_FULL_ERROR) start.ringFull++;
    else start.lineErrors++;
  });
  imuPortOpen = true;
  gpio_pullup_en(GPIO_NUM_48);  // As the GPS's (CabinGps.cpp): an open line idles, it does not chatter.
}
// A sensor that was already running is streaming, so a frame arrives at once. True when one does.
bool awaitSensor(uint32_t until) {
  static uint8_t frame[SH2_HAL_MAX_TRANSFER_IN];
  uint32_t timestamp;
  inside = escaped = false;
  used = 0;
  while (int32_t(millis() - until) < 0) {
    if (readPacket(nullptr, frame, sizeof(frame), &timestamp)) return true;
    vTaskDelay(1);
  }
  return false;
}
// On some power-ons the BNO085 comes up deaf: it never announces itself and ignores every
// packet, a reset included, for as long as it stays powered. A burst of short pulses on its
// receive line, which it can only read as line errors, makes it start its link again and
// announce itself 85 ms later. Measured on the bench and proven on cold starts;
// docs/design/decisions.md has the record.
void wakeSensor() {
  imuPortOpen = false;
  Serial1.end();
  digitalWrite(47, HIGH);
  pinMode(47, OUTPUT);
  for (int i = 0; i < 1000; i++) {
    digitalWrite(47, LOW);
    delayMicroseconds(5);
    digitalWrite(47, HIGH);
    delayMicroseconds(5);
  }
  openImuUart();
  start.wakes++;
}
void imuTask(void*) {
  openImuUart();
  awaitSensor(320);
  uint32_t lostAt = 0;  // The last report before the stream stopped; 0 while there is one.
  bool wake = false;  // The last session got no answer from the sensor (imuWakeNext).
  for (;;) {
    if (wake) {
      wakeSensor();
      if (awaitSensor(millis() + 200)) delay(20);
    }
    resetAcquisition();
    resetSeen = false;
    start.sessions++;
    start.openedAt = millis();
    uint32_t framesBefore = start.frames;
    bool answered = true;
    const char* fault = "could not open the sensor library";
    if (sh2_open(&transport, resetEvent, nullptr) == SH2_OK) {
      sh2_setSensorCallback(onSample, nullptr);
      uint32_t opened = millis(), started = opened, configuredAt = 0;
      uint32_t causeAskedAt = 0;
      bool reportsSent = false, announced = false;
      for (;;) {
        // Every frame waiting, not one a pass (ImuProcessing.h, SNS-165).
        imuTakeWaiting([] {
          uint32_t before = start.frames;
          sh2_service();
          return start.frames != before;
        });
        uint32_t now = millis();
        if (resetSeen) {
          resetSeen = false;
          if (announced) start.ownResets++, resetUnasked = true;
          announced = resetCauseWanted = true;
          causeAskedAt = 0;
          started = now;
          configuredAt = 0;
          reportsSent = false;
        }
        CabinImu sample = readCabinImu();
        bool pose = freshSample(sample.poseAt, 650), mag = freshSample(sample.magAt, 650);
        // The sensor answers a reset within a quarter of a second. Silence for half a second
        // means the reset was not taken, and waiting longer will not change that.
        if (!announced && !pose && now - opened >= imuAnswerMs) {
          fault = "sensor did not answer the reset";
          answered = false;
          break;
        }
        if (imuStreamLost(sample, now, started)) {
          fault = "no attitude stream";
          if (!lostAt) lostAt = sample.gyroAt ? sample.gyroAt : now;
          break;
        }
        if (lostAt && pose) {
          logNote("PANEL IMU attitude back %lu ms after the last report", (unsigned long)(now - lostAt));
          lostAt = 0;
        }
        // An attitude withheld for a gyro beyond correction (SNS-171) is not a stream to ask for again.
        if (!configuredAt || ((!reportsSent || !(pose || sample.gyroBeyond) || !mag) && now - configuredAt >= 700)) {
          configuredAt = now;
          reportsSent = enableImuReports();
          if (reportsSent && !start.reportsAt) start.reportsAt = now;
        }
        if (resetCauseWanted && reportsSent && controlChannel != 0xff && (!causeAskedAt || now - causeAskedAt >= 1000)) {
          causeAskedAt = now;
          uint8_t ask[6] = {6, 0, controlChannel, 0, 0xf9, 0};
          writePacket(nullptr, ask, sizeof(ask));
        }
        if (pendingCommand != ImuCommand::None && now - commandAt >= 800) finishCommand(false);
        if (pendingCommand == ImuCommand::None) {
          portENTER_CRITICAL(&imuLock);
          bool save = saveRequested;
          saveRequested = false;
          portEXIT_CRITICAL(&imuLock);
          if (save) {
            if (controlChannel != 0xff && freshSample(sample.magAt, 500) &&
                freshSample(sample.fieldAt, 500) && sample.magQuality >= 2 && sample.fieldQuality >= 2)
              startCommand(ImuCommand::Save, now);
            else
              processor.setCompassSave(-1);
          } else if (controlChannel != 0xff && pose &&
                     ((!calibrationReady && (!calibrationAt || now - calibrationAt >= 3000)) ||
                      (calibrationReady && sentMagCalibration != wantMagCalibration)))
            startCommand(ImuCommand::Calibrate, now);
        }
        vTaskDelay(1);
      }
      sh2_close();
    }
    wake = imuWakeNext(start.frames != framesBefore, answered);
    logNote("PANEL IMU %s; session %lu restarting (bytes=%lu frames=%lu rejected=%lu wakes=%lu)", fault,
                  (unsigned long)start.sessions, (unsigned long)start.bytes, (unsigned long)start.frames,
                  (unsigned long)start.rejected, (unsigned long)start.wakes);
    // A sensor that did not answer is woken at once. One that did gets a moment first.
    if (!wake) delay(imuPauseMs);
  }
}
}  // namespace
void imuWriteFlag(bool looked) {
  if (!imuPortOpen) return;
  if (looked) {
    byteOut(0x7e);
    return;
  }
  Serial1.write(uint8_t(0x7e));
  delayMicroseconds(200);
}
void beginCabinSensors() {
  // On core 0, with everything else that is not drawing. The task opens the sensor's UART, and a
  // UART's interrupt stays on the core that opened it: left to start on either core, one start in
  // four it took the drawing core and every frame was 5 ms slower until the next power-up.
  // Its stack in PSRAM: it reads the sensor and never writes the flash, and internal memory is what
  // the card and the radios run short of.
  xTaskCreatePinnedToCoreWithCaps(imuTask, "BNO085", 6144, nullptr, 1, nullptr, 0, MALLOC_CAP_SPIRAM);
}
ImuStart readImuStart() {
  ImuStart s = start;
  s.accelAt = processor.firstAccelAt;
  s.gyroAt = processor.firstGyroAt;
  s.poseAt = processor.firstPoseAt;
  return s;
}
void requestCompassSave() {
  processor.setCompassSave(1);
  portENTER_CRITICAL(&imuLock);
  saveRequested = true;
  portEXIT_CRITICAL(&imuLock);
}
void setMagnetometerSelfCalibration(bool on) {
  wantMagCalibration = on;
}
void setAttitudeSpeed(float metresPerSecond, float checkMetresPerSecond, float pathDeg, float gpsMetresPerSecond) {
  processor.setSpeed(metresPerSecond, millis(), checkMetresPerSecond, pathDeg, gpsMetresPerSecond);
}
void applyCabinMount(const Mount& mount) {
  processor.setMount(mount);
}
double cabinDownAt(uint32_t at) {
  return processor.downAt(at);
}
CabinImu readCabinImu() {
  return processor.read();
}
namespace {
bool readBmp(uint8_t address, uint8_t reg, uint8_t* bytes, uint8_t length) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) || Wire.requestFrom(address, length) != length) return false;
  return Wire.readBytes(bytes, length) == length;
}
bool writeBmp(uint8_t address, uint8_t reg, uint8_t value) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}
// Keep deep standby disabled so the bus can start a fresh forced conversion.
constexpr uint8_t bmpStandby = BMP5_DEEP_DISABLE_MSK | (BMP5_ODR_10_HZ << BMP5_ODR_POS);
BarometerSetup barometer;
uint8_t startBarometer() {
  for (uint8_t addr : {0x47, 0x46}) {
    uint8_t id, status;
    if (!readBmp(addr, BMP5_REG_CHIP_ID, &id, 1) || id != BMP580_CHIP_ID) continue;
    // From its own defaults each time: a setting gone wrong is not one of the two set here.
    writeBmp(addr, BMP5_REG_CMD, BMP5_SOFT_RESET_CMD);
    delayMicroseconds(BMP5_DELAY_US_SOFT_RESET + 1000);
    if (!writeBmp(addr, BMP5_REG_ODR_CONFIG, bmpStandby)) continue;
    delayMicroseconds(BMP5_DELAY_US_STANDBY);
    // NVM-ready describes access to the NVM, not pressure data readiness.
    if (!readBmp(addr, BMP5_REG_STATUS, &status, 1) || (status & BMP5_INT_NVM_ERR)) continue;
    uint8_t osr = BMP5_PRESS_EN_MSK | (BMP5_OVERSAMPLING_16X << BMP5_PRESS_OS_POS) | BMP5_OVERSAMPLING_2X;
    uint8_t now[BarometerSetup::count];
    if (writeBmp(addr, BMP5_REG_OSR_CONFIG, osr) && readBmp(addr, BarometerSetup::first, now, sizeof(now)) &&
        barometer.take(now, osr, bmpStandby))
      return addr;
  }
  return 0;
}
}  // namespace
void spoilCabinBarometer() {
  for (uint8_t addr : {0x47, 0x46}) writeBmp(addr, BMP5_REG_DSP_CONFIG, 0);
}
CabinPressure pollCabinPressure() {
  static CabinPressure pressure;
  static uint8_t addr;
  static uint32_t lastPoll;
  static bool converting, polled;
  uint32_t now = millis();
  // The first poll is at once. After that, ten a second, or every two seconds while looking
  // for a sensor that has not answered.
  if (polled && now - lastPoll < (addr || freshSample(pressure.at, 1200) ? 100u : 2000u)) return pressure;
  polled = true;
  lastPoll = now;
  if (!addr) addr = startBarometer();
  if (!addr) return pressure;
  if (converting) {
    uint8_t setup[BarometerSetup::count], data[6];
    bool answered = readBmp(addr, BarometerSetup::first, setup, sizeof(setup));
    int wrong = answered ? barometer.changed(setup) : -1;
    if (wrong >= 0)
      logNote("PANEL BARO setting %02x was %02x for %02x: the sensor is reset and set up again", BarometerSetup::first + wrong,
              setup[wrong], barometer.given[wrong]);
    // Forced mode returns to standby after exactly one completed conversion.
    if (answered && barometer.holds(setup) &&
        readBmp(addr, BMP5_REG_TEMP_DATA_XLSB, data, sizeof(data))) {
      uint32_t raw = data[3] | (uint32_t(data[4]) << 8) | (uint32_t(data[5]) << 16);
      float hPa = raw / 6400.0f;  // Unsigned 24-bit result, 64 counts/Pa.
      if (hPa >= 300 && hPa <= 1250) {
        pressure.hPa = hPa;
        int32_t temp = data[0] | (data[1] << 8) | (data[2] << 16);
        pressure.temperatureC = (temp - (temp & 0x800000 ? 0x1000000 : 0)) / 65536.f;
        pressure.altitudeFt = pressureAltitudeFt(hPa);
        pressure.at = now;
      } else
        addr = 0;
    } else
      addr = 0;
  }
  converting = addr && writeBmp(addr, BMP5_REG_ODR_CONFIG, bmpStandby | BMP5_POWERMODE_FORCED);
  if (!converting) {
    addr = 0;
  }
  return pressure;
}

CabinLight pollCabinLight() {
  constexpr uint8_t address = 0x10;
  static CabinLight light;
  static uint32_t lastPoll;
  static bool configured;
  const uint32_t now = millis();
  if (now - lastPoll < (configured || freshSample(light.at, 1000) ? 250u : 2000u)) return light;
  lastPoll = now;
  Wire.beginTransmission(address);
  if (!configured) {
    // ALS_CONF = 0: power on, gain x1, 100 ms integration, interrupts disabled.
    Wire.write(0x00);
    Wire.write(0x00);
    Wire.write(0x00);
    configured = Wire.endTransmission() == 0;
    return light;
  }
  Wire.write(0x04);  // ALS_DATA, least significant byte first.
  if (Wire.endTransmission(false) || Wire.requestFrom(address, (uint8_t)2) != 2) {
    configured = false;
    return light;
  }
  uint8_t low = Wire.read();
  light.counts = low | (Wire.read() << 8);
  light.at = now;
  return light;
}
