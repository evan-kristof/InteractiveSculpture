/**
 * @file ForceEstimator.h
 * @brief Turns a handful of load-cell readings into the loads acting on the truss.
 *
 * A sculpture rarely has a load cell in every member. What it does have is a
 * few sensors, each of which reads a *linear combination* of the applied
 * loads:
 *
 *   - a cell built into a member reads that member's axial force, which is
 *     row m of the solver's influence matrix times the load vector;
 *   - a cell under a push pad or hanger reads one load directly.
 *
 * Stacking those rows gives  s = C P.  With at least as many independent
 * sensors as load points the loads follow by least squares,
 * P = (C^T C)^-1 C^T s, and from P the solver gives the force in *every*
 * member, instrumented or not. With more sensors than unknowns the redundancy
 * averages out noise.
 *
 * The matrix (C^T C)^-1 C^T is computed once, so the run-time cost is a tiny
 * matrix-vector product.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_FORCE_ESTIMATOR_H
#define ITRUSS_CORE_FORCE_ESTIMATOR_H

#include "Platform.h"
#include "TrussSolver.h"

namespace itruss {

enum SensorKind {
  kSensorMember = 0,  ///< load cell in line with a member: reads its axial force
  kSensorLoad = 1,    ///< load cell at a load point: reads the applied load
};

struct SensorDef {
  uint8_t kind;   ///< SensorKind
  uint8_t index;  ///< member index or load-point index
};

enum EstimatorStatus {
  kEstimatorOk = 0,
  kEstimatorUnobservable = 1,  ///< the valid sensors cannot tell the load points apart
  kEstimatorNoWorkspace = 2,
  kEstimatorNotBuilt = 3,
};

struct EstimatorStorage {
  float* gain;            ///< loads * sensors floats
  uint16_t gainCapacity;
  float* work;            ///< loads * (loads + 1) / 2 + loads floats
  uint16_t workCapacity;
};

class ForceEstimator {
 public:
  explicit ForceEstimator(const EstimatorStorage& storage);

  /**
   * Build the least-squares gain matrix.
   *
   * @param intact       solver holding the influence matrix of the undamaged truss
   * @param sensors      sensor definitions
   * @param sensorCount  number of sensors
   * @param invalidBits  optional bitset of sensors to ignore (unplugged / faulted)
   */
  EstimatorStatus build(const TrussSolver& intact, const SensorDef* sensors, uint8_t sensorCount,
                        const uint8_t* invalidBits = nullptr);

  EstimatorStatus status() const { return (EstimatorStatus)status_; }
  bool ok() const { return status_ == kEstimatorOk; }

  /** loadsOut[k] = sum over sensors of gain(k, i) * sensorValues[i]. */
  void estimateLoads(const float* sensorValues, float* loadsOut) const;

  float gain(uint8_t load, uint8_t sensor) const {
    return storage_.gain[(uint16_t)load * sensorCount_ + sensor];
  }

  uint8_t loadCount() const { return loadCount_; }
  uint8_t sensorCount() const { return sensorCount_; }

 private:
  EstimatorStorage storage_;
  uint8_t status_;
  uint8_t loadCount_;
  uint8_t sensorCount_;
};

}  // namespace itruss

#endif  // ITRUSS_CORE_FORCE_ESTIMATOR_H
