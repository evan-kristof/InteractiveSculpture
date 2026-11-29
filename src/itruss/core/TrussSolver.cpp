/**
 * @file TrussSolver.cpp
 * SPDX-License-Identifier: MIT
 */
#include "TrussSolver.h"

#include "Linalg.h"

namespace itruss {

namespace {

/// When is the stiffness matrix singular? With pivoting, the round-off left on the pivot of
/// a true mechanism is about 0.2 x n x 6e-8 of the largest stiffness term (n = number of
/// free degrees of freedom), while the smallest pivot of a sound truss stays well above
/// that: 5e-4 for a 12-panel bridge, 5e-5 for a 30-panel one. The floor sits between the
/// two and follows the round-off up with n. The solver tests check it on every preset from
/// 2 to 30 panels, braced and not, with equal and with mixed member sections: the intact
/// truss, each member taken out alone, and pairs of members taken out together (every
/// member up to 12 panels, a sample above).
#if ITRUSS_SOLVER_PIVOTING
const float kPivotFloor = 1.0e-6f;
const float kPivotFloorPerDof = 3.0e-8f;
#else
/// Without pivoting (ITRUSS_SOLVER_PIVOTING 0) the round-off is larger and grows faster, but
/// on the small trusses such a board can hold the two kinds stay far apart: every floor from
/// 1e-5 to 3e-3 gives the right verdict on every case of the solver tests up to four panels
/// (and from 1e-5 to at least 2e-4 up to eight). This one sits in the middle.
const float kPlainPivotFloor = 1.0e-4f;
#endif

}  // namespace

TrussSolver::TrussSolver(const SolverStorage& storage)
    : storage_(storage),
      status_(kSolveEmpty),
      memberCount_(0),
      loadCount_(0),
      jointCount_(0) {}

SolveStatus TrussSolver::solve(const TrussModel& model, const uint8_t* brokenBits) {
  const uint8_t joints = model.jointCount();
  const uint8_t members = model.memberCount();
  const uint8_t loads = model.loadCount();
  jointCount_ = joints;
  memberCount_ = members;
  loadCount_ = loads;

  const uint16_t influenceSize = (uint16_t)((uint16_t)members * loads);
  const uint16_t jointInfluenceSize = (uint16_t)((uint16_t)2u * joints * loads);
  const uint8_t dofs = (uint8_t)(2u * joints);

  if (joints == 0 || members == 0) return (SolveStatus)(status_ = kSolveEmpty);
  if (joints > 120 || dofs > storage_.dofCapacity ||
      influenceSize > storage_.memberInfluenceCapacity) {
    return (SolveStatus)(status_ = kSolveNoWorkspace);
  }
  const bool wantDisplacements = storage_.jointInfluence != nullptr;
  if (wantDisplacements && jointInfluenceSize > storage_.jointInfluenceCapacity) {
    return (SolveStatus)(status_ = kSolveNoWorkspace);
  }

  for (uint16_t i = 0; i < influenceSize; ++i) storage_.memberInfluence[i] = 0.0f;
  if (wantDisplacements) {
    for (uint16_t i = 0; i < jointInfluenceSize; ++i) storage_.jointInfluence[i] = 0.0f;
  }

  // Number the unrestrained degrees of freedom.
  uint8_t freeCount = 0;
  for (uint8_t j = 0; j < joints; ++j) {
    const uint8_t fixity = model.joint(j).fixity;
    storage_.dofMap[2u * j] = (fixity & kFixX) ? kNone : freeCount++;
    storage_.dofMap[2u * j + 1u] = (fixity & kFixY) ? kNone : freeCount++;
  }
  if (freeCount == 0) return (SolveStatus)(status_ = kSolveEmpty);

  const uint16_t packed = linalg::packedSize(freeCount);
  if (packed > storage_.factorCapacity) return (SolveStatus)(status_ = kSolveNoWorkspace);

  // Counting comes first, because it is exact: a planar truss needs at least 2 x joints
  // bars and support restraints. With fewer it is a mechanism whatever the arithmetic
  // says. This settles every single snap in a statically determinate truss.
  uint16_t holding = model.restraintCount();
  for (uint8_t m = 0; m < members; ++m) {
    float c, s, length;
    if (!bitsetTest(brokenBits, m) && model.memberAxis(m, c, s, length)) ++holding;
  }
  if (holding < (uint16_t)(2u * joints)) return (SolveStatus)(status_ = kSolveUnstable);

  // Assemble the free-free block of the global stiffness matrix. For a member with unit
  // vector (c, s) the elongation is g . u with g = (-c, -s, +c, +s) over its four DOFs,
  // so its contribution is (EA / L) * g g^T.
  float* k = storage_.factor;
  for (uint16_t i = 0; i < packed; ++i) k[i] = 0.0f;

  for (uint8_t m = 0; m < members; ++m) {
    if (bitsetTest(brokenBits, m)) continue;
    float c, s, length;
    if (!model.memberAxis(m, c, s, length)) continue;
    const Member& member = model.member(m);
    const float axial = member.rigidity / length;
    const float g[4] = {-c, -s, c, s};
    const uint8_t d[4] = {storage_.dofMap[2u * member.a], storage_.dofMap[2u * member.a + 1u],
                          storage_.dofMap[2u * member.b], storage_.dofMap[2u * member.b + 1u]};
    for (uint8_t p = 0; p < 4; ++p) {
      if (d[p] == kNone) continue;
      for (uint8_t q = 0; q < 4; ++q) {
        if (d[q] == kNone || d[q] > d[p]) continue;  // lower triangle only
        k[linalg::packedIndex(d[p], d[q])] += axial * g[p] * g[q];
      }
    }
  }

  // Enough bars is not the same as bars in the right places (a braced panel next to an
  // unbraced one), so the matrix has the last word. A pivoted factorisation reorders the
  // free degrees of freedom; it renumbers dofMap to match, so nothing below needs to know.
#if ITRUSS_SOLVER_PIVOTING
  float tolerance = (float)freeCount * kPivotFloorPerDof;
  if (tolerance < kPivotFloor) tolerance = kPivotFloor;
#else
  const float tolerance = kPlainPivotFloor;
#endif
  if (!linalg::choleskyFactor(k, freeCount, tolerance, storage_.vector, ITRUSS_SOLVER_PIVOTING != 0,
                              storage_.dofMap, dofs)) {
    return (SolveStatus)(status_ = kSolveUnstable);
  }

  // One back-substitution per load point gives a column of each influence matrix.
  float* u = storage_.vector;
  for (uint8_t load = 0; load < loads; ++load) {
    const LoadPoint& point = model.load(load);
    for (uint8_t i = 0; i < freeCount; ++i) u[i] = 0.0f;
    const uint8_t dx = storage_.dofMap[2u * point.joint];
    const uint8_t dy = storage_.dofMap[2u * point.joint + 1u];
    if (dx != kNone) u[dx] = point.dx;  // a load on a restrained DOF goes straight
    if (dy != kNone) u[dy] = point.dy;  // into the support and stresses nothing
    linalg::choleskySolve(k, freeCount, u);

    for (uint8_t m = 0; m < members; ++m) {
      if (bitsetTest(brokenBits, m)) continue;
      float c, s, length;
      if (!model.memberAxis(m, c, s, length)) continue;
      const Member& member = model.member(m);
      const uint8_t ax = storage_.dofMap[2u * member.a];
      const uint8_t ay = storage_.dofMap[2u * member.a + 1u];
      const uint8_t bx = storage_.dofMap[2u * member.b];
      const uint8_t by = storage_.dofMap[2u * member.b + 1u];
      float elongation = 0.0f;
      if (ax != kNone) elongation -= c * u[ax];
      if (ay != kNone) elongation -= s * u[ay];
      if (bx != kNone) elongation += c * u[bx];
      if (by != kNone) elongation += s * u[by];
      storage_.memberInfluence[(uint16_t)m * loads + load] = member.rigidity / length * elongation;
    }

    if (wantDisplacements) {
      for (uint8_t dof = 0; dof < dofs; ++dof) {
        const uint8_t index = storage_.dofMap[dof];
        storage_.jointInfluence[(uint16_t)dof * loads + load] = index == kNone ? 0.0f : u[index];
      }
    }
  }

  return (SolveStatus)(status_ = kSolveOk);
}

void TrussSolver::memberForces(const float* loads, float* out) const {
  for (uint8_t m = 0; m < memberCount_; ++m) {
    float force = 0.0f;
    if (status_ == kSolveOk) {
      const float* row = storage_.memberInfluence + (uint16_t)m * loadCount_;
      for (uint8_t load = 0; load < loadCount_; ++load) force += row[load] * loads[load];
    }
    out[m] = force;
  }
}

bool TrussSolver::displacements(const float* loads, float* outXY) const {
  const uint8_t dofs = (uint8_t)(2u * jointCount_);
  if (storage_.jointInfluence == nullptr || status_ != kSolveOk) {
    for (uint8_t dof = 0; dof < dofs; ++dof) outXY[dof] = 0.0f;
    return false;
  }
  for (uint8_t dof = 0; dof < dofs; ++dof) {
    const float* row = storage_.jointInfluence + (uint16_t)dof * loadCount_;
    float value = 0.0f;
    for (uint8_t load = 0; load < loadCount_; ++load) value += row[load] * loads[load];
    outXY[dof] = value;
  }
  return true;
}

}  // namespace itruss
