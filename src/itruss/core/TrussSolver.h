/**
 * @file TrussSolver.h
 * @brief Direct-stiffness solution of a planar pin-jointed truss.
 *
 * A linear truss obeys superposition, so the solver does its work once: for a
 * unit load at every load point it solves K u = f and stores the resulting
 * member forces as an *influence matrix*. At run time the force in every
 * member is then just a dot product with the current loads, cheap enough for
 * an 8-bit micro at 50 frames per second.
 *
 * Members flagged as broken are left out of the stiffness matrix. If what
 * remains can no longer carry load the factorisation fails and the solver
 * reports kSolveUnstable: the structure has turned into a mechanism. That is
 * how the sculpture knows a snap has become a collapse.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_TRUSS_SOLVER_H
#define ITRUSS_CORE_TRUSS_SOLVER_H

#include "Platform.h"
#include "TrussModel.h"

namespace itruss {

enum SolveStatus {
  kSolveOk = 0,
  kSolveUnstable = 1,     ///< mechanism: not enough intact members or supports
  kSolveNoWorkspace = 2,  ///< the storage handed to the solver is too small
  kSolveEmpty = 3,        ///< nothing to solve (no joints, members or free joints)
};

/** Caller-provided working memory. See Sculpture<> for the usual sizing. */
struct SolverStorage {
  float* factor;                     ///< packed Cholesky factor, nf * (nf + 1) / 2 floats
  uint16_t factorCapacity;
  float* vector;                     ///< right-hand side / solution, 2 * joints floats
  uint8_t* dofMap;                   ///< global DOF to free-DOF index, 2 * joints bytes
  uint8_t dofCapacity;
  float* memberInfluence;            ///< members * loads floats
  uint16_t memberInfluenceCapacity;
  float* jointInfluence;             ///< 2 * joints * loads floats, or nullptr to skip
  uint16_t jointInfluenceCapacity;
};

class TrussSolver {
 public:
  explicit TrussSolver(const SolverStorage& storage);

  /**
   * Assemble, factor and compute the influence matrices.
   *
   * @param model       the truss
   * @param brokenBits  optional bitset (bit m set = member m carries nothing)
   */
  SolveStatus solve(const TrussModel& model, const uint8_t* brokenBits = nullptr);

  SolveStatus status() const { return (SolveStatus)status_; }
  bool ok() const { return status_ == kSolveOk; }

  uint8_t memberCount() const { return memberCount_; }
  uint8_t loadCount() const { return loadCount_; }
  uint8_t jointCount() const { return jointCount_; }

  /** Axial force in a member caused by a unit load at a load point. */
  float influence(uint8_t member, uint8_t load) const {
    return storage_.memberInfluence[(uint16_t)member * loadCount_ + load];
  }

  /** Member forces for a set of loads: out[m] = sum over k of influence(m, k) * loads[k]. */
  void memberForces(const float* loads, float* out) const;

  /** Joint displacements (x0, y0, x1, y1, ...) for a set of loads. Needs jointInfluence. */
  bool displacements(const float* loads, float* outXY) const;

  bool hasDisplacements() const { return storage_.jointInfluence != nullptr; }

 private:
  SolverStorage storage_;
  uint8_t status_;
  uint8_t memberCount_;
  uint8_t loadCount_;
  uint8_t jointCount_;
};

/** Bitset helpers shared by the solver and the monitor. */
inline bool bitsetTest(const uint8_t* bits, uint8_t index) {
  return bits != nullptr && (bits[index >> 3] & (uint8_t)(1u << (index & 7u))) != 0;
}
inline void bitsetAssign(uint8_t* bits, uint8_t index, bool value) {
  if (value) {
    bits[index >> 3] = (uint8_t)(bits[index >> 3] | (uint8_t)(1u << (index & 7u)));
  } else {
    bits[index >> 3] = (uint8_t)(bits[index >> 3] & (uint8_t)~(uint8_t)(1u << (index & 7u)));
  }
}

}  // namespace itruss

#endif  // ITRUSS_CORE_TRUSS_SOLVER_H
