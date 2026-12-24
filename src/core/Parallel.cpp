#include "core/Parallel.hpp"

#include <algorithm>
#include <atomic>
#include <system_error>
#include <thread>
#include <vector>

namespace rsf {

void inParallel(int count, const std::function<void(int, int)>& work) {
  if (count <= 0) return;
#if defined(__EMSCRIPTEN__)
  work(0, count);
#else
  static const int kMost = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 8);
  const int helpers = std::min(kMost, count) - 1;
  if (helpers <= 0) {
    work(0, count);
    return;
  }
  // (small parts, taken one after another: some rows are more work than others)
  const int step = std::max(1, count / (8 * (helpers + 1)));
  std::atomic<int> next{0};
  auto run = [&] {
    for (int first = next.fetch_add(step); first < count; first = next.fetch_add(step)) work(first, std::min(count, first + step));
  };
  std::vector<std::thread> threads;
  threads.reserve(static_cast<size_t>(helpers));
  try {
    for (int i = 0; i < helpers; ++i) threads.emplace_back(run);
  } catch (const std::system_error&) {
    // (as many as there are: the rest of the work is done here)
  }
  run();
  for (std::thread& t : threads) t.join();
#endif
}

}  // namespace rsf
