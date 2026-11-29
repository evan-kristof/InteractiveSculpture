/**
 * @file host_main.cpp
 * @brief Desktop build of the parity routine (see Parity/parity.h and run.py).
 * SPDX-License-Identifier: MIT
 */
#include <cstdio>

#include "Parity/parity.h"

struct Stdout : itruss::TextPort {
  int readByte() override { return -1; }
  void writeByte(uint8_t value) override { std::fputc(value, stdout); }
};

int main() {
  Stdout port;
  parity::run(port);
  return 0;
}
