/**
 * @file Peripherals.h
 * @brief Character LCD and non-volatile storage adapters.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_ARDUINO_PERIPHERALS_H
#define ITRUSS_ARDUINO_PERIPHERALS_H

#if defined(ARDUINO)

#include <Arduino.h>

#include "../app/Settings.h"
#include "../app/StatusDisplay.h"

/*
 * Which cores ship an EEPROM library:
 *   yes: AVR, megaAVR, Renesas (Uno R4), ESP32, ESP8266, RP2040 (Earle Philhower core),
 *        STM32, Teensy
 *   no:  SAMD (Zero, MKR, Nano 33 IoT), mbed (Nano 33 BLE, the Arduino-mbed Pico core)
 * On the "no" boards settings are simply not kept across power cycles; set the calibration
 * in the sketch instead.
 */
#if !defined(ITRUSS_HAS_EEPROM)
#if defined(ARDUINO_ARCH_AVR) || defined(ARDUINO_ARCH_MEGAAVR) || defined(ARDUINO_ARCH_RENESAS) || \
    defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO_ARCH_ESP8266) ||                               \
    (defined(ARDUINO_ARCH_RP2040) && !defined(ARDUINO_ARCH_MBED)) ||                              \
    defined(ARDUINO_ARCH_STM32) || defined(TEENSYDUINO)
#define ITRUSS_HAS_EEPROM 1
#else
#define ITRUSS_HAS_EEPROM 0
#endif
#endif

#if ITRUSS_HAS_EEPROM
#include <EEPROM.h>
#endif

namespace itruss {

/**
 * Any HD44780-style character LCD whose class has setCursor(column, row) and write(byte):
 * LiquidCrystal, LiquidCrystal_I2C, hd44780, ...
 *
 * @code
 *   LiquidCrystal lcd(2, 3, 4, 5, 6, 7);
 *   itruss::LcdDisplay<LiquidCrystal> lcdPort(lcd);
 *   itruss::StatusDisplay status(lcdPort, 16);
 * @endcode
 */
template <typename Lcd>
class LcdDisplay : public CharDisplay {
 public:
  explicit LcdDisplay(Lcd& lcd) : lcd_(lcd) {}
  void setCursor(uint8_t column, uint8_t row) { lcd_.setCursor(column, row); }
  void writeChar(char c) { lcd_.write((uint8_t)c); }

 private:
  Lcd& lcd_;
};

#if ITRUSS_HAS_EEPROM

/** Settings storage in the board's EEPROM (or its flash emulation). */
class BoardStorage : public Storage {
 public:
  /** @param size bytes to reserve on cores that emulate EEPROM in flash */
  void begin(uint16_t size = 256) {
#if defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO_ARCH_ESP8266) || defined(ARDUINO_ARCH_RP2040)
    EEPROM.begin(size);
#else
    (void)size;
#endif
  }
  uint8_t readByte(uint16_t address) { return EEPROM.read(address); }
  void writeByte(uint16_t address, uint8_t value) { EEPROM.write(address, value); }
  void commit() {
#if defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO_ARCH_ESP8266) || defined(ARDUINO_ARCH_RP2040)
    EEPROM.commit();
#endif
  }
  static bool persistent() { return true; }
};

#else

/** Placeholder on boards without EEPROM: nothing is kept, load() reports "nothing stored". */
class BoardStorage : public Storage {
 public:
  void begin(uint16_t size = 256) { (void)size; }
  uint8_t readByte(uint16_t address) {
    (void)address;
    return 0xFF;
  }
  void writeByte(uint16_t address, uint8_t value) {
    (void)address;
    (void)value;
  }
  void commit() {}
  static bool persistent() { return false; }
};

#endif  // ITRUSS_HAS_EEPROM

}  // namespace itruss

#endif  // ARDUINO
#endif  // ITRUSS_ARDUINO_PERIPHERALS_H
