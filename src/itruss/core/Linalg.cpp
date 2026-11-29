/**
 * @file Linalg.cpp
 * SPDX-License-Identifier: MIT
 */
#include "Linalg.h"

#include <math.h>

namespace itruss {
namespace linalg {

bool choleskyFactor(float* a, uint8_t n, float relTolerance) {
  float maxDiagonal = 0.0f;
  for (uint8_t i = 0; i < n; ++i) {
    const float d = a[packedIndex(i, i)];
    if (d > maxDiagonal) maxDiagonal = d;
  }
  if (!(maxDiagonal > 0.0f)) return false;
  const float pivotFloor = maxDiagonal * relTolerance;

  for (uint8_t j = 0; j < n; ++j) {
    float* rowJ = a + packedIndex(j, 0);
    float sum = rowJ[j];
    for (uint8_t p = 0; p < j; ++p) sum -= rowJ[p] * rowJ[p];
    if (!(sum > pivotFloor)) return false;  // written so NaN also fails

    const float diagonal = sqrtf(sum);
    const float inverse = 1.0f / diagonal;
    rowJ[j] = diagonal;

    for (uint8_t i = (uint8_t)(j + 1u); i < n; ++i) {
      float* rowI = a + packedIndex(i, 0);
      float s = rowI[j];
      for (uint8_t p = 0; p < j; ++p) s -= rowI[p] * rowJ[p];
      rowI[j] = s * inverse;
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
