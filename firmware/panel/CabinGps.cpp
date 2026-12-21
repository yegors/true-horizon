#include "UbxPvt.h"

namespace {
constexpr uint8_t pollPvt[] = {0xb5, 0x62, 1, 7, 0, 0, 8, 0x19};
constexpr uint8_t pollVersion[] = {0xb5, 0x62, 0x0a, 0x04, 0, 0, 0x0e, 0x34};
// The panel's speed first; then u-blox M10/F10 out of the box, then older receivers.
constexpr uint32_t bauds[] = {115200, 38400, 9600};
constexpr uint32_t listenMs = 1500;  // NMEA comes once a second and a poll is answered at once.
constexpr uint32_t quietMs = 2500;   // Silence this long at a found speed starts the search again.
UbxReceiver receiver;
NmeaSniffer nmea;
uint8_t baudIndex;
uint32_t lastPoll, lastVersionPoll, lastCommsPoll, baudSince, lastHeard;
bool configured, moved, stayPut;
// What the receiver was last told, valid once configured; and whether its first epoch since has been
// looked at for a position to aid it with.
bool integritySent, aidDecided;
uint32_t modelSent, packetsConfigured, monitorAskedAt;
bool monitorDone;
ReceiverPlan plan;

void listenAt(uint8_t index, CabinGps& gps) {
  baudIndex = index;
  Serial2.updateBaudRate(bauds[index]);
  gps.baud = bauds[index];
  baudSince = millis();
  lastHeard = 0;
  lastPoll = lastVersionPoll = baudSince - 10000;  // Poll at once, so a silent receiver answers.
  configured = false;
  receiver.reset();
  nmea.state = NmeaSniffer::Idle;
}
// To RAM and the battery-backed memory, so a power-up finds it before the panel speaks; or to RAM
// alone, for what must not outlive this power-up.
void send(const UbxSetting* settings, size_t count, uint8_t layers = ubxKey::ram | ubxKey::batteryBacked) {
  uint8_t frame[64];
  size_t n = ubxValset(frame, sizeof(frame), layers, settings, count);
  if (n) Serial2.write(frame, n);
}
}  // namespace

void beginCabinGps() {
  Serial2.setRxBufferSize(4096);
  Serial2.begin(bauds[0], SERIAL_8N1, 29, 31);
  // Held high when nothing drives it: a receiver's lead that loses contact for a moment then reads as an idle
  // line, not as noise, every edge of which is an interrupt on the drawing core.
  gpio_pullup_en(GPIO_NUM_29);
}
void pollCabinGps(CabinGps& gps) {
  if (!gps.baud) listenAt(0, gps);
  unsigned count = Serial2.available();
  if (!count && millis() - gps.lastByte >= 250) receiver.reset();
  if (count) {
    gps.lastByte = millis();
    gps.bytes += count;
  }
  uint32_t heard = gps.frames + gps.sentences;
  uint8_t chunk[256];  // In blocks: a byte at a time costs a lock per byte and stalls the display.
  while (count) {
    size_t got = Serial2.read(chunk, count < sizeof(chunk) ? count : sizeof(chunk));
    if (!got) break;
    for (size_t i = 0; i < got; i++) {
      receiver.receive(chunk[i], gps);
      nmea.receive(chunk[i], gps);
    }
    count -= got;
  }
  uint32_t now = millis();
  if (gps.frames + gps.sentences != heard) lastHeard = now;

  // Find the receiver's speed: anything that checks out means this one is right.
  if (!lastHeard ? now - baudSince >= listenMs : now - lastHeard >= quietMs) {
    if (!lastHeard && !baudIndex && moved) stayPut = true;  // It did not follow: leave its speed alone.
    moved = false;
    listenAt((baudIndex + 1) % (sizeof(bauds) / sizeof(bauds[0])), gps);
    return;
  }
  if (lastHeard && baudIndex && !stayPut) {
    // Move the receiver to 115200, here and in its battery-backed memory, then follow it.
    const UbxSetting baud[] = {{ubxKey::uart1Baud, bauds[0]}};
    send(baud, 1);
    Serial2.flush();
    delay(20);
    listenAt(0, gps);
    moved = true;
    return;
  }
  if (lastHeard && !configured) {
    // NAV-PVT every epoch, and 5 Hz where the link has room. Sent apart, so a receiver that
    // refuses the rate still reports.
    const UbxSetting output[] = {{ubxKey::pvtOnUart1, 1}};
    const UbxSetting rate[] = {{ubxKey::measureMs, 200}};
    // NMEA off first, in RAM only: its battery-backed memory keeps the factory's, and a receiver found at its
    // factory speed is still found by its NMEA. One that has it off answers the panel's polls for NAV-PVT.
    const UbxSetting quiet[] = {{ubxKey::nmeaOnUart1, 0}};
    send(quiet, 1, ubxKey::ram);
    send(output, 1);
    if (!baudIndex) send(rate, 1);
    // Then what an aircraft wants, each on its own so one the receiver lacks spoils nothing:
    // the airborne filter, which expects climbs and turns and has no 2D fixes, kept in the
    // battery-backed memory too so every power-up starts with it (a car's goes to RAM only, below);
    // the jamming monitor, told the antenna is active; the sky and its signals and the security
    // verdict once a second, for the GPS page and the interference caution; and AssistNow
    // Autonomous, so a start after hours or days off has orbits without waiting for them to be
    // broadcast. SBAS (WAAS) is on by default with ranging and corrections, and stays that way.
    // The monitor's settings are asked for first, and sent below only if they differ (ReceiverPlan).
    const UbxSetting model[] = {{ubxKey::dynamicModel, ubxKey::airborne2g}};
    const UbxSetting modelNow[] = {{ubxKey::dynamicModel, ReceiverPlan::model(gps)}};
    const uint32_t monitorKeys[] = {ubxKey::interferenceMonitor, ubxKey::antenna};
    const UbxSetting sky[] = {{ubxKey::satOnUart1, 5}};
    const UbxSetting signals[] = {{ubxKey::sigOnUart1, 5}};
    // SEC-SIG is made about once a second, not every epoch: a rate of 1 sends each one (5 sent
    // one in every 5, measured at 4.5 s apart on the bench, too slow for a 3.5 s freshness).
    const UbxSetting security[] = {{ubxKey::securityOnUart1, 1}};
    const UbxSetting autonomous[] = {{ubxKey::useAssistAutonomous, 1}};
    // WAAS integrity off, in the battery-backed memory as well: panels before 2026-12-11 left it on
    // there, so a power-up started with it before the panel said anything. It goes on in RAM only,
    // in the air (below).
    const UbxSetting integrity[] = {{ubxKey::sbasIntegrity, 0}};
    send(model, 1, ubxKey::batteryBacked);
    send(modelNow, 1, ubxKey::ram);
    uint8_t ask[24];
    gps.monitorSet = 0;
    if (size_t n = ubxValget(ask, sizeof(ask), monitorKeys, 2)) Serial2.write(ask, n);
    monitorAskedAt = now;
    monitorDone = false;
    send(sky, 1);
    send(signals, 1);
    send(security, 1);
    send(autonomous, 1);
    send(integrity, 1);
    configured = true;
    integritySent = aidDecided = false;
    modelSent = modelNow[0].value;
    packetsConfigured = gps.packets;
  }
  if (configured && !monitorDone && (gps.monitorSet > 0 || ReceiverPlan::sendMonitor(gps.monitorSet, now - monitorAskedAt))) {
    const UbxSetting monitor[] = {{ubxKey::interferenceMonitor, 1}, {ubxKey::antenna, ubxKey::activeAntenna}};
    if (gps.monitorSet <= 0) send(monitor, 2);
    gps.monitorSent = gps.monitorSet <= 0;
    monitorDone = true;
  }
  if (configured) {
    // WAAS integrity, the pilot's setting, in the air only (ReceiverPlan).
    bool integrity = plan.wantIntegrity(gps, now);
    if (integrity != integritySent) {
      const UbxSetting setting[] = {{ubxKey::sbasIntegrity, integrity ? 1u : 0u}};
      send(setting, 1, ubxKey::ram);
      integritySent = integrity;
    }
    gps.integrityOn = integritySent;
    // A car's filter while driving, in RAM only: a power-up in an aircraft never finds it.
    uint32_t model = ReceiverPlan::model(gps);
    if (model != modelSent) {
      const UbxSetting setting[] = {{ubxKey::dynamicModel, model}};
      send(setting, 1, ubxKey::ram);
      modelSent = model;
    }
    // The receiver's first epoch since it was configured: if it has lost its place, the panel's last.
    // Its clock it keeps on its own battery; the panel has none better, so no time is sent.
    if (!aidDecided && gps.packets != packetsConfigured) {
      aidDecided = true;
      if (ReceiverPlan::wantsAid(gps)) {
        uint8_t frame[28];
        size_t n = ubxInitialPosition(frame, sizeof(frame), gps.aidLatitude, gps.aidLongitude, 0,
                                      ReceiverPlan::aidAccuracyCm);
        if (n) Serial2.write(frame, n);
        gps.aidedAt = now ? now : 1;
      }
    }
  }
  // Poll as well, for a receiver that refuses periodic output.
  if ((!gps.packets || now - gps.updated >= 400) && now - lastPoll >= 400) {
    Serial2.write(pollPvt, sizeof(pollPvt));
    lastPoll = now;
  }
  // The receiver's own account of the link, once a second: how full its output got, and whether it dropped
  // any.
  if (configured && now - lastCommsPoll >= 1000) {
    Serial2.write(ubxPollComms, sizeof(ubxPollComms));
    lastCommsPoll = now;
  }
  if (!gps.software[0] && now - lastVersionPoll >= 2000) {
    Serial2.write(pollVersion, sizeof(pollVersion));
    lastVersionPoll = now;
  }
}
