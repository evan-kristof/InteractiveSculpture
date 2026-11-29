/**
 * @file StatusDisplay.h
 * @brief Live readout on a character LCD (16x2 or 20x2), as on the 2021 build.
 *
 * While the sculpture is loaded each row shows one member:
 *
 *     M03 T 12.3lb 87%        member 3, tension, 12.3 lb, at 87 % of its capacity
 *     M07 * SNAPPED *         member 7 failed in tension ("* BUCKLED *": in compression)
 *
 * With more than two members the two busiest ones are shown. Only characters
 * that changed are rewritten and nothing ever waits, so the display cannot
 * slow the lights down (the 2021 sketch spent 500 ms per update in delay()).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_APP_STATUS_DISPLAY_H
#define ITRUSS_APP_STATUS_DISPLAY_H

#include "../core/Platform.h"
#include "../core/Structure.h"

namespace itruss {

/** A character display: HD44780 LCD (parallel or I2C), VFD, a test buffer. */
class CharDisplay {
 public:
  virtual void setCursor(uint8_t column, uint8_t row) = 0;
  virtual void writeChar(char c) = 0;

 protected:
  ~CharDisplay() {}
};

class StatusDisplay {
 public:
  /** @param columns 16 or 20 */
  explicit StatusDisplay(CharDisplay& display, uint8_t columns = 16);

  /** Two-character force unit shown after the number (default "lb"). */
  void setUnit(char first, char second) {
    unit_[0] = first;
    unit_[1] = second;
  }
  /** Minimum time between refreshes (default 200 ms). */
  void setRefreshMs(uint16_t refreshMs) { refreshMs_ = refreshMs; }

  /** Redraw if due. Never blocks. */
  void update(const Structure& structure, uint32_t nowMs);

  static const uint8_t kMaxColumns = 20;

 private:
  void compose(const Structure& structure, uint32_t nowMs);
  void memberRow(const Structure& structure, uint8_t member, char* row) const;
  void message(uint8_t rowIndex, FlashString text);
  void flush();

  CharDisplay& display_;
  uint32_t lastRefresh_;
  uint32_t lastRank_;
  uint16_t refreshMs_;
  uint8_t columns_;
  uint8_t shown_[2];
  char unit_[2];
  char wanted_[2][kMaxColumns];
  char actual_[2][kMaxColumns];
  bool started_;
};

}  // namespace itruss

#endif  // ITRUSS_APP_STATUS_DISPLAY_H
