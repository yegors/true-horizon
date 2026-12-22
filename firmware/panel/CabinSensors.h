#pragma once
#include <Arduino.h>
#include "Mount.h"

struct CabinImu {
  float bank = 0, pitch = 0, yaw = 0, magnetic = 0, totalG = 0, turnRate = 0;
  uint32_t poseAt = 0, magAt = 0, accelAt = 0, turnAt = 0;
  uint8_t magQuality = 0;
  bool magHorizontal = false;
  float magAccuracy = NAN;  // The BNO085's own estimate of its heading's error, degrees; NAN without one.
  Rotation rawPose;
  float accel[3]{}, gyro[3]{}, field[3]{};
  uint32_t gyroAt = 0, fieldAt = 0;
  uint8_t fieldQuality = 0;
  // The field as the magnetometer measures it, before any calibration of the sensor's own: what the
  // installation calibration (CompassCal.h) is fitted to and corrects.
  float rawField[3]{};
  uint32_t rawFieldAt = 0;
  float linear[3]{}, gravity[3]{};
  uint32_t linearAt = 0, gravityAt = 0;
  int8_t compassSave = 0;
  // Attitude filter diagnostics: accelerometer trust (0..1) and the speed used to
  // remove turn acceleration (m/s, 0 when none). BNO085 fusion kept for comparison.
  float ahrsTrust = 0, ahrsSpeed = 0;
  // The attitude filter is still finding the aircraft's attitude in a turn (AttitudeFilter::aligning):
  // the pose is not yet to be shown.
  bool aligning = false;
  // The gyro's error is larger than the attitude filter can take out (AttitudeFilter::beyond): no pose is given.
  bool gyroBeyond = false;
  float bnoBank = NAN, bnoPitch = NAN;
  uint32_t bnoAt = 0;
  // The aircraft's own change of speed along its nose, m/s^2: the accelerometer's force along the nose less
  // gravity's share at the pitch, smoothed over a fifth of a second. A gust changes the airspeed and not
  // this; a turn bleeding speed changes both (PanelAlerts' AIRSPEED LOW).
  float along = NAN;
  uint32_t alongAt = 0;
};
void requestCompassSave();
// The BNO085's own continual calibration of its magnetometer: on until an installation calibration is kept
// (CompassCal.h), off after, so the field the installation was fitted to is the field it keeps measuring.
void setMagnetometerSelfCalibration(bool on);
void applyCabinMount(const Mount& mount);
// Speed along the nose (true airspeed preferred, else GPS groundspeed) in m/s.
// Pass NAN when neither is available. Expires after 1.5 s without an update.
void setAttitudeSpeed(float metresPerSecond, float checkMetresPerSecond = NAN, float pathDeg = NAN,
                      float gpsMetresPerSecond = NAN);
struct CabinPressure {
  float hPa = 0, altitudeFt = 0, temperatureC = 0;
  uint32_t at = 0;
};
inline bool freshSample(uint32_t at, uint32_t maxAge) {
  return at && millis() - at < maxAge;
}
void beginCabinSensors();
// On the bench (USB jbenchp): the barometer's correction of its own pressure switched off, as a disturbed write did to
// the pod's. From the loop, which is what reads it.
void spoilCabinBarometer();
CabinImu readCabinImu();
// How the attitude sensor came up, in milliseconds since the program started (0: not yet).
// Kept for the USB 'b' report, so a start that went wrong can be read back afterwards.
struct ImuStart {
  uint32_t heardAt = 0;      // First well-formed frame, before or after the first reset.
  uint32_t openedAt = 0;     // The session that is running was opened.
  uint32_t announcedAt = 0;  // The sensor reported its reset complete.
  uint32_t reportsAt = 0;    // All reports were requested without error.
  uint32_t accelAt = 0, gyroAt = 0, poseAt = 0;  // First samples and first attitude.
  uint32_t sessions = 0;     // UART sessions opened; 1 is a clean start.
  uint32_t wakes = 0;        // Times a silent sensor had to be woken through its receive line.
  uint32_t bytes = 0, frames = 0, rejected = 0;
  // Since power-on, what the serial port said went wrong, and the resets the sensor announced that the panel
  // had not asked for (with why, by the sensor's own account: imuResetName).
  uint32_t overflows = 0, ringFull = 0, lineErrors = 0, ownResets = 0;
  uint8_t resetCause = 0;
};
// The attitude sensor's serial port is open, and its clocks are to stay as they are (TickWatch.h).
inline volatile bool imuPortOpen = false;
// Called before each byte the panel writes to that port: its clocks looked at and put back first, as the
// guard's own look does every 10 ms (TickWatch.h). After a power-on in December 2026 a write met the port's
// clock off 8 s in, between two of those looks, and the panel restarted. Null until the guard has started.
inline void (*imuPortCheck)() = nullptr;
// For the bench (jbench o, TickWatch.h): one frame flag written to the sensor, a frame with nothing in it,
// with the port's clocks looked at first or not. Nothing while the port is closed.
void imuWriteFlag(bool looked);
inline const char* imuResetName(uint8_t cause) {
  static const char* const names[] = {"not said", "power on", "its own program", "its watchdog", "its reset pin"};
  return cause < 5 ? names[cause] : "another cause";
}
ImuStart readImuStart();
double cabinDownAt(uint32_t at);
CabinPressure pollCabinPressure();
struct CabinLight {
  uint16_t counts = 0;
  uint32_t at = 0;
};
CabinLight pollCabinLight();
