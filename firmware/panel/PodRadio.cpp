#include "PodRadio.h"
#include "PodReplies.h"
#include "RadioRoom.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <esp_random.h>
#include <esp_wifi.h>

namespace {
PodStatus state{};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Preferences pairing;
bool storage;
uint32_t generation;
volatile bool stationUp;
volatile uint32_t stationChangedAt;
volatile uint32_t droppedAt;  // The last time the radio reported it was not, or no longer, joined.
volatile int firstDropReason, lastDropReason;
volatile bool trace;
volatile bool airspeedDoubted;  // For the pod's attitude filter: doubtPodAirspeed.

// A joined link is kept through silence: a short fade then ends the moment replies return,
// with the same clock sync and no new association. The link is left only when the radio
// reports it is no longer joined (the pod deauthenticates a cabin silent for two seconds,
// and the station gives up after its beacon timeout) or after this long with no valid reply.
constexpr uint32_t abandonMs = 6000;

void noteAnswer(uint32_t received) {
  portENTER_CRITICAL(&lock);
  notePodAnswer(state, received);
  portEXIT_CRITICAL(&lock);
}

bool current(uint32_t revision) {
  portENTER_CRITICAL(&lock);
  bool same = generation == revision;
  portEXIT_CRITICAL(&lock);
  return same;
}

String podName(const char* id) {
  String suffix = String(id).substring(9);
  suffix.replace(":", "");
  suffix.toUpperCase();
  return String(PodLink::prefix) + suffix;
}

String sensorKey(const char* id) {
  String key = String("s") + id;
  key.replace(":", "");
  key.toUpperCase();
  return key;
}

void discover(uint32_t revision) {
  int total = WiFi.scanNetworks(false, false, false, 220, PodLink::channel);
  NearbyPod found[3]{};
  unsigned count = 0;
  for (int i = 0; i < total && count < 3; i++) {
    String id = WiFi.BSSIDstr(i);
    if (WiFi.SSID(i) != podName(id.c_str())) continue;
    strlcpy(found[count].id, id.c_str(), sizeof(found[count].id));
    found[count++].rssi = WiFi.RSSI(i);
  }
  WiFi.scanDelete();
  portENTER_CRITICAL(&lock);
  if (generation == revision) {
    state.count = count;
    memcpy(state.nearby, found, sizeof(found));
  }
  portEXIT_CRITICAL(&lock);
}

// Per-connection state of one stream() call.
struct Link {
  uint32_t revision;
  PodReplies replies;  // Clock, session and sampler progress (PodReplies.h, shared with the simulator).
  uint8_t saved = 0;
  uint32_t lastStoreTry = 0;
  mutable bool streams = false;  // The pod sends its attitude (PodLink::AttitudeFrame).
  String key;
};

enum class Answer { None, Valid, Invalid };

// One frame of the pod's attitude, taken between the replies.
void takeAttitude(WiFiUDP& udp, const Link& link) {
  PodLink::AttitudeFrame frame{};
  bool whole = udp.read(reinterpret_cast<uint8_t*>(&frame), sizeof(frame)) == int(sizeof(frame));
  udp.clear();
  if (!whole) return;
  uint32_t received = millis();
  portENTER_CRITICAL(&lock);
  if (generation == link.revision && publishPodAttitude(state, link.replies, frame, received)) link.streams = true;
  portEXIT_CRITICAL(&lock);
}

// Wait up to 240 ms for the reply to this request. Other datagrams are dropped.
Answer awaitReply(WiFiUDP& udp, IPAddress gateway, const PodLink::Request& request, const Link& link,
                  uint32_t sent, PodLink::Reply& reply) {
  do {
    int size = udp.parsePacket();
    if (size) {
      bool fromPod = udp.remoteIP() == gateway && udp.remotePort() == PodLink::port;
      if (fromPod && size == int(sizeof(PodLink::AttitudeFrame))) {
        takeAttitude(udp, link);
        continue;
      }
      reply = {};
      int n = udp.read(reinterpret_cast<uint8_t*>(&reply), sizeof(reply));
      udp.clear();
      if (!fromPod) continue;
      if (size != int(sizeof(reply)) || n != size) return Answer::Invalid;
      if (reply.request.magic != request.magic || reply.request.challenge != request.challenge) continue;
      return PodLink::valid(reply) ? Answer::Valid : Answer::Invalid;
    }
    delay(link.streams ? 3 : 10);  // An attitude comes every 20 ms, and waits for no longer than this.
  } while (current(link.revision) && millis() - sent < 240);
  return Answer::None;
}

// Publish one valid reply. Returns the learned sensor set to persist.
uint8_t publish(Link& link, const PodLink::Reply& reply, bool newSession, bool advanced, uint32_t received) {
  uint8_t learned = link.saved;
  portENTER_CRITICAL(&lock);
  if (generation == link.revision) {
    uint8_t known = publishPodReply(state, link.replies.clock, reply, newSession, advanced, received);
    if (advanced) learned = known;
  }
  portEXIT_CRITICAL(&lock);
  return learned;
}

void markIncompatible(uint32_t revision) {
  portENTER_CRITICAL(&lock);
  if (generation == revision) {
    state.connected = true;
    state.incompatible = true;
    state.receivedAt = 0;
  }
  portEXIT_CRITICAL(&lock);
}

uint8_t outgoingZero(uint32_t now) {
  portENTER_CRITICAL(&lock);
  uint8_t id = state.zero.outgoing(now);
  portEXIT_CRITICAL(&lock);
  return id;
}

void handleReply(Link& link, const PodLink::Reply& reply, uint32_t sent, uint32_t received) {
  bool advanced = false;
  bool newSession = link.replies.observe(reply, sent, received, advanced);
  uint8_t learned = publish(link, reply, newSession, advanced, received);
  if (storage && learned != link.saved && received - link.lastStoreTry >= 10000) {
    if (pairing.putUChar(link.key.c_str(), learned) == 1)
      link.saved = learned;
    else
      link.lastStoreTry = received;
  }
}

void stream(const char* id, uint32_t revision) {
  uint8_t mac[6];
  if (sscanf(id, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", mac, mac + 1, mac + 2, mac + 3, mac + 4, mac + 5) != 6)
    return;
  String ssid = podName(id);
  Link link;
  link.revision = revision;
  link.key = sensorKey(id);
  link.saved = storage ? pairing.getUChar(link.key.c_str(), 0) : 0;
  link.lastStoreTry = millis() - 10000;
  if (trace) Serial.printf("PANEL WIFI t=%lu join\n", (unsigned long)millis());
  WiFi.begin(ssid.c_str(), PodLink::networkKey, PodLink::channel, mac);
  uint32_t started = millis();
  portENTER_CRITICAL(&lock);
  ++state.attempts;
  portEXIT_CRITICAL(&lock);
  // A join that the radio gives up on is tried again at once rather than waited out. The
  // first one after the radio starts always ends that way about half a second in. A report
  // in the first 150 ms belongs to the attempt before this one.
  auto dropped = [&] { return droppedAt && int32_t(droppedAt - started) >= 150; };
  while (current(revision) && WiFi.status() != WL_CONNECTED && !dropped() && millis() - started < 4000) delay(10);
  WiFiUDP udp;
  IPAddress gateway = WiFi.gatewayIP();
  bool associated = WiFi.status() == WL_CONNECTED && WiFi.BSSIDstr().equalsIgnoreCase(id);
  bool listening = associated && udp.begin(PodLink::port);
  portENTER_CRITICAL(&lock);
  if (associated && !state.associatedAt) state.associatedAt = millis();
  portEXIT_CRITICAL(&lock);
  uint32_t answeredAt = millis(), signalAt = answeredAt - 1000;
  while (listening && current(revision) && WiFi.status() == WL_CONNECTED && millis() - answeredAt < abandonMs) {
    uint32_t sent = millis();
    PodLink::Request request{PodLink::magic, esp_random(), outgoingZero(sent),
                             uint8_t(airspeedDoubted ? PodLink::AirspeedDoubted : 0), {}};
    // Not without room for it (RadioRoom.h): the reply is then waited out and the pod asked again.
    if (radioroom::has(radioroom::forPod) && udp.beginPacket(gateway, PodLink::port)) {
      udp.write(reinterpret_cast<const uint8_t*>(&request), sizeof(request));
      udp.endPacket();
    }
    PodLink::Reply reply;
    Answer answer = awaitReply(udp, gateway, request, link, sent, reply);
    if (answer == Answer::Valid) {
      answeredAt = millis();
      // The signal, once a second, for the log: a link that fades is told from a pod that restarts by it.
      if (answeredAt - signalAt >= 1000) {
        signalAt = answeredAt;
        int dbm = WiFi.RSSI();
        portENTER_CRITICAL(&lock);
        if (generation == revision) state.signalDbm = dbm;
        portEXIT_CRITICAL(&lock);
      }
      noteAnswer(answeredAt);
      handleReply(link, reply, sent, answeredAt);
      if (!state.firstReplyAt) state.firstReplyAt = millis();  // Written by this task only.
    }
    if (answer == Answer::Invalid) markIncompatible(revision);
    // The pause before the next request. A pod that sends its attitude is heard through it.
    for (uint32_t paused = millis(); millis() - paused < 20;) {
      if (link.streams && udp.parsePacket() == int(sizeof(PodLink::AttitudeFrame)) && udp.remoteIP() == gateway &&
          udp.remotePort() == PodLink::port)
        takeAttitude(udp, link);
      delay(link.streams ? 3 : 20);
    }
  }
  udp.stop();
  WiFi.disconnect(false, false, 250);
  portENTER_CRITICAL(&lock);
  state.connected = false;
  state.receivedAt = 0;
  portEXIT_CRITICAL(&lock);
}

// The radio's events. Added before the radio starts, from setup's task (beginPodRadio): the core's list of
// handlers has no lock, and the task that calls them walks it while one is added. A handler added from this
// task once the radio was up (and the phone radio's, beside it) left that task calling address 0 (a crash in
// arduino_events, 10 December 2026's first drive).
void hearRadio() {
  WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
    if (trace)
      Serial.printf("PANEL WIFI t=%lu event=%d reason=%d\n", (unsigned long)millis(), int(event),
                    event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED ? int(info.wifi_sta_disconnected.reason) : 0);
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
      droppedAt = millis() ? millis() : 1;
      lastDropReason = info.wifi_sta_disconnected.reason;
      if (!firstDropReason) firstDropReason = lastDropReason;
    }
    if (event != ARDUINO_EVENT_WIFI_STA_START && event != ARDUINO_EVENT_WIFI_STA_STOP) return;
    stationUp = event == ARDUINO_EVENT_WIFI_STA_START;
    stationChangedAt = millis();
  });
}

void run(void*) {
  WiFi.setPins(53, 54, 52, 51, 50, 49, 20);
  WiFi.persistent(false);
  while (!WiFi.mode(WIFI_STA)) delay(1000);
  // The pod is on one fixed channel, so this radio is told that is the only one there is.
  // Otherwise every association begins with a sweep of all of them, which took 2.3 of the
  // 2.6 seconds it needed to join.
  wifi_country_t only{};
  memcpy(only.cc, "01", 3);
  only.schan = PodLink::channel;
  only.nchan = 1;
  only.max_tx_power = 20;
  only.policy = WIFI_COUNTRY_POLICY_MANUAL;
  esp_wifi_set_country(&only);
  // The station interface reports that it has started a moment after mode() returns, and
  // setting the channels restarts it. An association asked for before then is dropped part
  // way through, which used to cost the first attempt and four seconds. Wait until it has
  // been up and unchanged for a tenth of a second.
  for (uint32_t began = millis(); millis() - began < 2000;) {
    if (stationUp && millis() - stationChangedAt >= 100) break;
    delay(10);
  }
  // The pod AP uses 192.168.4.1 and admits one cabin. Skip DHCP on this dedicated link.
  if (!WiFi.config(IPAddress(192, 168, 4, 2), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0)))
    WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE);
  WiFi.setAutoReconnect(false);
  // A dozing station hears the pod only at its beacons, which delays replies by up to a
  // beacon interval and spreads the round trips the laser timing is built on.
  WiFi.setSleep(false);
  wifi_ps_type_t powerSave;
  int savedPowerSave = esp_wifi_get_ps(&powerSave) == ESP_OK ? int(powerSave) : -1;
  portENTER_CRITICAL(&lock);
  state.powerSave = savedPowerSave;
  state.ready = true;
  state.selectedAt = state.radioReadyAt = millis();
  portEXIT_CRITICAL(&lock);
  for (;;) {
    char selected[18];
    portENTER_CRITICAL(&lock);
    uint32_t revision = generation;
    memcpy(selected, state.paired, sizeof(selected));
    portEXIT_CRITICAL(&lock);
    if (*selected)
      stream(selected, revision);
    else
      discover(revision);
    delay(*selected ? 60 : 250);
  }
}
}  // namespace

PodStatus readPodStatus() {
  portENTER_CRITICAL(&lock);
  PodStatus copy = state;
  portEXIT_CRITICAL(&lock);
  copy.firstDropReason = firstDropReason;
  copy.lastDropReason = lastDropReason;
  return copy;
}

bool selectPod(const char* id) {
  if (!storage) return false;
  if (*id ? !pairing.putString("peer", id) : pairing.isKey("peer") && !pairing.remove("peer")) return false;
  uint8_t learned = *id ? pairing.getUChar(sensorKey(id).c_str(), 0) : 0;
  portENTER_CRITICAL(&lock);
  strlcpy(state.paired, id, sizeof(state.paired));
  ++generation;
  state.connected = state.incompatible = false;
  state.knownSensors = learned;
  state.sessionSensors = 0;
  state.selectedAt = millis();
  state.receivedAt = state.count = state.samples = 0;
  state.signalDbm = 0;
  state.zero = {};
  portEXIT_CRITICAL(&lock);
  return true;
}

bool requestPitotZero() {
  portENTER_CRITICAL(&lock);
  bool ok = state.connected && state.receivedAt;
  if (ok) state.zero.start(state.reply.zeroId, millis());
  portEXIT_CRITICAL(&lock);
  return ok;
}

void doubtPodAirspeed(bool doubted) {
  airspeedDoubted = doubted;
}

void tracePodRadio(bool on) {
  trace = on;
}

void beginPodRadio() {
  storage = pairing.begin("gnc-pod-link", false);
  if (storage) pairing.getString("peer", state.paired, sizeof(state.paired));
  if (*state.paired) state.knownSensors = pairing.getUChar(sensorKey(state.paired).c_str(), 0);
  state.selectedAt = millis();
  hearRadio();
  // On core 0: the radio's driver is started from this task, and its interrupts stay on the core
  // that started it. Core 1 is the drawing loop's.
  xTaskCreatePinnedToCore(run, "pod_radio", 12288, nullptr, 1, nullptr, 0);
}
