#include "career/Fixtures.hpp"

#include <algorithm>

#include "core/Random.hpp"

namespace rsf {

std::vector<Fixture> generateDoubleRoundRobin(const std::vector<std::string>& clubIds, uint64_t seed, const Date& start,
                                              const Date& end) {
  std::vector<std::string> teams = clubIds;
  Rng rng(seed);
  rng.shuffle(teams);
  if (teams.size() % 2) teams.push_back("");  // bye
  const int n = static_cast<int>(teams.size());
  if (n < 2) return {};
  const int roundsHalf = n - 1, total = roundsHalf * 2;

  // Round dates: evenly spaced, moved to the following Saturday/Sunday,
  // first and last rounds on the official dates.
  std::vector<Date> dates(static_cast<size_t>(total));
  int span = std::max(total, end.toDays() - start.toDays());
  int prev = start.toDays() - 1;
  for (int r = 0; r < total; ++r) {
    int d = start.toDays() + static_cast<int>(static_cast<long long>(span) * r / (total - 1));
    if (r > 0 && r < total - 1) {
      Date dd = Date::fromDays(d);
      int wd = dd.weekday();  // 5 = Saturday, 6 = Sunday
      if (wd < 5) d += 5 - wd;
    }
    if (d <= prev) d = prev + 1;
    prev = d;
    dates[static_cast<size_t>(r)] = Date::fromDays(d);
  }

  std::vector<Fixture> out;
  std::vector<int> idx(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) idx[static_cast<size_t>(i)] = i;
  for (int r = 0; r < roundsHalf; ++r) {
    for (int k = 0; k < n / 2; ++k) {
      int a = idx[static_cast<size_t>(k)], b = idx[static_cast<size_t>(n - 1 - k)];
      // Alternate home advantage; the fixed team swaps every round.
      bool swap = (k == 0) ? (r % 2 == 1) : (k % 2 == 1);
      int home = swap ? b : a, away = swap ? a : b;
      if (teams[static_cast<size_t>(home)].empty() || teams[static_cast<size_t>(away)].empty()) continue;
      Fixture f;
      f.round = r + 1;
      f.date = dates[static_cast<size_t>(r)];
      f.homeId = teams[static_cast<size_t>(home)];
      f.awayId = teams[static_cast<size_t>(away)];
      out.push_back(f);
    }
    // Rotate all but the first element.
    int last = idx.back();
    for (int i = n - 1; i > 1; --i) idx[static_cast<size_t>(i)] = idx[static_cast<size_t>(i - 1)];
    idx[1] = last;
  }
  size_t firstHalf = out.size();
  for (size_t i = 0; i < firstHalf; ++i) {
    Fixture f = out[i];
    std::swap(f.homeId, f.awayId);
    f.round += roundsHalf;
    f.date = dates[static_cast<size_t>(f.round - 1)];
    out.push_back(f);
  }
  return out;
}

}  // namespace rsf
