/**
 * @file Math8.h
 * @brief Small fixed-point helpers used by the light and sound engines.
 *
 * Per-pixel work is done in 8-bit fixed point so a full frame costs a few
 * hundred microseconds on an ATmega instead of tens of milliseconds of
 * software floating point. Every expression is written with explicit widths:
 * `int` is 16 bits on AVR and 32 bits everywhere else, and the results must
 * match bit-for-bit on both (the unit tests and the simulator rely on it).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_MATH8_H
#define ITRUSS_CORE_MATH8_H

#include "Platform.h"

namespace itruss {

/** value * scale / 255, exact at both ends (scale 255 returns value). */
inline uint8_t scale8(uint8_t value, uint8_t scale) {
  return (uint8_t)(((uint16_t)value * ((uint16_t)scale + 1u)) >> 8);
}

/** Saturating add. */
inline uint8_t qadd8(uint8_t a, uint8_t b) {
  uint16_t sum = (uint16_t)((uint16_t)a + (uint16_t)b);
  return sum > 255u ? (uint8_t)255 : (uint8_t)sum;
}

/** Saturating subtract. */
inline uint8_t qsub8(uint8_t a, uint8_t b) { return a > b ? (uint8_t)(a - b) : (uint8_t)0; }

/** Linear blend from a (t = 0) to b (t = 255). */
inline uint8_t lerp8(uint8_t a, uint8_t b, uint8_t t) {
  return b >= a ? (uint8_t)(a + scale8((uint8_t)(b - a), t))
                : (uint8_t)(a - scale8((uint8_t)(a - b), t));
}

/**
 * Sine of a phase where 256 is one full turn. Returns 128 + 126 * sin().
 * Parabolic approximation (max error about 5 %), no table.
 */
inline uint8_t sin8(uint8_t phase) {
  uint8_t x = (uint8_t)(phase & 0x7F);
  uint16_t y = (uint16_t)((uint16_t)x * (uint16_t)(127u - x));  // 0..4032
  uint8_t amplitude = (uint8_t)(y >> 5);                        // 0..126
  return (phase & 0x80) ? (uint8_t)(128u - amplitude) : (uint8_t)(128u + amplitude);
}

/** Triangle wave: 0 at phase 0, 254 at phase 127/128, back to 0. */
inline uint8_t tri8(uint8_t phase) {
  return phase < 128 ? (uint8_t)(phase << 1) : (uint8_t)((uint8_t)(255u - phase) << 1);
}

/** Quadratic ease-in / ease-out of t in 0..255. */
inline uint8_t ease8(uint8_t t) {
  if (t < 128) {
    return (uint8_t)(((uint16_t)t * (uint16_t)t) >> 7);
  }
  uint8_t r = (uint8_t)(255u - t);
  return (uint8_t)(255u - (uint8_t)(((uint16_t)r * (uint16_t)r) >> 7));
}

/** Ease-out only: fast start, soft landing. */
inline uint8_t easeOut8(uint8_t t) {
  uint8_t r = (uint8_t)(255u - t);
  return (uint8_t)(255u - scale8(r, r));
}

/** Perceptual brightness correction (gamma 2.0), 0 stays 0 and 255 stays 255. */
inline uint8_t gamma8(uint8_t v) {
  return (uint8_t)(((uint16_t)((uint16_t)v * (uint16_t)v) + 255u) >> 8);
}

/**
 * The inverse of gamma8(): the level to ask for so that an LED gives `light` of 255 of its
 * full light. Used where light moves from one LED to the next, so that what one LED loses
 * the next one gains and the total stays put.
 */
inline uint8_t sqrt8(uint8_t light) {
  const uint16_t target = (uint16_t)((uint16_t)light * 255u);  // at most 255 squared
  uint8_t root = 0;
  for (uint8_t bit = 0x80; bit != 0; bit = (uint8_t)(bit >> 1)) {
    const uint8_t trial = (uint8_t)(root | bit);
    if ((uint16_t)((uint16_t)trial * (uint16_t)trial) <= target) root = trial;
  }
  return root;
}

/** Clamp a 0..1 float to 0..255. */
inline uint8_t unitToU8(float unit) {
  if (!(unit > 0.0f)) return 0;  // also catches NaN
  if (unit >= 1.0f) return 255;
  return (uint8_t)(unit * 255.0f + 0.5f);
}

/** Stateless 8-bit hash of two 16-bit keys; drives sparks and flicker. */
inline uint8_t hash8(uint16_t a, uint16_t b) {
  // Multiply as `unsigned`: a uint16_t promotes to a *signed* 32-bit int on ARM/ESP32 and
  // 65535 * 40503 would overflow it. Truncating to 16 bits gives the same value everywhere.
  uint16_t h = (uint16_t)((uint16_t)((unsigned)a * 40503u) ^ (uint16_t)((unsigned)b * 30011u));
  h = (uint16_t)(h ^ (uint16_t)(h >> 7));
  h = (uint16_t)((unsigned)h * 11279u);
  h = (uint16_t)(h ^ (uint16_t)(h >> 9));
  return (uint8_t)(h ^ (uint16_t)(h >> 5));
}

/** xorshift32 pseudo random generator: tiny, fast and reproducible. */
class Rng {
 public:
  explicit Rng(uint32_t seed = (uint32_t)0x1234ABCD) : state_(seed ? seed : (uint32_t)0x1234ABCD) {}

  void seed(uint32_t seed) { state_ = seed ? seed : (uint32_t)0x1234ABCD; }

  uint32_t next32() {
    uint32_t x = state_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state_ = x;
    return x;
  }

  uint8_t next8() { return (uint8_t)(next32() >> 24); }
  uint16_t next16() { return (uint16_t)(next32() >> 16); }

  /** Uniform integer in [0, bound). */
  uint16_t below(uint16_t bound) {
    return (uint16_t)(((uint32_t)next16() * (uint32_t)bound) >> 16);
  }

 private:
  uint32_t state_;
};

inline float absf(float v) { return v < 0.0f ? -v : v; }

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

}  // namespace itruss

#endif  // ITRUSS_CORE_MATH8_H
