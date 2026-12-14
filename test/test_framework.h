// Minimal self-contained test framework (no external dependencies, so the
// tests build anywhere CMake and a C++17 compiler exist, including CI).
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace tf {

struct TestCase {
  const char* category;
  const char* name;
  void (*fn)();
};

std::vector<TestCase>& registry();
void reportFailure(const char* file, int line, const std::string& msg);
int failuresInCurrentTest();

struct Registrar {
  Registrar(const char* category, const char* name, void (*fn)()) {
    registry().push_back(TestCase{category, name, fn});
  }
};

// Global options set by the runner.
bool updateGolden();
const char* goldenDir();
const char* outputDir();

}  // namespace tf

#define TF_CONCAT2(a, b) a##b
#define TF_CONCAT(a, b) TF_CONCAT2(a, b)

#define TEST_CASE(category, name)                                                  \
  static void name();                                                              \
  static tf::Registrar TF_CONCAT(tf_reg_, name)(category, #name, &name);           \
  static void name()

#define CHECK(cond)                                                                \
  do {                                                                             \
    if (!(cond)) tf::reportFailure(__FILE__, __LINE__, "CHECK(" #cond ")");        \
  } while (0)

#define CHECK_MSG(cond, ...)                                                       \
  do {                                                                             \
    if (!(cond)) {                                                                 \
      char tf_buf_[256];                                                           \
      std::snprintf(tf_buf_, sizeof(tf_buf_), __VA_ARGS__);                        \
      tf::reportFailure(__FILE__, __LINE__, std::string("CHECK(" #cond ") ") + tf_buf_); \
    }                                                                              \
  } while (0)

#define CHECK_NEAR(a, b, eps)                                                      \
  do {                                                                             \
    double tf_a_ = static_cast<double>(a), tf_b_ = static_cast<double>(b);         \
    if (!(std::fabs(tf_a_ - tf_b_) <= static_cast<double>(eps))) {                 \
      char tf_buf_[200];                                                           \
      std::snprintf(tf_buf_, sizeof(tf_buf_), "CHECK_NEAR(%s, %s): %g vs %g (eps %g)", #a, #b, \
                    tf_a_, tf_b_, static_cast<double>(eps));                       \
      tf::reportFailure(__FILE__, __LINE__, tf_buf_);                              \
    }                                                                              \
  } while (0)

#define REQUIRE(cond)                                                              \
  do {                                                                             \
    if (!(cond)) {                                                                 \
      tf::reportFailure(__FILE__, __LINE__, "REQUIRE(" #cond ")");                 \
      return;                                                                      \
    }                                                                              \
  } while (0)
