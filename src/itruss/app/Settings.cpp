/**
 * @file Settings.cpp
 *
 * Record layout. Multi-byte values are stored the way the board holds them in memory; a
 * record is only ever read back by the board that wrote it.
 *   0..1   magic "iT"
 *   2      version
 *   3      number of load cells (0 = no calibration stored)
 *   4      parts held: bit0 lights (bytes 5..8 and the flow / attract flags),
 *                      bit1 sound (the sound flag and byte 10), bit2 behaviour (the snap flag)
 *   5      palette id; 0xFF = a custom palette was in use, leave the palette alone
 *   6      brightness
 *   7..8   LED current budget in mA, low byte first
 *   9      flags: bit0 snap, bit1 sound, bit2 flow, bit3 attract
 *   10     creak density
 *   11     reserved (0)
 *   12..   per cell: float countsPerUnit, int32 zero
 *   last 2 CRC-16/CCITT of everything before, low byte first
 *
 * SPDX-License-Identifier: MIT
 */
#include "Settings.h"

#include <string.h>

namespace itruss {

namespace {

const uint8_t kMagic0 = 0x69;  // 'i'
const uint8_t kMagic1 = 0x54;  // 'T'

const uint8_t kFlagSnap = 0x01;
const uint8_t kFlagSound = 0x02;
const uint8_t kFlagFlow = 0x04;
const uint8_t kFlagAttract = 0x08;

const uint8_t kPartLights = 0x01;
const uint8_t kPartSound = 0x02;
const uint8_t kPartBehavior = 0x04;

const uint8_t kPaletteUntouched = 0xFF;

uint16_t crc16(uint16_t crc, uint8_t value) {
  crc = (uint16_t)(crc ^ (uint16_t)((uint16_t)value << 8));
  for (uint8_t shift = 0; shift < 8; ++shift) {
    crc = (crc & 0x8000u) ? (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
  }
  return crc;
}

}  // namespace

Settings::Settings(Storage& storage, uint16_t baseAddress) : storage_(storage), base_(baseAddress) {}

void Settings::put(uint16_t offset, uint8_t value, uint16_t& crc) {
  const uint16_t address = (uint16_t)(base_ + offset);
  if (storage_.readByte(address) != value) storage_.writeByte(address, value);
  crc = crc16(crc, value);
}

uint8_t Settings::get(uint16_t offset, uint16_t& crc) {
  const uint8_t value = storage_.readByte((uint16_t)(base_ + offset));
  crc = crc16(crc, value);
  return value;
}

/// The fixed part of a record, byte for byte as stored (see the layout above).
struct Settings::Header {
  uint8_t raw[kHeaderSize];
  uint8_t& cellCount() { return raw[3]; }
  uint8_t& parts() { return raw[4]; }
  uint8_t& palette() { return raw[5]; }
  uint8_t& brightness() { return raw[6]; }
  uint8_t& flags() { return raw[9]; }
  uint8_t& creak() { return raw[10]; }
  uint16_t milliamps() const { return (uint16_t)(raw[7] | (uint16_t)((uint16_t)raw[8] << 8)); }
  void setMilliamps(uint16_t mA) {
    raw[7] = (uint8_t)(mA & 0xFFu);
    raw[8] = (uint8_t)(mA >> 8);
  }
};

/// Read and check the stored record. @return false if there is none or it is damaged.
bool Settings::read(Header& header) {
  uint16_t crc = 0xFFFFu;
  for (uint8_t i = 0; i < kHeaderSize; ++i) header.raw[i] = get(i, crc);
  if (header.raw[0] != kMagic0 || header.raw[1] != kMagic1 || header.raw[2] != kVersion)
    return false;
  if (header.cellCount() > kMaxCells) return false;  // damaged: do not read half the EEPROM
  const uint16_t end = (uint16_t)(kHeaderSize + header.cellCount() * 8u);
  for (uint16_t i = kHeaderSize; i < end; ++i) get(i, crc);
  uint16_t unused = 0;
  const uint16_t stored =
      (uint16_t)(get(end, unused) | (uint16_t)((uint16_t)get((uint16_t)(end + 1u), unused) << 8));
  return stored == crc;
}

bool Settings::erase() {
  storage_.writeByte(base_, 0xFF);
  if (!storage_.commit()) return false;
  Header header;
  return !read(header);
}

bool Settings::save(const SettingsTargets& targets) {
  // Start from what is stored, so that the parts this sketch does not own survive.
  Header header;
  if (!read(header)) {
    memset(header.raw, 0, sizeof(header.raw));  // no cells, no parts
    header.palette() = kPaletteUntouched;
    header.brightness() = 255;
    header.flags() = kFlagSnap | kFlagSound | kFlagFlow | kFlagAttract;
    header.creak() = 128;
  }
  header.raw[0] = kMagic0;
  header.raw[1] = kMagic1;
  header.raw[2] = kVersion;
  header.raw[11] = 0;

  uint8_t& flags = header.flags();
  if (targets.lights != nullptr) {
    const LightConfig& config = targets.lights->config();
    header.parts() = (uint8_t)(header.parts() | kPartLights);
    header.palette() = targets.lights->paletteId() < kPaletteCount ? targets.lights->paletteId()
                                                                   : kPaletteUntouched;
    header.brightness() = config.brightness;
    header.setMilliamps(config.maxMilliamps);
    flags = (uint8_t)(flags & (uint8_t)~(kFlagFlow | kFlagAttract));
    if (config.flow) flags = (uint8_t)(flags | kFlagFlow);
    if (config.attract) flags = (uint8_t)(flags | kFlagAttract);
  }
  if (targets.sound != nullptr) {
    header.parts() = (uint8_t)(header.parts() | kPartSound);
    flags = (uint8_t)(flags & (uint8_t)~kFlagSound);
    if (targets.sound->config().enabled) flags = (uint8_t)(flags | kFlagSound);
    header.creak() = targets.sound->config().creakDensity;
  }
  if (targets.structure != nullptr) {
    header.parts() = (uint8_t)(header.parts() | kPartBehavior);
    flags = (uint8_t)(flags & (uint8_t)~kFlagSnap);
    if (targets.structure->behavior().snapEnabled) flags = (uint8_t)(flags | kFlagSnap);
  }
  // Without load cells of its own a sketch leaves the stored calibration where it is.
  if (targets.cells != nullptr) {
    if (targets.cells->count() > kMaxCells) return false;
    header.cellCount() = targets.cells->count();
  }

  uint16_t crc = 0xFFFFu;
  uint16_t offset = 0;
  for (; offset < kHeaderSize; ++offset) put(offset, header.raw[offset], crc);

  for (uint8_t i = 0; i < header.cellCount(); ++i) {
    if (targets.cells == nullptr) {
      for (uint8_t b = 0; b < 8; ++b) get(offset++, crc);  // kept as stored
      continue;
    }
    const float scale = targets.cells->cell(i).countsPerUnit();
    const int32_t zero = targets.cells->cell(i).zero();
    uint8_t bytes[8];
    memcpy(bytes, &scale, 4);
    memcpy(bytes + 4, &zero, 4);
    for (uint8_t b = 0; b < 8; ++b) put(offset++, bytes[b], crc);
  }

  uint16_t unused = 0;
  const uint16_t finalCrc = crc;
  put(offset++, (uint8_t)(finalCrc & 0xFFu), unused);
  put(offset++, (uint8_t)(finalCrc >> 8), unused);
  if (!storage_.commit()) return false;

  // Believe the medium, not the intention: a board without EEPROM swallows writes.
  return read(header);
}

bool Settings::load(const SettingsTargets& targets) {
  Header header;
  if (!read(header)) return false;
  const uint8_t cellCount = header.cellCount();
  const uint8_t flags = header.flags();
  const bool hasCells = targets.cells != nullptr && cellCount != 0;
  if (hasCells && cellCount != targets.cells->count()) return false;  // another sculpture's
  bool applied = false;

  if (targets.lights != nullptr && (header.parts() & kPartLights) != 0) {
    LightConfig& config = targets.lights->config();
    if (header.palette() < kPaletteCount) targets.lights->setPalette(header.palette());
    config.brightness = header.brightness();
    config.maxMilliamps = header.milliamps();
    config.flow = (flags & kFlagFlow) != 0;
    config.attract = (flags & kFlagAttract) != 0;
    applied = true;
  }
  if (targets.structure != nullptr && (header.parts() & kPartBehavior) != 0) {
    targets.structure->behavior().snapEnabled = (flags & kFlagSnap) != 0;
    applied = true;
  }
  if (targets.sound != nullptr && (header.parts() & kPartSound) != 0) {
    targets.sound->config().enabled = (flags & kFlagSound) != 0;
    targets.sound->config().creakDensity = header.creak();
    applied = true;
  }
  if (hasCells) {
    uint16_t unused = 0;
    for (uint8_t i = 0; i < cellCount; ++i) {
      uint8_t bytes[8];
      for (uint8_t b = 0; b < 8; ++b) bytes[b] = get((uint16_t)(kHeaderSize + i * 8u + b), unused);
      float scale;
      int32_t zero;
      memcpy(&scale, bytes, 4);
      memcpy(&zero, bytes + 4, 4);
      targets.cells->cell(i).setCalibration(scale, zero);
    }
    applied = true;
  }
  return applied;
}

}  // namespace itruss
