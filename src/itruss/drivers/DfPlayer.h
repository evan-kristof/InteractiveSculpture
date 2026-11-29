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
  /** 0..30. Sent ahead of anything that is waiting to be played. */
  void setVolume(uint8_t volume);

  /**
   * Ask for a sound. The module plays one file at a time, so:
   *   - a more important sound replaces a less important one, at once;
   *   - a less important one is dropped while the other is playing;
   *   - a sound that is already playing is not started again;
   *   - creaks never interrupt anything and are at least creakGapMs apart.
   * From most to least important: alarm; collapse; snap, buckle, fault; boot, heal;
   * warning, touch, tare; creak.
   */
  void play(uint8_t sound, uint8_t intensity, uint8_t place);
  void update(uint32_t nowMs);

  /** Minimum time between two creak samples (default 1100 ms). */
  uint16_t creakGapMs;

  /** Build one command frame. Exposed for the unit tests. */
  static void buildFrame(uint8_t command, uint16_t parameter, uint8_t* out10);

 private:
  void send(uint8_t command, uint16_t parameter, uint16_t holdMs);
  uint8_t occupiedBy();

  ByteSink& port_;
  uint32_t holdSince_;    ///< nothing is sent until holdMs_ after this
  uint32_t busySince_;    ///< playing_ runs until busyMs_ after this
  uint32_t lastCreakAt_;
  uint32_t now_;
  uint16_t holdMs_;
  uint16_t busyMs_;
  uint8_t playing_;       ///< the sound last sent, while it lasts; else kSoundNone
  uint8_t waiting_;       ///< the sound to send next, or kSoundNone
  uint8_t volume_;        ///< volume still to be sent, or 0xFF
  bool sourceOwed_;       ///< the "play from the SD card" command is still to be sent
  bool creaked_;          ///< lastCreakAt_ is meaningful
  bool started_;
};

}  // namespace itruss

#endif  // ITRUSS_DRIVERS_DF_PLAYER_H
