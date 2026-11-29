/**
 * @file ArduinoHal.h
 * @brief Board services implemented with the portable Arduino API.
 *
 * Only functions that every Arduino core provides are used here, which is
 * what makes the drivers run unchanged on AVR, megaAVR, SAMD, Renesas, ESP32,
 * ESP8266, RP2040, STM32 and Teensy.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_ARDUINO_HAL_H
#define ITRUSS_ARDUINO_HAL_H

#if defined(ARDUINO)

#include <Arduino.h>

#include "../app/Text.h"
#include "../drivers/Hal.h"
#include "../drivers/ToneSequencer.h"

namespace itruss {

class ArduinoHal : public Hal {
 public:
  void pinOutput(uint8_t pin) { pinMode(pin, OUTPUT); }
  void pinInput(uint8_t pin, bool pullUp) { pinMode(pin, pullUp ? INPUT_PULLUP : INPUT); }
  void pinWrite(uint8_t pin, bool high) { digitalWrite(pin, high ? HIGH : LOW); }
  bool pinRead(uint8_t pin) { return digitalRead(pin) != LOW; }
  void delayMicros(uint16_t microseconds) { delayMicroseconds(microseconds); }
  void enterCritical() { noInterrupts(); }
  void exitCritical() { interrupts(); }
};

/** A pin driven by tone(): piezo buzzer, or a small speaker behind a transistor. */
class TonePin : public ToneOutput {
 public:
  explicit TonePin(uint8_t pin) : pin_(pin) {}
  void toneOn(uint16_t hertz) { tone(pin_, hertz); }
  void toneOff() { noTone(pin_); }

 private:
  uint8_t pin_;
};

/**
 * Sound effects on a buzzer pin.
 * @code
 *   itruss::BuzzerAudio buzzer(9);
 *   sculpture.attachAudio(&buzzer);
 * @endcode
 */
class BuzzerAudio : private TonePin, public ToneSequencer {
 public:
  explicit BuzzerAudio(uint8_t pin) : TonePin(pin), ToneSequencer(static_cast<TonePin&>(*this)) {}
};

/** Any Arduino Stream (Serial, Serial1, SoftwareSerial, ...) as console port or byte sink. */
class StreamPort : public TextPort, public ByteSink {
 public:
  explicit StreamPort(Stream& stream) : stream_(stream) {}
  int readByte() { return stream_.available() > 0 ? stream_.read() : -1; }
  void writeByte(uint8_t value) { stream_.write(value); }
  void writeBytes(const uint8_t* data, uint8_t length) { stream_.write(data, length); }

 private:
  Stream& stream_;
};

/**
 * Debounced push button with short and long press.
 * Wire the button between the pin and GND (activeLow, uses the internal pull-up), or
 * between the pin and VCC with an external pull-down (activeLow = false, as on the 2021
 * build).
 */
class PushButton {
 public:
  enum Press { kNone = 0, kShort = 1, kLong = 2 };

  explicit PushButton(uint8_t pin, bool activeLow = true, uint16_t longPressMs = 1200)
      : changedAt_(0), pressedAt_(0), longPressMs_(longPressMs), pin_(pin),
        activeLow_(activeLow), stable_(false), raw_(false), reported_(false) {}

  void begin() { pinMode(pin_, activeLow_ ? INPUT_PULLUP : INPUT); }

  /** Call every loop() pass. Reports a short press on release and a long press while held. */
  Press update(uint32_t nowMs) {
    const bool pressed = (digitalRead(pin_) == LOW) == activeLow_;
    if (pressed != raw_) {
      raw_ = pressed;
      changedAt_ = nowMs;
    }
    if ((uint32_t)(nowMs - changedAt_) < (uint32_t)30) return kNone;  // still bouncing
    if (raw_ != stable_) {
      stable_ = raw_;
      if (stable_) {
        reported_ = false;
        pressedAt_ = nowMs;
      } else if (!reported_) {
        return kShort;
      }
    } else if (stable_ && !reported_ && (uint32_t)(nowMs - pressedAt_) >= longPressMs_) {
      reported_ = true;
      return kLong;
    }
    return kNone;
  }

 private:
  uint32_t changedAt_;
  uint32_t pressedAt_;
  uint16_t longPressMs_;
  uint8_t pin_;
  bool activeLow_;
  bool stable_;
  bool raw_;
  bool reported_;
};

}  // namespace itruss

#endif  // ARDUINO
#endif  // ITRUSS_ARDUINO_HAL_H
