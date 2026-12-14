#pragma once
// The panel's own USB: the USB 2.0 socket beside UART0, wired to the P4's high-speed OTG PHY
// (pads 49 and 50; Elecrow's DHE04005D schematic, J16). TinyUSB runs it as one device with two
// parts:
//
// - A serial port (CDC). It takes the card uploads of CardUpload.h in 64 KB blocks, with the
//   card mounted and the panel running: tools/card-upload.ps1 -Port <that port>.
// - A removable drive (MSC) with no medium in it, so the computer shows nothing, until USB disk
//   is chosen in Settings -> Blackbox while parked. Then the card users let go of the card
//   (UsbDiskScreen.h), its file system is taken off, and the computer gets its sectors. The
//   panel shows only the USB DISK page and does not touch the card again: when the computer
//   ejects it, the cable comes out, or Cancel is pressed before the computer looked, the panel
//   restarts and mounts the card afresh.
//
// The drive's reads and writes go straight to the card, 4 KB at a time (TinyUSB's buffer).
// The SD host is shared with the pod radio, which the driver lets in between.
//
// Not from start-up. TinyUSB takes 46 KB of internal memory for as long as it runs (measured on
// the panel: 61 KB free without it, 15 KB with), and that memory is what the card's own driver
// and the band copies work in: at 15 KB the card refuses sectors and frames are copied the slow
// way. So it starts when it is asked for: by the USB disk key, or by `u` on the UART link for an
// upload over this port. It then runs until the panel restarts, which USB disk does on the way
// out anyway.
#include <USB.h>
#include <USBCDC.h>
#include <esp32-hal-tinyusb.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>

namespace usbdisk {
// ---- The drive ------------------------------------------------------------------------------------
// TinyUSB's MSC callbacks, written here rather than taken from the core's USBMSC: a drive with no
// medium must say so (sense 3A), and putting one in must tell the computer the medium changed.
volatile bool present = false, changed = false, ejected = false;
volatile uint32_t lastCommandAt = 0;
uint32_t sectors = 0;

uint16_t loadDescriptor(uint8_t* dst, uint8_t* itf) {
  uint8_t name = tinyusb_add_string_descriptor("True Horizon card");
  uint8_t ep = tinyusb_get_free_duplex_endpoint();
  TU_VERIFY(ep != 0);
  uint8_t descriptor[TUD_MSC_DESC_LEN] = {TUD_MSC_DESCRIPTOR(*itf, name, ep, uint8_t(0x80 | ep), CFG_TUD_ENDOINT_SIZE)};
  *itf += 1;
  memcpy(dst, descriptor, TUD_MSC_DESC_LEN);
  return TUD_MSC_DESC_LEN;
}
}  // namespace usbdisk

extern "C" {
void tud_msc_inquiry_cb(uint8_t, uint8_t vendor[8], uint8_t product[16], uint8_t revision[4]) {
  memcpy(vendor, "TRUEHRZN", 8);
  memcpy(product, "Panel SD card   ", 16);
  memcpy(revision, "1.0 ", 4);
}
bool tud_msc_test_unit_ready_cb(uint8_t lun) {
  using namespace usbdisk;
  lastCommandAt = millis();
  if (!present) {
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);  // Medium not present.
    return false;
  }
  if (changed) {
    changed = false;
    tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00);  // Not ready to ready: medium may have changed.
    return false;
  }
  return true;
}
void tud_msc_capacity_cb(uint8_t, uint32_t* count, uint16_t* size) {
  *count = usbdisk::present ? usbdisk::sectors : 0;
  *size = 512;
}
bool tud_msc_start_stop_cb(uint8_t, uint8_t, bool start, bool loadEject) {
  if (loadEject && !start) {
    usbdisk::present = false;
    usbdisk::ejected = true;
  }
  return true;
}
bool tud_msc_is_writable_cb(uint8_t) {
  return true;
}
int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t size) {
  using namespace usbdisk;
  lastCommandAt = millis();
  if (!present) {
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
    return -1;
  }
  if (sdmmc_read_sectors(&terraincard::card, buffer, lba + offset / 512, size / 512) != ESP_OK) {
    tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0x00);  // Unrecovered read error.
    return -1;
  }
  hostSeen = true;
  bytesRead = bytesRead + size;
  return int32_t(size);
}
int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t size) {
  using namespace usbdisk;
  lastCommandAt = millis();
  if (!present) {
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
    return -1;
  }
  if (sdmmc_write_sectors(&terraincard::card, buffer, lba + offset / 512, size / 512) != ESP_OK) {
    tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x0C, 0x00);  // Write error.
    return -1;
  }
  hostSeen = true;
  bytesWritten = bytesWritten + size;
  return int32_t(size);
}
// Everything else TinyUSB does not answer itself.
int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const command[16], void*, uint16_t) {
  usbdisk::lastCommandAt = millis();
  if (!usbdisk::present) {
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
    return -1;
  }
  switch (command[0]) {
    case SCSI_CMD_PREVENT_ALLOW_MEDIUM_REMOVAL:
    case 0x35:  // SYNCHRONIZE CACHE (10): every write is on the card before it is acknowledged.
      return 0;
    default:
      tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
      return -1;
  }
}
}

namespace usbdisk {
// ---- The serial port ---------------------------------------------------------------------------
// The core's USBCDC object supplies the interface, but is never begun: its byte-by-byte queue
// would cap the uploads. TinyUSB's FIFO is read here directly instead.
USBCDC cdcInterface(0);
class CdcLink : public Stream {
 public:
  int available() override { return int(tud_cdc_n_available(0)); }
  int read() override {
    uint8_t c;
    return tud_cdc_n_read(0, &c, 1) == 1 ? c : -1;
  }
  int peek() override { return -1; }
  size_t readBytes(char* to, size_t n) override {
    size_t got = 0;
    uint32_t start = millis();
    while (got < n && millis() - start < _timeout) {
      uint32_t k = tud_cdc_n_read(0, to + got, n - got);
      if (k) {
        got += k;
        start = millis();
      } else
        vTaskDelay(1);
    }
    return got;
  }
  size_t readBytes(uint8_t* to, size_t n) { return readBytes(reinterpret_cast<char*>(to), n); }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t n) override {
    if (!tud_cdc_n_connected(0)) return n;  // Nobody listening: dropped, never waited for.
    size_t sent = 0;
    uint32_t start = millis();
    while (sent < n && millis() - start < 500) {
      uint32_t k = tud_cdc_n_write(0, data + sent, n - sent);
      sent += k;
      if (sent < n) {
        tud_cdc_n_write_flush(0);
        vTaskDelay(1);
      }
    }
    tud_cdc_n_write_flush(0);
    return n;
  }
  void flush() override { tud_cdc_n_write_flush(0); }
};
CdcLink link;

// Takes card uploads on the native port. Below the terrain reader: its reads go first.
void linkRun(void*) {
  for (;;) {
    if (cardupload::active && cardupload::overUsb) {
      cardupload::service(millis());
      if (!link.available()) vTaskDelay(1);
      continue;
    }
    if (link.available()) {
      int c = link.read();
      if (c == 'U') cardupload::start(link, true);
      continue;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

// ---- The hand-over -------------------------------------------------------------------------------
uint32_t phaseAt = 0, unpluggedAt = 0;
void leave(const char* reason, uint32_t now) {
  present = false;
  leavingReason = reason;
  phase = Leaving;
  phaseAt = now;
  logNote("PANEL USBDISK leaving: %s, read=%llu written=%llu", reason, (unsigned long long)bytesRead,
          (unsigned long long)bytesWritten);
}
// Starts the port, the first time it is wanted.
bool started = false;
void start() {
  if (started) return;
  started = true;
  tinyusb_enable_interface(USB_INTERFACE_MSC, TUD_MSC_DESC_LEN, loadDescriptor);
  USB.manufacturerName("True Horizon");
  USB.productName("CrowPanel 5 panel");
  USB.begin();
  // Its stack in PSRAM: internal memory is what the SD host and the band copies run on, and
  // TinyUSB has just taken most of it. The task never writes flash, so it may live there.
  xTaskCreatePinnedToCoreWithCaps(linkRun, "usb_link", 4096, nullptr, 1, nullptr, 0, MALLOC_CAP_SPIRAM);
  logNote("PANEL USB started, internal free %u KB, dma largest %u B",
          unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) / 1024),
          unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)));
}
// Each loop pass.
void service(uint32_t now) {
  switch (phase) {
    case Off:
      if (!requested) return;
      requested = false;
      if (cardupload::active) {
        logNote("PANEL USBDISK refused: an upload is running");
        return;
      }
      start();
      blackboxcard::usb::abortSend();
      hostSeen = cancelled = ejected = false;
      bytesRead = bytesWritten = 0;
      closing = true;
      phase = Closing;
      phaseAt = now;
      logNote("PANEL USBDISK closing the card");
      return;
    case Closing: {
      if (!blackboxParked || !terrainParked) {
        if (now - phaseAt > 10000) leave("The card was still in use", now);
        return;
      }
      // Nothing of the panel's touches the card now. Its file system comes off, so nothing could.
      f_mount(nullptr, terraincard::drive, 0);
      esp_vfs_fat_unregister_path("/sdcard");
      cardMounted = false;
      sectors = terraincard::card.csd.capacity;
      changed = true;
      present = true;
      logNote("PANEL USBDISK serving %lu sectors after %lu ms, usb=%s", (unsigned long)sectors,
              (unsigned long)(now - phaseAt), tud_mounted() ? "connected" : "none");
      phase = Serving;
      phaseAt = lastCommandAt = now;
      return;
    }
    case Serving: {
      if (ejected) return leave("Ejected", now);
      if (cancelled && !hostSeen) return leave("Cancelled", now);
      bool connected = tud_mounted() && !tud_suspended();
      if (connected)
        unpluggedAt = 0;
      else if (!unpluggedAt)
        unpluggedAt = now;
      if (hostSeen && unpluggedAt && now - unpluggedAt >= 1000) return leave("Unplugged", now);
      return;
    }
    case Leaving:
      // A frame of the page to say so, and any transfer under way has ended (present is off).
      if (now - phaseAt >= 800) {
        Serial.flush();
        esp_restart();
      }
      return;
  }
}
}  // namespace usbdisk
