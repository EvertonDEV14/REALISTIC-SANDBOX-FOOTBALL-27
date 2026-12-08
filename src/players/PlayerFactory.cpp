#include "players/PlayerFactory.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <set>

#include "core/Random.hpp"
#include "players/RatingModel.hpp"

namespace rsf {

Attributes profileAttributes(Pos pos, int target, uint32_t seed) {
  target = std::clamp(target, 1, 99);
  const RatingModel& rm = ratingModel();
  std::array<int, kAttrCount> weight{};
  for (const WeightedAttr& w : rm.position(pos).weights) weight[static_cast<size_t>(w.attr)] = w.w100;
  const bool keeper = pos == Pos::GK;
  Rng rng((static_cast<uint64_t>(seed) << 8) ^ (static_cast<uint64_t>(pos) + 1) * 0x9E3779B97F4A7C15ull);

  // Each attribute: an offset from the target, or a fixed low value.
  std::array<int, kAttrCount> shape{};
  std::array<bool, kAttrCount> fixed{};
  for (int i = 0; i < kAttrCount; ++i) {
    const Attr a = attrAt(i);
    const bool gkSkill = i >= static_cast<int>(Attr::GkDiving);
    const int jitter = rng.range(-4, 4);
    const size_t k = static_cast<size_t>(i);
    if (weight[k] > 0) {
      shape[k] = 3 + weight[k] / 3 + jitter;  // what the position is rated on
    } else if (gkSkill && !keeper) {
      shape[k] = rng.range(6, 14);
      fixed[k] = true;
    } else if (keeper) {
      bool athletic = a == Attr::Acceleration || a == Attr::SprintSpeed || a == Attr::Jumping || a == Attr::Stamina ||
                      a == Attr::Strength || a == Attr::Aggression || a == Attr::Composure;
      shape[k] = (athletic ? -10 : -24) + jitter;
    } else {
      shape[k] = -8 + jitter;
    }
  }
  auto build = [&](int shift) {
    Attributes out;
    for (int i = 0; i < kAttrCount; ++i) {
      const size_t k = static_cast<size_t>(i);
      out.set(attrAt(i), fixed[k] ? shape[k] : target + shape[k] + shift);
    }
    return out;
  };
  // The overall only grows with the shift: smallest shift that reaches the
  // target, or the one just below when that lands closer.
  int lo = -120, hi = 120;
  while (lo < hi) {
    int mid = lo + (hi - lo) / 2;
    if (rm.overall(build(mid), pos) < target) lo = mid + 1;
    else hi = mid;
  }
  Attributes best = build(lo);
  Attributes below = build(lo - 1);
  if (std::abs(rm.overall(below, pos) - target) < std::abs(rm.overall(best, pos) - target)) best = below;
  return best;
}

std::vector<Pos> missingSquadPositions(const std::vector<Player>& squad) {
  // Squad shape by line, in the order the gaps are filled.
  static const std::array<std::vector<Pos>, 4> shape{{
      {Pos::GK, Pos::GK},
      {Pos::CB, Pos::CB, Pos::RB, Pos::LB, Pos::CB, Pos::LB},
      {Pos::CDM, Pos::CM, Pos::CM, Pos::CAM, Pos::RM, Pos::LM},
      {Pos::ST, Pos::RW, Pos::LW, Pos::ST},
  }};
  std::vector<Pos> out;
  for (size_t line = 0; line < shape.size(); ++line) {
    std::multiset<Pos> have;
    for (const Player& p : squad)
      if (static_cast<size_t>(posLine(p.mainPos())) == line) have.insert(p.mainPos());
    int need = static_cast<int>(shape[line].size()) - static_cast<int>(have.size());
    if (need <= 0) continue;
    // template places not taken by a player of that position
    for (Pos p : shape[line]) {
      auto it = have.find(p);
      if (it != have.end()) {
        have.erase(it);
        continue;
      }
      if (need-- <= 0) break;
      out.push_back(p);
    }
  }
  return out;
}

int freeShirtNumber(const std::vector<Player>& squad, Pos pos) {
  std::set<int> used;
  for (const Player& p : squad)
    if (p.number > 0) used.insert(p.number);
  auto freeOf = [&](int n) { return !used.count(n); };
  if (pos == Pos::GK) {
    for (int n : {1, 12, 23})
      if (freeOf(n)) return n;
  }
  for (int n = 2; n <= 99; ++n)
    if (freeOf(n)) return n;
  return freeOf(1) ? 1 : 0;
}

Player makeGenericPlayer(const std::string& id, int index, Pos pos, int target, const std::string& nationality, int number) {
  Player p;
  p.id = id;
  p.name = "Genérico " + std::to_string(index);
  p.shortName = p.name;
  p.fullName = "Jogador genérico " + std::to_string(index);
  p.nationality = nationality;
  uint64_t h = hashString(id);
  int base = pos == Pos::GK ? 188 : (pos == Pos::CB ? 186 : (pos == Pos::ST ? 182 : 177));
  p.heightCm = base + static_cast<int>(h % 9) - 4;
  p.positions = {pos};
  p.number = number;
  p.attributes = profileAttributes(pos, target, static_cast<uint32_t>(h));
  p.potential = std::min(99, std::max(target, p.overall()) + 2);
  p.source = "Jogador genérico fictício, criado pelo RSF27 para completar o elenco";
  p.custom = true;
  return p;
}

int squadLevel(const std::vector<Player>& squad, int count) {
  std::vector<int> ovr;
  ovr.reserve(squad.size());
  for (const Player& p : squad) ovr.push_back(p.overall());
  if (ovr.empty()) return 0;
  std::sort(ovr.begin(), ovr.end(), std::greater<int>());
  size_t n = std::min(ovr.size(), static_cast<size_t>(std::max(1, count)));
  int sum = 0;
  for (size_t i = 0; i < n; ++i) sum += ovr[i];
  return (sum + static_cast<int>(n) / 2) / static_cast<int>(n);
}

}  // namespace rsf
