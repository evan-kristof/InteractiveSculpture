/**
 * @file Text.cpp
 * SPDX-License-Identifier: MIT
 */
#include "Text.h"

namespace itruss {

namespace text {

uint8_t formatUnsigned(uint32_t value, char* buffer, uint8_t capacity) {
  char digits[10];
  uint8_t count = 0;
  do {
    digits[count++] = (char)('0' + (uint8_t)(value % (uint32_t)10));
    value /= (uint32_t)10;
  } while (value != 0 && count < 10);
  uint8_t written = 0;
  while (count > 0 && written < capacity) buffer[written++] = digits[--count];
  return written;
}

uint8_t formatFixed(float value, uint8_t decimals, char* buffer, uint8_t capacity) {
  uint8_t written = 0;
  if (capacity == 0) return 0;

  if (value != value) {  // NaN
    const char nan[3] = {'n', 'a', 'n'};
    for (uint8_t i = 0; i < 3 && written < capacity; ++i) buffer[written++] = nan[i];
    return written;
  }
  if (value < 0.0f) {
    buffer[written++] = '-';
    value = -value;
  }
  if (value > 4.0e9f) {
    const char inf[3] = {'i', 'n', 'f'};
    for (uint8_t i = 0; i < 3 && written < capacity; ++i) buffer[written++] = inf[i];
    return written;
  }

  if (decimals > 6) decimals = 6;
  uint32_t scale = 1;
  for (uint8_t i = 0; i < decimals; ++i) scale *= (uint32_t)10;

  uint32_t whole = (uint32_t)value;
  uint32_t fraction = (uint32_t)((value - (float)whole) * (float)scale + 0.5f);
  if (fraction >= scale) {  // rounding carried into the integer part
    fraction -= scale;
    ++whole;
  }

  written = (uint8_t)(written + formatUnsigned(whole, buffer + written, (uint8_t)(capacity - written)));
  if (decimals == 0 || written >= capacity) return written;
  buffer[written++] = '.';
  for (uint32_t place = scale / (uint32_t)10; place > 0 && written < capacity; place /= (uint32_t)10) {
    buffer[written++] = (char)('0' + (uint8_t)((fraction / place) % (uint32_t)10));
  }
  return written;
}

void skipSpaces(const char*& cursor) {
  while (*cursor == ' ' || *cursor == '\t') ++cursor;
}

bool parseFloat(const char*& cursor, float& out) {
  skipSpaces(cursor);
  const char* p = cursor;
  bool negative = false;
  if (*p == '-' || *p == '+') {
    negative = *p == '-';
    ++p;
  }
  bool any = false;
  float value = 0.0f;
  while (*p >= '0' && *p <= '9') {
    value = value * 10.0f + (float)(*p - '0');
    any = true;
    ++p;
  }
  if (*p == '.') {
    ++p;
    float place = 0.1f;
    while (*p >= '0' && *p <= '9') {
      value += (float)(*p - '0') * place;
      place *= 0.1f;
      any = true;
      ++p;
    }
  }
  if (!any) return false;
  out = negative ? -value : value;
  cursor = p;
  return true;
}

bool matchWord(const char*& cursor, FlashString keyword) {
  skipSpaces(cursor);
  const char* p = cursor;
  for (;; ++p, ++keyword) {
    const char want = (char)ITRUSS_FLASH_U8(keyword);
    if (want == '\0') break;
    char have = *p;
    if (have >= 'A' && have <= 'Z') have = (char)(have - 'A' + 'a');
    if (have != want) return false;
  }
  if (*p != '\0' && *p != ' ' && *p != '\t') return false;  // the word goes on
  cursor = p;
  return true;
}

}  // namespace text

TextWriter& TextWriter::ch(char c) {
  port_.writeByte((uint8_t)c);
  return *this;
}

TextWriter& TextWriter::text(FlashString s) {
  for (;; ++s) {
    const uint8_t c = ITRUSS_FLASH_U8(s);
    if (c == 0) break;
    port_.writeByte(c);
  }
  return *this;
}

TextWriter& TextWriter::ram(const char* s) {
  while (*s != '\0') port_.writeByte((uint8_t)*s++);
  return *this;
}

TextWriter& TextWriter::number(int32_t value) {
  char buffer[11];
  uint32_t magnitude = (uint32_t)value;
  if (value < 0) {
    port_.writeByte('-');
    magnitude = (uint32_t)0 - magnitude;
  }
  const uint8_t length = text::formatUnsigned(magnitude, buffer, sizeof(buffer));
  for (uint8_t i = 0; i < length; ++i) port_.writeByte((uint8_t)buffer[i]);
  return *this;
}

TextWriter& TextWriter::fixed(float value, uint8_t decimals) {
  char buffer[20];
  const uint8_t length = text::formatFixed(value, decimals, buffer, sizeof(buffer));
  for (uint8_t i = 0; i < length; ++i) port_.writeByte((uint8_t)buffer[i]);
  return *this;
}

TextWriter& TextWriter::newline() {
  port_.writeByte('\r');
  port_.writeByte('\n');
  return *this;
}

}  // namespace itruss
