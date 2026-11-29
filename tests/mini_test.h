/**
 * @file mini_test.h
 * @brief A unit-test harness in one header, so the suite builds with nothing but a C++ compiler.
 *
 *   TEST(solver_triangle) {
 *     CHECK(x == 3);
 *     CHECK_NEAR(force, -0.5774, 1e-3);
 *   }
 *
 * Run all tests:            ./itruss_tests
 * Run tests by substring:   ./itruss_tests solver
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_TESTS_MINI_TEST_H
#define ITRUSS_TESTS_MINI_TEST_H

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace mini_test {

struct Case {
  const char* name;
  void (*run)();
};

inline std::vector<Case>& cases() {
  static std::vector<Case> all;
  return all;
}

struct Registrar {
  Registrar(const char* name, void (*run)()) { cases().push_back(Case{name, run}); }
};

struct State {
  int checks = 0;
  int failures = 0;
  int failuresInCase = 0;
};

inline State& state() {
  static State s;
  return s;
}

inline void fail(const char* file, int line, const std::string& message) {
  ++state().failures;
  ++state().failuresInCase;
  if (state().failuresInCase <= 8) std::printf("    %s:%d: %s\n", file, line, message.c_str());
}

inline int runAll(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int ran = 0;
  int failedCases = 0;
  for (const Case& c : cases()) {
    if (filter != nullptr && std::strstr(c.name, filter) == nullptr) continue;
    state().failuresInCase = 0;
    c.run();
    ++ran;
    if (state().failuresInCase != 0) {
      ++failedCases;
      std::printf("[FAIL] %s (%d failed checks)\n", c.name, state().failuresInCase);
    } else {
      std::printf("[ ok ] %s\n", c.name);
    }
  }
  std::printf("\n%d test cases, %d checks, %d failed cases\n", ran, state().checks, failedCases);
  return failedCases == 0 ? 0 : 1;
}

}  // namespace mini_test

#define TEST(name)                                                              \
  static void test_##name();                                                    \
  static mini_test::Registrar registrar_##name(#name, &test_##name);            \
  static void test_##name()

#define CHECK(condition)                                                        \
  do {                                                                          \
    ++mini_test::state().checks;                                                \
    if (!(condition)) mini_test::fail(__FILE__, __LINE__, "CHECK(" #condition ")"); \
  } while (0)

#define CHECK_EQ(actual, expected)                                              \
  do {                                                                          \
    ++mini_test::state().checks;                                                \
    const long long a_ = (long long)(actual);                                   \
    const long long e_ = (long long)(expected);                                 \
    if (a_ != e_) {                                                             \
      mini_test::fail(__FILE__, __LINE__,                                       \
                      std::string(#actual " == " #expected ": got ") + std::to_string(a_) + \
                          ", expected " + std::to_string(e_));                  \
    }                                                                           \
  } while (0)

#define CHECK_NEAR(actual, expected, tolerance)                                 \
  do {                                                                          \
    ++mini_test::state().checks;                                                \
    const double a_ = (double)(actual);                                         \
    const double e_ = (double)(expected);                                       \
    if (!(std::fabs(a_ - e_) <= (double)(tolerance))) {                         \
      mini_test::fail(__FILE__, __LINE__,                                       \
                      std::string(#actual " ~ " #expected ": got ") + std::to_string(a_) + \
                          ", expected " + std::to_string(e_));                  \
    }                                                                           \
  } while (0)

#endif  // ITRUSS_TESTS_MINI_TEST_H
