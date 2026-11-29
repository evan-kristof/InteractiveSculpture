/**
 * @file SoundEngine.cpp
 * SPDX-License-Identifier: MIT
 */
#include "SoundEngine.h"

namespace itruss {

namespace {

// Creak scheduling works in fixed point: utilization 1.0 = 4096 ("Q12").
const uint16_t kOne = 4096;
const uint16_t kCreakOnset = 1229;      // 0.30: no creaking below this utilization
const uint8_t kCreakStaticRate = 5;     // creaks per second per unit of utilization above onset
const uint8_t kCreakDynamicRate = 45;   // creaks per second per (unit of utilization / second)
const uint8_t kCreakMaxRate = 28;       // creaks per second, upper bound
const uint16_t kCreakMinGapMs = 28;
const uint16_t kWarningMinGapMs = 1200;
const uint16_t kAlarmPeriodMs = 700;
const uint16_t kRateSmoothingMs = 180;

}  // namespace

SoundEngine::SoundEngine()
    : sink_(nullptr),
      structure_(nullptr),
      config_(),
      rng_((uint32_t)0x51C7A11),
      lastUpdate_(0),
      lastCreak_(0),
      lastWarning_(0),
      lastAlarm_(0),
      peakRate_(0),
      lastPeak_(0),
      hasUpdated_(false) {}

void SoundEngine::play(uint8_t sound, uint8_t intensity, uint8_t place) {
  if (sink_ != nullptr && config_.enabled) sink_->play(sound, intensity, place);
}

void SoundEngine::onEvent(const Event& event, uint32_t nowMs) {
  uint8_t place = 128;
  if (structure_ != nullptr && event.index < structure_->memberCount() &&
      (event.type == kEventSnap || event.type == kEventWarning || event.type == kEventCollapse)) {
    place = structure_->member(event.index).place;
  }

  switch (event.type) {
    case kEventBoot:
      play(kSoundBoot, 200, 128);
      break;
    case kEventTouch:
      if (config_.touchChime) play(kSoundTouch, 120, 128);
      break;
    case kEventWarning:
      if (!hasUpdated_ || (uint32_t)(nowMs - lastWarning_) >= kWarningMinGapMs) {
        lastWarning_ = nowMs;
        play(kSoundWarning, 160, place);
      }
      break;
    case kEventSnap:
      play(event.value == kFailBuckle ? kSoundBuckle : kSoundSnap, 255, place);
      break;
    case kEventCollapse:
      play(kSoundCollapse, 255, place);
      break;
    case kEventHealStart:
      play(kSoundHeal, 200, 128);
      break;
    case kEventFault:
    case kEventSensorLost:
      play(kSoundFault, 180, 128);
      break;
    case kEventAlarm:
      lastAlarm_ = nowMs;
      play(kSoundAlarm, 255, 128);
      break;
    case kEventTare:
    case kEventCalibrated:
      play(kSoundTare, 160, 128);
      break;
    default:
      break;
  }
}

void SoundEngine::update(const Structure& structure, uint32_t nowMs) {
  structure_ = &structure;

  uint16_t dtMs = 0;
  if (hasUpdated_) {
    const uint32_t delta = nowMs - lastUpdate_;
    dtMs = delta > (uint32_t)250 ? (uint16_t)250u : (uint16_t)delta;
  }
  hasUpdated_ = true;
  lastUpdate_ = nowMs;

  if (sink_ != nullptr) sink_->update(nowMs);
  if (dtMs == 0) return;

  if (structure.alarm()) {
    if ((uint32_t)(nowMs - lastAlarm_) >= kAlarmPeriodMs) {
      lastAlarm_ = nowMs;
      play(kSoundAlarm, 255, 128);
    }
    return;
  }

  // Creaking. The busiest intact member sets the scene; a changing load makes it talk.
  const uint8_t state = (uint8_t)structure.state();
  float peakUnit = structure.peakUtilization();
  if (state == kStateCollapsed || state == kStateHealing || state == kStateFault) peakUnit = 0.0f;
  if (peakUnit > 1.2f) peakUnit = 1.2f;
  const uint16_t peak = (uint16_t)(peakUnit * (float)kOne);

  // Rate of change in Q12 per second, smoothed.
  const uint16_t change = peak > lastPeak_ ? (uint16_t)(peak - lastPeak_) : (uint16_t)(lastPeak_ - peak);
  lastPeak_ = peak;
  const int32_t rate = ((int32_t)change * 1000) / (int32_t)dtMs;
  peakRate_ += ((rate - peakRate_) * (int32_t)dtMs) / (int32_t)(kRateSmoothingMs + dtMs);

  if (config_.creakDensity == 0 || peak < kCreakOnset) return;
  if ((uint32_t)(nowMs - lastCreak_) < kCreakMinGapMs) return;

  // Expected creaks per second (Q12), then the chance of one in this time step (of 65536).
  const uint32_t ceiling = (uint32_t)kCreakMaxRate * kOne;
  uint32_t perSecond = (uint32_t)(peak - kCreakOnset) * kCreakStaticRate +
                       (uint32_t)peakRate_ * kCreakDynamicRate;
  if (perSecond > ceiling) perSecond = ceiling;  // also keeps the next product inside 32 bits
  perSecond = (perSecond * config_.creakDensity) >> 7;
  if (perSecond > ceiling) perSecond = ceiling;
  const uint32_t chance = (perSecond * dtMs) >> 6;  // x 65536 / (4096 * 1000), near enough

  if ((uint32_t)rng_.next16() < chance) {
    lastCreak_ = nowMs;
    uint8_t place = 128;
    float best = -1.0f;
    for (uint8_t m = 0; m < structure.memberCount(); ++m) {
      const MemberState& s = structure.member(m);
      if (s.phase != kMemberSnapped && s.utilization > best) {
        best = s.utilization;
        place = s.place;
      }
    }
    // Spread the creaks around the busiest member a little.
    const uint8_t jitter = (uint8_t)(rng_.next8() >> 2);
    place = (jitter & 1u) ? qadd8(place, jitter) : qsub8(place, jitter);
    // Loudness: 0.75 x utilization + 0.6 x rate of change, as 0..255.
    const uint32_t loudness = (((uint32_t)peak * 3u) >> 2) + (((uint32_t)peakRate_ * 5u) >> 3);
    play(kSoundCreak, loudness >= kOne ? (uint8_t)255 : (uint8_t)(loudness >> 4), place);
  }
}

}  // namespace itruss
