#include "PhoneRadio.h"
#include "PhoneWire.h"
#include "PodRadio.h"
#include "Psram.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <esp_heap_caps.h>
#include "RadioRoom.h"
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <lwip/netif.h>
#include <lwip/prot/ethernet.h>
#include <lwip/prot/ip4.h>

namespace {
// Room for the longest datagram Wi-Fi carries whole. The longest message is well under it.
constexpr size_t bufferBytes = 1472;
static_assert(sizeof(phonewire::Procedure) <= bufferBytes && sizeof(phonewire::Nav) <= bufferBytes, "a message is one datagram");
// One phone, and room for it to come back under another address before the radio has let the first go.
constexpr int maxStations = 2;
// How long a paired pod that is not answering is waited for before the network starts without it,
// and before a new password is given to a network that is already up.
constexpr uint32_t podWaitMs = 8000, podWaitAgainMs = 2000;

PhoneRadioStatus state{};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
volatile bool networkStarted;  // As the radio last reported.
volatile bool recount;         // A phone joined or left: ask the radio how many there are.
TaskHandle_t task;

// The pod's network is 192.168.4.x (PodRadio.cpp). The phone's is another, so the panel always
// knows which of the two a datagram is for.
IPAddress address() { return IPAddress(192, 168, 5, 1); }
IPAddress netmask() { return IPAddress(255, 255, 255, 0); }

void radioEvent(arduino_event_id_t event) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_AP_START: networkStarted = true; break;
    case ARDUINO_EVENT_WIFI_AP_STOP: networkStarted = false; break;
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED: recount = true; break;
    default: break;
  }
}

// The pod's station starts the radio, keeps it to the pod's channel and joins its pod
// (PodRadio.cpp). Adding the phone's network changes the radio's mode, and a join that is under
// way when the radio changes is dropped part way through. So the network is added only at a
// moment that costs the pod link nothing: once the pod is answering, or when no pod is paired,
// or when a paired pod has not answered for long enough that there is no join to spoil.
bool podQuiet(uint32_t now, uint32_t since, uint32_t wait) {
  PodStatus pod = readPodStatus();
  if (!pod.ready) return false;
  if (!*pod.paired) return true;
  if (pod.connected && pod.lastAnswerAt && now - pod.lastAnswerAt < 300) return true;
  if (int32_t(pod.radioReadyAt - since) > 0) since = pod.radioReadyAt;
  return now - since >= wait;
}

// The network's own address, given to its interface before the radio first starts it. Left to
// itself the interface comes up as 192.168.4.1, which is the pod's address: until it was changed
// the panel's requests to the pod would go nowhere.
bool presetAddress() {
  esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  if (!netif) return false;
  esp_netif_ip_info_t info{};
  info.ip.addr = info.gw.addr = uint32_t(address());
  info.netmask.addr = uint32_t(netmask());
  esp_err_t stopped = esp_netif_dhcps_stop(netif);
  if (stopped != ESP_OK && stopped != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) return false;
  bool set = esp_netif_set_ip_info(netif, &info) == ESP_OK;
  esp_netif_dhcps_start(netif);  // It hands out addresses once the interface is up.
  return set;
}

// The phone's network reaches the panel and nothing else. The radio's network code would pass a
// packet addressed elsewhere on to the pod's network (it is built to forward), and the pod
// answers any request that reaches it, a pitot zero included. So every packet that arrives from
// the phone's network is looked at before the network code sees it, and one that is not for the
// panel's own address, or a broadcast or multicast on the phone's own network, is dropped.
netif_input_fn phoneInput;
err_t phoneGate(struct pbuf* p, struct netif* from) {
  if (p->len >= SIZEOF_ETH_HDR) {
    const struct eth_hdr* frame = static_cast<const struct eth_hdr*>(p->payload);
    bool pass = true;
    if (frame->type == PP_HTONS(ETHTYPE_IP)) {
      pass = false;
      if (p->len >= SIZEOF_ETH_HDR + IP_HLEN) {
        const struct ip_hdr* ip = reinterpret_cast<const struct ip_hdr*>(static_cast<const uint8_t*>(p->payload) + SIZEOF_ETH_HDR);
        uint32_t to = ip->dest.addr, own = netif_ip4_addr(from)->addr, mask = netif_ip4_netmask(from)->addr;
        pass = to == own || to == IPADDR_BROADCAST || to == (own | ~mask) || (to & PP_HTONL(0xf0000000UL)) == PP_HTONL(0xe0000000UL);
      }
    } else if (frame->type != PP_HTONS(ETHTYPE_ARP)) pass = false;  // Nothing else is spoken here.
    if (!pass) {
      pbuf_free(p);
      return ERR_OK;
    }
  }
  return phoneInput(p, from);
}
// Puts the gate in front of the phone network's interface, once. False: it could not, and the
// network must not be used.
bool gateNetwork() {
  struct netif* lwip = static_cast<struct netif*>(esp_netif_get_netif_impl(WiFi.AP.netif()));
  if (!lwip || !lwip->input) return false;
  if (lwip->input == phoneGate) return true;
  phoneInput = lwip->input;
  lwip->input = phoneGate;
  return true;
}

// Brings the network up, or changes its password. The pod's station is not touched: the mode
// gains the network beside it, on the pod's channel, which is the only one this radio is on.
bool startNetwork(const PhoneNetwork& network) {
  // Only ever station and network together, asked for by name. The core's own "add the network"
  // call works from the mode the radio reports, and a report that failed would have it drop the
  // station.
  wifi_mode_t mode = WiFi.getMode();
  if (!(mode & WIFI_MODE_STA)) return false;
  if (!(mode & WIFI_MODE_AP)) {
    presetAddress();
    if (!WiFi.mode(WIFI_AP_STA)) return false;
  }
  // Its name and password at once, by the radio's own call: WiFi.softAP() waits up to a second
  // first, and until it is told otherwise the network is open and under a name of the radio's.
  wifi_config_t config{};
  strlcpy(reinterpret_cast<char*>(config.ap.ssid), network.name, sizeof(config.ap.ssid));
  config.ap.ssid_len = uint8_t(strlen(network.name));
  strlcpy(reinterpret_cast<char*>(config.ap.password), network.password, sizeof(config.ap.password));
  config.ap.channel = PodLink::channel;
  config.ap.authmode = WIFI_AUTH_WPA2_PSK;
  config.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
  config.ap.max_connection = maxStations;
  config.ap.beacon_interval = 100;
  networkStarted = false;
  if (esp_wifi_set_config(WIFI_IF_AP, &config) != ESP_OK) return false;
  // The radio starts the network again under the new name. Where it reports nothing, the
  // network was up already and has stayed up.
  for (uint32_t began = millis(); !networkStarted && millis() - began < 1000;) delay(20);
  if (!WiFi.AP.started()) return false;
  // No phone is served unless its packets can be kept off the pod's network.
  if (!gateNetwork()) {
    WiFi.mode(WIFI_STA);
    return false;
  }
  networkStarted = true;
  // The address again, and the addresses it hands to phones, now that the interface is up.
  return WiFi.AP.config(address(), address(), netmask());
}

// False when it was not sent, which includes the radio having no room for it (RadioRoom.h).
bool send(WiFiUDP& udp, IPAddress to, uint16_t port, const uint8_t* bytes, size_t count) {
  if (!radioroom::has(radioroom::forPhone) || !udp.beginPacket(to, port)) return false;
  udp.write(bytes, count);
  return udp.endPacket() == 1;
}

void run(void*) {
  uint8_t* in = static_cast<uint8_t*>(psram::take(bufferBytes));
  uint8_t* out = static_cast<uint8_t*>(psram::take(bufferBytes));
  if (!in || !out) {
    portENTER_CRITICAL(&lock);
    state.failed = true;
    portEXIT_CRITICAL(&lock);
    vTaskDelete(nullptr);
  }
  WiFiUDP udp;
  bool listening = false, everUp = false;
  uint32_t wanted = 0, wantedAt = 0, applied = 0, retryAt = 0, checkAt = 0, downSince = 0;
  // Where the stream goes: the phone that last said a valid hello.
  IPAddress target;
  uint16_t targetPort = 0;
  uint32_t received = 0, sent = 0, unsent = 0;
  uint8_t stations = 0;
  for (;;) {
    uint32_t now = millis();
    // Four times a second: has the pairing changed, is the network up, how many have joined.
    if (int32_t(now - checkAt) >= 0) {
      checkAt = now + 250;
      PhoneNetwork network = phoneNetwork();
      if (network.generation != wanted) {
        wanted = network.generation;
        wantedAt = now;
        targetPort = 0;  // The phone of the old pairing is not streamed to under the new one.
      }
      // A network the radio has dropped and not brought back in three seconds is started again.
      if (!applied || networkStarted)
        downSince = 0;
      else if (!downSince)
        downSince = now ? now : 1;
      else if (now - downSince >= 3000)
        applied = downSince = 0;
      if (wanted && wanted != applied && int32_t(now - retryAt) >= 0 &&
          podQuiet(now, wantedAt, everUp ? podWaitAgainMs : podWaitMs)) {
        udp.stop();
        listening = false;
        targetPort = 0;
        stations = 0;
        bool started = startNetwork(network);
        now = millis();
        if (started)
          applied = wanted, everUp = true;
        else
          retryAt = now + 5000;
        portENTER_CRITICAL(&lock);
        state.failed = !started;
        if (started) {
          state.starts++;
          state.upAt = now ? now : 1;
        } else
          state.failures++;
        portEXIT_CRITICAL(&lock);
        Serial.printf("PANEL PHONE network=%s started=%d at_ms=%lu\n", network.name, started, (unsigned long)now);
      }
      if (applied && !listening) listening = udp.begin(address(), phonewire::port);
      if (recount && applied) {
        recount = false;
        stations = WiFi.softAPgetStationNum();
      }
      portENTER_CRITICAL(&lock);
      state.up = applied && applied == wanted && networkStarted && listening;
      state.stations = state.up ? stations : 0;
      state.received = received;
      state.sent = sent;
      state.unsent = unsent;
      state.stackFree = uxTaskGetStackHighWaterMark(nullptr);
      portEXIT_CRITICAL(&lock);
    }
    if (listening) {
      // What has arrived, each answered to its sender. A few a pass: a flood waits its turn.
      for (int i = 0; i < 8; i++) {
        int size = udp.parsePacket();
        if (size <= 0) break;
        int count = udp.read(in, bufferBytes);
        udp.clear();
        IPAddress from = udp.remoteIP();
        uint16_t fromPort = udp.remotePort();
        received++;
        if (count != size) continue;  // Longer than any message.
        bool adopt = false;
        // From the address and port the stream goes to: only that counts as hearing the phone.
        bool fromPhone = targetPort && fromPort == targetPort && from == target;
        size_t reply = phoneReceive(in, size_t(count), millis(), out, bufferBytes, adopt, fromPhone);
        if (adopt) {
          target = from;
          targetPort = fromPort;
        }
        if (reply) send(udp, from, fromPort, out, reply) ? sent++ : unsent++;
      }
      // What is due to the phone. The flight message is due every 20 ms; the rest are slower.
      now = millis();
      for (int i = 0; i < 16; i++) {
        size_t count = phoneNext(out, bufferBytes, now);
        if (!count) break;
        if (targetPort) send(udp, target, targetPort, out, count) ? sent++ : unsent++;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(4));
  }
}
}  // namespace

PhoneRadioStatus readPhoneRadio() {
  portENTER_CRITICAL(&lock);
  PhoneRadioStatus copy = state;
  portEXIT_CRITICAL(&lock);
  return copy;
}

void hearPhoneRadio() {
  WiFi.onEvent(radioEvent);
}

void beginPhoneRadio() {
  if (task) return;
  // On core 0 with the pod's radio task and at its priority: core 1 is the drawing loop's.
  // Its stack in PSRAM: it moves packets and never writes the flash (the pairing is stored by the
  // drawing loop, phonelink::service). In internal memory its 8 KB left too little for the card.
  xTaskCreatePinnedToCoreWithCaps(run, "phone_radio", 8192, nullptr, 1, &task, 0, MALLOC_CAP_SPIRAM);
}
