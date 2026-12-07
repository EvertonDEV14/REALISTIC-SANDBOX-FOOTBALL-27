#pragma once
// Minimal self-contained test framework (no external dependency).
#include <cstdio>
#include <filesystem>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace rsftest {

struct TestCase {
  const char* name;
  std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> r;
  return r;
}

struct Registrar {
  Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

struct Failure {
  std::string message;
};

inline int& failures() {
  static int f = 0;
  return f;
}

inline int& checks() {
  static int c = 0;
  return c;
}

// Repository root (passed with --root) so tests can read data/.
inline std::filesystem::path& root() {
  static std::filesystem::path r = std::filesystem::current_path();
  return r;
}

// Fresh temporary directory per call.
std::filesystem::path tempDir(const std::string& name);

template <class A, class B>
std::string describe(const A& a, const B& b) {
  std::ostringstream os;
  os << "valor: " << a << " | esperado: " << b;
  return os.str();
}

}  // namespace rsftest

#define RSF_CONCAT2(a, b) a##b
#define RSF_CONCAT(a, b) RSF_CONCAT2(a, b)
#define TEST_CASE(name)                                                                   \
  static void RSF_CONCAT(rsf_test_fn_, __LINE__)();                                       \
  static rsftest::Registrar RSF_CONCAT(rsf_test_reg_, __LINE__)(name, RSF_CONCAT(rsf_test_fn_, __LINE__)); \
  static void RSF_CONCAT(rsf_test_fn_, __LINE__)()

#define CHECK(...)                                                                   \
  do {                                                                               \
    ++rsftest::checks();                                                             \
    if (!(__VA_ARGS__)) {                                                            \
      ++rsftest::failures();                                                         \
      std::printf("    FALHOU %s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__);       \
    }                                                                                \
  } while (0)

#define CHECK_EQ(a, b)                                                                                   \
  do {                                                                                                   \
    ++rsftest::checks();                                                                                 \
    auto&& rsf_a = (a);                                                                                  \
    auto&& rsf_b = (b);                                                                                  \
    if (!(rsf_a == rsf_b)) {                                                                             \
      ++rsftest::failures();                                                                             \
      std::printf("    FALHOU %s:%d: %s == %s (%s)\n", __FILE__, __LINE__, #a, #b,                       \
                  rsftest::describe(rsf_a, rsf_b).c_str());                                              \
    }                                                                                                    \
  } while (0)

#define REQUIRE(...)                                                                             \
  do {                                                                                           \
    ++rsftest::checks();                                                                         \
    if (!(__VA_ARGS__)) {                                                                        \
      ++rsftest::failures();                                                                     \
      throw rsftest::Failure{std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " + #__VA_ARGS__}; \
    }                                                                                            \
  } while (0)
