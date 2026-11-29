/**
 * @file LightEngine.cpp
 *
 * A note on flashing. This runs in public spaces, in the dark, at full LED brightness, so
 * no effect here flashes a large part of the sculpture more than three times in any second
 * (the general flash threshold of WCAG 2.3.1): the collapse flickers white twice, the alarm
 * alternates 1.4 times a second, and a warning pulse stays at or below 2 Hz. Keep it that
 * way when adding effects; tests/test_light_sound.cpp counts the flashes.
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
const uint16_t kCollapseStrobeMs = 320;  // everything flickers red / white ...
const uint8_t kCollapseBlinkMs = 80;     // ... changing this often: two white flashes in all
const uint16_t kAlarmHalfPeriodMs = 350; // alarm: red / white, 1.4 times per second
const uint8_t kCollapseWaveMs = 5;       // delay per unit of distance from the failure
const uint16_t kCollapseFlashMs = 110;   // last flash of a member before it goes out
const uint16_t kCollapseSparkMs = 1800;  // sparks after it went out

// ---- look ----------------------------------------------------------------------------
const uint8_t kFlowDepth = 84;     // strength of the travelling bands (of 255)
const uint8_t kAttractGlow = 70;   // extra brightness of the resting wave
const uint8_t kSteadyEmber = 26;   // glow that marks the break until the member heals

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

  // The member's animation clock: one band cycle takes about 2.5 s under a light load and
  // 0.5 s at the limit. It also times the warning pulse, so it runs even with flow disabled.
  const uint16_t phase =
      (uint16_t)(flowPhase_[m] + (uint16_t)(f.dtMs * (uint16_t)(26u + scale8(105, u))));
  flowPhase_[m] = phase;
  const uint8_t flow = (uint8_t)(phase >> 8);

  // Warning: pulse harder the further the member is into the band between "warn" and its
  // limit. Critical: add crackling white sparkles.
  uint8_t pulse = 255;
  uint8_t sparkle = 0;
  if (s.phase == kMemberWarning || s.phase == kMemberCritical) {
    const uint8_t depth = (uint8_t)(40u + scale8(130, bandPosition(u, f.warn8)));
    // One pulse per pass of the flow bands: 1.5 per second at "warn", 2 at the limit.
    pulse = (uint8_t)(255u - depth + scale8(depth, sin8(flow)));
    if (s.phase == kMemberCritical) {
      sparkle = (uint8_t)(18u + scale8(60, bandPosition(u, f.critical8)));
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
    if (sparkle && hash8((uint16_t)(m * 251u + w.i), (uint16_t)(frame_ >> 1)) < sparkle) {
      r = g = b = 255;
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
  const bool recoiling = age < (uint32_t)kSnapFlashMs + kSnapRecoilMs;
  uint8_t t = 255;     // progress of the recoil
  uint8_t gap = 255;   // how far the dark gap has opened, in "distance from break" units
  uint8_t fade = 0;    // remaining spark energy afterwards
  if (recoiling) {
    t = progress8(age - kSnapFlashMs, kSnapRecoilMs);
    gap = easeOut8(t);
  } else {
    fade = (uint8_t)(255u - progress8(age - kSnapFlashMs - kSnapRecoilMs, kSnapEmberMs));
  }

  for (Walk w(seg); w.valid(); w.next()) {
    const uint8_t dn = scale.distance(w.pos());
    const uint8_t noise = hash8((uint16_t)(m * 197u + w.i), (uint16_t)(frame_ >> 1));
    uint8_t r = 0, g = 0, b = 0;

    if (recoiling) {
      if (dn >= gap) {
        const uint8_t ahead = (uint8_t)(dn - gap);
        if (ahead < 40) {
          // Leading edge of the recoil: the snapped end whipping back, white-hot.
          const uint8_t edge = (uint8_t)(255u - (uint8_t)(ahead * 6u));
          r = lerp8(hot.r, 255, edge);
          g = lerp8(hot.g, 255, edge);
          b = lerp8(hot.b, 255, edge);
        } else {
          const uint8_t dim = (uint8_t)(255u - (t >> 1));
          r = scale8(hot.r, dim);
          g = scale8(hot.g, dim);
          b = scale8(hot.b, dim);
        }
      } else if (noise > 228) {
        const uint8_t spark = (uint8_t)(255u - t);
        r = spark;
        g = scale8(spark, 170);
        b = scale8(spark, 60);
      }
    } else if (dn < 36) {
      // Embers on both sides of the break keep marking the spot until the member heals.
      uint8_t v = qadd8(scale8(fade, 200), kSteadyEmber);
      v = scale8(v, (uint8_t)(160u + (noise >> 2)));
      v = scale8(v, (uint8_t)(255u - (uint8_t)(dn * 7u)));
      r = v;
      g = scale8(v, 50);
    } else if (fade != 0 && noise > (uint8_t)(252u - (fade >> 5))) {
      r = fade;
      g = scale8(fade, 150);
      b = scale8(fade, 40);
    }
    put(f, w.index(), r, g, b);
  }
}

void LightEngine::renderHealing(Frame& f, const MemberState& s, const Segment& seg,
                                uint16_t healMs, uint8_t restLevel) {
  const uint8_t t = progress8(f.nowMs - s.phaseSince, healMs);
  const uint8_t front = ease8(t);  // weld seam: 0 = at the joints, 255 = has reached the break
  const BreakScale scale(s.breakAt);

  const uint8_t restR = scale8(palette_.rest.r, restLevel);
  const uint8_t restG = scale8(palette_.rest.g, restLevel);
  const uint8_t restB = scale8(palette_.rest.b, restLevel);
  // A soft glow over the whole member as the seam closes.
  const uint8_t closing = t > 215 ? (uint8_t)((uint8_t)(255u - t) * 3u) : (uint8_t)0;

  for (Walk w(seg); w.valid(); w.next()) {
    const uint8_t fromJoint = (uint8_t)(255u - scale.distance(w.pos()));
    uint8_t r = 0, g = 0, b = 0;
    if (fromJoint <= front) {
      const uint8_t behind = (uint8_t)(front - fromJoint);
      // 255 right at the seam, cooling to the resting glow behind it.
      const uint8_t heat = behind >= 127 ? (uint8_t)0 : (uint8_t)(255u - (uint8_t)(behind << 1));
      r = lerp8(restR, palette_.heal.r, heat);
      g = lerp8(restG, palette_.heal.g, heat);
      b = lerp8(restB, palette_.heal.b, heat);
      if (behind < 10) r = g = b = 255;
    }
    if (closing) {
      r = qadd8(r, scale8(palette_.heal.r, closing));
      g = qadd8(g, scale8(palette_.heal.g, closing));
      b = qadd8(b, scale8(palette_.heal.b, closing));
    }
    put(f, w.index(), r, g, b);
  }
}

void LightEngine::renderCollapse(Frame& f, const MemberState& s, const Segment& seg, uint8_t m,
                                 uint32_t ageMs, uint8_t originPlace) {
  if (ageMs < kCollapseStrobeMs) {
    if (((ageMs / kCollapseBlinkMs) & 1u) != 0) {
      fill(f, seg, 255, 255, 255);
    } else {
      fill(f, seg, 255, 30, 10);
    }
    return;
  }

  // Darkness spreads outward from the member that brought the structure down.
  const uint8_t distance =
      s.place >= originPlace ? (uint8_t)(s.place - originPlace) : (uint8_t)(originPlace - s.place);
  const uint32_t offAt = (uint32_t)kCollapseStrobeMs + (uint32_t)distance * kCollapseWaveMs;
  if (ageMs < offAt) {
    const uint8_t v = (uint8_t)(110u + (hash8(m, frame_) >> 1));
    fill(f, seg, v, (uint8_t)(v >> 3), 0);
    return;
  }
  if (ageMs < offAt + kCollapseFlashMs) {
    fill(f, seg, 255, 255, 255);
    return;
  }

  const uint8_t fade = (uint8_t)(255u - progress8(ageMs - offAt - kCollapseFlashMs, kCollapseSparkMs));
  const uint8_t breath = (uint8_t)(4u + (sin8((uint8_t)(f.nowMs >> 5)) >> 4));
  for (Walk w(seg); w.valid(); w.next()) {
    const uint8_t noise = hash8((uint16_t)(m * 89u + w.i), (uint16_t)(frame_ >> 1));
    if (fade != 0 && noise > (uint8_t)(255u - (fade >> 3))) {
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
    renderCollapse(f, s, seg, m, f.nowMs - structure.stateSince(), originPlace);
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
  uint32_t milliamps = (f.powerSum * config_.milliampsPerChannel) / (uint32_t)255 + f.pixelCount;
  if (config_.maxMilliamps != 0 && milliamps > config_.maxMilliamps) {
    const uint32_t quiescent = f.pixelCount;
    const uint32_t budget = config_.maxMilliamps > quiescent ? config_.maxMilliamps - quiescent : (uint32_t)1;
    const uint32_t active = milliamps - quiescent;
    uint32_t scale = (budget * (uint32_t)256) / active;
    if (scale > (uint32_t)255) scale = (uint32_t)255;
    sink_->scaleAll((uint8_t)scale);
    milliamps = config_.maxMilliamps;
  }
  lastMilliamps_ = milliamps > (uint32_t)65535 ? (uint16_t)65535u : (uint16_t)milliamps;

  sink_->show();
  return true;
}

}  // namespace itruss
