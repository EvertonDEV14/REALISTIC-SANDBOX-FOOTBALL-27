#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "career/Career.hpp"

namespace rsf {

// Double round-robin (circle method). Each club plays every other club home
// and away; home/away alternates as much as possible. `seed` shuffles the
// order so each career gets its own calendar. Rounds are spread between
// `start` and `end`, preferring weekend dates.
std::vector<Fixture> generateDoubleRoundRobin(const std::vector<std::string>& clubIds, uint64_t seed, const Date& start,
                                              const Date& end);

}  // namespace rsf
