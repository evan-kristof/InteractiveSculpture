/**
 * @file LightEngine.h
 * @brief Renders the state of the Structure onto LED pixels.
 *
 * Each member owns a run of pixels (a Segment). What the pixels do:
 *
 *   resting      faint glow; at rest a slow wave drifts along the sculpture to invite a touch
 *   loaded       hue = tension or compression, brightness and "heat" = utilization;
 *                bands of light drift outwards (being pulled apart) or inwards (being squeezed)
 *   warning      the member starts to pulse, faster the closer it gets
 *   critical     white-hot with crackling sparkles
 *   SNAP         white flash, the light recoils from the break towards both joints
 *                throwing sparks, then embers
 *   collapse     one white flash, a red glow, then darkness sweeps outward from the failure
 *   healing      a weld seam runs from the joints back to the break
 *   fault        amber double-blink (a sensor is unplugged)
 *   alarm        slow red/white alternation (a load cell is near its real rating)
 *
 * Nothing flashes more than three times a second; see the note in LightEngine.cpp.
 *
 * All per-pixel maths is 8-bit fixed point; the engine keeps two bytes of
 * state per member and writes straight into the strip's own buffer.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_LIGHT_ENGINE_H
#define ITRUSS_CORE_LIGHT_ENGINE_H

#include "Math8.h"
#include "Platform.h"
#include "Structure.h"

namespace itruss {

struct Rgb {
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

/** Anything that can show pixels: a NeoPixel strip, discrete LEDs, the simulator. */
class PixelSink {
 public:
  virtual uint16_t pixelCount() const = 0;
  virtual void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) = 0;
  /** Set every pixel to black. */
  virtual void clear() = 0;
  /** Multiply every pixel by scale / 256 (used by the power limiter). */
  virtual void scaleAll(uint8_t scale) = 0;
  /** Push the frame to the LEDs. */
  virtual void show() = 0;

 protected:
  ~PixelSink() {}
};

/** The run of pixels belonging to one member, laid from joint a towards joint b. */
struct Segment {
  uint16_t first;
  uint16_t count;
  uint8_t reversed;  ///< non-zero if the strip runs from joint b to joint a
};

/** Colour scheme. Each ramp runs: light load, medium, heavy, at the limit. */
struct Palette {
  Rgb tension[4];
  Rgb compression[4];
  Rgb rest;  ///< tint of an unloaded member
  Rgb heal;  ///< colour of the weld seam
};

enum PaletteId {
  kPaletteEmberIce = 0,    ///< red-hot tension, ice-blue compression (default)
  kPaletteClassic = 1,     ///< red tension, green compression, as in the 2020/2021 builds
  kPaletteAmberAzure = 2,  ///< amber / azure: the safest pair for colour-blind visitors
  kPaletteNeon = 3,        ///< magenta / lime
  kPaletteCount = 4,
};

struct LightConfig {
  uint16_t maxMilliamps;        ///< supply budget for the LEDs; 0 = no limit
  uint8_t milliampsPerChannel;  ///< current of one colour channel at full duty (20 for WS2812B)
  uint8_t brightness;           ///< master brightness, 0..255
  uint8_t restGlow;             ///< brightness of an unloaded member, 0..255
  uint8_t minLoadGlow;          ///< brightness at the lightest detectable load, 0..255
  uint8_t frameMs;              ///< minimum time between frames
  bool flow;                    ///< animate the direction of the force
  bool attract;                 ///< animate while resting
  bool gamma;                   ///< perceptual brightness correction
  bool bootSweep;               ///< red / green / blue wipe at power-up (wiring check)
  LightConfig();
};

class LightEngine : public EventListener {
 public:
  /**
   * @param segments   one Segment per member
   * @param flowPhase  one uint16_t per member (animation phase)
   * @param maxMembers size of both arrays
   */
  LightEngine(Segment* segments, uint16_t* flowPhase, uint8_t maxMembers);

  void attach(PixelSink* sink) { sink_ = sink; }
  PixelSink* sink() const { return sink_; }

  LightConfig& config() { return config_; }
  const LightConfig& config() const { return config_; }

  /** Assign pixels [first, first + count) to a member. */
  bool mapMember(uint8_t member, uint16_t first, uint16_t count, bool reversed = false);
  /** Give every member the same number of consecutive pixels, in member order. */
  void mapEvenly(uint8_t memberCount, uint16_t pixelsPerMember);
  const Segment& segment(uint8_t member) const { return segments_[member]; }

  void setPalette(uint8_t paletteId);
  void setPalette(const Palette& custom);
  uint8_t paletteId() const { return paletteId_; }
  const Palette& palette() const { return palette_; }

  /** Brief full-strip flash on top of everything (used as user feedback, e.g. after a tare). */
  void flash(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs, uint32_t nowMs);

  /**
   * Render a frame if one is due.
   * @return true if a frame was pushed to the sink.
   */
  bool update(const Structure& structure, uint32_t nowMs);

  /** Estimated LED current of the last frame, after limiting. */
  uint16_t lastMilliamps() const { return lastMilliamps_; }
  uint16_t frameCount() const { return frame_; }

  void onEvent(const Event& event, uint32_t nowMs);

 private:
  struct Frame;
  void put(Frame& f, uint16_t index, uint8_t r, uint8_t g, uint8_t b);
  void renderBoot(Frame& f, uint16_t ageMs);
  void renderStrobe(Frame& f);
  void renderMember(Frame& f, const Structure& structure, uint8_t m);
  void renderLoaded(Frame& f, const MemberState& s, const Segment& seg, uint8_t m,
                    uint8_t restLevel);
  void renderSnapped(Frame& f, const MemberState& s, const Segment& seg, uint8_t m);
  void renderHealing(Frame& f, const MemberState& s, const Segment& seg, uint16_t healMs,
                     uint8_t restLevel);
  void renderCollapse(Frame& f, const MemberState& s, const Segment& seg, uint8_t m,
                      uint32_t ageMs, uint8_t originPlace);
  void renderFault(Frame& f, const Segment& seg);
  void fill(Frame& f, const Segment& seg, uint8_t r, uint8_t g, uint8_t b);

  Segment* segments_;
  uint16_t* flowPhase_;
  PixelSink* sink_;
  LightConfig config_;
  Palette palette_;
  uint32_t lastFrameAt_;
  uint32_t bootAt_;
  uint32_t flashAt_;
  uint16_t flashMs_;
  uint16_t frame_;
  uint16_t lastMilliamps_;
  uint8_t limit_;  // power limiter's scale, 255 = not limiting
  Rgb flashColor_;
  uint8_t maxMembers_;
  uint8_t paletteId_;
  bool hasFrame_;
  bool booting_;
};

}  // namespace itruss

#endif  // ITRUSS_CORE_LIGHT_ENGINE_H
