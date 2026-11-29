/**
 * @file Settings.h
 * @brief Keeps calibration and preferences across power cycles.
 *
 * Stored: each load cell's scale and zero, palette, brightness, LED current
 * budget and the on/off switches. The record carries a version byte and a
 * CRC-16, so a blank, foreign or half-written EEPROM is detected and ignored
 * instead of being loaded as garbage calibration.
 *
 * A record is made of parts (calibration, light preferences, sound
 * preferences, behaviour), and it remembers which of them it holds. A sketch
 * only ever writes the parts it owns: the Calibration example, which has no
 * LEDs, saves the calibration and leaves the light preferences of the
 * sculpture's own sketch exactly as they were. Loading applies only the
 * parts that were really saved, never defaults standing in for them.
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
  /**
   * Flush to the medium on platforms that buffer writes (ESP32, ESP8266, RP2040, STM32).
   * @return false if the medium refused the write; true otherwise, including where
   *         writes go straight to the medium.
   */
  virtual bool commit() = 0;

 protected:
  ~Storage() {}
};

/**
 * What gets saved and restored. Any pointer may be null: that part of the stored
 * record is then neither written nor applied.
 */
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

  /**
   * Apply the stored record: every part it holds for which `targets` has an object.
   * Nothing is applied if there is no record, if it fails its checks, or if it holds
   * calibration for a different number of load cells than `targets.cells` has (it was saved
   * for another sculpture).
   * @return true if anything was applied.
   */
  bool load(const SettingsTargets& targets);

  /**
   * Store the parts for which `targets` has an object; the other parts of an existing
   * record are kept as they are.
   * @return true if the medium accepted the write and the record reads back intact. False
   *         means it was not stored: the board has no non-volatile memory, or the memory is
   *         failing.
   */
  bool save(const SettingsTargets& targets);

  /**
   * Invalidate the stored record.
   * @return true if the medium took the change and no valid record is left; false on a
   *         board without non-volatile memory, or if the memory refused the write.
   */
  bool erase();

  /** Bytes used by a record holding `cellCount` load cells. */
  static uint16_t size(uint8_t cellCount) { return (uint16_t)(kHeaderSize + cellCount * 8u + 2u); }

  static const uint8_t kHeaderSize = 12;
  static const uint8_t kVersion = 2;
  /** The most load cells a record holds: size(30) is 254 bytes, inside the 256 that
   *  BoardStorage reserves by default on the boards that emulate EEPROM in flash. */
  static const uint8_t kMaxCells = 30;

 private:
  struct Header;
  void put(uint16_t offset, uint8_t value, uint16_t& crc);
  uint8_t get(uint16_t offset, uint16_t& crc);
  bool read(Header& header);

  Storage& storage_;
  uint16_t base_;
};

}  // namespace itruss

#endif  // ITRUSS_APP_SETTINGS_H
