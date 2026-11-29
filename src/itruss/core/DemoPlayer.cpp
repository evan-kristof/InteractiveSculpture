/**
 * @file DemoPlayer.cpp
 * SPDX-License-Identifier: MIT
 */
#include "DemoPlayer.h"

#include "Math8.h"

namespace itruss {

namespace {

/// Target of each step as a fraction (x100) of the load that brings the first member to its
/// capacity. Values above 100 are the deliberate overloads.
const uint8_t kPattern[] ITRUSS_FLASH = {55, 82, 68, 96, 74, 135};
const uint8_t kPatternLength = sizeof(kPattern);

/// Load used when no member has a finite capacity.
const float kFallbackLoad = 1.0f;

/// How long an overload lingers after something has snapped before the "hand" lets go.
const uint16_t kLingerAfterSnapMs = 500;

float smooth(float t) {
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;
  return t * t * (3.0f - 2.0f * t);
}

}  // namespace

DemoPlayer::DemoPlayer(float* values, uint8_t capacity)
    : rampMs(2600),
      holdMs(1400),
      releaseMs(1300),
      pauseMs(900),
      allowOverload(true),
      values_(values),
      stepStart_(0),
      released_(0.0f),
      step_(0),
      capacity_(capacity),
      running_(false),
      letGo_(false) {}

void DemoPlayer::start(Structure& structure, uint32_t nowMs) {
  structure.heal(nowMs);
  running_ = true;
  letGo_ = false;
  step_ = 0;
  stepStart_ = nowMs;
}

void DemoPlayer::stop(Structure& structure) {
  running_ = false;
  structure.clearInjection();
}

float DemoPlayer::limitFor(const Structure& structure, uint8_t channel, float sign) const {
  float limit = kNoLimit;
  if (structure.directMode()) {
    limit = structure.capacity(channel, sign >= 0.0f);
  } else {
    for (uint8_t m = 0; m < structure.memberCount(); ++m) {
      const float influence = structure.solver().influence(m, channel) * sign;
      if (absf(influence) < 1.0e-4f) continue;
      const float candidate = structure.capacity(m, influence > 0.0f) / absf(influence);
      if (candidate < limit) limit = candidate;
    }
  }
  return limit < kNoLimit * 0.5f ? limit : kFallbackLoad;
}

void DemoPlayer::apply(Structure& structure, uint8_t channel, float amount) {
  const uint8_t count = structure.directMode() ? structure.memberCount() : structure.loadCount();
  for (uint8_t i = 0; i < count && i < capacity_; ++i) {
    // Direct mode: neighbours get a little opposite force so the piece does not look dead.
    values_[i] = i == channel ? amount : (structure.directMode() ? -0.25f * amount : 0.0f);
  }
  if (structure.directMode()) {
    structure.injectMemberForces(values_);
  } else {
    structure.injectLoads(values_);
  }
}

void DemoPlayer::update(Structure& structure, uint32_t nowMs) {
  if (!running_) return;
  uint8_t channels = structure.directMode() ? structure.memberCount() : structure.loadCount();
  if (channels > capacity_) channels = capacity_;
  if (channels == 0) return;

  const uint8_t channel = (uint8_t)(step_ % channels);
  uint8_t percent = ITRUSS_FLASH_U8(&kPattern[step_ % kPatternLength]);
  if (!allowOverload && percent > 100) percent = 90;
  // Direct mode alternates between pulling and pushing so both colours get shown.
  const float sign = (structure.directMode() && (step_ & 1u)) ? -1.0f : 1.0f;
  const float target = sign * limitFor(structure, channel, sign) * (float)percent * 0.01f;

  const uint32_t age = nowMs - stepStart_;
  const bool damaged = structure.brokenCount() > 0 || structure.state() == kStateCollapsed ||
                       structure.state() == kStateHealing;

  if (letGo_) {
    // Something broke: release quickly, then wait until the structure has healed itself.
    const float t = (float)age / 400.0f;
    apply(structure, channel, released_ * (1.0f - smooth(t)));
    if (!damaged && age > (uint32_t)400) {
      letGo_ = false;
      ++step_;
      stepStart_ = nowMs + pauseMs;  // a short breather before the next step
    }
    return;
  }

  if ((int32_t)age < 0) {  // still in the breather set above
    apply(structure, channel, 0.0f);
    return;
  }

  float amount;
  if (age < rampMs) {
    amount = target * smooth((float)age / (float)rampMs);
  } else if (age < (uint32_t)rampMs + holdMs) {
    amount = target;
  } else if (age < (uint32_t)rampMs + holdMs + releaseMs) {
    amount = target * (1.0f - smooth((float)(age - rampMs - holdMs) / (float)releaseMs));
  } else {
    amount = 0.0f;
  }
  apply(structure, channel, amount);

  // A collapse ends the step early: linger on the wreck for a moment, then let go.
  if (structure.state() == kStateCollapsed &&
      (uint32_t)(nowMs - structure.stateSince()) >= kLingerAfterSnapMs) {
    letGo_ = true;
    released_ = amount;
    stepStart_ = nowMs;
    return;
  }

  // Otherwise finish the step as scripted, but never start the next one on a structure that
  // is still broken: it heals itself once the load is gone.
  if (age >= (uint32_t)rampMs + holdMs + releaseMs + pauseMs && !damaged) {
    ++step_;
    stepStart_ = nowMs;
  }
}

}  // namespace itruss
