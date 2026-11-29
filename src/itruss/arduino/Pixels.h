/**
 * @file Pixels.h
 * @brief LED back-ends: addressable strips and plain LEDs.
 *
 * NeoPixelSink is a template over the strip class, so the library itself does
 * not depend on any LED library: include <Adafruit_NeoPixel.h> (or anything
 * with the same handful of methods) in your sketch and wrap it.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_ARDUINO_PIXELS_H
#define ITRUSS_ARDUINO_PIXELS_H

#if defined(ARDUINO)

#include <Arduino.h>

#include "../boards/BoardProfile.h"
#include "../core/LightEngine.h"

// On a Mega, NeoPixelSink puts back the time that millis() loses while a long strip is being
// written (see show()). This reads a variable of the AVR core's wiring.c.
#if !defined(ITRUSS_FIX_MILLIS) && defined(ARDUINO_ARCH_AVR) && \
    (defined(__AVR_ATmega2560__) || defined(__AVR_ATmega1280__))
#define ITRUSS_FIX_MILLIS 1
#endif
#if ITRUSS_FIX_MILLIS
extern "C" volatile unsigned long timer0_millis;
#endif

namespace itruss {

/**
 * Addressable LEDs (WS2812B / SK6812 "NeoPixels") through Adafruit_NeoPixel or a class with
 * the same interface: numPixels(), setPixelColor(n, r, g, b), clear(), getPixels(), show().
 *
 * @code
 *   Adafruit_NeoPixel strip(36, 6, NEO_GRB + NEO_KHZ800);
 *   itruss::NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
 *   ...
 *   strip.begin();
 *   sculpture.attachPixels(&pixels);
 * @endcode
 *
 * Leave the strip's own setBrightness() alone; LightConfig::brightness does that job.
 */
template <typename Strip>
class NeoPixelSink : public PixelSink {
 public:
  /** @param bytesPerPixel 3 for RGB strips, 4 for RGBW */
  explicit NeoPixelSink(Strip& strip, uint8_t bytesPerPixel = 3)
      : strip_(strip), lostUs_(0), bytesPerPixel_(bytesPerPixel) {}

  uint16_t pixelCount() const { return (uint16_t)strip_.numPixels(); }
  void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    strip_.setPixelColor(index, r, g, b);
  }
  void clear() { strip_.clear(); }
  void scaleAll(uint8_t scale) {
    uint8_t* bytes = strip_.getPixels();
    if (bytes == nullptr) return;
    const uint32_t count = (uint32_t)strip_.numPixels() * bytesPerPixel_;
    for (uint32_t i = 0; i < count; ++i) {
      bytes[i] = (uint8_t)(((uint16_t)bytes[i] * (uint16_t)scale) >> 8);
    }
  }
  /**
   * Send the frame. On AVR boards the strip library holds interrupts off while it sends, 10
   * microseconds per byte at 800 kHz: 7 ms for the 230 LEDs of the bridge. Timer 0 runs on,
   * but its overflow interrupt, which counts millis(), can only be held back once; beyond a
   * millisecond the rest is lost: on the bridge millis() counted 708 ms in a second (simavr).
   * On a Mega (ITRUSS_FIX_MILLIS) the lost time is put back, as FastLED does; measured, 1002
   * ms in 1002. On an Uno-class board the strips are short and nothing is done: the loss is
   * about 0.3 % for the 36 LEDs of the examples, 0.9 % for 40.
   */
  void show() {
    strip_.show();
#if ITRUSS_FIX_MILLIS
    const uint32_t heldUs = (uint32_t)strip_.numPixels() * bytesPerPixel_ * 10u;
    if (heldUs <= 1024u) return;  // one overflow waits for the interrupt: nothing is lost
    lostUs_ += heldUs - 1024u;
    if (lostUs_ < 1000u) return;
    const uint32_t ms = lostUs_ / 1000u;
    lostUs_ -= ms * 1000u;
    noInterrupts();
    timer0_millis += ms;
    interrupts();
#endif
  }

 private:
  Strip& strip_;
  uint32_t lostUs_;
  uint8_t bytesPerPixel_;
};

/** Pins of one plain RGB (or red/green) LED group. Use kNone for a colour that is not fitted. */
struct LedPins {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
};

/** Working memory of one member of a DiscreteLedSink. */
struct LedState {
  uint8_t level[3];  ///< requested brightness of red, green, blue
  uint8_t lit;       ///< software-dimmed pins: bit c set while channel c is on
  int32_t owed[3];   ///< light owed to (positive) or by (negative) each channel, level x 16 us
};

/**
 * Plain LEDs: every "pixel" is up to three LEDs on their own pins, as on the 2020/2021
 * builds (red = tension, green = compression; pick kPaletteClassic).
 *
 * Pins with hardware PWM are dimmed with analogWrite(). Pins without it (30-38 on a Mega,
 * for example, which the 2021 build used) are dimmed in software by service(), which must
 * then be called on every pass of loop(). Software dimming keeps the average right whatever
 * the timing of loop(): it keeps account, in microseconds, of how long each pin has been on
 * against how long it should have been. What it cannot do is switch a pin in the middle of a
 * pass: a pin that is on stays on until loop() comes round again. Passes are short in this
 * library (well under a millisecond), so medium and high brightness are smooth; at very low
 * brightness, where a pin is on for only one pass in many, a long pass (an LCD update, a
 * long LED strip, a serial command) can show as a shimmer. Prefer PWM pins.
 */
class DiscreteLedSink : public PixelSink {
 public:
  /**
   * @param pins      one LedPins per member
   * @param state     working memory, one LedState per member
   * @param count     number of members
   * @param activeLow true if the LEDs light when the pin is LOW
   */
  DiscreteLedSink(const LedPins* pins, LedState* state, uint8_t count, bool activeLow = false)
      : pins_(pins), state_(state), count_(count), activeLow_(activeLow), lastUs_(0) {}

  void begin() {
    for (uint8_t i = 0; i < count_; ++i) {
      LedState& s = state_[i];
      s.lit = 0;
      for (uint8_t c = 0; c < 3; ++c) {
        s.level[c] = 0;
        s.owed[c] = 0;
        const uint8_t pin = pinOf(i, c);
        if (pin == kNone) continue;
        pinMode(pin, OUTPUT);
        digitalWrite(pin, activeLow_ ? HIGH : LOW);
      }
    }
    lastUs_ = (uint16_t)micros();
  }

  uint16_t pixelCount() const { return count_; }
  void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (index >= count_) return;
    state_[index].level[0] = r;
    state_[index].level[1] = g;
    state_[index].level[2] = b;
  }
  void clear() {
    for (uint16_t i = 0; i < count_; ++i) setPixel(i, 0, 0, 0);
  }
  void scaleAll(uint8_t scale) {
    for (uint16_t i = 0; i < count_; ++i) {
      for (uint8_t c = 0; c < 3; ++c) {
        uint8_t& level = state_[i].level[c];
        level = (uint8_t)(((uint16_t)level * (uint16_t)scale) >> 8);
      }
    }
  }
  void show() {
    for (uint8_t i = 0; i < count_; ++i) {
      for (uint8_t c = 0; c < 3; ++c) {
        const uint8_t pin = pinOf(i, c);
        if (pin == kNone || !hasPwm(pin)) continue;
        const uint8_t level = state_[i].level[c];
        analogWrite(pin, activeLow_ ? (uint8_t)(255u - level) : level);
      }
    }
  }

  /** Software dimming of the pins without PWM. Call on every pass of loop(). */
  void service() {
    // Time since the last call, in steps of 16 microseconds; what is left over counts next
    // time, and a pause of more than 16 ms (the sketch was busy elsewhere) counts as 16 ms.
    const uint16_t now = (uint16_t)micros();
    uint16_t steps = (uint16_t)((uint16_t)(now - lastUs_) >> 4);
    if (steps == 0) return;
    lastUs_ = (uint16_t)(lastUs_ + (uint16_t)(steps << 4));
    if (steps > 1000u) {
      steps = 1000u;
      lastUs_ = now;
    }
    for (uint8_t i = 0; i < count_; ++i) {
      LedState& s = state_[i];
      for (uint8_t c = 0; c < 3; ++c) {
        const uint8_t pin = pinOf(i, c);
        if (pin == kNone || hasPwm(pin)) continue;
        // First-order sigma-delta over time: what the pin should have given since the last
        // call, minus what it gave; the pin is on while light is owed.
        const uint8_t bit = (uint8_t)(1u << c);
        const int32_t gave = (s.lit & bit) != 0 ? (int32_t)255 : (int32_t)0;
        s.owed[c] += ((int32_t)s.level[c] - gave) * (int32_t)steps;
        const bool on = s.level[c] == 255 || (s.level[c] != 0 && s.owed[c] > 0);
        s.lit = on ? (uint8_t)(s.lit | bit) : (uint8_t)(s.lit & (uint8_t)~bit);
        digitalWrite(pin, on != activeLow_ ? HIGH : LOW);
      }
    }
  }

  /** True if this pin is dimmed in software (worth a note in the bring-up log). */
  static bool softwareDimmed(uint8_t pin) { return pin != kNone && !hasPwm(pin); }

 private:
  uint8_t pinOf(uint8_t index, uint8_t channel) const {
    const LedPins& p = pins_[index];
    return channel == 0 ? p.red : (channel == 1 ? p.green : p.blue);
  }
  static bool hasPwm(uint8_t pin) {
#if defined(digitalPinHasPWM)
    return digitalPinHasPWM(pin);
#else
    (void)pin;
    return true;  // cores without the macro can PWM any GPIO
#endif
  }

  const LedPins* pins_;
  LedState* state_;
  uint8_t count_;
  bool activeLow_;
  uint16_t lastUs_;
};

/** DiscreteLedSink with its working memory included. */
template <uint8_t Count>
class DiscreteLeds : public DiscreteLedSink {
 public:
  explicit DiscreteLeds(const LedPins* pins, bool activeLow = false)
      : DiscreteLedSink(pins, storage_, Count, activeLow) {}

 private:
  LedState storage_[Count];
};

}  // namespace itruss

#endif  // ARDUINO
#endif  // ITRUSS_ARDUINO_PIXELS_H
