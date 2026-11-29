/**
 * @file test_light_sound.cpp
 * @brief What the LEDs show and what the speaker plays, for every state of the structure.
 * SPDX-License-Identifier: MIT
 */
#include <algorithm>
#include <numeric>
#include <vector>

#include "InteractiveTruss.h"
#include "fakes.h"
#include "mini_test.h"

using namespace itruss;

namespace {

const int kPerMember = 12;

/// Triangle (tension capacity 20, buckling 10) with 12 pixels per member and 4 spare pixels.
struct Rig {
  Sculpture<3, 3, 2, 2> sculpture;
  fakes::PixelBuffer pixels{3 * kPerMember + 4};
  fakes::AudioLog audio;
  fakes::EventLog log;
  uint32_t now = 0;

  explicit Rig(bool plain = true) {
    presets::equilateralTriangle(sculpture.truss(), 0.5f);
    sculpture.truss().setCapacityAll(20.0f, 10.0f);
    sculpture.behavior().smoothingMs = 0;
    sculpture.attachPixels(&pixels);
    sculpture.attachAudio(&audio);
    sculpture.lights().mapEvenly(3, kPerMember);
    LightConfig& config = sculpture.lights().config();
    if (plain) {  // strip the animation so colours can be asserted exactly
      config.gamma = false;
      config.flow = false;
      config.attract = false;
      config.bootSweep = false;
    }
    sculpture.begin(0);
    sculpture.structure().addListener(&log);
  }

  /// Rafter utilization u under a downward load.
  void run(uint32_t durationMs, float utilization, float side = 0.0f) {
    const float loads[2] = {utilization * 10.0f / 0.57735f, side};
    const uint32_t end = now + durationMs;
    for (; now <= end; now += 5) {
      sculpture.structure().injectLoads(loads);
      sculpture.update(now);
    }
  }
  long memberSum(int member) const { return pixels.sum(member * kPerMember, kPerMember); }
  long memberChannel(int member, int channel) const {
    return pixels.sumChannel(member * kPerMember, kPerMember, channel);
  }
  Structure& st() { return sculpture.structure(); }
};

}  // namespace

// ---- light engine --------------------------------------------------------------------------

TEST(lights_rest_is_a_faint_glow_and_spare_pixels_stay_dark) {
  Rig rig;
  rig.run(100, 0.0f);
  CHECK(rig.pixels.shows > 0);
  for (int i = 0; i < 3 * kPerMember; ++i) {
    CHECK(rig.pixels.r(i) > 0 && rig.pixels.r(i) < 20);  // palette rest tint x restGlow
  }
  for (int i = 3 * kPerMember; i < 3 * kPerMember + 4; ++i) {
    CHECK_EQ(rig.pixels.r(i) + rig.pixels.g(i) + rig.pixels.b(i), 0);
  }
}

TEST(lights_colour_tells_tension_from_compression) {
  Rig rig;
  rig.run(100, 0.5f);
  // Member 0 is the tie (stretched): red. Members 1 and 2 are rafters (squeezed): blue.
  CHECK(rig.memberChannel(0, 0) > 4 * rig.memberChannel(0, 2));
  CHECK(rig.memberChannel(1, 2) > 4 * rig.memberChannel(1, 0));
  CHECK(rig.memberChannel(2, 2) > 4 * rig.memberChannel(2, 0));

  // The colours of the 2020 / 2021 builds: red for tension, green for compression.
  rig.sculpture.lights().setPalette((uint8_t)kPaletteClassic);
  rig.run(100, 0.5f);
  CHECK(rig.memberChannel(0, 0) > 4 * rig.memberChannel(0, 1));
  CHECK(rig.memberChannel(1, 1) > 4 * rig.memberChannel(1, 0));
  CHECK_EQ(rig.sculpture.lights().paletteId(), kPaletteClassic);

  // An unknown palette number falls back to the default.
  rig.sculpture.lights().setPalette((uint8_t)200);
  CHECK_EQ(rig.sculpture.lights().paletteId(), kPaletteEmberIce);
}

TEST(lights_get_brighter_with_load) {
  Rig rig;
  long previous = 0;
  const float steps[] = {0.02f, 0.1f, 0.2f, 0.35f, 0.5f, 0.65f};
  for (float u : steps) {
    rig.run(60, u);
    const long sum = rig.memberSum(1);
    CHECK(sum > previous);
    previous = sum;
  }
}

TEST(lights_bands_run_outwards_in_tension_and_inwards_in_compression) {
  Rig rig;
  rig.sculpture.lights().config().flow = true;
  rig.run(300, 0.5f);
  // Compare each frame with the one a fifth of a second earlier: has the pattern in the
  // right-hand half of the member moved one pixel away from the middle, or towards it?
  auto drift = [&](int member) {
    long outwardError = 0, inwardError = 0;
    for (int trial = 0; trial < 20; ++trial) {
      int before[kPerMember];
      for (int i = 0; i < kPerMember; ++i) {
        const int p = member * kPerMember + i;
        before[i] = rig.pixels.r(p) + rig.pixels.g(p) + rig.pixels.b(p);
      }
      rig.run(200, 0.5f);
      for (int i = kPerMember / 2 + 1; i < kPerMember - 1; ++i) {
        const int p = member * kPerMember + i;
        const int after = rig.pixels.r(p) + rig.pixels.g(p) + rig.pixels.b(p);
        outwardError += std::abs(after - before[i - 1]);
        inwardError += std::abs(after - before[i + 1]);
      }
    }
    return inwardError - outwardError;  // positive: the pattern moved outwards
  };
  CHECK(drift(0) > 200);   // tie, tension: away from the middle
  CHECK(drift(1) < -200);  // rafter, compression: towards the middle
}

TEST(lights_warning_makes_a_member_pulse) {
  Rig rig;
  auto swing = [&](float utilization) {
    long low = 1L << 30, high = 0;
    rig.run(200, utilization);
    for (int i = 0; i < 80; ++i) {
      rig.run(20, utilization);
      low = std::min(low, rig.memberSum(1));
      high = std::max(high, rig.memberSum(1));
    }
    return high - low;
  };
  CHECK_EQ(swing(0.5f), 0);       // calm: steady light (flow is off in this rig)
  const long warning = swing(0.8f);
  CHECK(warning > 500);           // warning: it breathes
  CHECK(swing(0.95f) > warning);  // critical: harder still, plus sparkles
}

TEST(lights_snap_is_a_white_flash_then_darkness_with_embers) {
  Rig rig;
  rig.run(200, 0.5f);
  // Go far over the limit: the rafters buckle on the next structure update.
  const float loads[2] = {1.5f * 10.0f / 0.57735f, 0.0f};
  uint32_t snappedAt = 0;
  for (int i = 0; i < 100 && rig.log.count(kEventSnap) == 0; ++i, rig.now += 5) {
    rig.st().injectLoads(loads);
    rig.sculpture.update(rig.now);
    snappedAt = rig.now;
  }
  CHECK_EQ(rig.log.count(kEventSnap), 2);
  CHECK_EQ(rig.st().state(), kStateCollapsed);

  // The next frame (at most 20 ms later) shows the snapped member solid white.
  const int shown = rig.pixels.shows;
  while (rig.pixels.shows == shown) {
    rig.st().injectLoads(loads);
    rig.sculpture.update(rig.now);
    ++rig.now;
  }
  CHECK(rig.now - snappedAt <= 25);
  for (int i = 0; i < kPerMember; ++i) {
    const int p = 1 * kPerMember + i;
    CHECK_EQ(rig.pixels.r(p), 255);
    CHECK_EQ(rig.pixels.g(p), 255);
    CHECK_EQ(rig.pixels.b(p), 255);
  }

  // Half a second later the light has recoiled to the joints and is mostly gone.
  while (rig.now < snappedAt + 600) rig.run(5, 1.5f);
  CHECK(rig.memberSum(1) < 12 * 3 * 255 / 4);

  // Five seconds later: dark, except for the embers that mark the break.
  while (rig.now < snappedAt + 5000) rig.run(5, 1.5f);
  const int breakPixel = (rig.st().member(1).breakAt * (kPerMember - 1) + 127) / 255;
  int lit = 0;
  for (int i = 0; i < kPerMember; ++i) {
    const int p = 1 * kPerMember + i;
    if (rig.pixels.r(p) + rig.pixels.g(p) + rig.pixels.b(p) > 0) {
      ++lit;
      CHECK(std::abs(i - breakPixel) <= 2);        // only next to the break
      CHECK(rig.pixels.r(p) > rig.pixels.g(p));    // ember red
      CHECK_EQ(rig.pixels.b(p), 0);
    }
  }
  CHECK(lit >= 1 && lit <= 4);
}

TEST(lights_collapse_takes_the_surviving_members_down) {
  Rig rig;
  rig.run(400, 1.2f);
  CHECK_EQ(rig.st().state(), kStateCollapsed);
  // The tie did not break itself, but 4 s into the collapse it is all but dark: a dim red
  // "system down" glow and nothing else.
  rig.run(4000, 1.2f);
  for (int i = 0; i < kPerMember; ++i) {
    CHECK(rig.pixels.r(i) <= 24);
    CHECK_EQ(rig.pixels.g(i), 0);
    CHECK_EQ(rig.pixels.b(i), 0);
  }
}

TEST(lights_never_flash_more_than_three_times_a_second) {
  // The sculpture stands in public, in the dark. WCAG 2.3.1: no more than three flashes in
  // any one-second period. A flash here = the total light output swinging from the lower
  // third of its range into the upper third (sparkle and flow are ripples, not flashes).
  // Counted with the full show running (gamma, flow, attract).
  auto worstSecond = [](Rig& rig, uint32_t durationMs, float utilization) {
    std::vector<long> level;
    for (uint32_t t = 0; t < durationMs; t += 10) {
      rig.run(5, utilization);  // run() steps 5 ms twice: one sample per 10 ms
      level.push_back(rig.pixels.sum(0, rig.pixels.pixelCount()));
    }
    const long low = *std::min_element(level.begin(), level.end());
    const long high = *std::max_element(level.begin(), level.end());
    std::vector<int> rising(level.size(), 0);
    bool bright = level[0] > (low + high) / 2;
    for (size_t i = 1; i < level.size(); ++i) {
      if (!bright && level[i] > low + (high - low) * 2 / 3) {
        bright = true;
        rising[i] = 1;
      } else if (bright && level[i] < low + (high - low) / 3) {
        bright = false;
      }
    }
    int worst = 0;
    for (size_t i = 0; i + 100 <= rising.size(); ++i) {
      worst = std::max(worst, std::accumulate(rising.begin() + (long)i, rising.begin() + (long)i + 100, 0));
    }
    return high - low < 3 * 255 ? 0 : worst;  // a steady picture has no flashes at all
  };

  Rig alarm(false);
  alarm.run(1500, 0.3f);
  alarm.st().setAlarm(true);
  const int alarmFlashes = worstSecond(alarm, 4000, 0.3f);
  CHECK(alarmFlashes >= 1 && alarmFlashes <= 3);

  Rig warning(false);
  warning.sculpture.behavior().snapEnabled = false;
  warning.run(1500, 0.5f);
  const int pulses = worstSecond(warning, 4000, 0.99f);
  CHECK(pulses >= 1 && pulses <= 3);

  Rig collapse(false);
  collapse.run(1500, 0.5f);
  const int flickers = worstSecond(collapse, 3000, 1.25f);  // snap, collapse and what follows
  CHECK_EQ(collapse.st().state(), kStateCollapsed);
  CHECK(flickers >= 1 && flickers <= 3);
}

TEST(lights_heal_sweeps_from_the_joints_and_ends_at_rest) {
  Rig rig;
  rig.run(400, 1.2f);
  rig.run(2600, 0.0f);
  while (rig.st().state() != kStateHealing) rig.run(5, 0.0f);

  // A third of the way through, the ends are lit and the middle is still dark.
  rig.run(500, 0.0f);
  const int base = 1 * kPerMember;
  const int breakPixel = (rig.st().member(1).breakAt * (kPerMember - 1) + 127) / 255;
  auto level = [&](int i) {
    return rig.pixels.r(base + i) + rig.pixels.g(base + i) + rig.pixels.b(base + i);
  };
  CHECK(level(0) > 0);
  CHECK(level(kPerMember - 1) > 0);
  CHECK_EQ(level(breakPixel), 0);

  rig.run(1600, 0.0f);
  CHECK_EQ(rig.st().state(), kStateRest);
  for (int i = 0; i < kPerMember; ++i) CHECK(level(i) > 0 && level(i) < 60);  // resting glow
}

TEST(lights_power_limiter_keeps_the_strip_inside_the_budget) {
  Rig rig;
  rig.sculpture.lights().config().maxMilliamps = 300;
  rig.run(200, 0.5f);
  CHECK(rig.sculpture.lights().lastMilliamps() <= 300);

  // The snap flash asks for 24 white pixels: about 1.4 A without the limiter.
  uint16_t worst = 0;
  long worstRaw = 0;
  for (int i = 0; i < 200; ++i) {
    rig.run(5, 1.5f);
    worst = std::max(worst, rig.sculpture.lights().lastMilliamps());
    worstRaw = std::max(worstRaw, rig.pixels.sum(0, 40));
  }
  CHECK(rig.log.count(kEventSnap) > 0);
  CHECK(rig.pixels.scaled > 0);
  CHECK(worst <= 300);
  // The same from what is actually in the buffer: 20 mA per channel at full duty plus
  // 1 mA quiescent per pixel.
  CHECK(worstRaw * 20 / 255 + 40 <= 300);

  // Without a budget the flash goes out at full brightness.
  Rig free;
  free.run(200, 0.5f);
  uint16_t peak = 0;
  for (int i = 0; i < 200; ++i) {
    free.run(5, 1.5f);
    peak = std::max(peak, free.sculpture.lights().lastMilliamps());
  }
  CHECK(peak > 1200);
  CHECK_EQ(free.pixels.scaled, 0);
}

TEST(lights_boot_sweep_exercises_every_led_in_every_colour) {
  Rig rig(false);  // default configuration: boot sweep on
  const int count = rig.pixels.pixelCount();
  std::vector<int> sawRed(count, 0), sawGreen(count, 0), sawBlue(count, 0);
  for (rig.now = 0; rig.now < 1300; rig.now += 5) {
    rig.sculpture.update(rig.now);
    for (int i = 0; i < count; ++i) {
      if (rig.pixels.r(i) > 100 && rig.pixels.g(i) == 0 && rig.pixels.b(i) == 0) sawRed[i] = 1;
      if (rig.pixels.g(i) > 100 && rig.pixels.r(i) == 0 && rig.pixels.b(i) == 0) sawGreen[i] = 1;
      if (rig.pixels.b(i) > 100 && rig.pixels.r(i) == 0 && rig.pixels.g(i) == 0) sawBlue[i] = 1;
    }
  }
  for (int i = 0; i < count; ++i) {  // including the pixels that belong to no member
    CHECK(sawRed[i]);
    CHECK(sawGreen[i]);
    CHECK(sawBlue[i]);
  }
  // Afterwards the normal picture takes over and the spare pixels go dark.
  rig.run(100, 0.0f);
  CHECK_EQ(rig.pixels.r(count - 1) + rig.pixels.g(count - 1) + rig.pixels.b(count - 1), 0);
}

TEST(lights_render_at_the_configured_frame_rate) {
  Rig rig;
  const int before = rig.pixels.shows;
  for (uint32_t t = 0; t < 1000; ++t) rig.sculpture.update(rig.now + t);  // called every ms
  const int frames = rig.pixels.shows - before;
  CHECK(frames >= 48 && frames <= 51);  // 20 ms per frame
  rig.sculpture.lights().update(rig.st(), rig.now + 1000);
  CHECK(!rig.sculpture.lights().update(rig.st(), rig.now + 1001));  // not due: nothing drawn
}

TEST(lights_reversed_mapping_mirrors_a_member) {
  Rig forward, reversed;
  reversed.sculpture.lights().mapMember(2, 2 * kPerMember, kPerMember, true);
  // A sideways push ruptures the left rafter somewhere off-centre; compare during the heal.
  for (Rig* rig : {&forward, &reversed}) {
    rig->sculpture.truss().setCapacity(0, 1000.0f, 1000.0f);
    rig->sculpture.truss().setCapacity(1, 1000.0f, 1000.0f);
    rig->run(400, 0.0f, 21.0f);
    rig->run(2600, 0.0f);
    while (rig->st().state() != kStateHealing) rig->run(5, 0.0f);
    rig->run(600, 0.0f);
  }
  CHECK(forward.st().member(2).breakAt != 128);
  bool asymmetric = false;
  for (int i = 0; i < kPerMember; ++i) {
    const int a = 2 * kPerMember + i;
    const int b = 2 * kPerMember + (kPerMember - 1 - i);
    CHECK_EQ(forward.pixels.r(a), reversed.pixels.r(b));
    CHECK_EQ(forward.pixels.g(a), reversed.pixels.g(b));
    CHECK_EQ(forward.pixels.b(a), reversed.pixels.b(b));
    if (forward.pixels.g(a) != forward.pixels.g(b)) asymmetric = true;
  }
  CHECK(asymmetric);  // otherwise the test would prove nothing
}

TEST(lights_fault_alarm_and_feedback_flash) {
  // A member whose load cell is gone blinks amber twice every two seconds.
  DirectSculpture<3> direct;
  fakes::PixelBuffer pixels(36);
  direct.attachPixels(&pixels);
  direct.lights().mapEvenly(3, 12);
  direct.lights().config().bootSweep = false;
  direct.lights().config().gamma = false;
  direct.begin(0);
  direct.structure().setSensor(1, 0.0f, false);
  int amber = 0, dim = 0;
  for (uint32_t t = 0; t < 2000; t += 20) {
    direct.update(t);
    const int r = pixels.r(12), g = pixels.g(12), b = pixels.b(12);
    CHECK(r > g && b == 0);
    if (r > 100) ++amber; else ++dim;
    CHECK(pixels.r(0) < 30);  // the healthy neighbour is not affected
  }
  CHECK(amber >= 10 && amber <= 14);  // 2 x 120 ms out of 2000 ms
  CHECK(dim > amber);

  // The hardware-protection alarm overrides everything: red / white strobe on all pixels.
  Rig rig;
  rig.st().setAlarm(true);
  int red = 0, white = 0;
  for (int i = 0; i < 60; ++i) {
    rig.run(20, 0.3f);
    const int last = rig.pixels.pixelCount() - 1;
    CHECK_EQ(rig.pixels.r(last), 255);
    if (rig.pixels.g(last) == 255) ++white; else ++red;
  }
  CHECK(red > 15 && white > 15);

  // A tare is acknowledged with a green flash that fades.
  Rig tare;
  tare.run(100, 0.0f);
  tare.st().raise(kEventTare, 0, 0, tare.now);
  tare.run(20, 0.0f);
  const int flash = tare.pixels.g(0);
  CHECK(flash > 150);
  CHECK(tare.pixels.g(0) > tare.pixels.r(0));
  tare.run(600, 0.0f);
  CHECK(tare.pixels.g(0) < 20);
}

TEST(lights_resting_wave_travels_along_the_sculpture) {
  Rig rig;
  rig.sculpture.lights().config().attract = true;
  rig.run(3000, 0.0f);  // let it fade in
  long low = 1L << 30, high = 0;
  bool membersDiffer = false;
  for (int i = 0; i < 500; ++i) {
    rig.run(20, 0.0f);
    low = std::min(low, rig.memberSum(0));
    high = std::max(high, rig.memberSum(0));
    if (rig.memberSum(1) != rig.memberSum(2)) membersDiffer = true;
  }
  CHECK(high > low * 2);  // it breathes
  CHECK(membersDiffer);   // and not everywhere at once
  CHECK(high < 12 * 3 * 60);  // while staying subtle
}

TEST(lights_master_brightness_and_gamma) {
  Rig full, half, corrected;
  half.sculpture.lights().config().brightness = 128;
  corrected.sculpture.lights().config().gamma = true;
  full.run(100, 0.4f);
  half.run(100, 0.4f);
  corrected.run(100, 0.4f);
  CHECK_NEAR((double)half.memberSum(1) / (double)full.memberSum(1), 0.5, 0.03);
  CHECK(corrected.memberSum(1) < full.memberSum(1));  // gamma darkens the mid tones
  CHECK(corrected.memberSum(1) > 0);
}

TEST(lights_custom_palette) {
  Rig rig;
  Palette purple = rig.sculpture.lights().palette();
  for (Rgb& stop : purple.compression) stop = Rgb{255, 0, 255};
  rig.sculpture.lights().setPalette(purple);
  rig.run(100, 0.5f);
  CHECK_EQ(rig.pixels.g(kPerMember), 0);
  CHECK(rig.pixels.r(kPerMember) > 100);
  CHECK_EQ(rig.pixels.r(kPerMember), rig.pixels.b(kPerMember));
  CHECK_EQ(rig.sculpture.lights().paletteId(), kPaletteCount);
}

// ---- sound engine --------------------------------------------------------------------------

TEST(sound_events_map_to_the_right_effects) {
  Rig rig;
  CHECK_EQ(rig.audio.count(kSoundBoot), 1);
  rig.run(200, 0.5f);
  CHECK_EQ(rig.audio.count(kSoundTouch), 1);
  rig.run(400, 1.2f);
  CHECK_EQ(rig.audio.count(kSoundBuckle), 2);  // rafters fail in compression
  CHECK_EQ(rig.audio.count(kSoundSnap), 0);
  CHECK_EQ(rig.audio.count(kSoundCollapse), 1);
  rig.run(2800, 0.0f);
  CHECK_EQ(rig.audio.count(kSoundHeal), 1);
  rig.st().raise(kEventTare, 0, 0, rig.now);
  CHECK_EQ(rig.audio.count(kSoundTare), 1);

  // A tension failure sounds different.
  Rig tension;
  tension.sculpture.truss().setCapacity(0, 1000.0f, 1000.0f);
  tension.sculpture.truss().setCapacity(1, 1000.0f, 1000.0f);
  tension.run(400, 0.0f, 21.0f);
  CHECK_EQ(tension.audio.count(kSoundSnap), 1);
  CHECK_EQ(tension.audio.count(kSoundBuckle), 0);
}

TEST(sound_creaks_follow_the_strain) {
  auto creaks = [](float from, float to, uint32_t ms) {
    Rig rig;
    rig.sculpture.behavior().snapEnabled = false;
    for (uint32_t t = 0; t <= ms; t += 5) {
      const float u = from + (to - from) * (float)t / (float)ms;
      const float loads[2] = {u * 10.0f / 0.57735f, 0.0f};
      rig.st().injectLoads(loads);
      rig.sculpture.update(t);
    }
    return rig.audio.count(kSoundCreak);
  };
  CHECK_EQ(creaks(0.0f, 0.25f, 10000), 0);  // lightly loaded: silent
  const int steady = creaks(0.9f, 0.9f, 10000);
  CHECK(steady >= 10 && steady <= 60);      // heavily loaded: now and then
  const int working = creaks(0.3f, 1.0f, 10000);
  CHECK(working > steady);                  // being loaded: it talks
  const int fast = creaks(0.3f, 1.0f, 2000);
  CHECK(fast * 5 > working);                // faster loading, denser creaking
}

TEST(sound_creak_position_and_loudness_follow_the_busiest_member) {
  DirectSculpture<3> s;
  fakes::AudioLog audio;
  s.attachAudio(&audio);
  s.setCapacityAll(20.0f, 20.0f);
  s.behavior().snapEnabled = false;
  s.begin(0);
  for (uint32_t t = 0; t < 20000; t += 5) {
    s.structure().setSensor(2, 12.0f + 6.0f * (float)(t % 2000) / 2000.0f);  // right-most member
    s.update(t);
  }
  long place = 0;
  int count = 0;
  for (const auto& e : audio.played) {
    if (e.sound != kSoundCreak) continue;
    place += e.place;
    ++count;
    CHECK(e.intensity > 80);
  }
  CHECK(count > 20);
  CHECK(place / count > 200);  // member 2 sits at the right end (place 255)
}

TEST(sound_can_be_muted_and_creaks_switched_off) {
  Rig quiet;
  quiet.sculpture.sound().config().creakDensity = 0;
  quiet.sculpture.behavior().snapEnabled = false;
  for (int i = 0; i < 10; ++i) {
    quiet.run(500, 0.5f);
    quiet.run(500, 0.95f);
  }
  CHECK_EQ(quiet.audio.count(kSoundCreak), 0);
  CHECK(quiet.audio.count(kSoundWarning) > 0);  // events still sound

  Rig muted;
  const size_t before = muted.audio.played.size();
  muted.sculpture.sound().config().enabled = false;
  muted.run(400, 1.2f);
  CHECK_EQ(muted.audio.played.size(), before);
}

TEST(sound_warning_is_rate_limited_and_alarm_repeats) {
  Rig rig;
  rig.sculpture.behavior().snapEnabled = false;
  // In and out of the warning band every 200 ms for 3 s: 8 crossings, at most 3 sounds.
  for (int i = 0; i < 8; ++i) {
    rig.run(200, 0.5f);
    rig.run(200, 0.8f);
  }
  CHECK(rig.log.count(kEventWarning) >= 14);
  CHECK(rig.audio.count(kSoundWarning) >= 2 && rig.audio.count(kSoundWarning) <= 4);

  rig.st().setAlarm(true);
  rig.run(3000, 0.5f);
  CHECK(rig.audio.count(kSoundAlarm) >= 4 && rig.audio.count(kSoundAlarm) <= 6);  // every 0.7 s
  const int creaksDuringAlarm = rig.audio.count(kSoundCreak);
  rig.run(1000, 0.9f);
  CHECK_EQ(rig.audio.count(kSoundCreak), creaksDuringAlarm);  // the siren has the floor
}

TEST(sound_touch_chime_is_optional) {
  Rig rig;
  rig.sculpture.sound().config().touchChime = false;
  rig.run(200, 0.5f);
  CHECK_EQ(rig.audio.count(kSoundTouch), 0);
}

// ---- buzzer --------------------------------------------------------------------------------

TEST(buzzer_plays_a_pattern_note_by_note) {
  fakes::ToneLog tone;
  ToneSequencer buzzer(tone);
  buzzer.play(kSoundBoot, 255, 128);
  CHECK(!buzzer.busy());  // starts on the next update
  for (uint32_t t = 0; t < 600; ++t) buzzer.update(t);
  const std::vector<uint16_t> expected = {523, 659, 784, 1047, 0};
  CHECK(tone.tones == expected);
  CHECK(!buzzer.busy());
  CHECK_EQ(buzzer.current(), kSoundNone);
  CHECK_EQ(tone.current, 0);  // ends silent
}

TEST(buzzer_note_timing) {
  fakes::ToneLog tone;
  ToneSequencer buzzer(tone);
  buzzer.play(kSoundTare, 255, 128);  // 1319 Hz 50 ms, rest 30 ms, 1760 Hz 90 ms
  std::vector<uint32_t> changes;
  uint16_t last = 0xFFFF;
  for (uint32_t t = 100; t < 400; ++t) {
    buzzer.update(t);
    if (tone.current != last) {
      changes.push_back(t - 100);
      last = tone.current;
    }
  }
  CHECK_EQ(changes.size(), 4u);
  if (changes.size() == 4) {
    CHECK_EQ(changes[0], 0);
    CHECK_EQ(changes[1], 50);
    CHECK_EQ(changes[2], 80);
    CHECK_EQ(changes[3], 170);
  }
}

TEST(buzzer_snap_is_a_falling_sweep) {
  fakes::ToneLog tone;
  ToneSequencer buzzer(tone);
  buzzer.play(kSoundSnap, 255, 128);
  for (uint32_t t = 0; t < 69; ++t) buzzer.update(t);  // first step: 5200 -> 600 Hz in 70 ms
  CHECK(tone.tones.size() >= 6);
  CHECK_EQ(tone.tones.front(), 5200);
  for (size_t i = 1; i < tone.tones.size(); ++i) {
    CHECK(tone.tones[i] < tone.tones[i - 1]);
    CHECK(tone.tones[i] >= 600);
  }
  for (uint32_t t = 69; t < 400; ++t) buzzer.update(t);
  CHECK(!buzzer.busy());
  CHECK_EQ(tone.current, 0);
}

TEST(buzzer_loud_events_interrupt_quiet_ones_not_the_reverse) {
  fakes::ToneLog tone;
  ToneSequencer buzzer(tone);
  buzzer.play(kSoundWarning, 200, 128);
  for (uint32_t t = 0; t < 50; ++t) buzzer.update(t);
  CHECK_EQ(buzzer.current(), kSoundWarning);

  buzzer.play(kSoundSnap, 255, 128);
  buzzer.update(50);
  CHECK_EQ(buzzer.current(), kSoundSnap);

  buzzer.play(kSoundCreak, 255, 128);  // must not cut the snap short
  buzzer.play(kSoundWarning, 255, 128);
  buzzer.update(51);
  CHECK_EQ(buzzer.current(), kSoundSnap);

  buzzer.play(kSoundCollapse, 255, 128);
  buzzer.update(52);
  CHECK_EQ(buzzer.current(), kSoundCollapse);

  buzzer.play(kSoundAlarm, 255, 128);
  buzzer.update(53);
  CHECK_EQ(buzzer.current(), kSoundAlarm);

  buzzer.play(kSoundNone, 255, 128);
  buzzer.play(200, 255, 128);  // not a sound
  buzzer.update(54);
  CHECK_EQ(buzzer.current(), kSoundAlarm);
}

TEST(buzzer_creak_is_a_single_short_tick) {
  fakes::ToneLog tone;
  ToneSequencer buzzer(tone);
  for (int intensity : {0, 128, 255}) {
    tone.tones.clear();
    const uint32_t start = 1000u + (uint32_t)intensity * 100u;
    buzzer.play(kSoundCreak, (uint8_t)intensity, 128);
    uint32_t onFor = 0;
    for (uint32_t t = start; t < start + 50; ++t) {
      buzzer.update(t);
      if (tone.current != 0) ++onFor;
    }
    CHECK_EQ(tone.tones.size(), 2u);  // on, off
    CHECK(tone.tones[0] >= 1500 && tone.tones[0] <= 3300);
    CHECK(onFor >= 3 && onFor <= 7);
    CHECK(!buzzer.busy());
  }
}

// ---- DFPlayer ------------------------------------------------------------------------------

TEST(dfplayer_frames_match_the_published_protocol) {
  uint8_t frame[10];
  DfPlayer::buildFrame(0x12, 5, frame);  // play /mp3/0005.mp3
  const uint8_t play5[10] = {0x7E, 0xFF, 0x06, 0x12, 0x00, 0x00, 0x05, 0xFE, 0xE4, 0xEF};
  for (int i = 0; i < 10; ++i) CHECK_EQ(frame[i], play5[i]);

  DfPlayer::buildFrame(0x06, 20, frame);  // volume 20
  const uint8_t volume20[10] = {0x7E, 0xFF, 0x06, 0x06, 0x00, 0x00, 0x14, 0xFE, 0xE1, 0xEF};
  for (int i = 0; i < 10; ++i) CHECK_EQ(frame[i], volume20[i]);

  DfPlayer::buildFrame(0x03, 0x0102, frame);  // a 16-bit parameter
  CHECK_EQ(frame[5], 0x01);
  CHECK_EQ(frame[6], 0x02);
  uint16_t sum = 0;
  for (int i = 1; i <= 6; ++i) sum = (uint16_t)(sum + frame[i]);
  CHECK_EQ((uint16_t)(sum + (uint16_t)((frame[7] << 8) | frame[8])), 0);  // checksum closes
}

TEST(dfplayer_waits_for_the_module_and_spaces_its_commands) {
  fakes::ByteLog port;
  DfPlayer player(port);
  player.play(kSoundSnap, 255, 128);  // before begin(): ignored
  player.begin(24, 1000);
  for (uint32_t t = 1000; t < 2400; t += 10) player.update(t);
  CHECK(port.frames.empty());  // the module is still indexing its card

  std::vector<uint32_t> sentAt;
  size_t seen = 0;
  for (uint32_t t = 2400; t < 3200; t += 1) {
    player.update(t);
    if (port.frames.size() != seen) {
      seen = port.frames.size();
      sentAt.push_back(t);
    }
  }
  CHECK_EQ(port.frames.size(), 2u);
  if (port.frames.size() == 2) {
    CHECK_EQ(port.frames[0][3], 0x09);  // select the SD card
    CHECK_EQ(port.frames[0][6], 2);
    CHECK_EQ(port.frames[1][3], 0x06);  // volume
    CHECK_EQ(port.frames[1][6], 24);
    CHECK(sentAt[1] - sentAt[0] >= 60);
  }
  player.setVolume(99);
  for (uint32_t t = 3200; t < 3400; ++t) player.update(t);
  CHECK_EQ(port.frames.back()[6], 30);  // clamped to the module's maximum
}

TEST(dfplayer_policy_one_voice_loudest_wins_creaks_rationed) {
  fakes::ByteLog port;
  DfPlayer player(port);
  player.begin(20, 0);
  uint32_t t = 0;
  auto runTo = [&](uint32_t until) {
    for (; t < until; ++t) player.update(t);
  };
  auto tracks = [&]() {
    std::vector<int> played;
    for (const auto& f : port.frames) {
      if (f[3] == 0x12) played.push_back(f[6]);
    }
    return played;
  };
  runTo(2000);

  player.play(kSoundCreak, 100, 128);
  runTo(2100);
  player.play(kSoundCreak, 100, 128);  // 100 ms later: too soon, the sample is ~1 s long
  runTo(3300);
  player.play(kSoundCreak, 100, 128);  // now it may
  runTo(3400);
  CHECK(tracks() == std::vector<int>({kSoundCreak, kSoundCreak}));

  runTo(5000);
  player.play(kSoundSnap, 255, 128);
  runTo(5100);
  player.play(kSoundCreak, 100, 128);    // dropped: the snap is still ringing
  player.play(kSoundWarning, 100, 128);  // dropped too
  runTo(5200);
  player.play(kSoundCollapse, 255, 128);  // louder: interrupts
  runTo(5300);
  CHECK(tracks() == std::vector<int>({kSoundCreak, kSoundCreak, kSoundSnap, kSoundCollapse}));

  runTo(11000);  // the collapse sample has finished
  player.play(kSoundWarning, 100, 128);
  runTo(11100);
  CHECK_EQ(tracks().back(), kSoundWarning);
}
