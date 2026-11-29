/**
 * @file Text.h
 * @brief Minimal text output and parsing, without printf, String or strtod.
 *
 * printf with float support costs roughly 3 KB of flash on an ATmega328P and
 * the Arduino String class fragments its 2 KB heap. The serial console, the
 * telemetry stream and the LCD all go through these few helpers instead.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_APP_TEXT_H
#define ITRUSS_APP_TEXT_H

#include "../core/Platform.h"

namespace itruss {

/** A byte-oriented text channel: a serial port, a test buffer, a network socket. */
class TextPort {
 public:
  /** @return the next received byte, or -1 if nothing is waiting. */
  virtual int readByte() = 0;
  /** Send one byte. A port whose buffer is full may wait here until there is room. */
  virtual void writeByte(uint8_t value) = 0;
  /**
   * How many bytes writeByte() takes right now without waiting, or -1 if the port cannot
   * tell (writing is then taken to cost no time, which is true of a PC and of a test).
   * The console's telemetry stream goes by this, so that it never waits for a serial port.
   */
  virtual int writeRoom() { return -1; }

 protected:
  ~TextPort() {}
};

/** Formats values straight onto a TextPort. */
class TextWriter {
 public:
  explicit TextWriter(TextPort& port) : port_(port) {}

  TextWriter& ch(char c);
  /** A string stored with ITRUSS_STR(). */
  TextWriter& text(FlashString s);
  /** A string in RAM. */
  TextWriter& ram(const char* s);
  TextWriter& number(int32_t value);
  /** Fixed-point decimal, rounded; prints "nan" / "inf" for non-finite values. */
  TextWriter& fixed(float value, uint8_t decimals);
  TextWriter& newline();

 private:
  TextPort& port_;
};

namespace text {

/** Format a float into buffer as fixed-point decimal. @return number of characters written. */
uint8_t formatFixed(float value, uint8_t decimals, char* buffer, uint8_t capacity);

/** Format an unsigned integer. @return number of characters written. */
uint8_t formatUnsigned(uint32_t value, char* buffer, uint8_t capacity);

/**
 * Parse a decimal number such as "-12.5". Advances `cursor` past it.
 * @return false if no number starts at the cursor
 */
bool parseFloat(const char*& cursor, float& out);

/** Skip spaces. */
void skipSpaces(const char*& cursor);

/**
 * Case-insensitive match of the word at the cursor against a keyword stored with
 * ITRUSS_STR(). On success the cursor moves past the word.
 */
bool matchWord(const char*& cursor, FlashString keyword);

}  // namespace text
}  // namespace itruss

#endif  // ITRUSS_APP_TEXT_H
