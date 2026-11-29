/**
 * @file Hx711Bank.h
 * @brief Non-blocking driver for one or many HX711 load-cell amplifiers.
 *
 * Differences from the HX711 library bundled with the 2020/2021 sketches, all
 * of them things that bit the original build:
 *
 *   - Nothing happens in the constructor. The old driver configured pins and
 *     performed a blocking read from a global constructor, i.e. before the
 *     Arduino core was initialised; on anything but an AVR that is a crash.
 *   - It never waits. `while (!is_ready());` froze the entire sculpture, with
 *     no output at all, whenever one load cell was unplugged. poll() returns
 *     immediately and reports a channel that stays silent as timed out.
 *   - Any number of amplifiers can share one clock pin and are then read
 *     simultaneously: N cells need N + 1 pins instead of 2N. Separate clock
 *     pins (the 2021 wiring) work as well.
 *   - Clock pulses are 1 microsecond wide inside a critical section, so the
 *     timing is correct on a 16 MHz AVR and on a 240 MHz ESP32, and an
 *     interrupt cannot stretch a pulse past 60 microseconds (which the chip
 *     takes as a power-down request).
 *   - Data is sampled after the falling clock edge, where it is stable until
 *     the next rising edge; the clock-high time therefore does not grow with
 *     the number of channels.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_DRIVERS_HX711_BANK_H
#define ITRUSS_DRIVERS_HX711_BANK_H

#include "../core/Platform.h"
#include "Hal.h"

namespace itruss {

/** Per-channel working storage for an Hx711Bank. */
struct Hx711Channel {
  int32_t raw;        ///< latest conversion, sign-extended
  uint32_t lastData;  ///< time of the latest conversion delivered in good standing
  uint32_t lastSeen;  ///< time of the latest conversion of any kind
  uint8_t dataPin;
  uint8_t clockPin;
  uint8_t flags;
  uint8_t skip;       ///< conversions still to be read and thrown away
};

class Hx711Bank {
 public:
  /**
   * @param hal       board services
   * @param channels  array of channels with dataPin and clockPin filled in
   * @param count     number of channels
   */
  Hx711Bank(Hal& hal, Hx711Channel* channels, uint8_t count);

  /**
   * Configure the pins and select the input for the following conversions.
   * @param gain 128 or 64 (channel A) or 32 (channel B)
   */
  void begin(uint8_t gain, uint32_t nowMs);

  /**
   * A channel that produces nothing for this long is reported as timed out (default 600 ms).
   *
   * Amplifiers on a shared clock wait for each other, but not for long: one that is more
   * than a quarter of a second late loses its standing, and the others carry on without
   * it. It is taken back only after a few conversions in a row at the normal pace. An
   * amplifier with a loose wire, which answers now and then, therefore drops out, is
   * reported, and cannot slow its neighbours down.
   */
  void setTimeoutMs(uint16_t timeoutMs) { timeoutMs_ = timeoutMs; }

  /**
   * Read every amplifier that has a conversion waiting. Never blocks.
   * @return number of channels that delivered a new value in this call
   */
  uint8_t poll(uint32_t nowMs);

  uint8_t count() const { return count_; }
  /**
   * True once per new value; reading it clears it. The first conversions after begin() and
   * powerUp() are not handed out: the amplifier is still settling, and with gain 64 or 32 its
   * very first result is still measured at the power-on setting (channel A, gain 128).
   */
  bool takeFresh(uint8_t channel);
  int32_t raw(uint8_t channel) const { return channels_[channel].raw; }
  /** True from the moment a channel times out until it has proved itself again. */
  bool timedOut(uint8_t channel) const;

  /** Put all amplifiers to sleep (about 1 microamp each) / wake them up again. */
  void powerDown();
  void powerUp(uint32_t nowMs);

 private:
  bool firstOfGroup(uint8_t channel) const;
  void readGroup(uint8_t clockPin, uint32_t nowMs);
  void pulse(uint8_t clockPin);
  uint8_t trustAfter() const;

  Hal& hal_;
  Hx711Channel* channels_;
  uint16_t timeoutMs_;
  uint8_t count_;
  uint8_t extraPulses_;
};

}  // namespace itruss

#endif  // ITRUSS_DRIVERS_HX711_BANK_H
