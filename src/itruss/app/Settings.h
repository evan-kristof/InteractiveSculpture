/**
 * @file Settings.h
 * @brief Keeps calibration and preferences across power cycles.
 *
 * Stored: each load cell's scale and zero, palette, brightness, LED current
 * budget and the on/off switches. The record carries a version byte and a
 * CRC-16, so a blank, foreign or half-written EEPROM is detected and ignored
 * instead of being loaded as garbage calibration.
 *
 * Bytes are only rewritten when they change (EEPROM cells wear out).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_APP_SETTINGS_H
#define ITRUSS_APP_SETTINGS_H

#include "../core/LightEngine.h"
#include "../core/Platform.h"
#include "../core/SoundEngine.h"
#include "../core/Structure.h"
#include "../drivers/LoadCellArray.h"

namespace itruss {

/** Non-volatile byte storage (EEPROM, emulated flash, a test buffer). */
class Storage {
 public:
  virtual uint8_t readByte(uint16_t address) = 0;
  virtual void writeByte(uint16_t address, uint8_t value) = 0;
  /** Flush to the medium on platforms that buffer writes (ESP32, ESP8266, RP2040). */
  virtual void commit() = 0;

 protected:
  ~Storage() {}
};

/** What gets saved. Any pointer may be null. */
struct SettingsTargets {
  Structure* structure;
  LightEngine* lights;
  SoundEngine* sound;
  LoadCellArrayBase* cells;
};

class Settings {
 public:
  /** @param baseAddress first byte to use; the record needs size() bytes from there. */
  explicit Settings(Storage& storage, uint16_t baseAddress = 0);

  /** Apply a stored record. @return false if there is none or it fails its checks. */
  bool load(const SettingsTargets& targets);
  void save(const SettingsTargets& targets);
  /** Invalidate the stored record. */
  void erase();

  /** Bytes used by a record holding `cellCount` load cells. */
  static uint16_t size(uint8_t cellCount) { return (uint16_t)(kHeaderSize + cellCount * 8u + 2u); }

  static const uint8_t kHeaderSize = 12;
  static const uint8_t kVersion = 1;

 private:
  void put(uint16_t offset, uint8_t value, uint16_t& crc);
  uint8_t get(uint16_t offset, uint16_t& crc);

  Storage& storage_;
  uint16_t base_;
};

}  // namespace itruss

#endif  // ITRUSS_APP_SETTINGS_H
