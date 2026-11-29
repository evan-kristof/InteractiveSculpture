/**
 * @file TrussModel.cpp
 * SPDX-License-Identifier: MIT
 */
#include "TrussModel.h"

#include <math.h>

namespace itruss {

TrussModel::TrussModel(Joint* joints, uint8_t maxJoints, Member* members, uint8_t maxMembers,
                       LoadPoint* loads, uint8_t maxLoads)
    : joints_(joints),
      members_(members),
      loads_(loads),
      maxJoints_(maxJoints),
      maxMembers_(maxMembers),
      maxLoads_(maxLoads),
      jointCount_(0),
      memberCount_(0),
      loadCount_(0),
      overflowed_(false) {}

void TrussModel::clear() {
  jointCount_ = 0;
  memberCount_ = 0;
  loadCount_ = 0;
  overflowed_ = false;
}

uint8_t TrussModel::addJoint(float x, float y) {
  if (jointCount_ >= maxJoints_) {
    overflowed_ = true;
    return kNone;
  }
  Joint& j = joints_[jointCount_];
  j.x = x;
  j.y = y;
  j.fixity = kFree;
  return jointCount_++;
}

uint8_t TrussModel::addMember(uint8_t a, uint8_t b, float rigidity) {
  if (memberCount_ >= maxMembers_) {
    overflowed_ = true;
    return kNone;
  }
  if (a >= jointCount_ || b >= jointCount_ || a == b) return kNone;
  if (!(rigidity > 0.0f)) return kNone;
  Member& m = members_[memberCount_];
  m.a = a;
  m.b = b;
  m.rigidity = rigidity;
  m.tensionCapacity = kNoLimit;
  m.compressionCapacity = kNoLimit;
  return memberCount_++;
}

uint8_t TrussModel::addLoad(uint8_t joint, float dx, float dy) {
  if (loadCount_ >= maxLoads_) {
    overflowed_ = true;
    return kNone;
  }
  if (joint >= jointCount_) return kNone;
  const float length = sqrtf(dx * dx + dy * dy);
  if (!(length > 0.0f)) return kNone;
  LoadPoint& l = loads_[loadCount_];
  l.joint = joint;
  l.dx = dx / length;
  l.dy = dy / length;
  return loadCount_++;
}

bool TrussModel::setFixity(uint8_t joint, uint8_t fixity) {
  if (joint >= jointCount_) return false;
  joints_[joint].fixity = (uint8_t)(fixity & kPinned);
  return true;
}

bool TrussModel::setCapacity(uint8_t member, float tension, float compression) {
  if (member >= memberCount_) return false;
  if (!(tension > 0.0f) || !(compression > 0.0f)) return false;
  members_[member].tensionCapacity = tension;
  members_[member].compressionCapacity = compression;
  return true;
}

void TrussModel::setCapacityAll(float tension, float compression) {
  for (uint8_t m = 0; m < memberCount_; ++m) setCapacity(m, tension, compression);
}

void TrussModel::setCapacityBySlenderness(float tension, float compressionAtRef,
                                          float refLength) {
  for (uint8_t m = 0; m < memberCount_; ++m) {
    const float length = memberLength(m);
    float compression = compressionAtRef;
    if (length > 0.0f) {
      const float ratio = refLength / length;
      compression = compressionAtRef * ratio * ratio;
    }
    if (compression > tension) compression = tension;
    setCapacity(m, tension, compression);
  }
}

bool TrussModel::memberAxis(uint8_t member, float& cosine, float& sine, float& length) const {
  if (member >= memberCount_) return false;
  const Joint& a = joints_[members_[member].a];
  const Joint& b = joints_[members_[member].b];
  const float dx = b.x - a.x;
  const float dy = b.y - a.y;
  length = sqrtf(dx * dx + dy * dy);
  if (!(length > 0.0f)) return false;
  cosine = dx / length;
  sine = dy / length;
  return true;
}

float TrussModel::memberLength(uint8_t member) const {
  float c, s, length = 0.0f;
  return memberAxis(member, c, s, length) ? length : 0.0f;
}

uint8_t TrussModel::restraintCount() const {
  uint8_t count = 0;
  for (uint8_t j = 0; j < jointCount_; ++j) {
    if (joints_[j].fixity & kFixX) ++count;
    if (joints_[j].fixity & kFixY) ++count;
  }
  return count;
}

int16_t TrussModel::indeterminacy() const {
  return (int16_t)((int16_t)memberCount_ + (int16_t)restraintCount() -
                   (int16_t)(2 * (int16_t)jointCount_));
}

}  // namespace itruss
