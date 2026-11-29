/**
 * @file test_truss.cpp
 * @brief Geometry presets, the stiffness solver and the force estimator, checked against
 *        hand calculations (method of joints / method of sections) and joint equilibrium.
 * SPDX-License-Identifier: MIT
 */
#include <cmath>
#include <cstdio>
#include <vector>

#include "InteractiveTruss.h"
#include "fakes.h"
#include "itruss/core/Linalg.h"
#include "mini_test.h"

using namespace itruss;

namespace {

/**
 * Largest out-of-balance force at any unrestrained joint: member forces plus applied loads
 * must cancel there. This validates a solution without knowing the answer in advance.
 */
float worstImbalance(const TrussModel& model, const std::vector<float>& forces,
                     const std::vector<float>& loads) {
  float worst = 0.0f;
  for (uint8_t j = 0; j < model.jointCount(); ++j) {
    float fx = 0.0f, fy = 0.0f;
    for (uint8_t m = 0; m < model.memberCount(); ++m) {
      const Member& member = model.member(m);
      if (member.a != j && member.b != j) continue;
      float c, s, length;
      if (!model.memberAxis(m, c, s, length)) continue;
      // A member in tension pulls the joint towards its other end.
      const float sign = member.a == j ? 1.0f : -1.0f;
      fx += forces[m] * c * sign;
      fy += forces[m] * s * sign;
    }
    for (uint8_t k = 0; k < model.loadCount(); ++k) {
      if (model.load(k).joint != j) continue;
      fx += loads[k] * model.load(k).dx;
      fy += loads[k] * model.load(k).dy;
    }
    if (!(model.joint(j).fixity & kFixX)) worst = std::max(worst, std::fabs(fx));
    if (!(model.joint(j).fixity & kFixY)) worst = std::max(worst, std::fabs(fy));
  }
  return worst;
}

template <typename S>
std::vector<float> memberForces(S& sculpture, const std::vector<float>& loads) {
  std::vector<float> out(sculpture.truss().memberCount());
  sculpture.structure().solver().memberForces(loads.data(), out.data());
  return out;
}

/**
 * Is the truss, without the members in `broken`, a structure or a mechanism? Decided the
 * slow, sure way: the stiffness matrix in double precision, eliminated with full pivoting.
 */
bool trulyStable(const TrussModel& model, const std::vector<bool>& broken,
                 const std::vector<float>& rigidity) {
  std::vector<int> dof(2u * model.jointCount(), -1);
  int n = 0;
  for (uint8_t j = 0; j < model.jointCount(); ++j) {
    if (!(model.joint(j).fixity & kFixX)) dof[2u * j] = n++;
    if (!(model.joint(j).fixity & kFixY)) dof[2u * j + 1u] = n++;
  }
  std::vector<double> a((size_t)n * (size_t)n, 0.0);
  for (uint8_t m = 0; m < model.memberCount(); ++m) {
    float c, s, length;
    if (broken[m] || !model.memberAxis(m, c, s, length)) continue;
    const double axial = (double)rigidity[m] / (double)length;
    const double g[4] = {-(double)c, -(double)s, (double)c, (double)s};
    const int d[4] = {dof[2u * model.member(m).a], dof[2u * model.member(m).a + 1u],
                      dof[2u * model.member(m).b], dof[2u * model.member(m).b + 1u]};
    for (int p = 0; p < 4; ++p) {
      for (int q = 0; q < 4; ++q) {
        if (d[p] >= 0 && d[q] >= 0)
          a[(size_t)d[p] * (size_t)n + (size_t)d[q]] += axial * g[p] * g[q];
      }
    }
  }
  double scale = 0.0;
  for (int i = 0; i < n; ++i) scale = std::max(scale, a[(size_t)i * (size_t)n + (size_t)i]);
  for (int j = 0; j < n; ++j) {
    int best = j;
    for (int i = j + 1; i < n; ++i) {
      if (a[(size_t)i * (size_t)n + (size_t)i] > a[(size_t)best * (size_t)n + (size_t)best])
        best = i;
    }
    for (int k = 0; k < n; ++k)
      std::swap(a[(size_t)j * (size_t)n + (size_t)k], a[(size_t)best * (size_t)n + (size_t)k]);
    for (int k = 0; k < n; ++k)
      std::swap(a[(size_t)k * (size_t)n + (size_t)j], a[(size_t)k * (size_t)n + (size_t)best]);
    const double pivot = a[(size_t)j * (size_t)n + (size_t)j];
    if (!(pivot > scale * 1e-9)) return false;
    for (int i = j + 1; i < n; ++i) {
      const double factor = a[(size_t)i * (size_t)n + (size_t)j] / pivot;
      if (factor == 0.0) continue;
      for (int k = j + 1; k < n; ++k)
        a[(size_t)i * (size_t)n + (size_t)k] -= factor * a[(size_t)j * (size_t)n + (size_t)k];
    }
  }
  return true;
}

/// A solver with room for the largest preset tried below (30 panels).
struct BigSolver {
  static const int kJoints = 62, kMembers = 122, kLoads = 30;
  std::vector<Joint> joints = std::vector<Joint>(kJoints);
  std::vector<Member> members = std::vector<Member>(kMembers);
  std::vector<LoadPoint> loads = std::vector<LoadPoint>(kLoads);
  std::vector<float> factor = std::vector<float>(linalg::packedSize((uint8_t)(2 * kJoints)));
  std::vector<float> vector = std::vector<float>(2 * kJoints);
  std::vector<uint8_t> dofMap = std::vector<uint8_t>(2 * kJoints);
  std::vector<float> influence = std::vector<float>((size_t)kMembers * kLoads);
  TrussModel model{joints.data(), kJoints, members.data(), kMembers, loads.data(), kLoads};

  SolverStorage storage() {
    SolverStorage s;
    s.factor = factor.data();
    s.factorCapacity = (uint16_t)factor.size();
    s.vector = vector.data();
    s.dofMap = dofMap.data();
    s.dofCapacity = (uint8_t)dofMap.size();
    s.memberInfluence = influence.data();
    s.memberInfluenceCapacity = (uint16_t)influence.size();
    s.jointInfluence = nullptr;
    s.jointInfluenceCapacity = 0;
    return s;
  }
};

}  // namespace

// ---- model -------------------------------------------------------------------------------

TEST(model_rejects_bad_input) {
  Sculpture<3, 3, 2, 2> s;
  TrussModel& t = s.truss();
  CHECK_EQ(t.addJoint(0, 0), 0);
  CHECK_EQ(t.addJoint(1, 0), 1);
  CHECK_EQ(t.addMember(0, 0), kNone);       // zero length
  CHECK_EQ(t.addMember(0, 7), kNone);       // no such joint
  CHECK_EQ(t.addMember(0, 1, -1.0f), kNone);  // negative rigidity
  CHECK_EQ(t.addLoad(5, 0, -1), kNone);     // no such joint
  CHECK_EQ(t.addLoad(0, 0, 0), kNone);      // no direction
  CHECK_EQ(t.addMember(0, 1), 0);
  CHECK(!t.setCapacity(0, -5.0f, 1.0f));
  CHECK(!t.setCapacity(9, 5.0f, 1.0f));
  CHECK_EQ(t.addJoint(0.5f, 1), 2);
  CHECK_EQ(t.addJoint(9, 9), kNone);        // storage full
}

TEST(model_normalises_load_direction_and_measures_members) {
  Sculpture<3, 3, 2, 2> s;
  TrussModel& t = s.truss();
  t.addJoint(0, 0);
  t.addJoint(3, 4);
  t.addMember(0, 1);
  CHECK_NEAR(t.memberLength(0), 5.0, 1e-5);
  float c, sn, length;
  CHECK(t.memberAxis(0, c, sn, length));
  CHECK_NEAR(c, 0.6, 1e-6);
  CHECK_NEAR(sn, 0.8, 1e-6);
  const uint8_t load = t.addLoad(1, 0, -10);
  CHECK_NEAR(t.load(load).dy, -1.0, 1e-6);
}

TEST(model_slenderness_capacity_follows_euler) {
  Sculpture<12, 23, 5, 5> s;
  CHECK(presets::pratt(s.truss(), 6, 0.3f, 0.3f, true));
  s.truss().setCapacityBySlenderness(40.0f, 30.0f, 0.3f);
  // A panel-length member keeps the reference value; a diagonal is sqrt(2) longer, so it
  // buckles at half of it.
  CHECK_NEAR(s.truss().member(0).compressionCapacity, 30.0, 1e-3);
  CHECK_NEAR(s.truss().member(17).compressionCapacity, 15.0, 1e-2);
  CHECK_NEAR(s.truss().member(17).tensionCapacity, 40.0, 1e-3);
  // Buckling capacity never exceeds the tension capacity.
  s.truss().setCapacityBySlenderness(10.0f, 30.0f, 0.3f);
  CHECK_NEAR(s.truss().member(0).compressionCapacity, 10.0, 1e-3);
}

// ---- presets -----------------------------------------------------------------------------

TEST(presets_have_the_documented_size_and_are_determinate) {
  Sculpture<3, 3, 2, 2> tri;
  CHECK(presets::equilateralTriangle(tri.truss(), 1.0f));
  CHECK_EQ(tri.truss().jointCount(), 3);
  CHECK_EQ(tri.truss().memberCount(), 3);
  CHECK_EQ(tri.truss().loadCount(), 2);
  CHECK_EQ(tri.truss().indeterminacy(), 0);

  Sculpture<9, 15, 3, 3> warren;
  CHECK(presets::warren(warren.truss(), 4, 1.0f, 0.866f));
  CHECK_EQ(warren.truss().jointCount(), 9);
  CHECK_EQ(warren.truss().memberCount(), 15);
  CHECK_EQ(warren.truss().loadCount(), 3);
  CHECK_EQ(warren.truss().indeterminacy(), 0);

  Sculpture<12, 23, 5, 5> pratt;
  CHECK(presets::pratt(pratt.truss(), 6, 1.0f, 1.0f, false));
  CHECK_EQ(pratt.truss().jointCount(), 12);
  CHECK_EQ(pratt.truss().memberCount(), 21);
  CHECK_EQ(pratt.truss().loadCount(), 5);
  CHECK_EQ(pratt.truss().indeterminacy(), 0);

  CHECK(presets::pratt(pratt.truss(), 6, 1.0f, 1.0f, true));
  CHECK_EQ(pratt.truss().memberCount(), 23);
  CHECK_EQ(pratt.truss().indeterminacy(), 2);  // two redundant members

  CHECK(presets::howe(pratt.truss(), 6, 1.0f, 1.0f, false));
  CHECK_EQ(pratt.truss().memberCount(), 21);
}

TEST(presets_refuse_what_does_not_fit) {
  Sculpture<3, 3, 2, 2> small;
  CHECK(!presets::pratt(small.truss(), 6, 1.0f, 1.0f));
  CHECK(!presets::warren(small.truss(), 4, 1.0f, 1.0f));
  Sculpture<12, 23, 5, 5> big;
  CHECK(!presets::pratt(big.truss(), 5, 1.0f, 1.0f));   // odd panel count
  CHECK(!presets::pratt(big.truss(), 6, 0.0f, 1.0f));   // no length
  CHECK(!presets::triangle(big.truss(), 1.0f, -1.0f));  // negative height
}

// ---- solver ------------------------------------------------------------------------------

TEST(solver_equilateral_triangle_matches_hand_calculation) {
  Sculpture<3, 3, 2, 2> s;
  presets::equilateralTriangle(s.truss(), 0.5f);
  CHECK_EQ(s.begin(0), kConfigOk);
  const TrussSolver& solver = s.structure().solver();

  // A weight W on the apex: each rafter carries W / (2 sin 60) in compression (the "1.73"
  // configuration factor of the 2021 sketch), the tie W / (2 tan 60) in tension.
  CHECK_NEAR(solver.influence(0, 0), 0.28868, 1e-4);   // tie
  CHECK_NEAR(solver.influence(1, 0), -0.57735, 1e-4);  // right rafter
  CHECK_NEAR(solver.influence(2, 0), -0.57735, 1e-4);  // left rafter
  // A sideways push H on the apex: left rafter +H, right rafter -H, tie +H / 2.
  CHECK_NEAR(solver.influence(0, 1), 0.5, 1e-4);
  CHECK_NEAR(solver.influence(1, 1), -1.0, 1e-4);
  CHECK_NEAR(solver.influence(2, 1), 1.0, 1e-4);
}

TEST(solver_other_triangles_match_the_2021_configuration_factors) {
  // config.h listed 1.41 for a 45-45-90 triangle and 2.00 for a 30-60-90 one.
  Sculpture<3, 3, 2, 2> s;
  presets::triangle(s.truss(), 2.0f, 1.0f);  // 45 degree rafters
  CHECK_EQ(s.begin(0), kConfigOk);
  CHECK_NEAR(s.structure().solver().influence(1, 0), -1.0 / 1.41421, 1e-4);
  CHECK_NEAR(s.structure().solver().influence(0, 0), 0.5, 1e-4);

  // 30-60-90: apex above a quarter of the base, rafters at 60 and 30 degrees. The members
  // carry different forces, which one shared factor could never express.
  const float base = 4.0f;
  presets::triangle(s.truss(), base, base * 0.4330127f, 0.25f);
  CHECK_EQ(s.begin(0), kConfigOk);
  CHECK_NEAR(s.structure().solver().influence(2, 0), -0.86603, 1e-4);  // steep rafter
  CHECK_NEAR(s.structure().solver().influence(1, 0), -0.5, 1e-4);      // shallow rafter: 1 / 2.00
}

TEST(solver_pratt_matches_method_of_sections) {
  Sculpture<12, 21, 5, 5> s;
  CHECK(presets::pratt(s.truss(), 6, 1.0f, 1.0f, false));
  CHECK_EQ(s.begin(0), kConfigOk);
  const TrussSolver& solver = s.structure().solver();
  const uint8_t mid = 2;  // load point on bottom joint 3 (mid-span)

  const double bottom[6] = {0.5, 0.5, 1.0, 1.0, 0.5, 0.5};
  const double top[4] = {-1.0, -1.5, -1.5, -1.0};
  const double vertical[5] = {0.0, -0.5, 0.0, -0.5, 0.0};
  for (int i = 0; i < 6; ++i) CHECK_NEAR(solver.influence((uint8_t)i, mid), bottom[i], 1e-4);
  for (int i = 0; i < 4; ++i) CHECK_NEAR(solver.influence((uint8_t)(6 + i), mid), top[i], 1e-4);
  CHECK_NEAR(solver.influence(10, mid), -0.70711, 1e-4);  // end posts
  CHECK_NEAR(solver.influence(11, mid), -0.70711, 1e-4);
  for (int i = 0; i < 5; ++i) CHECK_NEAR(solver.influence((uint8_t)(12 + i), mid), vertical[i], 1e-4);
  // The defining property of a Pratt truss: every diagonal works in tension.
  for (int i = 0; i < 4; ++i) CHECK_NEAR(solver.influence((uint8_t)(17 + i), mid), 0.70711, 1e-4);
}

TEST(solver_howe_diagonals_work_in_compression) {
  Sculpture<12, 21, 5, 5> s;
  CHECK(presets::howe(s.truss(), 6, 1.0f, 1.0f, false));
  CHECK_EQ(s.begin(0), kConfigOk);
  for (int i = 0; i < 4; ++i) {
    CHECK_NEAR(s.structure().solver().influence((uint8_t)(17 + i), 2), -0.70711, 1e-4);
  }
}

TEST(solver_warren_matches_method_of_joints) {
  Sculpture<7, 11, 2, 2> s;
  CHECK(presets::warren(s.truss(), 3, 1.0f, 0.8660254f));
  CHECK_EQ(s.begin(0), kConfigOk);
  const TrussSolver& solver = s.structure().solver();
  // Unit load on bottom joint 1: left reaction 2/3.
  CHECK_NEAR(solver.influence(0, 0), 0.38490, 1e-4);   // bottom chord 0-1
  CHECK_NEAR(solver.influence(3, 0), -0.76980, 1e-4);  // top chord, first panel
  CHECK_NEAR(solver.influence(5, 0), -0.76980, 1e-4);  // first diagonal, up from the support
  CHECK_NEAR(solver.influence(6, 0), 0.76980, 1e-4);   // second diagonal, down to the load
}

TEST(solver_every_preset_is_in_equilibrium) {
  const std::vector<float> loads5 = {3.0f, -1.5f, 7.0f, 0.5f, 2.25f};

  Sculpture<12, 23, 5, 5> s;
  const bool braced[2] = {false, true};
  for (bool crossBrace : braced) {
    CHECK(presets::pratt(s.truss(), 6, 0.3f, 0.25f, crossBrace));
    CHECK_EQ(s.begin(0), kConfigOk);
    CHECK(worstImbalance(s.truss(), memberForces(s, loads5), loads5) < 2e-4f);
    CHECK(presets::howe(s.truss(), 6, 0.3f, 0.4f, crossBrace));
    CHECK_EQ(s.begin(0), kConfigOk);
    CHECK(worstImbalance(s.truss(), memberForces(s, loads5), loads5) < 2e-4f);
  }

  Sculpture<13, 23, 5, 5> w;
  CHECK(presets::warren(w.truss(), 6, 0.25f, 0.3f));
  CHECK_EQ(w.begin(0), kConfigOk);
  CHECK(worstImbalance(w.truss(), memberForces(w, loads5), loads5) < 2e-4f);

  Sculpture<3, 3, 2, 2> t;
  presets::triangle(t.truss(), 1.3f, 0.4f, 0.3f);
  CHECK_EQ(t.begin(0), kConfigOk);
  const std::vector<float> loads2 = {4.0f, -2.5f};
  CHECK(worstImbalance(t.truss(), memberForces(t, loads2), loads2) < 2e-4f);
}

TEST(solver_symmetric_load_gives_symmetric_forces) {
  Sculpture<12, 23, 5, 5> s;
  presets::pratt(s.truss(), 6, 0.3f, 0.3f, true);
  CHECK_EQ(s.begin(0), kConfigOk);
  const std::vector<float> forces = memberForces(s, {1.0f, 2.0f, 3.0f, 2.0f, 1.0f});
  CHECK_NEAR(forces[0], forces[5], 1e-4);    // bottom chord, outer panels
  CHECK_NEAR(forces[2], forces[3], 1e-4);    // bottom chord, centre panels
  CHECK_NEAR(forces[10], forces[11], 1e-4);  // end posts
  CHECK_NEAR(forces[18], forces[19], 1e-4);  // centre diagonals
  CHECK_NEAR(forces[21], forces[22], 1e-4);  // cross braces
}

TEST(solver_displacements_point_the_right_way) {
  Sculpture<12, 23, 5, 5, true> s;
  presets::pratt(s.truss(), 6, 1.0f, 1.0f, false);
  CHECK_EQ(s.begin(0), kConfigOk);
  const float loads[5] = {0, 0, 1.0f, 0, 0};
  s.structure().injectLoads(loads);
  s.update(1);
  float xy[24];
  CHECK(s.structure().displacements(xy));
  CHECK_NEAR(xy[0], 0.0, 1e-6);    // pinned
  CHECK_NEAR(xy[1], 0.0, 1e-6);
  CHECK_NEAR(xy[13], 0.0, 1e-6);   // roller: no vertical movement
  CHECK(xy[12] > 0.0f);            // the roller slides outwards as the bottom chord stretches
  CHECK(xy[7] < 0.0f);             // mid-span sags
  CHECK(xy[7] < xy[3] && xy[7] < xy[11]);  // most in the middle
  CHECK_NEAR(xy[3], xy[11], 1e-4); // symmetric
}

TEST(solver_detects_mechanisms) {
  Sculpture<4, 5, 1, 1> s;
  TrussModel& t = s.truss();
  // A square with no diagonal is a four-bar linkage.
  t.addJoint(0, 0);
  t.addJoint(1, 0);
  t.addJoint(1, 1);
  t.addJoint(0, 1);
  t.addMember(0, 1);
  t.addMember(1, 2);
  t.addMember(2, 3);
  t.addMember(3, 0);
  t.pin(0);
  t.roller(1);
  t.addLoad(2, 1, 0);
  CHECK_EQ(s.begin(0), kConfigUnstable);
  // One diagonal makes it a truss.
  t.addMember(0, 2);
  CHECK_EQ(s.begin(0), kConfigOk);
}

namespace {

/// How often the solver's verdict (32-bit floats) differs from the truth (64-bit, full
/// pivoting), over every preset at the given sizes: the intact truss, each member taken out
/// alone, and pairs of members one or two apart in the numbering taken out together (every
/// member up to 12 panels, every 3rd up to 20, every 7th above). `section(i)` gives member
/// i's rigidity. With `report`, every wrong verdict is printed.
struct Tally {
  int cases = 0, mechanisms = 0;
  int calledStable = 0;     ///< mechanisms the solver took for structures: no collapse shown
  int calledMechanism = 0;  ///< structures it took for mechanisms: a collapse that is not one
};

template <typename Section>
Tally verdicts(const std::vector<int>& sizes, Section section, bool report = true) {
  BigSolver big;
  TrussSolver solver(big.storage());
  Tally tally;
  for (int family = 0; family < 5; ++family) {
    for (int panels : sizes) {
      bool made = false;
      const float height = family == 0 ? 0.8f : 1.0f;
      switch (family) {
        case 0: made = presets::warren(big.model, (uint8_t)panels, 1.0f, height); break;
        case 1: made = presets::pratt(big.model, (uint8_t)panels, 1.0f, height, false); break;
        case 2: made = presets::pratt(big.model, (uint8_t)panels, 1.0f, height, true); break;
        case 3: made = presets::howe(big.model, (uint8_t)panels, 1.0f, height, false); break;
        default: made = presets::howe(big.model, (uint8_t)panels, 1.0f, height, true); break;
      }
      if (!made) continue;  // Pratt and Howe need an even number of panels, four or more
      const int m = big.model.memberCount();
      std::vector<float> rigidity((size_t)m, 1.0f);
      for (int i = 0; i < m; ++i) {
        rigidity[(size_t)i] = section(i);
        big.members[(size_t)i].rigidity = rigidity[(size_t)i];
      }
      const int stride = panels <= 12 ? 1 : (panels <= 20 ? 3 : 7);
      for (int first = -1; first < m; first += (first < 0 ? 1 : stride)) {
        for (int gap : {0, 1, 2}) {
          if (first < 0 && gap > 0) break;  // the intact truss, once
          if (gap > 0 && first + gap >= m) continue;
          std::vector<bool> broken((size_t)m, false);
          std::vector<uint8_t> bits((size_t)(m + 7) / 8, 0);
          if (first >= 0) {
            broken[(size_t)first] = true;
            bitsetAssign(bits.data(), (uint8_t)first, true);
            if (gap > 0) {
              broken[(size_t)(first + gap)] = true;
              bitsetAssign(bits.data(), (uint8_t)(first + gap), true);
            }
          }
          const bool truth = trulyStable(big.model, broken, rigidity);
          const bool verdict = solver.solve(big.model, bits.data()) == kSolveOk;
          ++tally.cases;
          if (!truth) ++tally.mechanisms;
          if (truth != verdict) {
            ++(verdict ? tally.calledStable : tally.calledMechanism);
            if (report)
              std::printf("    family %d, %d panels, broken %d+%d: truth %d, solver %d\n", family,
                          panels, first, gap, (int)truth, (int)verdict);
          }
        }
      }
    }
  }
  return tally;
}

#if ITRUSS_SOLVER_PIVOTING
const std::vector<int> kSizes = {2, 3, 4, 5, 6, 7, 8, 10, 12, 16, 20, 24, 30};
#else
// Built with ITRUSS_SOLVER_PIVOTING 0, as on the boards with 2 KB of RAM, the solver does
// without pivoting; the tests cover what fits such a board, and much more: up to eight
// panels, seventeen joints.
const std::vector<int> kSizes = {2, 3, 4, 5, 6, 7, 8};
#endif

}  // namespace

TEST(solver_tells_a_mechanism_from_a_structure_at_every_size) {
  // The question behind every collapse. Before the solver pivoted, it called a bridge of
  // eight panels or more "stable" with its top chord gone. First with every member alike,
  // then with chords, posts and braces of different sections, up to 17 : 1.
  const float sections[5] = {1.0f, 3.0f, 0.5f, 5.0f, 0.3f};
  const Tally alike = verdicts(kSizes, [](int) { return 1.0f; });
  const Tally mixed = verdicts(kSizes, [&](int i) { return sections[(i * 7 + 3) % 5]; });
  const int cases = alike.cases + mixed.cases;
  const int mechanisms = alike.mechanisms + mixed.mechanisms;
#if ITRUSS_SOLVER_PIVOTING
  CHECK(cases > 5000);
  CHECK(mechanisms > 4000 && cases - mechanisms > 200);  // plenty of both kinds
#else
  CHECK(cases > 1500);
  CHECK(mechanisms > 1000 && cases - mechanisms > 100);
#endif
  CHECK_EQ(alike.calledStable + alike.calledMechanism, 0);
  CHECK_EQ(mixed.calledStable + mixed.calledMechanism, 0);
}

TEST(solver_copes_with_members_of_very_different_sections) {
  // How far apart may the members' rigidities (E x A) be? A third of the members a hundred
  // times stiffer than the rest: every verdict still right, at every size.
  const Tally hundred =
      verdicts(kSizes, [](int i) { return (i * 7 + 3) % 3 == 0 ? 100.0f : 1.0f; });
  CHECK(hundred.cases > 1000);
  CHECK_EQ(hundred.calledStable + hundred.calledMechanism, 0);
#if ITRUSS_SOLVER_PIVOTING
  // A thousand times: the largest bridges (20 to 30 panels) start to be taken for
  // mechanisms when they are not; begin() then reports kConfigUnstable for the intact
  // truss. The error only ever goes that way: a real mechanism is never taken for a
  // structure, so a collapse is never missed.
  const Tally thousand =
      verdicts(kSizes, [](int i) { return (i * 7 + 3) % 3 == 0 ? 1000.0f : 1.0f; }, false);
  CHECK_EQ(thousand.calledStable, 0);
  CHECK(thousand.calledMechanism > 0);  // the limit is real: keep the docs honest about it
#endif
}

TEST(solver_pivoting_does_not_change_the_answers) {
  // The factorisation reorders the unknowns behind the scenes. Forces and displacements of
  // a bridge with supports in the middle of the numbering, loads everywhere and members of
  // different stiffness must come out as before: in equilibrium, and symmetric.
  Sculpture<12, 23, 5, 5, true> s;
  presets::pratt(s.truss(), 6, 1.0f, 1.2f, true);
  CHECK_EQ(s.begin(0), kConfigOk);
  const std::vector<float> loads = {3.0f, -1.0f, 7.0f, 2.5f, 4.0f};
  const std::vector<float> forces = memberForces(s, loads);
  CHECK(worstImbalance(s.truss(), forces, loads) < 2e-4f);

  std::vector<float> xy(24);
  const std::vector<float> centre = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
  CHECK(s.structure().solver().displacements(centre.data(), xy.data()));
  CHECK(xy[2 * 3 + 1] < 0.0f);                          // mid-span goes down
  CHECK_NEAR(xy[2 * 2 + 1], xy[2 * 4 + 1], 1e-4);       // symmetrically
  CHECK_NEAR(xy[1], 0.0, 1e-7);                         // the pin does not move
  CHECK_NEAR(xy[2 * 6 + 1], 0.0, 1e-7);                 // the roller only sideways
  CHECK(xy[2 * 6] > 0.0f);
}

TEST(solver_needs_enough_supports) {
  Sculpture<3, 3, 2, 2> s;
  presets::equilateralTriangle(s.truss(), 1.0f);
  s.truss().setFixity(0, kFree);
  CHECK_EQ(s.begin(0), kConfigUnstable);  // only the roller is left
  s.truss().setFixity(0, kFixY);
  CHECK_EQ(s.begin(0), kConfigUnstable);  // two rollers: free to slide sideways
  s.truss().pin(0);
  CHECK_EQ(s.begin(0), kConfigOk);
}

TEST(solver_reports_missing_storage_as_configuration_error) {
  Sculpture<3, 3, 2, 2> s;
  CHECK_EQ(s.begin(0), kConfigEmpty);  // nothing described yet
}

TEST(solver_broken_members_carry_nothing_and_redundancy_keeps_it_standing) {
  Sculpture<12, 23, 5, 5> s;
  presets::pratt(s.truss(), 6, 1.0f, 1.0f, true);
  CHECK_EQ(s.begin(0), kConfigOk);
  SolverStorage storage;
  float factor[300], vec[24], influence[23 * 5];
  uint8_t dofMap[24];
  storage.factor = factor;
  storage.factorCapacity = 300;
  storage.vector = vec;
  storage.dofMap = dofMap;
  storage.dofCapacity = 24;
  storage.memberInfluence = influence;
  storage.memberInfluenceCapacity = 23 * 5;
  storage.jointInfluence = nullptr;
  storage.jointInfluenceCapacity = 0;
  TrussSolver solver(storage);

  uint8_t broken[3] = {0, 0, 0};
  // Intact: the two diagonals of a braced panel share its shear.
  CHECK_EQ(solver.solve(s.truss(), broken), kSolveOk);
  const float shared = solver.influence(18, 2);
  CHECK(shared > 0.05f && shared < 0.70f);

  // Break the tension diagonal of the left centre panel: its partner takes all of it.
  bitsetAssign(broken, 18, true);
  CHECK_EQ(solver.solve(s.truss(), broken), kSolveOk);
  CHECK_NEAR(solver.influence(18, 2), 0.0, 1e-6);
  CHECK_NEAR(solver.influence(21, 2), -0.70711, 1e-3);

  // Break the partner too: the panel has no diagonal left.
  bitsetAssign(broken, 21, true);
  CHECK_EQ(solver.solve(s.truss(), broken), kSolveUnstable);
  CHECK_NEAR(solver.influence(0, 2), 0.0, 1e-6);  // an unstable structure reports no forces
}

// ---- estimator ---------------------------------------------------------------------------

TEST(estimator_two_cells_recover_the_load_and_the_third_member) {
  Sculpture<3, 3, 2, 2> s;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.addMemberSensor(2);  // left rafter
  s.addMemberSensor(1);  // right rafter
  CHECK_EQ(s.begin(0), kConfigOk);
  s.behavior().smoothingMs = 0;

  // Somebody pushes 10 down and 3 sideways. What the two cells would read:
  const float down = 10.0f, side = 3.0f;
  s.structure().setSensor(0, -0.57735f * down + 1.0f * side);
  s.structure().setSensor(1, -0.57735f * down - 1.0f * side);
  s.update(0);
  s.update(10);

  CHECK_NEAR(s.structure().load(0), down, 1e-3);
  CHECK_NEAR(s.structure().load(1), side, 1e-3);
  // The tie has no sensor; its force is inferred.
  CHECK_NEAR(s.structure().member(0).force, 0.28868 * down + 0.5 * side, 1e-3);
}

TEST(estimator_redundant_cells_average_out_noise) {
  Sculpture<3, 3, 2, 3> s;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.addMemberSensor(0);
  s.addMemberSensor(1);
  s.addMemberSensor(2);
  CHECK_EQ(s.begin(0), kConfigOk);
  s.behavior().smoothingMs = 0;

  const float down = 8.0f;
  // Consistent readings plus an error on each cell.
  s.structure().setSensor(0, 0.28868f * down + 0.05f);
  s.structure().setSensor(1, -0.57735f * down - 0.05f);
  s.structure().setSensor(2, -0.57735f * down + 0.05f);
  s.update(0);
  s.update(10);
  CHECK_NEAR(s.structure().load(0), down, 0.12);
  CHECK_NEAR(s.structure().load(1), 0.0, 0.12);
}

TEST(estimator_rejects_layouts_that_cannot_see_the_loads) {
  // One cell cannot separate a downward push from a sideways one.
  Sculpture<3, 3, 2, 2> one;
  presets::equilateralTriangle(one.truss(), 0.5f);
  one.addMemberSensor(1);
  CHECK_EQ(one.begin(0), kConfigUnobservable);

  // Five load points, four hanger cells.
  Sculpture<12, 23, 5, 5> bridge;
  presets::pratt(bridge.truss(), 6, 1.0f, 1.0f, true);
  for (uint8_t k = 0; k < 4; ++k) bridge.addLoadSensor(k);
  CHECK_EQ(bridge.begin(0), kConfigUnobservable);

  // The tie and the right rafter meet at the roller, where no load acts: the horizontal
  // balance of that joint ties one force to the other (tie = -0.5 x rafter), so these two
  // cells are one measurement, not two. The left rafter is the one that cannot be spared.
  Sculpture<3, 3, 2, 2> twins;
  presets::equilateralTriangle(twins.truss(), 0.5f);
  twins.addMemberSensor(0);
  twins.addMemberSensor(1);
  CHECK_EQ(twins.begin(0), kConfigUnobservable);
}

TEST(structure_names_what_is_wrong_with_a_description) {
  // A sensor that points at a member that does not exist.
  Sculpture<3, 3, 2, 2> bad;
  presets::equilateralTriangle(bad.truss(), 0.5f);
  bad.addMemberSensor(1);
  bad.addMemberSensor(9);
  CHECK_EQ(bad.begin(0), kConfigBadSensor);

  // ... or at a load point that does not exist.
  Sculpture<3, 3, 2, 2> worse;
  presets::equilateralTriangle(worse.truss(), 0.5f);
  worse.addLoadSensor(0);
  worse.addLoadSensor(2);
  CHECK_EQ(worse.begin(0), kConfigBadSensor);

  // Every joint held: nothing can move, so there is nothing to solve. That is not a
  // mechanism, and must not be reported as one.
  Sculpture<3, 3, 2, 2> rigid;
  presets::equilateralTriangle(rigid.truss(), 0.5f);
  for (uint8_t j = 0; j < 3; ++j) rigid.truss().pin(j);
  CHECK_EQ(rigid.begin(0), kConfigEmpty);
}

TEST(estimator_mixes_hanger_cells_and_member_cells) {
  Sculpture<12, 21, 5, 5> s;
  presets::pratt(s.truss(), 6, 1.0f, 1.0f, false);
  // Hanger cells on three of the five load points; the other two loads have to be worked
  // out from two cells built into members: a bottom chord and a vertical.
  s.addLoadSensor(0);
  s.addLoadSensor(2);
  s.addLoadSensor(4);
  s.addMemberSensor(2);
  s.addMemberSensor(13);
  CHECK_EQ(s.begin(0), kConfigOk);
  s.behavior().smoothingMs = 0;

  const std::vector<float> truth = {2.0f, 5.0f, 1.0f, 4.0f, 3.0f};
  const std::vector<float> forces = memberForces(s, truth);
  s.structure().setSensor(0, truth[0]);
  s.structure().setSensor(1, truth[2]);
  s.structure().setSensor(2, truth[4]);
  s.structure().setSensor(3, forces[2]);
  s.structure().setSensor(4, forces[13]);
  s.update(0);
  s.update(10);
  for (uint8_t k = 0; k < 5; ++k) CHECK_NEAR(s.structure().load(k), truth[k], 2e-3);
  for (uint8_t m = 0; m < 21; ++m) CHECK_NEAR(s.structure().member(m).force, forces[m], 3e-3);
}

TEST(estimator_notices_sensors_that_duplicate_each_other) {
  // The right number of sensors is not enough: these two verticals both respond only to
  // the *difference* of the two unmeasured loads, so their sum can never be found.
  Sculpture<12, 21, 5, 5> s;
  presets::pratt(s.truss(), 6, 1.0f, 1.0f, false);
  s.addLoadSensor(0);
  s.addLoadSensor(2);
  s.addLoadSensor(4);
  s.addMemberSensor(13);
  s.addMemberSensor(15);
  CHECK_EQ(s.begin(0), kConfigUnobservable);
}

TEST(estimator_survives_losing_a_redundant_cell_and_faults_when_blind) {
  Sculpture<3, 3, 2, 3> s;
  fakes::EventLog log;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.addMemberSensor(0);
  s.addMemberSensor(1);
  s.addMemberSensor(2);
  CHECK_EQ(s.begin(0), kConfigOk);
  s.structure().addListener(&log);
  s.behavior().smoothingMs = 0;
  const float down = 6.0f;

  // Cell 0 dies: two cells still determine the two loads.
  s.structure().setSensor(0, 0.0f, false);
  s.structure().setSensor(1, -0.57735f * down);
  s.structure().setSensor(2, -0.57735f * down);
  s.update(10);
  s.update(20);
  CHECK_EQ(log.count(kEventSensorLost), 1);
  CHECK(s.structure().state() != kStateFault);
  CHECK_NEAR(s.structure().load(0), down, 1e-3);
  CHECK_NEAR(s.structure().member(0).force, 0.28868 * down, 1e-3);

  // A second one dies: now the loads cannot be told apart.
  s.structure().setSensor(1, 0.0f, false);
  s.update(30);
  CHECK_EQ(s.structure().state(), kStateFault);
  CHECK_EQ(log.count(kEventFault), 1);
  CHECK_NEAR(s.structure().member(2).force, 0.0, 1e-6);  // shows nothing rather than nonsense

  // It comes back.
  s.structure().setSensor(1, -0.57735f * down, true);
  s.update(40);
  s.update(50);
  CHECK(s.structure().state() != kStateFault);
  CHECK_EQ(log.count(kEventFaultCleared), 1);
  CHECK_NEAR(s.structure().load(0), down, 1e-3);
}
