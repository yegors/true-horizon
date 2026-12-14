// Sound output for the 5-inch panel. A task of its own feeds the I2S bus in 10 ms blocks, so
// drawing never holds up a phrase. The amplifiers are switched by the sketch (serviceSound in
// panel.ino), which owns the I2C bus to the board controller.
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include "PanelSound.h"
#include <Arduino.h>
#include <math.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>
#include "VoiceClips.h"
#include "StorageReport.h"

namespace {
constexpr int bclkPin = 22, wsPin = 21, doutPin = 23;
constexpr uint32_t blockFrames = voice::rate / 100;  // 10 ms
constexpr unsigned leadBlocks = 4;   // Silence first, while the amplifiers come on.
constexpr unsigned tailBlocks = 10;  // And after, so a phrase is never cut by the amplifiers going off.

i2s_chan_handle_t tx = nullptr;
TaskHandle_t feeder = nullptr;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
int16_t ulawTable[256];
int16_t* chime = nullptr;
uint32_t chimeSamples = 0;
int16_t *capture = nullptr, *allHeld = nullptr, *tick = nullptr;
uint32_t captureSamples = 0, allHeldSamples = 0, tickSamples = 0;

// What the loop asks for, and what the task is playing. Guarded by `lock`.
struct Source {
  const uint8_t* ulaw;
  const int16_t* pcm;
  uint32_t samples;
};
Source requested{}, playing{};
uint32_t requests = 0, served = 0;
bool cut = false, busy = false;
volatile float gain = .4f;

int16_t decodeUlaw(uint8_t u) {
  u = ~u;
  int sign = u & 0x80, exponent = (u >> 4) & 7, mantissa = u & 15;
  int sample = (((mantissa << 3) + 0x84) << exponent) - 0x84;
  return int16_t(sign ? -sample : sample);
}
void renderChime() {  // Two notes a fifth apart, each struck and decaying.
  chimeSamples = voice::rate * 55 / 100;
  chime = static_cast<int16_t*>(heap_caps_malloc(chimeSamples * 2, MALLOC_CAP_SPIRAM));
  if (!chime) {
    chimeSamples = 0;
    return;
  }
  uint32_t half = voice::rate * 18 / 100;
  for (uint32_t i = 0; i < chimeSamples; i++) {
    bool second = i >= half;
    float t = float(second ? i - half : i) / voice::rate;
    float hz = second ? 1175.f : 784.f;
    float attack = fminf(1.f, t * 400);
    float env = attack * expf(-(second ? 6.f : 14.f) * t);
    float s = .75f * sinf(2 * PI * hz * t) + .2f * sinf(4 * PI * hz * t);
    chime[i] = int16_t(29000 * env * s);
  }
}
// The capture: two soft notes a fourth apart, rising, so it reads as done rather than as a warning.
// The tick: 30 ms of a high triangle, barely there.
void renderRewards() {
  captureSamples = voice::rate * 60 / 100;
  capture = static_cast<int16_t*>(heap_caps_malloc(captureSamples * 2, MALLOC_CAP_SPIRAM));
  if (!capture) captureSamples = 0;
  uint32_t half = voice::rate * 11 / 100;
  for (uint32_t i = 0; i < captureSamples; i++) {
    bool second = i >= half;
    float t = float(second ? i - half : i) / voice::rate, hz = second ? 1318.5f : 987.8f;
    float env = fminf(1.f, t * 100) * expf(-(second ? 7.f : 16.f) * t);
    capture[i] = int16_t(16000 * env * sinf(2 * PI * hz * t));
  }
  // All three held: the capture's pair, then the third of the chord above it, a little quieter and left to ring.
  allHeldSamples = voice::rate * 95 / 100;
  allHeld = static_cast<int16_t*>(heap_caps_malloc(allHeldSamples * 2, MALLOC_CAP_SPIRAM));
  if (!allHeld) allHeldSamples = 0;
  const float notes[] = {987.8f, 1318.5f, 1661.2f}, decay[] = {16, 12, 5}, level[] = {13000, 12000, 10000};
  for (uint32_t i = 0; i < allHeldSamples; i++) {
    float sum = 0;
    for (int n = 0; n < 3; n++) {
      uint32_t from = n * half;
      if (i < from) break;
      float t = float(i - from) / voice::rate;
      sum += level[n] * fminf(1.f, t * 100) * expf(-decay[n] * t) * sinf(2 * PI * notes[n] * t);
    }
    allHeld[i] = int16_t(fmaxf(-32000, fminf(32000, sum)));
  }
  tickSamples = voice::rate * 3 / 100;
  tick = static_cast<int16_t*>(heap_caps_malloc(tickSamples * 2, MALLOC_CAP_SPIRAM));
  if (!tick) tickSamples = 0;
  for (uint32_t i = 0; i < tickSamples; i++) {
    float t = float(i) / voice::rate, phase = fmodf(t * 2200, 1.f);
    float wave = phase < .5f ? 4 * phase - 1 : 3 - 4 * phase;
    tick[i] = int16_t(7000 * expf(-150 * t) * wave);
  }
}
bool request(const Source& s, bool interrupt) {
  bool taken = false;
  portENTER_CRITICAL(&lock);
  if (interrupt || !busy) {
    requested = s;
    requests++;
    cut = true;
    busy = true;
    taken = true;
  }
  portEXIT_CRITICAL(&lock);
  if (taken) xTaskNotifyGive(feeder);
  return taken;
}
void feed(void*) {
  static int16_t block[blockFrames * 2];
  uint32_t position = 0;
  unsigned lead = 0, tail = 0;
  bool active = false;
  for (;;) {
    if (!active) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    portENTER_CRITICAL(&lock);
    if (requests != served && cut) {
      playing = requested;
      served = requests;
      cut = false;
      position = 0;
      if (!active) lead = leadBlocks;
      tail = tailBlocks;
      active = true;
    }
    portEXIT_CRITICAL(&lock);
    if (!active) continue;
    float g = gain;
    for (uint32_t i = 0; i < blockFrames; i++) {
      int16_t s = 0;
      if (!lead && position < playing.samples) {
        int v = playing.ulaw ? ulawTable[playing.ulaw[position]] : playing.pcm[position];
        s = int16_t(v * g);
        position++;
      }
      block[2 * i] = block[2 * i + 1] = s;
    }
    if (lead)
      lead--;
    else if (position >= playing.samples && tail)
      tail--;
    size_t written = 0;
    i2s_channel_write(tx, block, sizeof(block), &written, portMAX_DELAY);
    if (!lead && position >= playing.samples && !tail) {
      portENTER_CRITICAL(&lock);
      if (requests == served) {  // No new request arrived while this one finished.
        busy = false;
        active = false;
      }
      portEXIT_CRITICAL(&lock);
    }
  }
}
}  // namespace

bool beginSound() {
  storage::voicePhrases = voice::count;
  storage::voiceBytes = 0;
  for (unsigned i = 0; i < voice::count; i++) storage::voiceBytes += voice::clips[i].samples;
  for (int i = 0; i < 256; i++) ulawTable[i] = decodeUlaw(uint8_t(i));
  renderChime();
  renderRewards();
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.dma_desc_num = 4;
  chan.dma_frame_num = blockFrames;
  chan.auto_clear_after_cb = true;  // Silence whenever the task has nothing to send.
  if (i2s_new_channel(&chan, &tx, nullptr) != ESP_OK) return false;
  i2s_std_config_t std = {};
  std.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(voice::rate);
  std.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  std.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  std.gpio_cfg.bclk = gpio_num_t(bclkPin);
  std.gpio_cfg.ws = gpio_num_t(wsPin);
  std.gpio_cfg.dout = gpio_num_t(doutPin);
  std.gpio_cfg.din = I2S_GPIO_UNUSED;
  if (i2s_channel_init_std_mode(tx, &std) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) {
    i2s_del_channel(tx);
    tx = nullptr;
    return false;
  }
  // Above the sketch's loop, so a busy frame never starves the speaker. A block is 10 ms of
  // table lookups.
  // Its stack in PSRAM, as for the other tasks that never write the flash.
  return xTaskCreateWithCaps(feed, "sound", 3072, nullptr, 3, &feeder, MALLOC_CAP_SPIRAM) == pdPASS;
}
bool sayPhrase(const char* text, bool interrupt) {
  const voice::Clip* clip = voice::find(text);
  if (!clip || !feeder) return false;
  return request({clip->ulaw, nullptr, clip->samples}, interrupt);
}
bool voiceClipsIntact() {
  return voice::intact();
}
// A chime draws the eye to something on the screen. It never cuts off a phrase, which is an alert being
// said: "Pull up" is heard whole. Over one it is not played: what it points to is on the screen.
void playChime() {
  if (!chime || !feeder) return;
  portENTER_CRITICAL(&lock);
  bool speaking = busy && requested.ulaw;
  portEXIT_CRITICAL(&lock);
  request({nullptr, chime, chimeSamples}, !speaking);
}
void playCapture() {
  if (capture && feeder) request({nullptr, capture, captureSamples}, false);
}
void playAllHeld() {
  if (allHeld && feeder) request({nullptr, allHeld, allHeldSamples}, false);
}
void playTick() {
  if (tick && feeder) request({nullptr, tick, tickSamples}, false);
}
bool soundPlaying() {
  portENTER_CRITICAL(&lock);
  bool b = busy;
  portEXIT_CRITICAL(&lock);
  return b;
}
void setSoundGain(float g) {
  gain = g < 0 ? 0 : g > 1 ? 1 : g;
}
