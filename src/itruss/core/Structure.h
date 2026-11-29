/**
 * @file Structure.h
 * @brief The virtual structure: sensors in, member forces and failure state out.
 *
 * Structure is the brain of the sculpture. Every update it
 *
 *   1. turns sensor readings into applied loads (ForceEstimator),
 *   2. turns loads into a force in every member (TrussSolver),
 *   3. compares each force with that member's virtual capacity, and
 *   4. runs the failure state machine: warning -> critical -> SNAP -> the load
 *      redistributes over what is left -> possibly more snaps -> collapse ->
 *      self-heal once everybody has let go.
 *
 * Nothing physical ever breaks. The capacities are deliberately far below
 * what the hardware can take; "failure" is a state that the light and sound
 * engines render. See docs/THEORY.md.
 *
 * Two modes:
 *   - Model mode  (begin):       geometry + a few sensors, forces are solved.
 *   - Direct mode (beginDirect): no geometry, member i simply shows sensor i.
 *     This is what the 2020/2021 sketches did.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_STRUCTURE_H
#define ITRUSS_CORE_STRUCTURE_H

#include "ForceEstimator.h"
#include "Platform.h"
#include "TrussModel.h"
#include "TrussSolver.h"

namespace itruss {

enum MemberPhase {
  kMemberOk = 0,
  kMemberWarning = 1,   ///< above Behavior::warnRatio
  kMemberCritical = 2,  ///< above Behavior::criticalRatio
  kMemberSnapped = 3,   ///< virtually failed, carries nothing
  kMemberHealing = 4,   ///< being "welded" back together
};

enum FailureMode {
  kFailRupture = 0,  ///< exceeded its tension capacity
  kFailBuckle = 1,   ///< exceeded its compression capacity
};

struct MemberState {
  float force;          ///< smoothed axial force, positive = tension
  float utilization;    ///< |force| / capacity, 1.0 = at the limit
  uint32_t phaseSince;  ///< time (ms) the phase last changed
  uint16_t overMs;      ///< how long the member has been above its limit
  uint8_t phase;        ///< MemberPhase
  uint8_t failure;      ///< FailureMode of the most recent snap
  uint8_t breakAt;      ///< where it broke along its length, 0..255
  uint8_t place;        ///< horizontal position of the member in the structure, 0..255
  uint8_t faulted;      ///< direct mode: this member's sensor is not delivering data
};

enum StructureState {
  kStateRest = 0,       ///< nobody is touching it (the light engine plays its attract mode)
  kStateActive = 1,     ///< under load
  kStateCollapsed = 2,  ///< too many members gone: the structure is a mechanism
  kStateHealing = 3,    ///< coming back
  kStateFault = 4,      ///< sensors cannot determine the loads (wiring / hardware problem)
};

enum EventType {
  kEventBoot = 0,
  kEventTouch,          ///< load appeared after a rest
  kEventRest,           ///< went back to rest
  kEventWarning,        ///< index = member
  kEventSnap,           ///< index = member, value = FailureMode
  kEventCollapse,       ///< index = the member whose failure brought it down
  kEventHealStart,
  kEventHealed,
  kEventFault,          ///< the remaining sensors can no longer determine the loads
  kEventFaultCleared,
  kEventSensorLost,     ///< index = sensor that stopped delivering data
  kEventSensorBack,     ///< index = sensor that recovered
  kEventAlarm,          ///< a load cell is near its real rating, or setAlarm(true) was called
  kEventAlarmCleared,
  kEventTare,           ///< sensors were zeroed (raised by the sensor layer)
  kEventCalibrated,     ///< index = sensor
};

struct Event {
  uint8_t type;   ///< EventType
  uint8_t index;
  uint8_t value;
};

class EventListener {
 public:
  virtual void onEvent(const Event& event, uint32_t nowMs) = 0;

 protected:
  ~EventListener() {}
};

/** Tunable behaviour. Every field has a sensible default. */
struct Behavior {
  float warnRatio;          ///< utilization where a member starts to complain (0.70)
  float criticalRatio;      ///< utilization where it looks about to go (0.90)
  float instantSnapRatio;   ///< beyond this it snaps without waiting (1.30)
  float quietForce;         ///< loads below this count as "hands off"; 0 = pick automatically
  uint32_t restTimeoutMs;   ///< quiet time before returning to rest (8000)
  uint16_t snapDwellMs;     ///< time above the limit before a snap; filters out knocks (150)
  uint16_t healDelayMs;     ///< quiet time before a broken structure heals itself (2500)
  uint16_t healAnimMs;      ///< duration of the heal phase (1500)
  uint16_t smoothingMs;     ///< time constant of the displayed force (70)
  uint8_t directCollapseCount;  ///< direct mode: collapse after this many snaps; 0 = never
  bool snapEnabled;         ///< false = no member snaps under load (snapMember() still works)
  bool autoHeal;            ///< false = stays broken until heal() is called
  Behavior();
};

enum ConfigError {
  kConfigOk = 0,
  kConfigNotStarted,
  kConfigEmpty,         ///< nothing to solve: no members, or no joint is free to move
  kConfigUnstable,      ///< the truss as described is a mechanism: check supports and bracing
  kConfigUnobservable,  ///< the sensors cannot resolve the load points: add or move sensors
  kConfigNoMemory,      ///< storage too small for this truss: raise the Sculpture<> sizes
                        ///< (the solver itself stops at 120 joints)
  kConfigBadSensor,     ///< a sensor names a member or load point that does not exist
};

/** Memory handed to a Structure. Sculpture<> fills this in for you. */
struct StructureStorage {
  Joint* joints;
  Member* members;
  LoadPoint* loadPoints;
  SensorDef* sensors;
  MemberState* memberStates;   ///< maxMembers
  float* memberTargets;        ///< maxMembers
  float* loads;                ///< maxLoads
  float* sensorValues;         ///< maxSensors
  uint8_t* brokenBits;         ///< (maxMembers + 7) / 8
  uint8_t* sensorInvalidBits;  ///< (maxSensors + 7) / 8
  uint8_t maxJoints;
  uint8_t maxMembers;
  uint8_t maxLoads;
  uint8_t maxSensors;
  SolverStorage solver;
  EstimatorStorage estimator;
};

class Structure {
 public:
  explicit Structure(const StructureStorage& storage);

  // ---- configuration (before begin) --------------------------------------------------
  TrussModel& truss() { return model_; }
  const TrussModel& truss() const { return model_; }
  Behavior& behavior() { return behavior_; }
  const Behavior& behavior() const { return behavior_; }

  /** A load cell built into a member. @return sensor index or kNone. */
  uint8_t addMemberSensor(uint8_t member);
  /** A load cell at a load point (push pad, hanger). @return sensor index or kNone. */
  uint8_t addLoadSensor(uint8_t loadPoint);
  /** Forget all sensors (when describing a different sculpture with the same object). */
  void clearSensors() { sensorCount_ = 0; }

  /** Model mode: solve the truss described through truss() and build the estimator. */
  ConfigError begin(uint32_t nowMs = 0);

  /**
   * Direct mode: no geometry. Member i shows sensor i.
   * Capacities are set with setDirectCapacity().
   */
  ConfigError beginDirect(uint8_t memberCount, uint32_t nowMs = 0);
  bool setDirectCapacity(uint8_t member, float tension, float compression);
  /**
   * Tell the structure that member capacities were changed through truss() after begin().
   * The automatic "hands off" threshold (Behavior::quietForce = 0) is derived from the
   * weakest member and is worked out again here. setDirectCapacity() does this itself.
   */
  void capacitiesChanged();

  ConfigError error() const { return (ConfigError)error_; }
  bool directMode() const { return direct_; }

  /** Register a listener for snap / collapse / heal / ... events (up to 4). */
  bool addListener(EventListener* listener);
  /** Raise an event from outside (the sensor layer reports tare and calibration this way). */
  void raise(uint8_t type, uint8_t index, uint8_t value, uint32_t nowMs);

  // ---- inputs -----------------------------------------------------------------------
  /**
   * Latest reading of a sensor in force units. valid = false marks it as faulted.
   * A change of validity raises kEventSensorLost / kEventSensorBack at once, stamped with
   * the time of the last update().
   */
  void setSensor(uint8_t sensor, float force, bool valid = true);
  /**
   * Hardware protection. While an alarm is set, the light and sound engines drop everything
   * and tell people to back off. There are two inputs and either one raises it:
   * setSensorAlarm() belongs to the sensor layer (Sculpture<> sets it on every pass while a
   * load cell is near its real, physical rating); setAlarm() is the sketch's own, for a
   * limit switch, a tilt sensor, a supervisor's button.
   */
  void setAlarm(bool active) { userAlarm_ = active; }
  void setSensorAlarm(bool active) { sensorAlarm_ = active; }
  bool alarm() const { return alarm_; }
  /**
   * Override the sensors with known loads (demo mode, simulator, tests). A value that is
   * not a finite number is taken as zero, as is a sensor reading of that kind in
   * setSensor() (which also marks that sensor as faulted).
   */
  void injectLoads(const float* loads);
  /** Direct-mode equivalent of injectLoads(). */
  void injectMemberForces(const float* forces);
  void clearInjection() { injected_ = false; }
  bool injected() const { return injected_; }

  // ---- the heartbeat ----------------------------------------------------------------
  void update(uint32_t nowMs);

  // ---- outputs ----------------------------------------------------------------------
  StructureState state() const { return (StructureState)state_; }
  uint32_t stateSince() const { return stateSince_; }
  uint8_t memberCount() const { return memberCount_; }
  uint8_t sensorCount() const { return sensorCount_; }
  uint8_t loadCount() const { return direct_ ? 0 : model_.loadCount(); }
  const MemberState& member(uint8_t m) const { return storage_.memberStates[m]; }
  const SensorDef& sensor(uint8_t i) const { return storage_.sensors[i]; }
  float sensorValue(uint8_t i) const { return storage_.sensorValues[i]; }
  bool sensorValid(uint8_t i) const { return !bitsetTest(storage_.sensorInvalidBits, i); }
  float load(uint8_t k) const { return storage_.loads[k]; }
  const float* loads() const { return storage_.loads; }
  bool broken(uint8_t m) const { return bitsetTest(storage_.brokenBits, m); }
  uint8_t brokenCount() const { return brokenCount_; }
  /** Highest utilization among the members that are still intact. */
  float peakUtilization() const { return peakUtilization_; }
  /** Largest load (model mode) or sensor reading (direct mode) right now. */
  float inputLevel() const { return inputLevel_; }
  float quietForce() const { return quietForce_; }
  uint8_t collapseOrigin() const { return collapseOrigin_; }
  /**
   * When the structure collapsed. Unlike stateSince(), not moved when a sensor fault comes
   * and goes over the wreck: the collapse is not shown twice.
   */
  uint32_t collapseSince() const { return collapsedAt_; }
  uint16_t snapCount() const { return snapCount_; }
  float capacity(uint8_t member, bool tension) const;

  /** Displacement of every joint (x0, y0, x1, ...) under the current loads; model mode only. */
  bool displacements(float* outXY) const;
  const TrussSolver& solver() const { return solver_; }

  // ---- commands ---------------------------------------------------------------------
  /**
   * Mend everything now. During a sensor fault the members are mended without the show,
   * and the structure stays in kStateFault until the sensors are back.
   */
  void heal(uint32_t nowMs);
  /**
   * Break a member on purpose (console command, demos, tests).
   * @return false if it cannot be broken now: no such member, already broken, or the
   *         structure is collapsed, healing or in a sensor fault.
   */
  bool snapMember(uint8_t member, uint8_t failure, uint32_t nowMs);

 private:
  void emit(uint8_t type, uint8_t index, uint8_t value, uint32_t nowMs);
  void enterState(uint8_t state, uint32_t nowMs);
  void computeTargets();
  // Model-mode work, reached only through the hooks below (see begin()).
  static float modelTargets(Structure& self);
  static bool modelResolve(Structure& self);
  static void modelRefresh(Structure& self, uint32_t nowMs);
  void stepMember(uint8_t m, uint16_t dtMs, float alpha, uint32_t nowMs);
  void resetRuntime(uint32_t nowMs);
  void doSnap(uint8_t m, uint8_t failure, uint32_t nowMs);
  void startHeal(uint32_t nowMs);
  void mend(uint32_t nowMs);
  void assignPlaces();
  float autoQuietForce() const;

  StructureStorage storage_;
  TrussModel model_;
  TrussSolver solver_;
  ForceEstimator estimator_;
  Behavior behavior_;
  float (*targetsHook_)(Structure&);
  bool (*resolveHook_)(Structure&);
  void (*refreshHook_)(Structure&, uint32_t);
  EventListener* listeners_[4];

  uint32_t lastUpdate_;
  uint32_t stateSince_;
  uint32_t collapsedAt_;
  uint32_t quietSince_;
  uint32_t holdOffSince_;
  uint32_t holdOffMs_;
  float peakUtilization_;
  float inputLevel_;
  float quietForce_;
  uint16_t snapCount_;
  uint8_t memberCount_;
  uint8_t sensorCount_;
  uint8_t brokenCount_;
  uint8_t collapseOrigin_;
  uint8_t lastSnapped_;
  uint8_t state_;
  uint8_t error_;
  bool direct_;
  bool started_;
  bool injected_;
  bool sensorsDirty_;
  bool estimatorOk_;
  bool holdOff_;
  bool userAlarm_;
  bool sensorAlarm_;
  bool alarm_;
  bool resolvePending_;
  bool quiet_;
  bool hasUpdated_;
};

}  // namespace itruss

#endif  // ITRUSS_CORE_STRUCTURE_H
