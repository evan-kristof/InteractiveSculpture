/**
 * @file parity.h
 * @brief One deterministic work-out of the library, to be run on different processors.
 *
 * The desktop unit tests cannot see the things that only go wrong on an 8-bit AVR: a 16-bit
 * `int` silently overflowing in fixed-point code, or the soft-float library rounding
 * differently. This routine exercises the fixed-point helpers, the solver, the estimator, the
 * failure state machine and the light engine, and prints what it finds. run.py builds it for
 * the host and for an ATmega2560, runs the AVR binary in the simavr simulator, and compares
 * the two transcripts: integers must match exactly, floating-point values to three decimals.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_PARITY_H
#define ITRUSS_PARITY_H

#include <InteractiveTruss.h>

namespace parity {

using namespace itruss;

inline uint16_t crc16(uint16_t crc, uint8_t value) {
  crc = (uint16_t)(crc ^ (uint16_t)((uint16_t)value << 8));
  for (uint8_t i = 0; i < 8; ++i) {
    crc = (crc & 0x8000u) ? (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
  }
  return crc;
}

/// Counts frames and adds up everything the light engine draws, without storing pixels.
class SumSink : public PixelSink {
 public:
  explicit SumSink(uint16_t pixels) : frames(0), sum(0), crc(0xFFFFu), pixels_(pixels) {}
  uint16_t pixelCount() const { return pixels_; }
  void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    sum += (uint32_t)r + g + b;
    crc = crc16(crc16(crc16(crc16(crc, (uint8_t)index), r), g), b);
  }
  void clear() {}
  void scaleAll(uint8_t) {}
  void show() { ++frames; }
  uint16_t frames;
  uint32_t sum;
  uint16_t crc;

 private:
  uint16_t pixels_;
};

class Printer : public EventListener, public AudioSink {
 public:
  explicit Printer(TextWriter& out) : sounds(0), out_(out) {}
  void onEvent(const Event& event, uint32_t nowMs) {
    if (event.type == kEventWarning) return;  // sits on a float threshold: skip
    out_.text(ITRUSS_STR("event ")).number((int32_t)nowMs).ch(' ').number(event.type).ch(' ');
    out_.number(event.index).ch(' ').number(event.value).newline();
  }
  void play(uint8_t sound, uint8_t, uint8_t) {
    if (sound != kSoundCreak) ++sounds;
  }
  void update(uint32_t) {}
  uint16_t sounds;

 private:
  TextWriter& out_;
};

inline void fixedPoint(TextWriter& out) {
  uint16_t crc = 0xFFFFu;
  for (uint16_t v = 0; v < 256; ++v) {
    const uint8_t x = (uint8_t)v;
    crc = crc16(crc, sin8(x));
    crc = crc16(crc, tri8(x));
    crc = crc16(crc, ease8(x));
    crc = crc16(crc, easeOut8(x));
    crc = crc16(crc, gamma8(x));
  }
  out.text(ITRUSS_STR("curves ")).number(crc).newline();

  crc = 0xFFFFu;
  for (uint16_t a = 0; a < 256; a = (uint16_t)(a + 5u)) {
    for (uint16_t b = 0; b < 256; b = (uint16_t)(b + 3u)) {
      const uint8_t x = (uint8_t)a;
      const uint8_t y = (uint8_t)b;
      crc = crc16(crc, scale8(x, y));
      crc = crc16(crc, lerp8(x, (uint8_t)(255u - x), y));
      crc = crc16(crc, qadd8(x, y));
      crc = crc16(crc, qsub8(x, y));
      crc = crc16(crc, hash8((uint16_t)(a * 257u), (uint16_t)(b * 263u + 1u)));
    }
  }
  out.text(ITRUSS_STR("blend ")).number(crc).newline();

  Rng rng(12345);
  crc = 0xFFFFu;
  for (uint8_t i = 0; i < 200; ++i) {
    crc = crc16(crc, rng.next8());
    crc = crc16(crc, (uint8_t)rng.below(200));
  }
  out.text(ITRUSS_STR("random ")).number(crc).newline();

  out.text(ITRUSS_STR("format ")).fixed(12.3456f, 2).ch(' ').fixed(-0.05f, 1).ch(' ');
  out.fixed(9.999f, 2).ch(' ').fixed(27470.0f, 0).ch(' ').number(-2147483647L).newline();
}

inline void triangle(TextWriter& out) {
  static Sculpture<3, 3, 2, 2> s;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.truss().setCapacityAll(20.0f, 10.0f);
  s.addMemberSensor(2);
  s.addMemberSensor(1);
  out.text(ITRUSS_STR("triangle begin ")).number(s.begin(0)).newline();
  out.text(ITRUSS_STR("triangle influence"));
  for (uint8_t m = 0; m < 3; ++m) {
    for (uint8_t k = 0; k < 2; ++k) out.ch(' ').fixed(s.structure().solver().influence(m, k), 3);
  }
  out.newline();

  // Two cells -> loads -> the member without a cell.
  s.behavior().smoothingMs = 0;
  s.structure().setSensor(0, -0.57735f * 10.0f + 3.0f);
  s.structure().setSensor(1, -0.57735f * 10.0f - 3.0f);
  s.update(0);
  s.update(10);
  out.text(ITRUSS_STR("triangle estimate ")).fixed(s.structure().load(0), 3).ch(' ');
  out.fixed(s.structure().load(1), 3).ch(' ').fixed(s.structure().member(0).force, 3).newline();
}

/// Load, overload, collapse, release, heal: with lights and events.
inline void show(TextWriter& out) {
  static Sculpture<3, 3, 2, 2> s;
  static SumSink sink(36);
  static Printer printer(out);
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.truss().setCapacityAll(20.0f, 10.0f);
  s.attachPixels(&sink);
  s.attachAudio(&printer);
  s.lights().mapEvenly(3, 12);
  s.lights().config().maxMilliamps = 0;
  s.begin(0);
  s.structure().addListener(&printer);

  for (uint32_t t = 0; t <= 9000; t += 10) {
    // 0-2 s ramp to 1.15 x the buckling load, hold to 3.5 s, then let go.
    float u = 0.0f;
    if (t < 2000) {
      u = 1.15f * (float)t / 2000.0f;
    } else if (t < 3500) {
      u = 1.15f;
    }
    const float loads[2] = {u * 10.0f / 0.57735f, 0.0f};
    s.structure().injectLoads(loads);
    s.update(t);
    if (t % 1000 == 990) {
      out.text(ITRUSS_STR("show ")).number((int32_t)t).ch(' ').number(sink.frames).ch(' ');
      out.number((int32_t)sink.sum).ch(' ').number((int32_t)s.structure().state()).newline();
      sink.sum = 0;
    }
  }
  out.text(ITRUSS_STR("show sounds ")).number(printer.sounds).newline();
}

inline void bridge(TextWriter& out) {
  static Sculpture<12, 23, 5, 5> s;
  static Printer printer(out);
  presets::pratt(s.truss(), 6, 0.30f, 0.30f, true);
  s.truss().setCapacityAll(1000.0f, 1000.0f);
  s.truss().setCapacity(18, 5.0f, 5.0f);
  s.truss().setCapacity(21, 1000.0f, 8.0f);
  for (uint8_t k = 0; k < 5; ++k) s.addLoadSensor(k);
  s.behavior().smoothingMs = 0;
  out.text(ITRUSS_STR("bridge begin ")).number(s.begin(0)).ch(' ');
  out.number(s.truss().indeterminacy()).newline();
  s.structure().addListener(&printer);

  out.text(ITRUSS_STR("bridge influence"));
  for (uint8_t m = 0; m < 23; ++m) out.ch(' ').fixed(s.structure().solver().influence(m, 2), 3);
  out.newline();

  // Sensors, not injection: the estimator is in the loop.
  for (uint32_t t = 0; t <= 1000; t += 10) {
    s.structure().setSensor(2, 14.0f);
    s.structure().setSensor(0, 1.0f);
    s.update(t);
    if (t == 100 || t == 300 || t == 1000) {
      out.text(ITRUSS_STR("bridge ")).number((int32_t)t).ch(' ');
      out.number((int32_t)s.structure().state()).ch(' ').number(s.structure().brokenCount());
      out.ch(' ').fixed(s.structure().member(21).force, 2).newline();
    }
  }
}

inline void run(TextPort& port) {
  TextWriter out(port);
  out.text(ITRUSS_STR("parity ")).text(ITRUSS_STR(ITRUSS_VERSION_STRING)).newline();
  fixedPoint(out);
  triangle(out);
  show(out);
  bridge(out);
  out.text(ITRUSS_STR("done")).newline();
}

}  // namespace parity

#endif  // ITRUSS_PARITY_H
