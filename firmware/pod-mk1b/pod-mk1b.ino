// MK1-B's pod on the Olimex ESP32-S3-DevKit-LiPo: the bench firmware that brings its parts up one at a time
// (hardware/breakout-build/README.md, "Order of work", step 2). It starts the board safely, reads its own
// power, and says over the console which of MK1-B's parts answer on their bus and what they are. Then it reads the
// gyro and the compass, works out the attitude and answers the panel (PodFlight.h). The airspeed, the pressure and
// the laser are not read yet: MK1's pod (firmware/pod) still does that.
//
// Console at 115200 on the board's USB-C (the CH340X): `h` lists the commands.
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_chip_info.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <FirmwareVersion.h>
#include "PodBoard.h"
#include "PodFlight.h"
#include "PodProbes.h"

SPIClass imuSpi(FSPI), magSpi(HSPI);

// Preload the output latches before enabling the drivers. The external resistor holds U2 off in reset.
void holdSafe() {
  gpio_set_level(gpio_num_t(board::laserEnable), 0);
  pinMode(board::laserEnable, OUTPUT);
  // Leave the unpowered laser's signal wires undriven, with no internal pull resistors.
  for (int pin : {board::laserTx, board::laserRx, board::laserShot}) pinMode(pin, INPUT);
  // Each SPI part deselected before its bus starts.
  for (int pin : {board::imuCs, board::magCs}) {
    gpio_set_level(gpio_num_t(pin), 1);
    pinMode(pin, OUTPUT);
  }
}

// The board's own power: USB present and the cell, from its two sense dividers.
void printPower() {
  uint32_t usbMv = analogReadMilliVolts(board::usbSense), cellMv = analogReadMilliVolts(board::cellSense);
  Serial.printf("POD POWER usb_pin_mv=%lu cell_pin_mv=%lu cell_v=%.2f\n", (unsigned long)usbMv,
                (unsigned long)cellMv, cellMv * board::cellRatio / 1000);
}

void printChip() {
  esp_chip_info_t chip;
  esp_chip_info(&chip);
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  Serial.printf(
      "POD CHIP model=%d revision=%d.%d cores=%d psram=%lu flash_chip=%lu heap=%lu "
      "mac=%02x:%02x:%02x:%02x:%02x:%02x reset=%d\n",
      chip.model, chip.revision / 100, chip.revision % 100, chip.cores, (unsigned long)ESP.getPsramSize(),
      (unsigned long)ESP.getFlashChipSize(), (unsigned long)ESP.getFreeHeap(), mac[0], mac[1], mac[2], mac[3],
      mac[4], mac[5], int(esp_reset_reason()));
}

void scanI2c() {
  Serial.print("POD I2C found:");
  int found = 0;
  for (uint8_t address = 1; address < 0x78; address++) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02x", address), found++;
  }
  Serial.printf("%s\n", found ? "" : " nothing");
}

void printHelp() {
  Serial.println("POD commands: s chip and power, i I2C scan, p probe every part, m attitude and field, h this");
}

void setup() {
  holdSafe();
  pinMode(board::led, OUTPUT);
  digitalWrite(board::led, HIGH);  // Off.
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n# True Horizon MK1-B pod bring-up %s\n", firmware::full);
  analogSetAttenuation(ADC_11db);
  Wire.begin(board::sda, board::scl, board::i2cHz);
  imuSpi.begin(board::imuSck, board::imuMiso, board::imuMosi, board::imuCs);
  magSpi.begin(board::magSck, board::magMiso, board::magMosi, board::magCs);
  // An SPI part that is not there reads as all ones, not as noise.
  gpio_pullup_en(gpio_num_t(board::imuMiso));
  gpio_pullup_en(gpio_num_t(board::magMiso));
  printChip();
  printPower();
  scanI2c();
  probeAll(imuSpi, magSpi);
  pod::start(imuSpi, magSpi);
  printHelp();
}

void loop() {
  static uint32_t blinkAt = 0, powerAt = 0;
  uint32_t now = millis();
  // A short blink a second: the loop is running.
  digitalWrite(board::led, (now - blinkAt) < 50 ? LOW : HIGH);
  if (now - blinkAt >= 1000) blinkAt = now;
  if (now - powerAt >= 10000) {
    powerAt = now;
    printPower();
  }
  while (Serial.available()) {
    switch (Serial.read()) {
      case 's': printChip(), printPower(); break;
      case 'i': scanI2c(); break;
      case 'p':
        xSemaphoreTake(pod::buses, portMAX_DELAY);  // The attitude stops for as long as this takes.
        probeAll(imuSpi, magSpi);
        xSemaphoreGive(pod::buses);
        break;
      case 'm': pod::printMotion(); break;
      case 'h': printHelp(); break;
      default: break;
    }
  }
  delay(5);
}
