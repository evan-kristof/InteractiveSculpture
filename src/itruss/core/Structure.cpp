/**
 * @file Structure.cpp
 * SPDX-License-Identifier: MIT
 */
#include "Structure.h"

#include "Math8.h"

namespace itruss {

namespace {

/// Utilization has to fall this far below a threshold before a member calms down again.
const float kPhaseHysteresis = 0.04f;

/// Loads must exceed quietForce by this factor before the structure counts as touched.
const float kTouchFactor = 1.5f;

/// A collapse stays on show at least this long, even if everybody lets go immediately.
const uint16_t kMinCollapseShowMs = 2500;

/// No new snaps for this long after a heal has finished.
const uint16_t kPostHealHoldOffMs = 600;

/// Quiet threshold used when no member has a finite capacity to scale it from.
const float kFallbackQuietForce = 0.2f;

bool elapsed(uint32_t nowMs, uint32_t sinceMs, uint32_t durationMs) {
  return (uint32_t)(nowMs - sinceMs) >= durationMs;  // wrap-safe
}

/// A force the rest of the code can work with: not NaN, not infinite, not absurd.
bool usable(float value) { return value == value && absf(value) < kNoLimit * 0.5f; }

/// The phase a member's load calls for, given the phase it is in now (for the hysteresis).
/// Kept out of line: inlined into both callers it costs an AVR about 120 bytes of flash.
ITRUSS_NOINLINE uint8_t phaseFor(float u, uint8_t current, const Behavior& behavior) {
  if (u >= behavior.criticalRatio) return kMemberCritical;
  if (u >= behavior.warnRatio) {
    return (current == kMemberCritical && u >= behavior.criticalRatio - kPhaseHysteresis)
               ? (uint8_t)kMemberCritical
               : (uint8_t)kMemberWarning;
  }
  return (current != kMemberOk && u >= behavior.warnRatio - kPhaseHysteresis)
             ? (uint8_t)kMemberWarning
             : (uint8_t)kMemberOk;
}

}  // namespace

Behavior::Behavior()
    : warnRatio(0.70f),
      criticalRatio(0.90f),
      instantSnapRatio(1.30f),
      quietForce(0.0f),
      restTimeoutMs(8000),
      snapDwellMs(150),
      healDelayMs(2500),
      healAnimMs(1500),
      smoothingMs(70),
      directCollapseCount(0),
      snapEnabled(true),
      autoHeal(true) {}

Structure::Structure(const StructureStorage& storage)
    : storage_(storage),
      model_(storage.joints, storage.maxJoints, storage.members, storage.maxMembers,
             storage.loadPoints, storage.maxLoads),
      solver_(storage.solver),
      estimator_(storage.estimator),
      behavior_(),
      targetsHook_(nullptr),
      resolveHook_(nullptr),
      refreshHook_(nullptr),
      lastUpdate_(0),
      stateSince_(0),
      collapsedAt_(0),
      quietSince_(0),
      holdOffSince_(0),
      holdOffMs_(0),
      peakUtilization_(0.0f),
      inputLevel_(0.0f),
      quietForce_(kFallbackQuietForce),
      snapCount_(0),
      memberCount_(0),
      sensorCount_(0),
      brokenCount_(0),
      collapseOrigin_(kNone),
      lastSnapped_(kNone),
      state_(kStateRest),
      error_(kConfigNotStarted),
      direct_(false),
      started_(false),
      injected_(false),
      sensorsDirty_(false),
      estimatorOk_(false),
      holdOff_(false),
      userAlarm_(false),
      sensorAlarm_(false),
      alarm_(false),
      resolvePending_(false),
      quiet_(true),
      hasUpdated_(false) {
  for (uint8_t i = 0; i < 4; ++i) listeners_[i] = nullptr;
  for (uint8_t m = 0; m < storage_.maxMembers; ++m) {
    storage_.members[m].a = kNone;
    storage_.members[m].b = kNone;
    storage_.members[m].rigidity = 1.0f;
    storage_.members[m].tensionCapacity = kNoLimit;
    storage_.members[m].compressionCapacity = kNoLimit;
  }
}

uint8_t Structure::addMemberSensor(uint8_t member) {
  if (sensorCount_ >= storage_.maxSensors) return kNone;
  storage_.sensors[sensorCount_].kind = kSensorMember;
  storage_.sensors[sensorCount_].index = member;
  return sensorCount_++;
}

uint8_t Structure::addLoadSensor(uint8_t loadPoint) {
  if (sensorCount_ >= storage_.maxSensors) return kNone;
  storage_.sensors[sensorCount_].kind = kSensorLoad;
  storage_.sensors[sensorCount_].index = loadPoint;
  return sensorCount_++;
}

bool Structure::addListener(EventListener* listener) {
  for (uint8_t i = 0; i < 4; ++i) {
    if (listeners_[i] == listener) return true;
    if (listeners_[i] == nullptr) {
      listeners_[i] = listener;
      return true;
    }
  }
  return false;
}

void Structure::raise(uint8_t type, uint8_t index, uint8_t value, uint32_t nowMs) {
  emit(type, index, value, nowMs);
}

void Structure::emit(uint8_t type, uint8_t index, uint8_t value, uint32_t nowMs) {
  Event event;
  event.type = type;
  event.index = index;
  event.value = value;
  for (uint8_t i = 0; i < 4; ++i) {
    if (listeners_[i] != nullptr) listeners_[i]->onEvent(event, nowMs);
  }
}

void Structure::enterState(uint8_t state, uint32_t nowMs) {
  if (state_ == kStateHealing && state != kStateHealing) {
    // However a heal ends - by running its course or by a sensor fault cutting in - no
    // member may be left half-welded: nothing else would ever take it out of that phase,
    // and a member in it neither warns nor snaps.
    // A welded member that is already under load goes straight to the phase its load calls
    // for, so that a warning pulse does not skip a frame.
    for (uint8_t m = 0; m < memberCount_; ++m) {
      MemberState& s = storage_.memberStates[m];
      if (s.phase == kMemberHealing) {
        s.phase = phaseFor(s.utilization, kMemberOk, behavior_);
        s.phaseSince = nowMs;
      }
    }
  }
  state_ = state;
  stateSince_ = nowMs;
}

float Structure::capacity(uint8_t member, bool tension) const {
  if (member >= memberCount_) return kNoLimit;
  return tension ? storage_.members[member].tensionCapacity
                 : storage_.members[member].compressionCapacity;
}

float Structure::autoQuietForce() const {
  float smallest = kNoLimit;
  for (uint8_t m = 0; m < memberCount_; ++m) {
    const float t = storage_.members[m].tensionCapacity;
    const float c = storage_.members[m].compressionCapacity;
    if (t < smallest) smallest = t;
    if (c < smallest) smallest = c;
  }
  return smallest < kNoLimit * 0.5f ? smallest * 0.04f : kFallbackQuietForce;
}

void Structure::assignPlaces() {
  // Horizontal position of each member (0..255) lets effects travel along the sculpture.
  float minX = 0.0f;
  float span = 0.0f;
  if (!direct_ && model_.jointCount() > 0) {
    float maxX = minX = model_.joint(0).x;
    for (uint8_t j = 1; j < model_.jointCount(); ++j) {
      const float x = model_.joint(j).x;
      if (x < minX) minX = x;
      if (x > maxX) maxX = x;
    }
    span = maxX - minX;
  }
  for (uint8_t m = 0; m < memberCount_; ++m) {
    uint8_t place = 128;
    if (span > 0.0f) {
      const Member& member = model_.member(m);
      const float mid = 0.5f * (model_.joint(member.a).x + model_.joint(member.b).x);
      place = unitToU8((mid - minX) / span);
    } else if (memberCount_ > 1) {
      place = (uint8_t)(((uint16_t)m * 255u) / (uint16_t)(memberCount_ - 1u));
    }
    storage_.memberStates[m].place = place;
  }
}

void Structure::resetRuntime(uint32_t nowMs) {
  for (uint8_t i = 0; i < (uint8_t)((storage_.maxSensors + 7u) / 8u); ++i) {
    storage_.sensorInvalidBits[i] = 0;
  }
  for (uint8_t i = 0; i < (uint8_t)((storage_.maxMembers + 7u) / 8u); ++i) {
    storage_.brokenBits[i] = 0;
  }
  for (uint8_t i = 0; i < sensorCount_; ++i) storage_.sensorValues[i] = 0.0f;
  for (uint8_t m = 0; m < memberCount_; ++m) {
    MemberState& s = storage_.memberStates[m];
    s.force = 0.0f;
    s.utilization = 0.0f;
    s.phaseSince = nowMs;
    s.overMs = 0;
    s.phase = kMemberOk;
    s.failure = kFailRupture;
    s.breakAt = 128;
    s.faulted = 0;
    storage_.memberTargets[m] = 0.0f;
  }
  assignPlaces();

  brokenCount_ = 0;
  snapCount_ = 0;
  collapseOrigin_ = kNone;
  collapsedAt_ = nowMs;
  lastSnapped_ = kNone;
  resolvePending_ = false;
  sensorsDirty_ = false;
  injected_ = false;
  alarm_ = false;
  quiet_ = true;
  quietSince_ = nowMs;
  holdOff_ = false;
  hasUpdated_ = false;
  peakUtilization_ = 0.0f;
  inputLevel_ = 0.0f;
  quietForce_ = behavior_.quietForce > 0.0f ? behavior_.quietForce : autoQuietForce();

  enterState(kStateRest, nowMs);
  started_ = true;
  error_ = kConfigOk;
  emit(kEventBoot, 0, 0, nowMs);
}

ConfigError Structure::begin(uint32_t nowMs) {
  direct_ = false;
  started_ = false;
  estimatorOk_ = false;
  memberCount_ = model_.memberCount();
  // A joint, member or load point that did not fit is a sizing mistake, whatever is left.
  if (model_.overflowed()) return (ConfigError)(error_ = kConfigNoMemory);
  if (memberCount_ == 0) return (ConfigError)(error_ = kConfigEmpty);

  for (uint8_t i = 0; i < sensorCount_; ++i) {
    const SensorDef& def = storage_.sensors[i];
    const uint8_t limit = def.kind == kSensorLoad ? model_.loadCount() : memberCount_;
    if (def.index >= limit) return (ConfigError)(error_ = kConfigBadSensor);
  }

  // Fewer than three restraints can never hold a planar structure still.
  if (model_.restraintCount() < 3) return (ConfigError)(error_ = kConfigUnstable);

  const SolveStatus solved = solver_.solve(model_, nullptr);
  if (solved == kSolveNoWorkspace) return (ConfigError)(error_ = kConfigNoMemory);
  if (solved == kSolveEmpty) return (ConfigError)(error_ = kConfigEmpty);
  if (solved != kSolveOk) return (ConfigError)(error_ = kConfigUnstable);

  if (sensorCount_ > 0) {
    const EstimatorStatus built = estimator_.build(solver_, storage_.sensors, sensorCount_, nullptr);
    if (built == kEstimatorNoWorkspace) return (ConfigError)(error_ = kConfigNoMemory);
    if (built != kEstimatorOk) return (ConfigError)(error_ = kConfigUnobservable);
    estimatorOk_ = true;
  }

  // Everything that needs the solver is reached through these pointers. A sketch that only
  // ever calls beginDirect() never takes their address, so the linker can drop the solver.
  targetsHook_ = &Structure::modelTargets;
  resolveHook_ = &Structure::modelResolve;
  refreshHook_ = &Structure::modelRefresh;

  for (uint8_t k = 0; k < model_.loadCount(); ++k) storage_.loads[k] = 0.0f;
  resetRuntime(nowMs);
  return kConfigOk;
}

ConfigError Structure::beginDirect(uint8_t memberCount, uint32_t nowMs) {
  started_ = false;
  estimatorOk_ = false;
  if (memberCount == 0) return (ConfigError)(error_ = kConfigEmpty);
  if (memberCount > storage_.maxMembers || memberCount > storage_.maxSensors) {
    return (ConfigError)(error_ = kConfigNoMemory);
  }
  direct_ = true;
  targetsHook_ = nullptr;
  resolveHook_ = nullptr;
  refreshHook_ = nullptr;
  memberCount_ = memberCount;
  sensorCount_ = memberCount;
  for (uint8_t m = 0; m < memberCount_; ++m) {
    storage_.sensors[m].kind = kSensorMember;
    storage_.sensors[m].index = m;
  }
  resetRuntime(nowMs);
  return kConfigOk;
}

bool Structure::setDirectCapacity(uint8_t member, float tension, float compression) {
  if (member >= storage_.maxMembers) return false;
  if (!(tension > 0.0f) || !(compression > 0.0f)) return false;
  storage_.members[member].tensionCapacity = tension;
  storage_.members[member].compressionCapacity = compression;
  capacitiesChanged();
  return true;
}

void Structure::capacitiesChanged() {
  if (started_ && !(behavior_.quietForce > 0.0f)) quietForce_ = autoQuietForce();
}

void Structure::setSensor(uint8_t sensor, float force, bool valid) {
  if (sensor >= sensorCount_) return;
  if (!usable(force)) valid = false;  // one NaN must not get into the smoothed forces
  storage_.sensorValues[sensor] = valid ? force : 0.0f;
  const bool wasValid = !bitsetTest(storage_.sensorInvalidBits, sensor);
  if (wasValid == valid) return;
  bitsetAssign(storage_.sensorInvalidBits, sensor, !valid);
  sensorsDirty_ = true;
  if (direct_) storage_.memberStates[sensor].faulted = valid ? 0 : 1;
  emit(valid ? kEventSensorBack : kEventSensorLost, sensor, 0, lastUpdate_);
}

void Structure::injectLoads(const float* loads) {
  if (direct_) return;
  for (uint8_t k = 0; k < model_.loadCount(); ++k) {
    storage_.loads[k] = usable(loads[k]) ? loads[k] : 0.0f;
  }
  injected_ = true;
}

void Structure::injectMemberForces(const float* forces) {
  if (!direct_) return;
  for (uint8_t m = 0; m < memberCount_; ++m) {
    storage_.memberTargets[m] = usable(forces[m]) ? forces[m] : 0.0f;
  }
  injected_ = true;
}

bool Structure::modelResolve(Structure& self) {
  self.solver_.solve(self.model_, self.storage_.brokenBits);
  return self.solver_.ok();
}

void Structure::modelRefresh(Structure& self, uint32_t nowMs) {
  if (self.sensorCount_ == 0) return;

  // The estimator describes the real, undamaged sculpture, so it needs the intact influence
  // matrix; afterwards the solver goes back to the (possibly damaged) virtual structure.
  self.solver_.solve(self.model_, nullptr);
  const bool ok = self.estimator_.build(self.solver_, self.storage_.sensors, self.sensorCount_,
                                        self.storage_.sensorInvalidBits) == kEstimatorOk;
  if (self.brokenCount_ > 0) modelResolve(self);

  if (ok == self.estimatorOk_) return;
  self.estimatorOk_ = ok;
  if (!ok) {
    self.enterState(kStateFault, nowMs);
    self.emit(kEventFault, 0, 0, nowMs);
  } else if (self.state_ == kStateFault) {
    // Back to where the fault cut in. Members that were broken are still broken: a wreck
    // goes back on show as a wreck (and heals from there once people let go), a damaged
    // but standing structure carries on, and only a whole one goes to rest.
    uint8_t next = kStateRest;
    if (self.brokenCount_ > 0) next = self.solver_.ok() ? kStateActive : kStateCollapsed;
    self.enterState(next, nowMs);
    self.quiet_ = true;
    self.quietSince_ = nowMs;
    self.emit(kEventFaultCleared, 0, 0, nowMs);
  }
}

float Structure::modelTargets(Structure& self) {
  const uint8_t loadCount = self.model_.loadCount();
  float* loads = self.storage_.loads;
  if (!self.injected_) {
    if (self.estimatorOk_) {
      self.estimator_.estimateLoads(self.storage_.sensorValues, loads);
    } else {
      for (uint8_t k = 0; k < loadCount; ++k) loads[k] = 0.0f;
    }
  }
  float level = 0.0f;
  for (uint8_t k = 0; k < loadCount; ++k) {
    const float magnitude = absf(loads[k]);
    if (magnitude > level) level = magnitude;
  }
  if (self.state_ == kStateCollapsed || self.state_ == kStateFault) {
    for (uint8_t m = 0; m < self.memberCount_; ++m) self.storage_.memberTargets[m] = 0.0f;
  } else {
    self.solver_.memberForces(loads, self.storage_.memberTargets);
  }
  return level;
}

void Structure::computeTargets() {
  if (targetsHook_ != nullptr) {
    inputLevel_ = targetsHook_(*this);
    return;
  }
  // Direct mode: every member shows its own sensor.
  float level = 0.0f;
  for (uint8_t m = 0; m < memberCount_; ++m) {
    if (!injected_) {
      storage_.memberTargets[m] =
          bitsetTest(storage_.sensorInvalidBits, m) ? 0.0f : storage_.sensorValues[m];
    }
    const float magnitude = absf(storage_.memberTargets[m]);
    if (magnitude > level) level = magnitude;
    if (state_ == kStateCollapsed) storage_.memberTargets[m] = 0.0f;
  }
  inputLevel_ = level;
}

void Structure::doSnap(uint8_t m, uint8_t failure, uint32_t nowMs) {
  MemberState& s = storage_.memberStates[m];
  s.phase = kMemberSnapped;
  s.phaseSince = nowMs;
  s.failure = failure;
  s.overMs = 0;
  s.utilization = 0.0f;
  // A buckle shows at mid-length; a tension rupture can be anywhere in the middle half.
  const uint8_t jitter = hash8(m, snapCount_);
  s.breakAt = failure == kFailBuckle ? (uint8_t)(112u + (jitter >> 3)) : (uint8_t)(64u + (jitter >> 1));

  bitsetAssign(storage_.brokenBits, m, true);
  ++brokenCount_;
  ++snapCount_;
  lastSnapped_ = m;
  resolvePending_ = true;
  emit(kEventSnap, m, failure, nowMs);
}

bool Structure::snapMember(uint8_t member, uint8_t failure, uint32_t nowMs) {
  if (!started_ || member >= memberCount_) return false;
  if (state_ == kStateCollapsed || state_ == kStateHealing || state_ == kStateFault) return false;
  if (storage_.memberStates[member].phase == kMemberSnapped) return false;
  doSnap(member, failure == kFailBuckle ? kFailBuckle : kFailRupture, nowMs);
  return true;
}

void Structure::startHeal(uint32_t nowMs) {
  const bool wasCollapsed = state_ == kStateCollapsed;
  for (uint8_t m = 0; m < memberCount_; ++m) {
    MemberState& s = storage_.memberStates[m];
    if (wasCollapsed || s.phase == kMemberSnapped) {
      s.phase = kMemberHealing;
      s.phaseSince = nowMs;
      s.overMs = 0;
    }
  }
  for (uint8_t i = 0; i < (uint8_t)((storage_.maxMembers + 7u) / 8u); ++i) {
    storage_.brokenBits[i] = 0;
  }
  brokenCount_ = 0;
  resolvePending_ = false;
  if (resolveHook_ != nullptr) resolveHook_(*this);
  // No snapping while the weld is still glowing, and for a moment after. Kept as a flag
  // and a duration: an absolute "until" time would misfire once the clock has run 2^31 ms
  // past it.
  holdOff_ = true;
  holdOffSince_ = nowMs;
  holdOffMs_ = (uint32_t)behavior_.healAnimMs + kPostHealHoldOffMs;
  enterState(kStateHealing, nowMs);
  emit(kEventHealStart, 0, wasCollapsed ? 1 : 0, nowMs);
}

/// Mend without the show: used while a sensor fault has the stage.
void Structure::mend(uint32_t nowMs) {
  for (uint8_t m = 0; m < memberCount_; ++m) {
    MemberState& s = storage_.memberStates[m];
    if (s.phase == kMemberSnapped || s.phase == kMemberHealing) {
      s.phase = kMemberOk;
      s.phaseSince = nowMs;
      s.overMs = 0;
    }
  }
  for (uint8_t i = 0; i < (uint8_t)((storage_.maxMembers + 7u) / 8u); ++i) {
    storage_.brokenBits[i] = 0;
  }
  brokenCount_ = 0;
  resolvePending_ = false;
  if (resolveHook_ != nullptr) resolveHook_(*this);
}

void Structure::heal(uint32_t nowMs) {
  if (!started_) return;
  if (brokenCount_ == 0 && state_ != kStateCollapsed) return;
  if (state_ == kStateFault) {
    mend(nowMs);  // whole again, but still blind: the fault stays on show
    return;
  }
  startHeal(nowMs);
}

void Structure::stepMember(uint8_t m, uint16_t dtMs, float alpha, uint32_t nowMs) {
  MemberState& s = storage_.memberStates[m];

  // First-order smoothing bridges the gap between 10 Hz load cells and 50 Hz light frames.
  // The filter feeds on its own output, so a value that is not a number would never leave it.
  float target = storage_.memberTargets[m];
  if (!usable(target)) target = 0.0f;
  if (!usable(s.force)) s.force = target;
  s.force += (target - s.force) * alpha;

  if (s.phase == kMemberSnapped) {
    s.utilization = 0.0f;
    return;
  }

  const float cap = s.force >= 0.0f ? storage_.members[m].tensionCapacity
                                    : storage_.members[m].compressionCapacity;
  const float u = cap < kNoLimit * 0.5f ? absf(s.force) / cap : 0.0f;
  s.utilization = u;
  if (u > peakUtilization_) peakUtilization_ = u;

  if (s.phase == kMemberHealing) return;

  const uint8_t phase = phaseFor(u, s.phase, behavior_);
  if (phase != s.phase) {
    const bool startedComplaining = s.phase == kMemberOk;
    s.phase = phase;
    s.phaseSince = nowMs;
    if (startedComplaining) emit(kEventWarning, m, 0, nowMs);
  }

  // Not while healing or collapsed, nor during a sensor fault: the loads are unknown then.
  const bool canSnap = behavior_.snapEnabled && state_ != kStateHealing &&
                       state_ != kStateCollapsed && state_ != kStateFault && !holdOff_;
  if (!canSnap) {
    s.overMs = 0;
    return;
  }
  if (u >= 1.0f) {
    const uint32_t over = (uint32_t)s.overMs + dtMs;
    s.overMs = over > (uint32_t)60000 ? (uint16_t)60000u : (uint16_t)over;
    if (s.overMs >= behavior_.snapDwellMs || u >= behavior_.instantSnapRatio) {
      doSnap(m, s.force < 0.0f ? kFailBuckle : kFailRupture, nowMs);
    }
  } else if (s.overMs > 0) {
    s.overMs = s.overMs > dtMs ? (uint16_t)(s.overMs - dtMs) : (uint16_t)0;
  }
}

void Structure::update(uint32_t nowMs) {
  if (!started_) return;

  uint16_t dtMs = 0;
  if (hasUpdated_) {
    const uint32_t delta = nowMs - lastUpdate_;
    dtMs = delta > (uint32_t)250 ? (uint16_t)250u : (uint16_t)delta;
  }
  hasUpdated_ = true;
  lastUpdate_ = nowMs;

  if (sensorsDirty_) {
    sensorsDirty_ = false;
    if (refreshHook_ != nullptr) refreshHook_(*this, nowMs);
  }
  computeTargets();

  const bool alarmWanted = userAlarm_ || sensorAlarm_;
  if (alarmWanted != alarm_) {
    alarm_ = alarmWanted;
    emit(alarm_ ? kEventAlarm : kEventAlarmCleared, 0, 0, nowMs);
  }

  const bool quietNow = inputLevel_ < quietForce_;
  if (!quietNow) {
    quiet_ = false;
  } else if (!quiet_) {
    quiet_ = true;
    quietSince_ = nowMs;
  }

  if (holdOff_ && elapsed(nowMs, holdOffSince_, holdOffMs_)) holdOff_ = false;

  const float alpha =
      behavior_.smoothingMs == 0 ? 1.0f : (float)dtMs / (float)(behavior_.smoothingMs + dtMs);
  peakUtilization_ = 0.0f;
  for (uint8_t m = 0; m < memberCount_; ++m) stepMember(m, dtMs, alpha, nowMs);

  if (resolvePending_) {
    resolvePending_ = false;
    bool collapsed;
    if (resolveHook_ != nullptr) {
      collapsed = !resolveHook_(*this);  // re-solve without the broken members
    } else {
      collapsed = behavior_.directCollapseCount > 0 && brokenCount_ >= behavior_.directCollapseCount;
    }
    // During a sensor fault the fault stays on show: when it clears, modelRefresh() finds the
    // wreck and goes to Collapsed from there.
    if (collapsed && state_ != kStateCollapsed && state_ != kStateFault) {
      collapseOrigin_ = lastSnapped_;
      collapsedAt_ = nowMs;
      enterState(kStateCollapsed, nowMs);
      emit(kEventCollapse, lastSnapped_, 0, nowMs);
    }
  }

  const bool touched = inputLevel_ > quietForce_ * kTouchFactor;
  switch (state_) {
    case kStateRest:
      if (touched) {
        enterState(kStateActive, nowMs);
        emit(kEventTouch, 0, 0, nowMs);
      } else if (brokenCount_ > 0) {
        // A member broken by hand (snapMember(), the console's "break") while nobody is
        // pushing: wake up without the chime, so that it gets its heal like any other.
        enterState(kStateActive, nowMs);
      }
      break;

    case kStateActive:
      if (brokenCount_ > 0) {
        // Quiet for long enough, and the last break has had its show: a member broken by
        // hand on a sculpture that was already quiet would otherwise be welded at once.
        if (behavior_.autoHeal && quiet_ && elapsed(nowMs, quietSince_, behavior_.healDelayMs) &&
            elapsed(nowMs, storage_.memberStates[lastSnapped_].phaseSince, behavior_.healDelayMs)) {
          startHeal(nowMs);
        }
      } else if (quiet_ && elapsed(nowMs, quietSince_, behavior_.restTimeoutMs)) {
        enterState(kStateRest, nowMs);
        emit(kEventRest, 0, 0, nowMs);
      }
      break;

    case kStateCollapsed:
      if (behavior_.autoHeal && quiet_ && elapsed(nowMs, quietSince_, behavior_.healDelayMs) &&
          elapsed(nowMs, stateSince_, kMinCollapseShowMs)) {
        startHeal(nowMs);
      }
      break;

    case kStateHealing:
      if (elapsed(nowMs, stateSince_, behavior_.healAnimMs)) {
        enterState(touched ? kStateActive : kStateRest, nowMs);  // takes the members out of Healing
        emit(kEventHealed, 0, 0, nowMs);
      }
      break;

    default:
      break;  // kStateFault is left by modelRefresh() once the sensors are back
  }
}

bool Structure::displacements(float* outXY) const {
  if (direct_ || !started_) return false;
  return solver_.displacements(storage_.loads, outXY);
}

}  // namespace itruss
