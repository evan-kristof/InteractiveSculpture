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

#include "../core/LightEngine.h"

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
      : strip_(strip), bytesPerPixel_(bytesPerPixel) {}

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
  void show() { strip_.show(); }

 private:
  Strip& strip_;
  uint8_t bytesPerPixel_;
};

/** Pins of one plain RGB (or red/green) LED group. Use kNone for a colour that is not fitted. */
struct LedPins {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
};

/**
 * Plain LEDs: every "pixel" is up to three LEDs on their own pins, as on the 2020/2021
 * builds (red = tension, green = compression; pick kPaletteClassic).
 *
 * Pins with hardware PWM are dimmed with analogWrite(). Pins without it (30-38 on a Mega,
 * for example, which the 2021 build used) are dimmed in software by service(), which must
 * then be called on every pass of loop(). Software dimming is flicker-free at medium and
 * high brightness and shimmers at very low brightness; prefer PWM pins.
 */
class DiscreteLedSink : public PixelSink {
 public:
  /**
   * @param pins      one LedPins per member
   * @param levels    working memory, 6 bytes per member
   * @param count     number of members
   * @param activeLow true if the LEDs light when the pin is LOW
   */
  DiscreteLedSink(const LedPins* pins, uint8_t* levels, uint8_t count, bool activeLow = false)
      : pins_(pins), levels_(levels), count_(count), activeLow_(activeLow) {}

  void begin() {
    for (uint8_t i = 0; i < count_; ++i) {
      for (uint8_t c = 0; c < 3; ++c) {
        const uint8_t pin = pinOf(i, c);
        levels_[i * 6u + c] = 0;
        levels_[i * 6u + 3u + c] = 0;
        if (pin == kNone) continue;
        pinMode(pin, OUTPUT);
        digitalWrite(pin, activeLow_ ? HIGH : LOW);
      }
    }
  }

  uint16_t pixelCount() const { return count_; }
  void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (index >= count_) return;
    levels_[index * 6u] = r;
    levels_[index * 6u + 1u] = g;
    levels_[index * 6u + 2u] = b;
  }
  void clear() {
    for (uint16_t i = 0; i < count_; ++i) setPixel(i, 0, 0, 0);
  }
  void scaleAll(uint8_t scale) {
    for (uint16_t i = 0; i < count_; ++i) {
      for (uint8_t c = 0; c < 3; ++c) {
        levels_[i * 6u + c] = (uint8_t)(((uint16_t)levels_[i * 6u + c] * (uint16_t)scale) >> 8);
      }
    }
  }
  void show() {
    for (uint8_t i = 0; i < count_; ++i) {
      for (uint8_t c = 0; c < 3; ++c) {
        const uint8_t pin = pinOf(i, c);
        if (pin == kNone || !hasPwm(pin)) continue;
        const uint8_t level = levels_[i * 6u + c];
        analogWrite(pin, activeLow_ ? (uint8_t)(255u - level) : level);
      }
    }
  }

  /** Software dimming of the pins without PWM. Call on every pass of loop(). */
  void service() {
    for (uint8_t i = 0; i < count_; ++i) {
      for (uint8_t c = 0; c < 3; ++c) {
        const uint8_t pin = pinOf(i, c);
        if (pin == kNone || hasPwm(pin)) continue;
        // First-order sigma-delta: the pin is on whenever the accumulator overflows, so its
        // average equals the requested level no matter how irregular the loop timing is.
        const uint8_t level = levels_[i * 6u + c];
        uint8_t& accumulator = levels_[i * 6u + 3u + c];
        const uint8_t previous = accumulator;
        accumulator = (uint8_t)(previous + level);
        const bool on = level == 255 || accumulator < previous;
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
  uint8_t* levels_;
  uint8_t count_;
  bool activeLow_;
};

/** DiscreteLedSink with its working memory included. */
template <uint8_t Count>
class DiscreteLeds : public DiscreteLedSink {
 public:
  explicit DiscreteLeds(const LedPins* pins, bool activeLow = false)
      : DiscreteLedSink(pins, storage_, Count, activeLow) {}

 private:
  uint8_t storage_[Count * 6];
};

}  // namespace itruss

#endif  // ARDUINO
#endif  // ITRUSS_ARDUINO_PIXELS_H
