// The competition engine (official Etapa 3, items 2.1, 3 and 4): leagues,
// knockouts and groups + knockouts with their rules, dates, tables,
// tie-breaks, stages, champions, simulation and saving.
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

#include "TestFramework.hpp"
#include "competitions/Competition.hpp"

using namespace rsf;
using namespace rsf::comp;

namespace {

std::vector<std::string> clubsN(int n) {
  std::vector<std::string> out;
  for (int i = 1; i <= n; ++i) {
    char id[8];
    std::snprintf(id, sizeof(id), "c%02d", i);
    out.push_back(id);
  }
  return out;
}

// c01 is the strongest, then down by one point each
SideStrength strengthOf(const std::string& club) {
  const int i = std::atoi(club.c_str() + 1);
  SideStrength s;
  s.att = s.mid = s.def = s.ovr = 84 - i;
  s.scorers = {{club + "-9", 5.0f}, {club + "-10", 3.0f}, {club + "-7", 2.0f}, {club + "-4", 0.5f}};
  return s;
}

// Plays every fixture in date order (first legs before second ones) with
// simulated results, until the champion. Returns how many were played.
int playAll(Competition& c, uint64_t seed) {
  Rng rng(seed);
  int played = 0;
  for (int guard = 0; guard < 5000 && !c.finished; ++guard) {
    const Fixture* next = nullptr;
    for (const Fixture& f : c.fixtures)
      if (!f.played && (!next || f.date < next->date || (f.date == next->date && f.leg < next->leg) ||
                        (f.date == next->date && f.leg == next->leg && f.id < next->id)))
        next = &f;
    if (!next) break;
    const Result r = simulate(c, *next, strengthOf(next->home), strengthOf(next->away), rng);
    std::string err;
    if (!record(c, next->id, r, &err)) {
      std::printf("    falhou ao registrar %d: %s\n", next->id, err.c_str());
      break;
    }
    ++played;
  }
  return played;
}

// The unplayed fixture between x and y (either venue), recorded as x gx - gy y.
bool playPair(Competition& c, const std::string& x, const std::string& y, int gx, int gy) {
  for (const Fixture& f : c.fixtures)
    if (!f.played && ((f.home == x && f.away == y) || (f.home == y && f.away == x))) {
      Result r;
      r.hg = f.home == x ? gx : gy;
      r.ag = f.home == x ? gy : gx;
      return record(c, f.id, r);
    }
  return false;
}

Competition make(Format format, int clubs, uint64_t seed = 7) {
  Competition c;
  c.id = "teste";
  c.name = "Competição de teste";
  c.rules.format = format;
  c.clubs = clubsN(clubs);
  c.seed = seed;
  return c;
}

}  // namespace

TEST_CASE("competições: liga de pontos corridos — todos contra todos em ida e volta, datas em ordem, tabela e campeão") {
  Competition c = make(Format::League, 20);
  CHECK_EQ(roundCount(c.rules, 20), 38);
  const std::vector<Date> dates = spreadDates(Date{2026, 8, 15}, Date{2027, 5, 23}, 38, {5, 6}, 5);
  REQUIRE(start(c, dates));
  REQUIRE(c.stages.size() == static_cast<size_t>(1));
  CHECK_EQ(c.fixtures.size(), static_cast<size_t>(380));
  std::map<std::string, int> games, home;
  std::set<std::string> pairs;
  std::map<int, std::set<std::string>> perRound;
  std::map<std::string, Date> last;
  bool ordered = true;
  std::vector<const Fixture*> byDate;
  for (const Fixture& f : c.fixtures) byDate.push_back(&f);
  std::stable_sort(byDate.begin(), byDate.end(), [](const Fixture* a, const Fixture* b) { return a->date < b->date; });
  for (const Fixture* f : byDate) {
    ++games[f->home], ++games[f->away], ++home[f->home];
    CHECK(pairs.insert(f->home + ">" + f->away).second);
    CHECK(perRound[f->round].insert(f->home).second);
    CHECK(perRound[f->round].insert(f->away).second);
    CHECK(f->date == dates[static_cast<size_t>(f->round - 1)]);
    for (const std::string* club : {&f->home, &f->away}) {
      if (last.count(*club) && !(last[*club] < f->date)) ordered = false;
      last[*club] = f->date;
    }
  }
  CHECK(ordered);  // nobody plays twice on a date
  for (const std::string& club : c.clubs) {
    CHECK_EQ(games[club], 38);
    CHECK_EQ(home[club], 19);
  }
  CHECK_EQ(playAll(c, 3), 380);
  REQUIRE(c.finished);
  const std::vector<Row> table = standings(c, 0, 0);
  REQUIRE(table.size() == static_cast<size_t>(20));
  CHECK_EQ(c.champion, table[0].club);
  CHECK_EQ(c.runnerUp, table[1].club);
  int points = 0, draws = 0, decided = 0;
  for (const Row& r : table) {
    CHECK_EQ(r.played, 38);
    CHECK_EQ(r.points, 3 * r.won + r.drawn);
    points += r.points;
  }
  for (const Fixture& f : c.fixtures) (f.hg == f.ag ? draws : decided) += 1;
  CHECK_EQ(points, 3 * decided + 2 * draws);
  for (size_t i = 1; i < table.size(); ++i) CHECK(table[i - 1].points >= table[i].points);
  CHECK_EQ(reachedLabel(c, c.champion), std::string("Campeão"));
  CHECK_EQ(reachedLabel(c, table[4].club), std::string("5º lugar"));
  std::printf("  campeão %s com %d pontos; o último %s com %d\n", table[0].club.c_str(), table[0].points, table.back().club.c_str(),
              table.back().points);
}

TEST_CASE("competições: liga com número ímpar de clubes (uma folga por rodada) em turno único") {
  Competition c = make(Format::League, 5);
  c.rules.legs = 1;
  CHECK_EQ(roundCount(c.rules, 5), 5);
  REQUIRE(start(c, spreadDates(Date{2026, 3, 1}, Date{2026, 4, 30}, 5, {}, 3)));
  CHECK_EQ(c.fixtures.size(), static_cast<size_t>(10));
  std::map<std::string, int> games;
  std::map<int, int> perRound;
  for (const Fixture& f : c.fixtures) ++games[f.home], ++games[f.away], ++perRound[f.round];
  for (const auto& club : c.clubs) CHECK_EQ(games[club], 4);
  for (int r = 1; r <= 5; ++r) CHECK_EQ(perRound[r], 2);
  CHECK_EQ(playAll(c, 5), 10);
  CHECK(c.finished);
}

TEST_CASE("competições: critérios de desempate — confronto direto, saldo, gols, vitórias e sorteio, na ordem das regras") {
  // A and B: 6 points, goal difference +1, 3 goals, 2 wins each; B beat A
  auto build = [](std::vector<TieBreak> order) {
    Competition c = make(Format::League, 4);
    c.clubs = {"A", "B", "C", "D"};
    c.rules.legs = 1;
    c.rules.tieBreaks = std::move(order);
    REQUIRE(start(c, {}));
    CHECK(playPair(c, "B", "A", 1, 0));
    CHECK(playPair(c, "A", "C", 2, 1));
    CHECK(playPair(c, "A", "D", 1, 0));
    CHECK(playPair(c, "B", "C", 1, 0));
    CHECK(playPair(c, "B", "D", 1, 2));
    CHECK(playPair(c, "C", "D", 0, 0));
    return c;
  };
  {
    Competition c = build({TieBreak::GoalDifference, TieBreak::GoalsFor, TieBreak::Wins, TieBreak::HeadToHead, TieBreak::Lots});
    const std::vector<Row> t = standings(c, 0, 0);
    CHECK_EQ(t[0].points, 6);
    CHECK_EQ(t[1].points, 6);
    CHECK_EQ(t[0].club, std::string("B"));  // the head-to-head decides
    CHECK_EQ(t[1].club, std::string("A"));
    CHECK(c.finished);
    CHECK_EQ(c.champion, std::string("B"));
  }
  {
    // the goal difference first, when it differs (D: 4 points, C: 1)
    Competition c = build({TieBreak::GoalDifference, TieBreak::HeadToHead});
    const std::vector<Row> t = standings(c, 0, 0);
    CHECK_EQ(t[2].club, std::string("D"));
    CHECK_EQ(t[3].club, std::string("C"));
  }
  {
    // two clubs level in everything (all draws): the lots, the same every time
    Competition c = make(Format::League, 3);
    c.clubs = {"X", "Y", "Z"};
    c.rules.legs = 1;
    c.rules.tieBreaks = {TieBreak::GoalDifference, TieBreak::Lots};
    REQUIRE(start(c, {}));
    CHECK(playPair(c, "X", "Y", 0, 0));
    CHECK(playPair(c, "X", "Z", 0, 0));
    CHECK(playPair(c, "Y", "Z", 0, 0));
    const std::vector<Row> a = standings(c, 0, 0), b = standings(c, 0, 0);
    for (size_t i = 0; i < a.size(); ++i) CHECK_EQ(a[i].club, b[i].club);
  }
}

TEST_CASE("competições: mata-mata de 16 clubes em jogo único — oitavas, quartas, semifinal e final, sempre com um vencedor") {
  Competition c = make(Format::Knockout, 16);
  CHECK_EQ(roundCount(c.rules, 16), 4);
  REQUIRE(start(c, spreadDates(Date{2026, 9, 2}, Date{2026, 12, 9}, 4, {2}, 14)));
  REQUIRE(c.stages.size() == static_cast<size_t>(4));
  CHECK_EQ(c.stages[0].name, std::string("Oitavas de final"));
  CHECK_EQ(c.stages[1].name, std::string("Quartas de final"));
  CHECK_EQ(c.stages[2].name, std::string("Semifinal"));
  CHECK_EQ(c.stages[3].name, std::string("Final"));
  CHECK_EQ(c.stages[0].ties.size(), static_cast<size_t>(8));
  // the two best seeds in opposite halves of the bracket
  int half1 = -1, half2 = -1;
  for (size_t t = 0; t < c.stages[0].ties.size(); ++t) {
    if (c.stages[0].ties[t].a == "c01") half1 = static_cast<int>(t) / 4;
    if (c.stages[0].ties[t].a == "c02") half2 = static_cast<int>(t) / 4;
  }
  CHECK(half1 >= 0 && half2 >= 0 && half1 != half2);
  // a draw without the shoot-out is not a result here
  {
    const Fixture& f = c.fixtures.front();
    Result r;
    r.hg = r.ag = 1;
    std::string err;
    CHECK(!record(c, f.id, r, &err));
    CHECK(!err.empty());
    r.extraTime = true;
    r.penalties = true;
    r.hp = 5;
    r.ap = 4;
    CHECK(record(c, f.id, r, &err));
    CHECK_EQ(c.stages[0].ties[static_cast<size_t>(f.tie)].winner, f.home);
    CHECK(!record(c, f.id, r, &err));  // not twice
  }
  CHECK_EQ(playAll(c, 11), 14);
  REQUIRE(c.finished);
  for (size_t s = 1; s < c.stages.size(); ++s) {
    std::set<std::string> winners;
    for (const Tie& t : c.stages[s - 1].ties) winners.insert(t.winner);
    std::set<std::string> next;
    for (const Tie& t : c.stages[s].ties) next.insert(t.a), next.insert(t.b);
    CHECK(winners == next);
  }
  CHECK(!c.champion.empty());
  CHECK(c.champion != c.runnerUp);
  CHECK_EQ(reachedLabel(c, c.champion), std::string("Campeão"));
  CHECK_EQ(reachedLabel(c, c.runnerUp), std::string("Vice-campeão"));
  int semis = 0;
  for (const auto& club : c.clubs)
    if (reachedLabel(c, club) == "Semifinal") ++semis;
  CHECK_EQ(semis, 2);
  CHECK(!alive(c, c.champion) && !alive(c, c.runnerUp));
}

TEST_CASE("competições: mata-mata de 20 clubes — os 12 melhores de folga e uma fase preliminar com os outros 8") {
  Competition c = make(Format::Knockout, 20);
  REQUIRE(start(c, {}));
  REQUIRE(!c.stages.empty());
  CHECK_EQ(c.stages[0].name, std::string("Fase preliminar"));
  CHECK_EQ(c.stages[1].name, std::string("Oitavas de final"));
  int byes = 0, ties = 0;
  std::set<std::string> byeClubs;
  for (const Tie& t : c.stages[0].ties) {
    if (t.bye()) {
      ++byes;
      byeClubs.insert(t.a);
      CHECK_EQ(t.winner, t.a);
    } else {
      ++ties;
    }
  }
  CHECK_EQ(byes, 12);
  CHECK_EQ(ties, 4);
  for (int i = 0; i < 12; ++i) CHECK(byeClubs.count(c.clubs[static_cast<size_t>(i)]) == 1);
  CHECK_EQ(c.fixtures.size(), static_cast<size_t>(4));
  CHECK_EQ(playAll(c, 2), 4 + 8 + 4 + 2 + 1);
  CHECK(c.finished);
  std::set<std::string> r16;
  for (const Tie& t : c.stages[1].ties) r16.insert(t.a), r16.insert(t.b);
  CHECK_EQ(r16.size(), static_cast<size_t>(16));
}

TEST_CASE("competições: mata-mata de ida e volta — o agregado, os gols fora, a prorrogação e os pênaltis; a final num estádio escolhido") {
  Competition c = make(Format::Knockout, 8);
  c.rules.knockoutLegs = 2;
  c.rules.finalLegs = 1;
  c.rules.awayGoals = true;
  c.finalVenue = "estadio-final";
  CHECK_EQ(roundCount(c.rules, 8), 2 + 2 + 1);
  REQUIRE(start(c, spreadDates(Date{2027, 2, 16}, Date{2027, 5, 29}, 5, {1, 2}, 6)));
  const Stage& qf = c.stages[0];
  CHECK_EQ(qf.name, std::string("Quartas de final"));
  CHECK_EQ(c.fixtures.size(), static_cast<size_t>(8));
  auto legOf = [&](int tie, int leg) -> const Fixture* {
    for (const Fixture& f : c.fixtures)
      if (f.stage == 0 && f.tie == tie && f.leg == leg) return &f;
    return nullptr;
  };
  for (int t = 0; t < 4; ++t) {
    const Fixture* l1 = legOf(t, 1);
    const Fixture* l2 = legOf(t, 2);
    REQUIRE(l1 && l2);
    CHECK(l1->date < l2->date);
    CHECK_EQ(l2->home, qf.ties[static_cast<size_t>(t)].a);  // the better seed at home in the second leg
    CHECK_EQ(l1->home, qf.ties[static_cast<size_t>(t)].b);
  }
  // the second leg cannot come first
  {
    std::string err;
    Result r;
    r.hg = 1;
    CHECK(!record(c, legOf(0, 2)->id, r, &err));
  }
  // tie 0: 2-1 away, 1-0 at home: 2-2, the away goal goes through
  {
    const std::string a = qf.ties[0].a;
    Result r1;
    r1.hg = 2, r1.ag = 1;  // b 2 x 1 a
    CHECK(record(c, legOf(0, 1)->id, r1));
    const Fixture* second = legOf(0, 2);
    Result r2;
    r2.hg = 1, r2.ag = 0;  // a 1 x 0 b
    const Decider d = decider(c, *second);
    CHECK(d.needed && d.secondLeg);
    CHECK_EQ(d.firstHome, 1);
    CHECK_EQ(d.firstAway, 2);
    CHECK_EQ(tieWinner(c, *second, r2), a);
    CHECK(record(c, second->id, r2));
    CHECK_EQ(c.stages[0].ties[0].winner, a);
  }
  // tie 1: 1-1 and 1-1: level on away goals too: the shoot-out
  {
    Result r1;
    r1.hg = 1, r1.ag = 1;
    CHECK(record(c, legOf(1, 1)->id, r1));
    Result r2 = r1;
    std::string err;
    CHECK(!record(c, legOf(1, 2)->id, r2, &err));
    r2.extraTime = true;
    r2.penalties = true;
    r2.hp = 4, r2.ap = 3;
    CHECK(record(c, legOf(1, 2)->id, r2, &err));
    CHECK_EQ(c.stages[0].ties[1].winner, legOf(1, 2)->home);
  }
  CHECK_EQ(playAll(c, 9), 4 + 4 + 1);
  REQUIRE(c.finished);
  const Fixture* final = nullptr;
  for (const Fixture& f : c.fixtures)
    if (f.stage == 2) final = &f;
  REQUIRE(final);
  CHECK_EQ(final->venue, std::string("estadio-final"));
  // without the away goals rule the first tie would have needed a winner
  Competition d = make(Format::Knockout, 8);
  d.rules.knockoutLegs = 2;
  REQUIRE(start(d, {}));
  const Fixture* l1 = nullptr;
  const Fixture* l2 = nullptr;
  for (const Fixture& f : d.fixtures)
    if (f.tie == 0) (f.leg == 1 ? l1 : l2) = &f;
  Result r1;
  r1.hg = 2, r1.ag = 1;
  REQUIRE(record(d, l1->id, r1));
  Result r2;
  r2.hg = 1;
  CHECK(tieWinner(d, *l2, r2).empty());
}

TEST_CASE("competições: grupos + mata-mata — 32 clubes em 8 grupos por potes; nas oitavas, primeiros contra segundos de outros grupos") {
  Competition c = make(Format::GroupsKnockout, 32);
  c.rules.groups = 8;
  c.rules.qualifiers = 2;
  c.rules.legs = 2;
  c.rules.knockoutLegs = 2;
  for (int i = 0; i < 32; ++i) c.countries.push_back(i % 4 == 0 ? "BRA" : i % 4 == 1 ? "ENG" : i % 4 == 2 ? "ESP" : "POR");
  CHECK_EQ(roundCount(c.rules, 32), 6 + 2 + 2 + 2 + 1);
  REQUIRE(start(c, {}));
  const Stage& g = c.stages[0];
  CHECK_EQ(g.name, std::string("Fase de grupos"));
  REQUIRE(g.groups.size() == static_cast<size_t>(8));
  int clashes = 0;
  for (const auto& group : g.groups) {
    CHECK_EQ(group.size(), static_cast<size_t>(4));
    // one club of each pot
    for (int pot = 0; pot < 4; ++pot) {
      int n = 0;
      for (const auto& club : group) {
        const int i = std::atoi(club.c_str() + 1) - 1;
        if (i / 8 == pot) ++n;
      }
      CHECK_EQ(n, 1);
    }
    std::set<std::string> countries;
    for (const auto& club : group) countries.insert(c.countries[static_cast<size_t>(std::atoi(club.c_str() + 1) - 1)]);
    clashes += static_cast<int>(group.size() - countries.size());
  }
  std::printf("  clubes do mesmo país no mesmo grupo: %d\n", clashes);
  CHECK(clashes <= 4);
  CHECK_EQ(c.fixtures.size(), static_cast<size_t>(8 * 12));
  // the group stage first
  Rng rng(4);
  for (int guard = 0; guard < 200 && !c.stages[0].finished; ++guard)
    for (const Fixture& f : c.fixtures)
      if (!f.played && f.stage == 0) {
        record(c, f.id, simulate(c, f, strengthOf(f.home), strengthOf(f.away), rng));
        break;
      }
  REQUIRE(c.stages[0].finished);
  const Stage& r16 = c.stages[1];
  CHECK_EQ(r16.name, std::string("Oitavas de final"));
  REQUIRE(r16.ties.size() == static_cast<size_t>(8));
  std::map<std::string, std::pair<int, int>> place;  // club -> (group, position)
  for (size_t gi = 0; gi < 8; ++gi) {
    const std::vector<Row> t = standings(c, 0, static_cast<int>(gi));
    for (size_t p = 0; p < t.size(); ++p) place[t[p].club] = {static_cast<int>(gi), static_cast<int>(p)};
  }
  for (const Tie& t : r16.ties) {
    CHECK_EQ(place[t.a].second, 0);
    CHECK_EQ(place[t.b].second, 1);
    CHECK(place[t.a].first != place[t.b].first);
  }
  playAll(c, 8);
  REQUIRE(c.finished);
  int out = 0;
  for (const auto& club : c.clubs)
    if (reachedLabel(c, club) == "Fase de grupos") ++out;
  CHECK_EQ(out, 16);
  CHECK(!topScorers(c).empty());
  std::printf("  campeão %s, vice %s; artilheiro %s com %d gols\n", c.champion.c_str(), c.runnerUp.c_str(),
              topScorers(c)[0].first.c_str(), topScorers(c)[0].second);
}

TEST_CASE("competições: grupos de tamanhos diferentes — 10 clubes em 3 grupos e folgas no mata-mata para os melhores primeiros") {
  Competition c = make(Format::GroupsKnockout, 10);
  c.rules.groups = 3;
  c.rules.qualifiers = 2;
  c.rules.legs = 1;
  REQUIRE(start(c, {}));
  std::vector<size_t> sizes;
  for (const auto& g : c.stages[0].groups) sizes.push_back(g.size());
  CHECK(sizes == std::vector<size_t>({4, 3, 3}));
  CHECK_EQ(c.stages[1].name, std::string("Quartas de final"));
  playAll(c, 6);
  REQUIRE(c.finished);
  int byes = 0;
  for (const Tie& t : c.stages[1].ties) byes += t.bye() ? 1 : 0;
  CHECK_EQ(byes, 2);
  CHECK_EQ(c.knockoutSeeds.size(), static_cast<size_t>(6));
}

TEST_CASE("competições: regras que não fecham são recusadas com o motivo") {
  Rules r;
  CHECK(!validate(r, 1).empty());
  r.format = Format::GroupsKnockout;
  r.groups = 4;
  r.qualifiers = 4;
  CHECK(!validate(r, 16).empty());  // as many as the group
  r.qualifiers = 2;
  CHECK(validate(r, 16).empty());
  CHECK(!validate(r, 7).empty());  // groups of fewer than 2
  r.format = Format::League;
  r.pointsWin = 1;
  r.pointsDraw = 1;
  CHECK(!validate(r, 10).empty());
  Competition c = make(Format::League, 4);
  c.clubs[3] = c.clubs[0];
  std::string err;
  CHECK(!start(c, {}, &err));
  CHECK(!err.empty());
}

TEST_CASE("competições: salvar e carregar no meio da competição e seguir jogando igual") {
  Competition a = make(Format::GroupsKnockout, 16, 21);
  a.rules.groups = 4;
  a.rules.knockoutLegs = 2;
  a.finalVenue = "neutro";
  a.primary = Rgb{10, 20, 30};
  REQUIRE(start(a, spreadDates(Date{2026, 8, 1}, Date{2027, 5, 1}, roundCount(a.rules, 16), {2}, 7)));
  Rng rng(5);
  for (int k = 0; k < 30; ++k)
    for (const Fixture& f : a.fixtures)
      if (!f.played) {
        record(a, f.id, simulate(a, f, strengthOf(f.home), strengthOf(f.away), rng));
        break;
      }
  Competition b;
  std::string err;
  REQUIRE(fromJson(toJson(a), b, &err));
  CHECK(toJson(a) == toJson(b));
  CHECK(b.primary == a.primary);
  CHECK_EQ(playAll(a, 77), playAll(b, 77));
  CHECK(a.finished && b.finished);
  CHECK_EQ(a.champion, b.champion);
  CHECK(toJson(a) == toJson(b));
}

TEST_CASE("competições: simulação — mando de campo, força dos times, artilheiros e decisão por pênaltis") {
  Rng rng(99);
  Rules rules;
  SideStrength even;
  even.scorers = {{"a", 6.0f}, {"b", 2.0f}, {"c", 1.0f}};
  int home = 0, draw = 0, goals = 0;
  std::map<std::string, int> scorers;
  const int n = 4000;
  for (int i = 0; i < n; ++i) {
    const Result r = simulateMatch(even, even, false, Decider{}, rules, rng);
    home += r.hg > r.ag ? 1 : 0;
    draw += r.hg == r.ag ? 1 : 0;
    goals += r.hg + r.ag;
    CHECK_EQ(static_cast<int>(r.goals.size()), r.hg + r.ag);
    for (const GoalRecord& g : r.goals)
      if (!g.ownGoal) ++scorers[g.player];
  }
  const double pHome = static_cast<double>(home) / n, pDraw = static_cast<double>(draw) / n, avg = static_cast<double>(goals) / n;
  std::printf("  times iguais: vitória do mandante %.0f%%, empate %.0f%%, %.2f gols por jogo; gols de a/b/c %d/%d/%d\n", pHome * 100,
              pDraw * 100, avg, scorers["a"], scorers["b"], scorers["c"]);
  CHECK(pHome > 0.38 && pHome < 0.52);
  CHECK(pDraw > 0.20 && pDraw < 0.33);
  CHECK(avg > 2.2 && avg < 3.1);
  CHECK(scorers["a"] > scorers["b"] && scorers["b"] > scorers["c"]);
  SideStrength strong, weak;
  strong.att = strong.mid = strong.def = strong.ovr = 82;
  weak.att = weak.mid = weak.def = weak.ovr = 66;
  int strongWins = 0;
  for (int i = 0; i < 2000; ++i) {
    const Result r = simulateMatch(weak, strong, false, Decider{}, rules, rng);
    strongWins += r.ag > r.hg ? 1 : 0;
  }
  std::printf("  forte fora contra fraco em casa: vence %.0f%%\n", strongWins / 20.0);
  CHECK(strongWins > 1300);
  // a winner is always found where it is needed
  Decider d;
  d.needed = true;
  int shootouts = 0;
  for (int i = 0; i < 1000; ++i) {
    const Result r = simulateMatch(even, even, true, d, rules, rng);
    const bool level = r.hg == r.ag;
    if (level) {
      CHECK(r.extraTime);
      CHECK(r.penalties);
      CHECK(r.hp != r.ap);
      ++shootouts;
    }
  }
  CHECK(shootouts > 50);
}

TEST_CASE("competições: datas espalhadas no período, nos dias da semana pedidos e com o intervalo mínimo") {
  const Date from{2026, 8, 15}, to{2027, 5, 23};
  const std::vector<Date> d = spreadDates(from, to, 38, {5, 6}, 5);
  REQUIRE(d.size() == static_cast<size_t>(38));
  CHECK(d.front() == from || d.front().weekday() >= 5);
  for (size_t i = 0; i < d.size(); ++i) {
    CHECK(!(d[i] < from) && !(to < d[i]));
    CHECK(d[i].weekday() == 5 || d[i].weekday() == 6);
    if (i) CHECK(d[i].toDays() - d[i - 1].toDays() >= 5);
  }
  // a window too short for them: in order and apart, past its end
  const std::vector<Date> e = spreadDates(Date{2026, 3, 1}, Date{2026, 3, 20}, 10, {2}, 7);
  REQUIRE(e.size() == static_cast<size_t>(10));
  for (size_t i = 1; i < e.size(); ++i) CHECK(e[i].toDays() - e[i - 1].toDays() >= 7);
}
