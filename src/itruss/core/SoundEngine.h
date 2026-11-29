/**
 * @file SoundEngine.h
 * @brief Decides *when* the sculpture makes a sound; an AudioSink decides *how*.
 *
 * The engine listens to Structure events (snap, collapse, heal, ...) and adds
 * the one sound that is not an event: creaking. Real structures creak while
 * the load is *changing*, so the creak rate follows both how hard the busiest
 * member is working and how fast that is changing.
 *
 * Sinks shipped with the library:
 *   - ToneSequencer: a piezo buzzer or small speaker on any pin (chiptune rendition)
 *   - DfPlayer:      a DFPlayer Mini MP3 module playing the sample pack in extras/sounds
 *   - the serial telemetry stream, so a browser or PC can play the full mix
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_SOUND_ENGINE_H
#define ITRUSS_CORE_SOUND_ENGINE_H

#include "Math8.h"
#include "Platform.h"
#include "Structure.h"

namespace itruss {

/** Sound identifiers. The numbers are also the track numbers of the sample pack (0001.mp3 ...). */
enum SoundId {
  kSoundNone = 0,
  kSoundBoot = 1,      ///< power-up chime
  kSoundTouch = 2,     ///< somebody started pushing
  kSoundCreak = 3,     ///< one creak / tick of straining metal
  kSoundWarning = 4,   ///< a member is getting close to its limit
  kSoundSnap = 5,      ///< tension rupture: sharp crack
  kSoundBuckle = 6,    ///< compression buckling: lower, crunchier
  kSoundCollapse = 7,  ///< the whole structure goes
  kSoundHeal = 8,      ///< weld-back shimmer
  kSoundFault = 9,     ///< a sensor stopped answering
  kSoundAlarm = 10,    ///< hardware-protection siren
  kSoundTare = 11,     ///< confirmation beep (tare, calibration)
  kSoundCount = 12,
};

class AudioSink {
 public:
  /**
   * Start a sound.
   * @param sound     SoundId
   * @param intensity 0..255, how hard / loud
   * @param place     0..255, where along the sculpture it happens (for stereo panning)
   */
  virtual void play(uint8_t sound, uint8_t intensity, uint8_t place) = 0;
  /** Called regularly so sinks can sequence notes or drain command queues. */
  virtual void update(uint32_t nowMs) = 0;

 protected:
  ~AudioSink() {}
};

struct SoundConfig {
  uint8_t creakDensity;  ///< 0 = no creaking, 128 = default, 255 = very talkative
  bool touchChime;       ///< play kSoundTouch when the structure is first loaded
  bool enabled;          ///< master mute
  SoundConfig() : creakDensity(128), touchChime(true), enabled(true) {}
};

class SoundEngine : public EventListener {
 public:
  SoundEngine();

  void attach(AudioSink* sink) { sink_ = sink; }
  AudioSink* sink() const { return sink_; }
  SoundConfig& config() { return config_; }
  void seed(uint32_t seed) { rng_.seed(seed); }

  void update(const Structure& structure, uint32_t nowMs);
  void onEvent(const Event& event, uint32_t nowMs);

 private:
  void play(uint8_t sound, uint8_t intensity, uint8_t place);

  AudioSink* sink_;
  const Structure* structure_;
  SoundConfig config_;
  Rng rng_;
  uint32_t lastUpdate_;
  uint32_t lastCreak_;
  uint32_t lastWarning_;
  uint32_t lastAlarm_;
  int32_t peakRate_;   ///< smoothed rate of change of the peak utilization, Q12 per second
  uint16_t lastPeak_;  ///< peak utilization at the previous update, Q12
  bool hasUpdated_;
};

}  // namespace itruss

#endif  // ITRUSS_CORE_SOUND_ENGINE_H
