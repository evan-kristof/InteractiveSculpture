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
/// 100 ms (index = SoundId). A little less than the file: the last of a reverb tail may be cut.
const uint8_t kDuration[kSoundCount] ITRUSS_FLASH = {0, 15, 8, 12, 18, 18, 17, 40, 26, 12, 10, 6};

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

}  // namespace

DfPlayer::DfPlayer(ByteSink& port)
    : creakGapMs(1100),
      port_(port),
      nextSendAt_(0),
      busyUntil_(0),
      lastCreakAt_(0),
      now_(0),
      head_(0),
      queued_(0),
      playing_(kSoundNone),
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

void DfPlayer::enqueue(uint8_t command, uint16_t parameter) {
  if (queued_ >= 4) {
    // Full: the oldest command is the least relevant one by now.
    head_ = (uint8_t)((head_ + 1u) & 3u);
    --queued_;
  }
  const uint8_t slot = (uint8_t)((head_ + queued_) & 3u);
  queue_[slot].command = command;
  queue_[slot].parameter = parameter;
  ++queued_;
}

void DfPlayer::begin(uint8_t volume, uint32_t nowMs) {
  started_ = true;
  now_ = nowMs;
  head_ = 0;
  queued_ = 0;
  playing_ = kSoundNone;
  nextSendAt_ = nowMs + kBootDelayMs;
  busyUntil_ = nowMs;
  lastCreakAt_ = nowMs;
  enqueue(kCmdSource, 2);
  setVolume(volume);
}

void DfPlayer::setVolume(uint8_t volume) { enqueue(kCmdVolume, volume > 30 ? 30 : volume); }

void DfPlayer::play(uint8_t sound, uint8_t /*intensity*/, uint8_t /*place*/) {
  if (!started_ || sound == kSoundNone || sound >= kSoundCount) return;

  const bool busy = (int32_t)(busyUntil_ - now_) > 0;
  if (busy && priorityOf(sound) < priorityOf(playing_)) return;
  if (sound == kSoundCreak) {
    if (busy || (uint32_t)(now_ - lastCreakAt_) < creakGapMs) return;
    lastCreakAt_ = now_;
  }

  playing_ = sound;
  busyUntil_ = now_ + (uint32_t)ITRUSS_FLASH_U8(&kDuration[sound]) * (uint32_t)100;
  enqueue(kCmdPlayMp3Folder, sound);
}

void DfPlayer::update(uint32_t nowMs) {
  now_ = nowMs;
  if (!started_ || queued_ == 0) return;
  if ((int32_t)(nowMs - nextSendAt_) < 0) return;

  uint8_t frame[10];
  buildFrame(queue_[head_].command, queue_[head_].parameter, frame);
  port_.writeBytes(frame, 10);
  head_ = (uint8_t)((head_ + 1u) & 3u);
  --queued_;
  nextSendAt_ = nowMs + kCommandGapMs;
}

}  // namespace itruss
