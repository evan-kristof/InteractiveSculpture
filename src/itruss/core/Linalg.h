/**
 * @file Linalg.h
 * @brief Cholesky factorisation on packed symmetric matrices.
 *
 * Both linear systems in this library (the truss stiffness matrix and the
 * estimator's normal equations) are symmetric positive definite, so a packed
 * Cholesky factor is the smallest thing that solves them: n(n+1)/2 floats and
 * no pivoting. A failed factorisation is meaningful, not an error path: for the
 * stiffness matrix it means the structure has become a mechanism (collapse).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_LINALG_H
#define ITRUSS_CORE_LINALG_H

#include "Platform.h"

namespace itruss {
namespace linalg {

/** Number of floats needed to store the lower triangle of an n x n matrix. */
inline uint16_t packedSize(uint8_t n) {
  return (uint16_t)(((uint16_t)n * (uint16_t)(n + 1u)) / 2u);
}

/** Index of element (row, col) with col <= row in packed lower-triangular storage. */
inline uint16_t packedIndex(uint8_t row, uint8_t col) {
  return (uint16_t)(((uint16_t)row * (uint16_t)(row + 1u)) / 2u + col);
}

/**
 * Factor a packed symmetric matrix in place as L * L^T.
 *
 * @param a             packed lower triangle, overwritten with L
 * @param n             matrix dimension
 * @param relTolerance  pivots below relTolerance * (largest diagonal) count as zero
 * @return false if the matrix is not positive definite (singular or indefinite)
 */
bool choleskyFactor(float* a, uint8_t n, float relTolerance);

/** Solve L * L^T * x = b in place, where l is the output of choleskyFactor(). */
void choleskySolve(const float* l, uint8_t n, float* b);

}  // namespace linalg
}  // namespace itruss

#endif  // ITRUSS_CORE_LINALG_H
