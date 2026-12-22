#include "career/Season.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <set>

#include "career/Market.hpp"
#include "career/News.hpp"
#include "career/Press.hpp"
#include "career/Sponsors.hpp"
#include "career/Training.hpp"
#include "career/Universe.hpp"
#include "career/World.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "teams/Formation.hpp"

namespace rsf::career {

namespace {

uint64_t mix(uint64_t a, uint64_t b) {
  uint64_t z = a ^ (b + 0x9E3779B97F4A7C15ull + (a << 6) + (a >> 2));
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

}  // namespace

// ---------------------------------------------------------------------------
// The rules of each country's league (the criteria of its regulations) and
// the yellow cards that lead to a ban.
// ---------------------------------------------------------------------------
std::vector<comp::TieBreak> leagueTieBreaks(const std::string& country) {
  using T = comp::TieBreak;
  if (country == "BRA") return {T::Wins, T::GoalDifference, T::GoalsFor, T::HeadToHead, T::Lots};
  if (country == "ESP") return {T::HeadToHead, T::GoalDifference, T::GoalsFor, T::Lots};
  return {T::GoalDifference, T::GoalsFor, T::HeadToHead, T::Lots};
}

// the bottom zone shown in the table (the data has no lower divisions)
int relegationZone(const std::string& country, int clubs) {
  if (clubs < 10) return 0;
  return country == "BRA" ? 4 : 3;
}

namespace {

int yellowLimit(const comp::Competition& c) { return c.kind == "league" && c.country != "BRA" ? 5 : 3; }

// ---------------------------------------------------------------------------
// Strengths
// ---------------------------------------------------------------------------
// How likely each position scores from open play. With the finishing
// factor, a strong striker gets about 25% of his team's open-play goals and
// the designated taker the penalties: about a third of the team's goals in
// all, as the leading scorers of the leagues in the data do (25 to 35%).
float scorerWeight(Pos p) {
  switch (p) {
    case Pos::ST: return 2.0f;
    case Pos::LW:
    case Pos::RW: return 2.4f;
    case Pos::CAM: return 2.3f;
    case Pos::LM:
    case Pos::RM: return 1.9f;
    case Pos::CM: return 1.25f;
    case Pos::CDM: return 0.6f;
    case Pos::LWB:
    case Pos::RWB: return 0.6f;
    case Pos::LB:
    case Pos::RB: return 0.45f;
    case Pos::CB: return 0.55f;  // the set pieces
    case Pos::GK: return 0.0f;
  }
  return 1.0f;
}

float finishing(const Player& p) {
  const Attributes& a = p.attributes;
  const float f = (2.0f * a.get(Attr::Finishing) + a.get(Attr::Positioning) + a.get(Attr::ShotPower) + 0.5f * a.get(Attr::Heading)) / 4.5f;
  return std::pow(std::max(20.0f, f) / 70.0f, 2.5f);
}

comp::SideStrength strengthOf(const std::vector<Player>& squad, const std::string& formationId, Lineup* xiOut) {
  comp::SideStrength s;
  if (squad.empty()) return s;
  const Formation& f = formationById(formationId);
  const Lineup xi = autoLineup(squad, f, 0);
  const TeamRatings r = teamRatings(squad, xi);
  s.att = r.att;
  s.mid = r.mid;
  s.def = r.def;
  s.ovr = r.ovr;
  float bestTaker = 0;
  for (size_t k = 0; k < xi.starters.size(); ++k) {
    const int idx = xi.starters[k];
    if (idx < 0 || idx >= static_cast<int>(squad.size())) continue;
    const Player& p = squad[static_cast<size_t>(idx)];
    const float w = scorerWeight(f.slots[k].pos) * finishing(p);
    if (w > 0) s.scorers.push_back({p.id, w});
    // the penalty taker: the coolest finisher on the pitch
    const float taker = finishing(p) * (0.6f + p.attributes.get(Attr::Composure) / 99.0f);
    if (!p.isGoalkeeper() && taker > bestTaker) {
      bestTaker = taker;
      s.penaltyTaker = p.id;
    }
  }
  if (xiOut) *xiOut = xi;
  return s;
}

// The strengths of the clubs met in a day (the database squads do not
// change during a day; the managed club's depends on who is available).
class Strengths {
 public:
  Strengths(const Database& db, const CareerSave& c) : db_(db), c_(c) {}
  comp::SideStrength get(const std::string& club, const std::string& competitionId, Lineup* xi = nullptr,
                         std::vector<Player>* squadOut = nullptr) {
    if (club == c_.clubId) {
      std::vector<Player> squad = squadFor(db_, c_, club, competitionId);
      Lineup l;
      comp::SideStrength s = strengthOf(squad, c_.formationId, &l);
      // tired legs: the XI's average condition
      float sum = 0;
      int n = 0;
      for (int idx : l.starters)
        if (idx >= 0 && idx < static_cast<int>(squad.size())) {
          const SquadStatus* st = findStatus(c_, squad[static_cast<size_t>(idx)].id);
          sum += st ? static_cast<float>(st->fitness) : 100.0f;
          ++n;
        }
      const int pen = n ? static_cast<int>(std::lround((100.0f - sum / n) / 8.0f)) : 0;
      // the squad's mood, its understanding of the system and the match's preparation (item 2.3)
      std::vector<std::string> xiIds;
      for (int idx : l.starters)
        if (idx >= 0 && idx < static_cast<int>(squad.size())) xiIds.push_back(squad[static_cast<size_t>(idx)].id);
      std::string key;
      if (auto m = matchToday(c_)) key = matchKey(c_, *m);
      const int edge = trainingEdge(c_, xiIds, key) - pen;
      s.att += edge;
      s.mid += edge;
      s.def += edge;
      s.ovr += edge;
      if (xi) *xi = l;
      if (squadOut) *squadOut = std::move(squad);
      return s;
    }
    auto it = cache_.find(club);
    if (it != cache_.end()) return it->second;
    return cache_[club] = strengthOf(clubSquad(db_, c_, club), "4-3-3", nullptr);
  }

 private:
  const Database& db_;
  const CareerSave& c_;
  std::map<std::string, comp::SideStrength> cache_;
};

// ---------------------------------------------------------------------------
// Dates
// ---------------------------------------------------------------------------
int weekOf(int day) { return day - Date::fromDays(day).weekday(); }  // the Monday

struct Calendar {
  std::vector<int> busy;      // days the league plays (sorted)
  std::set<int> takenWeeks;   // weeks a cup already plays in
};

bool restOk(int day, const std::vector<int>& busy, int rest) {
  auto it = std::lower_bound(busy.begin(), busy.end(), day - rest + 1);
  return it == busy.end() || *it >= day + rest;
}

// The dates of a cup: its blocks (a matchday: 1 date; a round of two legs:
// 2, a week apart) spread from `from` to `to`, on the weekdays given, at
// least `rest` days from the league's matches and never in a week another
// cup plays in.
std::vector<Date> planCup(const std::vector<int>& blocks, int from, int to, const std::vector<int>& weekdays, Calendar& cal,
                          int rest) {
  std::vector<int> cand;
  for (int d = from; d <= to + 150; ++d) {
    const int wd = Date::fromDays(d).weekday();
    if (!weekdays.empty() && std::find(weekdays.begin(), weekdays.end(), wd) == weekdays.end()) continue;
    if (cal.takenWeeks.count(weekOf(d))) continue;
    if (!restOk(d, cal.busy, rest)) continue;
    cand.push_back(d);
  }
  std::vector<int> chosen;
  int prev = INT_MIN / 2;
  const int n = static_cast<int>(blocks.size());
  constexpr int kGap = 6;  // one cup match a week at most
  auto nextAfter = [&](int day) {
    for (int x : cand)
      if (x >= day) return x;
    return std::max(day, prev + 7);
  };
  for (int u = 0; u < n; ++u) {
    const int target = n == 1 ? to : from + static_cast<int>(static_cast<long long>(to - from) * u / (n - 1));
    int best = -1;
    for (size_t k = 0; k < cand.size(); ++k) {
      if (cand[k] < prev + kGap) continue;
      if (best < 0 || std::abs(cand[k] - target) < std::abs(cand[static_cast<size_t>(best)] - target)) best = static_cast<int>(k);
      if (cand[k] > target) break;  // sorted: further on is only further away
    }
    int d = best >= 0 ? cand[static_cast<size_t>(best)] : nextAfter(prev + kGap);
    chosen.push_back(d);
    prev = d;
    for (int leg = 1; leg < blocks[static_cast<size_t>(u)]; ++leg) {
      d = nextAfter(prev + kGap);
      chosen.push_back(d);
      prev = d;
    }
  }
  std::vector<Date> out;
  for (int d : chosen) {
    cal.takenWeeks.insert(weekOf(d));
    out.push_back(Date::fromDays(d));
  }
  return out;
}

// ---------------------------------------------------------------------------
// The competitions
// ---------------------------------------------------------------------------
std::vector<std::string> byStrength(const Database& db, const CareerSave& c, std::vector<std::string> clubs) {
  std::map<std::string, int> ovr;
  for (const auto& id : clubs) {
    const std::vector<Player> sq = clubSquad(db, c, id);
    ovr[id] = sq.empty() ? 0 : clubStrength(sq).ovr;
  }
  std::stable_sort(clubs.begin(), clubs.end(), [&](const std::string& a, const std::string& b) { return ovr[a] > ovr[b]; });
  return clubs;
}

// The clubs of a league, in the order of its last table (when there is one),
// else by squad strength.
std::vector<std::string> leagueOrder(const Database& db, const CareerSave& c, const League& l,
                                     const std::map<std::string, std::vector<std::string>>& order) {
  auto it = order.find(l.id);
  if (it == order.end()) return byStrength(db, c, l.clubs);
  std::vector<std::string> out;
  for (const auto& id : it->second)
    if (std::find(l.clubs.begin(), l.clubs.end(), id) != l.clubs.end()) out.push_back(id);
  std::vector<std::string> rest;
  for (const auto& id : l.clubs)
    if (std::find(out.begin(), out.end(), id) == out.end()) rest.push_back(id);
  for (const auto& id : byStrength(db, c, rest)) out.push_back(id);
  return out;
}

void fillLeague(const League& l, const CareerSave& c, comp::Competition& L, int quota) {
  L.id = l.id;
  L.name = l.name;
  L.shortName = l.shortName.empty() ? l.name : l.shortName;
  L.kind = "league";
  L.country = l.country;
  L.tier = l.tier;
  L.rules.format = comp::Format::League;
  L.rules.legs = 2;
  L.rules.tieBreaks = leagueTieBreaks(l.country);
  L.rules.promoted = quota;
  L.rules.relegated = relegationZone(l.country, static_cast<int>(l.clubs.size()));
  L.primary = l.primary;
  L.secondary = l.secondary;
  L.trophy = 0;
  if (L.seed <= 1) L.seed = mix(hashString(c.id), hashString(l.id + "|" + c.season));
}

// A league of a scenario: its rules (turns, points, criteria, the zones of
// its divisions and of the competitions taking its best), colours and trophy.
void fillScenarioLeague(const Scenario& s, const ScenarioLeague& sl, const CareerSave& c, comp::Competition& L) {
  L.id = sl.id;
  L.name = sl.name;
  L.shortName = sl.shortName.empty() ? sl.name : sl.shortName;
  L.kind = "league";
  L.country = sl.country;
  L.tier = sl.tier;
  L.rules = scenario::leagueRules(s, sl);
  L.primary = sl.primary;
  L.secondary = sl.secondary;
  L.trophy = sl.trophy;
  if (L.seed <= 1) L.seed = mix(hashString(c.id), hashString(sl.id + "|" + c.season));
}

}  // namespace

const Stadium* biggestStadium(const Database& db, const std::string& country, int rank) {
  std::vector<const Stadium*> list;
  for (const Stadium* s : db.stadiums())
    if (s && (country.empty() || s->country == country) && s->capacity > 0) list.push_back(s);
  std::stable_sort(list.begin(), list.end(), [](const Stadium* a, const Stadium* b) {
    if (a->capacity != b->capacity) return a->capacity > b->capacity;
    return a->id < b->id;
  });
  if (list.empty()) return nullptr;
  return list[static_cast<size_t>(rank) % list.size()];
}

void nationalCupModel(const Database& db, const std::string& country, comp::Competition& N) {
  N.id = kNationalCupId;
  N.name = kNationalCupName;
  N.shortName = kNationalCupName;
  N.kind = "cup";
  N.country = country;
  N.primary = Rgb{176, 132, 36};
  N.secondary = Rgb{18, 54, 40};
  N.trophy = 1;
  N.rules = comp::Rules{};
  N.rules.format = comp::Format::Knockout;
  // two legs in Brazil (and a final of two legs); one match elsewhere, the
  // final at the country's biggest stadium
  const bool bra = country == "BRA";
  N.rules.knockoutLegs = bra ? 2 : 1;
  N.rules.finalLegs = bra ? 2 : 1;
  N.rules.awayGoals = false;
  N.finalVenue.clear();
  if (!bra)
    if (const Stadium* s = biggestStadium(db, country)) N.finalVenue = s->id;
}

void internationalCupModel(const Database& db, int clubs, int venueRank, comp::Competition& I) {
  I.id = kInternationalCupId;
  I.name = kInternationalCupName;
  I.shortName = "Copa Internacional";
  I.kind = "international";
  I.primary = Rgb{18, 36, 92};
  I.secondary = Rgb{214, 222, 236};
  I.trophy = 2;
  I.rules = comp::Rules{};
  I.rules.format = comp::Format::GroupsKnockout;
  I.rules.groups = clubs >= 32 ? 8 : 4;
  I.rules.qualifiers = 2;
  I.rules.legs = 2;
  I.rules.knockoutLegs = 2;
  I.rules.finalLegs = 1;
  I.rules.awayGoals = false;
  I.rules.tieBreaks = {comp::TieBreak::HeadToHead, comp::TieBreak::GoalDifference, comp::TieBreak::GoalsFor, comp::TieBreak::Wins,
                       comp::TieBreak::Lots};
  I.rules.promoted = 2;
  I.finalVenue.clear();
  if (const Stadium* s = biggestStadium(db, "", venueRank)) I.finalVenue = s->id;
}

namespace {

int countryQuota(const std::map<std::string, int>& quotas, const std::string& leagueId) {
  auto it = quotas.find(leagueId);
  return it == quotas.end() ? 0 : it->second;
}

std::string clubName(const Database& db, const std::string& id) {
  const Club* c = db.club(id);
  return c ? c->name : id;
}

void post(CareerSave& c, const std::string& from, const std::string& category, const std::string& subject, const std::string& body) {
  mail(c, from, category, subject, body);
}

// ---------------------------------------------------------------------------
// Results of the managed club
// ---------------------------------------------------------------------------
std::string injuryName(Rng& rng, int days) {
  static const char* kShort[] = {"desconforto muscular", "pancada no tornozelo", "contusão na coxa", "dores nas costas",
                                 "entorse leve no tornozelo"};
  static const char* kMid[] = {"lesão na coxa", "estiramento na panturrilha", "lesão muscular na posterior da coxa",
                               "entorse no joelho", "lesão no adutor"};
  static const char* kLong[] = {"lesão no ligamento do joelho", "fratura no pé", "lesão grave na coxa",
                                "ruptura muscular na panturrilha"};
  if (days <= 10) return kShort[rng.range(0, 4)];
  if (days <= 35) return kMid[rng.range(0, 4)];
  return kLong[rng.range(0, 3)];
}

int injuryLength(Rng& rng) {
  const double u = rng.uniform();
  if (u < 0.6) return rng.range(3, 10);
  if (u < 0.9) return rng.range(11, 35);
  return rng.range(36, 110);
}

// The board's confidence after a match of the club.
void boardAfter(CareerSave& c, bool won, bool drawn, int myOvr, int theirOvr) {
  const float strict = 0.55f + 0.225f * static_cast<float>(c.boardStrictness);  // 0.55 .. 1.45
  float d = 0;
  if (won) d = 2.0f + (theirOvr > myOvr + 2 ? 1.5f : 0.0f);
  else if (drawn) d = theirOvr > myOvr + 2 ? 0.8f : (theirOvr + 4 < myOvr ? -1.2f : 0.0f);
  else d = -2.5f - (theirOvr + 3 < myOvr ? 1.5f : 0.0f);
  if (d < 0) d *= strict;
  else d /= strict;
  c.boardConfidence = std::clamp(c.boardConfidence + static_cast<int>(std::lround(d)), 0, 100);
}

// What the match did to the club's squad: the bans served and new ones,
// the minutes in the legs, the goals, the injuries.
void applyToSquad(const Database& db, CareerSave& c, const comp::Competition& comp, const comp::Fixture& f,
                  const comp::Result& r, const std::vector<std::string>& played, const std::vector<PlayedMatch::Card>& cards,
                  bool injuries, Rng& rng, std::vector<std::string>& notes, std::vector<std::string>* injured) {
  const bool home = f.home == c.clubId;
  // the bans of this competition are served by this match
  for (SquadStatus& s : c.status) {
    auto it = s.bans.find(comp.id);
    if (it != s.bans.end() && it->second > 0) {
      --it->second;
      if (it->second == 0) s.bans.erase(it);
    }
  }
  for (const std::string& id : played) {
    SquadStatus& s = statusOf(c, id);
    ++s.apps;
    const Player* p = nullptr;
    for (const Player& q : c.squad)
      if (q.id == id) p = &q;
    const int stamina = p ? p->attributes.get(Attr::Stamina) : 70;
    s.fitness = std::clamp(s.fitness - (30 - stamina / 6) - rng.range(0, 4), 25, 100);
  }
  for (const comp::GoalRecord& g : r.goals)
    if (g.home == home && !g.ownGoal && !g.player.empty())
      for (const Player& p : c.squad)
        if (p.id == g.player) ++statusOf(c, g.player).goals;
  const int limit = yellowLimit(comp);
  for (const PlayedMatch::Card& card : cards) {
    SquadStatus& s = statusOf(c, card.playerId);
    std::string name = card.playerId;
    for (const Player& p : c.squad)
      if (p.id == card.playerId) name = p.name;
    if (card.kind == 1) {
      ++s.yellowCards;
      if (++s.yellows[comp.id] >= limit) {
        s.yellows[comp.id] = 0;
        s.bans[comp.id] += 1;
        notes.push_back(str::fmt("%s recebeu o %dº cartão amarelo e está suspenso do próximo jogo (%s).", name.c_str(), limit,
                                 comp.shortName.c_str()));
      }
    } else {
      ++s.redCards;
      const int games = card.kind == 3 ? 1 : 2;
      s.bans[comp.id] += games;
      notes.push_back(str::fmt("%s foi expulso e cumprirá %d jogo(s) de suspensão (%s).", name.c_str(), games, comp.shortName.c_str()));
    }
  }
  if (injuries)
    for (const std::string& id : played) {
      if (rng.uniform() >= 0.011) continue;
      SquadStatus& s = statusOf(c, id);
      if (s.injuryDays > 0) continue;
      s.injuryDays = injuryLength(rng);
      s.injury = injuryName(rng, s.injuryDays);
      std::string name = id;
      for (const Player& p : c.squad)
        if (p.id == id) name = p.name;
      const std::string time = s.injuryDays < 14 ? str::fmt("%d dias", s.injuryDays) : str::fmt("cerca de %d semanas", s.injuryDays / 7);
      notes.push_back(str::fmt("%s sofreu %s e deve ficar fora por %s.", name.c_str(), s.injury.c_str(), time.c_str()));
      post(c, "Departamento médico", "staff", "Lesão: " + name,
           name + " sofreu " + s.injury + " no jogo contra o " + clubName(db, home ? f.away : f.home) + ". Previsão de retorno: " +
               c.currentDate.addDays(s.injuryDays).br() + ".");
      newsOfInjury(db, c, id, s.injury, s.injuryDays);
      if (injured) injured->push_back(id);
    }
}

// The cards of a simulated match for the club's players.
std::vector<PlayedMatch::Card> simulatedCards(const CareerSave& c, const std::vector<std::string>& played, Rng& rng) {
  std::vector<PlayedMatch::Card> out;
  for (const std::string& id : played) {
    int aggression = 60;
    for (const Player& p : c.squad)
      if (p.id == id) aggression = p.attributes.get(Attr::Aggression);
    const double y = 0.07 + 0.10 * aggression / 99.0;
    const double u = rng.uniform();
    if (u < 0.005) out.push_back({id, 2});
    else if (u < y) {
      if (rng.uniform() < 0.05) out.push_back({id, 3});
      else out.push_back({id, 1});
    }
  }
  return out;
}

struct DayPlay {
  std::vector<MatchRef> matches;
};

// Every match still to play up to today, but the managed club's.
DayPlay playOthers(const Database& /*db*/, CareerSave& c, Strengths& st) {
  DayPlay out;
  const Date today = c.currentDate;
  for (int guard = 0; guard < 4000; ++guard) {
    int ci = -1;
    const comp::Fixture* next = nullptr;
    for (size_t k = 0; k < c.competitions.size(); ++k)
      for (const comp::Fixture& f : c.competitions[k].fixtures) {
        if (f.played || today < f.date || f.involves(c.clubId)) continue;
        if (!next || f.date < next->date || (f.date == next->date && (f.leg < next->leg || (f.leg == next->leg && f.id < next->id)))) {
          next = &f;
          ci = static_cast<int>(k);
        }
      }
    if (!next) break;
    comp::Competition& comp = c.competitions[static_cast<size_t>(ci)];
    const comp::Fixture f = *next;
    Rng rng(mix(comp.seed, static_cast<uint64_t>(f.id) * 7919u + static_cast<uint64_t>(c.seasonNumber)));
    const comp::Result r = comp::simulate(comp, f, st.get(f.home, comp.id), st.get(f.away, comp.id), rng);
    std::string err;
    if (!comp::record(comp, f.id, r, &err)) break;  // never: the fixture was playable
    out.matches.push_back({ci, f.id});
  }
  return out;
}

// What changes when a knockout stage with the club is drawn, or the club is out.
struct CupWatch {
  std::map<std::string, int> stage;  // competition -> its current stage
  std::map<std::string, bool> alive;
  std::set<std::string> finished;
};
CupWatch watch(const CareerSave& c) {
  CupWatch w;
  for (const comp::Competition& k : c.competitions) {
    w.stage[k.id] = comp::currentStage(k);
    w.alive[k.id] = comp::takesPart(k, c.clubId) && comp::alive(k, c.clubId);
    if (k.finished) w.finished.insert(k.id);
  }
  return w;
}

void announce(const Database& db, CareerSave& c, const CupWatch& before) {
  for (comp::Competition& k : c.competitions) {
    if (k.kind == "league") continue;
    const bool wasAlive = before.alive.count(k.id) ? before.alive.at(k.id) : false;
    const bool isAlive = comp::takesPart(k, c.clubId) && comp::alive(k, c.clubId);
    const int stage = comp::currentStage(k);
    if (wasAlive && !isAlive && k.champion != c.clubId) {
      post(c, "Diretoria", "board", "Fim da campanha: " + k.shortName,
           "O " + clubName(db, c.clubId) + " está eliminado: " + k.name + " (" + comp::reachedLabel(k, c.clubId) +
               "). A diretoria espera uma reação nas outras competições.");
      c.boardConfidence = std::max(0, c.boardConfidence - 3);
      newsOfElimination(db, c, k);
    }
    if (isAlive && before.stage.count(k.id) && before.stage.at(k.id) != stage && stage < static_cast<int>(k.stages.size())) {
      const comp::Stage& s = k.stages[static_cast<size_t>(stage)];
      if (s.kind == comp::StageKind::Knockout && s.drawn) {
        for (const comp::Tie& t : s.ties) {
          if (t.a != c.clubId && t.b != c.clubId) continue;
          std::string body;
          if (t.bye()) {
            body = "O " + clubName(db, c.clubId) + " folga nesta fase e já está classificado para a seguinte.";
          } else {
            const std::string opp = clubName(db, t.a == c.clubId ? t.b : t.a);
            body = "Sorteio da " + k.name + " — " + s.name + ": " + clubName(db, c.clubId) + " x " + opp + ".";
            for (const comp::Fixture& f : k.fixtures)
              if (f.stage == stage && f.involves(c.clubId) && !f.played)
                body += "\n• " + matchLabel(k, f) + ": " + f.date.longPt() + (f.home == c.clubId ? " (em casa)" : " (fora)");
          }
          post(c, k.shortName, "calendar", k.shortName + ": " + s.name, body);
          newsOfDraw(db, c, k, s.name, t.bye() ? std::string() : (t.a == c.clubId ? t.b : t.a));
        }
      }
    }
    if (k.finished && k.champion == c.clubId && wasAlive) {
      post(c, "Diretoria", "board", "Campeão: " + k.name,
           "Parabéns! O " + clubName(db, c.clubId) + " é campeão da " + k.name + ". A diretoria e a torcida comemoram o título.");
      c.boardConfidence = std::min(100, c.boardConfidence + 15);
      c.press.fanSupport = std::min(100, c.press.fanSupport + 12);
      c.press.special.push_back("title:" + k.id);
    }
    if (k.finished && !before.finished.count(k.id)) newsOfChampion(db, c, k);
  }
  for (comp::Competition& k : c.competitions) {
    if (k.kind != "league" || !k.finished || before.finished.count(k.id)) continue;
    newsOfChampion(db, c, k);
    if (k.champion != c.clubId) continue;
    post(c, "Diretoria", "board", "Campeão: " + k.name,
         "Parabéns! O " + clubName(db, c.clubId) + " é campeão da " + k.name + ". A diretoria e a torcida comemoram o título.");
    c.boardConfidence = std::min(100, c.boardConfidence + 15);
    c.press.fanSupport = std::min(100, c.press.fanSupport + 12);
    c.press.special.push_back("title:" + k.id);
  }
}

// The end of a day of the career: the market, the sponsors, the week's money.
void endOfDay(const Database& db, CareerSave& c) {
  marketDay(db, c);
  sponsorDay(db, c);
  if (c.currentDate.weekday() == 6) c.finances.balance += c.finances.incomeWeekly - c.finances.wagesWeekly;  // Sunday
}

// The strength rank of the club in its league with the squads of the career.
int careerStrengthRank(const Database& db, const CareerSave& c, int* clubs) {
  const std::optional<League> l = universeLeague(db, c, c.leagueId);
  if (!l) return 1;
  SquadCache squads(db, c);
  const int mine = squads.overall(c.clubId);
  int rank = 1;
  for (const std::string& id : l->clubs)
    if (id != c.clubId && squads.overall(id) > mine) ++rank;
  if (clubs) *clubs = static_cast<int>(l->clubs.size());
  return rank;
}

}  // namespace

// ---------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------
comp::SideStrength sideStrength(const std::vector<Player>& squad, const std::string& formationId) {
  return strengthOf(squad, formationId, nullptr);
}

std::vector<Player> squadFor(const Database& db, const CareerSave& c, const std::string& clubId, const std::string& competitionId) {
  if (clubId != c.clubId) return clubSquad(db, c, clubId);
  std::vector<Player> out;
  std::vector<const Player*> tired;
  for (const Player& p : c.squad) {
    if (!unavailableReason(c, p, competitionId).empty()) continue;
    const SquadStatus* st = findStatus(c, p.id);
    if (st && st->fitness < 55) tired.push_back(&p);
    else out.push_back(p);
  }
  std::stable_sort(tired.begin(), tired.end(), [&](const Player* a, const Player* b) {
    return findStatus(c, a->id)->fitness > findStatus(c, b->id)->fitness;
  });
  for (const Player* p : tired)
    if (out.size() < 16) out.push_back(*p);
  return out;
}

std::string nextSeasonLabel(const std::string& season) {
  const size_t slash = season.find('/');
  if (slash != std::string::npos) {
    const int a = std::atoi(season.substr(0, slash).c_str());
    if (a > 0) return str::fmt("%d/%02d", a + 1, (a + 2) % 100);
  }
  const int y = std::atoi(season.c_str());
  return y > 0 ? std::to_string(y + 1) : season;
}

Date addYears(const Date& d, int years) {
  Date out{d.year + years, d.month, d.day};
  if (!Date::valid(out.year, out.month, out.day)) out.day = Date::daysInMonth(out.year, out.month);
  return out;
}

std::map<std::string, int> internationalQuotas(const Database& db) { return internationalQuotas(db, db.leagues()); }

std::map<std::string, int> internationalQuotas(const Database& db, const std::vector<League>& leagues) {
  std::map<std::string, int> out;
  std::vector<const League*> ls;
  std::set<std::string> countries;
  int total = 0;
  for (const League& l : leagues)
    if (l.tier == 1 && l.clubs.size() >= 4) {
      ls.push_back(&l);
      countries.insert(l.country);
      total += static_cast<int>(l.clubs.size());
    }
  if (countries.size() < 2 || total < 16) return out;
  const int size = total >= 96 ? 32 : 16;
  // shares in proportion to the leagues' sizes (largest remainder; the
  // league with the stronger top clubs first on a tie)
  std::map<std::string, double> top;
  for (const League* l : ls) {
    std::vector<int> ovr;
    for (const auto& id : l->clubs) ovr.push_back(clubStrength(db.squad(id)).ovr);
    std::sort(ovr.rbegin(), ovr.rend());
    double sum = 0;
    for (size_t i = 0; i < ovr.size() && i < 5; ++i) sum += ovr[i];
    top[l->id] = sum;
  }
  int given = 0;
  std::vector<std::pair<double, const League*>> rem;
  for (const League* l : ls) {
    const double share = static_cast<double>(size) * l->clubs.size() / total;
    const int q = std::min(static_cast<int>(share), static_cast<int>(l->clubs.size()) - 1);
    out[l->id] = q;
    given += q;
    rem.push_back({share - q + top[l->id] * 1e-6, l});
  }
  std::stable_sort(rem.begin(), rem.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  for (size_t i = 0; given < size && !rem.empty(); i = (i + 1) % rem.size()) {
    out[rem[i].second->id] += 1;
    ++given;
  }
  return out;
}

std::map<std::string, std::vector<std::string>> internationalQualifiers(const Database& db,
                                                                         const std::map<std::string, std::vector<std::string>>& order,
                                                                         const std::map<std::string, std::string>& cupWinners) {
  std::map<std::string, std::vector<std::string>> out;
  for (const auto& [leagueId, quota] : internationalQuotas(db)) {
    const League* l = db.league(leagueId);
    if (!l) continue;
    // without a table, the clubs by the strength of their original squads
    static const CareerSave kNoCareer;
    std::vector<std::string> ranked = leagueOrder(db, kNoCareer, *l, order);
    std::vector<std::string> q(ranked.begin(), ranked.begin() + std::min<std::ptrdiff_t>(quota, static_cast<std::ptrdiff_t>(ranked.size())));
    // the national cup winner goes in, in place of the last one of the league
    auto cw = cupWinners.find(l->country);
    if (cw != cupWinners.end() && !q.empty() && std::find(q.begin(), q.end(), cw->second) == q.end() &&
        std::find(l->clubs.begin(), l->clubs.end(), cw->second) != l->clubs.end())
      q.back() = cw->second;
    out[leagueId] = q;
  }
  return out;
}

namespace {

// The cups of a season are dated in its window, in the weeks free of the
// league's matches and of the other cups (a group stage in the first half,
// its knockout after).
std::vector<Date> planCompetition(const comp::Rules& rules, int n, int windowFrom, int windowTo, const std::vector<int>& weekdays,
                                  Calendar& cal) {
  const int span = windowTo - windowFrom;
  const std::vector<int> blocks = comp::dateBlocks(rules, n);
  if (rules.format != comp::Format::GroupsKnockout)
    return planCup(blocks, windowFrom + 35, windowTo - 14, weekdays, cal, 2);
  comp::Rules koRules = rules;
  koRules.format = comp::Format::Knockout;
  const size_t koRounds = comp::dateBlocks(koRules, rules.groups * rules.qualifiers).size();
  const size_t groupRounds = blocks.size() > koRounds ? blocks.size() - koRounds : 0;
  std::vector<int> groupBlocks(blocks.begin(), blocks.begin() + static_cast<std::ptrdiff_t>(groupRounds));
  std::vector<int> koBlocks(blocks.begin() + static_cast<std::ptrdiff_t>(groupRounds), blocks.end());
  std::vector<Date> dates = planCup(groupBlocks, windowFrom + 24, windowFrom + span * 45 / 100, weekdays, cal, 2);
  const std::vector<Date> ko = planCup(koBlocks, std::max(windowFrom + span * 55 / 100, dates.empty() ? 0 : dates.back().toDays() + 14),
                                       windowTo - 7, weekdays, cal, 2);
  dates.insert(dates.end(), ko.begin(), ko.end());
  return dates;
}

// The leagues joined to a league by divisions (its pyramid).
std::set<std::string> pyramidOf(const Scenario& s, const std::string& leagueId) {
  std::set<std::string> out{leagueId};
  for (bool grew = true; grew;) {
    grew = false;
    for (const ScenarioLeague& l : s.leagues) {
      if (l.below.empty()) continue;
      const bool a = out.count(l.id) > 0, b = out.count(l.below) > 0;
      if (a != b) {
        out.insert(l.id);
        out.insert(l.below);
        grew = true;
      }
    }
  }
  return out;
}

// A competition of the club's world: it takes clubs from the club's pyramid
// or invites the club (another country's cup is not played in the career).
bool cupOfTheClubsWorld(const ScenarioCup& cup, const std::set<std::string>& pyramid, const std::string& clubId) {
  for (const CupSource& src : cup.sources)
    if (pyramid.count(src.league)) return true;
  return std::find(cup.clubs.begin(), cup.clubs.end(), clubId) != cup.clubs.end();
}

// The season of a career in a scenario (Etapa 3, item 2.7): the club's
// league with the scenario's rules and the scenario's competitions, their
// clubs taken from its leagues (the last tables; before the first season,
// the strength of the squads).
bool setupScenarioSeason(const Database& db, CareerSave& c, std::string* err) {
  const Scenario& s = c.scenario;
  const ScenarioLeague* sl = s.league(c.leagueId);
  if (!sl) {
    if (err) *err = "A liga da carreira não existe no cenário.";
    return false;
  }
  const int windowFrom = c.seasonStart.toDays(), windowTo = std::max(c.seasonEnd.toDays(), windowFrom + 200);
  comp::Competition* lg = c.competition(sl->id);
  if (!lg) {
    comp::Competition L;
    fillScenarioLeague(s, *sl, c, L);
    L.clubs = leagueOrder(db, c, scenario::asLeague(*sl), c.lastOrder);
    const int n = comp::roundCount(L.rules, static_cast<int>(L.clubs.size()));
    const std::vector<Date> dates = comp::spreadDates(c.seasonStart, c.seasonEnd, n, {5, 6}, 5);
    if (!comp::start(L, dates, err)) return false;
    c.competitions.insert(c.competitions.begin(), std::move(L));
    lg = &c.competitions.front();
  }
  Calendar cal;
  for (const comp::Fixture& f : lg->fixtures) cal.busy.push_back(f.date.toDays());
  std::sort(cal.busy.begin(), cal.busy.end());
  cal.busy.erase(std::unique(cal.busy.begin(), cal.busy.end()), cal.busy.end());
  for (const comp::Competition& k : c.competitions)
    if (k.kind != "league")
      for (const comp::Fixture& f : k.fixtures) cal.takenWeeks.insert(weekOf(f.date.toDays()));
  const scenario::Ranking rank = [&](const ScenarioLeague& l) { return leagueOrder(db, c, scenario::asLeague(l), c.lastOrder); };
  const std::set<std::string> pyramid = pyramidOf(s, sl->id);
  int index = 0;
  for (const ScenarioCup& cup : s.cups) {
    if (!cupOfTheClubsWorld(cup, pyramid, c.clubId)) continue;
    ++index;
    if (c.competition(cup.id)) continue;
    comp::Competition K = scenario::cupModel(db, s, cup);
    K.seed = mix(hashString(c.id), hashString(cup.id + "|" + c.season));
    K.clubs = byStrength(db, c, scenario::cupClubs(s, cup, rank));
    for (const std::string& id : K.clubs) {
      const Club* cl = db.club(id);
      K.countries.push_back(cl ? cl->country : "");
    }
    const int n = static_cast<int>(K.clubs.size());
    const std::string bad = n < 2 ? std::string("tem menos de 2 clubes") : comp::validate(K.rules, n);
    if (!bad.empty()) {
      post(c, "RSF27", "system", "Competição fora da temporada: " + cup.name,
           "A competição " + cup.name + " não será disputada na temporada " + c.season + ": " + bad +
               " Ajuste a competição no Criador de Cenários para as próximas carreiras.");
      continue;
    }
    const std::vector<int> weekdays = index % 2 ? std::vector<int>{1, 2} : std::vector<int>{2, 3};
    const std::vector<Date> dates = planCompetition(K.rules, n, windowFrom, windowTo, weekdays, cal);
    if (!comp::start(K, dates, err)) return false;
    c.competitions.push_back(std::move(K));
  }
  for (const Player& p : c.squad) statusOf(c, p.id);
  c.needsSetup = false;
  return true;
}

// The end of a season in a scenario: between each league and its division
// below, its last `relegated` go down and as many of the best of the
// division below come up (by the final tables of the season, all moves
// made at once). Returns the lines for the inbox; the club's league
// changes when it went up or down (`clubMove`: +1 up, -1 down).
std::vector<std::string> promoteAndRelegate(const Database& db, CareerSave& c, int* clubMove) {
  Scenario& s = c.scenario;
  struct Swap {
    std::string upper, lower;
    std::vector<std::string> down, up;
  };
  std::vector<Swap> swaps;
  auto inList = [](const std::vector<std::string>& v, const std::string& id) { return std::find(v.begin(), v.end(), id) != v.end(); };
  for (const ScenarioLeague& l : s.leagues) {
    const ScenarioLeague* b = l.below.empty() ? nullptr : s.league(l.below);
    if (!b || l.relegated <= 0) continue;
    auto ol = c.lastOrder.find(l.id);
    auto ob = c.lastOrder.find(b->id);
    if (ol == c.lastOrder.end() || ob == c.lastOrder.end()) continue;
    std::vector<std::string> upper, lower;
    for (const std::string& id : ol->second)
      if (inList(l.clubs, id)) upper.push_back(id);
    for (const std::string& id : ob->second)
      if (inList(b->clubs, id)) lower.push_back(id);
    const size_t n = std::min({static_cast<size_t>(l.relegated), upper.size() / 2, lower.size() / 2});
    if (n == 0) continue;
    Swap sw{l.id, b->id, {}, {}};
    sw.down.assign(upper.end() - static_cast<std::ptrdiff_t>(n), upper.end());
    sw.up.assign(lower.begin(), lower.begin() + static_cast<std::ptrdiff_t>(n));
    swaps.push_back(std::move(sw));
  }
  std::vector<std::string> lines;
  auto names = [&](const std::vector<std::string>& ids) {
    std::vector<std::string> out;
    for (const std::string& id : ids) out.push_back(clubName(db, id));
    return str::join(out, ", ");
  };
  for (const Swap& sw : swaps) {
    ScenarioLeague* u = s.league(sw.upper);
    ScenarioLeague* w = s.league(sw.lower);
    if (!u || !w) continue;
    for (const std::string& id : sw.down) {
      u->clubs.erase(std::remove(u->clubs.begin(), u->clubs.end(), id), u->clubs.end());
      w->clubs.push_back(id);
    }
    for (const std::string& id : sw.up) {
      w->clubs.erase(std::remove(w->clubs.begin(), w->clubs.end(), id), w->clubs.end());
      u->clubs.push_back(id);
    }
    lines.push_back("Rebaixados da divisão " + u->name + " para a divisão " + w->name + ": " + names(sw.down) + ".");
    lines.push_back("Acesso da divisão " + w->name + " para a divisão " + u->name + ": " + names(sw.up) + ".");
    if (inList(sw.down, c.clubId)) {
      c.leagueId = w->id;
      if (clubMove) *clubMove = -1;
    } else if (inList(sw.up, c.clubId)) {
      c.leagueId = u->id;
      if (clubMove) *clubMove = 1;
    }
  }
  return lines;
}

}  // namespace

bool setupSeason(const Database& db, CareerSave& c, std::string* err) {
  if (inScenario(c)) return setupScenarioSeason(db, c, err);
  const League* league = db.league(c.leagueId);
  if (!league) {
    if (err) *err = "A liga da carreira não está mais nos dados do jogo.";
    return false;
  }
  const auto quotas = internationalQuotas(db);
  const int windowFrom = c.seasonStart.toDays(), windowTo = std::max(c.seasonEnd.toDays(), windowFrom + 200);
  // the league (kept when it already exists: a save of version 1)
  comp::Competition* lg = c.competition(league->id);
  if (!lg) {
    comp::Competition L;
    fillLeague(*league, c, L, countryQuota(quotas, league->id));
    L.clubs = leagueOrder(db, c, *league, c.lastOrder);
    const int n = comp::roundCount(L.rules, static_cast<int>(L.clubs.size()));
    // the weekends of the season (the first round on the first one)
    const std::vector<Date> dates = comp::spreadDates(c.seasonStart, c.seasonEnd, n, {5, 6}, 5);
    if (!comp::start(L, dates, err)) return false;
    c.competitions.insert(c.competitions.begin(), std::move(L));
    lg = &c.competitions.front();
  } else {
    fillLeague(*league, c, *lg, countryQuota(quotas, league->id));
  }
  Calendar cal;
  for (const comp::Fixture& f : lg->fixtures) cal.busy.push_back(f.date.toDays());
  std::sort(cal.busy.begin(), cal.busy.end());
  cal.busy.erase(std::unique(cal.busy.begin(), cal.busy.end()), cal.busy.end());
  for (const comp::Competition& k : c.competitions)
    if (k.kind != "league")
      for (const comp::Fixture& f : k.fixtures) cal.takenWeeks.insert(weekOf(f.date.toDays()));
  const int span = windowTo - windowFrom;

  // the international cup: the best of each league of the universe
  if (!quotas.empty() && !c.competition(kInternationalCupId)) {
    comp::Competition I;
    std::vector<std::string> clubs;
    for (const auto& [lid, q] : internationalQualifiers(db, c.lastOrder, c.lastCupWinners))
      for (const auto& id : q) clubs.push_back(id);
    clubs = byStrength(db, c, clubs);
    const int n = static_cast<int>(clubs.size());
    internationalCupModel(db, n, (c.seasonNumber - 1) % 5, I);
    I.seed = mix(hashString(c.id), hashString(std::string(kInternationalCupId) + "|" + c.season));
    for (const auto& id : clubs) {
      const Club* cl = db.club(id);
      I.countries.push_back(cl ? cl->country : "");
    }
    I.clubs = clubs;
    if (comp::validate(I.rules, n).empty()) {
      // the group stage in the first half of the season, the knockout after
      const std::vector<int> blocks = comp::dateBlocks(I.rules, n);
      comp::Rules koRules = I.rules;
      koRules.format = comp::Format::Knockout;
      const size_t koRounds = comp::dateBlocks(koRules, I.rules.groups * I.rules.qualifiers).size();
      const size_t groupRounds = blocks.size() > koRounds ? blocks.size() - koRounds : 0;
      std::vector<int> groupBlocks(blocks.begin(), blocks.begin() + static_cast<std::ptrdiff_t>(groupRounds));
      std::vector<int> koBlocks(blocks.begin() + static_cast<std::ptrdiff_t>(groupRounds), blocks.end());
      std::vector<Date> dates = planCup(groupBlocks, windowFrom + 24, windowFrom + span * 45 / 100, {1, 2}, cal, 2);
      const std::vector<Date> ko =
          planCup(koBlocks, std::max(windowFrom + span * 55 / 100, dates.empty() ? 0 : dates.back().toDays() + 14), windowTo - 7, {1, 2}, cal, 2);
      dates.insert(dates.end(), ko.begin(), ko.end());
      if (comp::start(I, dates, err)) c.competitions.push_back(std::move(I));
      else return false;
    }
  }

  // the national cup: every club of the league
  if (!c.competition(kNationalCupId)) {
    comp::Competition N;
    nationalCupModel(db, league->country, N);
    N.seed = mix(hashString(c.id), hashString(std::string(kNationalCupId) + "|" + c.season));
    N.clubs = leagueOrder(db, c, *league, c.lastOrder);
    const int n = static_cast<int>(N.clubs.size());
    if (comp::validate(N.rules, n).empty()) {
      const std::vector<Date> dates =
          planCup(comp::dateBlocks(N.rules, n), windowFrom + 35, windowTo - 14, {2, 3}, cal, 2);
      if (comp::start(N, dates, err)) c.competitions.push_back(std::move(N));
      else return false;
    }
  }
  for (const Player& p : c.squad) statusOf(c, p.id);
  c.needsSetup = false;
  return true;
}

void completeLoad(const Database& db, CareerSave& c) {
  if (c.needsSetup || c.competitions.empty()) {
    std::string err;
    setupSeason(db, c, &err);
  }
  for (const Player& p : c.squad) statusOf(c, p.id);
  prepareCareerWorld(db, c);
}

void prepareCareerWorld(const Database& db, CareerSave& c) {
  ensureSquadContracts(db, c);
  if (c.world.budgets.empty()) marketSeasonStart(db, c);
  ensureSponsors(db, c);
  for (const Player& p : c.squad) {
    SquadStatus& s = statusOf(c, p.id);
    if (s.training.ovrAtSeasonStart == 0) s.training.ovrAtSeasonStart = p.overall();
  }
}

std::vector<std::string> calendarClashes(const CareerSave& c, int minRest) {
  std::map<std::string, std::vector<std::pair<int, std::string>>> days;
  for (const comp::Competition& k : c.competitions)
    for (const comp::Fixture& f : k.fixtures) {
      days[f.home].push_back({f.date.toDays(), k.shortName});
      days[f.away].push_back({f.date.toDays(), k.shortName});
    }
  std::vector<std::string> out;
  for (auto& [club, list] : days) {
    std::sort(list.begin(), list.end());
    for (size_t i = 1; i < list.size(); ++i)
      if (list[i].first - list[i - 1].first < minRest)
        out.push_back(str::fmt("%s: %s (%s) e %s (%s)", club.c_str(), Date::fromDays(list[i - 1].first).br().c_str(),
                               list[i - 1].second.c_str(), Date::fromDays(list[i].first).br().c_str(), list[i].second.c_str()));
  }
  return out;
}

const comp::Fixture* fixtureOf(const CareerSave& c, const MatchRef& m) {
  if (m.comp < 0 || m.comp >= static_cast<int>(c.competitions.size())) return nullptr;
  return c.competitions[static_cast<size_t>(m.comp)].fixture(m.fixture);
}

const comp::Competition* competitionOf(const CareerSave& c, const MatchRef& m) {
  if (m.comp < 0 || m.comp >= static_cast<int>(c.competitions.size())) return nullptr;
  return &c.competitions[static_cast<size_t>(m.comp)];
}

std::vector<MatchRef> clubMatches(const CareerSave& c) {
  std::vector<MatchRef> out;
  for (size_t k = 0; k < c.competitions.size(); ++k)
    for (const comp::Fixture& f : c.competitions[k].fixtures)
      if (f.involves(c.clubId)) out.push_back({static_cast<int>(k), f.id});
  std::stable_sort(out.begin(), out.end(), [&](const MatchRef& a, const MatchRef& b) {
    const comp::Fixture* fa = fixtureOf(c, a);
    const comp::Fixture* fb = fixtureOf(c, b);
    if (fa->date != fb->date) return fa->date < fb->date;
    return a.comp < b.comp;
  });
  return out;
}

std::optional<MatchRef> nextMatch(const CareerSave& c) {
  for (const MatchRef& m : clubMatches(c))
    if (!fixtureOf(c, m)->played) return m;
  return std::nullopt;
}

std::optional<MatchRef> matchToday(const CareerSave& c) {
  auto m = nextMatch(c);
  if (m && !(c.currentDate < fixtureOf(c, *m)->date)) return m;
  return std::nullopt;
}

std::string matchLabel(const comp::Competition& k, const comp::Fixture& f) {
  if (f.stage < 0 || f.stage >= static_cast<int>(k.stages.size())) return "";
  const comp::Stage& s = k.stages[static_cast<size_t>(f.stage)];
  if (s.kind == comp::StageKind::League) return str::fmt("Rodada %d", f.round);
  if (s.kind == comp::StageKind::Groups)
    return str::fmt("Grupo %c — %dª rodada", static_cast<char>('A' + std::max(0, f.group)), f.round);
  if (s.legs >= 2) return s.name + (f.leg == 1 ? " — jogo de ida" : " — jogo de volta");
  return s.name;
}

std::string unavailableReason(const CareerSave& c, const Player& p, const std::string& competitionId) {
  const SquadStatus* s = findStatus(c, p.id);
  if (!s) return "";
  if (s->injuryDays > 0) return str::fmt("Lesionado: %s (%d dia(s))", s->injury.c_str(), s->injuryDays);
  if (!competitionId.empty()) {
    auto it = s->bans.find(competitionId);
    if (it != s->bans.end() && it->second > 0) return str::fmt("Suspenso: %d jogo(s)", it->second);
  }
  return "";
}

SquadStatus& statusOf(CareerSave& c, const std::string& playerId) {
  for (SquadStatus& s : c.status)
    if (s.playerId == playerId) return s;
  SquadStatus s;
  s.playerId = playerId;
  c.status.push_back(s);
  return c.status.back();
}

const SquadStatus* findStatus(const CareerSave& c, const std::string& playerId) {
  for (const SquadStatus& s : c.status)
    if (s.playerId == playerId) return &s;
  return nullptr;
}

AdvanceReport advance(const Database& db, CareerSave& c, int maxDays) {
  AdvanceReport rep;
  for (int i = 0; i < maxDays; ++i) {
    if (matchToday(c)) {
      rep.stop = StopReason::MatchDay;
      return rep;
    }
    const CupWatch before = watch(c);
    const TableWatch table = tableWatch(c);
    // today ends: its other matches are played (the squads of the day: the
    // market moves players between the days)
    Strengths st(db, c);
    DayPlay dp = playOthers(db, c, st);
    if (!dp.matches.empty()) rep.results.push_back({c.currentDate, dp.matches});
    announce(db, c, before);
    if (!dp.matches.empty()) newsOfDay(db, c, dp.matches, table);
    if (seasonOver(c)) {
      rep.stop = StopReason::SeasonOver;
      return rep;
    }
    endOfDay(db, c);
    // a new day: injuries heal, the squad trains (and rests)
    c.currentDate = c.currentDate.addDays(1);
    ++rep.days;
    for (SquadStatus& s : c.status) {
      if (s.injuryDays > 0 && --s.injuryDays == 0) {
        std::string name = s.playerId;
        for (const Player& p : c.squad)
          if (p.id == s.playerId) name = p.name;
        post(c, "Departamento médico", "staff", "Recuperado: " + name, name + " se recuperou de " + s.injury + " e está liberado para jogar.");
        s.injury.clear();
        s.fitness = std::min(s.fitness, 75);
      }
    }
    trainingDay(db, c);
  }
  rep.stop = matchToday(c) ? StopReason::MatchDay : StopReason::Limit;
  return rep;
}

namespace {

std::optional<MatchReport> finishMyMatch(const Database& db, CareerSave& c, const MatchRef& ref, const comp::Result& r,
                                         const std::vector<std::string>& played, const std::vector<PlayedMatch::Card>& cards,
                                         bool injuries, bool simulatedDecider, std::string* err) {
  comp::Competition& k = c.competitions[static_cast<size_t>(ref.comp)];
  const comp::Fixture f = *k.fixture(ref.fixture);
  Rng rng(mix(k.seed, static_cast<uint64_t>(f.id) * 104729u + 17u));
  MatchReport rep;
  rep.ref = ref;
  rep.result = r;
  rep.simulatedDecider = simulatedDecider;
  const CupWatch before = watch(c);
  const TableWatch table = tableWatch(c);
  if (!comp::record(k, f.id, r, err)) return std::nullopt;
  applyToSquad(db, c, k, f, r, played, cards, injuries, rng, rep.notes, &rep.injured);
  rep.cards = cards;
  const bool home = f.home == c.clubId;
  const int mine = home ? r.hg : r.ag, theirs = home ? r.ag : r.hg;
  bool won = mine > theirs, drawn = mine == theirs;
  if (drawn && r.penalties) {
    won = home ? r.hp > r.ap : r.ap > r.hp;
    drawn = false;
  }
  moraleAfterMatch(c, played, won, drawn);
  Strengths st(db, c);
  boardAfter(c, won, drawn, st.get(c.clubId, k.id).ovr, st.get(home ? f.away : f.home, k.id).ovr);
  rep.others = playOthers(db, c, st).matches;
  announce(db, c, before);
  newsOfMyMatch(db, c, rep);
  newsOfDay(db, c, rep.others, table);
  pressAfterMatch(db, c, ref);
  c.training.prepared = 0;
  c.training.preparedFor.clear();
  return rep;
}

}  // namespace

std::optional<MatchReport> simulateMyMatch(const Database& db, CareerSave& c) {
  auto ref = matchToday(c);
  if (!ref) return std::nullopt;
  comp::Competition& k = c.competitions[static_cast<size_t>(ref->comp)];
  const comp::Fixture f = *k.fixture(ref->fixture);
  Strengths st(db, c);
  Lineup xi;
  std::vector<Player> squad;
  const bool home = f.home == c.clubId;
  const comp::SideStrength mine = st.get(c.clubId, k.id, &xi, &squad);
  const comp::SideStrength other = st.get(home ? f.away : f.home, k.id);
  Rng rng(mix(k.seed, static_cast<uint64_t>(f.id) * 31337u + static_cast<uint64_t>(c.currentDate.toDays())));
  const comp::Result r = comp::simulate(k, f, home ? mine : other, home ? other : mine, rng);
  // who played: the XI and three or four of the bench
  std::vector<std::string> played;
  for (int idx : xi.starters)
    if (idx >= 0 && idx < static_cast<int>(squad.size())) played.push_back(squad[static_cast<size_t>(idx)].id);
  std::vector<std::string> bench;
  for (const Player& p : squad)
    if (std::find(played.begin(), played.end(), p.id) == played.end() && !p.isGoalkeeper()) bench.push_back(p.id);
  rng.shuffle(bench);
  const int subs = std::min<int>(rng.range(3, 5), static_cast<int>(bench.size()));
  for (int i = 0; i < subs; ++i) played.push_back(bench[static_cast<size_t>(i)]);
  const std::vector<PlayedMatch::Card> cards = simulatedCards(c, played, rng);
  return finishMyMatch(db, c, *ref, r, played, cards, true, false, nullptr);
}

std::optional<MatchReport> recordMyMatch(const Database& db, CareerSave& c, const PlayedMatch& played, std::string* err) {
  auto ref = matchToday(c);
  if (!ref) {
    if (err) *err = "Não há partida do clube hoje.";
    return std::nullopt;
  }
  comp::Competition& k = c.competitions[static_cast<size_t>(ref->comp)];
  const comp::Fixture f = *k.fixture(ref->fixture);
  comp::Result r;
  r.hg = played.hg;
  r.ag = played.ag;
  for (const PlayedMatch::Goal& g : played.goals) {
    comp::GoalRecord gr;
    gr.minute = std::clamp(g.minute, 1, 120);
    gr.home = g.home;
    gr.player = g.playerId;
    gr.ownGoal = g.ownGoal;
    gr.penalty = g.penalty;
    r.goals.push_back(gr);
  }
  Strengths st(db, c);
  const bool home = f.home == c.clubId;
  const comp::SideStrength mine = st.get(c.clubId, k.id);
  const comp::SideStrength other = st.get(home ? f.away : f.home, k.id);
  const comp::SideStrength& hs = home ? mine : other;
  const comp::SideStrength& as = home ? other : mine;
  Rng rng(mix(k.seed, static_cast<uint64_t>(f.id) * 7727u + 3u));
  const comp::Decider d = comp::decider(k, f);
  bool simulatedDecider = false;
  if (played.abandoned) {
    r = comp::simulateFrom(r, played.minute, hs, as, !f.venue.empty(), d, k.rules, rng);
    simulatedDecider = r.extraTime || r.penalties;
  } else if (d.needed && comp::tieWinner(k, f, r).empty()) {
    r = comp::settle(r, hs, as, !f.venue.empty(), d, k.rules, rng);
    simulatedDecider = true;
  }
  auto rep = finishMyMatch(db, c, *ref, r, played.played, played.cards, false, simulatedDecider, err);
  if (rep && played.abandoned)
    rep->notes.insert(rep->notes.begin(), str::fmt("A partida foi encerrada aos %d minutos; o restante foi simulado.", played.minute));
  if (rep && simulatedDecider && !played.abandoned)
    rep->notes.insert(rep->notes.begin(),
                      "A prorrogação e a disputa de pênaltis foram simuladas: a partida 3D ainda não tem prorrogação e pênaltis.");
  return rep;
}

bool seasonOver(const CareerSave& c) {
  if (c.competitions.empty()) return false;
  for (const comp::Competition& k : c.competitions)
    if (!k.finished) return false;
  return true;
}

bool objectiveMet(const std::string& objective, int position, int clubs, int qualifyingSpots, int relegated) {
  if (position <= 0) return false;
  if (objective == "Brigar pelo título") return position <= 2;
  if (objective == "Classificar para competições continentais") return position <= std::max(4, qualifyingSpots);
  if (objective == "Terminar na metade de cima da tabela") return position <= clubs / 2;
  if (objective == "Evitar o rebaixamento") return position <= clubs - std::max(1, relegated);
  return position <= clubs / 2;
}

bool startNextSeason(const Database& db, CareerSave& c, std::string* err) {
  if (!seasonOver(c)) {
    if (err) *err = "A temporada ainda não terminou.";
    return false;
  }
  const comp::Competition* lg = c.league();
  SeasonRecord rec;
  rec.season = c.season;
  rec.clubId = c.clubId;
  rec.leagueId = c.leagueId;
  rec.objective = c.objective;
  int clubs = 0;
  if (lg) {
    const std::vector<comp::Row> t = comp::standings(*lg, 0, 0);
    clubs = static_cast<int>(t.size());
    std::vector<std::string> order;
    for (const comp::Row& r : t) order.push_back(r.club);
    c.lastOrder[lg->id] = order;
  }
  const int position = c.clubPosition();
  rec.objectiveMet = objectiveMet(c.objective, position, clubs, lg ? lg->rules.promoted : 0, lg ? lg->rules.relegated : 0);
  for (const comp::Competition& k : c.competitions) {
    if (k.kind == "cup" && !k.champion.empty()) c.lastCupWinners[k.country] = k.champion;
    SeasonRecord::Entry e;
    e.competitionId = k.id;
    e.name = k.name;
    e.champion = k.champion;
    if (!comp::takesPart(k, c.clubId)) {
      if (k.kind == "international") rec.otherLeagues.push_back(e);  // its champion, for the history
      continue;
    }
    e.reached = comp::reachedLabel(k, c.clubId);
    if (k.kind == "league") e.position = position;
    rec.competitions.push_back(e);
    for (const comp::Fixture& f : k.fixtures) {
      if (!f.played || !f.involves(c.clubId)) continue;
      const bool home = f.home == c.clubId;
      const int mine = home ? f.hg : f.ag, theirs = home ? f.ag : f.hg;
      ++rec.played;
      rec.goalsFor += mine;
      rec.goalsAgainst += theirs;
      if (mine > theirs) ++rec.won;
      else if (mine < theirs) ++rec.lost;
      else ++rec.drawn;
    }
  }
  for (const SquadStatus& s : c.status)
    if (s.goals > rec.topScorerGoals) {
      rec.topScorerGoals = s.goals;
      rec.topScorerId = s.playerId;
      for (const Player& p : c.squad)
        if (p.id == s.playerId) rec.topScorerName = p.name;
    }
  // the other leagues of the universe: their season, simulated (a
  // scenario's: every division, for its promotions and relegations)
  for (const League& l : universeLeagues(db, c)) {
    if (l.id == c.leagueId || l.clubs.size() < 2) continue;
    if (!inScenario(c) && l.tier != 1) continue;
    comp::Competition L;
    if (const ScenarioLeague* sl = inScenario(c) ? c.scenario.league(l.id) : nullptr) fillScenarioLeague(c.scenario, *sl, c, L);
    else fillLeague(l, c, L, 0);
    L.seed = mix(hashString(c.id), hashString(l.id + "|" + c.season + "|sim"));
    L.clubs = leagueOrder(db, c, l, c.lastOrder);
    if (!comp::start(L, {})) continue;
    Strengths st(db, c);
    Rng rng(L.seed);
    for (int guard = 0; guard < 2000 && !L.finished; ++guard) {
      const comp::Fixture* next = nullptr;
      for (const comp::Fixture& f : L.fixtures)
        if (!f.played) {
          next = &f;
          break;
        }
      if (!next) break;
      const comp::Fixture f = *next;
      if (!comp::record(L, f.id, comp::simulate(L, f, st.get(f.home, L.id), st.get(f.away, L.id), rng))) break;
    }
    std::vector<std::string> order;
    for (const comp::Row& r : comp::standings(L, 0, 0)) order.push_back(r.club);
    c.lastOrder[l.id] = order;
    SeasonRecord::Entry e;
    e.competitionId = l.id;
    e.name = l.name;
    e.champion = L.champion;
    rec.otherLeagues.push_back(e);
  }
  c.history.push_back(rec);

  // a scenario's divisions: the promotions and relegations of the season
  const std::string finishedLeague = c.leagueId;
  int clubMove = 0;
  const std::vector<std::string> divisionMoves = inScenario(c) ? promoteAndRelegate(db, c, &clubMove) : std::vector<std::string>{};

  // the board's verdict
  const std::string club = clubName(db, c.clubId);
  std::string verdict = str::fmt("Temporada %s encerrada: %dº lugar (%s).", c.season.c_str(), position, lg ? lg->name.c_str() : "liga");
  for (const SeasonRecord::Entry& e : rec.competitions)
    if (e.competitionId != finishedLeague) verdict += "\n• " + e.name + ": " + e.reached;
  verdict += "\n\nObjetivo: " + c.objective + (rec.objectiveMet ? " — cumprido." : " — não cumprido.");
  c.boardConfidence = std::clamp(c.boardConfidence + (rec.objectiveMet ? 10 : -15), 0, 100);
  if (!inScenario(c) && lg && lg->rules.relegated > 0 && position > clubs - lg->rules.relegated)
    verdict += "\n\nSem a segunda divisão nos dados do jogo, nenhum clube é rebaixado: o " + club +
               " continua na liga, mas a campanha pesa na avaliação da diretoria.";
  if (clubMove != 0) {
    const ScenarioLeague* now = c.scenario.league(c.leagueId);
    const std::string where = now ? now->name : c.leagueId;
    if (clubMove > 0) {
      verdict += "\n\nAcesso! O " + club + " sobe de divisão e disputa a próxima temporada na divisão de cima (" + where + ").";
      c.boardConfidence = std::min(100, c.boardConfidence + 15);
      c.press.fanSupport = std::min(100, c.press.fanSupport + 10);
    } else {
      verdict += "\n\nRebaixamento: o " + club + " cai para a divisão de baixo (" + where + "). A diretoria espera o retorno imediato.";
      c.boardConfidence = std::max(0, c.boardConfidence - 20);
      c.press.fanSupport = std::max(0, c.press.fanSupport - 12);
    }
  }
  if (!divisionMoves.empty()) {
    std::string body = "Acessos e rebaixamentos da temporada " + c.season + " no cenário \"" + c.scenario.name + "\":";
    for (const std::string& line : divisionMoves) body += "\n• " + line;
    post(c, "RSF27", "system", "Acessos e rebaixamentos", body);
  }
  if (c.boardConfidence < 25) verdict += "\n\nA diretoria está insatisfeita e espera uma reação imediata na próxima temporada.";
  post(c, "Diretoria", "board", "Balanço da temporada " + c.season, verdict);

  // the squad: a season older (the veterans decline; the young grew with
  // the training of the season, see Training.cpp)
  trainingSeasonEnd(c);
  // the market and the universe: the loans end, contracts end, the players
  // of the other clubs grow or decline, veterans retire, the youth teams
  // promote their players; the sponsors pay what is left
  std::vector<std::string> moves = marketSeasonEnd(db, c);
  for (const std::string& line : worldSeasonEnd(db, c)) moves.push_back(line);
  const std::vector<std::string> sponsorLines = sponsorSeasonEnd(db, c);
  if (!moves.empty()) {
    std::string body = "Mudanças no elenco ao fim da temporada " + c.season + ":";
    for (const std::string& line : moves) body += "\n• " + line;
    post(c, "Diretor de futebol", "board", "Fim de temporada: o elenco", body);
  }
  if (!sponsorLines.empty()) {
    std::string body;
    for (const std::string& line : sponsorLines) body += (body.empty() ? "" : "\n") + line;
    post(c, "Departamento comercial", "board", "Patrocínios: balanço da temporada", body);
  }
  for (SquadStatus& s : c.status) {
    s.apps = s.goals = s.yellowCards = s.redCards = 0;
    s.yellows.clear();
    s.fitness = 100;
  }

  // the next season
  c.season = nextSeasonLabel(c.season);
  c.seasonStart = addYears(c.seasonStart, 1);
  c.seasonEnd = addYears(c.seasonEnd, 1);
  ++c.seasonNumber;
  c.competitions.clear();
  int leagueClubs = 0;
  const int rank = careerStrengthRank(db, c, &leagueClubs);
  c.objective = boardObjectiveFor(std::max(1, rank), std::max(1, leagueClubs));
  if (!setupSeason(db, c, err)) return false;
  // the money of the new season: the clubs of the AI, the board's budget, the sponsors
  marketSeasonStart(db, c);
  if (const Club* cl = db.club(c.clubId)) {
    SquadCache squads(db, c);
    const CareerFinances f = estimateFinances(cl->country, squads.overall(c.clubId));
    const double factor = 0.7 + c.boardConfidence / 200.0;
    c.finances.transferBudget = std::max(c.finances.transferBudget, std::round(f.transferBudget * factor / 0.5e6) * 0.5e6);
    c.finances.wageBudgetWeekly = std::max(c.finances.wageBudgetWeekly, f.wageBudgetWeekly);
  }
  refreshWages(c);
  c.press.promise.clear();
  // the calendar moves to the new pre-season first: the sponsors' offers are
  // dated from it (made on the old season's last day, they had expired)
  if (auto m = nextMatch(c)) c.currentDate = std::min(fixtureOf(c, *m)->date.addDays(-6), c.seasonStart.addDays(-1));
  else c.currentDate = c.seasonStart.addDays(-1);
  sponsorSeasonStart(db, c);
  std::string body = "Começa a temporada " + c.season + ". Objetivo da diretoria: " + c.objective + ".";
  for (const comp::Competition& k : c.competitions)
    if (comp::takesPart(k, c.clubId)) body += "\n• " + k.name;
  post(c, "Diretoria", "board", "Nova temporada: " + c.season, body);
  return true;
}

}  // namespace rsf::career
