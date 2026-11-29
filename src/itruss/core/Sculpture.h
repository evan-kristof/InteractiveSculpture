/**
 * @file Sculpture.h
 * @brief The whole installation in one object: structure + lights + sound + sensors.
 *
 * Sculpture<> only adds storage and wiring; the logic lives in Structure,
 * LightEngine and SoundEngine. The template arguments are upper bounds, and
 * every byte is allocated statically, so what the compiler reports as "global
 * variables" is what the sculpture will ever use.
 *
 * @code
 *   itruss::Sculpture<3, 3, 2, 3> sculpture;   // joints, members, load points, sensors
 *
 *   void setup() {
 *     itruss::presets::equilateralTriangle(sculpture.truss(), 0.5f);
 *     sculpture.truss().setCapacityAll(20.0f, 12.0f);
 *     sculpture.addMemberSensor(1);
 *     sculpture.addMemberSensor(2);
 *     sculpture.attachSensors(&cells);
 *     sculpture.attachPixels(&pixels);
 *     sculpture.attachAudio(&buzzer);
 *     sculpture.lights().mapEvenly(3, 12);
 *     sculpture.begin(millis());
 *   }
 *
 *   void loop() { sculpture.update(millis()); }
 * @endcode
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_SCULPTURE_H
#define ITRUSS_CORE_SCULPTURE_H

#include "LightEngine.h"
#include "Platform.h"
#include "SensorArray.h"
#include "SoundEngine.h"
#include "Structure.h"

namespace itruss {

/**
 * @tparam Joints        joints in the truss (use 2 for direct mode)
 * @tparam Members       members
 * @tparam Loads          load points
 * @tparam Sensors        load cells
 * @tparam Displacements also keep joint displacements (the simulator draws them;
 *                            a sculpture has no use for them)
 */
template <uint8_t Joints, uint8_t Members, uint8_t Loads, uint8_t Sensors,
          bool Displacements = false>
class Sculpture {
  // A stable planar truss needs at least three restraints, so at most 2J - 3 DOFs are free.
  enum {
    kDofs = 2 * Joints,
    kFreeDofs = Joints >= 2 ? 2 * Joints - 3 : 1,
    kFactorSize = kFreeDofs * (kFreeDofs + 1) / 2,
    kLoads = Loads > 0 ? Loads : 1,
    kSensors = Sensors > 0 ? Sensors : 1,
    kMemberInfluence = Members * kLoads,
    kJointInfluence = Displacements ? kDofs * kLoads : 1,
    kGain = kLoads * kSensors,
    kEstimatorWork = kLoads * (kLoads + 1) / 2 + kLoads,
  };

 public:
  Sculpture()
      : structure_(storage()),
        lights_(segments_, flowPhase_, Members),
        sound_(),
        sensors_(nullptr),
        lastTick_(0),
        tickMs_(10),
        ticked_(false) {
    structure_.addListener(&lights_);
    structure_.addListener(&sound_);
  }

  // ---- parts ------------------------------------------------------------------------
  Structure& structure() { return structure_; }
  const Structure& structure() const { return structure_; }
  TrussModel& truss() { return structure_.truss(); }
  Behavior& behavior() { return structure_.behavior(); }
  LightEngine& lights() { return lights_; }
  SoundEngine& sound() { return sound_; }

  // ---- wiring -----------------------------------------------------------------------
  uint8_t addMemberSensor(uint8_t member) { return structure_.addMemberSensor(member); }
  uint8_t addLoadSensor(uint8_t loadPoint) { return structure_.addLoadSensor(loadPoint); }
  void attachSensors(SensorArray* sensors) { sensors_ = sensors; }
  void attachPixels(PixelSink* pixels) { lights_.attach(pixels); }
  void attachAudio(AudioSink* audio) { sound_.attach(audio); }
  SensorArray* sensors() const { return sensors_; }

  // ---- lifecycle --------------------------------------------------------------------
  /** Model mode: solve the truss described through truss(). */
  ConfigError begin(uint32_t nowMs) { return structure_.begin(nowMs); }
  /** Direct mode: member i shows sensor i, no geometry needed. */
  ConfigError beginDirect(uint8_t memberCount, uint32_t nowMs) {
    return structure_.beginDirect(memberCount, nowMs);
  }

  /** How often the structure itself is recomputed (default every 10 ms). */
  void setTickMs(uint8_t tickMs) { tickMs_ = tickMs; }

  /** Call on every pass of loop(). Never blocks. */
  void update(uint32_t nowMs) {
    if (sensors_ != nullptr) {
      sensors_->poll(nowMs);
      // While something else is injecting loads (DemoPlayer, a test) the cells are only
      // serviced, not used.
      if (!structure_.injected()) {
        const uint8_t count = sensors_->count() < structure_.sensorCount()
                                  ? sensors_->count()
                                  : structure_.sensorCount();
        for (uint8_t i = 0; i < count; ++i) {
          float force = 0.0f;
          const bool valid = sensors_->read(i, force);
          structure_.setSensor(i, force, valid);
        }
      }
      // Protecting the real cells does not depend on what is driving the show: a visitor
      // can overload the sculpture just as well while a demo is playing.
      structure_.setSensorAlarm(sensors_->overloaded());
    }
    if (!ticked_ || (uint32_t)(nowMs - lastTick_) >= tickMs_) {
      ticked_ = true;
      lastTick_ = nowMs;
      structure_.update(nowMs);
      sound_.update(structure_, nowMs);
    }
    lights_.update(structure_, nowMs);
  }

 private:
  StructureStorage storage() {
    StructureStorage s;
    s.joints = joints_;
    s.members = members_;
    s.loadPoints = loadPoints_;
    s.sensors = sensorDefs_;
    s.memberStates = memberStates_;
    s.memberTargets = memberTargets_;
    s.loads = loads_;
    s.sensorValues = sensorValues_;
    s.brokenBits = brokenBits_;
    s.sensorInvalidBits = sensorInvalidBits_;
    s.maxJoints = Joints;
    s.maxMembers = Members;
    s.maxLoads = Loads;
    s.maxSensors = Sensors;
    s.solver.factor = factor_;
    s.solver.factorCapacity = (uint16_t)kFactorSize;
    s.solver.vector = vector_;
    s.solver.dofMap = dofMap_;
    s.solver.dofCapacity = (uint8_t)kDofs;
    s.solver.memberInfluence = memberInfluence_;
    s.solver.memberInfluenceCapacity = (uint16_t)kMemberInfluence;
    s.solver.jointInfluence = Displacements ? jointInfluence_ : nullptr;
    s.solver.jointInfluenceCapacity = Displacements ? (uint16_t)kJointInfluence : (uint16_t)0;
    s.estimator.gain = gain_;
    s.estimator.gainCapacity = (uint16_t)kGain;
    s.estimator.work = estimatorWork_;
    s.estimator.workCapacity = (uint16_t)kEstimatorWork;
    return s;
  }

  // Storage first: the members below hold pointers into these arrays.
  Joint joints_[Joints > 0 ? Joints : 1];
  Member members_[Members];
  LoadPoint loadPoints_[kLoads];
  SensorDef sensorDefs_[kSensors];
  MemberState memberStates_[Members];
  float memberTargets_[Members];
  float loads_[kLoads];
  float sensorValues_[kSensors];
  uint8_t brokenBits_[(Members + 7) / 8];
  uint8_t sensorInvalidBits_[(kSensors + 7) / 8];
  float factor_[kFactorSize];
  float vector_[kDofs > 0 ? kDofs : 1];
  uint8_t dofMap_[kDofs > 0 ? kDofs : 1];
  float memberInfluence_[kMemberInfluence];
  float jointInfluence_[kJointInfluence];
  float gain_[kGain];
  float estimatorWork_[kEstimatorWork];
  Segment segments_[Members];
  uint16_t flowPhase_[Members];

  Structure structure_;
  LightEngine lights_;
  SoundEngine sound_;
  SensorArray* sensors_;
  uint32_t lastTick_;
  uint8_t tickMs_;
  bool ticked_;
};

/**
 * A sculpture without a structural model: every member has its own load cell and simply
 * shows what that cell reads. Call beginDirect() instead of begin().
 */
template <uint8_t Members>
class DirectSculpture : public Sculpture<2, Members, 1, Members, false> {
 public:
  ConfigError begin(uint32_t nowMs) { return this->beginDirect(Members, nowMs); }
  bool setCapacity(uint8_t member, float tension, float compression) {
    return this->structure().setDirectCapacity(member, tension, compression);
  }
  void setCapacityAll(float tension, float compression) {
    for (uint8_t m = 0; m < Members; ++m) setCapacity(m, tension, compression);
  }
};

}  // namespace itruss

#endif  // ITRUSS_CORE_SCULPTURE_H
