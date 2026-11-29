/**
 * @file Linalg.h
 * @brief Cholesky factorisation on packed symmetric matrices.
 *
 * Both linear systems in this library (the truss stiffness matrix and the
 * estimator's normal equations) are symmetric positive definite, so a packed
 * Cholesky factor is the smallest thing that solves them: n(n+1)/2 floats.
 * The solver adds diagonal pivoting (see choleskyFactor()) where the board can
 * afford it. A failed factorisation is meaningful, not an error path: for the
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
 * With `pivot`, the largest remaining diagonal is eliminated next at every step. This is
 * what makes "is this matrix singular?" a question that 32-bit floats can answer. Without
 * pivoting, the round-off left on the pivot of a singular matrix grows with its size until
 * it is as large as the smallest pivot of a sound one; with it, the two stay an order of
 * magnitude apart (see the solver tests).
 *
 * Pivoting leaves the rows and columns permuted. Rather than hand back the permutation,
 * the function keeps the caller's own index table up to date: every entry of `labels` that
 * names a row of the matrix is renumbered to where that row now is.
 *
 * @param a             packed lower triangle, overwritten with L (of the permuted matrix)
 * @param n             matrix dimension
 * @param relTolerance  a remaining diagonal below relTolerance * (largest diagonal) is zero
 * @param work          n floats of scratch space
 * @param pivot         reorder for a trustworthy answer to "singular or not"
 * @param labels        with `pivot`: the caller's row numbers (values >= n are left alone),
 *                      may be nullptr
 * @param labelCount    number of entries in `labels`
 * @return false if the matrix is singular or indefinite (it is left partly factored)
 */
bool choleskyFactor(float* a, uint8_t n, float relTolerance, float* work, bool pivot = false,
                    uint8_t* labels = nullptr, uint16_t labelCount = 0);

/** choleskyFactor() with pivoting. */
inline bool choleskyFactorPivoted(float* a, uint8_t n, float relTolerance, float* work,
                                  uint8_t* labels, uint16_t labelCount) {
  return choleskyFactor(a, n, relTolerance, work, true, labels, labelCount);
}

/**
 * Solve L * L^T * x = b in place, where l is the output of choleskyFactor(). After a
 * pivoted factorisation, b and x are in the permuted numbering (that of `labels`).
 */
void choleskySolve(const float* l, uint8_t n, float* b);

}  // namespace linalg
}  // namespace itruss

#endif  // ITRUSS_CORE_LINALG_H
