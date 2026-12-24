#pragma once
#include <Arduino.h>
#include <PodLink.h>
#include <PodAir.h>
#include <SensorFilters.h>

struct NearbyPod {
  char id[18];
  int rssi;
};
struct PodStatus {
  char paired[18];
  NearbyPod nearby[3];
  unsigned count;
  bool ready, connected, incompatible;
  PodLink::Reply reply;  // Latest advancing reply from the paired pod.
  bool synchronized;    // Pod clock offset is current.
  uint32_t shotAt;      // Estimated laser acquisition, cabin millis().
  uint32_t pressureAt;  // BMP585 sample, cabin millis(). Changes only with a new sample.
  uint32_t rttMs, session;
  uint8_t knownSensors, sessionSensors;
  uint32_t selectedAt, sessionAt;
  uint32_t receivedAt, samples;
  PodLink::ZeroRequest zero;  // Cabin-initiated pitot zero handshake.
  // Start-up timing, cabin millis(): the radio answering, and the first association and reply.
  uint32_t radioReadyAt, associatedAt, firstReplyAt, attempts;
  // Link health since boot. An outage is a gap of more than half a second between valid
  // replies, joins included. Reasons are the radio's own disconnect codes, 0 for none yet.
  uint32_t lastAnswerAt, outages, lastOutageMs, longestOutageMs;
  int firstDropReason, lastDropReason;
  int powerSave;  // The station's wifi_ps_type_t after start-up, -1 if it could not be read.
  // The pod's signal at this radio, dBm, read once a second while it answers and kept as it last was once
  // it does not: what a lost link had before it went. 0 before any is read.
  int signalDbm;

  // The pod's attitude and compass, as it last sent them (PodLink::AttitudeFrame), when the gyro was read and when
  // the frame came, cabin millis(): 0 before the first of this session.
  PodLink::AttitudeFrame attitude;
  uint32_t attitudeAt, attitudeHeardAt, attitudeFrames;

  // How old an airspeed the tape still shows. The link drops replies for up to a second at a time when it
  // is weak (measured outdoors, 2026-12-07); a reading that old is worth more than a blank tape.
  static constexpr uint32_t airspeedHoldMs = 1500;
  bool fresh() const { return connected && receivedAt && millis() - receivedAt < 3500; }
  // Age of a pod timestamp now: its age on the pod at transmission plus local age.
  uint64_t podAge(uint32_t podMs) const {
    return uint64_t(uint32_t(reply.podTxMs - podMs)) + uint32_t(millis() - receivedAt);
  }
  bool pitotDecoded() const {
    const auto& d = reply.diag;
    return fresh() && d.airCount == 4 && !(d.airBytes[0] >> 6) && podAge(reply.pitotReadMs) <= 1000;
  }
  bool rangeCurrent() const {
    return fresh() && reply.periodMs && podAge(reply.uartMs) <= PodLink::rangeLifetime(reply.periodMs);
  }
  bool has(PodLink::Sensor sensor) const {
    if (!fresh() || !(reply.sensors & sensor)) return false;
    switch (sensor) {
      case PodLink::Range: return rangeCurrent();
      case PodLink::Airspeed: return podAge(reply.airspeedMs) < airspeedHoldMs;
      case PodLink::Pressure: return podAge(reply.pressureMs) < 1000;
      case PodLink::AirTemp: return podAge(reply.airTempMs) < 3000;
      case PodLink::Attitude: return attitudeAt && millis() - attitudeAt < 500 && (attitude.flags & PodLink::AttitudeGood);
      case PodLink::Compass: return attitudeAt && millis() - attitudeAt < 500 && (attitude.flags & PodLink::FieldGood);
    }
    return false;
  }
  const char* unavailable(PodLink::Sensor sensor) const {
    const auto& d = reply.diag;
    if (!*paired) return "NO POD";
    if (incompatible) return "LINK ERR";
    if (connected && !receivedAt && sessionAt && millis() - sessionAt < 3000) return "WAIT";
    if (!fresh() || millis() - receivedAt >= airspeedHoldMs) {
      if (samples) return "POD LOST";
      return !ready || millis() - selectedAt < 8000 ? "LINKING" : "SEEK POD";
    }
    if (sensor == PodLink::Range && rangeCurrent() && d.laser == PodLink::NoReturn) return "NO ECHO";
    if (sensor == PodLink::Range && d.laser == PodLink::InvalidFrame) return "INOP";
    if (sensor == PodLink::Airspeed && d.airCount == 4 && (d.airBytes[0] >> 6) == 3) return "INOP";
    // A previously good reading can expire before we can declare the radio link lost.
    if ((reply.sensors & sensor) && millis() - receivedAt >= 200) return "WAIT";
    if (millis() - sessionAt < 3000 && !(sessionSensors & sensor)) return "WAIT";
    return (knownSensors & sensor) ? "INOP" : "NO SENSOR";
  }
};
void beginPodRadio();
// Print each Wi-Fi event and association attempt on USB, for timing the link's start-up.
void tracePodRadio(bool on);
PodStatus readPodStatus();
bool selectPod(const char* id);
// Ask the connected pod for a still-air pitot zero. Returns false when no pod is connected.
bool requestPitotZero();
// Tell the pod with each request whether its airspeed is doubted (PodLink::AirspeedDoubted).
void doubtPodAirspeed(bool doubted);
