#include "competitions/Competition.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace rsf::comp {

namespace {

constexpr const char* kFormatKeys[] = {"league", "knockout", "groups-knockout"};
constexpr const char* kFormatNames[] = {"Pontos corridos", "Mata-mata", "Grupos + mata-mata"};
constexpr const char* kTieKeys[] = {"goal-difference", "goals-for", "wins", "head-to-head", "away-goals", "lots"};
constexpr const char* kTieNames[] = {"Saldo de gols", "Gols marcados", "Vitórias", "Confronto direto", "Gols fora de casa",
                                     "Sorteio"};
constexpr const char* kStageKeys[] = {"league", "groups", "knockout"};

int pow2AtLeast(int n) {
  int p = 1;
  while (p < n) p <<= 1;
  return p;
}

// `clubs` shared out over `groups` as evenly as possible (the first ones one bigger).
std::vector<int> groupSizes(int clubs, int groups) {
  std::vector<int> s;
  if (groups < 1) return s;
  for (int g = 0; g < groups; ++g) s.push_back(clubs / groups + (g < clubs % groups ? 1 : 0));
  return s;
}

int roundRobinRounds(int n, int legs) { return n < 2 ? 0 : (n % 2 == 0 ? n - 1 : n) * legs; }

int knockoutEntrants(const Rules& r, int clubs) {
  if (r.format == Format::Knockout) return clubs;
  if (r.format != Format::GroupsKnockout) return 0;
  int k = 0;
  for (int s : groupSizes(clubs, r.groups)) k += std::min(r.qualifiers, s);
  return k;
}

int knockoutRounds(int entrants) {
  int rounds = 0;
  while ((1 << rounds) < entrants) ++rounds;
  return rounds;
}

int legsOfRound(const Rules& r, int k, int rounds) { return k == rounds - 1 ? r.finalLegs : r.knockoutLegs; }

// Seeds in bracket order: seed 1 and seed 2 can only meet in the final
// (1-based seeds; consecutive pairs play each other in the first round).
std::vector<int> bracketOrder(int slots) {
  std::vector<int> order{1};
  for (int m = 1; m < slots; m *= 2) {
    std::vector<int> next;
    for (int s : order) {
      next.push_back(s);
      next.push_back(2 * m + 1 - s);
    }
    order.swap(next);
  }
  return order;
}

// The circle method: rounds of (home, away) pairs, home and away alternating,
// the second time round with the venues swapped.
std::vector<std::vector<std::pair<std::string, std::string>>> roundRobin(std::vector<std::string> teams, int legs) {
  std::vector<std::vector<std::pair<std::string, std::string>>> rounds;
  if (teams.size() < 2) return rounds;
  if (teams.size() % 2) teams.push_back("");  // a bye
  const int n = static_cast<int>(teams.size());
  std::vector<int> idx(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) idx[static_cast<size_t>(i)] = i;
  for (int r = 0; r < n - 1; ++r) {
    std::vector<std::pair<std::string, std::string>> round;
    for (int k = 0; k < n / 2; ++k) {
      int a = idx[static_cast<size_t>(k)], b = idx[static_cast<size_t>(n - 1 - k)];
      const bool swap = k == 0 ? r % 2 == 1 : k % 2 == 1;
      const std::string& home = teams[static_cast<size_t>(swap ? b : a)];
      const std::string& away = teams[static_cast<size_t>(swap ? a : b)];
      if (!home.empty() && !away.empty()) round.emplace_back(home, away);
    }
    rounds.push_back(round);
    const int last = idx.back();
    for (int i = n - 1; i > 1; --i) idx[static_cast<size_t>(i)] = idx[static_cast<size_t>(i - 1)];
    idx[1] = last;
  }
  if (legs >= 2) {
    const size_t half = rounds.size();
    for (size_t r = 0; r < half; ++r) {
      std::vector<std::pair<std::string, std::string>> back;
      for (const auto& p : rounds[r]) back.emplace_back(p.second, p.first);
      rounds.push_back(back);
    }
  }
  return rounds;
}

int poisson(double lambda, Rng& rng) {
  const double limit = std::exp(-lambda);
  double p = 1.0;
  int k = 0;
  do {
    ++k;
    p *= rng.uniform();
  } while (p > limit && k < 15);
  return k - 1;
}

uint64_t mix64(uint64_t a, uint64_t b) {
  uint64_t z = a ^ (b + 0x9E3779B97F4A7C15ull + (a << 6) + (a >> 2));
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

bool fail(std::string* err, const char* why) {
  if (err) *err = why;
  return false;
}

// The stage's table rows before sorting.
std::vector<Row> rawRows(const Competition& c, int stage, int group, const std::set<std::string>* only = nullptr) {
  std::vector<Row> rows;
  const Stage& s = c.stages[static_cast<size_t>(stage)];
  if (group < 0 || group >= static_cast<int>(s.groups.size())) return rows;
  std::map<std::string, size_t> at;
  for (const auto& club : s.groups[static_cast<size_t>(group)]) {
    if (only && !only->count(club)) continue;
    at[club] = rows.size();
    rows.push_back(Row{club});
  }
  for (const Fixture& f : c.fixtures) {
    if (!f.played || f.stage != stage || f.group != group) continue;
    auto h = at.find(f.home), a = at.find(f.away);
    if (h == at.end() || a == at.end()) continue;
    Row& H = rows[h->second];
    Row& A = rows[a->second];
    ++H.played, ++A.played;
    H.goalsFor += f.hg, H.goalsAgainst += f.ag;
    A.goalsFor += f.ag, A.goalsAgainst += f.hg;
    A.awayGoals += f.ag;
    if (f.hg > f.ag) {
      ++H.won, ++A.lost;
      H.points += c.rules.pointsWin;
    } else if (f.hg < f.ag) {
      ++A.won, ++H.lost;
      A.points += c.rules.pointsWin;
    } else {
      ++H.drawn, ++A.drawn;
      H.points += c.rules.pointsDraw;
      A.points += c.rules.pointsDraw;
    }
  }
  return rows;
}

// Sorts [b, e) by `key` (higher first) and calls `then` on each run of equal keys.
template <class Key, class Then>
void sortRuns(std::vector<Row>& rows, size_t b, size_t e, Key key, Then then) {
  std::stable_sort(rows.begin() + static_cast<std::ptrdiff_t>(b), rows.begin() + static_cast<std::ptrdiff_t>(e),
                   [&](const Row& x, const Row& y) { return key(x) > key(y); });
  for (size_t i = b; i < e;) {
    size_t j = i + 1;
    while (j < e && key(rows[j]) == key(rows[i])) ++j;
    then(i, j);
    i = j;
  }
}

void sortTable(const Competition& c, int stage, int group, std::vector<Row>& rows) {
  const std::vector<TieBreak>& tb = c.rules.tieBreaks;
  // the blocks still level, refined criterion by criterion
  std::function<void(size_t, size_t, size_t)> refine = [&](size_t b, size_t e, size_t k) {
    if (e - b < 2) return;
    if (k >= tb.size()) {
      std::stable_sort(rows.begin() + static_cast<std::ptrdiff_t>(b), rows.begin() + static_cast<std::ptrdiff_t>(e),
                       [](const Row& x, const Row& y) { return x.club < y.club; });
      return;
    }
    auto next = [&](size_t i, size_t j) { refine(i, j, k + 1); };
    switch (tb[k]) {
      case TieBreak::GoalDifference: sortRuns(rows, b, e, [](const Row& r) { return r.goalDifference(); }, next); break;
      case TieBreak::GoalsFor: sortRuns(rows, b, e, [](const Row& r) { return r.goalsFor; }, next); break;
      case TieBreak::Wins: sortRuns(rows, b, e, [](const Row& r) { return r.won; }, next); break;
      case TieBreak::AwayGoals: sortRuns(rows, b, e, [](const Row& r) { return r.awayGoals; }, next); break;
      case TieBreak::HeadToHead: {
        // the table of the matches between the clubs still level
        std::set<std::string> level;
        for (size_t i = b; i < e; ++i) level.insert(rows[i].club);
        std::map<std::string, Row> mini;
        for (const Row& r : rawRows(c, stage, group, &level)) mini[r.club] = r;
        auto key = [&](const Row& r) {
          const Row& m = mini[r.club];
          return static_cast<long long>(m.points) * 1000000LL + (m.goalDifference() + 500) * 1000LL + m.goalsFor;
        };
        sortRuns(rows, b, e, key, next);
        break;
      }
      case TieBreak::Lots: {
        auto key = [&](const Row& r) { return static_cast<long long>(mix64(c.seed, hashString(r.club)) >> 2); };
        sortRuns(rows, b, e, key, next);
        break;
      }
    }
  };
  sortRuns(rows, 0, rows.size(), [](const Row& r) { return r.points; }, [&](size_t i, size_t j) { refine(i, j, 0); });
}

// A seeded order with some luck: the best two stay first, then each band
// of seeds (3-4, 5-8, 9-16...) in a drawn order; the clubs with a bye (the
// best `byes`) never swap with those without.
std::vector<std::string> drawSeeds(const std::vector<std::string>& clubs, Rng& rng, size_t byes) {
  std::vector<std::string> out = clubs;
  std::vector<size_t> edges;
  for (size_t e = 2; e < out.size(); e *= 2) edges.push_back(e);
  if (byes > 2 && byes < out.size()) edges.push_back(byes);
  edges.push_back(out.size());
  std::sort(edges.begin(), edges.end());
  edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
  for (size_t i = 0; i + 1 < edges.size(); ++i) {
    const size_t lo = edges[i], hi = edges[i + 1];
    std::vector<std::string> band(out.begin() + static_cast<std::ptrdiff_t>(lo), out.begin() + static_cast<std::ptrdiff_t>(hi));
    rng.shuffle(band);
    std::copy(band.begin(), band.end(), out.begin() + static_cast<std::ptrdiff_t>(lo));
  }
  return out;
}

int seedOf(const Competition& c, const std::string& club) {
  for (size_t i = 0; i < c.knockoutSeeds.size(); ++i)
    if (c.knockoutSeeds[i] == club) return static_cast<int>(i);
  return INT_MAX;
}

// The fixtures of a knockout round whose clubs are known.
void makeTieFixtures(Competition& c, int stage) {
  Stage& s = c.stages[static_cast<size_t>(stage)];
  const bool final = stage == static_cast<int>(c.stages.size()) - 1;
  for (size_t t = 0; t < s.ties.size(); ++t) {
    Tie& tie = s.ties[t];
    if (tie.bye()) {
      tie.winner = tie.a;
      continue;
    }
    for (int leg = 1; leg <= s.legs; ++leg) {
      Fixture f;
      f.id = c.nextId++;
      f.stage = stage;
      f.tie = static_cast<int>(t);
      f.leg = leg;
      f.date = s.dates.empty() ? Date{} : s.dates[static_cast<size_t>(std::min<int>(leg, static_cast<int>(s.dates.size())) - 1)];
      // (the better seed at home in a single leg and in the second one)
      const bool secondHost = s.legs == 2 && leg == 1;
      f.home = secondHost ? tie.b : tie.a;
      f.away = secondHost ? tie.a : tie.b;
      if (final && s.legs == 1) f.venue = c.finalVenue;
      c.fixtures.push_back(f);
    }
  }
  s.drawn = true;
}

// The first knockout round from the seeds (byes for the best ones when
// they are not a power of two).
void drawBracket(Competition& c, int stage, const std::vector<std::string>& seeds,
                 const std::map<std::string, int>* groupOf = nullptr) {
  c.knockoutSeeds = seeds;
  const int n = static_cast<int>(seeds.size());
  const int slots = pow2AtLeast(n);
  const std::vector<int> order = bracketOrder(slots);
  Stage& s = c.stages[static_cast<size_t>(stage)];
  s.ties.clear();
  for (size_t i = 0; i + 1 < order.size(); i += 2) {
    int x = std::min(order[i], order[i + 1]), y = std::max(order[i], order[i + 1]);
    Tie t;
    t.a = seeds[static_cast<size_t>(x - 1)];
    if (y <= n) t.b = seeds[static_cast<size_t>(y - 1)];
    s.ties.push_back(t);
  }
  // after a group stage: no two clubs of the same group in the first round
  if (groupOf) {
    auto same = [&](const Tie& t) {
      if (t.bye()) return false;
      auto ga = groupOf->find(t.a), gb = groupOf->find(t.b);
      return ga != groupOf->end() && gb != groupOf->end() && ga->second == gb->second;
    };
    for (size_t i = 0; i < s.ties.size(); ++i) {
      if (!same(s.ties[i])) continue;
      for (size_t j = 0; j < s.ties.size(); ++j) {
        if (j == i || s.ties[j].bye()) continue;
        std::swap(s.ties[i].b, s.ties[j].b);
        if (!same(s.ties[i]) && !same(s.ties[j])) break;
        std::swap(s.ties[i].b, s.ties[j].b);
      }
    }
  }
  makeTieFixtures(c, stage);
}

void drawRoundRobin(Competition& c, int stage, Rng& rng) {
  Stage& s = c.stages[static_cast<size_t>(stage)];
  for (size_t g = 0; g < s.groups.size(); ++g) {
    std::vector<std::string> order = s.groups[g];
    rng.shuffle(order);
    const auto rounds = roundRobin(order, s.legs);
    for (size_t r = 0; r < rounds.size(); ++r)
      for (const auto& p : rounds[r]) {
        Fixture f;
        f.id = c.nextId++;
        f.stage = stage;
        f.group = static_cast<int>(g);
        f.round = static_cast<int>(r) + 1;
        f.date = s.dates.empty() ? Date{} : s.dates[std::min(r, s.dates.size() - 1)];
        f.home = p.first;
        f.away = p.second;
        c.fixtures.push_back(f);
      }
  }
  std::stable_sort(c.fixtures.begin(), c.fixtures.end(), [](const Fixture& a, const Fixture& b) {
    if (a.stage != b.stage) return a.stage < b.stage;
    if (a.round != b.round) return a.round < b.round;
    return a.group < b.group;
  });
  s.drawn = true;
}

// Pots of seeds, one club of each pot in each group; clubs of one country
// kept apart where the draw allows it.
std::vector<std::vector<std::string>> drawGroups(const Competition& c, Rng& rng) {
  const int n = static_cast<int>(c.clubs.size()), G = c.rules.groups;
  const std::vector<int> sizes = groupSizes(n, G);
  std::map<std::string, std::string> country;
  for (size_t i = 0; i < c.clubs.size() && i < c.countries.size(); ++i) country[c.clubs[i]] = c.countries[i];
  std::vector<std::vector<std::string>> groups(static_cast<size_t>(G));
  for (int p = 0; p * G < n; ++p) {
    std::vector<std::string> pot(c.clubs.begin() + p * G, c.clubs.begin() + std::min(n, (p + 1) * G));
    std::vector<int> open;
    for (int g = 0; g < G; ++g)
      if (sizes[static_cast<size_t>(g)] > p) open.push_back(g);
    std::vector<std::string> best = pot;
    int bestClash = INT_MAX;
    for (int attempt = 0; attempt < 60 && bestClash > 0; ++attempt) {
      std::vector<std::string> trial = pot;
      rng.shuffle(trial);
      int clash = 0;
      for (size_t i = 0; i < trial.size() && i < open.size(); ++i) {
        auto ci = country.find(trial[i]);
        if (ci == country.end() || ci->second.empty()) continue;
        for (const auto& other : groups[static_cast<size_t>(open[i])]) {
          auto co = country.find(other);
          if (co != country.end() && co->second == ci->second) ++clash;
        }
      }
      if (clash < bestClash) bestClash = clash, best = trial;
    }
    for (size_t i = 0; i < best.size() && i < open.size(); ++i) groups[static_cast<size_t>(open[i])].push_back(best[i]);
  }
  return groups;
}

bool stageComplete(const Competition& c, int stage) {
  const Stage& s = c.stages[static_cast<size_t>(stage)];
  if (!s.drawn) return false;
  if (s.kind == StageKind::Knockout) {
    for (const Tie& t : s.ties)
      if (!t.decided()) return false;
    return true;
  }
  for (const Fixture& f : c.fixtures)
    if (f.stage == stage && !f.played) return false;
  return true;
}

// The clubs of the knockout that follows the group stage: the group
// winners first (the best of them first), then the runners-up...
std::vector<std::string> groupQualifiers(const Competition& c, int stage, std::map<std::string, int>& groupOf) {
  const Stage& s = c.stages[static_cast<size_t>(stage)];
  std::vector<std::vector<Row>> tables;
  for (size_t g = 0; g < s.groups.size(); ++g) tables.push_back(standings(c, stage, static_cast<int>(g)));
  std::vector<std::string> out;
  for (int place = 0; place < c.rules.qualifiers; ++place) {
    std::vector<Row> rank;
    for (size_t g = 0; g < tables.size(); ++g)
      if (place < static_cast<int>(tables[g].size())) {
        rank.push_back(tables[g][static_cast<size_t>(place)]);
        groupOf[tables[g][static_cast<size_t>(place)].club] = static_cast<int>(g);
      }
    std::stable_sort(rank.begin(), rank.end(), [](const Row& a, const Row& b) {
      // (per game: groups of different sizes)
      const double pa = a.played ? static_cast<double>(a.points) / a.played : 0, pb = b.played ? static_cast<double>(b.points) / b.played : 0;
      if (pa != pb) return pa > pb;
      if (a.goalDifference() != b.goalDifference()) return a.goalDifference() > b.goalDifference();
      return a.goalsFor > b.goalsFor;
    });
    for (const Row& r : rank) out.push_back(r.club);
  }
  return out;
}

void finish(Competition& c) {
  c.finished = true;
  const Stage& last = c.stages.back();
  if (last.kind == StageKind::Knockout) {
    if (last.ties.empty()) return;
    const Tie& t = last.ties.front();
    c.champion = t.winner;
    c.runnerUp = t.winner == t.a ? t.b : t.a;
  } else {
    const std::vector<Row> table = standings(c, static_cast<int>(c.stages.size()) - 1, 0);
    if (!table.empty()) c.champion = table[0].club;
    if (table.size() > 1) c.runnerUp = table[1].club;
  }
}

// Opens the stages whose clubs are now known; the champion at the end.
void advance(Competition& c) {
  for (size_t i = 0; i < c.stages.size(); ++i) {
    Stage& s = c.stages[i];
    if (s.finished) continue;
    if (!s.drawn) {
      if (i == 0) return;
      const Stage& prev = c.stages[i - 1];
      if (prev.kind == StageKind::Groups) {
        std::map<std::string, int> groupOf;
        const std::vector<std::string> seeds = groupQualifiers(c, static_cast<int>(i) - 1, groupOf);
        drawBracket(c, static_cast<int>(i), seeds, &groupOf);
      } else {
        // the winners of ties 2k and 2k+1 meet, the better seed as a
        for (size_t t = 0; t + 1 < prev.ties.size(); t += 2) {
          Tie tie;
          tie.a = prev.ties[t].winner;
          tie.b = prev.ties[t + 1].winner;
          if (seedOf(c, tie.b) < seedOf(c, tie.a)) std::swap(tie.a, tie.b);
          s.ties.push_back(tie);
        }
        makeTieFixtures(c, static_cast<int>(i));
      }
    }
    if (!stageComplete(c, static_cast<int>(i))) return;
    s.finished = true;
  }
  finish(c);
}

}  // namespace

const char* formatKey(Format f) { return kFormatKeys[static_cast<int>(f)]; }
const char* formatName(Format f) { return kFormatNames[static_cast<int>(f)]; }
std::optional<Format> formatFromKey(std::string_view key) {
  for (int i = 0; i < 3; ++i)
    if (key == kFormatKeys[i]) return static_cast<Format>(i);
  return std::nullopt;
}
const char* tieBreakKey(TieBreak t) { return kTieKeys[static_cast<int>(t)]; }
const char* tieBreakName(TieBreak t) { return kTieNames[static_cast<int>(t)]; }
std::optional<TieBreak> tieBreakFromKey(std::string_view key) {
  for (int i = 0; i < 6; ++i)
    if (key == kTieKeys[i]) return static_cast<TieBreak>(i);
  return std::nullopt;
}

std::string validate(const Rules& r, int clubs) {
  if (clubs < 2) return "A competição precisa de pelo menos 2 clubes.";
  if (r.legs < 1 || r.legs > 2) return "Os jogos de cada fase são em turno único ou em ida e volta.";
  if (r.knockoutLegs < 1 || r.knockoutLegs > 2 || r.finalLegs < 1 || r.finalLegs > 2)
    return "Os jogos do mata-mata são em partida única ou em ida e volta.";
  if (r.pointsDraw < 0 || r.pointsWin <= r.pointsDraw) return "A vitória precisa valer mais pontos que o empate.";
  switch (r.format) {
    case Format::League:
      if (clubs > 64) return "Uma liga pode ter no máximo 64 clubes.";
      if (r.promoted < 0 || r.relegated < 0 || r.promoted + r.relegated > clubs)
        return "As zonas de acesso e de rebaixamento passam do número de clubes.";
      break;
    case Format::Knockout:
      if (clubs > 128) return "Um mata-mata pode ter no máximo 128 clubes.";
      break;
    case Format::GroupsKnockout: {
      if (clubs > 128) return "A competição pode ter no máximo 128 clubes.";
      if (r.groups < 1 || r.groups > 32) return "Escolha de 1 a 32 grupos.";
      if (clubs < r.groups * 2) return "Cada grupo precisa de pelo menos 2 clubes.";
      const std::vector<int> sizes = groupSizes(clubs, r.groups);
      const int smallest = *std::min_element(sizes.begin(), sizes.end());
      if (r.qualifiers < 1 || r.qualifiers >= smallest)
        return "Os classificados de cada grupo precisam ser menos que os clubes do menor grupo.";
      if (knockoutEntrants(r, clubs) < 2) return "O mata-mata precisa de pelo menos 2 classificados.";
      break;
    }
  }
  return "";
}

const Fixture* Competition::fixture(int fid) const {
  for (const Fixture& f : fixtures)
    if (f.id == fid) return &f;
  return nullptr;
}
Fixture* Competition::fixture(int fid) {
  for (Fixture& f : fixtures)
    if (f.id == fid) return &f;
  return nullptr;
}

int roundCount(const Rules& r, int clubs) {
  if (!validate(r, clubs).empty()) return 0;
  if (r.format == Format::League) return roundRobinRounds(clubs, r.legs);
  int n = 0;
  if (r.format == Format::GroupsKnockout) {
    const std::vector<int> sizes = groupSizes(clubs, r.groups);
    n += roundRobinRounds(*std::max_element(sizes.begin(), sizes.end()), r.legs);
  }
  const int rounds = knockoutRounds(knockoutEntrants(r, clubs));
  for (int k = 0; k < rounds; ++k) n += legsOfRound(r, k, rounds);
  return n;
}

std::vector<int> dateBlocks(const Rules& r, int clubs) {
  std::vector<int> out;
  if (!validate(r, clubs).empty()) return out;
  if (r.format == Format::League) return std::vector<int>(static_cast<size_t>(roundRobinRounds(clubs, r.legs)), 1);
  if (r.format == Format::GroupsKnockout) {
    const std::vector<int> sizes = groupSizes(clubs, r.groups);
    out.assign(static_cast<size_t>(roundRobinRounds(*std::max_element(sizes.begin(), sizes.end()), r.legs)), 1);
  }
  const int rounds = knockoutRounds(knockoutEntrants(r, clubs));
  for (int k = 0; k < rounds; ++k) out.push_back(legsOfRound(r, k, rounds));
  return out;
}

std::vector<Date> spreadDates(const Date& from, const Date& to, int count, const std::vector<int>& weekdays, int minGap) {
  std::vector<Date> out;
  if (count <= 0) return out;
  auto allowed = [&](int day) {
    return weekdays.empty() || std::find(weekdays.begin(), weekdays.end(), Date::fromDays(day).weekday()) != weekdays.end();
  };
  const int a = from.toDays(), b = std::max(to.toDays(), a);
  minGap = std::max(1, minGap);
  std::vector<int> days;
  int prev = INT_MIN / 2;
  for (int i = 0; i < count; ++i) {
    const int target = count == 1 ? a : a + static_cast<int>(static_cast<long long>(b - a) * i / (count - 1));
    int d = std::max(target, prev + minGap);
    for (int guard = 0; guard < 14 && !allowed(d); ++guard) ++d;
    days.push_back(d);
    prev = d;
  }
  // too late at the end: pulled back from the window's end where it fits
  if (days.back() > b) {
    int next = INT_MAX / 2;
    for (int i = count - 1; i >= 0; --i) {
      int d = std::min(days[static_cast<size_t>(i)], next - minGap);
      d = std::min(d, b);
      for (int guard = 0; guard < 14 && !allowed(d); ++guard) --d;
      if (d < a) {
        days.clear();
        break;
      }
      days[static_cast<size_t>(i)] = d;
      next = d;
    }
    if (days.empty()) {  // the window is too short: from its start, past its end
      prev = INT_MIN / 2;
      for (int i = 0; i < count; ++i) {
        int d = std::max(a, prev + minGap);
        for (int guard = 0; guard < 14 && !allowed(d); ++guard) ++d;
        days.push_back(d);
        prev = d;
      }
    }
  }
  for (int d : days) out.push_back(Date::fromDays(d));
  return out;
}

std::string knockoutRoundName(int clubs) {
  switch (clubs) {
    case 2: return "Final";
    case 4: return "Semifinal";
    case 8: return "Quartas de final";
    case 16: return "Oitavas de final";
    default: return std::to_string(clubs / 2) + " avos de final";
  }
}

bool isFinal(const Competition& c, const Fixture& f) {
  return !c.stages.empty() && f.stage == static_cast<int>(c.stages.size()) - 1 && c.stages.back().kind == StageKind::Knockout;
}

bool decidesFinal(const Competition& c, const Fixture& f) { return isFinal(c, f) && (c.stages.back().legs < 2 || f.leg >= 2); }

bool mayDecideTitle(const Competition& c, const Fixture& f) {
  if (decidesFinal(c, f)) return true;
  if (c.stages.empty() || f.stage != static_cast<int>(c.stages.size()) - 1 || c.stages.back().kind != StageKind::League) return false;
  // the league's last matchday (no fixture of it in a later round)
  for (const Fixture& o : c.fixtures)
    if (o.stage == f.stage && o.round > f.round) return false;
  return true;
}

bool start(Competition& c, const std::vector<Date>& datesIn, std::string* err) {
  const int n = static_cast<int>(c.clubs.size());
  const std::string why = validate(c.rules, n);
  if (!why.empty()) {
    if (err) *err = why;
    return false;
  }
  const std::set<std::string> unique(c.clubs.begin(), c.clubs.end());
  if (unique.size() != c.clubs.size() || unique.count("")) return fail(err, "Um clube aparece mais de uma vez na competição.");
  c.stages.clear();
  c.fixtures.clear();
  c.knockoutSeeds.clear();
  c.nextId = 1;
  c.champion.clear();
  c.runnerUp.clear();
  c.finished = false;
  std::vector<Date> dates = datesIn;
  const int need = roundCount(c.rules, n);
  while (static_cast<int>(dates.size()) < need) dates.push_back(dates.empty() ? Date{2026, 8, 1} : dates.back().addDays(7));
  size_t next = 0;
  auto take = [&](int k) {
    std::vector<Date> v(dates.begin() + static_cast<std::ptrdiff_t>(next), dates.begin() + static_cast<std::ptrdiff_t>(next + k));
    next += static_cast<size_t>(k);
    return v;
  };
  Rng rng(c.seed);
  if (c.rules.format == Format::League) {
    Stage s;
    s.kind = StageKind::League;
    s.name = "Fase única";
    s.legs = c.rules.legs;
    s.groups = {c.clubs};
    s.dates = take(roundRobinRounds(n, c.rules.legs));
    c.stages.push_back(s);
  } else if (c.rules.format == Format::GroupsKnockout) {
    Stage s;
    s.kind = StageKind::Groups;
    s.name = "Fase de grupos";
    s.legs = c.rules.legs;
    s.groups = drawGroups(c, rng);
    size_t biggest = 0;
    for (const auto& g : s.groups) biggest = std::max(biggest, g.size());
    s.dates = take(roundRobinRounds(static_cast<int>(biggest), c.rules.legs));
    c.stages.push_back(s);
  }
  if (c.rules.format != Format::League) {
    const int entrants = knockoutEntrants(c.rules, n);
    const int rounds = knockoutRounds(entrants), slots = pow2AtLeast(entrants);
    for (int k = 0; k < rounds; ++k) {
      Stage s;
      s.kind = StageKind::Knockout;
      s.legs = legsOfRound(c.rules, k, rounds);
      const int byes = slots - entrants;
      // a first round mostly of byes is a preliminary round
      s.name = k == 0 && byes > slots / 2 - byes ? std::string("Fase preliminar") : knockoutRoundName(slots >> k);
      s.dates = take(s.legs);
      c.stages.push_back(s);
    }
  }
  if (c.stages.front().kind == StageKind::Knockout)
    drawBracket(c, 0, drawSeeds(c.clubs, rng, static_cast<size_t>(pow2AtLeast(n) - n)));
  else drawRoundRobin(c, 0, rng);
  advance(c);  // (a first round of byes only)
  return true;
}

Decider decider(const Competition& c, const Fixture& f) {
  Decider d;
  if (f.stage < 0 || f.stage >= static_cast<int>(c.stages.size()) || f.tie < 0) return d;
  const Stage& s = c.stages[static_cast<size_t>(f.stage)];
  if (s.kind != StageKind::Knockout) return d;
  if (s.legs == 1) {
    d.needed = true;
    return d;
  }
  if (f.leg != 2) return d;
  d.needed = true;
  d.secondLeg = true;
  for (const Fixture& o : c.fixtures)
    if (o.stage == f.stage && o.tie == f.tie && o.leg == 1 && o.played) {
      d.firstHome = o.home == f.home ? o.hg : o.ag;
      d.firstAway = o.home == f.home ? o.ag : o.hg;
    }
  return d;
}

std::string tieWinner(const Competition& c, const Fixture& f, const Result& r) {
  const Decider d = decider(c, f);
  if (!d.needed) return "";
  const int h = r.hg + d.firstHome, a = r.ag + d.firstAway;
  if (h != a) return h > a ? f.home : f.away;
  if (d.secondLeg && c.rules.awayGoals && d.firstHome != r.ag) return d.firstHome > r.ag ? f.home : f.away;
  if (r.penalties && r.hp != r.ap) return r.hp > r.ap ? f.home : f.away;
  return "";
}

bool record(Competition& c, int fixtureId, const Result& r, std::string* err) {
  Fixture* f = c.fixture(fixtureId);
  if (!f) return fail(err, "Jogo não encontrado na competição.");
  if (f->played) return fail(err, "Esse jogo já foi disputado.");
  if (r.hg < 0 || r.ag < 0 || r.hp < 0 || r.ap < 0) return fail(err, "Placar inválido.");
  const Stage& s = c.stages[static_cast<size_t>(f->stage)];
  if (!s.drawn) return fail(err, "A fase desse jogo ainda não começou.");
  const Decider d = decider(c, *f);
  if (d.secondLeg) {
    for (const Fixture& o : c.fixtures)
      if (o.stage == f->stage && o.tie == f->tie && o.leg == 1 && !o.played) return fail(err, "O jogo de ida ainda não foi disputado.");
  }
  std::string winner;
  if (d.needed) {
    winner = tieWinner(c, *f, r);
    if (winner.empty()) return fail(err, "Esse jogo decide a vaga: falta o vencedor (prorrogação ou pênaltis).");
  }
  f->played = true;
  f->hg = r.hg;
  f->ag = r.ag;
  f->extraTime = d.needed && r.extraTime;
  f->penalties = d.needed && r.penalties;
  f->hp = f->penalties ? r.hp : 0;
  f->ap = f->penalties ? r.ap : 0;
  f->goals = r.goals;
  if (d.needed) c.stages[static_cast<size_t>(f->stage)].ties[static_cast<size_t>(f->tie)].winner = winner;
  advance(c);
  return true;
}

std::vector<Row> standings(const Competition& c, int stage, int group) {
  if (stage < 0 || stage >= static_cast<int>(c.stages.size())) return {};
  std::vector<Row> rows = rawRows(c, stage, group);
  sortTable(c, stage, group, rows);
  return rows;
}

int currentStage(const Competition& c) {
  for (size_t i = 0; i < c.stages.size(); ++i)
    if (!c.stages[i].finished) return static_cast<int>(i);
  return c.stages.empty() ? 0 : static_cast<int>(c.stages.size()) - 1;
}

std::vector<int> fixturesOn(const Competition& c, const Date& d) {
  std::vector<int> out;
  for (const Fixture& f : c.fixtures)
    if (!f.played && f.date == d) out.push_back(f.id);
  return out;
}

const Fixture* nextFixtureOf(const Competition& c, const std::string& club) {
  const Fixture* best = nullptr;
  for (const Fixture& f : c.fixtures)
    if (!f.played && f.involves(club) && (!best || f.date < best->date || (f.date == best->date && f.id < best->id))) best = &f;
  return best;
}

bool takesPart(const Competition& c, const std::string& club) {
  return std::find(c.clubs.begin(), c.clubs.end(), club) != c.clubs.end();
}

bool alive(const Competition& c, const std::string& club) {
  if (!takesPart(c, club)) return false;
  if (c.finished) return false;
  for (size_t i = 0; i < c.stages.size(); ++i) {
    const Stage& s = c.stages[i];
    if (s.kind == StageKind::Knockout) {
      for (const Tie& t : s.ties)
        if ((t.a == club || t.b == club) && t.decided() && t.winner != club) return false;
    } else if (s.kind == StageKind::Groups && s.finished &&
               std::find(c.knockoutSeeds.begin(), c.knockoutSeeds.end(), club) == c.knockoutSeeds.end()) {
      return false;
    }
  }
  return true;
}

std::string reachedLabel(const Competition& c, const std::string& club) {
  if (!takesPart(c, club)) return "";
  if (c.finished && club == c.champion) return "Campeão";
  if (c.finished && club == c.runnerUp) return "Vice-campeão";
  if (c.stages.empty()) return "";
  if (c.stages.back().kind != StageKind::Knockout) {
    if (!c.finished) return "";
    const std::vector<Row> t = standings(c, static_cast<int>(c.stages.size()) - 1, 0);
    for (size_t i = 0; i < t.size(); ++i)
      if (t[i].club == club) return std::to_string(i + 1) + "º lugar";
    return "";
  }
  for (size_t i = 0; i < c.stages.size(); ++i) {
    const Stage& s = c.stages[i];
    if (s.kind == StageKind::Knockout) {
      for (const Tie& t : s.ties)
        if ((t.a == club || t.b == club) && t.decided() && t.winner != club) return s.name;
    } else if (s.kind == StageKind::Groups && s.finished &&
               std::find(c.knockoutSeeds.begin(), c.knockoutSeeds.end(), club) == c.knockoutSeeds.end()) {
      return s.name;
    }
  }
  return "";
}

namespace {
// expected goals: the attack against the other side's defence (and the
// midfields), a little more at home
double expectedGoals(const SideStrength& a, const SideStrength& b, double base) {
  const double edge = 0.6 * (a.att - b.def) + 0.4 * (a.mid - b.mid);
  return std::clamp(base * std::exp(0.05 * edge), 0.12, 4.8);
}

std::string pickScorer(const SideStrength& s, Rng& rng) {
  double total = 0;
  for (const auto& p : s.scorers) total += std::max(0.0f, p.second);
  if (total <= 0) return "";
  double x = rng.uniform() * total;
  for (const auto& p : s.scorers) {
    x -= std::max(0.0f, p.second);
    if (x <= 0) return p.first;
  }
  return s.scorers.back().first;
}

// `count` goals of one side between two minutes (own goals and penalties among them)
void addGoals(Result& r, int count, bool isHome, int from, int to, const SideStrength& home, const SideStrength& away, Rng& rng) {
  for (int i = 0; i < count; ++i) {
    GoalRecord g;
    g.minute = rng.range(from, to);
    g.home = isHome;
    const double u = rng.uniform();
    if (u < 0.035) {  // an own goal: one of the other side's players
      g.ownGoal = true;
      g.player = pickScorer(isHome ? away : home, rng);
    } else {
      g.penalty = u < 0.035 + 0.085;  // about one goal in twelve from the spot
      const SideStrength& side = isHome ? home : away;
      g.player = g.penalty && !side.penaltyTaker.empty() ? side.penaltyTaker : pickScorer(side, rng);
    }
    r.goals.push_back(g);
  }
}

void sortGoals(Result& r) {
  std::stable_sort(r.goals.begin(), r.goals.end(), [](const GoalRecord& a, const GoalRecord& b) { return a.minute < b.minute; });
}
}  // namespace

Result simulateMatch(const SideStrength& home, const SideStrength& away, bool neutral, const Decider& d, const Rules& rules,
                     Rng& rng) {
  Result r;
  const double lh = expectedGoals(home, away, neutral ? 1.30 : 1.46), la = expectedGoals(away, home, neutral ? 1.30 : 1.14);
  r.hg = poisson(lh, rng);
  r.ag = poisson(la, rng);
  addGoals(r, r.hg, true, 1, 90, home, away, rng);
  addGoals(r, r.ag, false, 1, 90, home, away, rng);
  sortGoals(r);
  return settle(r, home, away, neutral, d, rules, rng);
}

Result simulateFrom(const Result& sofar, int minute, const SideStrength& home, const SideStrength& away, bool neutral,
                    const Decider& d, const Rules& rules, Rng& rng) {
  Result r = sofar;
  r.extraTime = r.penalties = false;
  r.hp = r.ap = 0;
  minute = std::clamp(minute, 0, 90);
  if (minute < 90) {
    const double left = (90.0 - minute) / 90.0;
    const double lh = expectedGoals(home, away, neutral ? 1.30 : 1.46) * left;
    const double la = expectedGoals(away, home, neutral ? 1.30 : 1.14) * left;
    const int h = poisson(lh, rng), a = poisson(la, rng);
    addGoals(r, h, true, minute + 1, 90, home, away, rng);
    addGoals(r, a, false, minute + 1, 90, home, away, rng);
    r.hg += h;
    r.ag += a;
  }
  sortGoals(r);
  return settle(r, home, away, neutral, d, rules, rng);
}

Result settle(const Result& regular, const SideStrength& home, const SideStrength& away, bool neutral, const Decider& d,
              const Rules& rules, Rng& rng) {
  Result r = regular;
  if (!d.needed || r.extraTime || r.penalties) return r;
  auto level = [&]() {
    const int h = r.hg + d.firstHome, a = r.ag + d.firstAway;
    if (h != a) return false;
    return !(d.secondLeg && rules.awayGoals && d.firstHome != r.ag);
  };
  if (level() && rules.extraTime) {
    r.extraTime = true;
    const double lh = expectedGoals(home, away, neutral ? 1.30 : 1.46), la = expectedGoals(away, home, neutral ? 1.30 : 1.14);
    const int eh = poisson(lh / 3.0, rng), ea = poisson(la / 3.0, rng);
    addGoals(r, eh, true, 91, 120, home, away, rng);
    addGoals(r, ea, false, 91, 120, home, away, rng);
    r.hg += eh;
    r.ag += ea;
  }
  if (level()) {
    r.penalties = true;
    const double ph = std::clamp(0.76 + 0.004 * (home.ovr - away.ovr), 0.65, 0.86);
    const double pa = std::clamp(0.76 + 0.004 * (away.ovr - home.ovr), 0.65, 0.86);
    int k = 0;
    for (; k < 5; ++k) {
      r.hp += rng.uniform() < ph ? 1 : 0;
      if (r.hp > r.ap + (5 - k)) break;  // the visitors can no longer catch up
      r.ap += rng.uniform() < pa ? 1 : 0;
      if (r.ap > r.hp + (4 - k) || r.hp > r.ap + (4 - k)) break;
    }
    while (r.hp == r.ap && k < 40) {  // sudden death
      r.hp += rng.uniform() < ph ? 1 : 0;
      r.ap += rng.uniform() < pa ? 1 : 0;
      ++k;
    }
    if (r.hp == r.ap) ++r.hp;
  }
  sortGoals(r);
  return r;
}

Result simulate(const Competition& c, const Fixture& f, const SideStrength& home, const SideStrength& away, Rng& rng) {
  return simulateMatch(home, away, !f.venue.empty(), decider(c, f), c.rules, rng);
}

std::vector<std::pair<std::string, int>> topScorers(const Competition& c, size_t max) {
  std::map<std::string, int> count;
  for (const Fixture& f : c.fixtures)
    for (const GoalRecord& g : f.goals)
      if (!g.ownGoal && !g.player.empty()) ++count[g.player];
  std::vector<std::pair<std::string, int>> out(count.begin(), count.end());
  std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  if (out.size() > max) out.resize(max);
  return out;
}

// ---------------------------------------------------------------------------
// JSON
// ---------------------------------------------------------------------------

Json rulesToJson(const Rules& r) {
  Json rules = Json::object();
  rules["format"] = formatKey(r.format);
  rules["legs"] = r.legs;
  rules["groups"] = r.groups;
  rules["qualifiers"] = r.qualifiers;
  rules["knockoutLegs"] = r.knockoutLegs;
  rules["finalLegs"] = r.finalLegs;
  rules["awayGoals"] = r.awayGoals;
  rules["extraTime"] = r.extraTime;
  rules["pointsWin"] = r.pointsWin;
  rules["pointsDraw"] = r.pointsDraw;
  Json tb = Json::array();
  for (TieBreak t : r.tieBreaks) tb.push_back(tieBreakKey(t));
  rules["tieBreaks"] = tb;
  rules["promoted"] = r.promoted;
  rules["relegated"] = r.relegated;
  return rules;
}

Rules rulesFromJson(const Json& r) {
  Rules out;
  if (!r.is_object()) return out;
  out.format = formatFromKey(jstr(r, "format", "league")).value_or(Format::League);
  out.legs = jint(r, "legs", 2);
  out.groups = jint(r, "groups", 4);
  out.qualifiers = jint(r, "qualifiers", 2);
  out.knockoutLegs = jint(r, "knockoutLegs", 1);
  out.finalLegs = jint(r, "finalLegs", 1);
  out.awayGoals = jbool(r, "awayGoals", false);
  out.extraTime = jbool(r, "extraTime", true);
  out.pointsWin = jint(r, "pointsWin", 3);
  out.pointsDraw = jint(r, "pointsDraw", 1);
  if (const Json* tb = jarr(r, "tieBreaks")) {
    out.tieBreaks.clear();
    for (const Json& t : *tb)
      if (t.is_string())
        if (auto k = tieBreakFromKey(t.get<std::string>())) out.tieBreaks.push_back(*k);
  }
  out.promoted = jint(r, "promoted", 0);
  out.relegated = jint(r, "relegated", 0);
  return out;
}

Json toJson(const Competition& c) {
  Json j = Json::object();
  j["id"] = c.id;
  j["name"] = c.name;
  j["shortName"] = c.shortName;
  j["kind"] = c.kind;
  j["country"] = c.country;
  j["tier"] = c.tier;
  j["rules"] = rulesToJson(c.rules);
  j["clubs"] = c.clubs;
  j["countries"] = c.countries;
  j["colors"] = Json::array({c.primary.toHex(), c.secondary.toHex()});
  j["trophy"] = c.trophy;
  j["finalVenue"] = c.finalVenue;
  j["seed"] = std::to_string(c.seed);
  Json stages = Json::array();
  for (const Stage& s : c.stages) {
    Json sj = Json::object();
    sj["kind"] = kStageKeys[static_cast<int>(s.kind)];
    sj["name"] = s.name;
    sj["legs"] = s.legs;
    sj["groups"] = s.groups;
    Json ties = Json::array();
    for (const Tie& t : s.ties) ties.push_back(Json{{"a", t.a}, {"b", t.b}, {"winner", t.winner}});
    sj["ties"] = ties;
    Json dates = Json::array();
    for (const Date& d : s.dates) dates.push_back(d.iso());
    sj["dates"] = dates;
    sj["drawn"] = s.drawn;
    sj["finished"] = s.finished;
    stages.push_back(sj);
  }
  j["stages"] = stages;
  Json fixtures = Json::array();
  for (const Fixture& f : c.fixtures) {
    Json fj{{"id", f.id},   {"stage", f.stage}, {"group", f.group}, {"round", f.round}, {"leg", f.leg},
            {"tie", f.tie}, {"date", f.date.iso()}, {"home", f.home}, {"away", f.away}, {"played", f.played}};
    if (!f.venue.empty()) fj["venue"] = f.venue;
    if (f.played) {
      fj["hg"] = f.hg;
      fj["ag"] = f.ag;
      if (f.extraTime) fj["extraTime"] = true;
      if (f.penalties) {
        fj["penalties"] = true;
        fj["hp"] = f.hp;
        fj["ap"] = f.ap;
      }
      Json goals = Json::array();
      for (const GoalRecord& g : f.goals) {
        Json gj{{"minute", g.minute}, {"home", g.home}, {"player", g.player}};
        if (g.ownGoal) gj["ownGoal"] = true;
        if (g.penalty) gj["penalty"] = true;
        goals.push_back(gj);
      }
      fj["goals"] = goals;
    }
    fixtures.push_back(fj);
  }
  j["fixtures"] = fixtures;
  j["knockoutSeeds"] = c.knockoutSeeds;
  j["nextId"] = c.nextId;
  j["champion"] = c.champion;
  j["runnerUp"] = c.runnerUp;
  j["finished"] = c.finished;
  return j;
}

namespace {
std::vector<std::string> strings(const Json& j, const char* key) {
  std::vector<std::string> out;
  if (const Json* a = jarr(j, key))
    for (const Json& v : *a)
      if (v.is_string()) out.push_back(v.get<std::string>());
  return out;
}
}  // namespace

bool fromJson(const Json& j, Competition& c, std::string* err) {
  c = Competition{};
  if (!j.is_object()) return fail(err, "Competição inválida.");
  c.id = jstr(j, "id");
  c.name = jstr(j, "name");
  if (c.id.empty() || c.name.empty()) return fail(err, "Competição sem identificação.");
  c.shortName = jstr(j, "shortName", c.name);
  c.kind = jstr(j, "kind", "league");
  c.country = jstr(j, "country");
  c.tier = jint(j, "tier", 1);
  if (const Json* r = jobj(j, "rules")) c.rules = rulesFromJson(*r);
  c.clubs = strings(j, "clubs");
  c.countries = strings(j, "countries");
  const std::vector<std::string> colors = strings(j, "colors");
  if (colors.size() > 0) c.primary = Rgb::hex(colors[0], c.primary);
  if (colors.size() > 1) c.secondary = Rgb::hex(colors[1], c.secondary);
  c.trophy = std::clamp(jint(j, "trophy", 0), 0, 2);
  c.finalVenue = jstr(j, "finalVenue");
  try {
    c.seed = std::stoull(jstr(j, "seed", "1"));
  } catch (...) {
    c.seed = 1;
  }
  if (const Json* st = jarr(j, "stages"))
    for (const Json& sj : *st) {
      Stage s;
      const std::string kind = jstr(sj, "kind", "league");
      s.kind = kind == "groups" ? StageKind::Groups : kind == "knockout" ? StageKind::Knockout : StageKind::League;
      s.name = jstr(sj, "name");
      s.legs = std::clamp(jint(sj, "legs", 1), 1, 2);
      if (const Json* gs = jarr(sj, "groups"))
        for (const Json& g : *gs) {
          std::vector<std::string> group;
          if (g.is_array())
            for (const Json& v : g)
              if (v.is_string()) group.push_back(v.get<std::string>());
          s.groups.push_back(group);
        }
      if (const Json* ts = jarr(sj, "ties"))
        for (const Json& t : *ts) s.ties.push_back(Tie{jstr(t, "a"), jstr(t, "b"), jstr(t, "winner")});
      for (const std::string& d : strings(sj, "dates")) s.dates.push_back(Date::parse(d).value_or(Date{2026, 8, 1}));
      s.drawn = jbool(sj, "drawn", false);
      s.finished = jbool(sj, "finished", false);
      c.stages.push_back(s);
    }
  if (const Json* fx = jarr(j, "fixtures"))
    for (const Json& fj : *fx) {
      Fixture f;
      f.id = jint(fj, "id", 0);
      f.stage = jint(fj, "stage", 0);
      f.group = jint(fj, "group", -1);
      f.round = jint(fj, "round", 1);
      f.leg = jint(fj, "leg", 1);
      f.tie = jint(fj, "tie", -1);
      f.date = Date::parse(jstr(fj, "date")).value_or(Date{2026, 8, 1});
      f.home = jstr(fj, "home");
      f.away = jstr(fj, "away");
      f.venue = jstr(fj, "venue");
      f.played = jbool(fj, "played", false);
      f.hg = jint(fj, "hg", 0);
      f.ag = jint(fj, "ag", 0);
      f.extraTime = jbool(fj, "extraTime", false);
      f.penalties = jbool(fj, "penalties", false);
      f.hp = jint(fj, "hp", 0);
      f.ap = jint(fj, "ap", 0);
      if (const Json* gs = jarr(fj, "goals"))
        for (const Json& g : *gs)
          f.goals.push_back(GoalRecord{jint(g, "minute", 0), jbool(g, "home", true), jstr(g, "player"), jbool(g, "ownGoal", false),
                                       jbool(g, "penalty", false)});
      if (f.stage < 0 || f.stage >= static_cast<int>(c.stages.size())) return fail(err, "Jogo de uma fase que não existe.");
      c.fixtures.push_back(f);
    }
  c.knockoutSeeds = strings(j, "knockoutSeeds");
  c.nextId = std::max(jint(j, "nextId", 1), 1);
  for (const Fixture& f : c.fixtures) c.nextId = std::max(c.nextId, f.id + 1);
  c.champion = jstr(j, "champion");
  c.runnerUp = jstr(j, "runnerUp");
  c.finished = jbool(j, "finished", false);
  return true;
}

}  // namespace rsf::comp
