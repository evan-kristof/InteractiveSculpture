/**
 * @file ToneSequencer.h
 * @brief Sound effects for a piezo buzzer or small speaker on a single pin.
 *
 * A square wave is all a bare pin can do, so every SoundId gets a short
 * "chiptune" rendition built from notes and frequency sweeps: a rising
 * arpeggio for heal, a whip-crack down-sweep for a snap, a tick for a creak.
 * Sequencing is non-blocking and a louder event interrupts a quieter one.
 *
 * Works on every board that has tone(); see Buzzer<pin> and BuzzerAudio in
 * itruss/arduino/ArduinoHal.h for the Arduino glue.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_DRIVERS_TONE_SEQUENCER_H
#define ITRUSS_DRIVERS_TONE_SEQUENCER_H

#include "../core/Math8.h"
#include "../core/Platform.h"
#include "../core/SoundEngine.h"
#include "Hal.h"

namespace itruss {

/** One step of a sound: a note (from == to), a sweep, or a rest (from == 0). */
struct ToneStep {
  uint16_t from;  ///< start frequency in Hz, 0 = silence
  uint16_t to;    ///< end frequency in Hz
  uint16_t ms;    ///< duration; 0 terminates the pattern
};

class ToneSequencer : public AudioSink {
 public:
  explicit ToneSequencer(ToneOutput& output);

  void play(uint8_t sound, uint8_t intensity, uint8_t place);
  void update(uint32_t nowMs);

  bool busy() const { return pattern_ != nullptr || creakMs_ != 0; }
  /** Sound currently playing (SoundId), or kSoundNone. */
  uint8_t current() const { return current_; }

 private:
  void startStep(uint32_t nowMs);
  void stop();

  ToneOutput& output_;
  const ToneStep* pattern_;
  Rng rng_;
  uint32_t stepStart_;
  uint32_t lastRetune_;
  uint16_t stepFrom_;
  uint16_t stepTo_;
  uint16_t stepMs_;
  uint16_t creakHz_;
  uint8_t creakMs_;
  uint8_t step_;
  uint8_t current_;
  uint8_t pending_;
  uint8_t pendingIntensity_;
};

}  // namespace itruss

#endif  // ITRUSS_DRIVERS_TONE_SEQUENCER_H
