/**
 * @file DfPlayer.cpp
 *
 * Frame format: 7E FF 06 <cmd> <feedback> <param hi> <param lo> <sum hi> <sum lo> EF
 * where the 16-bit checksum is the two's complement of the sum of bytes 1..6.
 *
 * SPDX-License-Identifier: MIT
 */
#include "DfPlayer.h"

namespace itruss {

namespace {

const uint8_t kCmdVolume = 0x06;        // parameter 0..30
const uint8_t kCmdSource = 0x09;        // parameter 2 = micro-SD card
const uint8_t kCmdPlayMp3Folder = 0x12; // parameter n plays /mp3/000n.mp3

const uint16_t kBootDelayMs = 1500;     // the module indexes the card after power-up
const uint8_t kCommandGapMs = 60;       // it drops commands that arrive closer together

/// How long each sample of the pack in extras/sounds keeps the player busy, in units of
/// 100 ms (index = SoundId). A little less than the file, where the last of a reverb tail
/// may be cut; the alarm in full, because it is repeated and must not be cut short by itself.
const uint8_t kDuration[kSoundCount] ITRUSS_FLASH = {0, 15, 8, 12, 18, 18, 17, 40, 26, 12, 12, 6};

uint8_t priorityOf(uint8_t sound) {
  switch (sound) {
    case kSoundAlarm:    return 5;
    case kSoundCollapse: return 4;
    case kSoundSnap:
    case kSoundBuckle:
    case kSoundFault:    return 3;
    case kSoundBoot:
    case kSoundHeal:     return 2;
    case kSoundTouch:
    case kSoundWarning:
    case kSoundTare:     return 1;  // feedback: never worth cutting the boot chime for
    default:             return 0;
  }
}

bool elapsed(uint32_t nowMs, uint32_t sinceMs, uint16_t durationMs) {
  return (uint32_t)(nowMs - sinceMs) >= durationMs;  // wrap-safe
}

}  // namespace

DfPlayer::DfPlayer(ByteSink& port)
    : creakGapMs(1100),
      port_(port),
      holdSince_(0),
      busySince_(0),
      lastCreakAt_(0),
      now_(0),
      holdMs_(0),
      busyMs_(0),
      playing_(kSoundNone),
      waiting_(kSoundNone),
      volume_(0xFF),
      sourceOwed_(false),
      creaked_(false),
      started_(false) {}

void DfPlayer::buildFrame(uint8_t command, uint16_t parameter, uint8_t* out10) {
  out10[0] = 0x7E;
  out10[1] = 0xFF;
  out10[2] = 0x06;
  out10[3] = command;
  out10[4] = 0x00;  // no acknowledgement requested
  out10[5] = (uint8_t)(parameter >> 8);
  out10[6] = (uint8_t)(parameter & 0xFFu);
  uint16_t sum = 0;
  for (uint8_t i = 1; i <= 6; ++i) sum = (uint16_t)(sum + out10[i]);
  const uint16_t checksum = (uint16_t)(0u - sum);
  out10[7] = (uint8_t)(checksum >> 8);
  out10[8] = (uint8_t)(checksum & 0xFFu);
  out10[9] = 0xEF;
}

void DfPlayer::send(uint8_t command, uint16_t parameter, uint16_t holdMs) {
  uint8_t frame[10];
  buildFrame(command, parameter, frame);
  port_.writeBytes(frame, 10);
  holdSince_ = now_;
  holdMs_ = holdMs;
}

void DfPlayer::begin(uint8_t volume, uint32_t nowMs) {
  started_ = true;
  now_ = nowMs;
  playing_ = kSoundNone;
  waiting_ = kSoundNone;
  creaked_ = false;
  // The two commands that set the module up are kept apart from the sounds: whatever asks
  // to be played while the module is still starting, these go out, and they go out first.
  sourceOwed_ = true;
  setVolume(volume);
  holdSince_ = nowMs;
  holdMs_ = kBootDelayMs;
}

void DfPlayer::setVolume(uint8_t volume) { volume_ = volume > 30 ? (uint8_t)30 : volume; }

/// The sound that has the player's attention: the one waiting to go out, else the one
/// playing, else none.
uint8_t DfPlayer::occupiedBy() {
  if (waiting_ != kSoundNone) return waiting_;
  if (playing_ != kSoundNone && elapsed(now_, busySince_, busyMs_)) playing_ = kSoundNone;
  return playing_;
}

void DfPlayer::play(uint8_t sound, uint8_t /*intensity*/, uint8_t /*place*/) {
  if (!started_ || sound == kSoundNone || sound >= kSoundCount) return;

  const uint8_t current = occupiedBy();
  if (current != kSoundNone) {
    if (sound == current) return;  // already on its way or playing: let it finish
    if (priorityOf(sound) < priorityOf(current)) return;
  }
  if (sound == kSoundCreak) {
    if (current != kSoundNone) return;
    if (creaked_ && (uint32_t)(now_ - lastCreakAt_) < creakGapMs) return;
    lastCreakAt_ = now_;
    creaked_ = true;
  }
  waiting_ = sound;  // one slot: the module can only play the latest anyway
}

void DfPlayer::update(uint32_t nowMs) {
  now_ = nowMs;
  if (!started_ || !elapsed(nowMs, holdSince_, holdMs_)) return;
  holdMs_ = 0;  // expired for good: no absolute deadline is kept that the clock could lap

  if (sourceOwed_) {
    sourceOwed_ = false;
    send(kCmdSource, 2, kCommandGapMs);
  } else if (volume_ != 0xFF) {
    send(kCmdVolume, volume_, kCommandGapMs);
    volume_ = 0xFF;
  } else if (waiting_ != kSoundNone) {
    // The sample starts now, not when it was asked for: this is when "busy" begins.
    playing_ = waiting_;
    waiting_ = kSoundNone;
    busySince_ = nowMs;
    busyMs_ = (uint16_t)(ITRUSS_FLASH_U8(&kDuration[playing_]) * 100u);
    send(kCmdPlayMp3Folder, playing_, kCommandGapMs);
  }
}

}  // namespace itruss
