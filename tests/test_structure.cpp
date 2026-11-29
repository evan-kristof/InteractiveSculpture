/**
 * @file test_structure.cpp
 * @brief The failure state machine: warning, snap, redistribution, collapse, heal.
 * SPDX-License-Identifier: MIT
 */
#include <vector>

#include "InteractiveTruss.h"
#include "fakes.h"
#include "mini_test.h"

using namespace itruss;

namespace {

/// Hold a set of loads on a model-mode sculpture from `from` to `to` (ms), 10 ms per tick.
template <typename S>
uint32_t hold(S& sculpture, uint32_t from, uint32_t to, const std::vector<float>& loads) {
  for (uint32_t t = from; t <= to; t += 10) {
    sculpture.structure().injectLoads(loads.data());
    sculpture.update(t);
  }
  return to;
}

/// The classic triangle with tension capacity 20 and buckling capacity 10.
struct Triangle {
  Sculpture<3, 3, 2, 2> sculpture;
  fakes::EventLog log;

  Triangle() {
    presets::equilateralTriangle(sculpture.truss(), 0.5f);
    sculpture.truss().setCapacityAll(20.0f, 10.0f);
    sculpture.behavior().smoothingMs = 0;
    sculpture.begin(0);
    sculpture.structure().addListener(&log);
  }
  /// Downward load that puts the rafters at the given utilization.
  static float loadFor(float utilization) { return utilization * 10.0f / 0.57735f; }
  Structure& st() { return sculpture.structure(); }
};

/// Cross-braced Pratt bridge where only the two diagonals of one centre panel can fail.
struct Bridge {
  Sculpture<12, 23, 5, 5> sculpture;
  fakes::EventLog log;

  Bridge() {
    presets::pratt(sculpture.truss(), 6, 1.0f, 1.0f, true);
    sculpture.truss().setCapacityAll(1000.0f, 1000.0f);
    sculpture.truss().setCapacity(18, 5.0f, 5.0f);     // tension diagonal: weak
    sculpture.truss().setCapacity(21, 1000.0f, 8.0f);  // its partner: buckles at 8
    sculpture.behavior().smoothingMs = 0;
    sculpture.begin(0);
    sculpture.structure().addListener(&log);
  }
  Structure& st() { return sculpture.structure(); }
};

}  // namespace

TEST(structure_starts_at_rest_and_announces_boot) {
  Sculpture<3, 3, 2, 2> s;
  fakes::EventLog log;
  s.structure().addListener(&log);
  presets::equilateralTriangle(s.truss(), 0.5f);
  CHECK_EQ(s.structure().error(), kConfigNotStarted);
  s.update(5);  // harmless before begin()
  CHECK_EQ(s.begin(100), kConfigOk);
  CHECK_EQ(s.structure().state(), kStateRest);
  CHECK_EQ(log.count(kEventBoot), 1);
  CHECK_EQ(s.structure().memberCount(), 3);
}

TEST(structure_phases_follow_utilization_with_hysteresis) {
  Triangle t;
  uint32_t now = 0;
  now = hold(t.sculpture, now, now + 50, {Triangle::loadFor(0.55f), 0});
  CHECK_EQ(t.st().member(1).phase, kMemberOk);
  CHECK_NEAR(t.st().member(1).utilization, 0.55, 1e-3);
  CHECK(t.st().member(1).force < 0.0f);  // rafters are squeezed
  CHECK(t.st().member(0).force > 0.0f);  // the tie is stretched

  now = hold(t.sculpture, now, now + 50, {Triangle::loadFor(0.75f), 0});
  CHECK_EQ(t.st().member(1).phase, kMemberWarning);
  CHECK_EQ(t.log.count(kEventWarning), 2);  // both rafters, once each

  now = hold(t.sculpture, now, now + 50, {Triangle::loadFor(0.93f), 0});
  CHECK_EQ(t.st().member(1).phase, kMemberCritical);

  now = hold(t.sculpture, now, now + 50, {Triangle::loadFor(0.88f), 0});
  CHECK_EQ(t.st().member(1).phase, kMemberCritical);  // just below the threshold: stays

  now = hold(t.sculpture, now, now + 50, {Triangle::loadFor(0.80f), 0});
  CHECK_EQ(t.st().member(1).phase, kMemberWarning);

  now = hold(t.sculpture, now, now + 50, {Triangle::loadFor(0.68f), 0});
  CHECK_EQ(t.st().member(1).phase, kMemberWarning);  // hysteresis again

  now = hold(t.sculpture, now, now + 50, {Triangle::loadFor(0.60f), 0});
  CHECK_EQ(t.st().member(1).phase, kMemberOk);
  CHECK_EQ(t.log.count(kEventWarning), 2);  // no chatter
  CHECK_EQ(t.log.count(kEventSnap), 0);
  CHECK_NEAR(t.st().peakUtilization(), 0.60, 1e-3);
}

TEST(structure_a_knock_does_not_snap_but_a_sustained_overload_does) {
  Triangle t;
  uint32_t now = hold(t.sculpture, 0, 100, {Triangle::loadFor(0.5f), 0});
  // 100 ms above the limit: shorter than the 150 ms dwell.
  now = hold(t.sculpture, now + 10, now + 100, {Triangle::loadFor(1.08f), 0});
  now = hold(t.sculpture, now + 10, now + 400, {Triangle::loadFor(0.5f), 0});
  CHECK_EQ(t.log.count(kEventSnap), 0);

  now = hold(t.sculpture, now + 10, now + 300, {Triangle::loadFor(1.08f), 0});
  CHECK_EQ(t.log.count(kEventSnap), 2);  // both rafters reach the limit together
  CHECK_EQ(t.log.first(kEventSnap)->value, kFailBuckle);
  CHECK_EQ(t.st().member(1).phase, kMemberSnapped);
  CHECK(t.st().broken(1));
  CHECK(!t.st().broken(0));
}

TEST(structure_gross_overload_snaps_at_once) {
  Triangle t;
  hold(t.sculpture, 0, 100, {Triangle::loadFor(0.5f), 0});
  t.st().injectLoads(std::vector<float>{Triangle::loadFor(1.4f), 0}.data());
  t.sculpture.update(110);
  CHECK_EQ(t.log.count(kEventSnap), 2);
}

TEST(structure_tension_failure_is_a_rupture) {
  Triangle t;
  t.sculpture.truss().setCapacity(0, 1000.0f, 1000.0f);
  t.sculpture.truss().setCapacity(1, 1000.0f, 1000.0f);
  // A sideways push of 21 stretches the left rafter with 21 > 20.
  hold(t.sculpture, 0, 400, {0, 21.0f});
  CHECK_EQ(t.log.count(kEventSnap), 1);
  CHECK_EQ(t.log.first(kEventSnap)->index, 2);
  CHECK_EQ(t.log.first(kEventSnap)->value, kFailRupture);
  // A rupture can be anywhere in the middle half of the member, a buckle sits mid-length.
  CHECK(t.st().member(2).breakAt >= 64 && t.st().member(2).breakAt <= 191);
}

TEST(structure_determinate_truss_collapses_on_the_first_snap) {
  Triangle t;
  hold(t.sculpture, 0, 400, {Triangle::loadFor(1.1f), 0});
  CHECK_EQ(t.st().state(), kStateCollapsed);
  CHECK_EQ(t.log.count(kEventCollapse), 1);
  CHECK(t.st().collapseOrigin() == 1 || t.st().collapseOrigin() == 2);
  // A collapsed structure carries nothing.
  CHECK_NEAR(t.st().member(0).force, 0.0, 1e-6);
  CHECK_NEAR(t.st().peakUtilization(), 0.0, 1e-6);
  // ...but it still knows somebody is pushing.
  CHECK(t.st().inputLevel() > 10.0f);
}

TEST(structure_redundant_truss_reroutes_the_load_before_it_collapses) {
  Bridge b;
  const std::vector<float> load = {0, 0, 14.0f, 0, 0};

  // Before anything breaks the two diagonals of the braced panel share the shear.
  b.st().injectLoads(load.data());
  b.sculpture.update(0);
  b.sculpture.update(10);
  const float before = b.st().member(21).force;
  CHECK(before < 0.0f && before > -8.0f);
  CHECK(b.st().member(18).force > 5.0f);  // over its limit of 5

  uint32_t now = hold(b.sculpture, 20, 190, load);
  CHECK_EQ(b.log.count(kEventSnap), 1);
  CHECK_EQ(b.log.first(kEventSnap)->index, 18);
  CHECK_EQ(b.log.first(kEventSnap)->value, kFailRupture);
  CHECK_EQ(b.st().state(), kStateActive);  // still standing
  CHECK_EQ(b.log.count(kEventCollapse), 0);
  CHECK_EQ(b.st().brokenCount(), 1);

  // The partner now carries the whole panel shear: 14 / 2 / sin 45 = 9.9, above its 8.
  b.sculpture.update(now + 10);
  CHECK_NEAR(b.st().member(21).force, -9.899, 2e-2);
  CHECK_NEAR(b.st().member(18).force, 0.0, 1e-6);

  hold(b.sculpture, now + 20, now + 400, load);
  CHECK_EQ(b.log.count(kEventSnap), 2);
  CHECK_EQ(b.log.count(kEventCollapse), 1);
  CHECK_EQ(b.log.first(kEventCollapse)->index, 21);
  CHECK_EQ(b.st().state(), kStateCollapsed);
}

TEST(structure_heals_itself_once_everybody_lets_go) {
  Triangle t;
  uint32_t now = hold(t.sculpture, 0, 400, {Triangle::loadFor(1.1f), 0});
  CHECK_EQ(t.st().state(), kStateCollapsed);

  // Still loaded: stays down, however long.
  now = hold(t.sculpture, now + 10, now + 6000, {Triangle::loadFor(0.9f), 0});
  CHECK_EQ(t.st().state(), kStateCollapsed);
  CHECK_EQ(t.log.count(kEventHealStart), 0);

  // Released: after the heal delay (2.5 s of quiet) it starts mending.
  now = hold(t.sculpture, now + 10, now + 2400, {0, 0});
  CHECK_EQ(t.st().state(), kStateCollapsed);
  now = hold(t.sculpture, now + 10, now + 200, {0, 0});
  CHECK_EQ(t.st().state(), kStateHealing);
  CHECK_EQ(t.log.count(kEventHealStart), 1);
  CHECK_EQ(t.log.first(kEventHealStart)->value, 1);  // 1 = after a collapse
  CHECK_EQ(t.st().member(0).phase, kMemberHealing);  // every member re-welds after a collapse
  CHECK_EQ(t.st().brokenCount(), 0);

  now = hold(t.sculpture, now + 10, now + 1600, {0, 0});
  CHECK_EQ(t.st().state(), kStateRest);
  CHECK_EQ(t.log.count(kEventHealed), 1);
  CHECK_EQ(t.st().member(1).phase, kMemberOk);

  // And it works again.
  now = hold(t.sculpture, now + 800, now + 900, {Triangle::loadFor(0.5f), 0});
  CHECK_EQ(t.st().state(), kStateActive);
  CHECK_NEAR(t.st().member(1).utilization, 0.5, 1e-3);
}

TEST(structure_no_snap_right_after_a_heal) {
  Triangle t;
  uint32_t now = hold(t.sculpture, 0, 400, {Triangle::loadFor(1.1f), 0});
  now = hold(t.sculpture, now + 10, now + 2700, {0, 0});
  CHECK_EQ(t.st().state(), kStateHealing);
  // Somebody leans on it again while it is still re-welding.
  now = hold(t.sculpture, now + 10, now + 1700, {Triangle::loadFor(1.2f), 0});
  CHECK_EQ(t.log.count(kEventSnap), 2);  // only the original two
  // Once the hold-off has passed the overload counts again.
  hold(t.sculpture, now + 10, now + 1500, {Triangle::loadFor(1.2f), 0});
  CHECK_EQ(t.log.count(kEventSnap), 4);
}

TEST(structure_partial_damage_heals_only_the_broken_member) {
  Bridge b;
  uint32_t now = hold(b.sculpture, 0, 200, {0, 0, 14.0f, 0, 0});
  CHECK_EQ(b.st().brokenCount(), 1);
  // Back off before the partner goes, then let go completely.
  now = hold(b.sculpture, now + 10, now + 2700, {0, 0, 0, 0, 0});
  CHECK_EQ(b.st().state(), kStateHealing);
  CHECK_EQ(b.log.first(kEventHealStart)->value, 0);  // 0 = no collapse involved
  CHECK_EQ(b.st().member(18).phase, kMemberHealing);
  CHECK_EQ(b.st().member(0).phase, kMemberOk);  // undamaged members are left alone
  hold(b.sculpture, now + 10, now + 1600, {0, 0, 0, 0, 0});
  CHECK_EQ(b.st().member(18).phase, kMemberOk);
  CHECK_EQ(b.log.count(kEventCollapse), 0);
}

TEST(structure_manual_heal_and_auto_heal_switch) {
  Triangle t;
  t.sculpture.behavior().autoHeal = false;
  uint32_t now = hold(t.sculpture, 0, 400, {Triangle::loadFor(1.1f), 0});
  now = hold(t.sculpture, now + 10, now + 10000, {0, 0});
  CHECK_EQ(t.st().state(), kStateCollapsed);  // waits for the operator
  t.st().heal(now);
  CHECK_EQ(t.st().state(), kStateHealing);
  t.st().heal(now);  // a second call does nothing
  CHECK_EQ(t.log.count(kEventHealStart), 1);
}

TEST(structure_touch_and_rest_events) {
  Triangle t;
  uint32_t now = hold(t.sculpture, 0, 500, {0, 0});
  CHECK_EQ(t.st().state(), kStateRest);
  CHECK_EQ(t.log.count(kEventTouch), 0);

  // Below the quiet threshold (4 % of the smallest capacity = 0.4) nothing happens.
  CHECK_NEAR(t.st().quietForce(), 0.4, 1e-4);
  now = hold(t.sculpture, now + 10, now + 300, {0.3f, 0});
  CHECK_EQ(t.st().state(), kStateRest);

  now = hold(t.sculpture, now + 10, now + 300, {3.0f, 0});
  CHECK_EQ(t.st().state(), kStateActive);
  CHECK_EQ(t.log.count(kEventTouch), 1);

  // Quiet for less than the rest timeout (8 s): still active.
  now = hold(t.sculpture, now + 10, now + 7000, {0, 0});
  CHECK_EQ(t.st().state(), kStateActive);
  now = hold(t.sculpture, now + 10, now + 1200, {0, 0});
  CHECK_EQ(t.st().state(), kStateRest);
  CHECK_EQ(t.log.count(kEventRest), 1);
}

TEST(structure_snapping_can_be_switched_off) {
  Triangle t;
  t.sculpture.behavior().snapEnabled = false;
  hold(t.sculpture, 0, 2000, {Triangle::loadFor(1.6f), 0});
  CHECK_EQ(t.log.count(kEventSnap), 0);
  CHECK_NEAR(t.st().member(1).utilization, 1.6, 1e-3);
  CHECK_EQ(t.st().member(1).phase, kMemberCritical);
}

TEST(structure_without_limits_never_complains) {
  Sculpture<3, 3, 2, 2> s;
  fakes::EventLog log;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.begin(0);
  s.structure().addListener(&log);
  hold(s, 0, 1000, {5000.0f, 0});
  CHECK_NEAR(s.structure().member(1).utilization, 0.0, 1e-6);
  CHECK_EQ(log.count(kEventSnap), 0);
  CHECK_EQ(log.count(kEventWarning), 0);
  CHECK_NEAR(s.structure().member(1).force, -2886.75, 0.5);
}

TEST(structure_alarm_is_reported_and_cleared) {
  Triangle t;
  t.st().setAlarm(true);
  t.sculpture.update(10);
  CHECK(t.st().alarm());
  CHECK_EQ(t.log.count(kEventAlarm), 1);
  t.sculpture.update(20);
  CHECK_EQ(t.log.count(kEventAlarm), 1);  // once, not every update
  t.st().setAlarm(false);
  t.sculpture.update(30);
  CHECK(!t.st().alarm());
  CHECK_EQ(t.log.count(kEventAlarmCleared), 1);
}

TEST(structure_break_on_command) {
  Bridge b;
  hold(b.sculpture, 0, 50, {0, 0, 1.0f, 0, 0});
  CHECK(!b.st().snapMember(99, kFailRupture, 60));
  CHECK(b.st().snapMember(18, kFailRupture, 60));
  CHECK(!b.st().snapMember(18, kFailRupture, 60));  // already broken
  b.sculpture.update(70);
  CHECK_EQ(b.st().state(), kStateActive);
  CHECK(b.st().snapMember(21, kFailBuckle, 80));
  b.sculpture.update(90);
  CHECK_EQ(b.st().state(), kStateCollapsed);
  CHECK(!b.st().snapMember(0, kFailRupture, 100));  // nothing left to break
}

TEST(structure_smoothing_follows_with_the_configured_time_constant) {
  Triangle t;
  t.sculpture.behavior().smoothingMs = 100;
  const std::vector<float> load = {Triangle::loadFor(0.5f), 0};
  uint32_t now = hold(t.sculpture, 0, 100, load);
  // After one time constant a first-order filter has covered roughly 63 % of the step.
  CHECK(t.st().member(1).utilization > 0.25f && t.st().member(1).utilization < 0.40f);
  now = hold(t.sculpture, now + 10, now + 600, load);
  CHECK_NEAR(t.st().member(1).utilization, 0.5, 5e-3);
}

TEST(structure_survives_the_millis_rollover) {
  // millis() wraps after 49.7 days; an installation runs longer than that.
  Sculpture<3, 3, 2, 2> s;
  fakes::EventLog log;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.truss().setCapacityAll(20.0f, 10.0f);
  s.behavior().smoothingMs = 0;
  uint32_t now = 0xFFFFFFFFu - 1500u;
  s.begin(now);
  s.structure().addListener(&log);
  const std::vector<float> overload = {Triangle::loadFor(1.1f), 0};
  const std::vector<float> nothing = {0, 0};
  for (int i = 0; i < 40; ++i, now += 10) {
    s.structure().injectLoads(overload.data());
    s.update(now);
  }
  CHECK_EQ(s.structure().state(), kStateCollapsed);
  for (int i = 0; i < 500; ++i, now += 10) {  // 5 s, crossing zero on the way
    s.structure().injectLoads(nothing.data());
    s.update(now);
  }
  CHECK(now < 10000u);  // we did wrap
  CHECK_EQ(log.count(kEventHealed), 1);
  CHECK_EQ(s.structure().state(), kStateRest);
}

// ---- direct mode ---------------------------------------------------------------------------

TEST(direct_mode_shows_each_sensor_on_its_member) {
  DirectSculpture<3> s;
  fakes::EventLog log;
  s.structure().addListener(&log);
  s.setCapacityAll(20.0f, 12.0f);
  s.behavior().smoothingMs = 0;
  CHECK_EQ(s.begin(0), kConfigOk);
  CHECK(s.structure().directMode());
  CHECK_EQ(s.structure().loadCount(), 0);

  s.structure().setSensor(0, 10.0f);
  s.structure().setSensor(1, -6.0f);
  s.structure().setSensor(2, 0.0f);
  s.update(0);
  s.update(10);
  CHECK_NEAR(s.structure().member(0).force, 10.0, 1e-6);
  CHECK_NEAR(s.structure().member(0).utilization, 0.5, 1e-6);   // 10 of 20 in tension
  CHECK_NEAR(s.structure().member(1).utilization, 0.5, 1e-6);   // 6 of 12 in compression
  CHECK_EQ(s.structure().state(), kStateActive);
  CHECK_EQ(s.structure().member(0).place, 0);
  CHECK_EQ(s.structure().member(2).place, 255);
}

TEST(direct_mode_snaps_members_independently_unless_told_to_collapse) {
  DirectSculpture<3> s;
  fakes::EventLog log;
  s.structure().addListener(&log);
  s.setCapacityAll(20.0f, 12.0f);
  s.behavior().smoothingMs = 0;
  s.begin(0);
  for (uint32_t t = 0; t <= 400; t += 10) {
    s.structure().setSensor(1, -13.0f);
    s.structure().setSensor(0, 4.0f);
    s.update(t);
  }
  CHECK_EQ(log.count(kEventSnap), 1);
  CHECK_EQ(log.first(kEventSnap)->index, 1);
  CHECK_EQ(log.first(kEventSnap)->value, kFailBuckle);
  CHECK_EQ(log.count(kEventCollapse), 0);
  CHECK_EQ(s.structure().state(), kStateActive);
  CHECK_NEAR(s.structure().member(0).utilization, 0.2, 1e-6);  // the others carry on

  // Let go: it heals.
  for (uint32_t t = 410; t <= 3200; t += 10) {
    s.structure().setSensor(1, 0.0f);
    s.structure().setSensor(0, 0.0f);
    s.update(t);
  }
  CHECK_EQ(log.count(kEventHealStart), 1);

  // The triangle setting: one snap takes everything down.
  DirectSculpture<3> all;
  fakes::EventLog allLog;
  all.structure().addListener(&allLog);
  all.setCapacityAll(20.0f, 12.0f);
  all.behavior().directCollapseCount = 1;
  all.behavior().smoothingMs = 0;
  all.begin(0);
  for (uint32_t t = 0; t <= 400; t += 10) {
    all.structure().setSensor(2, 25.0f);
    all.update(t);
  }
  CHECK_EQ(allLog.count(kEventCollapse), 1);
  CHECK_EQ(all.structure().state(), kStateCollapsed);
}

TEST(direct_mode_marks_a_member_whose_sensor_is_gone) {
  DirectSculpture<3> s;
  fakes::EventLog log;
  s.structure().addListener(&log);
  s.begin(0);
  s.structure().setSensor(1, 0.0f, false);
  s.update(10);
  CHECK_EQ(s.structure().member(1).faulted, 1);
  CHECK_EQ(s.structure().member(0).faulted, 0);
  CHECK_EQ(log.count(kEventSensorLost), 1);
  CHECK(s.structure().state() != kStateFault);  // the other members keep working
  s.structure().setSensor(1, 2.0f, true);
  s.update(20);
  CHECK_EQ(s.structure().member(1).faulted, 0);
  CHECK_EQ(log.count(kEventSensorBack), 1);
}

TEST(direct_mode_rejects_too_many_members) {
  Sculpture<2, 3, 1, 3> s;
  CHECK_EQ(s.beginDirect(4, 0), kConfigNoMemory);
  CHECK_EQ(s.beginDirect(0, 0), kConfigEmpty);
  CHECK_EQ(s.beginDirect(3, 0), kConfigOk);
}

// ---- demo player ---------------------------------------------------------------------------

TEST(demo_player_runs_the_whole_show_on_the_bridge) {
  Sculpture<12, 23, 5, 5> s;
  Demo<5> demo;
  fakes::EventLog log;
  presets::pratt(s.truss(), 6, 0.3f, 0.3f, true);
  s.truss().setCapacityBySlenderness(40.0f, 30.0f, 0.3f);
  s.begin(0);
  s.structure().addListener(&log);
  demo.start(s.structure(), 0);
  CHECK(demo.running());

  float peak = 0.0f;
  int pushes = 0;
  bool loaded = false;
  for (uint32_t t = 0; t < 120000; t += 10) {
    demo.update(s.structure(), t);
    s.update(t);
    if (s.structure().peakUtilization() > peak) peak = s.structure().peakUtilization();
    const bool nowLoaded = s.structure().inputLevel() > s.structure().quietForce() * 2.0f;
    if (nowLoaded && !loaded) ++pushes;
    loaded = nowLoaded;
  }
  CHECK(pushes >= 12);                    // it keeps going, step after step
  CHECK(log.count(kEventWarning) >= 3);
  CHECK(log.count(kEventSnap) >= 1);      // the overload steps break something
  CHECK(log.count(kEventCollapse) >= 1);
  CHECK(log.count(kEventHealed) >= log.count(kEventCollapse) - 1);  // and it always recovers
  CHECK(peak >= 1.0f);

  demo.stop(s.structure());
  CHECK(!demo.running());
  CHECK(!s.structure().injected());
}

TEST(demo_player_can_be_told_not_to_break_anything) {
  Sculpture<3, 3, 2, 2> s;
  Demo<2> demo;
  fakes::EventLog log;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.truss().setCapacityAll(20.0f, 12.0f);
  s.begin(0);
  s.structure().addListener(&log);
  demo.allowOverload = false;
  demo.start(s.structure(), 0);
  float peak = 0.0f;
  for (uint32_t t = 0; t < 90000; t += 10) {
    demo.update(s.structure(), t);
    s.update(t);
    if (s.structure().peakUtilization() > peak) peak = s.structure().peakUtilization();
  }
  CHECK_EQ(log.count(kEventSnap), 0);
  CHECK(log.count(kEventWarning) >= 4);  // it does get close
  CHECK(peak > 0.9f && peak < 1.0f);
}

TEST(demo_player_works_in_direct_mode) {
  DirectSculpture<3> s;
  Demo<3> demo;
  fakes::EventLog log;
  s.structure().addListener(&log);
  s.setCapacityAll(20.0f, 12.0f);
  s.behavior().directCollapseCount = 1;
  s.begin(0);
  demo.start(s.structure(), 0);
  bool sawTension = false, sawCompression = false;
  for (uint32_t t = 0; t < 120000; t += 10) {
    demo.update(s.structure(), t);
    s.update(t);
    for (uint8_t m = 0; m < 3; ++m) {
      if (s.structure().member(m).force > 5.0f) sawTension = true;
      if (s.structure().member(m).force < -5.0f) sawCompression = true;
    }
  }
  CHECK(sawTension);
  CHECK(sawCompression);
  CHECK(log.count(kEventCollapse) >= 1);
  CHECK(log.count(kEventHealed) >= 1);
}
