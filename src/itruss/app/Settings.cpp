/**
 * @file Settings.cpp
 *
 * Record layout (little endian):
 *   0..1   magic "iT"
 *   2      version
 *   3      number of load cells
 *   4      palette id
 *   5      brightness
 *   6..7   LED current budget in mA
 *   8      flags: bit0 snap, bit1 sound, bit2 flow, bit3 attract
 *   9      creak density
 *   10..11 reserved (0)
 *   12..   per cell: float countsPerUnit, int32 zero
 *   last 2 CRC-16/CCITT of everything before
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

void Settings::erase() {
  storage_.writeByte(base_, 0xFF);
  storage_.commit();
}

void Settings::save(const SettingsTargets& targets) {
  const uint8_t cellCount = targets.cells != nullptr ? targets.cells->count() : (uint8_t)0;
  uint16_t crc = 0xFFFFu;
  uint16_t offset = 0;

  uint8_t palette = 0;
  uint8_t brightness = 255;
  uint16_t milliamps = 0;
  uint8_t flags = kFlagSnap | kFlagSound | kFlagFlow | kFlagAttract;
  uint8_t creak = 128;
  if (targets.lights != nullptr) {
    const LightConfig& config = targets.lights->config();
    palette = targets.lights->paletteId() < kPaletteCount ? targets.lights->paletteId() : (uint8_t)0;
    brightness = config.brightness;
    milliamps = config.maxMilliamps;
    if (!config.flow) flags = (uint8_t)(flags & (uint8_t)~kFlagFlow);
    if (!config.attract) flags = (uint8_t)(flags & (uint8_t)~kFlagAttract);
  }
  if (targets.structure != nullptr && !targets.structure->behavior().snapEnabled) {
    flags = (uint8_t)(flags & (uint8_t)~kFlagSnap);
  }
  if (targets.sound != nullptr) {
    if (!targets.sound->config().enabled) flags = (uint8_t)(flags & (uint8_t)~kFlagSound);
    creak = targets.sound->config().creakDensity;
  }

  put(offset++, kMagic0, crc);
  put(offset++, kMagic1, crc);
  put(offset++, kVersion, crc);
  put(offset++, cellCount, crc);
  put(offset++, palette, crc);
  put(offset++, brightness, crc);
  put(offset++, (uint8_t)(milliamps & 0xFFu), crc);
  put(offset++, (uint8_t)(milliamps >> 8), crc);
  put(offset++, flags, crc);
  put(offset++, creak, crc);
  put(offset++, 0, crc);
  put(offset++, 0, crc);

  for (uint8_t i = 0; i < cellCount; ++i) {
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
  storage_.commit();
}

bool Settings::load(const SettingsTargets& targets) {
  uint16_t crc = 0xFFFFu;
  uint16_t offset = 0;
  if (get(offset++, crc) != kMagic0) return false;
  if (get(offset++, crc) != kMagic1) return false;
  if (get(offset++, crc) != kVersion) return false;
  const uint8_t cellCount = get(offset++, crc);
  const uint8_t expected = targets.cells != nullptr ? targets.cells->count() : (uint8_t)0;
  if (cellCount != expected) return false;  // saved for a different sculpture

  // First pass: verify the checksum before touching anything.
  for (uint16_t i = offset; i < (uint16_t)(kHeaderSize + cellCount * 8u); ++i) get(i, crc);
  uint16_t unused = 0;
  const uint16_t storedOffset = (uint16_t)(kHeaderSize + cellCount * 8u);
  const uint16_t stored = (uint16_t)(get(storedOffset, unused) |
                                     (uint16_t)((uint16_t)get((uint16_t)(storedOffset + 1u), unused) << 8));
  if (stored != crc) return false;

  // Second pass: apply.
  const uint8_t palette = get(4, unused);
  const uint8_t brightness = get(5, unused);
  const uint16_t milliamps =
      (uint16_t)(get(6, unused) | (uint16_t)((uint16_t)get(7, unused) << 8));
  const uint8_t flags = get(8, unused);
  const uint8_t creak = get(9, unused);

  if (targets.lights != nullptr) {
    LightConfig& config = targets.lights->config();
    targets.lights->setPalette(palette);
    config.brightness = brightness;
    config.maxMilliamps = milliamps;
    config.flow = (flags & kFlagFlow) != 0;
    config.attract = (flags & kFlagAttract) != 0;
  }
  if (targets.structure != nullptr) {
    targets.structure->behavior().snapEnabled = (flags & kFlagSnap) != 0;
  }
  if (targets.sound != nullptr) {
    targets.sound->config().enabled = (flags & kFlagSound) != 0;
    targets.sound->config().creakDensity = creak;
  }
  for (uint8_t i = 0; i < cellCount; ++i) {
    uint8_t bytes[8];
    for (uint8_t b = 0; b < 8; ++b) bytes[b] = get((uint16_t)(kHeaderSize + i * 8u + b), unused);
    float scale;
    int32_t zero;
    memcpy(&scale, bytes, 4);
    memcpy(&zero, bytes + 4, 4);
    targets.cells->cell(i).setCalibration(scale, zero);
  }
  return true;
}

}  // namespace itruss
