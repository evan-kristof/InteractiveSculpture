/**
 * @file StatusDisplay.cpp
 * SPDX-License-Identifier: MIT
 */
#include "StatusDisplay.h"

#include "../core/Math8.h"
#include "Text.h"

namespace itruss {

namespace {

const uint16_t kRankPeriodMs = 1000;  // how often the "two busiest members" are re-picked

/// Write `count` characters right-aligned into dst[0..width).
void rightAlign(char* dst, uint8_t width, const char* src, uint8_t count) {
  if (count > width) count = width;
  for (uint8_t i = 0; i < width; ++i) dst[i] = ' ';
  for (uint8_t i = 0; i < count; ++i) dst[width - count + i] = src[i];
}

}  // namespace

StatusDisplay::StatusDisplay(CharDisplay& display, uint8_t columns)
    : display_(display),
      lastRefresh_(0),
      lastRank_(0),
      refreshMs_(200),
      columns_(columns > kMaxColumns ? kMaxColumns : columns),
      started_(false) {
  shown_[0] = 0;
  shown_[1] = 1;
  unit_[0] = 'l';
  unit_[1] = 'b';
  for (uint8_t r = 0; r < 2; ++r) {
    for (uint8_t c = 0; c < kMaxColumns; ++c) {
      wanted_[r][c] = ' ';
      actual_[r][c] = '\0';  // differs from anything printable: forces a full first draw
    }
  }
}

void StatusDisplay::message(uint8_t rowIndex, FlashString text) {
  char* row = wanted_[rowIndex];
  uint8_t c = 0;
  for (; c < columns_; ++c, ++text) {
    const char ch = (char)ITRUSS_FLASH_U8(text);
    if (ch == '\0') break;
    row[c] = ch;
  }
  for (; c < columns_; ++c) row[c] = ' ';
}

void StatusDisplay::memberRow(const Structure& structure, uint8_t member, char* row) const {
  // "M03 T 12.3lb 87%"
  //  0123456789012345
  for (uint8_t c = 0; c < columns_; ++c) row[c] = ' ';
  const uint8_t number = (uint8_t)(member + 1u);
  row[0] = 'M';
  row[1] = (char)('0' + (number / 10u) % 10u);
  row[2] = (char)('0' + number % 10u);

  const MemberState& s = structure.member(member);
  if (s.faulted || s.phase == kMemberSnapped) {
    // "M03 * BUCKLED *": say how it failed - the two look different on the sculpture too.
    FlashString text = s.faulted ? ITRUSS_STR("NO SIGNAL")
                                 : (s.failure == kFailBuckle ? ITRUSS_STR("* BUCKLED *")
                                                             : ITRUSS_STR("* SNAPPED *"));
    for (uint8_t c = 4; c < columns_; ++c, ++text) {
      const char ch = (char)ITRUSS_FLASH_U8(text);
      if (ch == '\0') break;
      row[c] = ch;
    }
    return;
  }

  char buffer[8];
  const float magnitude = absf(s.force);
  row[4] = magnitude < 0.05f ? '-' : (s.force >= 0.0f ? 'T' : 'C');
  uint8_t length = text::formatFixed(magnitude, magnitude < 100.0f ? 1 : 0, buffer, sizeof(buffer));
  rightAlign(row + 5, 5, buffer, length);
  row[10] = unit_[0];
  row[11] = unit_[1];

  uint32_t percent = (uint32_t)(s.utilization * 100.0f + 0.5f);
  if (percent > (uint32_t)999) percent = (uint32_t)999;
  length = text::formatUnsigned(percent, buffer, sizeof(buffer));
  rightAlign(row + 12, 3, buffer, length);
  row[15] = '%';
}

void StatusDisplay::compose(const Structure& structure, uint32_t nowMs) {
  const uint8_t state = (uint8_t)structure.state();
  if (structure.alarm()) {
    message(0, ITRUSS_STR("!! TOO MUCH !!"));
    message(1, ITRUSS_STR("ease off"));
    return;
  }
  switch (state) {
    case kStateFault:
      message(0, ITRUSS_STR("SENSOR FAULT"));
      message(1, ITRUSS_STR("check wiring"));
      return;
    case kStateCollapsed:
      message(0, ITRUSS_STR("** COLLAPSE **"));
      message(1, ITRUSS_STR("let go to reset"));
      return;
    case kStateHealing:
      message(0, ITRUSS_STR("re-welding..."));
      message(1, ITRUSS_STR(""));
      return;
    case kStateRest:
      if (structure.brokenCount() == 0) {
        message(0, ITRUSS_STR("Truss sculpture"));
        message(1, ITRUSS_STR("push or pull me!"));
        return;
      }
      break;
    default:
      break;
  }

  const uint8_t members = structure.memberCount();
  if (members > 2 && (uint32_t)(nowMs - lastRank_) >= kRankPeriodMs) {
    // Pick the two members worth looking at: snapped ones first, then by utilization.
    lastRank_ = nowMs;
    uint8_t first = 0;
    uint8_t second = 1;
    float best = -1.0f;
    float runnerUp = -1.0f;
    for (uint8_t m = 0; m < members; ++m) {
      const MemberState& s = structure.member(m);
      const float score = s.phase == kMemberSnapped ? 10.0f : s.utilization;
      if (score > best) {
        runnerUp = best;
        second = first;
        best = score;
        first = m;
      } else if (score > runnerUp) {
        runnerUp = score;
        second = m;
      }
    }
    // Keep them in member order so the rows do not swap back and forth.
    shown_[0] = first < second ? first : second;
    shown_[1] = first < second ? second : first;
  }

  for (uint8_t r = 0; r < 2; ++r) {
    if (shown_[r] < members) {
      memberRow(structure, shown_[r], wanted_[r]);
    } else {
      message(r, ITRUSS_STR(""));
    }
  }
}

void StatusDisplay::flush() {
  for (uint8_t r = 0; r < 2; ++r) {
    bool positioned = false;
    for (uint8_t c = 0; c < columns_; ++c) {
      if (wanted_[r][c] == actual_[r][c]) {
        positioned = false;
        continue;
      }
      if (!positioned) {
        display_.setCursor(c, r);
        positioned = true;  // the display advances its own cursor after each character
      }
      display_.writeChar(wanted_[r][c]);
      actual_[r][c] = wanted_[r][c];
    }
  }
}

void StatusDisplay::update(const Structure& structure, uint32_t nowMs) {
  if (started_ && (uint32_t)(nowMs - lastRefresh_) < refreshMs_) return;
  started_ = true;
  lastRefresh_ = nowMs;
  compose(structure, nowMs);
  flush();
}

}  // namespace itruss
