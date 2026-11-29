/**
 * @file TrussModel.h
 * @brief Geometry, supports, member properties and load points of a planar truss.
 *
 * Conventions used across the library:
 *   - x points right, y points up; any consistent length unit.
 *   - Member axial force is positive in TENSION, negative in COMPRESSION.
 *   - A load point is a joint plus a unit direction; a positive load value
 *     pushes the joint along that direction (the usual one is straight down).
 *   - Capacities are positive magnitudes in the same force unit the load cells
 *     are calibrated in (the examples use pounds, like the original builds).
 *
 * The class owns no memory: storage arrays are handed in by the caller (see
 * Sculpture<> for the usual statically-sized wrapper), so RAM use is fixed at
 * compile time and visible in the build report.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_TRUSS_MODEL_H
#define ITRUSS_CORE_TRUSS_MODEL_H

#include "Platform.h"

namespace itruss {

/** Support conditions of a joint (bit flags). */
enum Fixity {
  kFree = 0,
  kFixX = 1,    ///< horizontal movement prevented
  kFixY = 2,    ///< vertical movement prevented (a roller on a horizontal surface)
  kPinned = 3,  ///< both prevented
};

struct Joint {
  float x;
  float y;
  uint8_t fixity;  ///< combination of Fixity flags
};

struct Member {
  uint8_t a;                  ///< joint at the start
  uint8_t b;                  ///< joint at the end
  float rigidity;             ///< axial rigidity EA (only ratios matter for member forces)
  float tensionCapacity;      ///< force at which the member "ruptures"; kNoLimit disables
  float compressionCapacity;  ///< force at which the member "buckles"; kNoLimit disables
};

struct LoadPoint {
  uint8_t joint;
  float dx;  ///< unit direction of a positive load
  float dy;
};

class TrussModel {
 public:
  TrussModel(Joint* joints, uint8_t maxJoints, Member* members, uint8_t maxMembers,
             LoadPoint* loads, uint8_t maxLoads);

  /** Remove every joint, member and load point. */
  void clear();

  /**
   * True once a joint, member or load point was refused for lack of room (or a preset found
   * the storage too small for the truss it was asked for). Structure::begin() then reports
   * kConfigNoMemory instead of solving a truss with pieces missing. Reset by clear().
   */
  bool overflowed() const { return overflowed_; }
  void markOverflowed() { overflowed_ = true; }

  /** @return index of the new joint, or kNone if storage is full. */
  uint8_t addJoint(float x, float y);

  /** @return index of the new member, or kNone if storage is full or the joints are invalid. */
  uint8_t addMember(uint8_t a, uint8_t b, float rigidity = 1.0f);

  /** @return index of the new load point, or kNone on error. Direction need not be normalised. */
  uint8_t addLoad(uint8_t joint, float dx, float dy);

  /** Shorthand for a load that pushes straight down on a joint. */
  uint8_t addVerticalLoad(uint8_t joint) { return addLoad(joint, 0.0f, -1.0f); }

  bool setFixity(uint8_t joint, uint8_t fixity);
  bool pin(uint8_t joint) { return setFixity(joint, kPinned); }
  bool roller(uint8_t joint) { return setFixity(joint, kFixY); }

  /** Set the virtual snap limits of one member (positive magnitudes). */
  bool setCapacity(uint8_t member, float tension, float compression);

  /** Give every member the same limits. */
  void setCapacityAll(float tension, float compression);

  /**
   * Give every member a tension limit and an Euler-style buckling limit that
   * falls with the square of its length: Pcr = compressionAtRef * (refLength / L)^2,
   * capped at the tension limit. Long, slender members therefore buckle first,
   * exactly as they do in a real truss.
   */
  void setCapacityBySlenderness(float tension, float compressionAtRef, float refLength);

  uint8_t jointCount() const { return jointCount_; }
  uint8_t memberCount() const { return memberCount_; }
  uint8_t loadCount() const { return loadCount_; }
  uint8_t maxJoints() const { return maxJoints_; }
  uint8_t maxMembers() const { return maxMembers_; }
  uint8_t maxLoads() const { return maxLoads_; }

  const Joint& joint(uint8_t i) const { return joints_[i]; }
  const Member& member(uint8_t i) const { return members_[i]; }
  const LoadPoint& load(uint8_t i) const { return loads_[i]; }

  /**
   * Length and unit vector (from joint a to joint b) of a member.
   * @return false for an invalid or zero-length member
   */
  bool memberAxis(uint8_t member, float& cosine, float& sine, float& length) const;

  float memberLength(uint8_t member) const;

  /** Number of restrained degrees of freedom (reaction components). */
  uint8_t restraintCount() const;

  /**
   * Degree of static indeterminacy: members + restraints - 2 * joints.
   * 0 = determinate (any snap is a collapse), > 0 = redundant, < 0 = mechanism.
   */
  int16_t indeterminacy() const;

 private:
  Joint* joints_;
  Member* members_;
  LoadPoint* loads_;
  uint8_t maxJoints_;
  uint8_t maxMembers_;
  uint8_t maxLoads_;
  uint8_t jointCount_;
  uint8_t memberCount_;
  uint8_t loadCount_;
  bool overflowed_;
};

}  // namespace itruss

#endif  // ITRUSS_CORE_TRUSS_MODEL_H
