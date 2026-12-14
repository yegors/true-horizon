#pragma once
// The phone's side of the panel's radio (docs/systems/phone-link.md): a small Wi-Fi network of
// the panel's own, on the same radio and channel as the station that hears the pod, and the task
// that carries the phone link's datagrams over it. What the datagrams say is PhoneLink.h.
#include <Arduino.h>

struct PhoneRadioStatus {
  bool up;          // The network is on the air.
  bool failed;      // The last try to start it did not work. It is tried again every few seconds.
  uint8_t stations; // Phones joined to it.
  uint32_t upAt;    // When it last came up, panel millis(). 0 before it has.
  uint32_t starts;  // Times it has come up: once at power-on, and once more for each Forget phone.
  uint32_t failures;
  // Datagrams since power-on: heard, sent, and those the radio would not take.
  uint32_t received, sent, unsent;
  uint32_t stackFree;  // The least the task's stack has had to spare, in bytes.
};
PhoneRadioStatus readPhoneRadio();
// Starts the task. Call it after beginPodRadio(): the pod's station brings the radio up, and the
// phone's network waits until it has.
void beginPhoneRadio();
// Adds the phone network's handler of the radio's events. Call it before beginPodRadio(): the handlers are
// added before the radio starts, never while the task that calls them runs (PodRadio.cpp, hearRadio).
void hearPhoneRadio();

// What the radio's task needs of the phone link. PhoneLink.h is part of the sketch's one
// translation unit, so the sketch provides these three (panel.ino). Each is called from the
// radio's task.
struct PhoneNetwork {
  char name[24], password[20];
  uint32_t generation;  // 0 before there is a pairing. It changes with the password: the network starts again.
};
PhoneNetwork phoneNetwork();
// phonelink::receive() and phonelink::next(), the second with the attitude read now from the cabin's sensor.
size_t phoneReceive(const uint8_t* in, size_t count, uint32_t now, uint8_t* reply, size_t capacity, bool& adopt, bool fromPhone);
size_t phoneNext(uint8_t* out, size_t capacity, uint32_t now);
