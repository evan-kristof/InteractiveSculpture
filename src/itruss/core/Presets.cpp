/**
 * @file Presets.cpp
 * SPDX-License-Identifier: MIT
 */
#include "Presets.h"

namespace itruss {
namespace presets {

namespace {

bool parallelChord(TrussModel& model, uint8_t panels, float panelLength, float height,
                   bool crossBrace, bool diagonalsInTension) {
  model.clear();
  if (panels < 4 || (panels & 1u) != 0 || panels > 60) return false;
  if (!(panelLength > 0.0f) || !(height > 0.0f)) return false;

  const uint8_t topCount = (uint8_t)(panels - 1u);
  const uint8_t memberCount = (uint8_t)(4u * panels - 3u + (crossBrace ? 2u : 0u));
  if ((uint8_t)(2u * panels) > model.maxJoints() || memberCount > model.maxMembers() ||
      topCount > model.maxLoads()) {
    model.markOverflowed();  // begin() will say "sizes too small", not "no members"
    return false;
  }

  // Bottom joints 0..p, top joints p+1..2p-1 (the top joint above bottom joint i is p + i).
  for (uint8_t i = 0; i <= panels; ++i) model.addJoint((float)i * panelLength, 0.0f);
  for (uint8_t i = 1; i < panels; ++i) model.addJoint((float)i * panelLength, height);
  const uint8_t p = panels;

  for (uint8_t i = 0; i < p; ++i) model.addMember(i, (uint8_t)(i + 1u));                    // bottom chord
  for (uint8_t i = 1; i + 1 < p; ++i) model.addMember((uint8_t)(p + i), (uint8_t)(p + i + 1u));  // top chord
  model.addMember(0, (uint8_t)(p + 1u));                                                    // end posts
  model.addMember(p, (uint8_t)(p + p - 1u));
  for (uint8_t i = 1; i < p; ++i) model.addMember(i, (uint8_t)(p + i));                     // verticals

  // One diagonal per interior panel. In a Pratt truss it runs from the top joint on the
  // support side down to the bottom joint on the mid-span side; a Howe truss is the mirror.
  const uint8_t half = (uint8_t)(p / 2u);
  for (uint8_t i = 1; i + 1 < p; ++i) {
    const bool leftHalf = i < half;
    const bool topOnLeft = leftHalf == diagonalsInTension;
    if (topOnLeft) {
      model.addMember((uint8_t)(p + i), (uint8_t)(i + 1u));
    } else {
      model.addMember(i, (uint8_t)(p + i + 1u));
    }
  }
  if (crossBrace) {
    for (uint8_t i = (uint8_t)(half - 1u); i <= half; ++i) {
      const bool leftHalf = i < half;
      const bool topOnLeft = leftHalf == diagonalsInTension;
      if (topOnLeft) {
        model.addMember(i, (uint8_t)(p + i + 1u));
      } else {
        model.addMember((uint8_t)(p + i), (uint8_t)(i + 1u));
      }
    }
  }

  model.pin(0);
  model.roller(p);
  for (uint8_t i = 1; i < p; ++i) model.addVerticalLoad(i);
  return model.memberCount() == memberCount;
}

}  // namespace

bool triangle(TrussModel& model, float base, float height, float apexAt) {
  model.clear();
  if (!(base > 0.0f) || !(height > 0.0f)) return false;
  if (model.maxJoints() < 3 || model.maxMembers() < 3 || model.maxLoads() < 1) {
    model.markOverflowed();
    return false;
  }
  const uint8_t a = model.addJoint(0.0f, 0.0f);
  const uint8_t b = model.addJoint(base, 0.0f);
  const uint8_t c = model.addJoint(base * apexAt, height);
  model.addMember(a, b);
  model.addMember(b, c);
  model.addMember(a, c);
  model.pin(a);
  model.roller(b);
  model.addVerticalLoad(c);
  // The sideways load point only where there is room for it: with one load point (and one
  // load cell) the triangle is still a sculpture that answers being pushed down.
  if (model.maxLoads() >= 2) model.addLoad(c, 1.0f, 0.0f);
  return true;
}

bool equilateralTriangle(TrussModel& model, float side) {
  return triangle(model, side, side * 0.8660254f, 0.5f);
}

bool warren(TrussModel& model, uint8_t panels, float panelLength, float height) {
  model.clear();
  if (panels < 2 || panels > 60) return false;
  if (!(panelLength > 0.0f) || !(height > 0.0f)) return false;
  const uint8_t memberCount = (uint8_t)(4u * panels - 1u);
  if ((uint8_t)(2u * panels + 1u) > model.maxJoints() || memberCount > model.maxMembers() ||
      (uint8_t)(panels - 1u) > model.maxLoads()) {
    model.markOverflowed();
    return false;
  }

  const uint8_t p = panels;
  for (uint8_t i = 0; i <= p; ++i) model.addJoint((float)i * panelLength, 0.0f);
  for (uint8_t i = 0; i < p; ++i) model.addJoint(((float)i + 0.5f) * panelLength, height);

  for (uint8_t i = 0; i < p; ++i) model.addMember(i, (uint8_t)(i + 1u));                      // bottom chord
  for (uint8_t i = 0; i + 1 < p; ++i) model.addMember((uint8_t)(p + 1u + i), (uint8_t)(p + 2u + i));  // top chord
  for (uint8_t i = 0; i < p; ++i) {                                                           // diagonals
    model.addMember(i, (uint8_t)(p + 1u + i));
    model.addMember((uint8_t)(p + 1u + i), (uint8_t)(i + 1u));
  }

  model.pin(0);
  model.roller(p);
  for (uint8_t i = 1; i < p; ++i) model.addVerticalLoad(i);
  return model.memberCount() == memberCount;
}

bool pratt(TrussModel& model, uint8_t panels, float panelLength, float height, bool crossBrace) {
  return parallelChord(model, panels, panelLength, height, crossBrace, true);
}

bool howe(TrussModel& model, uint8_t panels, float panelLength, float height, bool crossBrace) {
  return parallelChord(model, panels, panelLength, height, crossBrace, false);
}

}  // namespace presets
}  // namespace itruss
