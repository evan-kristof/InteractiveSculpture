/**
 * @file DfPlayer.h
 * @brief Real recorded-sounding effects through a DFPlayer Mini MP3 module.
 *
 * The DFPlayer Mini is a few-dollar module with a micro-SD slot and a 3 W
 * amplifier that is driven over a serial line. Copy extras/sounds/sdcard/mp3
 * to the card and each SoundId plays the matching track (0005.mp3 is the
 * snap, and so on).
 *
 * The module plays one track at a time, so this sink applies a simple policy:
 * a louder event interrupts a quieter one, and creaks are rationed so they do
 * not chop each other up.
 *
 * Wiring: board TX -> 1 kOhm resistor -> module RX. The module never needs to
 * talk back, so a single pin is enough. Use any Stream (Serial1, SoftwareSerial).
 *
 * The protocol is implemented from the module's published 10-byte frame
 * format and is covered by unit tests; it has not yet been run against a
 * physical module (see docs/BRINGUP.md).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_DRIVERS_DF_PLAYER_H
#define ITRUSS_DRIVERS_DF_PLAYER_H

#include "../core/Platform.h"
#include "../core/SoundEngine.h"
#include "Hal.h"

namespace itruss {

class DfPlayer : public AudioSink {
 public:
  explicit DfPlayer(ByteSink& port);

  /**
   * @param volume 0..30
   * @param nowMs  current time; the module is given 1.5 s to index the card first
   */
  void begin(uint8_t volume, uint32_t nowMs);
  void setVolume(uint8_t volume);

  void play(uint8_t sound, uint8_t intensity, uint8_t place);
  void update(uint32_t nowMs);

  /** Minimum time between two creak samples (default 1100 ms). */
  uint16_t creakGapMs;

  /** Build one command frame. Exposed for the unit tests. */
  static void buildFrame(uint8_t command, uint16_t parameter, uint8_t* out10);

 private:
  struct Command {
    uint8_t command;
    uint16_t parameter;
  };
  void enqueue(uint8_t command, uint16_t parameter);

  ByteSink& port_;
  Command queue_[4];
  uint32_t nextSendAt_;
  uint32_t busyUntil_;
  uint32_t lastCreakAt_;
  uint32_t now_;
  uint8_t head_;
  uint8_t queued_;
  uint8_t playing_;
  bool started_;
};

}  // namespace itruss

#endif  // ITRUSS_DRIVERS_DF_PLAYER_H
