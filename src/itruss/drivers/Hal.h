/**
 * @file Hal.h
 * @brief The few board services the drivers need, as an interface.
 *
 * Keeping the drivers behind this interface is what lets the same HX711 code
 * run on every Arduino core and against a simulated chip in the unit tests.
 * ArduinoHal (itruss/arduino/ArduinoHal.h) is the implementation for boards.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_DRIVERS_HAL_H
#define ITRUSS_DRIVERS_HAL_H

#include "../core/Platform.h"

namespace itruss {

class Hal {
 public:
  virtual void pinOutput(uint8_t pin) = 0;
  virtual void pinInput(uint8_t pin, bool pullUp) = 0;
  virtual void pinWrite(uint8_t pin, bool high) = 0;
  virtual bool pinRead(uint8_t pin) = 0;
  virtual void delayMicros(uint16_t microseconds) = 0;
  /** Begin a section that must not be interrupted (kept to a few microseconds). */
  virtual void enterCritical() = 0;
  virtual void exitCritical() = 0;

 protected:
  ~Hal() {}
};

/** A pin (or anything else) that can produce a tone. */
class ToneOutput {
 public:
  virtual void toneOn(uint16_t hertz) = 0;
  virtual void toneOff() = 0;

 protected:
  ~ToneOutput() {}
};

/** Somewhere to send bytes (a serial port). */
class ByteSink {
 public:
  virtual void writeBytes(const uint8_t* data, uint8_t length) = 0;

 protected:
  ~ByteSink() {}
};

}  // namespace itruss

#endif  // ITRUSS_DRIVERS_HAL_H
