/**
 * @file Linalg.cpp
 * SPDX-License-Identifier: MIT
 */
#include "Linalg.h"

#include <math.h>

namespace itruss {
namespace linalg {

namespace {

/// Index of element (i, j) of a symmetric matrix in packed storage, whichever is larger.
uint16_t symmetricIndex(uint8_t i, uint8_t j) {
  return i >= j ? packedIndex(i, j) : packedIndex(j, i);
}

}  // namespace

bool choleskyFactor(float* a, uint8_t n, float relTolerance, float* work, bool pivot,
                    uint8_t* labels, uint16_t labelCount) {
  // work[i] is what is left of diagonal i after the columns factored so far.
  float maxDiagonal = 0.0f;
  for (uint8_t i = 0; i < n; ++i) {
    work[i] = a[packedIndex(i, i)];
    if (work[i] > maxDiagonal) maxDiagonal = work[i];
  }
  if (!(maxDiagonal > 0.0f)) return false;
  const float pivotFloor = maxDiagonal * relTolerance;

  for (uint8_t j = 0; j < n; ++j) {
    uint8_t best = j;
    if (pivot) {
      for (uint8_t i = (uint8_t)(j + 1u); i < n; ++i) {
        if (work[i] > work[best]) best = i;
      }
    }
    if (!(work[best] > pivotFloor)) return false;  // written so NaN also fails

    if (best != j) {
      // Exchange rows and columns j and best of the symmetric matrix. Columns before j
      // already hold L; the rest still holds the original entries. The two diagonals live
      // in `work`, and the entry that joins j and best stays where it is.
      for (uint8_t k = 0; k < n; ++k) {
        if (k == j || k == best) continue;
        float& x = a[symmetricIndex(j, k)];
        float& y = a[symmetricIndex(best, k)];
        const float t = x;
        x = y;
        y = t;
      }
      const float t = work[j];
      work[j] = work[best];
      work[best] = t;
      for (uint16_t i = 0; labels != nullptr && i < labelCount; ++i) {
        if (labels[i] == j) {
          labels[i] = best;
        } else if (labels[i] == best) {
          labels[i] = j;
        }
      }
    }

    float* rowJ = a + packedIndex(j, 0);
    const float diagonal = sqrtf(work[j]);
    const float inverse = 1.0f / diagonal;
    rowJ[j] = diagonal;
    for (uint8_t i = (uint8_t)(j + 1u); i < n; ++i) {
      float* rowI = a + packedIndex(i, 0);
      float s = rowI[j];
      for (uint8_t p = 0; p < j; ++p) s -= rowI[p] * rowJ[p];
      s *= inverse;
      rowI[j] = s;
      work[i] -= s * s;
    }
  }
  return true;
}

void choleskySolve(const float* l, uint8_t n, float* b) {
  // Forward substitution: L * y = b
  for (uint8_t i = 0; i < n; ++i) {
    const float* row = l + packedIndex(i, 0);
    float s = b[i];
    for (uint8_t p = 0; p < i; ++p) s -= row[p] * b[p];
    b[i] = s / row[i];
  }
  // Back substitution: L^T * x = y
  for (uint8_t k = n; k > 0; --k) {
    const uint8_t i = (uint8_t)(k - 1u);
    float s = b[i];
    for (uint8_t p = (uint8_t)(i + 1u); p < n; ++p) s -= l[packedIndex(p, i)] * b[p];
    b[i] = s / l[packedIndex(i, i)];
  }
}

}  // namespace linalg
}  // namespace itruss
