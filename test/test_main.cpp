// Test runner: robot_eyes_tests [unit|integration|rendering|regression|all]
//                               [-k substring] [--update-golden]
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <new>

#include "test_framework.h"

// ---- allocation counting (used by the soak test to prove the main loop does
// ---- not allocate) --------------------------------------------------------
std::atomic<long long> g_allocationCount{0};

void* operator new(std::size_t n) {
  g_allocationCount.fetch_add(1, std::memory_order_relaxed);
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
  g_allocationCount.fetch_add(1, std::memory_order_relaxed);
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace tf {

namespace {
int g_currentFailures = 0;
bool g_updateGolden = false;
}  // namespace

std::vector<TestCase>& registry() {
  static std::vector<TestCase> r;
  return r;
}

void reportFailure(const char* file, int line, const std::string& msg) {
  ++g_currentFailures;
  const char* base = std::strrchr(file, '/');
  const char* base2 = std::strrchr(file, '\\');
  if (base2 > base) base = base2;
  std::printf("    FAIL %s:%d: %s\n", base ? base + 1 : file, line, msg.c_str());
}

int failuresInCurrentTest() { return g_currentFailures; }
bool updateGolden() { return g_updateGolden; }
const char* goldenDir() { return ROBOTEYES_GOLDEN_DIR; }
const char* outputDir() { return ROBOTEYES_OUTPUT_DIR; }

}  // namespace tf

int main(int argc, char** argv) {
  const char* category = "all";
  const char* filter = nullptr;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--update-golden") == 0) tf::g_updateGolden = true;
    else if (std::strcmp(argv[i], "-k") == 0 && i + 1 < argc) filter = argv[++i];
    else category = argv[i];
  }
  int run = 0, failed = 0;
  for (const tf::TestCase& t : tf::registry()) {
    if (std::strcmp(category, "all") != 0 && std::strcmp(category, t.category) != 0) continue;
    if (filter && !std::strstr(t.name, filter)) continue;
    tf::g_currentFailures = 0;
    auto t0 = std::chrono::steady_clock::now();
    t.fn();
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ++run;
    if (tf::g_currentFailures) {
      ++failed;
      std::printf("[FAIL] %s/%s (%.0f ms)\n", t.category, t.name, ms);
    } else {
      std::printf("[ ok ] %s/%s (%.0f ms)\n", t.category, t.name, ms);
    }
  }
  std::printf("\n%d tests, %d failed\n", run, failed);
  if (run == 0) {
    std::printf("no tests matched '%s'\n", category);
    return 1;
  }
  return failed ? 1 : 0;
}
