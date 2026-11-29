/**
 * @file DemoPlayer.h
 * @brief Plays imaginary loads on the structure so it performs without anyone touching it.
 *
 * Uses: bench-testing LEDs and sound before the load cells are wired, an
 * unattended "attract" loop in an exhibition, and the SimulatedDemo example
 * that runs on a bare board.
 *
 * The script walks through the load points, pushing each one to a fraction of
 * the load at which the first member would reach its capacity. Every few
 * steps it deliberately overloads the structure so the snap, collapse and heal
 * sequence gets shown as well.
 *
 * @code
 *   itruss::Demo<5> demo;                        // 5 = load points (or members in direct mode)
 *   demo.start(sculpture.structure(), millis());
 *
 *   void loop() {
 *     demo.update(sculpture.structure(), millis());   // before sculpture.update()
 *     sculpture.update(millis());
 *   }
 * @endcode
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_DEMO_PLAYER_H
#define ITRUSS_CORE_DEMO_PLAYER_H

#include "Platform.h"
#include "Structure.h"

namespace itruss {

class DemoPlayer {
 public:
  /**
   * @param values    scratch array, one float per load point (model mode) or per member
   *                  (direct mode)
   * @param capacity  size of that array
   */
  DemoPlayer(float* values, uint8_t capacity);

  void start(Structure& structure, uint32_t nowMs);
  void stop(Structure& structure);
  bool running() const { return running_; }

  /** Call every loop while running; injects the scripted loads into the structure. */
  void update(Structure& structure, uint32_t nowMs);

  uint16_t rampMs;     ///< time to push up to the target (2600)
  uint16_t holdMs;     ///< time held at the target (1400)
  uint16_t releaseMs;  ///< time to let go (1300)
  uint16_t pauseMs;    ///< rest between steps (900)
  bool allowOverload;  ///< include the steps that break the structure (true)

 private:
  float limitFor(const Structure& structure, uint8_t channel, float sign) const;
  void apply(Structure& structure, uint8_t channel, float amount);

  float* values_;
  uint32_t stepStart_;
  float released_;
  uint16_t step_;
  uint8_t capacity_;
  bool running_;
  bool letGo_;
};

/** DemoPlayer with its scratch memory included. */
template <uint8_t Channels>
class Demo : public DemoPlayer {
 public:
  Demo() : DemoPlayer(values_, Channels) {}

 private:
  float values_[Channels];
};

}  // namespace itruss

#endif  // ITRUSS_CORE_DEMO_PLAYER_H
