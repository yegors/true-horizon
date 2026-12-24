#pragma once
#include "PodRadio.h"

// What the cabin makes of the pod's replies: its clock, a new session when the pod has rebooted,
// proof that its sampler is advancing, and the status the instruments read. Free of the radio:
// the link task (PodRadio.cpp) hands it each valid reply under its lock, and the simulator
// (SimSensors.h) hands it the replies a pod would send. Both then go through exactly this code.
struct PodReplies {
  PodLink::PodClock clock;
  uint32_t boot = 0;
  bool haveBoot = false;
  bool baseline = false;
  uint16_t previous = 0;

  // A valid reply to the request sent at `sent`, received at `received` (cabin milliseconds).
  // Returns true when it is from a new session. `advanced` says whether its sampler moved on.
  bool observe(const PodLink::Reply& reply, uint32_t sent, uint32_t received, bool& advanced) {
    bool newSession = !haveBoot || boot != reply.boot;
    if (newSession) {
      clock = {};
      baseline = false;
      boot = reply.boot;
      haveBoot = true;
    }
    clock.observe(sent, received, reply.podRxMs, reply.podTxMs);
    // Prove the remote sampler is advancing before displaying its cached value.
    advanced = baseline && int16_t(reply.sequence - previous) > 0;
    if (!baseline || advanced) {
      baseline = true;
      previous = reply.sequence;
    }
    return newSession;
  }
};

// A gap between valid replies longer than this is counted as an outage.
constexpr uint32_t podOutageMs = 500;
inline void notePodAnswer(PodStatus& state, uint32_t received) {
  uint32_t gap = state.lastAnswerAt ? received - state.lastAnswerAt : 0;
  if (gap > podOutageMs) {
    ++state.outages;
    state.lastOutageMs = gap;
    if (gap > state.longestOutageMs) state.longestOutageMs = gap;
  }
  state.lastAnswerAt = received;
}

// One valid reply into the status. Returns the sensors learned so far.
inline uint8_t publishPodReply(PodStatus& state, const PodLink::PodClock& clock, const PodLink::Reply& reply,
                               bool newSession, bool advanced, uint32_t received) {
  state.connected = true;
  state.incompatible = false;
  if (newSession) {
    ++state.session;
    state.receivedAt = 0;
    state.sessionAt = received;
    state.sessionSensors = 0;
    state.attitudeAt = state.attitudeHeardAt = 0;
  }
  state.zero.observe(reply.zeroId);
  if (advanced) {
    bool newShot = newSession || !state.synchronized || state.reply.boot != reply.boot ||
                   state.reply.shotSequence != reply.shotSequence;
    if (newShot) state.shotAt = clock.shotTime(reply);
    bool newPressure = newSession || state.reply.pressureMs != reply.pressureMs;
    if (newPressure) {
      uint32_t at = clock.toCabin(reply.pressureMs);
      // Keep sample times strictly increasing across small clock-offset updates.
      if (!newSession && int32_t(at - state.pressureAt) <= 0) at = state.pressureAt + 1;
      state.pressureAt = at;
    }
    state.reply = reply;
    state.synchronized = clock.synced && received - clock.updated < 10000;
    state.rttMs = clock.bestRtt;
    state.sessionSensors |= reply.sensors;
    if (reply.diag.laser == PodLink::NoReturn) state.sessionSensors |= PodLink::Range;
    state.knownSensors |= state.sessionSensors;
    state.receivedAt = received;
    ++state.samples;
  }
  return state.knownSensors;
}

// One frame of the pod's attitude into the status: from the pod this link's replies come from, newer than the
// last, and only once its clock is known, so its age is.
inline bool publishPodAttitude(PodStatus& state, const PodReplies& replies, const PodLink::AttitudeFrame& frame,
                               uint32_t received) {
  if (!PodLink::valid(frame) || !replies.haveBoot || frame.boot != replies.boot || !replies.clock.synced) return false;
  if (state.attitudeHeardAt && received - state.attitudeHeardAt < 2000 &&
      int16_t(frame.sequence - state.attitude.sequence) <= 0)
    return false;
  uint32_t at = replies.clock.toCabin(frame.sampleMs);
  if (int32_t(at - received) > 0) at = received;  // The clocks agree to a few milliseconds: never from ahead.
  if (received - at > 500) return false;
  state.attitude = frame;
  state.attitudeAt = at ? at : 1;
  state.attitudeHeardAt = received ? received : 1;
  ++state.attitudeFrames;
  return true;
}
