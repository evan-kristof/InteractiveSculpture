/**
 * @file ForceEstimator.cpp
 * SPDX-License-Identifier: MIT
 */
#include "ForceEstimator.h"

#include "Linalg.h"

namespace itruss {

namespace {

/// Relative pivot floor for C^T C. Below this the sensor layout is treated as rank deficient.
const float kObservabilityTolerance = 1.0e-4f;

/// Coefficient of load k in the reading of one sensor.
float sensorCoefficient(const TrussSolver& solver, const SensorDef& sensor, uint8_t load) {
  if (sensor.kind == kSensorLoad) return sensor.index == load ? 1.0f : 0.0f;
  if (sensor.index >= solver.memberCount()) return 0.0f;
  return solver.influence(sensor.index, load);
}

}  // namespace

ForceEstimator::ForceEstimator(const EstimatorStorage& storage)
    : storage_(storage), status_(kEstimatorNotBuilt), loadCount_(0), sensorCount_(0) {}

EstimatorStatus ForceEstimator::build(const TrussSolver& intact, const SensorDef* sensors,
                                      uint8_t sensorCount, const uint8_t* invalidBits) {
  const uint8_t loads = intact.loadCount();
  loadCount_ = loads;
  sensorCount_ = sensorCount;

  const uint16_t gainSize = (uint16_t)((uint16_t)loads * sensorCount);
  const uint16_t packed = linalg::packedSize(loads);
  if (gainSize > storage_.gainCapacity || (uint16_t)(packed + loads) > storage_.workCapacity) {
    return (EstimatorStatus)(status_ = kEstimatorNoWorkspace);
  }
  for (uint16_t i = 0; i < gainSize; ++i) storage_.gain[i] = 0.0f;
  if (loads == 0 || sensorCount == 0 || !intact.ok()) {
    return (EstimatorStatus)(status_ = kEstimatorUnobservable);
  }

  // Normal matrix G = C^T C over the valid sensors (packed lower triangle).
  float* g = storage_.work;
  float* rhs = storage_.work + packed;
  for (uint16_t i = 0; i < packed; ++i) g[i] = 0.0f;
  for (uint8_t i = 0; i < sensorCount; ++i) {
    if (bitsetTest(invalidBits, i)) continue;
    for (uint8_t p = 0; p < loads; ++p) {
      const float cp = sensorCoefficient(intact, sensors[i], p);
      if (cp == 0.0f) continue;
      for (uint8_t q = 0; q <= p; ++q) {
        g[linalg::packedIndex(p, q)] += cp * sensorCoefficient(intact, sensors[i], q);
      }
    }
  }

  if (!linalg::choleskyFactor(g, loads, kObservabilityTolerance, rhs)) {  // rhs: scratch for now
    return (EstimatorStatus)(status_ = kEstimatorUnobservable);
  }

  // Column i of the gain matrix is G^-1 times row i of C.
  for (uint8_t i = 0; i < sensorCount; ++i) {
    if (bitsetTest(invalidBits, i)) continue;
    for (uint8_t p = 0; p < loads; ++p) rhs[p] = sensorCoefficient(intact, sensors[i], p);
    linalg::choleskySolve(g, loads, rhs);
    for (uint8_t p = 0; p < loads; ++p) {
      storage_.gain[(uint16_t)p * sensorCount + i] = rhs[p];
    }
  }
  return (EstimatorStatus)(status_ = kEstimatorOk);
}

void ForceEstimator::estimateLoads(const float* sensorValues, float* loadsOut) const {
  for (uint8_t p = 0; p < loadCount_; ++p) {
    float value = 0.0f;
    if (status_ == kEstimatorOk) {
      const float* row = storage_.gain + (uint16_t)p * sensorCount_;
      for (uint8_t i = 0; i < sensorCount_; ++i) value += row[i] * sensorValues[i];
    }
    loadsOut[p] = value;
  }
}

}  // namespace itruss
