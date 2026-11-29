/**
 * @file Hx711Bank.cpp
 *
 * HX711 serial interface (datasheet, "Serial Interface"):
 *   - DOUT high: conversion in progress. DOUT low: data ready.
 *   - 24 clock pulses shift out the result, MSB first, two's complement.
 *     Each bit appears at most 0.1 us after a rising edge and holds until the next one.
 *   - 1, 2 or 3 more pulses select the next conversion: channel A gain 128, channel B
 *     gain 32, channel A gain 64.
 *   - PD_SCK high time must stay between 0.2 us and 50 us; more than 60 us powers the
 *     chip down.
 *
 * SPDX-License-Identifier: MIT
 */
#include "Hx711Bank.h"

namespace itruss {

namespace {

const uint8_t kFlagFresh = 0x01;
const uint8_t kFlagTimedOut = 0x02;
const uint8_t kFlagReady = 0x04;  // scratch: sampled "data ready" during the current poll

}  // namespace

Hx711Bank::Hx711Bank(Hal& hal, Hx711Channel* channels, uint8_t count)
    : hal_(hal), channels_(channels), timeoutMs_(600), count_(count), extraPulses_(1) {}

void Hx711Bank::begin(uint8_t gain, uint32_t nowMs) {
  extraPulses_ = gain == 64 ? (uint8_t)3 : (gain == 32 ? (uint8_t)2 : (uint8_t)1);
  for (uint8_t i = 0; i < count_; ++i) {
    Hx711Channel& channel = channels_[i];
    hal_.pinOutput(channel.clockPin);
    hal_.pinWrite(channel.clockPin, false);
    // The pull-up makes an unplugged amplifier read as "never ready" instead of as noise.
    hal_.pinInput(channel.dataPin, true);
    channel.raw = 0;
    channel.lastData = nowMs;
    channel.flags = 0;
  }
}

bool Hx711Bank::firstOfGroup(uint8_t channel) const {
  for (uint8_t j = 0; j < channel; ++j) {
    if (channels_[j].clockPin == channels_[channel].clockPin) return false;
  }
  return true;
}

void Hx711Bank::pulse(uint8_t clockPin) {
  hal_.enterCritical();
  hal_.pinWrite(clockPin, true);
  hal_.delayMicros(1);
  hal_.pinWrite(clockPin, false);
  hal_.exitCritical();
  hal_.delayMicros(1);
}

void Hx711Bank::readGroup(uint8_t clockPin, uint32_t nowMs) {
  for (uint8_t i = 0; i < count_; ++i) {
    if (channels_[i].clockPin == clockPin && (channels_[i].flags & kFlagReady)) channels_[i].raw = 0;
  }

  for (uint8_t shift = 0; shift < 24; ++shift) {
    pulse(clockPin);
    for (uint8_t i = 0; i < count_; ++i) {
      Hx711Channel& channel = channels_[i];
      if (channel.clockPin != clockPin || !(channel.flags & kFlagReady)) continue;
      channel.raw = (int32_t)(((uint32_t)channel.raw << 1) | (hal_.pinRead(channel.dataPin) ? 1u : 0u));
    }
  }
  for (uint8_t p = 0; p < extraPulses_; ++p) pulse(clockPin);

  for (uint8_t i = 0; i < count_; ++i) {
    Hx711Channel& channel = channels_[i];
    if (channel.clockPin != clockPin || !(channel.flags & kFlagReady)) continue;
    uint32_t value = (uint32_t)channel.raw & (uint32_t)0x00FFFFFF;
    if (value & (uint32_t)0x00800000) value |= (uint32_t)0xFF000000;  // sign-extend 24 -> 32 bits
    channel.raw = (int32_t)value;
    channel.lastData = nowMs;
    channel.flags = (uint8_t)((channel.flags | kFlagFresh) & (uint8_t)~kFlagTimedOut);
  }
}

uint8_t Hx711Bank::poll(uint32_t nowMs) {
  uint8_t delivered = 0;
  for (uint8_t first = 0; first < count_; ++first) {
    if (!firstOfGroup(first)) continue;
    const uint8_t clockPin = channels_[first].clockPin;

    // Sample "data ready" for the whole group in one go.
    uint8_t ready = 0;
    uint8_t waiting = 0;
    for (uint8_t i = first; i < count_; ++i) {
      Hx711Channel& channel = channels_[i];
      if (channel.clockPin != clockPin) continue;
      if (!hal_.pinRead(channel.dataPin)) {
        channel.flags = (uint8_t)(channel.flags | kFlagReady);
        ++ready;
        continue;
      }
      channel.flags = (uint8_t)(channel.flags & (uint8_t)~kFlagReady);
      if ((uint32_t)(nowMs - channel.lastData) >= timeoutMs_) {
        channel.flags = (uint8_t)(channel.flags | kFlagTimedOut);
      }
      if (!(channel.flags & kFlagTimedOut)) ++waiting;
    }

    // Amplifiers on a shared clock are clocked out together, which also keeps their
    // conversions in step. Wait for every amplifier that is still alive; one that has
    // stopped answering must not hold up the rest.
    if (ready > 0 && waiting == 0) {
      readGroup(clockPin, nowMs);
      delivered = (uint8_t)(delivered + ready);
    }
  }
  return delivered;
}

bool Hx711Bank::takeFresh(uint8_t channel) {
  if (channel >= count_ || !(channels_[channel].flags & kFlagFresh)) return false;
  channels_[channel].flags = (uint8_t)(channels_[channel].flags & (uint8_t)~kFlagFresh);
  return true;
}

bool Hx711Bank::timedOut(uint8_t channel) const {
  return channel < count_ && (channels_[channel].flags & kFlagTimedOut) != 0;
}

void Hx711Bank::powerDown() {
  for (uint8_t i = 0; i < count_; ++i) {
    if (!firstOfGroup(i)) continue;
    hal_.pinWrite(channels_[i].clockPin, false);
    hal_.pinWrite(channels_[i].clockPin, true);  // held high: asleep after 60 us
  }
  hal_.delayMicros(100);
}

void Hx711Bank::powerUp(uint32_t nowMs) {
  for (uint8_t i = 0; i < count_; ++i) {
    if (firstOfGroup(i)) hal_.pinWrite(channels_[i].clockPin, false);
    channels_[i].lastData = nowMs;
    channels_[i].flags = 0;
  }
}

}  // namespace itruss
