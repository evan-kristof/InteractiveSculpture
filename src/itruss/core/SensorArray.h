/**
 * @file SensorArray.h
 * @brief What the sculpture needs from "a bunch of force sensors".
 *
 * The usual implementation is LoadCellArray (HX711 amplifiers). The simulator
 * and the unit tests plug in synthetic ones.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_SENSOR_ARRAY_H
#define ITRUSS_CORE_SENSOR_ARRAY_H

#include "Platform.h"

namespace itruss {

class SensorArray {
 public:
  virtual uint8_t count() const = 0;
  /** Service the hardware. Must return quickly; called on every pass of loop(). */
  virtual void poll(uint32_t nowMs) = 0;
  /** Latest calibrated force of sensor i. @return false if the sensor is not delivering data. */
  virtual bool read(uint8_t index, float& force) const = 0;
  /** True while any sensor is close to its physical rating (hardware protection). */
  virtual bool overloaded() const = 0;

 protected:
  ~SensorArray() {}
};

}  // namespace itruss

#endif  // ITRUSS_CORE_SENSOR_ARRAY_H
