/**
 * @file test_structure.cpp
 * @brief The failure state machine: warning, snap, redistribution, collapse, heal.
 * SPDX-License-Identifier: MIT
 */
#include <limits>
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

TEST(structure_a_member_broken_by_hand_gets_its_show_and_its_heal) {
  // The console's "break" on a sculpture nobody is touching. It used to stay broken until
  // somebody came and pushed: at rest nothing looked at the broken members.
  Bridge b;
  hold(b.sculpture, 0, 20000, {0, 0, 0, 0, 0});
  CHECK_EQ(b.st().state(), kStateRest);
  b.log.events.clear();
  CHECK(b.st().snapMember(18, kFailRupture, 20000));
  hold(b.sculpture, 20010, 20100, {0, 0, 0, 0, 0});
  CHECK_EQ(b.st().state(), kStateActive);
  CHECK_EQ(b.log.count(kEventTouch), 0);  // nobody touched it: no chime

  // It was quiet long before the break, but the heal still waits its full delay after it,
  // so that the snap is seen.
  hold(b.sculpture, 20110, 20000 + b.sculpture.behavior().healDelayMs - 20, {0, 0, 0, 0, 0});
  CHECK_EQ(b.st().state(), kStateActive);
  CHECK_EQ(b.st().member(18).phase, kMemberSnapped);
  hold(b.sculpture, 20000 + b.sculpture.behavior().healDelayMs - 10,
       20000 + b.sculpture.behavior().healDelayMs + 50, {0, 0, 0, 0, 0});
  CHECK_EQ(b.st().state(), kStateHealing);
  hold(b.sculpture, 20000 + b.sculpture.behavior().healDelayMs + 60, 26000, {0, 0, 0, 0, 0});
  CHECK_EQ(b.st().state(), kStateRest);
  CHECK_EQ(b.st().brokenCount(), 0);
  CHECK_EQ(b.log.count(kEventHealed), 1);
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

namespace {

/// The triangle read by two hanger cells (push down, push sideways): lose either one and the
/// loads can no longer be determined, which is how a sensor fault is provoked below.
struct Sensed {
  Sculpture<3, 3, 2, 2> sculpture;
  fakes::EventLog log;
  uint32_t now = 0;

  Sensed() {
    presets::equilateralTriangle(sculpture.truss(), 0.5f);
    sculpture.truss().setCapacityAll(20.0f, 10.0f);
    sculpture.behavior().smoothingMs = 0;
    sculpture.addLoadSensor(0);
    sculpture.addLoadSensor(1);
    sculpture.begin(0);
    sculpture.structure().addListener(&log);
  }
  Structure& st() { return sculpture.structure(); }
  /// Run for `ms` with `down` lb on the apex; cell 0 answers only if `cellOk`.
  void run(uint32_t ms, float down, bool cellOk = true) {
    for (const uint32_t end = now + ms; now < end; now += 10) {
      st().setSensor(0, down, cellOk);
      st().setSensor(1, 0.0f, true);
      sculpture.update(now);
    }
  }
  void runUntil(uint8_t state, float down) {
    for (int guard = 0; guard < 2000 && st().state() != state; ++guard) run(10, down);
  }
  bool anyMemberIn(uint8_t phase) {
    for (uint8_t m = 0; m < 3; ++m) if (st().member(m).phase == phase) return true;
    return false;
  }
};

}  // namespace

TEST(structure_a_sensor_fault_during_a_heal_does_not_strand_the_members) {
  Sensed s;
  s.run(500, 60.0f);  // far too much: down it goes
  CHECK_EQ(s.st().state(), kStateCollapsed);
  s.runUntil(kStateHealing, 0.0f);
  CHECK_EQ(s.st().state(), kStateHealing);
  CHECK(s.anyMemberIn(kMemberHealing));

  s.run(200, 0.0f, false);  // a cell drops out in the middle of the weld
  CHECK_EQ(s.st().state(), kStateFault);
  CHECK(!s.anyMemberIn(kMemberHealing));  // they used to stay in this phase for good ...

  s.run(200, 0.0f, true);
  CHECK_EQ(s.st().state(), kStateRest);
  s.run(1000, Triangle::loadFor(0.8f));
  CHECK_EQ(s.st().state(), kStateActive);
  CHECK(s.anyMemberIn(kMemberWarning));   // ... in which a member neither warns ...
  s.run(1000, 60.0f);
  CHECK(s.st().brokenCount() > 0);        // ... nor snaps
}

TEST(structure_a_sensor_fault_does_not_tidy_a_wreck_away) {
  Sensed s;
  s.run(500, 60.0f);
  CHECK_EQ(s.st().state(), kStateCollapsed);
  const uint8_t broken = s.st().brokenCount();
  CHECK(broken > 0);

  // The pull that brought it down also knocked a cell out for a moment.
  s.run(300, 0.0f, false);
  CHECK_EQ(s.st().state(), kStateFault);
  s.run(50, 0.0f, true);
  // It used to come back as "rest" with the members still broken, and stay like that.
  CHECK_EQ(s.st().state(), kStateCollapsed);
  CHECK_EQ(s.st().brokenCount(), broken);
  CHECK_EQ(s.log.count(kEventFaultCleared), 1);

  // And from there it heals as any wreck does.
  s.run(8000, 0.0f);
  CHECK_EQ(s.st().state(), kStateRest);
  CHECK_EQ(s.st().brokenCount(), 0);
}

TEST(structure_a_wreck_is_not_collapsed_again_when_a_fault_clears) {
  // The collapse is shown once. A cell that drops out over the wreck and comes back must not
  // start the collapse show (its white flash) again: on an intermittent cell that would be a
  // flash every time the cell came back.
  Sensed s;
  s.run(500, 60.0f);
  CHECK_EQ(s.st().state(), kStateCollapsed);
  const uint32_t collapsedAt = s.st().collapseSince();
  for (int round = 0; round < 5; ++round) {
    s.run(150, 0.0f, false);
    CHECK_EQ(s.st().state(), kStateFault);
    s.run(150, 0.0f, true);
    CHECK_EQ(s.st().state(), kStateCollapsed);
    CHECK_EQ(s.st().collapseSince(), collapsedAt);
  }
  CHECK_EQ(s.log.count(kEventCollapse), 1);
}

TEST(structure_a_break_in_the_tick_a_cell_is_lost_leaves_the_fault_on_show) {
  // The console's "break" lands in the very tick in which a cell is reported missing. The
  // fault must win: the loads cannot be known, and the visitors must see that something is
  // wrong. It used to turn into a collapse, heal, and then rest blind for good.
  Sensed s;
  s.run(500, 5.0f);
  CHECK(s.st().snapMember(1, kFailBuckle, s.now));
  s.run(10, 5.0f, false);  // the same tick: the cell goes, the break is resolved
  CHECK_EQ(s.st().state(), kStateFault);
  s.run(5000, 5.0f, false);
  CHECK_EQ(s.st().state(), kStateFault);  // still blind, and showing it
  s.run(100, 0.0f, true);                 // the cell is back: now the wreck is shown
  CHECK_EQ(s.st().state(), kStateCollapsed);
  s.run(8000, 0.0f);
  CHECK_EQ(s.st().state(), kStateRest);

  // A member past its limit in the tick the fault starts does not snap either.
  Sensed t;
  t.run(500, 5.0f);
  t.run(10, 30.0f, false);
  CHECK_EQ(t.st().state(), kStateFault);
  CHECK_EQ(t.st().brokenCount(), 0);
}

TEST(structure_a_heal_that_ends_under_load_keeps_the_warning) {
  // A member that is mended while somebody leans on it goes straight back to its warning or
  // critical phase, so that its pulse does not skip a frame (a one-frame blink).
  Triangle t;
  hold(t.sculpture, 0, 400, {Triangle::loadFor(1.4f), 0.0f});  // break it
  CHECK(t.st().brokenCount() > 0);
  uint32_t now = hold(t.sculpture, 410, 4000, {0.0f, 0.0f});
  while (t.st().state() != kStateHealing && now < 20000) {
    now = hold(t.sculpture, now + 10, now + 10, {0.0f, 0.0f});
  }
  CHECK_EQ(t.st().state(), kStateHealing);
  while (t.st().state() == kStateHealing && now < 30000) {
    now = hold(t.sculpture, now + 10, now + 10, {Triangle::loadFor(0.85f), 0.0f});
  }
  CHECK_EQ(t.st().state(), kStateActive);
  CHECK_EQ(t.st().member(1).phase, kMemberWarning);  // in the very tick the heal ended
}

TEST(structure_commands_during_a_sensor_fault_do_not_hide_it) {
  Sensed s;
  s.run(500, 60.0f);
  CHECK_EQ(s.st().state(), kStateCollapsed);
  s.run(300, 0.0f, false);
  CHECK_EQ(s.st().state(), kStateFault);

  // Somebody presses "heal" to make the amber blinking go away. The members are mended,
  // but the sculpture is still blind and must go on saying so.
  s.st().heal(s.now);
  s.run(4000, 0.0f, false);
  CHECK_EQ(s.st().state(), kStateFault);
  CHECK_EQ(s.st().brokenCount(), 0);
  CHECK(!s.anyMemberIn(kMemberSnapped) && !s.anyMemberIn(kMemberHealing));

  // Nor can a member be broken on command while nobody knows the loads.
  CHECK(!s.st().snapMember(0, kFailRupture, s.now));
  s.run(100, 0.0f, false);
  CHECK_EQ(s.st().state(), kStateFault);

  s.run(100, 0.0f, true);
  CHECK_EQ(s.st().state(), kStateRest);
}

TEST(structure_still_snaps_after_a_month_without_a_heal) {
  // 2^31 ms is 24.9 days. The post-heal hold-off was an absolute time compared as a signed
  // difference, so from then on, for another 24.9 days, nothing could snap.
  Triangle t;
  uint32_t now = 0x80000000u + 5000u;
  t.sculpture.update(now - 10);
  now = hold(t.sculpture, now, now + 3000, {60.0f, 0.0f});
  CHECK_EQ(t.log.count(kEventSnap) > 0, true);
  CHECK_EQ(t.st().state(), kStateCollapsed);

  // The hold-off itself still works, also across the wrap of the clock.
  Triangle u;
  now = 0xFFFFFFFFu - 4000u;
  now = hold(u.sculpture, now, now + 500, {60.0f, 0.0f});
  CHECK_EQ(u.st().state(), kStateCollapsed);
  while (u.st().state() != kStateHealing) now = hold(u.sculpture, now + 10, now + 10, {0.0f, 0.0f});
  const int snaps = u.log.count(kEventSnap);
  now = hold(u.sculpture, now + 10, now + 1600,
             {60.0f, 0.0f});  // 1.5 s weld + part of the 0.6 s grace
  CHECK_EQ(u.log.count(kEventSnap), snaps);
  now = hold(u.sculpture, now + 10, now + 1500, {60.0f, 0.0f});
  CHECK(u.log.count(kEventSnap) > snaps);
}

TEST(structure_shrugs_off_readings_that_are_not_numbers) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();

  // Model mode, loads injected.
  Triangle t;
  hold(t.sculpture, 0, 200, {nan, inf});
  for (uint8_t m = 0; m < 3; ++m) CHECK_EQ(t.st().member(m).force, 0.0f);
  hold(t.sculpture, 210, 400, {Triangle::loadFor(0.5f), 0.0f});
  CHECK_NEAR(t.st().member(1).utilization, 0.5, 0.01);  // it used to be NaN from here on

  // Direct mode, through the sensor interface: a NaN reading is a faulted sensor.
  DirectSculpture<3> d;
  d.setCapacityAll(10.0f, 10.0f);
  d.structure().behavior().smoothingMs = 0;
  d.begin(0);
  d.structure().setSensor(0, nan);
  d.structure().setSensor(1, -inf);
  d.structure().setSensor(2, 3.0f);
  d.update(10);
  CHECK_EQ(d.structure().member(0).faulted, 1);
  CHECK_EQ(d.structure().member(1).faulted, 1);
  CHECK_EQ(d.structure().member(0).force, 0.0f);
  CHECK_NEAR(d.structure().member(2).force, 3.0, 1e-5);
  d.structure().setSensor(0, 4.0f);
  d.update(20);
  CHECK_EQ(d.structure().member(0).faulted, 0);
  CHECK_NEAR(d.structure().member(0).force, 4.0, 1e-5);
}

TEST(structure_a_triangle_with_one_load_point_and_one_cell) {
  // The smallest model-mode sculpture: one load point (straight down), one load cell in a
  // rafter. The preset leaves out its sideways load point when there is no room for it.
  Sculpture<3, 3, 1, 1> s;
  CHECK(presets::equilateralTriangle(s.truss(), 0.5f));
  CHECK_EQ(s.truss().loadCount(), 1);
  s.truss().setCapacityAll(20.0f, 10.0f);
  s.addMemberSensor(2);
  CHECK_EQ(s.begin(0), kConfigOk);
  const float down[1] = {10.0f};
  for (uint32_t t = 0; t <= 200; t += 10) {
    s.structure().injectLoads(down);
    s.update(t);
  }
  CHECK(s.structure().member(0).force > 0.0f);  // the tie is pulled
  CHECK(s.structure().member(1).force < 0.0f);  // the rafters are squeezed
  CHECK_NEAR(s.structure().member(1).force, s.structure().member(2).force, 1e-4);
}

TEST(structure_says_so_when_a_preset_does_not_fit) {
  // A six-panel Pratt bridge needs 12 joints, 23 members (cross-braced) and 5 load points.
  Sculpture<12, 23, 3, 3> small;  // someone counted the hangers wrong
  CHECK(!presets::pratt(small.truss(), 6, 1.0f, 1.0f, true));
  CHECK_EQ(small.begin(0), kConfigNoMemory);  // it used to say "no members"

  // The same when a hand-made truss runs out of room part-way.
  Sculpture<3, 2, 1, 1> cramped;
  cramped.truss().addJoint(0, 0);
  cramped.truss().addJoint(1, 0);
  cramped.truss().addJoint(0.5f, 1);
  cramped.truss().addMember(0, 1);
  cramped.truss().addMember(1, 2);
  CHECK_EQ(cramped.truss().addMember(0, 2), kNone);
  cramped.truss().pin(0);
  cramped.truss().roller(1);
  cramped.truss().addVerticalLoad(2);
  CHECK_EQ(cramped.begin(0), kConfigNoMemory);

  // Describing it again from scratch clears the mark.
  Sculpture<3, 3, 2, 2> fine;
  CHECK(!presets::warren(fine.truss(), 4, 1.0f, 1.0f));
  CHECK(presets::equilateralTriangle(fine.truss(), 0.5f));
  CHECK_EQ(fine.begin(0), kConfigOk);
}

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
