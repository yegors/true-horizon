#include <Arduino.h>
#include <Wire.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_lcd_panel_ops.h>
#include <esp_cache.h>
#include <esp_async_memcpy.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <soc/cache_struct.h>
#include <soc/axi_dma_struct.h>
#include <soc/gdma_channel.h>
#include <esp_freertos_hooks.h>
#include <esp_timer.h>
#include <atomic>
#include <Preferences.h>
#include "PanelScreens.h"
#include "TerrainCard.h"
#include "CardUpload.h"
#include "BlackboxCard.h"
#include "TickWatch.h"
#include "ConsoleLines.h"
#include "UsbDisk.h"

// The panel has three PSRAM frame buffers. The LCD DMA scans one, a finished frame may wait
// for the next VSYNC in another, and the third is free to draw. A frame is never shown
// half-drawn and needs no 768 KB copy.
esp_lcd_panel_handle_t lcd;
constexpr int frameBufferCount = 3;
uint16_t* frameBuffers[frameBufferCount];
uint32_t submittedVsync[frameBufferCount];
int lastSubmitted = 0;  // Buffer 0 is on screen after initialization.
volatile uint32_t vsyncCount = 0;
// The LCD streams the frame from PSRAM by its own DMA. When that stream cannot be fed in time, the DMA's
// FIFO is read empty: the glass shows black for the rest of the line, or the picture slips sideways. This
// ESP32-P4 (rev 1.3) has no LCD underrun flag; the AXI-DMA channel's FIFO underflow flags are read at each
// VSYNC instead, with what else was moving PSRAM at the time, and told in the blackbox (loop, UNDERRUN): a
// black flash or the picture jumping sideways can then be put beside what the panel was doing.
int lcdDma = -1;  // The AXI-DMA out channel that feeds the LCD, -1 not found.
volatile uint32_t underruns = 0, underrunFrames = 0;  // Flags seen; refreshes with one.
volatile int64_t underrunAt = 0;                       // esp_timer microseconds of the last.
volatile uint32_t underrunWhy = 0;                     // Its flags and what was busy (underrunNote).
void IRAM_ATTR checkUnderrun();
bool IRAM_ATTR countVsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*, void*) {
  vsyncCount = vsyncCount + 1;
  checkUnderrun();
  return false;
}
int backBuffer() { return (lastSubmitted + 1) % frameBufferCount; }
// Submissions run X, Y, Z (last). X is free once Y has replaced it on screen. The driver
// switches at a frame boundary, so two VSYNCs after Y's submit X is no longer scanned.
uint32_t backBufferAge() {
  int following = (backBuffer() + 1) % frameBufferCount;
  return vsyncCount - submittedVsync[following];
}
bool backBufferFree() { return backBufferAge() >= 2; }

// Drawing straight into PSRAM is slow: every cache line the screens touch is first read from
// the chip and later written back, and most are touched more than once. So the screens draw
// a band of the frame at a time into internal RAM, and a DMA copy carries each finished band
// to the frame buffer while the next is drawn in the other band buffer.
//
// Eight bands of 60 rows. With six of 80 the two buffers took 256 KB of the 440 KB of internal
// memory, and the radio's driver, which stops the panel when it cannot have its send buffers there,
// was left 14 KB (RadioRoom.h). Eight leave it 78 KB, and the frame over terrain measured the same
// 58.6 ms on the bench panel (2026-12-10).
constexpr int bandRows = 60, bandCount = H / bandRows;
constexpr size_t bandBytes = bandRows * W * sizeof(uint16_t);
static_assert(H % bandRows == 0 && bandBytes % 64 == 0, "bands must tile the frame in whole cache lines");
static_assert(bandCount >= 2, "the first band waits in its buffer while the second is drawn");
uint16_t* bands[2] = {};
// The glass shows the picture late. The display controller starts each frame's stream of pixels some
// pixels behind the line it is drawing, so the whole picture stood about ten pixels to the right: its
// last columns were off the right edge of each line and came out at the left of the next one, a strip
// of the right edge down the left side of the glass. It is in a photograph of the panel from before
// the firmware filled the screen edge to edge, when dark margins hid it.
//
// So the picture is sent early by the same count (`pictureLead`, Settings, Flight). A band is drawn
// that many pixels to the left in its buffer: the head of each row lands in the tail of the row
// above. The first row's head would land ahead of the buffer, so there is room there (`bandLeadRoom`),
// and one row more than the band is drawn, so that the tail of the band's last row is filled from the
// row under it. The copies stay whole cache lines to the same places. What is lost is the first
// `pictureLead` pixels of the frame's top row.
constexpr int bandLeadRoom = 32;  // Pixels ahead of each band buffer: 64 bytes, a cache line.
static_assert(pictureLeadMax <= bandLeadRoom, "the lead fits ahead of the band");
int frameLead = 0;  // The lead this frame was drawn with.
SemaphoreHandle_t bandIdle[2] = {};  // Taken while a band buffer is being drawn or copied.
async_memcpy_handle_t copier = nullptr;
bool banded = false;
// A band goes in pieces, each needing a descriptor list of about 256 bytes rather than 2 KB for
// the whole band: the internal DMA RAM left after start-up is in small fragments (the largest
// is under 1 KB on the bench), and a list that needs one big block is refused. A piece that is
// refused all the same is copied by the processor. The band buffer is free again only when
// every piece has landed: `pending` counts the pieces in flight, plus one held while queuing.
constexpr int bandPieces = 6;
constexpr size_t pieceBytes = bandBytes / bandPieces;
static_assert(bandBytes % bandPieces == 0 && pieceBytes % 64 == 0, "pieces are whole cache lines");
std::atomic<int> bandPending[2];
bool IRAM_ATTR pieceLanded(async_memcpy_handle_t, async_memcpy_event_t*, void* band) {
  int b = int(intptr_t(band));
  if (bandPending[b].fetch_sub(1) != 1) return false;
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(bandIdle[b], &woken);
  return woken == pdTRUE;
}
volatile bool batteryBusy = false;  // The board controller is being read (serviceBattery).
void IRAM_ATTR checkUnderrun() {
  if (lcdDma < 0) return;
  constexpr uint32_t empty = (1u << 5) | (1u << 7) | (1u << 9);  // outfifo_l1, l2, l3 underflow.
  uint32_t raw = AXI_DMA.out[lcdDma].intr.raw.val & empty;
  if (!raw) return;
  AXI_DMA.out[lcdDma].intr.clr.val = raw;
  underruns = underruns + 1;
  underrunAt = esp_timer_get_time();
  bool copying = bandPending[0].load() || bandPending[1].load();
  underrunWhy = raw | (copying ? 1u << 16 : 0) | (blackboxcard::cardBusy ? 1u << 17 : 0) | (batteryBusy ? 1u << 18 : 0);
}
// False leaves the panel drawing straight into the frame buffer, which works but is slower.
// Each copy allocates its DMA descriptor list in internal DMA-capable RAM and frees it when
// done. A refused piece goes by memcpy: the frame is the same, only slower. The driver would
// print two error lines for every refusal, and the USB printing itself costs frames, so they
// are counted (copy_fallbacks on the DRAW line, with the largest free DMA block) instead.
uint32_t bandFallbacks = 0;
bool beginBands() {
  esp_log_level_set("gdma-link", ESP_LOG_NONE);
  esp_log_level_set("async_mcp.gdma", ESP_LOG_NONE);
  async_memcpy_config_t config = ASYNC_MEMCPY_DEFAULT_CONFIG();
  config.backlog = 2 * bandPieces + 4;  // Two bands in flight at most, the held first band and the next.
  if (esp_async_memcpy_install_gdma_axi(&config, &copier) != ESP_OK) return false;
  for (int i = 0; i < 2; i++) {
    // The room ahead, the band, and the row drawn past it.
    uint16_t* block = static_cast<uint16_t*>(heap_caps_aligned_alloc(
        64, (bandLeadRoom + W) * sizeof(uint16_t) + bandBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    bandIdle[i] = xSemaphoreCreateBinary();
    if (!block || !bandIdle[i]) return false;
    bands[i] = block + bandLeadRoom;
    xSemaphoreGive(bandIdle[i]);
  }
  return true;
}
// Draws the prepared frame into `target`. Banded, it may be called a refresh before the LCD
// has left `target`: the first band waits in its buffer while the second is drawn, and
// nothing is copied until the buffer is free. Starting that early is what leaves time for
// a new frame at every refresh.
//
// False when a touch arrived that the frame after this one must answer: this frame is then left
// unfinished and must not be shown.
void sampleTouch();  // Below: between the bands, a quick tap is still seen.
bool touchUrgent();
bool drawFrame(uint16_t* target) {
  if (!banded) {
    frame = target;
    drawPage();
    esp_cache_msync(target, W * H * sizeof(uint16_t), ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    return true;
  }
  auto send = [target](int i) {
    int b = i & 1;
    uint8_t* from = reinterpret_cast<uint8_t*>(bands[b]);
    uint8_t* to = reinterpret_cast<uint8_t*>(target + i * bandRows * W);
    bandPending[b].store(1);  // Held while queuing, so an early landing cannot free the band.
    for (int p = 0; p < bandPieces; p++) {
      uint8_t *src = from + p * pieceBytes, *dst = to + p * pieceBytes;
      bandPending[b].fetch_add(1);
      if (esp_async_memcpy(copier, dst, src, pieceBytes, pieceLanded, reinterpret_cast<void*>(intptr_t(b))) != ESP_OK) {
        bandPending[b].fetch_sub(1);
        bandFallbacks++;
        memcpy(dst, src, pieceBytes);
        esp_cache_msync(dst, pieceBytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
      }
    }
    if (bandPending[b].fetch_sub(1) == 1) xSemaphoreGive(bandIdle[b]);
  };
  bool held = false;  // The first band is drawn and waiting for the frame buffer.
  frameLead = pictureLead;
  bool dropped = false;
  for (int i = 0; i < bandCount; i++) {
    int use = i & 1, top = i * bandRows;
    {
      PerfTimer t{32};
      xSemaphoreTake(bandIdle[use], portMAX_DELAY);  // Its last copy has landed.
    }
    frame = bands[use] - top * W - frameLead;  // Row `top` of the frame is row 0 of the band, early by the lead.
    {
      Clip band(0, top, W, bandRows + (frameLead ? 1 : 0));
      drawPage();
    }
    {
      PerfTimer t{31};
      sampleTouch();
    }
    if (i + 1 < bandCount && touchUrgent()) {
      // Neither this band nor a held first one was sent: their buffers are free as they are.
      xSemaphoreGive(bandIdle[use]);
      if (held) xSemaphoreGive(bandIdle[0]);
      dropped = true;
      break;
    }
    if (i == 0 && !backBufferFree()) {
      held = true;
      continue;
    }
    {
      PerfTimer t{32};
      while (!backBufferFree()) vTaskDelay(1);
    }
    if (held) send(0);
    held = false;
    send(i);
  }
  {
    PerfTimer t{32};
    for (SemaphoreHandle_t idle : bandIdle) {  // Both copies finished before the frame is shown.
      xSemaphoreTake(idle, portMAX_DELAY);
      xSemaphoreGive(idle);
    }
  }
  frame = target;
  return !dropped;
}
void presentFrame(uint16_t* target) {
  ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(lcd, 0, 0, W, H, target));
  lastSubmitted = backBuffer();
  submittedVsync[lastSubmitted] = vsyncCount;
}
// The frame last drawn, for USB capture. The DMA copies bypass the processor's cache, so
// whatever it still holds of this buffer from an earlier look is dropped first.
//
// The picture as it is meant, not as it is stored: a banded frame is in its buffer early by the lead,
// so the picture begins that many pixels before the buffer does. Its first `frameLead` pixels are not
// in the buffer at all (nor on the glass) and read as whatever lies ahead of it.
const uint16_t* shownFrame() {
  uint16_t* shownBuffer = frameBuffers[lastSubmitted];
  if (banded) esp_cache_msync(shownBuffer, W * H * sizeof(uint16_t), ESP_CACHE_MSYNC_FLAG_DIR_M2C);
  return banded ? shownBuffer - frameLead : shownBuffer;
}
constexpr uint32_t frameIntervalMs = 20;  // Under one refresh (23.5 ms): a frame for every refresh when drawing keeps up.
uint32_t previousTime, lastDraw;
uint32_t drawTotalMicros = 0, drawCount = 0, drawWorstMicros = 0;  // Since the last status line.
uint32_t stepTotalMicros = 0, stepWorstMicros = 0;  // The part of each frame that is not drawing.

bool readI2c(uint8_t addr, uint16_t reg, uint8_t* data, int n) {
  Wire.beginTransmission(addr);
  Wire.write(reg >> 8);
  Wire.write(reg & 255);
  if (Wire.endTransmission(false) || Wire.requestFrom(addr, (uint8_t)n) != n) return false;
  return Wire.readBytes(data, n) == (size_t)n;
}
void clearTouch() {
  Wire.beginTransmission(gt);
  Wire.write(0x81);
  Wire.write(0x4e);
  Wire.write(0);
  Wire.endTransmission();
}
// The backlight comes up over a third of a second once the first frame is on the glass, so
// power-on never shows an empty or half-drawn panel.
constexpr uint32_t backlightRiseMs = 350;
unsigned backlightShare = 256;  // Of the set brightness, in 256ths.
bool backlight() {
  Wire.beginTransmission(0x2f);
  Wire.write(0x20);
  Wire.write(uint8_t(brightness * backlightShare / 256));
  return Wire.endTransmission() == 0;
}
void raiseBacklight(uint32_t now) {
  if (backlightShare >= 256 || !milestones[FirstFrame]) return;
  uint32_t since = now - milestones[FirstFrame];
  unsigned share = since >= backlightRiseMs ? 256 : unsigned(since * 256 / backlightRiseMs);
  if (share == backlightShare) return;
  backlightShare = share;
  backlight();
}
void initPanel() {
  Wire.begin(45, 46, 400000);
  backlightShare = 0;
  backlight();
  pinMode(36, OUTPUT);
  pinMode(42, OUTPUT);
  digitalWrite(36, LOW);
  digitalWrite(42, LOW);
  delay(15);
  digitalWrite(36, HIGH);
  delay(55);
  pinMode(42, INPUT);
  delay(60);
  uint8_t id[5] = {};
  for (uint8_t addr : {0x5d, 0x14}) {
    if (readI2c(addr, 0x8140, id, 4) && !memcmp(id, "911", 3)) {
      gt = addr;
      break;
    }
  }
  esp_lcd_rgb_panel_config_t c = {};
  c.clk_src = LCD_CLK_SRC_DEFAULT;
  c.data_width = 16;
  c.num_fbs = frameBufferCount;
  c.flags.fb_in_psram = 1;
  c.dma_burst_size = 64;
  c.timings.pclk_hz = 18000000;
  c.timings.h_res = W;
  c.timings.v_res = H;
  c.timings.hsync_pulse_width = 4;
  c.timings.hsync_back_porch = 8;
  c.timings.hsync_front_porch = 8;
  c.timings.vsync_pulse_width = 4;
  c.timings.vsync_back_porch = 16;
  c.timings.vsync_front_porch = 16;
  c.timings.flags.pclk_active_neg = 1;
  c.hsync_gpio_num = 40;
  c.vsync_gpio_num = 41;
  c.de_gpio_num = 2;
  c.pclk_gpio_num = 3;
  c.disp_gpio_num = -1;
  const int pins[] = {8, 7, 6, 5, 4, 14, 13, 12, 11, 10, 9, 19, 18, 17, 16, 15};
  memcpy(c.data_gpio_nums, pins, sizeof(pins));
  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&c, &lcd));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(lcd));
  ESP_ERROR_CHECK(esp_lcd_panel_init(lcd));
  void* fb[frameBufferCount] = {};
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(lcd, frameBufferCount, &fb[0], &fb[1], &fb[2]));
  for (int i = 0; i < frameBufferCount; i++) frameBuffers[i] = static_cast<uint16_t*>(fb[i]);
  for (int ch = 0; ch < 3; ch++)
    if (AXI_DMA.out[ch].conf.out_peri_sel.peri_out_sel_chn == SOC_GDMA_TRIG_PERIPH_LCD0) lcdDma = ch;
  if (lcdDma >= 0) AXI_DMA.out[lcdDma].intr.clr.val = (1u << 5) | (1u << 7) | (1u << 9);
  esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
  callbacks.on_vsync = countVsync;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_register_event_callbacks(lcd, &callbacks, nullptr));
  banded = beginBands();
  frame = frameBuffers[backBuffer()];
  logNote("PANEL LCD DMA channel=%d peri_sel=%u,%u,%u", lcdDma, unsigned(AXI_DMA.out[0].conf.out_peri_sel.peri_out_sel_chn),
          unsigned(AXI_DMA.out[1].conf.out_peri_sel.peri_out_sel_chn), unsigned(AXI_DMA.out[2].conf.out_peri_sel.peri_out_sel_chn));
  logNote("True Horizon / DHE04005D / 800x480 / GT911=%s addr=%02x backlight=%s PSRAM=%u draw=%s", id, gt,
                backlight() ? "OK" : "FAIL", ESP.getPsramSize(), banded ? "banded" : "direct");
  if (!gt) backlightShare = 256;  // No answer on the bus: do not leave the panel dark waiting for a frame.
}
// USB 'p': pod link, sensor feed and pitot-zero status.
void printPodStatus() {
  PodStatus s = readPodStatus();
  const auto& r = s.reply;
  const auto& d = r.diag;
  bool fresh = s.fresh();
  bool fullPitot = fresh && d.airCount == 4;
  Serial.printf("POD display IAS=[%s] AGL=[%s] ALT_src=%s learned=%u\n", iasState, aglState,
                altitudeSourceLabel(altitudeSource), s.knownSensors);
  Serial.printf("POD ready=%d nearby=%u first=%s paired=%s", s.ready, s.count, s.count ? s.nearby[0].id : "-",
                s.paired);
  Serial.printf(" connected=%d incompatible=%d fresh=%d frames=%u", s.connected, s.incompatible, fresh,
                s.samples);
  Serial.printf(" seq=%u sensors=%u\n", r.sequence, fresh ? r.sensors : 0);
  Serial.printf("POD hPa=%.2f temp=%.2f", s.has(PodLink::Pressure) ? r.pressurePa * .01f : NAN,
                s.has(PodLink::Pressure) ? r.temperatureCentiC * .01f : NAN);
  Serial.printf(" IAS_kt=%.2f ias_dropouts=%lu", liveIas, (unsigned long)iasDropouts);
  Serial.printf(" pitot_bytes=%u pitot_status=%d", fresh ? d.airCount : 0,
                fullPitot ? d.airBytes[0] >> 6 : -1);
  Serial.printf(" pitot_counts=%u\n", fullPitot ? PodLink::pitotCounts(d) : 0);
  Serial.printf("POD zero_id=%u zero_state=%u zero_counts=%.2f", r.zeroId, r.zeroState, r.zeroCounts);
  Serial.printf(" request=%u pending=%d expired=%d\n", s.zero.id, s.zero.pending, s.zero.expired(millis()));
  Serial.printf("POD link joins=%lu outages=%lu last_outage_ms=%lu longest_outage_ms=%lu", (unsigned long)s.attempts,
                (unsigned long)s.outages, (unsigned long)s.lastOutageMs, (unsigned long)s.longestOutageMs);
  Serial.printf(" answer_age_ms=%ld rtt_ms=%lu first_drop=%d last_drop=%d power_save=%d\n",
                s.lastAnswerAt ? long(millis() - s.lastAnswerAt) : -1L, (unsigned long)s.rttMs, s.firstDropReason,
                s.lastDropReason, s.powerSave);
}
// ---- The phone link (PhoneLink.h) and its radio (PhoneRadio.cpp) --------------------------------
// Random numbers for the pairing and the sessions, from the radio's hardware.
uint32_t phoneRandom() {
  return esp_random();
}
// What the radio's task asks of the link. It is compiled apart from this file and cannot see PhoneLink.h.
PhoneNetwork phoneNetwork() {
  phonelink::Pairing p = phonelink::readPairing();
  PhoneNetwork n{};
  phonelink::network(n.name, sizeof(n.name));  // From the panel's id, which never changes.
  strlcpy(n.password, p.password, sizeof(n.password));
  n.generation = p.generation;
  return n;
}
size_t phoneReceive(const uint8_t* in, size_t count, uint32_t now, uint8_t* reply, size_t capacity, bool& adopt, bool fromPhone) {
  return phonelink::receive(in, count, now, reply, capacity, adopt, fromPhone);
}
// The terrain store for the phone (PhoneLink.h, ground): chunks read on the card's task between the
// display's own, and the runway and obstacle tables as packs.
phonelink::ground::StoreInfo phoneStore() {
  phonelink::ground::StoreInfo i;
  const char* status = terraincard::status;
  if (__atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE)) {
    i.state = phonewire::StoreState::Faulty;
    return i;
  }
  uint32_t tag = __atomic_load_n(&terraincard::storeTag, __ATOMIC_ACQUIRE);
  if (!tag) {
    bool none = status && (!strcmp(status, "NO CARD") || !strcmp(status, "NO STORE"));
    i.state = none || usbdisk::terrainParked ? phonewire::StoreState::NoStore : phonewire::StoreState::Starting;
    return i;
  }
  if (usbdisk::terrainParked) return i;  // The card has gone to a computer.
  const terrainpack::Store& st = terrainpack::store;
  i.tag = tag;
  i.state = phonewire::StoreState::Ready;
  i.levels = uint8_t(st.levels < terrain::levels ? st.levels : terrain::levels);
  i.sealed = st.sealed;
  i.base = st.base;
  i.tiles = st.tiles;
  snprintf(i.built, sizeof(i.built), "%s", st.built);
  return i;
}
phonelink::packs::Source phoneTable(int kind) {
  phonelink::packs::Source s;
  if (!__atomic_load_n(&terraincard::storeTag, __ATOMIC_ACQUIRE) || usbdisk::terrainParked) return s;
  bool runways = kind == phonewire::PackKind::Runways;
  static char paths[2][64];
  snprintf(paths[runways], sizeof(paths[runways]), "/sdcard/%s", runways ? terrainpack::runwayPath : terrainpack::obstaclePath);
  s.path = paths[runways];
  s.bytes = runways ? terraincard::runwayFileBytes : terraincard::obstacleFileBytes;
  s.identity = runways ? static_cast<const void*>(terrain::runways) : static_cast<const void*>(terrain::obstacleSet);
  s.generation = runways ? 0 : terraincard::obstacleGeneration;
  s.built = terrainpack::store.built;
  return s;
}
// The attitude goes to the phone straight from the cabin's sensor, 50 times a second, and not from
// the last frame drawn. It is what the frame itself is made of: bank, pitch, turn rate and load
// as the sensor's own task worked them out. Read once for each pass of the radio's task.
size_t phoneNext(uint8_t* out, size_t capacity, uint32_t now) {
  static phonelink::Pose pose;
  static uint32_t readAt = 0;
  if (now != readAt && phonelink::streaming(now)) {
    readAt = now;
    CabinImu imu = readCabinImu();
    pose.fresh = true;
    pose.bank = imu.bank;
    pose.pitch = imu.pitch;
    pose.turnRate = imu.turnRate;
    pose.load = imu.totalG;
    pose.poseAt = imu.poseAt;
    pose.turnAt = imu.turnAt;
    pose.accelAt = imu.accelAt;
  }
  return phonelink::next(out, capacity, now, &pose);
}
// USB 'p', after the pod: the phone's network and how its link is doing.
void printPhoneStatus() {
  PhoneRadioStatus r = readPhoneRadio();
  uint32_t now = millis();
  phonelink::LinkQuality q = phonelink::quality(now);
  char name[24];
  phonelink::network(name, sizeof(name));
  Serial.printf("PANEL PHONE ap=%d stations=%u network=%s starts=%lu failures=%lu up_ms=%ld", r.up, r.stations, name,
                (unsigned long)r.starts, (unsigned long)r.failures, r.upAt ? long(now - r.upAt) : -1L);
  Serial.printf(" connected=%d flights_s=%lu pings_s=%lu gap_ms=%lu commands=%lu refused=%lu pieces=%lu other_version=%u", q.connected,
                (unsigned long)q.flightsPerSecond, (unsigned long)q.pingsPerSecond, (unsigned long)q.longestGapMs,
                (unsigned long)q.commands, (unsigned long)q.refused, (unsigned long)q.pieces, unsigned(q.otherVersion));
  Serial.printf(" sent=%lu received=%lu unsent=%lu stack_free=%lu internal_free_kb=%u\n", (unsigned long)r.sent,
                (unsigned long)r.received, (unsigned long)r.unsent, (unsigned long)r.stackFree,
                unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}
// Three-second USB status line in live mode. Keep it on one output line for log parsers.
void printSensorStatus() {
  bool pose = freshSample(cabin.poseAt, 500);
  bool baro = freshSample(pressure.at, 1200);
  bool rotation = freshSample(cabin.magAt, 500);
  Serial.printf("PANEL SENSORS frame=%u touch=%02x", frames, gt);
  Serial.printf(" BNO085=%s roll=%.1f pitch=%.1f", pose ? "OK" : "MISSING", cabin.bank, cabin.pitch);
  Serial.printf(" BMP580=%s hPa=%.2f PA_ft=%.0f", baro ? "OK" : "MISSING", pressure.hPa, pressure.altitudeFt);
  Serial.printf(" VEML7700=%s ALS=%u", freshSample(light.at, 1000) ? "OK" : "MISSING", light.counts);
  Serial.printf(" total_g=%.2f", freshSample(cabin.accelAt, 500) ? cabin.totalG : NAN);
  Serial.printf(" turn_dps=%.2f", freshSample(cabin.turnAt, 200) ? cabin.turnRate : NAN);
  Serial.printf(" inHg=%.2f ALT_src=%s", baroSetting * .01f, altitudeSourceLabel(altitudeSource));
  Serial.printf(" ALT_ft=%.0f VSI_fpm=%.0f", altitudeTape.value + baroOffsetFt, verticalSpeed.fpm);
  Serial.printf(" HDG=%s %.1f field_deg=%.1f", cabinHeading.label(), cabinHeading.degrees,
                cabinHeading.fieldDegrees);
  Serial.printf(" field_q=%d", freshSample(cabin.fieldAt, 500) ? int(cabin.fieldQuality) : -1);
  Serial.printf(" rot_q=%d", rotation ? int(cabin.magQuality) : -1);
  Serial.printf(" fused_deg=%.1f", rotation && cabin.magHorizontal ? cabin.magnetic : NAN);
  Serial.printf(" disagree=%d front_set=%d edge=%d\n", cabinHeading.disagreement, mount.front, mount.edge);
}
// USB 'a': compensated attitude next to the BNO085's own fusion, for turn testing.
void printAttitudeComparison() {
  bool pose = freshSample(cabin.poseAt, 500);
  bool bno = freshSample(cabin.bnoAt, 500);
  Serial.printf("PANEL AHRS roll=%.1f pitch=%.1f", pose ? cabin.bank : NAN, pose ? cabin.pitch : NAN);
  Serial.printf(" bno_roll=%.1f bno_pitch=%.1f", bno ? cabin.bnoBank : NAN, bno ? cabin.bnoPitch : NAN);
  Serial.printf(" trust=%.2f speed_mps=%.1f\n", cabin.ahrsTrust, cabin.ahrsSpeed);
}
// The touch controller is read between the bands of each frame as well as once a frame, and
// what it said is kept in order until the frame is done. Read once a frame alone, a tap shorter
// than a frame (60 ms on the map) landed and lifted between two reads and was never seen.
enum TouchKind : uint8_t { TouchLanded, TouchMoved, TouchLifted };
struct TouchEvent {
  TouchKind kind;
  int16_t x, y;
  uint32_t at;  // When the controller was read.
};
TouchEvent touchQueue[8];
int touchQueued = 0;
bool touchSeenDown = false;  // As the controller last said, which the queue may not have reached yet.
uint32_t touchSampledAt = 0;
// The controller says a finger has lifted once only, in a report that can be lost. Then the next
// tap read as a drag of the finger still down and did nothing. While a finger is down it reports
// about every 10 ms, so a finger it has been quiet about for several reads has gone.
constexpr int touchQuietReads = 4;
constexpr uint32_t touchQuietMs = 50;
uint32_t touchReportAt = 0, touchLiftsInferred = 0;
int touchQuiet = 0;
// A finger the controller loses for a moment and finds again in the same place has not lifted
// and landed. Taken as two touches, the second undid the first: it shut the menu the first had
// opened, and switched a key back. A landing this soon after the finger was last seen, and
// this near, is the same touch going on. Nobody taps twice in 60 ms.
constexpr uint32_t touchBounceMs = 60;
constexpr int touchBounceReach = 24;
int touchLastX = 0, touchLastY = 0;
uint32_t touchDownAt = 0;  // When the controller last reported the finger down.
bool touchBounce = false;  // The finger now down came back after a lift already acted on: nothing is said of it.
uint32_t touchBounces = 0, framesDropped = 0;
// The kind as a byte: the Arduino builder declares this function before the enum exists.
void queueTouch(uint8_t kind, int x, int y) {
  // A move replaces the move before it; nothing ever pushes out a landing or a lift.
  if (kind == TouchMoved && touchQueued && touchQueue[touchQueued - 1].kind == TouchMoved) touchQueued--;
  if (touchQueued < int(sizeof(touchQueue) / sizeof(touchQueue[0])))
    touchQueue[touchQueued++] = {TouchKind(kind), int16_t(x), int16_t(y), millis()};
}
void sampleTouch() {
  uint32_t now = millis();
  if (!gt || now - touchSampledAt < 8) return;  // The controller reports at about 100 Hz.
  touchSampledAt = now;
  // The status and the first point in one read, so the report is cleared straight after it.
  uint8_t r[9];
  if (!readI2c(gt, 0x814e, r, sizeof(r)) || !(r[0] & 0x80)) {
    if (touchSeenDown && ++touchQuiet >= touchQuietReads && now - touchReportAt > touchQuietMs) {
      if (!touchBounce) queueTouch(TouchLifted, 0, 0);
      touchSeenDown = touchBounce = false;
      touchLiftsInferred++;
    }
    return;
  }
  touchQuiet = 0;
  touchReportAt = now;
  uint8_t status = r[0];
  const uint8_t* p = r + 1;
  bool active = (status & 15) > 0 && (status & 15) <= 5;
  if (active) {
    int x = p[1] | (p[2] << 8), y = p[3] | (p[4] << 8);
    if (x < W && y < H) {
      if (touchSeenDown) {
        if (!touchBounce) queueTouch(TouchMoved, x, y);
      } else if (touchDownAt && now - touchDownAt < touchBounceMs && abs(x - touchLastX) < touchBounceReach &&
                 abs(y - touchLastY) < touchBounceReach) {
        touchBounces++;
        Serial.printf("PANEL TOUCH bounce %d,%d gap_ms=%lu\n", x, y, (unsigned long)(now - touchDownAt));
        if (touchQueued && touchQueue[touchQueued - 1].kind == TouchLifted) {
          touchQueued--;  // The lift has not been acted on yet: it never happened.
          queueTouch(TouchMoved, x, y);
        } else {
          touchBounce = true;
        }
      } else {
        queueTouch(TouchLanded, x, y);
      }
      touchSeenDown = true;
      touchDownAt = now ? now : 1;
      touchLastX = x;
      touchLastY = y;
    }
  } else if (!active && touchSeenDown) {
    if (!touchBounce) queueTouch(TouchLifted, 0, 0);
    touchSeenDown = touchBounce = false;
  }
  clearTouch();
}
// True when a touch is waiting that the next frame should answer: any landing, and a lift that
// does something. The frame being drawn is then dropped where it stands, so the answer is one
// frame away and not two.
bool touchUrgent() {
  for (int i = 0; i < touchQueued; i++)
    if (touchQueue[i].kind == TouchLanded || (touchQueue[i].kind == TouchLifted && liftActs())) return true;
  return false;
}
void pollTouch(uint32_t now) {
  touchSampledAt = 0;  // Always read once a frame.
  sampleTouch();
  // Each touch on the USB port, for the bench: where it landed, how long it stayed, how far it went.
  static uint32_t landedAt = 0;
  static int landedX = 0, landedY = 0;
  for (int i = 0; i < touchQueued; i++) {
    const TouchEvent& e = touchQueue[i];
    if (e.kind == TouchLanded) {
      landedAt = e.at;
      landedX = e.x;
      landedY = e.y;
      Serial.printf("PANEL TOUCH down %d,%d page=%d menu=%d\n", e.x, e.y, page, menu.open);
    } else if (e.kind == TouchLifted) {
      Serial.printf("PANEL TOUCH up held_ms=%lu moved=%d,%d page=%d menu=%d\n", (unsigned long)(e.at - landedAt), touch.x - landedX,
                    touch.y - landedY, page, menu.open);
    }
    if (e.kind == TouchLifted) {
      if (touch.down) touchUp();
    } else if (e.kind == TouchLanded && touch.down) {
      // The lift before it never reached the queue: end that touch quietly, then start this one.
      touch.dragging = false;
      directorDrag = NoDrag;
      mapDrag = NoMapDrag;
      touchUp();
      touchDown(e.x, e.y, now);
    } else if (touch.down)
      touchMove(e.x, e.y);
    else
      touchDown(e.x, e.y, now);
  }
  touchQueued = 0;
  touchHeld(now);
}
// USB 'i': the devices that answer on the cabin I2C bus, and the barometer's identity registers.
void printI2cScan() {
  Serial.print("PANEL I2C responders:");
  for (uint8_t addr = 8; addr < 120; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) Serial.printf(" %02x", addr);
  }
  Serial.println();
  for (uint8_t addr : {0x46, 0x47}) {
    Wire.beginTransmission(addr);
    Wire.write(1);
    if (!Wire.endTransmission(false) && Wire.requestFrom(addr, (uint8_t)1) == 1) {
      Serial.printf("PANEL barometer at %02x CHIP_ID=%02x\n", addr, Wire.read());
      Serial.print("PANEL BMP registers");
      for (uint8_t reg : {0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x28, 0x36, 0x37, 0x38}) {
        Wire.beginTransmission(addr);
        Wire.write(reg);
        if (!Wire.endTransmission(false) && Wire.requestFrom(addr, (uint8_t)1) == 1)
          Serial.printf(" %02x=%02x", reg, Wire.read());
      }
      Serial.println();
    }
  }
}
// USB '!': the frame on screen. Each row is a count, then that many (run length, colour)
// pairs. A count of zero means the row follows as 800 plain pixels, which is shorter for
// the dithered horizon. All values are little-endian 16-bit.
void sendFrame() {
  terraincard::quiet = true;
  Serial.printf("PANEL ROWS565LE %d %d\n", W, H);
  static uint16_t runs[W + 1];
  const uint16_t* pixels = shownFrame();
  for (int y = 0; y < H; y++, pixels += W) {
    int pairs = 0;
    for (int x = 0; x < W && pairs < W / 2;) {
      int start = x++;
      while (x < W && pixels[x] == pixels[start]) x++;
      runs[1 + 2 * pairs] = uint16_t(x - start);
      runs[2 + 2 * pairs] = pixels[start];
      pairs++;
      if (x < W && pairs == W / 2) pairs = W;  // Too many runs: send the row plain.
    }
    if (pairs == W) {
      runs[0] = 0;
      Serial.write((const uint8_t*)runs, sizeof(uint16_t));
      Serial.write((const uint8_t*)pixels, W * sizeof(uint16_t));
    } else {
      runs[0] = uint16_t(pairs);
      Serial.write((const uint8_t*)runs, (1 + 2 * pairs) * sizeof(uint16_t));
    }
  }
  Serial.println();
  Serial.flush();
  terraincard::quiet = false;
}
// USB 'b': which firmware this is, then when each source first delivered, in milliseconds since power-on.
uint32_t setupDoneAt = 0;
void printBootTimeline() {
  static const char* const names[MilestoneCount] = {"first_frame", "attitude", "cabin_static", "pod_link", "airspeed",
                                                    "laser",       "pod_static", "gps_talking", "gps_fix"};
  logBuild();
  char line[360];
  int n = snprintf(line, sizeof(line), "PANEL BOOT setup_done=%lu", (unsigned long)setupDoneAt);
  for (int i = 0; i < MilestoneCount && n < int(sizeof(line)); i++) {
    if (milestones[i])
      n += snprintf(line + n, sizeof(line) - n, " %s=%lu", names[i], (unsigned long)milestones[i]);
    else
      n += snprintf(line + n, sizeof(line) - n, " %s=-", names[i]);
  }
  auto pod = readPodStatus();
  if (n < int(sizeof(line)))
    snprintf(line + n, sizeof(line) - n, " checks_settled=%lu radio_ready=%lu pod_associated=%lu pod_first_reply=%lu pod_attempts=%lu",
             (unsigned long)bootReadyAt, (unsigned long)pod.radioReadyAt, (unsigned long)pod.associatedAt,
             (unsigned long)pod.firstReplyAt, (unsigned long)pod.attempts);
  logNote("%s", line);
  ImuStart imu = readImuStart();
  logNote("PANEL IMU start heard=%lu opened=%lu announced=%lu reports=%lu accel=%lu gyro=%lu pose=%lu "
                "sessions=%lu wakes=%lu bytes=%lu frames=%lu rejected=%lu",
                (unsigned long)imu.heardAt, (unsigned long)imu.openedAt, (unsigned long)imu.announcedAt,
                (unsigned long)imu.reportsAt, (unsigned long)imu.accelAt, (unsigned long)imu.gyroAt,
                (unsigned long)imu.poseAt, (unsigned long)imu.sessions, (unsigned long)imu.wakes,
                (unsigned long)imu.bytes, (unsigned long)imu.frames, (unsigned long)imu.rejected);
  logNote("PANEL IMU link overflows=%lu ring_full=%lu line_errors=%lu own_resets=%lu last_reset=\"%s\"", (unsigned long)imu.overflows,
          (unsigned long)imu.ringFull, (unsigned long)imu.lineErrors, (unsigned long)imu.ownResets, imuResetName(imu.resetCause));
}
// The speakers. The amplifiers are switched through the board controller at 0x2F
// (register 0x1A: 0 on, 1 off), on when there is something to play and off 2 s after.
AlertVoice alertVoice;
bool soundReady = false, amplifiersOn = false;
uint32_t soundQuietSince = 0;
bool switchAmplifiers(bool on) {
  Wire.beginTransmission(0x2f);
  Wire.write(0x1a);
  Wire.write(on ? 0 : 1);
  return Wire.endTransmission() == 0;
}
// The battery block from the same controller every 2 s while Settings, Systems is open (BoardPower.h),
// one register a read as Elecrow's driver does. A change of state goes to the log.
void serviceBattery(uint32_t now) {
  static uint32_t polledAt = 0;
  static BoardPower::State noted = BoardPower::NoReading;
  if (polledAt && now - polledAt < BoardPower::pollMs) return;
  polledAt = now ? now : 1;
  uint8_t block[BoardPower::blockBytes];
  batteryBusy = true;
  for (uint8_t i = 0; i < BoardPower::blockBytes; i++) {
    Wire.beginTransmission(BoardPower::address);
    Wire.write(i);
    if (Wire.endTransmission(false) || Wire.requestFrom(BoardPower::address, uint8_t(1)) != 1) {
      batteryBusy = false;
      return;
    }
    block[i] = Wire.read();
  }
  batteryBusy = false;
  boardPower.take(block, now);
  BoardPower::State s = boardPower.state(now);
  if (s != noted) {
    logNote("PANEL BATTERY %s cell_mv=%u pct=%u", BoardPower::name(s), boardPower.cellMv, boardPower.percent);
    noted = s;
  }
}
void printBattery() {
  const BoardPower& b = boardPower;
  Serial.printf("PANEL BATTERY state=%s cell_mv=%u pin_mv=%u pct=%u charger=%u led=%u order=%s age_ms=%ld raw=",
                BoardPower::name(b.state(millis())), b.cellMv, b.pinMv, b.percent, b.charger, b.led,
                b.bigEndian ? "MSB" : "LSB", b.at ? long(millis() - b.at) : -1L);
  for (uint8_t v : b.raw) Serial.printf("%02x", v);
  Serial.println();
}
void serviceSound(uint32_t now) {
  if (!soundReady) return;
  bool interrupt;
  const char* phrase = alertVoice.update(alerts.text, alerts.level, soundPlaying(), now, interrupt, alerts.easing, alerts.carried);
  unsigned level = spokenLevel(soundLevel, alerts.level, phrase);
  if (phrase && level) {
    setSoundGain(soundLevelGains[level]);  // A warning or an alert of the ground with the volume Off, at Low.
    phrase = alerts.spoken(phrase);  // Which of a banner's phrases (PanelAlerts::spoken).
    bool said = sayPhrase(phrase, interrupt);
    if (!said) playChime();  // An alert with no recorded phrase still makes a sound.
    logNote("PANEL SOUND say=\"%s\" %s%s", phrase, said ? "voice" : "chime", interrupt ? " cut" : "");
  }
  bool playing = soundPlaying();
  if (playing) soundQuietSince = now;
  if (playing && !amplifiersOn)
    amplifiersOn = switchAmplifiers(true);
  else if (!playing && amplifiersOn && now - soundQuietSince >= 2000)
    amplifiersOn = !switchAmplifiers(false);
}
uint32_t usbHoldUntil = 0;  // A finger put down by USB 'H' lifts at this time.
// USB bench commands. Lower case reports, upper case and digits drive the screens.
void serviceUsb(uint32_t now) {
  if (usbHoldUntil && int32_t(now - usbHoldUntil) >= 0) {
    usbHoldUntil = 0;
    touchUp();
  }
  if (cardupload::active && !cardupload::overUsb) return cardupload::service(now);  // A file coming in takes the link.
  blackboxcard::usb::serviceStream();
  blackboxcard::usb::serviceSend();
  if (blackboxcard::usb::hostSpokeOnFastLink()) return;  // Not a command: see there.
  int command = Serial.available() ? Serial.read() : -1;
  // T<x>,<y> and a newline taps the screen at that point, through the same path as a finger.
  // H<x>,<y>,<ms> holds it there for that long, to exercise the keys that repeat.
  static char line[24];
  static int used = -1;
  static char kind = 0;
  // U<path> <size> <crc> <baud>: a file onto the card, see CardUpload.h.
  if (used < 0 && command == 'U') return cardupload::start(Serial, false);
  // The blackbox (BlackboxCard.h): R stream, Y send a session's file. Both read the rest of the line.
  if (used < 0 && command == 'R') return blackboxcard::usb::toggleStream();
  if (used < 0 && command == 'Y') return blackboxcard::usb::startSend();
  // X<ms>: a hole in the pod's replies that long, for the instruments (instrumentPodStatus).
  if (used < 0 && command == 'X') {
    char text[16];
    Serial.setTimeout(300);
    text[Serial.readBytesUntil('\n', text, sizeof(text) - 1)] = 0;
    long ms = atol(text);
    if (ms < 1 || ms > 60000) {
      Serial.printf("PANEL POD hole? X<milliseconds>, 1 to 60000\n");
      return;
    }
    podHoleUntil = (millis() + ms) ? millis() + ms : 1;
    logNote("PANEL POD hole %ld ms (bench)", ms);
    return;
  }
  // O<latitude>,<longitude>,<feet>,<true heading>: the simulator flying from there, 650 ft above its
  // flat ground, to see the synthetic vision over any terrain on the card.
  if (used < 0 && command == 'O') {
    char text[64];
    Serial.setTimeout(300);
    text[Serial.readBytesUntil('\n', text, sizeof(text) - 1)] = 0;
    double latitude, longitude;
    float feet, heading;
    if (sscanf(text, "%lf,%lf,%f,%f", &latitude, &longitude, &feet, &heading) != 4 || fabs(latitude) > 85 ||
        fabs(longitude) > 180) {
      Serial.printf("PANEL SIM origin? O<latitude>,<longitude>,<feet>,<heading>\n");
      return;
    }
    act(UseSim, 0);
    act(LowReset, 0);
    simLatitude = latitude;
    simLongitude = longitude;
    // The altitude asked for, over the terrain there once it is read: until then, 650 ft over.
    flight.ground = (feet - 650) * flight.foot;
    flight.altitude = feet * flight.foot;
    flight.height = 650 * flight.foot;
    flight.groundPending = false;
    settleSim(true);
    flight.heading = fmodf(heading + 360, 360);
    logNote("PANEL SIM origin %.5f,%.5f %.0f ft %.0f", latitude, longitude, feet, flight.heading);
    return;
  }
  if (used < 0 && (command == 'T' || command == 'H')) {
    used = 0;
    kind = char(command);
    return;
  }
  if (used >= 0 && command >= 0) {
    if (command == '\n') {
      line[used] = 0;
      int x, y, ms = 0;
      char trailing;
      int fields = sscanf(line, "%d,%d,%d%c", &x, &y, &ms, &trailing);
      if (fields == (kind == 'H' ? 3 : 2) && x >= 0 && x < W && y >= 0 && y < H && ms >= 0 && ms <= 20000) {
        if (touch.down) touchUp();
        touchDown(x, y, now);
        if (kind == 'H' && ms)
          usbHoldUntil = (now + ms) ? now + ms : 1;
        else
          touchUp();
      }
      used = -1;
    } else if (command != '\r') {
      if (used < int(sizeof(line)) - 1)
        line[used++] = char(command);
      else
        used = -1;
    }
    return;
  }
  switch (command) {
    case 'a': printAttitudeComparison(); break;
    case 'n':
      Serial.printf(
          "PANEL GPS baud=%lu rx_bytes=%lu pvt_epochs=%lu status=%s sv=%u GS_kt=%.2f course_T=%.1f\n",
          (unsigned long)gps.baud, (unsigned long)gps.bytes, (unsigned long)gps.packets, gps.status(),
          gps.satellites, gps.hasFix() ? gps.knots : NAN, gps.hasTrack() ? gps.track : NAN);
      Serial.printf("PANEL GPS ubx_frames=%lu nmea=%lu acks=%lu naks=%lu bad_sums=%lu\n", (unsigned long)gps.frames,
                    (unsigned long)gps.sentences, (unsigned long)gps.acks, (unsigned long)gps.naks,
                    (unsigned long)gps.badSums);
      Serial.printf("PANEL GPS receiver_tx_bytes=%lu tx_peak_pct=%u tx_dropped=%lu comms_age_ms=%ld\n",
                    (unsigned long)gps.txBytes, gps.txPeak, (unsigned long)gps.txDropped,
                    gps.commsAt ? long(millis() - gps.commsAt) : -1L);
      Serial.printf("PANEL GPS receiver_sw=%s\n", gps.software[0] ? gps.software : "awaiting reply");
      Serial.printf("PANEL GPS hacc_m=%.1f pdop=%.2f sbas=%d waas_integrity=%d osnma=%d in_view=%u dual_used=%u sky_age_ms=%ld\n",
                    gps.horizontalAccuracyM, gps.pdop, gps.corrected, gps.wantIntegrity, gps.authenticated, gps.inView(), gps.dualUsed(),
                    gps.skyAt ? long(millis() - gps.skyAt) : -1L);
      Serial.printf("PANEL GPS monitor_set=%d sent=%d\n", gps.monitorSet, gps.monitorSent);
      Serial.printf("PANEL GPS jamming=%u spoofing=%u security_age_ms=%ld\n", gps.jamming, gps.spoofing,
                    gps.securityAt ? long(millis() - gps.securityAt) : -1L);
      // What the receiver has been told as the flight goes (ReceiverPlan, UbxPvt.h).
      Serial.printf("PANEL GPS waas_applied=%d driving_model=%d aided_ms_ago=%ld\n", gps.integrityOn, gps.driving,
                    gps.aidedAt ? long(millis() - gps.aidedAt) : -1L);
      {
        const char* sources[] = {"NONE", "GPS", "LAST", "DR"};
        const PositionKeeper& k = positionKeeper;
        Serial.printf("PANEL POS source=%s lat=%.6f lon=%.6f unc_nm=%.3f flying=%d minutes=%.1f wind=%.0f/%.0f\n",
                      sources[int(k.source)], k.latitude, k.longitude, k.uncertaintyNm, k.flying, k.minutes(millis()),
                      k.windFrom(), k.windKt());
      }
      break;
    case 'g': {
      auto p = readPodStatus();
      const auto& r = p.reply;
      Serial.printf("PANEL AGL seq=%lu period_ms=%u probe_ms=%u", (unsigned long)r.shotSequence, r.periodMs,
                    r.probeMs);
      Serial.printf(" rtt_ms=%lu sync=%d age_ms=%ld", (unsigned long)p.rttMs, p.synchronized,
                    (long)int32_t(millis() - p.shotAt));
      Serial.printf(" raw_m=%.1f ft=%.2f", p.has(PodLink::Range) ? r.rangeDm * .1 : NAN, laserHeight.feet);
      Serial.printf(" tilt=%d star=%d closer=%d\n", laserHeight.tiltLimited, laserHeight.marked,
                    laserHeight.closer);
      break;
    }
    case 'p':
      printPodStatus();
      printPhoneStatus();
      break;
    case 'v': printBattery(); break;  // The panel's own battery (BoardPower.h).
    case 'i': printI2cScan(); break;
    case 'b': printBootTimeline(); break;
    case 'l': blackboxcard::usb::printStatus(); break;
    case 'K': blackbox::mark(); break;
    case 'j': {  // jbench and a letter: a fault made on purpose, to see what the panel does of it (TickWatch.h).
      // A whole word, as some of them restart the panel and noise on the line has been taken for a letter
      // before; and never in the air or moving.
      char word[6] = {};
      Serial.setTimeout(300);
      if (Serial.readBytes(word, 6) != 6 || memcmp(word, "bench", 5)) break;
      if (airGroundState.state == AirGround::Airborne || (gps.hasFix() && gps.knots >= 2)) {
        Serial.println("PANEL TICK refused: airborne or moving");
        break;
      }
      tickwatch::breakTick(word[5]);
      break;
    }
    case 'w': {  // Each Wi-Fi event and join attempt as a PANEL WIFI line, until sent again.
      static bool tracing = false;
      tracePodRadio(tracing = !tracing);
      Serial.printf("PANEL WIFI trace %s\n", tracing ? "on" : "off");
      break;
    }
    // Screens, for bench captures: the flight display, the settings groups, the simulator's page, direct-to,
    // the altimeter editor, live sensors or simulator, and a replay of the start-up checks.
    case 'F': page = Instrument; break;
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
      page = Settings;
      act(SelectTab, command - '1');
      break;
    case '7': act(OpenSimulator, 0); break;  // The simulator's page, where its settings group was.
    case '8':
      page = Settings;
      act(SelectTab, PhoneTab);
      break;
    case '9':
      page = Settings;
      act(SelectTab, StorageTab);
      break;
    case '0':
      page = Settings;
      act(SelectTab, NavDataTab);
      break;
    case 'D': act(OpenDirect, 0); break;
    case 'X':  // The picture a pixel to the left on the glass; 'x' to the right (Settings, Flight).
    case 'x':
      act(PictureNudge, command == 'x');
      Serial.printf("PANEL PICTURE lead=%d\n", pictureLead);
      break;
    case 'A':
      page = Instrument;
      act(OpenBaro, 0);
      break;
    case 'L': act(UseLive, 0); break;
    case 'M': act(UseSim, 0); break;
    case 'B':
      page = Instrument;
      if (!live) sourceChanged();
      live = true;
      startBoot(now);
      break;
    case 'P': act(OpenPlan, 0); break;
    case 'N': act(OpenMap, 0); break;  // The moving map.
    case 'u': usbdisk::start(); break;  // The panel's own USB port, for an upload over it (UsbDisk.h).
    case 'Q': {  // Internal memory: what is free, the largest block, and the least there has been.
      multi_heap_info_t dma, internal;
      heap_caps_get_info(&dma, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
      heap_caps_get_info(&internal, MALLOC_CAP_INTERNAL);
      Serial.printf("PANEL HEAP dma_free=%u dma_largest=%u dma_least=%u dma_used=%u dma_blocks=%u/%u internal_free=%u psram_free=%u\n",
                    unsigned(dma.total_free_bytes), unsigned(dma.largest_free_block), unsigned(dma.minimum_free_bytes),
                    unsigned(dma.total_allocated_bytes), unsigned(dma.free_blocks), unsigned(dma.total_blocks),
                    unsigned(internal.total_free_bytes), unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
      // Cache misses a frame since the last Q, core 0 then core 1: each core's instruction and data
      // caches, then the shared second level, whose misses are reads of the flash or the PSRAM.
      static uint32_t was[8], framesWas;
      uint32_t is[8] = {CACHE.l1_ibus0_acs_miss_cnt.val, CACHE.l1_ibus1_acs_miss_cnt.val, CACHE.l1_dbus0_acs_miss_cnt.val,
                        CACHE.l1_dbus1_acs_miss_cnt.val, CACHE.l2_ibus0_acs_miss_cnt.val, CACHE.l2_ibus1_acs_miss_cnt.val,
                        CACHE.l2_dbus0_acs_miss_cnt.val, CACHE.l2_dbus1_acs_miss_cnt.val};
      uint32_t n = frames - framesWas ? frames - framesWas : 1;
      Serial.printf("PANEL CACHE frames=%u l1i_miss=%u,%u l1d_miss=%u,%u l2i_miss=%u,%u l2d_miss=%u,%u a frame\n", unsigned(n),
                    unsigned((is[0] - was[0]) / n), unsigned((is[1] - was[1]) / n), unsigned((is[2] - was[2]) / n),
                    unsigned((is[3] - was[3]) / n), unsigned((is[4] - was[4]) / n), unsigned((is[5] - was[5]) / n),
                    unsigned((is[6] - was[6]) / n), unsigned((is[7] - was[7]) / n));
      memcpy(was, is, sizeof(was));
      framesWas = frames;
      break;
    }
    case 'S':  // The Settings test phrase, at the set volume.
      Serial.printf("PANEL SOUND test ready=%d level=%s said=%d\n", soundReady, soundLevelNames[soundLevel],
                    soundReady && soundLevel && sayPhrase("AUDIO CHECK", true));
      break;
    case '?':
      if (!frames) break;
      Serial.println("PANEL RGB565LE 200 120");
      {
        const uint16_t* pixels = shownFrame();
        for (int y = 0; y < H; y += 4, pixels += 4 * W) {
          uint16_t row[200];
          for (int x = 0; x < W; x += 4) row[x / 4] = pixels[x];
          Serial.write((const uint8_t*)row, sizeof(row));
        }
      }
      Serial.println();
      previousTime = millis();
      break;
    case '!':
      if (!frames) break;
      sendFrame();
      previousTime = millis();
      break;
    default: break;
  }
}
// Start-up is ordered by what takes longest to answer. The attitude sensor and the pod radio
// each start in their own task and need seconds, so they go first; the display is up a few
// hundred milliseconds later and draws from then on while they finish.
void IRAM_ATTR tickBeat0() { loopWhere.tickMs[0] = uint32_t(esp_timer_get_time() / 1000); }
void IRAM_ATTR tickBeat1() { loopWhere.tickMs[1] = uint32_t(esp_timer_get_time() / 1000); }
bool IRAM_ATTR idleBeat0() { return loopWhere.idleMs[0] = uint32_t(esp_timer_get_time() / 1000), true; }
bool IRAM_ATTR idleBeat1() { return loopWhere.idleMs[1] = uint32_t(esp_timer_get_time() / 1000), true; }
void setup() {
  // Internal memory is the scarce one: the two band buffers take 192 KB of its 440, the display
  // driver and the task stacks most of the rest, and the card needs what is left for every
  // sector it moves. The core keeps plain allocations under 4 KB in it; from here on only those
  // under half a kilobyte stay, and the rest go to PSRAM, which has megabytes spare.
  heap_caps_malloc_extmem_enable(512);
  // Count the caches' misses for the Q report: the frame's time follows them (docs/guides/diagnostics.md).
  CACHE.l1_cache_acs_cnt_ctrl.val |= 0x33;
  CACHE.l2_cache_acs_cnt_ctrl.val |= 0x3300;
  // The glide and airspace state, made before PSRAM joined the heap: into it now (Psram.h).
  psram::rehome(glide::sweep);
  psram::rehome(glide::panel);
  psram::rehome(glide::results, 3);
  glide::result = &glide::results[glide::resultFront];
  psram::rehome(glideLayer);
  psram::rehome(airMap);
  psram::rehome(tunnelNow);
  psram::rehome(tunnelOld);
  psram::rehome(tunnelPicture);
  // Room for the three-second status lines, so printing them never holds up a frame.
  Serial.setTxBufferSize(2048);
  Serial.setRxBufferSize(4096);  // A block of a file for the card between loop passes (CardUpload.h).
  Serial.begin(115200);
  consolelines::begin();  // The chip's own lines go through the serial driver from here, never past it.
  blackboxcard::begin();  // First: everything after this is recorded.
  tickwatch::sayBefore(blackbox::boot.previousEnd == blackbox::PowerOff);
  navinstall::boot();  // The nav data installed from the card, before anything reads the nav data.
  loadPanelSettings();
  applyCabinMount(mount);
  beginCabinSensors();
  hearPhoneRadio();  // Before the pod's radio starts: no handler is added while they are called.
  beginPodRadio();
  // The phone link after the two that take seconds are on their way. Its pairing is read from the
  // settings, or made on the first start; its radio waits for the pod's station to bring the radio up.
  phonelink::freeKb = [] { return uint16_t(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024); };
  // With no memory for the link there is nothing a phone could be told: its network stays off.
  phonelink::ground::describe = phoneStore;
  phonelink::ground::read = terraincard::readForPhone;
  phonelink::ground::displayWaiting = terraincard::displayWaiting;
  phonelink::packs::tableSource = phoneTable;
  terraincard::phoneWork = [](uint32_t now, bool quiet) { return int(phonelink::ground::work(now, quiet)); };
  if (phonelink::begin()) beginPhoneRadio();
  else Serial.println("PANEL PHONE no memory for the phone link: its network stays off");
  beginCabinGps();
  initPanel();
  switchAmplifiers(false);
  setSoundGain(soundLevelGains[soundLevel]);
  soundReady = beginSound();
  logNote("PANEL SOUND ready=%d level=%s", soundReady, soundLevelNames[soundLevel]);
  terraincard::begin();  // Mounts the SD card once the pod radio is up, then serves terrain.
  blackboxcard::startWriter();  // Waits for that mount, then writes this session's file.
  fitSimulator();
  flight.reset(650);
  buildHorizonLut();
  // The other core's clock for the crash report (LoopWhere, PanelState.h): the timer task runs there.
  static esp_timer_handle_t beat;
  const esp_timer_create_args_t beatArgs = {[](void*) { loopWhere.otherCoreMs = millis(); }, nullptr, ESP_TIMER_TASK, "core_beat", true};
  if (esp_timer_create(&beatArgs, &beat) == ESP_OK) esp_timer_start_periodic(beat, 50000);
  // Each core's tick and idle, for the same report. In internal memory and RTC memory only: the tick runs
  // while the flash is being written.
  esp_register_freertos_tick_hook_for_cpu(tickBeat0, 0);
  esp_register_freertos_tick_hook_for_cpu(tickBeat1, 1);
  esp_register_freertos_idle_hook_for_cpu(idleBeat0, 0);
  esp_register_freertos_idle_hook_for_cpu(idleBeat1, 1);
  tickwatch::begin(loopWhere.tickMs);  // And the tick kept going: TickWatch.h.
  previousTime = millis();
  startBoot(previousTime);
  setupDoneAt = previousTime;
}
void loop() {
  // The cabin's sensors are read in either mode: the simulator still steers by the panel's tilt. What
  // the receiver is asked for follows the panel (ReceiverPlan, UbxPvt.h): driving, flying for real, and
  // where it last was.
  cabinGps.driving = drivingMode;
  cabinGps.airborne = live && airGroundState.state == AirGround::Airborne;
  cabinGps.aidKnown = lastFix.known;
  cabinGps.aidLatitude = lastFix.latitude;
  cabinGps.aidLongitude = lastFix.longitude;
  loopAt(StepReadGps);
  pollCabinGps(cabinGps);
  hand = readCabinImu();
  cabinPressure = pollCabinPressure();
  light = pollCabinLight();
  uint32_t now = millis();
  passNow = now ? now : 1;
  loopAt(StepTouch);
  pollTouch(now);
  serviceControls(now);
  loopAt(StepPhone);
  phonelink::service(now);  // The app's commands, done as the keys would do them.
  float dt = fminf(.15f, (now - previousTime) * .001f);
  previousTime = now;
  loopAt(StepSimulator);
  if (!live && !paused) {
    fitSimulator();
    feedSimGround(now, dt);
    while (dt > .02f) {
      flight.step(.02f);
      dt -= .02f;
    }
    flight.step(dt);
  }
  // The instruments read the cabin's sensors, or the simulator's, through the same processing.
  loopAt(StepReadings);
  takeReadings(now);
  loopAt(StepGesture);
  observeGesture();
  static uint32_t lastCsv = 0;
  if (csv && now - lastCsv >= 200) {
    lastCsv = now;
    Serial.printf("CSV,%u", now);
    const float* vectors[] = {cabin.accel, cabin.gyro, cabin.field};
    uint32_t times[] = {cabin.accelAt, cabin.gyroAt, cabin.fieldAt};
    for (int i = 0; i < 3; i++)
      for (int k = 0; k < 3; k++) Serial.printf(",%.3f", freshSample(times[i], 550) ? vectors[i][k] : NAN);
    Serial.printf(",%.2f,%.0f\n", freshSample(pressure.at, 1200) ? pressure.hPa : NAN,
                  freshSample(light.at, 1000) ? float(light.counts) : NAN);
  }
  if (now - lastDraw >= frameIntervalMs && backBufferAge() >= (banded ? 1u : 2u)) {
    lastDraw = now;
    uint32_t started = micros();
    uint16_t* target = frameBuffers[backBuffer()];
    loopWhere.frame = frames;
    loopAt(StepPrepare);
    prepareFrame(now);
    loopAt(StepRecord);
    blackbox::recordFrame(now);
    loopAt(StepCapture);
    phonelink::capture(now);  // What this frame shows, for the phone. Nothing while no phone listens.
    uint32_t stepMicros = micros() - started;
    stepTotalMicros += stepMicros;
    if (stepMicros > stepWorstMicros) stepWorstMicros = stepMicros;
    loopAt(StepDraw);
    if (drawFrame(target)) {
      drawMicros = micros() - started;
      drawTotalMicros += drawMicros;
      drawCount++;
      if (drawMicros > drawWorstMicros) drawWorstMicros = drawMicros;
      loopAt(StepPresent);
      presentFrame(target);
      frames++;
      if (!milestones[FirstFrame]) milestones[FirstFrame] = millis();
    } else {
      // Dropped for a touch: the frame that answers it starts with the next pass.
      lastDraw = now - frameIntervalMs;
      framesDropped++;
    }
  }
  loopAt(StepBacklight);
  raiseBacklight(now);
  loopAt(StepSound);
  serviceSound(now);
  loopAt(StepBattery);
  // The battery only while its page is open. Read every 2 s all the time, the board controller (which also
  // runs the backlight) went with the screen flashing dark and slipping sideways every few seconds, nearly
  // all the time while the card was busy; with the reads stopped, none were seen (10 December 2026).
  if (page == Settings && tab == SystemsTab) serviceBattery(now);
  loopAt(StepBootLine);
  // One line when start-up is over: what arrived when.
  static bool bootReported = false;
  if (!booting && !bootReported) {
    bootReported = true;
    printBootTimeline();
  }
  loopAt(StepUsb);
  consolelines::service();
  serviceUsb(now);
  loopAt(StepUsbDisk);
  usbdisk::service(now);
  loopAt(StepCardTick);
  static uint32_t trailTime;
  if (now - trailTime >= 1000) {
    trailTime = now;
    blackboxcard::tick(now);
  }
  blackboxcard::holdLog(now);
  tickwatch::service();
  loopAt(StepUnderrunLine);
  // A line in the blackbox for the underruns, at most one a second: how many since the last, and the
  // flags and what was busy at the latest.
  static uint32_t underrunsSeen = 0, underrunLineAt = 0;
  if (underruns != underrunsSeen && now - underrunLineAt >= 1000) {
    uint32_t n = underruns, why = underrunWhy;
    underrunLineAt = now;
    logNote("PANEL UNDERRUN count=%lu new=%lu at_ms=%lld fifo=%s%s%s copying=%d card=%d battery=%d", (unsigned long)n,
            (unsigned long)(n - underrunsSeen), (long long)(underrunAt / 1000), why & (1u << 5) ? "L1" : "",
            why & (1u << 7) ? "L2" : "", why & (1u << 9) ? "L3" : "", bool(why & (1u << 16)), bool(why & (1u << 17)),
            bool(why & (1u << 18)));
    underrunsSeen = n;
  }
  loopAt(StepStatusLine);
  static uint32_t statusTime;
  if (now - statusTime >= 3000) {
    float seconds = (now - statusTime) * .001f;
    statusTime = now;
    frameRate = drawCount / seconds;
    Serial.printf("PANEL DRAW fps=%.1f mean_ms=%.1f worst_ms=%.1f step_ms=%.2f step_worst_ms=%.2f page=%d backlight=%u "
                  "copy_fallbacks=%lu dma_largest_kb=%u touch_dropped=%lu touch_bounces=%lu\n",
                  drawCount / seconds, drawCount ? drawTotalMicros * .001f / drawCount : 0.f, drawWorstMicros * .001f,
                  drawCount ? stepTotalMicros * .001f / drawCount : 0.f, stepWorstMicros * .001f, page, brightness,
                  (unsigned long)bandFallbacks,
                  unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) / 1024),
                  (unsigned long)framesDropped, (unsigned long)touchBounces);
    bandFallbacks = 0;
    if (mapTimes.frames) {
      float n = mapTimes.frames * 1000.f;
      Serial.printf("PANEL MAP prepare_ms=%.2f ground_ms=%.2f overlay_ms=%.2f profile_ms=%.2f rest_ms=%.2f picture_ms=%.0f\n",
                    mapTimes.prepare / n, mapTimes.ground / n, mapTimes.overlay / n, mapTimes.profile / n, mapTimes.rest / n,
                    terrain::mapBuildMicros / 1000.f);
      // Airspace: its share of those, a frame. The path ahead and the layout are in prepare_ms, the drawing in overlay_ms and profile_ms.
      if (airspace::store())
        Serial.printf("PANEL AIR ahead_ms=%.2f layout_ms=%.2f draw_ms=%.2f segments=%lu airspaces=%lu\n", airTimes.prepare / n,
                      airTimes.layout / n, airTimes.draw / n, (unsigned long)(airTimes.segments / mapTimes.frames),
                      (unsigned long)(airTimes.around / mapTimes.frames));
      {
        const uint32_t* q = perfParts.part;
        Serial.printf("PANEL MAPX air_ahead=%.2f grade=%.2f places=%.2f layout=%.2f air_layout=%.2f | reach=%.2f air=%.2f rings=%.2f "
                      "runways=%.2f marks=%.2f route=%.2f | lay_rwy=%.2f lay_towers=%.2f lay_places=%.2f tint=%.2f\n",
                      q[0] / n, q[1] / n, q[2] / n, q[3] / n, q[4] / n, q[5] / n, q[6] / n, q[7] / n, q[8] / n, q[9] / n, q[10] / n,
                      q[11] / n, q[12] / n, q[13] / n, q[14] / n);
      }
      airTimes = AirTimes{};
      mapTimes = MapTimes{};
    }
    if (drawCount && (page == Instrument || page == Altimeter)) {
      const uint32_t* q = perfParts.part;
      float n = drawCount * 1000.f;
      Serial.printf("PANEL PARTS sky=%.2f terrain=%.2f world=%.2f symbols=%.2f strip=%.2f tapes=%.2f shelf=%.2f extras=%.2f "
                    "bar=%.2f menu=%.2f prepare_flight=%.2f touch=%.2f wait=%.2f fill_mine=%.2f fill_wait=%.2f\n",
                    q[20] / n, q[21] / n, q[22] / n, q[23] / n, q[24] / n, q[25] / n, q[26] / n, q[27] / n, q[28] / n, q[29] / n,
                    q[30] / n, q[31] / n, q[32] / n, q[33] / n, q[34] / n);
      // Airspace: what is told worked out away from the map, and its strip drawn; and its walls in the outside view,
      // the pieces the worker last handed over, what a build of them took it and what a frame took to draw them.
      if (airspace::store()) {
        uint32_t wallBuilds = terrain::airWallBuilds ? terrain::airWallBuilds : 1;
        Serial.printf("PANEL AIR ahead_ms=%.2f draw_ms=%.2f walls=%d of=%d wall_build_ms=%.2f wall_draw_ms=%.2f\n", q[35] / n, q[36] / n,
                      terrain::airWallsShown, terrain::airWallsWanted, terrain::airWallMicros / 1000.f / wallBuilds, q[37] / n);
        terrain::airWallMicros = terrain::airWallBuilds = 0;
      }
    }
    perfParts = PerfParts{};
    blackbox::recordPerf(drawCount / seconds, drawCount ? drawTotalMicros * .001f / drawCount : 0.f, drawWorstMicros * .001f,
                         drawCount ? stepTotalMicros * .001f / drawCount : 0.f,
                         heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                         heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    {
      ImuStart link = readImuStart();
      blackbox::recordHealth(link.frames, link.rejected, link.overflows, link.ringFull, link.lineErrors, link.ownResets,
                             readPhoneRadio().stations, temperatureRead());
    }
    drawTotalMicros = drawCount = drawWorstMicros = stepTotalMicros = stepWorstMicros = 0;
    if (live)
      printSensorStatus();
    else
      Serial.printf(
          "PANEL SIM frame=%u touch=%02x presses=%u lifts_inferred=%u page=%d bank=%.1f pitch=%.1f IAS=%.1f AGL=%.0f\n", frames,
          gt, touches, unsigned(touchLiftsInferred), page, flight.bank, flight.pitch, flight.ias, flight.height / flight.foot);
  }
  loopAt(StepDelay);
  delay(2);
  loopAt(StepRest);
}
