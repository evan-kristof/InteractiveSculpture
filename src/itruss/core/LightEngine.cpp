/**
 * @file LightEngine.cpp
 *
 * A note on flashing. This runs in public spaces, in the dark, at full LED brightness, so
 * no effect here flashes more than three times in any second (the general flash threshold
 * of WCAG 2.3.1), neither the sculpture as a whole nor any one member: a warning pulse
 * stays at about 1.5 Hz at most, a snap is one flash on one member, the collapse flickers white
 * twice, the alarm alternates 1.4 times a second, and random sparkle is rationed (see
 * kGlintHoldShift). Keep it that way when adding effects; tests/test_light_sound.cpp
 * measures every effect on every member.
 *
 * SPDX-License-Identifier: MIT
 */
#include "LightEngine.h"

namespace itruss {

namespace {

// ---- timing of the effects (milliseconds) ---------------------------------------------
const uint16_t kBootStageMs = 280;       // one colour: wipe, then hold
const uint16_t kBootWipeMs = 200;        // the wipe itself
const uint16_t kBootFadeMs = 360;        // white fade-out at the end
const uint16_t kSnapFlashMs = 70;        // full white
const uint16_t kSnapRecoilMs = 450;      // light retreats from the break
const uint16_t kSnapEmberMs = 2600;      // sparks die away
const uint16_t kEmberRiseMs = 250;       // the glow at the break swells, it does not pop up
const uint16_t kCollapseFlashMs = 120;   // one white flash on everything still standing ...
const uint16_t kCollapseWaveStartMs = 320;  // ... then a red glow, until the darkness sets off
const uint16_t kAlarmHalfPeriodMs = 350; // alarm: red / white, 1.4 times per second
const uint8_t kCollapseWaveMs = 5;       // delay per unit of distance from the failure
const uint16_t kCollapseFadeMs = 110;    // a member going out as the darkness reaches it
const uint16_t kCollapseSparkMs = 1800;  // sparks after it went out
const uint8_t kLimiterRelease = 6;       // power limiter: how fast it lets go, per frame (of 255)

// ---- look ----------------------------------------------------------------------------
const uint8_t kFlowDepth = 84;     // strength of the travelling bands (of 255)
const uint8_t kAttractGlow = 70;   // extra brightness of the resting wave
const uint8_t kSteadyEmber = 26;   // glow that marks the break until the member heals

// Random sparkle is the one thing here that could turn into flicker, so it is rationed.
// At most one LED in every eight is lit by it at a time (see glint()), which keeps what it
// adds to a member's light below the tenth that would make it a flash; members with fewer
// than eight LEDs get none at all; a pattern stays put for 2^4 frames (a third of a second
// at 50 frames per second), sparks for 2^3; and the glints of a member near its limit lift
// an LED by a fixed amount instead of making it white.
const uint8_t kGlintHoldShift = 4;
const uint8_t kSparkHoldShift = 3;
const uint8_t kGlintLift = 96;

// Light that travels along a member (the weld seam of a heal, the recoil of a snap) is
// drawn with soft edges that are at least one LED spacing wide, so it glides from LED to
// LED. With hard edges it hops, and on a member of a dozen LEDs a hopping light is the
// whole member flickering ten times a second. Widths are in 1/255 of the distance between
// a joint and the break.
const uint8_t kSeamEdge = 20;    // least width of a leading edge
const uint8_t kSeamTail = 120;   // least length of the glow that cools behind a weld seam
const uint8_t kRecoilEdge = 40;  // least length of the white-hot end of a recoiling member

const Palette kPalettes[kPaletteCount] ITRUSS_FLASH = {
    // kPaletteEmberIce
    {{{255, 10, 0}, {255, 60, 0}, {255, 140, 10}, {255, 240, 210}},
     {{0, 20, 255}, {0, 90, 255}, {0, 190, 255}, {220, 245, 255}},
     {70, 90, 110},
     {150, 255, 225}},
    // kPaletteClassic
    {{{255, 0, 0}, {255, 0, 0}, {255, 40, 0}, {255, 230, 200}},
     {{0, 255, 0}, {0, 255, 0}, {60, 255, 20}, {220, 255, 200}},
     {60, 60, 60},
     {255, 255, 255}},
    // kPaletteAmberAzure
    {{{255, 120, 0}, {255, 150, 0}, {255, 200, 40}, {255, 245, 215}},
     {{0, 60, 255}, {0, 100, 255}, {70, 160, 255}, {220, 240, 255}},
     {80, 80, 90},
     {255, 255, 255}},
    // kPaletteNeon
    {{{255, 0, 110}, {255, 0, 190}, {255, 80, 255}, {255, 225, 255}},
     {{0, 255, 120}, {0, 255, 50}, {160, 255, 0}, {240, 255, 210}},
     {55, 35, 85},
     {255, 255, 255}},
};

Rgb gradient(const Rgb* stops, uint8_t u) {
  uint8_t seg = (uint8_t)(u / 85u);
  if (seg > 2) seg = 2;
  const uint8_t frac = (uint8_t)((uint8_t)(u - (uint8_t)(seg * 85u)) * 3u);
  Rgb out;
  out.r = lerp8(stops[seg].r, stops[seg + 1].r, frac);
  out.g = lerp8(stops[seg].g, stops[seg + 1].g, frac);
  out.b = lerp8(stops[seg].b, stops[seg + 1].b, frac);
  return out;
}

/// Walks the pixels of a segment and reports each one's position (0..255) along the member.
struct Walk {
  uint16_t i;
  uint16_t count;
  uint16_t first;
  uint16_t acc;
  uint16_t step;
  bool reversed;

  explicit Walk(const Segment& s)
      : i(0),
        count(s.count),
        first(s.first),
        acc(s.count > 1 ? (uint16_t)0 : (uint16_t)32768u),
        step(s.count > 1 ? (uint16_t)(65280u / (uint16_t)(s.count - 1u)) : (uint16_t)0),
        reversed(s.reversed != 0) {}

  bool valid() const { return i < count; }
  void next() {
    ++i;
    acc = (uint16_t)(acc + step);
  }
  uint8_t pos() const { return (uint8_t)(acc >> 8); }
  uint16_t index() const {
    return reversed ? (uint16_t)(first + count - 1u - i) : (uint16_t)(first + i);
  }
};

/// Maps a pixel position to its distance from the break: 0 at the break, 255 at either joint.
struct BreakScale {
  uint16_t left;
  uint16_t right;
  uint8_t at;

  explicit BreakScale(uint8_t breakAt)
      : left(breakAt ? (uint16_t)(65280u / breakAt) : (uint16_t)0),
        right(breakAt != 255 ? (uint16_t)(65280u / (uint8_t)(255u - breakAt)) : (uint16_t)0),
        at(breakAt) {}

  uint8_t distance(uint8_t pos) const {
    const bool rightSide = pos >= at;
    const uint8_t raw = rightSide ? (uint8_t)(pos - at) : (uint8_t)(at - pos);
    const uint32_t scaled = ((uint32_t)raw * (rightSide ? right : left)) >> 8;
    return scaled > (uint32_t)255 ? (uint8_t)255 : (uint8_t)scaled;
  }
};

/// How far value is between `low` and 255, as 0..255.
uint8_t bandPosition(uint8_t value, uint8_t low) {
  if (value <= low || low == 255) return value > low ? (uint8_t)255 : (uint8_t)0;
  return (uint8_t)(((uint16_t)(value - low) * 255u) / (uint16_t)(255u - low));
}

uint8_t progress8(uint32_t ageMs, uint16_t durationMs) {
  if (durationMs == 0 || ageMs >= durationMs) return 255;
  return (uint8_t)((ageMs * (uint32_t)255) / durationMs);
}

/// Rationed random sparkle. A member's LEDs are taken in runs of eight (what is left over
/// is shared between its two ends and never sparkles, so a member of fewer than eight LEDs
/// has none). In each run one LED is picked, and it is lit with a probability of `chance`
/// in 32: `chance` in 256 for each LED, and never more than one LED in eight at a time. The
/// pick holds for 2^holdShift frames.
bool glint(uint16_t frame, uint8_t member, const Segment& seg, uint16_t led, uint8_t holdShift,
           uint8_t chance) {
  const uint16_t spare = (uint16_t)((seg.count & 7u) >> 1);
  if (led < spare) return false;
  const uint16_t at = (uint16_t)(led - spare);
  if ((uint16_t)(at >> 3) >= (uint16_t)(seg.count >> 3)) return false;
  const uint8_t dice =
      hash8((uint16_t)(member * 251u + (at >> 3)), (uint16_t)(frame >> holdShift));
  return (uint8_t)(at & 7u) == (uint8_t)(dice & 7u) && (uint8_t)(dice >> 3) < chance;
}

/// Widths for light that travels along a member, on the scale of BreakScale::distance()
/// (255 = from the break to a joint). The break does not sit in the middle, so the LEDs of
/// the shorter half are further apart on that scale; the wider spacing is used for both.
struct Seam {
  uint8_t edge;        // width of a leading edge: one LED spacing, kSeamEdge at least
  uint16_t reach;      // length of what follows the edge: two edges, `least` at least
  uint16_t edgeSlope;  // ramps from 0 to 255 over those widths: (x * slope) >> 8
  uint16_t reachSlope;

  Seam(const Segment& seg, const BreakScale& scale, uint8_t least) {
    const uint16_t along =
        seg.count > 1 ? (uint16_t)(65280u / (uint16_t)(seg.count - 1u)) : (uint16_t)65280u;
    const uint32_t spacing =
        ((uint32_t)along * (scale.left > scale.right ? scale.left : scale.right)) >> 16;
    edge = spacing >= (uint32_t)255 ? (uint8_t)255
                                    : (spacing < kSeamEdge ? kSeamEdge : (uint8_t)spacing);
    reach = (uint16_t)(2u * edge) > least ? (uint16_t)(2u * edge) : (uint16_t)least;
    edgeSlope = (uint16_t)(65280u / edge);
    reachSlope = (uint16_t)(65280u / reach);
  }
};

}  // namespace

struct LightEngine::Frame {
  uint32_t nowMs;
  uint32_t powerSum;
  uint16_t pixelCount;
  uint16_t dtMs;
  uint8_t flashAlpha;
  uint8_t warn8;      // Behavior::warnRatio as 0..255
  uint8_t critical8;  // Behavior::criticalRatio as 0..255
  bool blinkOn;
};

LightConfig::LightConfig()
    : maxMilliamps(0),
      milliampsPerChannel(20),
      brightness(255),
      restGlow(28),
      minLoadGlow(48),
      frameMs(20),
      flow(true),
      attract(true),
      gamma(true),
      bootSweep(true) {}

LightEngine::LightEngine(Segment* segments, uint16_t* flowPhase, uint8_t maxMembers)
    : segments_(segments),
      flowPhase_(flowPhase),
      sink_(nullptr),
      config_(),
      lastFrameAt_(0),
      bootAt_(0),
      flashAt_(0),
      flashMs_(0),
      frame_(0),
      lastMilliamps_(0),
      limit_(255),
      maxMembers_(maxMembers),
      paletteId_(kPaletteEmberIce),
      hasFrame_(false),
      booting_(false) {
  flashColor_.r = flashColor_.g = flashColor_.b = 0;
  for (uint8_t m = 0; m < maxMembers_; ++m) {
    segments_[m].first = 0;
    segments_[m].count = 0;
    segments_[m].reversed = 0;
    flowPhase_[m] = (uint16_t)(m * 9973u);  // de-synchronise the members
  }
  setPalette((uint8_t)kPaletteEmberIce);
}

bool LightEngine::mapMember(uint8_t member, uint16_t first, uint16_t count, bool reversed) {
  if (member >= maxMembers_) return false;
  segments_[member].first = first;
  segments_[member].count = count;
  segments_[member].reversed = reversed ? 1 : 0;
  return true;
}

void LightEngine::mapEvenly(uint8_t memberCount, uint16_t pixelsPerMember) {
  for (uint8_t m = 0; m < memberCount && m < maxMembers_; ++m) {
    mapMember(m, (uint16_t)(m * pixelsPerMember), pixelsPerMember, false);
  }
}

void LightEngine::setPalette(uint8_t paletteId) {
  if (paletteId >= kPaletteCount) paletteId = kPaletteEmberIce;
  paletteId_ = paletteId;
  ITRUSS_FLASH_COPY(&palette_, &kPalettes[paletteId], sizeof(Palette));
}

void LightEngine::setPalette(const Palette& custom) {
  palette_ = custom;
  paletteId_ = kPaletteCount;
}

void LightEngine::flash(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs, uint32_t nowMs) {
  flashColor_.r = r;
  flashColor_.g = g;
  flashColor_.b = b;
  flashMs_ = durationMs;
  flashAt_ = nowMs;
}

void LightEngine::onEvent(const Event& event, uint32_t nowMs) {
  switch (event.type) {
    case kEventBoot:
      booting_ = config_.bootSweep;
      bootAt_ = nowMs;
      break;
    case kEventTare:
      flash(0, 255, 90, 350, nowMs);
      break;
    case kEventCalibrated:
      flash(0, 200, 255, 500, nowMs);
      break;
    default:
      break;
  }
}

void LightEngine::put(Frame& f, uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
  if (index >= f.pixelCount) return;
  if (f.flashAlpha) {
    r = lerp8(r, flashColor_.r, f.flashAlpha);
    g = lerp8(g, flashColor_.g, f.flashAlpha);
    b = lerp8(b, flashColor_.b, f.flashAlpha);
  }
  if (config_.brightness != 255) {
    r = scale8(r, config_.brightness);
    g = scale8(g, config_.brightness);
    b = scale8(b, config_.brightness);
  }
  if (config_.gamma) {
    r = gamma8(r);
    g = gamma8(g);
    b = gamma8(b);
  }
  f.powerSum += (uint16_t)((uint16_t)r + (uint16_t)g + (uint16_t)b);
  sink_->setPixel(index, r, g, b);
}

void LightEngine::fill(Frame& f, const Segment& seg, uint8_t r, uint8_t g, uint8_t b) {
  for (uint16_t i = 0; i < seg.count; ++i) put(f, (uint16_t)(seg.first + i), r, g, b);
}

void LightEngine::renderBoot(Frame& f, uint16_t ageMs) {
  // Red, green and blue wipes prove that every LED and every colour channel is wired; the
  // white fade at the end doubles as a worst-case test of the power supply.
  const uint8_t level = 190;
  const uint8_t stage = (uint8_t)(ageMs / kBootStageMs);
  if (stage >= 3) {
    const uint8_t v = scale8(level, (uint8_t)(255u - progress8((uint16_t)(ageMs - 3u * kBootStageMs),
                                                               kBootFadeMs)));
    for (uint16_t i = 0; i < f.pixelCount; ++i) put(f, i, v, v, v);
    return;
  }
  // Each wipe is complete after kBootWipeMs and then holds, so the far end of the strip gets
  // its share of every colour too.
  const uint8_t head = progress8((uint16_t)(ageMs % kBootStageMs), kBootWipeMs);
  const uint16_t step =
      f.pixelCount > 1 ? (uint16_t)(65280u / (uint16_t)(f.pixelCount - 1u)) : (uint16_t)0;
  uint16_t acc = 0;
  for (uint16_t i = 0; i < f.pixelCount; ++i, acc = (uint16_t)(acc + step)) {
    const bool lit = (uint8_t)(acc >> 8) <= head;
    const uint8_t colour = lit ? stage : (uint8_t)(stage - 1u);  // 255 = nothing yet
    put(f, i, colour == 0 ? level : (uint8_t)0, colour == 1 ? level : (uint8_t)0,
        colour == 2 ? level : (uint8_t)0);
  }
}

void LightEngine::renderStrobe(Frame& f) {
  // Urgent, but slow: see the note on flashing at the top of this file.
  const bool white = ((f.nowMs / kAlarmHalfPeriodMs) & 1u) != 0;
  for (uint16_t i = 0; i < f.pixelCount; ++i) {
    put(f, i, 255, white ? (uint8_t)255 : (uint8_t)0, white ? (uint8_t)255 : (uint8_t)0);
  }
}

void LightEngine::renderFault(Frame& f, const Segment& seg) {
  if (f.blinkOn) {
    fill(f, seg, 150, 64, 0);
  } else {
    fill(f, seg, 18, 7, 0);
  }
}

void LightEngine::renderLoaded(Frame& f, const MemberState& s, const Segment& seg, uint8_t m,
                               uint8_t restLevel) {
  const uint8_t u = unitToU8(s.utilization);
  const bool tension = s.force >= 0.0f;
  const Rgb base = gradient(tension ? palette_.tension : palette_.compression, u);
  const uint8_t level =
      (uint8_t)(config_.minLoadGlow + scale8((uint8_t)(255u - config_.minLoadGlow), easeOut8(u)));
  // The first 8 % of capacity cross-fades from the resting glow into the load colour.
  const uint8_t mix = u >= 21 ? (uint8_t)255 : (uint8_t)(u * 12u);

  // The member's animation clock: one band cycle takes about 3.3 s under a light load and
  // 0.65 s at the limit. It also times the warning pulse, so it runs even with flow disabled.
  const uint16_t phase =
      (uint16_t)(flowPhase_[m] + (uint16_t)(f.dtMs * (uint16_t)(20u + scale8(80, u))));
  flowPhase_[m] = phase;
  const uint8_t flow = (uint8_t)(phase >> 8);

  // Warning: pulse harder the further the member is into the band between "warn" and its
  // limit. Critical: add a few glints that come and go. They are kept sparse, slow (each
  // holds for a third of a second) and well short of full white, and a member with only a
  // handful of LEDs gets none (see glint()): on a short segment, or on a single plain LED,
  // glints at random are simply the member flashing, for as long as somebody leans on it.
  uint8_t pulse = 255;
  uint8_t sparkle = 0;
  if (s.phase == kMemberWarning || s.phase == kMemberCritical) {
    const uint8_t depth = (uint8_t)(40u + scale8(130, bandPosition(u, f.warn8)));
    // One pulse per pass of the flow bands: 1.16 per second at "warn", 1.53 at the limit.
    // Slow on purpose: a snap, which is a flash of its own, comes right after the fastest
    // pulsing, and the two together must stay within three flashes in a second.
    pulse = (uint8_t)(255u - depth + scale8(depth, sin8(flow)));
    if (s.phase == kMemberCritical) {
      sparkle = (uint8_t)(5u + scale8(15, bandPosition(u, f.critical8)));  // 2 to 8 % of the LEDs
    }
  }

  const uint8_t restR = scale8(palette_.rest.r, restLevel);
  const uint8_t restG = scale8(palette_.rest.g, restLevel);
  const uint8_t restB = scale8(palette_.rest.b, restLevel);

  for (Walk w(seg); w.valid(); w.next()) {
    uint8_t v = level;
    if (config_.flow) {
      // Distance from mid-length: bands move away from the middle in tension and towards it
      // in compression.
      const uint8_t pos = w.pos();
      const uint8_t d = pos < 128 ? (uint8_t)((uint8_t)(127u - pos) << 1)
                                  : (uint8_t)((uint8_t)(pos - 128u) << 1);
      const uint8_t wavePhase = (uint8_t)(d + (d >> 1));
      const uint8_t wave =
          sin8(tension ? (uint8_t)(wavePhase - flow) : (uint8_t)(wavePhase + flow));
      v = scale8(v, (uint8_t)(255u - kFlowDepth + scale8(kFlowDepth, wave)));
    }
    v = scale8(v, pulse);

    uint8_t r = scale8(base.r, v);
    uint8_t g = scale8(base.g, v);
    uint8_t b = scale8(base.b, v);
    if (sparkle && glint(frame_, m, seg, w.i, kGlintHoldShift, sparkle)) {
      r = qadd8(r, kGlintLift);
      g = qadd8(g, kGlintLift);
      b = qadd8(b, kGlintLift);
    }
    if (mix != 255) {
      r = lerp8(restR, r, mix);
      g = lerp8(restG, g, mix);
      b = lerp8(restB, b, mix);
    }
    put(f, w.index(), r, g, b);
  }
}

void LightEngine::renderSnapped(Frame& f, const MemberState& s, const Segment& seg, uint8_t m) {
  const uint32_t age = f.nowMs - s.phaseSince;
  if (age < kSnapFlashMs) {
    fill(f, seg, 255, 255, 255);
    return;
  }

  const Rgb hot = s.failure == kFailBuckle ? palette_.compression[3] : palette_.tension[3];
  const BreakScale scale(s.breakAt);
  const Seam seam(seg, scale, kRecoilEdge);
  const bool recoiling = age < (uint32_t)kSnapFlashMs + kSnapRecoilMs;
  uint8_t t = 255;     // progress of the recoil
  uint16_t gap = 0;    // how far the dark gap has opened, in "distance from break" units
  uint8_t fade = 0;    // remaining spark energy afterwards
  uint8_t swell = 0;   // the glow at the break coming up
  if (recoiling) {
    t = progress8(age - kSnapFlashMs, kSnapRecoilMs);
    // The gap opens from the break to past the joints, so that the last LED goes out too.
    gap = (uint16_t)(((uint32_t)easeOut8(t) * (uint16_t)(255u + seam.edge) + 127u) / 255u);
  } else {
    fade = (uint8_t)(255u - progress8(age - kSnapFlashMs - kSnapRecoilMs, kSnapEmberMs));
    swell = progress8(age - kSnapFlashMs - kSnapRecoilMs, kEmberRiseMs);
  }

  for (Walk w(seg); w.valid(); w.next()) {
    const uint8_t dn = scale.distance(w.pos());
    uint8_t r = 0, g = 0, b = 0;

    if (recoiling) {
      // How far this LED is ahead of the retreating end (negative: the end has passed it,
      // and the LED fades out over one edge).
      const int16_t ahead = (int16_t)((int16_t)dn - (int16_t)gap);
      if (ahead > -(int16_t)seam.edge) {
        // Still lit: the member's hot colour, dimming as it recoils, and white-hot at the
        // end that whips back.
        const uint8_t dim = (uint8_t)(255u - (t >> 1));
        uint8_t white = 255;
        uint8_t left = 255;
        if (ahead >= (int16_t)seam.reach) {
          white = 0;
        } else if (ahead > 0) {
          white = (uint8_t)(255u - (uint8_t)(((uint16_t)ahead * seam.reachSlope) >> 8));
        } else {
          left = (uint8_t)(((uint16_t)(ahead + (int16_t)seam.edge) * seam.edgeSlope) >> 8);
        }
        if (config_.gamma) {
          white = sqrt8(white);
          left = sqrt8(left);
        }
        r = scale8(lerp8(scale8(hot.r, dim), 255, white), left);
        g = scale8(lerp8(scale8(hot.g, dim), 255, white), left);
        b = scale8(lerp8(scale8(hot.b, dim), 255, white), left);
      } else if (glint(frame_, m, seg, w.i, kSparkHoldShift, 27)) {
        const uint8_t spark = (uint8_t)(255u - t);
        r = spark;
        g = scale8(spark, 170);
        b = scale8(spark, 60);
      }
    } else if (dn < 36) {
      // Embers on both sides of the break keep marking the spot until the member heals.
      const uint8_t noise =
          hash8((uint16_t)(m * 197u + w.i), (uint16_t)(frame_ >> kSparkHoldShift));
      uint8_t v = qadd8(scale8(fade, 200), kSteadyEmber);
      v = scale8(v, (uint8_t)(160u + (noise >> 2)));
      v = scale8(v, (uint8_t)(255u - (uint8_t)(dn * 7u)));
      v = scale8(v, swell);
      r = v;
      g = scale8(v, 50);
    } else if (fade != 0 &&
               glint(frame_, m, seg, w.i, kSparkHoldShift, (uint8_t)(3u + (fade >> 5)))) {
      r = fade;
      g = scale8(fade, 150);
      b = scale8(fade, 40);
    }
    put(f, w.index(), r, g, b);
  }
}

void LightEngine::renderHealing(Frame& f, const MemberState& s, const Segment& seg,
                                uint16_t healMs, uint8_t restLevel) {
  // A weld seam: a band of heat that runs from both joints to the break, white at its head
  // and cooling to the resting glow behind, and that cools where the two halves meet.
  //
  // Nothing here switches on or off between two frames. The head of the seam is at least
  // one LED spacing wide and the glow behind it at least two, and heat is turned into
  // brightness through the inverse of the gamma curve, so that while the seam moves from
  // one LED to the next the member as a whole gives the same light (see kSeamEdge).
  const BreakScale scale(s.breakAt);
  const Seam seam(seg, scale, kSeamTail);

  // The head starts one edge short of the joints, reaches the break, and the clock then runs
  // on until the last of the glow has cooled: the animation ends exactly at the resting look.
  const uint8_t t = progress8(f.nowMs - s.phaseSince, healMs);
  const uint16_t travel = (uint16_t)((uint16_t)seam.edge + 255u + seam.reach);
  const uint16_t clock = (uint16_t)(((uint32_t)ease8(t) * travel + 127u) / 255u);

  const uint8_t restR = scale8(palette_.rest.r, restLevel);
  const uint8_t restG = scale8(palette_.rest.g, restLevel);
  const uint8_t restB = scale8(palette_.rest.b, restLevel);

  for (Walk w(seg); w.valid(); w.next()) {
    const uint8_t fromJoint = (uint8_t)(255u - scale.distance(w.pos()));
    // How far the head of the seam is past this LED (negative: still on its way).
    const int16_t past = (int16_t)((int16_t)clock - (int16_t)seam.edge - (int16_t)fromJoint);
    uint8_t r = 0, g = 0, b = 0;
    if (past > -(int16_t)seam.edge) {
      uint8_t heat = 0;
      if (past < 0) {
        heat = (uint8_t)(((uint16_t)(past + (int16_t)seam.edge) * seam.edgeSlope) >> 8);
      } else if ((uint16_t)past < seam.reach) {
        heat = (uint8_t)(255u - (uint8_t)(((uint16_t)past * seam.reachSlope) >> 8));
      }
      if (config_.gamma) heat = sqrt8(heat);
      // The head arrives out of the dark; behind it the member cools to its resting glow.
      r = lerp8(past < 0 ? (uint8_t)0 : restR, palette_.heal.r, heat);
      g = lerp8(past < 0 ? (uint8_t)0 : restG, palette_.heal.g, heat);
      b = lerp8(past < 0 ? (uint8_t)0 : restB, palette_.heal.b, heat);
      if (heat > 200) {
        const uint8_t white = (uint8_t)((uint8_t)(heat - 200u) * 4u);
        r = lerp8(r, 255, white);
        g = lerp8(g, 255, white);
        b = lerp8(b, 255, white);
      }
    }
    put(f, w.index(), r, g, b);
  }
}

void LightEngine::renderCollapse(Frame& f, const MemberState& s, const Segment& seg, uint8_t m,
                                 uint32_t ageMs, uint8_t originPlace) {
  // One white flash, not a strobe: a member that was pulsing a moment ago has used up part
  // of its three flashes in this second already.
  if (ageMs < kCollapseFlashMs) {
    fill(f, seg, 255, 255, 255);
    return;
  }

  // Darkness spreads outward from the member that brought the structure down. Until it
  // arrives a member glows a steady, slowly breathing red: no flicker here, the white flash
  // above is all the flashing a collapse gets.
  const uint8_t distance =
      s.place >= originPlace ? (uint8_t)(s.place - originPlace) : (uint8_t)(originPlace - s.place);
  const uint32_t offAt = (uint32_t)kCollapseWaveStartMs + (uint32_t)distance * kCollapseWaveMs;
  const uint8_t glow = (uint8_t)(150u + (sin8((uint8_t)((uint8_t)(f.nowMs >> 4) + s.place)) >> 4));
  if (ageMs < offAt) {
    fill(f, seg, glow, (uint8_t)(glow >> 3), 0);
    return;
  }
  if (ageMs < offAt + kCollapseFadeMs) {
    // The member goes out: a quick fade, not a last flash.
    const uint8_t left = (uint8_t)(255u - progress8(ageMs - offAt, kCollapseFadeMs));
    const uint8_t v = scale8(glow, left);
    fill(f, seg, v, (uint8_t)(v >> 3), 0);
    return;
  }

  // Afterwards: a few sparks that die away, over a dim red "system down" glow. On a member
  // with only a few LEDs a spark would be the whole member blinking; glint() gives those none.
  const uint8_t fade =
      (uint8_t)(255u - progress8(ageMs - offAt - kCollapseFadeMs, kCollapseSparkMs));
  const uint8_t breath = (uint8_t)(4u + (sin8((uint8_t)(f.nowMs >> 5)) >> 4));
  for (Walk w(seg); w.valid(); w.next()) {
    if (fade != 0 && glint(frame_, m, seg, w.i, kGlintHoldShift, (uint8_t)(fade >> 4))) {
      put(f, w.index(), fade, scale8(fade, 150), scale8(fade, 40));
    } else {
      put(f, w.index(), breath, 0, 0);
    }
  }
}

void LightEngine::renderMember(Frame& f, const Structure& structure, uint8_t m) {
  const Segment& seg = segments_[m];
  if (seg.count == 0) return;
  const MemberState& s = structure.member(m);
  const uint8_t state = (uint8_t)structure.state();

  if (state == kStateFault || s.faulted) {
    renderFault(f, seg);
    return;
  }
  if (s.phase == kMemberSnapped) {
    renderSnapped(f, s, seg, m);
    return;
  }
  if (state == kStateCollapsed) {
    const uint8_t origin = structure.collapseOrigin();
    const uint8_t originPlace = origin < structure.memberCount() ? structure.member(origin).place
                                                                 : (uint8_t)128;
    renderCollapse(f, s, seg, m, f.nowMs - structure.collapseSince(), originPlace);
    return;
  }

  uint8_t restLevel = config_.restGlow;
  if (state == kStateRest && config_.attract) {
    // A slow wave drifting along the sculpture: "come and push me".
    const uint32_t restAge = f.nowMs - structure.stateSince();
    const uint8_t fadeIn = restAge >= (uint32_t)2040 ? (uint8_t)255 : (uint8_t)(restAge >> 3);
    const uint8_t wave = sin8((uint8_t)((uint8_t)(f.nowMs >> 5) - s.place));
    restLevel = qadd8(restLevel, scale8(scale8(kAttractGlow, wave), fadeIn));
  }

  if (s.phase == kMemberHealing) {
    renderHealing(f, s, seg, structure.behavior().healAnimMs, restLevel);
    return;
  }
  renderLoaded(f, s, seg, m, restLevel);
}

bool LightEngine::update(const Structure& structure, uint32_t nowMs) {
  if (sink_ == nullptr) return false;
  if (hasFrame_ && (uint32_t)(nowMs - lastFrameAt_) < config_.frameMs) return false;

  Frame f;
  f.nowMs = nowMs;
  f.powerSum = 0;
  f.pixelCount = sink_->pixelCount();
  f.dtMs = 0;
  if (hasFrame_) {
    const uint32_t delta = nowMs - lastFrameAt_;
    f.dtMs = delta > (uint32_t)250 ? (uint16_t)250u : (uint16_t)delta;
  }
  hasFrame_ = true;
  lastFrameAt_ = nowMs;
  ++frame_;

  f.flashAlpha = 0;
  if (flashMs_ != 0) {
    const uint32_t age = nowMs - flashAt_;
    if (age < flashMs_) {
      f.flashAlpha = (uint8_t)(255u - progress8(age, flashMs_));
    } else {
      flashMs_ = 0;
    }
  }
  f.warn8 = unitToU8(structure.behavior().warnRatio);
  f.critical8 = unitToU8(structure.behavior().criticalRatio);
  const uint16_t cycle = (uint16_t)(nowMs % (uint32_t)2000);
  f.blinkOn = cycle < 120 || (cycle >= 260 && cycle < 380);

  sink_->clear();

  const uint32_t bootAge = nowMs - bootAt_;
  if (booting_ && bootAge < (uint32_t)(3u * kBootStageMs + kBootFadeMs)) {
    renderBoot(f, (uint16_t)bootAge);
  } else {
    booting_ = false;
    if (structure.alarm()) {
      renderStrobe(f);
    } else {
      const uint8_t members = structure.memberCount() < maxMembers_ ? structure.memberCount()
                                                                    : maxMembers_;
      for (uint8_t m = 0; m < members; ++m) renderMember(f, structure, m);
    }
  }

  // Power limiter: an LED strip can ask for far more current than a supply (or a USB port)
  // can deliver. Estimate the draw of this frame and scale it into the budget if needed.
  // The scale comes down at once (never over budget) but goes back up slowly: one scale
  // for the whole strip, following a white flash on one member frame by frame, would make
  // every other member flash with it.
  uint32_t milliamps = (f.powerSum * config_.milliampsPerChannel) / (uint32_t)255 + f.pixelCount;
  uint8_t needed = 255;
  const uint32_t quiescent = f.pixelCount;
  const uint32_t active = milliamps > quiescent ? milliamps - quiescent : (uint32_t)0;
  if (config_.maxMilliamps != 0 && milliamps > config_.maxMilliamps) {
    const uint32_t budget =
        config_.maxMilliamps > quiescent ? config_.maxMilliamps - quiescent : (uint32_t)1;
    const uint32_t scale = (budget * (uint32_t)256) / active;
    needed = scale > (uint32_t)255 ? (uint8_t)255 : (uint8_t)scale;
  }
  if (needed < limit_) {
    limit_ = needed;
  } else {
    limit_ = (uint8_t)(needed - limit_ > kLimiterRelease ? limit_ + kLimiterRelease : needed);
  }
  if (limit_ < 255) {
    sink_->scaleAll(limit_);
    milliamps = quiescent + ((active * limit_) >> 8);
  }
  lastMilliamps_ = milliamps > (uint32_t)65535 ? (uint16_t)65535u : (uint16_t)milliamps;

  sink_->show();
  return true;
}

}  // namespace itruss
