#include "teams/Formation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace rsf {

namespace {
using P = Pos;
std::vector<Formation> buildFormations() {
  std::vector<Formation> f;
  const FormationSlot gk{P::GK, 0.50f, 0.06f};
  const FormationSlot lb{P::LB, 0.13f, 0.28f}, lcb{P::CB, 0.37f, 0.22f}, rcb{P::CB, 0.63f, 0.22f}, rb{P::RB, 0.87f, 0.28f};
  f.push_back({"4-3-3", "4-3-3", {{gk, lb, lcb, rcb, rb,
                                    {P::CM, 0.28f, 0.48f}, {P::CDM, 0.50f, 0.41f}, {P::CM, 0.72f, 0.48f},
                                    {P::LW, 0.17f, 0.75f}, {P::ST, 0.50f, 0.82f}, {P::RW, 0.83f, 0.75f}}}});
  f.push_back({"4-4-2", "4-4-2", {{gk, lb, lcb, rcb, rb,
                                    {P::LM, 0.13f, 0.54f}, {P::CM, 0.38f, 0.48f}, {P::CM, 0.62f, 0.48f}, {P::RM, 0.87f, 0.54f},
                                    {P::ST, 0.38f, 0.80f}, {P::ST, 0.62f, 0.80f}}}});
  f.push_back({"4-2-3-1", "4-2-3-1", {{gk, lb, lcb, rcb, rb,
                                        {P::CDM, 0.38f, 0.41f}, {P::CDM, 0.62f, 0.41f},
                                        {P::LM, 0.16f, 0.63f}, {P::CAM, 0.50f, 0.63f}, {P::RM, 0.84f, 0.63f},
                                        {P::ST, 0.50f, 0.83f}}}});
  f.push_back({"4-1-2-1-2", "4-1-2-1-2 (losango)", {{gk, lb, lcb, rcb, rb,
                                                      {P::CDM, 0.50f, 0.39f}, {P::CM, 0.29f, 0.52f}, {P::CM, 0.71f, 0.52f},
                                                      {P::CAM, 0.50f, 0.65f},
                                                      {P::ST, 0.38f, 0.83f}, {P::ST, 0.62f, 0.83f}}}});
  f.push_back({"3-5-2", "3-5-2", {{gk, {P::CB, 0.27f, 0.23f}, {P::CB, 0.50f, 0.20f}, {P::CB, 0.73f, 0.23f},
                                    {P::LWB, 0.10f, 0.46f}, {P::CM, 0.32f, 0.51f}, {P::CDM, 0.50f, 0.41f}, {P::CM, 0.68f, 0.51f},
                                    {P::RWB, 0.90f, 0.46f},
                                    {P::ST, 0.38f, 0.81f}, {P::ST, 0.62f, 0.81f}}}});
  f.push_back({"3-4-3", "3-4-3", {{gk, {P::CB, 0.27f, 0.23f}, {P::CB, 0.50f, 0.20f}, {P::CB, 0.73f, 0.23f},
                                    {P::LM, 0.12f, 0.50f}, {P::CM, 0.38f, 0.46f}, {P::CM, 0.62f, 0.46f}, {P::RM, 0.88f, 0.50f},
                                    {P::LW, 0.19f, 0.76f}, {P::ST, 0.50f, 0.83f}, {P::RW, 0.81f, 0.76f}}}});
  f.push_back({"5-3-2", "5-3-2", {{gk, {P::LWB, 0.08f, 0.33f}, {P::CB, 0.29f, 0.22f}, {P::CB, 0.50f, 0.20f},
                                    {P::CB, 0.71f, 0.22f}, {P::RWB, 0.92f, 0.33f},
                                    {P::CM, 0.28f, 0.51f}, {P::CM, 0.50f, 0.46f}, {P::CM, 0.72f, 0.51f},
                                    {P::ST, 0.38f, 0.81f}, {P::ST, 0.62f, 0.81f}}}});
  f.push_back({"4-5-1", "4-5-1", {{gk, lb, lcb, rcb, rb,
                                    {P::LM, 0.12f, 0.57f}, {P::CM, 0.33f, 0.49f}, {P::CDM, 0.50f, 0.41f}, {P::CM, 0.67f, 0.49f},
                                    {P::RM, 0.88f, 0.57f}, {P::ST, 0.50f, 0.82f}}}});
  return f;
}

// Minimum-cost assignment of n rows to m >= n columns (Hungarian algorithm).
std::vector<int> hungarian(const std::vector<std::vector<int>>& cost, int n, int m) {
  const int INF = std::numeric_limits<int>::max() / 4;
  std::vector<int> u(n + 1), v(m + 1), p(m + 1), way(m + 1);
  for (int i = 1; i <= n; ++i) {
    p[0] = i;
    int j0 = 0;
    std::vector<int> minv(m + 1, INF);
    std::vector<char> used(m + 1, false);
    do {
      used[j0] = true;
      int i0 = p[j0], delta = INF, j1 = 0;
      for (int j = 1; j <= m; ++j) {
        if (used[j]) continue;
        int cur = cost[i0 - 1][j - 1] - u[i0] - v[j];
        if (cur < minv[j]) {
          minv[j] = cur;
          way[j] = j0;
        }
        if (minv[j] < delta) {
          delta = minv[j];
          j1 = j;
        }
      }
      for (int j = 0; j <= m; ++j) {
        if (used[j]) {
          u[p[j]] += delta;
          v[j] -= delta;
        } else {
          minv[j] -= delta;
        }
      }
      j0 = j1;
    } while (p[j0] != 0);
    do {
      int j1 = way[j0];
      p[j0] = p[j1];
      j0 = j1;
    } while (j0);
  }
  std::vector<int> rowToCol(n, -1);
  for (int j = 1; j <= m; ++j)
    if (p[j] > 0) rowToCol[p[j] - 1] = j - 1;
  return rowToCol;
}
}  // namespace

std::vector<int> minCostAssignment(const std::vector<std::vector<int>>& cost, int rows, int cols) {
  if (rows <= 0 || cols < rows) return std::vector<int>(static_cast<size_t>(std::max(0, rows)), -1);
  return hungarian(cost, rows, cols);
}

const std::vector<Formation>& formations() {
  static const std::vector<Formation> f = buildFormations();
  return f;
}

const Formation& formationById(std::string_view id) {
  for (const auto& f : formations())
    if (f.id == id) return f;
  return formations().front();
}

std::array<FormationSlot, 11> lineupSlots(const Lineup& l) {
  std::array<FormationSlot, 11> slots = formationById(l.formationId).slots;
  if (l.shape.size() == slots.size())
    for (size_t s = 1; s < slots.size(); ++s) slots[s] = l.shape[s];
  return slots;
}

int ratingInSlot(const Player& p, Pos slot) {
  int base = p.overallAt(slot);
  if (p.playsAt(slot)) return base;
  bool gkSlot = slot == Pos::GK, gkPlayer = p.isGoalkeeper();
  if (gkSlot != gkPlayer) return std::max(1, base - 25);
  if (posLine(slot) == posLine(p.mainPos())) return std::max(1, base - 3);
  // Wide midfielders and wingers are interchangeable to a degree.
  auto wide = [](Pos x) { return x == Pos::RM || x == Pos::LM || x == Pos::RW || x == Pos::LW; };
  if (wide(slot) && wide(p.mainPos())) return std::max(1, base - 3);
  return std::max(1, base - 8);
}

Lineup autoLineup(const std::vector<Player>& squad, const Formation& f, int benchSize) {
  Lineup l;
  l.formationId = f.id;
  l.starters.fill(-1);
  const int n = 11, m = static_cast<int>(squad.size());
  if (m == 0) return l;
  if (m >= n) {
    std::vector<std::vector<int>> cost(n, std::vector<int>(m));
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < m; ++j) {
        // Prefer the true position on ties, then the better overall.
        int r = ratingInSlot(squad[j], f.slots[i].pos) * 4 + (squad[j].playsAt(f.slots[i].pos) ? 2 : 0);
        cost[i][j] = 400 - r;
      }
    auto assign = hungarian(cost, n, m);
    for (int i = 0; i < n; ++i) l.starters[i] = assign[i];
  } else {
    // Not enough players: fill greedily, leaving the remaining slots empty.
    std::vector<bool> used(m, false);
    for (int i = 0; i < n; ++i) {
      int best = -1, bestR = -1;
      for (int j = 0; j < m; ++j) {
        if (used[j]) continue;
        int r = ratingInSlot(squad[j], f.slots[i].pos);
        if (r > bestR) {
          bestR = r;
          best = j;
        }
      }
      if (best >= 0) {
        l.starters[i] = best;
        used[best] = true;
      }
    }
  }
  std::vector<int> rest;
  for (int j = 0; j < m; ++j)
    if (std::find(l.starters.begin(), l.starters.end(), j) == l.starters.end()) rest.push_back(j);
  std::stable_sort(rest.begin(), rest.end(), [&](int a, int b) { return squad[a].overall() > squad[b].overall(); });
  // Backup goalkeeper first.
  auto gk = std::find_if(rest.begin(), rest.end(), [&](int i) { return squad[i].isGoalkeeper(); });
  if (gk != rest.end() && benchSize > 0) {
    l.bench.push_back(*gk);
    rest.erase(gk);
  }
  for (int i : rest) {
    if (static_cast<int>(l.bench.size()) < benchSize) l.bench.push_back(i);
    else l.reserves.push_back(i);
  }
  return l;
}

Lineup changeFormation(const std::vector<Player>& squad, const Lineup& current, const Formation& f) {
  Lineup l = current;
  l.formationId = f.id;
  l.shape.clear();  // (the new formation's own slots)
  std::vector<int> players;
  for (int idx : current.starters)
    if (idx >= 0 && idx < static_cast<int>(squad.size())) players.push_back(idx);
  l.starters.fill(-1);
  const int m = static_cast<int>(players.size());
  if (m == 0) return l;
  auto score = [&](int player, int slot) {
    const Player& p = squad[static_cast<size_t>(player)];
    return 400 - (ratingInSlot(p, f.slots[static_cast<size_t>(slot)].pos) * 4 + (p.playsAt(f.slots[static_cast<size_t>(slot)].pos) ? 2 : 0));
  };
  if (m == 11) {
    std::vector<std::vector<int>> cost(11, std::vector<int>(11));
    for (int i = 0; i < 11; ++i)
      for (int j = 0; j < 11; ++j) cost[i][j] = score(players[static_cast<size_t>(j)], i);
    auto assign = hungarian(cost, 11, 11);
    for (int i = 0; i < 11; ++i) l.starters[static_cast<size_t>(i)] = players[static_cast<size_t>(assign[static_cast<size_t>(i)])];
  } else {
    std::vector<std::vector<int>> cost(static_cast<size_t>(m), std::vector<int>(11));
    for (int j = 0; j < m; ++j)
      for (int i = 0; i < 11; ++i) cost[static_cast<size_t>(j)][static_cast<size_t>(i)] = score(players[static_cast<size_t>(j)], i);
    auto assign = hungarian(cost, m, 11);
    for (int j = 0; j < m; ++j) l.starters[static_cast<size_t>(assign[static_cast<size_t>(j)])] = players[static_cast<size_t>(j)];
  }
  return l;
}

float starsForOverall(int ovr) {
  if (ovr >= 82) return 5.0f;
  if (ovr >= 79) return 4.5f;
  if (ovr >= 76) return 4.0f;
  if (ovr >= 73) return 3.5f;
  if (ovr >= 70) return 3.0f;
  if (ovr >= 67) return 2.5f;
  if (ovr >= 64) return 2.0f;
  if (ovr >= 60) return 1.5f;
  if (ovr >= 55) return 1.0f;
  return 0.5f;
}

TeamRatings teamRatings(const std::vector<Player>& squad, const Lineup& l) {
  const std::array<FormationSlot, 11> slots = lineupSlots(l);
  int sum[4] = {0, 0, 0, 0}, cnt[4] = {0, 0, 0, 0};
  int total = 0, filled = 0;
  for (int i = 0; i < 11; ++i) {
    int idx = l.starters[i];
    if (idx < 0 || idx >= static_cast<int>(squad.size())) continue;
    int r = ratingInSlot(squad[idx], slots[static_cast<size_t>(i)].pos);
    int line = static_cast<int>(posLine(slots[static_cast<size_t>(i)].pos));
    sum[line] += r;
    cnt[line] += 1;
    total += r;
    ++filled;
  }
  auto avg = [](int s, int c) { return c ? static_cast<int>(std::lround(static_cast<double>(s) / c)) : 0; };
  TeamRatings t;
  t.att = avg(sum[3], cnt[3]);
  t.mid = avg(sum[2], cnt[2]);
  // Goalkeeper counts towards the defensive rating.
  t.def = avg(sum[1] + sum[0], cnt[1] + cnt[0]);
  // Empty slots count as zero so incomplete squads are clearly weaker.
  t.ovr = filled ? static_cast<int>(std::lround(static_cast<double>(total) / 11.0)) : 0;
  t.stars = starsForOverall(t.ovr);
  return t;
}

TeamRatings clubStrength(const std::vector<Player>& squad) {
  return teamRatings(squad, autoLineup(squad, formationById("4-3-3")));
}

}  // namespace rsf
