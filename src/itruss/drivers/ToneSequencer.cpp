/**
 * @file ToneSequencer.cpp
 * SPDX-License-Identifier: MIT
 */
#include "ToneSequencer.h"

namespace itruss {

namespace {

const ToneStep kBoot[] ITRUSS_FLASH = {
    {523, 523, 70}, {659, 659, 70}, {784, 784, 70}, {1047, 1047, 150}, {0, 0, 0}};
const ToneStep kTouch[] ITRUSS_FLASH = {{880, 1320, 45}, {0, 0, 0}};
const ToneStep kWarning[] ITRUSS_FLASH = {{1175, 1175, 70}, {880, 880, 60}, {1175, 1175, 70},
                                          {880, 880, 60},   {1175, 1175, 70}, {0, 0, 0}};
// Crack, then the whip of the released member.
const ToneStep kSnap[] ITRUSS_FLASH = {
    {5200, 600, 70}, {0, 0, 15}, {2400, 180, 130}, {0, 0, 0}};
// Lower and slower: a member folding rather than parting.
const ToneStep kBuckle[] ITRUSS_FLASH = {
    {900, 140, 180}, {0, 0, 20}, {110, 110, 90}, {0, 0, 0}};
const ToneStep kCollapse[] ITRUSS_FLASH = {{1400, 200, 160}, {90, 90, 80},  {700, 120, 200},
                                           {70, 70, 100},    {400, 60, 400}, {0, 0, 0}};
const ToneStep kHeal[] ITRUSS_FLASH = {{392, 392, 55},   {523, 523, 55},    {659, 659, 55},
                                       {784, 784, 55},   {1047, 1047, 55},  {1568, 1568, 160},
                                       {0, 0, 0}};
const ToneStep kFault[] ITRUSS_FLASH = {{196, 196, 120}, {0, 0, 80},      {196, 196, 120},
                                        {0, 0, 80},      {196, 196, 120}, {0, 0, 0}};
const ToneStep kAlarm[] ITRUSS_FLASH = {{900, 1800, 300}, {1800, 900, 300}, {0, 0, 0}};
const ToneStep kTare[] ITRUSS_FLASH = {{1319, 1319, 50}, {0, 0, 30}, {1760, 1760, 90}, {0, 0, 0}};

const ToneStep* patternFor(uint8_t sound) {
  switch (sound) {
    case kSoundBoot:     return kBoot;
    case kSoundTouch:    return kTouch;
    case kSoundWarning:  return kWarning;
    case kSoundSnap:     return kSnap;
    case kSoundBuckle:   return kBuckle;
    case kSoundCollapse: return kCollapse;
    case kSoundHeal:     return kHeal;
    case kSoundFault:    return kFault;
    case kSoundAlarm:    return kAlarm;
    case kSoundTare:     return kTare;
    default:             return nullptr;
  }
}

/// A louder event may interrupt a quieter one, never the other way round.
uint8_t priorityOf(uint8_t sound) {
  switch (sound) {
    case kSoundAlarm:    return 5;
    case kSoundCollapse: return 4;
    case kSoundSnap:
    case kSoundBuckle:   return 3;
    case kSoundBoot:
    case kSoundHeal:
    case kSoundFault:
    case kSoundTare:     return 2;
    case kSoundTouch:
    case kSoundWarning:  return 1;
    default:             return 0;
  }
}

const uint8_t kRetuneMs = 8;  // how often a sweep updates the pitch

}  // namespace

ToneSequencer::ToneSequencer(ToneOutput& output)
    : output_(output),
      pattern_(nullptr),
      rng_((uint32_t)0xC0FFEE),
      stepStart_(0),
      lastRetune_(0),
      stepFrom_(0),
      stepTo_(0),
      stepMs_(0),
      creakHz_(0),
      creakMs_(0),
      step_(0),
      current_(kSoundNone),
      pending_(kSoundNone),
      pendingIntensity_(0) {}

void ToneSequencer::play(uint8_t sound, uint8_t intensity, uint8_t /*place*/) {
  if (sound == kSoundNone || sound >= kSoundCount) return;
  const uint8_t playing = pending_ != kSoundNone ? pending_ : current_;
  if (playing != kSoundNone && priorityOf(sound) < priorityOf(playing)) return;
  pending_ = sound;
  pendingIntensity_ = intensity;
}

void ToneSequencer::stop() {
  output_.toneOff();
  pattern_ = nullptr;
  creakMs_ = 0;
  current_ = kSoundNone;
}

void ToneSequencer::startStep(uint32_t nowMs) {
  const ToneStep* step = pattern_ + step_;
  stepFrom_ = ITRUSS_FLASH_U16(&step->from);
  stepTo_ = ITRUSS_FLASH_U16(&step->to);
  stepMs_ = ITRUSS_FLASH_U16(&step->ms);
  if (stepMs_ == 0) {
    stop();
    return;
  }
  lastRetune_ = nowMs;
  if (stepFrom_ == 0) {
    output_.toneOff();
  } else {
    output_.toneOn(stepFrom_);
  }
}

void ToneSequencer::update(uint32_t nowMs) {
  if (pending_ != kSoundNone) {
    const uint8_t sound = pending_;
    pending_ = kSoundNone;
    current_ = sound;
    if (sound == kSoundCreak) {
      // A creak is a single tick; harder strain ticks longer and lower.
      pattern_ = nullptr;
      creakMs_ = (uint8_t)(3u + (pendingIntensity_ >> 6));
      creakHz_ = (uint16_t)(2600u - (uint16_t)(pendingIntensity_ * 4u) + rng_.below(700));
      stepStart_ = nowMs;
      output_.toneOn(creakHz_);
    } else {
      pattern_ = patternFor(sound);
      creakMs_ = 0;
      step_ = 0;
      stepStart_ = nowMs;
      if (pattern_ == nullptr) {
        stop();
      } else {
        startStep(nowMs);
      }
    }
    return;
  }

  if (creakMs_ != 0) {
    if ((uint32_t)(nowMs - stepStart_) >= creakMs_) stop();
    return;
  }
  if (pattern_ == nullptr) return;

  uint32_t elapsed = nowMs - stepStart_;
  while (pattern_ != nullptr && elapsed >= stepMs_) {
    stepStart_ += stepMs_;
    elapsed -= stepMs_;
    ++step_;
    startStep(nowMs);
  }
  if (pattern_ == nullptr) return;

  if (stepFrom_ != 0 && stepFrom_ != stepTo_ && (uint32_t)(nowMs - lastRetune_) >= kRetuneMs) {
    lastRetune_ = nowMs;
    const int32_t span = (int32_t)stepTo_ - (int32_t)stepFrom_;
    const int32_t hertz = (int32_t)stepFrom_ + (span * (int32_t)elapsed) / (int32_t)stepMs_;
    output_.toneOn((uint16_t)hertz);
  }
}

}  // namespace itruss
