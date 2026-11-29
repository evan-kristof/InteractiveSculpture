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
const uint8_t kFrozenLimit = 12;       // repeats of the same sample (13 identical in a row): a
                                       // live cell always has noise
const float kMinCalibrationCounts = 400.0f;
const float kOverloadOn = 0.90f;       // fraction of the rating that raises the overload flag
const float kOverloadOff = 0.80f;
const float kTrackTauMs = 60000.0f;    // zero tracking closes a gap in about a minute ...
const float kTrackSpan = 4.0f;         // ... and stays within this many windows of the tare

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
  trackBase_ = zero;
}

void LoadCell::setSmoothing(float alpha) { alpha_ = clampf(alpha, 0.02f, 1.0f); }

void LoadCell::setZeroTracking(float window, uint16_t holdMs) {
  trackWindow_ = window > 0.0f ? window : 0.0f;
  trackHoldMs_ = holdMs;
  quiet_ = false;
}

void LoadCell::tare(uint8_t samples) {
  tareTotal_ = samples > 0 ? samples : (uint8_t)1;
  tareSum_ = 0.0f;
  tareDone_ = false;
  if (fault_ != kFaultNone) {
    // Nothing to measure now, and by the time the cell is back somebody may be leaning on
    // it. A cell that was zeroed before keeps its zero; one that never was gets its first
    // tare when it turns up, as at power-up.
    tareLeft_ = 0;
    tareOwed_ = !tared_;
    return;
  }
  tareLeft_ = tareTotal_;
  tareOwed_ = false;
}

void LoadCell::abandonTare() {
  if (tareLeft_ == 0) return;
  tareLeft_ = 0;
  tareSum_ = 0.0f;
  tareOwed_ = !tared_;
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
  abandonTare();
}

void LoadCell::addSample(int32_t raw, uint32_t nowMs) {
  // A railed input means the bridge is open, shorted or grossly overloaded.
  if (raw >= kRailHigh || raw <= kRailLow) {
    if (railed_ < 255) ++railed_;
    if (railed_ >= kRailedLimit) {
      fault_ = kFaultRailed;
      force_ = 0.0f;
      samples_ = 0;
      quiet_ = false;
      abandonTare();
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
      quiet_ = false;
      abandonTare();
      return;
    }
  } else {
    frozen_ = 0;
  }
  if (fault_ != kFaultNone) {
    fault_ = kFaultNone;
    samples_ = 0;
    // A cell that was absent at start-up gets its first tare now, from the first sample.
    if (tareOwed_) tare(tareTotal_);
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
      trackBase_ = zero_;
      filtered_ = mean;
      tareDone_ = true;
      tared_ = true;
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

  // Zero tracking: only ever acts on a cell that has been sitting near zero for a while, and
  // then slowly, by the clock and not by the sample, and within bounds. See the header.
  if (trackWindow_ > 0.0f && tareLeft_ == 0) {
    if (absf(force_) < trackWindow_) {
      if (!quiet_) {
        quiet_ = true;
        quietSince_ = nowMs;
        trackedAt_ = nowMs;
      } else if ((uint32_t)(nowMs - quietSince_) >= trackHoldMs_) {
        float waited = (float)(uint32_t)(nowMs - trackedAt_);
        if (waited > kTrackTauMs) waited = kTrackTauMs;  // never step past the reading
        // Whole counts only. A step too small to make one waits (trackedAt_ stays put)
        // until enough time has passed, so slow drift is not lost to rounding.
        const int32_t delta = (int32_t)((filtered_ - (float)zero_) * waited / kTrackTauMs);
        if (delta != 0) {
          const int32_t span = (int32_t)(kTrackSpan * trackWindow_ * absf(countsPerUnit_));
          int32_t zero = zero_ + delta;
          if (zero > trackBase_ + span) zero = trackBase_ + span;
          if (zero < trackBase_ - span) zero = trackBase_ - span;
          zero_ = zero;
          trackedAt_ = nowMs;
        }
      }
    } else {
      quiet_ = false;
    }
  }
}

}  // namespace itruss
