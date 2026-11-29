/**
 * @file LoadCellArray.h
 * @brief A set of HX711 load cells presented to the sculpture as a SensorArray.
 *
 * @code
 *   const uint8_t dataPins[3] = {3, 4, 5};
 *   itruss::LoadCellArray<3> cells(hal, 2, dataPins);   // one shared clock on pin 2
 *
 *   cells.begin(millis());
 *   cells.cell(0).setCalibration(27470.0f, 0);          // counts per pound
 *   cells.tareAll();
 * @endcode
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_DRIVERS_LOAD_CELL_ARRAY_H
#define ITRUSS_DRIVERS_LOAD_CELL_ARRAY_H

#include "../core/Platform.h"
#include "../core/SensorArray.h"
#include "../core/Structure.h"
#include "Hal.h"
#include "Hx711Bank.h"
#include "LoadCell.h"

namespace itruss {

class LoadCellArrayBase : public SensorArray {
 public:
  LoadCellArrayBase(Hal& hal, Hx711Channel* channels, LoadCell* cells, uint8_t count);

  /** Configure the pins. @param gain 128 (default), 64 or 32. */
  void begin(uint32_t nowMs, uint8_t gain = 128);

  // SensorArray
  uint8_t count() const { return count_; }
  void poll(uint32_t nowMs);
  bool read(uint8_t index, float& force) const;
  bool overloaded() const;

  LoadCell& cell(uint8_t index) { return cells_[index]; }
  const LoadCell& cell(uint8_t index) const { return cells_[index]; }
  Hx711Bank& bank() { return bank_; }

  /** Zero every cell (non-blocking; takes `samples` conversions). */
  void tareAll(uint8_t samples = 8);
  bool taring() const { return tarePending_; }

  void setCalibrationAll(float countsPerUnit);
  void setRatedCapacityAll(float rated);
  void setSmoothingAll(float alpha);
  void setZeroTrackingAll(float window, uint16_t holdMs = 4000);

  /** Calibrate one cell against a known force and announce it (flash + beep). */
  bool calibrate(uint8_t index, float knownForce, uint32_t nowMs);

  /** Let the array announce tare / calibration through the structure's event listeners. */
  void reportTo(Structure* structure) { structure_ = structure; }

 private:
  Hx711Bank bank_;
  LoadCell* cells_;
  Structure* structure_;
  uint8_t count_;
  bool tarePending_;
};

template <uint8_t Count>
class LoadCellArray : public LoadCellArrayBase {
 public:
  /** All amplifiers share one clock pin: Count + 1 pins in total. */
  LoadCellArray(Hal& hal, uint8_t sharedClockPin, const uint8_t* dataPins)
      : LoadCellArrayBase(hal, channels_, cells_, Count) {
    for (uint8_t i = 0; i < Count; ++i) {
      channels_[i].dataPin = dataPins[i];
      channels_[i].clockPin = sharedClockPin;
    }
  }

  /** Every amplifier has its own clock pin (the wiring of the 2021 build). */
  LoadCellArray(Hal& hal, const uint8_t* clockPins, const uint8_t* dataPins)
      : LoadCellArrayBase(hal, channels_, cells_, Count) {
    for (uint8_t i = 0; i < Count; ++i) {
      channels_[i].dataPin = dataPins[i];
      channels_[i].clockPin = clockPins[i];
    }
  }

 private:
  Hx711Channel channels_[Count];
  LoadCell cells_[Count];
};

}  // namespace itruss

#endif  // ITRUSS_DRIVERS_LOAD_CELL_ARRAY_H
