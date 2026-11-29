/**
 * @file LoadCell.cpp
 * SPDX-License-Identifier: MIT
 */
#include "LoadCell.h"

#include <string.h>

#include "../core/Math8.h"

namespace itruss {

namespace {

const int32_t kRailHigh = 8388607L;    // 0x7FFFFF: input above the ADC range
const int32_t kRailLow = -8388608L;    // 0x800000: input below the ADC range
const uint8_t kRailedLimit = 4;        // consecutive railed samples before declaring a fault
const uint8_t kFrozenLimit = 12;       // identical samples in a row: a live cell always has noise
const float kMinCalibrationCounts = 400.0f;
const float kOverloadOn = 0.90f;       // fraction of the rating that raises the overload flag
const float kOverloadOff = 0.80f;
const float kTrackRate = 0.03f;        // fraction of the zero error removed per sample

int32_t median3(int32_t a, int32_t b, int32_t c) {
  if (a > b) {
    const int32_t t = a;
    a = b;
    b = t;
  }
  if (b > c) b = c;
  return a > b ? a : b;
}

}  // namespace

LoadCell::LoadCell() {
  // Zero-fill, then set the few defaults that are not zero: a third of the code that a
  // field-by-field initialiser list costs on an 8-bit AVR. (The class has no virtual
  // functions, so this is well defined.)
  memset(static_cast<void*>(this), 0, sizeof(*this));
  countsPerUnit_ = 1.0f;
  alpha_ = 0.5f;
  trackHoldMs_ = 4000;
}

void LoadCell::setCalibration(float countsPerUnit, int32_t zero) {
  // A zero scale would turn every reading into infinity; keep the previous one instead.
  if (countsPerUnit > 1.0e-6f || countsPerUnit < -1.0e-6f) countsPerUnit_ = countsPerUnit;
  zero_ = zero;
}

void LoadCell::setSmoothing(float alpha) { alpha_ = clampf(alpha, 0.02f, 1.0f); }

void LoadCell::setZeroTracking(float window, uint16_t holdMs) {
  trackWindow_ = window > 0.0f ? window : 0.0f;
  trackHoldMs_ = holdMs;
  quiet_ = false;
}

void LoadCell::tare(uint8_t samples) {
  tareTotal_ = samples > 0 ? samples : (uint8_t)1;
  tareLeft_ = tareTotal_;
  tareSum_ = 0.0f;
  tareDone_ = false;
}

bool LoadCell::takeTareDone() {
  const bool done = tareDone_;
  tareDone_ = false;
  return done;
}

bool LoadCell::calibrate(float knownForce) {
  if (!valid() || samples_ < 3 || tareLeft_ > 0 || absf(knownForce) < 1.0e-6f) return false;
  const float counts = filtered_ - (float)zero_;
  if (absf(counts) < kMinCalibrationCounts) return false;
  countsPerUnit_ = counts / knownForce;
  force_ = knownForce;
  return true;
}

void LoadCell::markMissing() {
  fault_ = kFaultMissing;
  samples_ = 0;
  force_ = 0.0f;
  overloaded_ = false;
  quiet_ = false;
}

void LoadCell::addSample(int32_t raw, uint32_t nowMs) {
  // A railed input means the bridge is open, shorted or grossly overloaded.
  if (raw >= kRailHigh || raw <= kRailLow) {
    if (railed_ < 255) ++railed_;
    if (railed_ >= kRailedLimit) {
      fault_ = kFaultRailed;
      force_ = 0.0f;
      samples_ = 0;
    }
    return;
  }
  railed_ = 0;

  // A healthy cell at gain 128 never repeats the same code a dozen times; an amplifier with
  // a stuck data line does.
  if (samples_ > 0 && raw == history_[0]) {
    if (frozen_ < 255) ++frozen_;
    if (frozen_ >= kFrozenLimit) {
      fault_ = kFaultFrozen;
      force_ = 0.0f;
      return;
    }
  } else {
    frozen_ = 0;
  }
  if (fault_ != kFaultNone) {
    fault_ = kFaultNone;
    samples_ = 0;
  }

  history_[2] = history_[1];
  history_[1] = history_[0];
  history_[0] = raw;
  if (samples_ < 255) ++samples_;

  const float value = samples_ >= 3 ? (float)median3(history_[0], history_[1], history_[2])
                                    : (float)raw;
  if (samples_ <= 3) {
    filtered_ = value;
  } else {
    filtered_ += (value - filtered_) * alpha_;
  }

  if (tareLeft_ > 0) {
    tareSum_ += value;
    if (--tareLeft_ == 0) {
      const float mean = tareSum_ / (float)tareTotal_;
      zero_ = (int32_t)(mean + (mean >= 0.0f ? 0.5f : -0.5f));
      filtered_ = mean;
      tareDone_ = true;
    }
  }

  if (tareLeft_ > 0) {
    // Until the new zero is known the reading means nothing: report "no load" rather than
    // letting a raw offset light the sculpture up (at power-up this would be every time).
    force_ = 0.0f;
    overloaded_ = false;
    return;
  }

  force_ = (filtered_ - (float)zero_) / countsPerUnit_;

  if (rated_ > 0.0f) {
    const float load = absf(force_) / rated_;
    if (load >= kOverloadOn) {
      overloaded_ = true;
    } else if (load < kOverloadOff) {
      overloaded_ = false;
    }
  }

  // Zero tracking: only ever acts on a cell that has been sitting still near zero.
  if (trackWindow_ > 0.0f && tareLeft_ == 0) {
    if (absf(force_) < trackWindow_) {
      if (!quiet_) {
        quiet_ = true;
        quietSince_ = nowMs;
      } else if ((uint32_t)(nowMs - quietSince_) >= trackHoldMs_) {
        const float error = filtered_ - (float)zero_;
        const float step = error * kTrackRate;
        // Move by at least one count so slow drift is not lost to rounding.
        int32_t delta = (int32_t)step;
        if (delta == 0 && absf(error) >= 1.0f) delta = error > 0.0f ? 1 : -1;
        zero_ += delta;
      }
    } else {
      quiet_ = false;
    }
  }
}

}  // namespace itruss
