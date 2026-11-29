/**
 * @file Presets.h
 * @brief Ready-made truss geometries.
 *
 * Each function clears the model and fills in joints, members, supports and
 * load points. Joint and member numbering is documented with the drawings
 * below because the LED strip has to be laid in member order (or mapped with
 * LightEngine::mapMember()).
 *
 * All presets sit on a pin at the left end and a roller at the right end. The
 * bridges offer one vertical (downward) load point at every interior
 * bottom-chord joint; the triangle has two load points on its apex, one
 * pushing down and one pushing sideways (the second only if the model has
 * room for two: a Sculpture<> with one load point gets the downward one).
 *
 * A preset returns false, and leaves the model empty, if its arguments make
 * no sense or the model's storage is too small for it. In the second case
 * Structure::begin() reports kConfigNoMemory.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_PRESETS_H
#define ITRUSS_CORE_PRESETS_H

#include "Platform.h"
#include "TrussModel.h"

namespace itruss {
namespace presets {

/**
 * The original sculpture: a single triangle.
 *
 *            2
 *           / \          members: 0 = bottom tie (0-1)
 *        [2]   [1]                1 = right rafter (1-2)
 *         /     \                 2 = left rafter (0-2)
 *        0--[0]--1       loads:   0 = straight down on the apex
 *       pin    roller             1 = sideways (+x) on the apex, if there is room
 *
 * @param base    distance between the supports
 * @param height  height of the apex
 * @param apexAt  horizontal position of the apex as a fraction of the base (0.5 = centred)
 */
bool triangle(TrussModel& model, float base, float height, float apexAt = 0.5f);

/** triangle() with three equal sides: the 60-60-60 configuration of the 2021 build. */
bool equilateralTriangle(TrussModel& model, float side);

/**
 * Warren truss: a row of triangles, no verticals. Statically determinate.
 *
 *          p+1 ----- p+2 ----- p+3         (top joints, one above each panel centre)
 *          /  \      /  \      /  \
 *         /    \    /    \    /    \
 *        0 ----- 1 ----- 2 ----- 3          (bottom joints 0..p)
 *
 * Members, in order: bottom chord left to right (p), top chord (p - 1), then the
 * diagonals left to right (2p). Loads: one per interior bottom joint (p - 1).
 *
 * Needs p + 1 + p joints and 4p - 1 members.
 */
bool warren(TrussModel& model, uint8_t panels, float panelLength, float height);

/**
 * Pratt truss: parallel chords, verticals, diagonals that slope down towards mid-span
 * (so they work in tension under a downward load). Inclined end posts.
 *
 *            p+1 --- p+2 --- p+3 --- p+4 --- p+5       (top joints above bottom 1..p-1)
 *           / |  \    |  \    |    /  |    /  | \
 *          /  |   \   |   \   |   /   |   /   |  \
 *         0 - 1 ----- 2 ----- 3 ----- 4 ----- 5 - 6     (bottom joints 0..p)
 *
 * Members, in order: bottom chord (p), top chord (p - 2), end posts (2), verticals (p - 1),
 * diagonals (p - 2), then, if crossBrace is set, a second diagonal in each of the two centre
 * panels. Cross bracing makes the truss redundant: one snap no longer means collapse, the
 * load visibly finds another way through.
 *
 * Needs 2p joints and 4p - 3 (+ 2) members; p must be even and at least 4.
 */
bool pratt(TrussModel& model, uint8_t panels, float panelLength, float height,
           bool crossBrace = false);

/** Like pratt() but with the diagonals mirrored, so they work in compression. */
bool howe(TrussModel& model, uint8_t panels, float panelLength, float height,
          bool crossBrace = false);

}  // namespace presets
}  // namespace itruss

#endif  // ITRUSS_CORE_PRESETS_H
