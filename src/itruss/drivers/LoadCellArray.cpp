/**
 * @file LoadCellArray.cpp
 * SPDX-License-Identifier: MIT
 */
#include "LoadCellArray.h"

namespace itruss {

LoadCellArrayBase::LoadCellArrayBase(Hal& hal, Hx711Channel* channels, LoadCell* cells,
                                     uint8_t count)
    : bank_(hal, channels, count),
      cells_(cells),
      structure_(nullptr),
      count_(count),
      tarePending_(false) {}

void LoadCellArrayBase::begin(uint32_t nowMs, uint8_t gain) { bank_.begin(gain, nowMs); }

void LoadCellArrayBase::poll(uint32_t nowMs) {
  bank_.poll(nowMs);
  bool stillTaring = false;
  for (uint8_t i = 0; i < count_; ++i) {
    if (bank_.takeFresh(i)) {
      cells_[i].addSample(bank_.raw(i), nowMs);
    } else if (bank_.timedOut(i) && cells_[i].fault() != LoadCell::kFaultMissing) {
      cells_[i].markMissing();
    }
    // A tare that finishes outside tareAll() is the first tare of a cell that was not there
    // at power-up and has just turned up: say so, as for any other tare.
    if (cells_[i].takeTareDone() && !tarePending_ && structure_ != nullptr) {
      structure_->raise(kEventTare, i, 0, nowMs);
    }
    // A cell that is not answering cannot finish its tare; do not wait for it.
    if (cells_[i].taring() && cells_[i].fault() == LoadCell::kFaultNone) stillTaring = true;
  }
  if (tarePending_ && !stillTaring) {
    tarePending_ = false;
    if (structure_ != nullptr) structure_->raise(kEventTare, 0, 0, nowMs);
  }
}

bool LoadCellArrayBase::read(uint8_t index, float& force) const {
  if (index >= count_) return false;
  force = cells_[index].force();
  return cells_[index].valid();
}

bool LoadCellArrayBase::overloaded() const {
  for (uint8_t i = 0; i < count_; ++i) {
    if (cells_[i].overloaded()) return true;
  }
  return false;
}

void LoadCellArrayBase::tareAll(uint8_t samples) {
  for (uint8_t i = 0; i < count_; ++i) cells_[i].tare(samples);
  tarePending_ = true;
}

void LoadCellArrayBase::setCalibrationAll(float countsPerUnit) {
  for (uint8_t i = 0; i < count_; ++i) cells_[i].setCalibration(countsPerUnit, cells_[i].zero());
}

void LoadCellArrayBase::setRatedCapacityAll(float rated) {
  for (uint8_t i = 0; i < count_; ++i) cells_[i].setRatedCapacity(rated);
}

void LoadCellArrayBase::setSmoothingAll(float alpha) {
  for (uint8_t i = 0; i < count_; ++i) cells_[i].setSmoothing(alpha);
}

void LoadCellArrayBase::setZeroTrackingAll(float window, uint16_t holdMs) {
  for (uint8_t i = 0; i < count_; ++i) cells_[i].setZeroTracking(window, holdMs);
}

bool LoadCellArrayBase::calibrate(uint8_t index, float knownForce, uint32_t nowMs) {
  if (index >= count_ || !cells_[index].calibrate(knownForce)) return false;
  if (structure_ != nullptr) structure_->raise(kEventCalibrated, index, 0, nowMs);
  return true;
}

}  // namespace itruss
