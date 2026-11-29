/**
 * @file LoadCell.h
 * @brief One load-cell channel: raw ADC counts in, trustworthy force out.
 *
 * Handles everything between the amplifier and the structural model:
 *
 *   - spike rejection (median of three) and smoothing
 *   - tare (the zero) and calibration against one known force (the scale),
 *     both non-blocking
 *   - slow, bounded zero tracking, so thermal drift does not leave a member
 *     glowing after a few hours in a gallery
 *   - fault detection: railed input, frozen output, missing data
 *   - an overload flag when the reading approaches the cell's real rating
 *
 * The class is hardware independent; feed it samples from any ADC.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_DRIVERS_LOAD_CELL_H
#define ITRUSS_DRIVERS_LOAD_CELL_H

#include "../core/Platform.h"

namespace itruss {

class LoadCell {
 public:
  LoadCell();

  // ---- calibration ------------------------------------------------------------------
  /**
   * @param countsPerUnit ADC counts per unit of force. The sign sets the polarity: choose it
   *                      so that TENSION reads positive.
   * @param zero          ADC counts with no load
   */
  void setCalibration(float countsPerUnit, int32_t zero);
  float countsPerUnit() const { return countsPerUnit_; }
  int32_t zero() const { return zero_; }

  /**
   * Average the next `samples` readings and use that as the new zero. Non-blocking.
   * If the cell drops out before the tare is complete, the tare is abandoned and the zero
   * stays as it was: readings from before and after a fault are never averaged together.
   * A tare asked for while the cell is out (missing, railed or frozen) is not kept for
   * later either. Only a cell that has not been tared at all since power-up (it was not
   * there when the sketch started) is tared when it turns up, since its zero is anybody's
   * guess until then.
   */
  void tare(uint8_t samples = 8);
  bool taring() const { return tareLeft_ > 0; }
  /** True once after a tare completed (reading it clears it). */
  bool takeTareDone();

  /**
   * Derive countsPerUnit from the force acting right now.
   * @param knownForce signed: positive if the member is in tension, negative in compression
   * @return false if the reading is too close to zero to calibrate against
   */
  bool calibrate(float knownForce);

  // ---- behaviour --------------------------------------------------------------------
  /** Physical rating of the cell in force units; enables overloaded(). 0 = unknown. */
  void setRatedCapacity(float rated) { rated_ = rated; }
  float ratedCapacity() const { return rated_; }
  /** Smoothing factor per sample, 0 < alpha <= 1 (1 = none). Default 0.5. */
  void setSmoothing(float alpha);
  /**
   * Zero tracking: once |force| has stayed below `window` for `holdMs`, creep the zero
   * towards the reading. window = 0 switches it off (the default).
   *
   * It is deliberately slow and bounded, so that it can follow drift but not a person:
   * the zero moves at a pace that takes about a minute to close a gap, whatever the sample
   * rate, and never further than four windows from where the last tare (or
   * setCalibration) put it. A push that grows slowly enough to hide inside the window can
   * therefore cost at most that much, and a tare takes it out again.
   */
  void setZeroTracking(float window, uint16_t holdMs = 4000);

  // ---- samples ----------------------------------------------------------------------
  /** A new conversion result (sign-extended 24-bit). */
  void addSample(int32_t raw, uint32_t nowMs);
  /** The ADC did not deliver within its timeout. */
  void markMissing();

  // ---- results ----------------------------------------------------------------------
  /** Calibrated force. Reads 0 while a tare is in progress. */
  float force() const { return force_; }
  /**
   * False once the channel is known to be faulty. A cell that simply has not delivered its
   * first samples yet (the amplifier needs about half a second after power-up) is not a
   * fault; the driver reports it as missing if it stays silent.
   */
  bool valid() const { return fault_ == kFaultNone; }
  /**
   * The reading is at 90 % or more of the rated capacity (and has not yet fallen below
   * 80 %). The flag survives the cell going "railed": an input beyond the range of the
   * ADC is what a gross overload looks like. It is cleared when the cell goes missing.
   */
  bool overloaded() const { return overloaded_; }
  int32_t filteredCounts() const { return (int32_t)filtered_; }
  int32_t lastRaw() const { return history_[0]; }

  enum Fault { kFaultNone = 0, kFaultMissing = 1, kFaultRailed = 2, kFaultFrozen = 3 };
  uint8_t fault() const { return fault_; }

 private:
  float countsPerUnit_;
  float filtered_;
  float force_;
  float rated_;
  float alpha_;
  float trackWindow_;
  float tareSum_;
  int32_t zero_;
  int32_t trackBase_;   ///< the zero as the last tare or setCalibration() left it
  int32_t history_[3];
  uint32_t quietSince_;
  uint32_t trackedAt_;  ///< time of the last zero-tracking step
  uint16_t trackHoldMs_;
  uint8_t samples_;
  uint8_t tareLeft_;
  uint8_t tareTotal_;
  uint8_t railed_;
  uint8_t frozen_;
  uint8_t fault_;
  bool overloaded_;
  bool tareDone_;
  bool tared_;          ///< a tare has completed since power-up
  bool tareOwed_;       ///< never tared, and the tare was cut short: do it when the cell is back
  bool quiet_;

  void abandonTare();
};

}  // namespace itruss

#endif  // ITRUSS_DRIVERS_LOAD_CELL_H
