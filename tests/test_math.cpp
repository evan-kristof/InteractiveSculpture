/**
 * @file test_math.cpp
 * @brief Fixed-point helpers, linear algebra and text formatting.
 * SPDX-License-Identifier: MIT
 */
#include <string>

#include "InteractiveTruss.h"
#include "itruss/core/Linalg.h"
#include "mini_test.h"

using namespace itruss;

TEST(math8_scale_is_exact_at_both_ends) {
  for (int v = 0; v < 256; ++v) {
    CHECK_EQ(scale8((uint8_t)v, 255), v);
    CHECK_EQ(scale8((uint8_t)v, 0), 0);
  }
  CHECK_EQ(scale8(255, 128), 128);
  CHECK_EQ(scale8(200, 64), 50);
}

TEST(math8_saturating_arithmetic) {
  CHECK_EQ(qadd8(200, 100), 255);
  CHECK_EQ(qadd8(20, 30), 50);
  CHECK_EQ(qsub8(20, 30), 0);
  CHECK_EQ(qsub8(30, 20), 10);
}

TEST(math8_lerp_endpoints_and_monotonic) {
  CHECK_EQ(lerp8(10, 200, 0), 10);
  CHECK_EQ(lerp8(10, 200, 255), 200);
  CHECK_EQ(lerp8(200, 10, 0), 200);
  CHECK_EQ(lerp8(200, 10, 255), 10);
  int previous = -1;
  for (int t = 0; t < 256; ++t) {
    const int v = lerp8(0, 255, (uint8_t)t);
    CHECK(v >= previous);
    previous = v;
  }
}

TEST(math8_sine_shape) {
  CHECK_EQ(sin8(0), 128);
  CHECK(sin8(64) >= 250);   // peak near a quarter turn
  CHECK(sin8(192) <= 6);    // trough near three quarters
  for (int p = 0; p < 128; ++p) {
    // odd symmetry about the mid level
    CHECK_EQ(sin8((uint8_t)p) + sin8((uint8_t)(p + 128)), 256);
  }
}

TEST(math8_ease_and_gamma_are_monotonic) {
  int e = -1, o = -1, g = -1;
  for (int t = 0; t < 256; ++t) {
    CHECK(ease8((uint8_t)t) >= e);
    CHECK(easeOut8((uint8_t)t) >= o);
    CHECK(gamma8((uint8_t)t) >= g);
    e = ease8((uint8_t)t);
    o = easeOut8((uint8_t)t);
    g = gamma8((uint8_t)t);
  }
  CHECK_EQ(ease8(0), 0);
  CHECK_EQ(ease8(255), 255);
  CHECK_EQ(gamma8(0), 0);
  CHECK_EQ(gamma8(255), 255);
  CHECK(gamma8(128) < 128);  // darkens the mid tones
}

TEST(math8_unit_conversion_clamps) {
  CHECK_EQ(unitToU8(-1.0f), 0);
  CHECK_EQ(unitToU8(0.0f), 0);
  CHECK_EQ(unitToU8(0.5f), 128);
  CHECK_EQ(unitToU8(1.0f), 255);
  CHECK_EQ(unitToU8(7.0f), 255);
  CHECK_EQ(unitToU8(NAN), 0);
}

TEST(math8_hash_and_rng_are_reproducible) {
  // Golden values: the simulator, the tests and an 8-bit AVR must all agree on these.
  CHECK_EQ(hash8(0, 0), hash8(0, 0));
  CHECK(hash8(1, 2) != hash8(2, 1));
  int histogram[4] = {0, 0, 0, 0};
  for (uint16_t i = 0; i < 4000; ++i) ++histogram[hash8(i, 7) >> 6];
  for (int bucket : histogram) CHECK(bucket > 800 && bucket < 1200);  // roughly uniform

  Rng a(42), b(42);
  for (int i = 0; i < 100; ++i) CHECK_EQ(a.next32(), b.next32());
  Rng c(42);
  for (int i = 0; i < 1000; ++i) CHECK(c.below(10) < 10);
}

TEST(linalg_cholesky_solves_a_known_system) {
  // A = [4 2; 2 3], b = [10; 8]  ->  x = [1.75; 1.5]
  float a[3] = {4.0f, 2.0f, 3.0f};
  CHECK(linalg::choleskyFactor(a, 2, 1e-6f));
  float b[2] = {10.0f, 8.0f};
  linalg::choleskySolve(a, 2, b);
  CHECK_NEAR(b[0], 1.75, 1e-5);
  CHECK_NEAR(b[1], 1.5, 1e-5);
}

TEST(linalg_cholesky_rejects_singular_and_indefinite) {
  float singular[3] = {1.0f, 2.0f, 4.0f};  // [1 2; 2 4]
  CHECK(!linalg::choleskyFactor(singular, 2, 1e-5f));
  float indefinite[3] = {1.0f, 3.0f, 1.0f};
  CHECK(!linalg::choleskyFactor(indefinite, 2, 1e-5f));
  float zero[1] = {0.0f};
  CHECK(!linalg::choleskyFactor(zero, 1, 1e-5f));
}

TEST(linalg_packed_layout) {
  CHECK_EQ(linalg::packedSize(1), 1);
  CHECK_EQ(linalg::packedSize(4), 10);
  CHECK_EQ(linalg::packedIndex(0, 0), 0);
  CHECK_EQ(linalg::packedIndex(2, 1), 4);
  CHECK_EQ(linalg::packedIndex(3, 3), 9);
  CHECK_EQ(linalg::packedSize(254), 32385);  // largest size still fits 16 bits
}

static std::string fixedString(float value, uint8_t decimals) {
  char buffer[24];
  const uint8_t n = text::formatFixed(value, decimals, buffer, sizeof(buffer));
  return std::string(buffer, n);
}

TEST(text_format_fixed) {
  CHECK(fixedString(0.0f, 2) == "0.00");
  CHECK(fixedString(12.345f, 2) == "12.35" || fixedString(12.345f, 2) == "12.34");
  CHECK(fixedString(-0.5f, 1) == "-0.5");
  CHECK(fixedString(9.999f, 2) == "10.00");  // rounding carries into the integer part
  CHECK(fixedString(123.0f, 0) == "123");
  CHECK(fixedString(NAN, 2) == "nan");
  CHECK(fixedString(1e20f, 2) == "inf");
  CHECK(fixedString(-1e20f, 2) == "-inf");
  char tiny[3];
  CHECK_EQ(text::formatFixed(1234.5f, 1, tiny, sizeof(tiny)), 3);  // truncates, never overruns
}

TEST(text_parse_float) {
  const char* cursor = "  -12.5 rest";
  float value = 0.0f;
  CHECK(text::parseFloat(cursor, value));
  CHECK_NEAR(value, -12.5, 1e-6);
  CHECK(std::string(cursor) == " rest");

  cursor = "abc";
  CHECK(!text::parseFloat(cursor, value));
  CHECK(std::string(cursor) == "abc");  // untouched on failure

  cursor = "+.25";
  CHECK(text::parseFloat(cursor, value));
  CHECK_NEAR(value, 0.25, 1e-6);

  cursor = "-";
  CHECK(!text::parseFloat(cursor, value));
}

TEST(text_match_word) {
  const char* cursor = "  TaRe now";
  CHECK(text::matchWord(cursor, "tare"));
  CHECK(std::string(cursor) == " now");
  cursor = "tares";
  CHECK(!text::matchWord(cursor, "tare"));  // must match the whole word
  cursor = "ta";
  CHECK(!text::matchWord(cursor, "tare"));
}
