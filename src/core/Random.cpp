#include "core/Random.hpp"

#include <chrono>
#include <cstdio>
#include <random>

namespace rsf {

uint64_t hashString(std::string_view s) {
  uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ull;
  }
  return h;
}

std::string makeUniqueId(std::string_view prefix) {
  static uint64_t counter = 0;
  std::random_device rd;
  uint64_t seed = (static_cast<uint64_t>(rd()) << 32) ^ rd();
  seed ^= static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
  seed ^= ++counter * 0x9E3779B97F4A7C15ull;
  Rng rng(seed);
  uint64_t v = rng.next();
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%012llx", static_cast<unsigned long long>(v & 0xFFFFFFFFFFFFull));
  std::string out(prefix);
  if (!out.empty()) out.push_back('-');
  out += buf;
  return out;
}

}  // namespace rsf
