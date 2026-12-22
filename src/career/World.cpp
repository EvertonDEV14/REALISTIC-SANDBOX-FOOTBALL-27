#include "career/World.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "career/News.hpp"
#include "career/Season.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "leagues/Database.hpp"
#include "teams/Formation.hpp"

namespace rsf::career {

// ---------------------------------------------------------------------------
// Money
// ---------------------------------------------------------------------------
double eurPerUnit(const std::string& currency) {
  if (currency == "R$") return 0.17;
  if (currency == "\xC2\xA3") return 1.17;  // £
  return 1.0;
}

double toEur(double amount, const std::string& currency) { return amount * eurPerUnit(currency); }
double fromEur(double euros, const std::string& currency) { return euros / eurPerUnit(currency); }

double roundFee(double euros) {
  const double a = std::max(0.0, euros);
  const double step = a < 1e6 ? 25e3 : a < 10e6 ? 100e3 : 500e3;
  return std::round(a / step) * step;
}

double roundWage(double euros) { return std::max(500.0, std::round(std::max(0.0, euros) / 500.0) * 500.0); }

std::string moneyFor(const CareerSave& c, double euros) {
  return str::money(fromEur(euros, c.finances.currency), c.finances.currency);
}

std::string clubLabel(const Database& db, const std::string& clubId) {
  if (clubId.empty()) return "sem clube";
  const Club* cl = db.club(clubId);
  return cl ? cl->name : clubId;
}

// ---------------------------------------------------------------------------
// Where the players are
// ---------------------------------------------------------------------------
std::string clubOfPlayer(const Database& db, const CareerSave& c, const std::string& playerId) {
  auto it = c.world.clubOf.find(playerId);
  if (it != c.world.clubOf.end()) return it->second;
  for (const Player& p : c.squad)
    if (p.id == playerId) return c.clubId;
  const Player* p = db.player(playerId);
  return p ? p->clubId : std::string();
}

const Player* findPlayer(const Database& db, const CareerSave& c, const std::string& playerId) {
  for (const Player& p : c.squad)
    if (p.id == playerId) return &p;
  auto it = c.world.players.find(playerId);
  if (it != c.world.players.end()) return &it->second;
  return db.player(playerId);
}

namespace {

// a database player with the seasons of the career
Player evolved(const CareerSave& c, const Player& p) {
  Player out = p;
  auto it = c.world.evolution.find(p.id);
  if (it != c.world.evolution.end() && it->second != 0)
    for (int a = 0; a < kAttrCount; ++a)
      out.attributes.set(attrAt(a), std::clamp(out.attributes.get(attrAt(a)) + it->second, 1, 99));
  if (out.potential < out.overall()) out.potential = out.overall();
  return out;
}

}  // namespace

std::optional<Player> careerPlayer(const Database& db, const CareerSave& c, const std::string& playerId) {
  for (const Player& p : c.squad)
    if (p.id == playerId) return p;
  auto it = c.world.players.find(playerId);
  if (it != c.world.players.end()) return it->second;
  if (const Player* p = db.player(playerId)) {
    Player out = evolved(c, *p);
    out.clubId = clubOfPlayer(db, c, playerId);
    return out;
  }
  return std::nullopt;
}

std::vector<Player> clubSquad(const Database& db, const CareerSave& c, const std::string& clubId) {
  if (clubId == c.clubId) return c.squad;
  std::vector<Player> out;
  if (clubId.empty() || clubId == kRetired) return out;
  for (const Player& p : db.squad(clubId)) {
    auto it = c.world.clubOf.find(p.id);
    if (it != c.world.clubOf.end() && it->second != clubId) continue;  // he left
    if (auto cp = c.world.players.find(p.id); cp != c.world.players.end()) out.push_back(cp->second);  // back home
    else out.push_back(evolved(c, p));
  }
  for (const auto& [id, club] : c.world.clubOf) {
    if (club != clubId) continue;
    if (std::any_of(out.begin(), out.end(), [&](const Player& q) { return q.id == id; })) continue;  // back home
    if (auto it = c.world.players.find(id); it != c.world.players.end()) out.push_back(it->second);
    else if (const Player* p = db.player(id)) out.push_back(evolved(c, *p));
    else continue;
    out.back().clubId = clubId;
  }
  return out;
}

std::vector<Player> freeAgents(const Database& db, const CareerSave& c) {
  std::vector<Player> out;
  for (const auto& [id, club] : c.world.clubOf) {
    if (!club.empty()) continue;
    if (auto it = c.world.players.find(id); it != c.world.players.end()) out.push_back(it->second);
    else if (const Player* p = db.player(id)) out.push_back(evolved(c, *p));
    else continue;
    out.back().clubId.clear();
  }
  return out;
}

const std::vector<Player>& SquadCache::get(const std::string& clubId) {
  auto it = squads_.find(clubId);
  if (it != squads_.end()) return it->second;
  return squads_[clubId] = clubSquad(db_, c_, clubId);
}

int SquadCache::overall(const std::string& clubId) {
  auto it = ovr_.find(clubId);
  if (it != ovr_.end()) return it->second;
  const std::vector<Player>& sq = get(clubId);
  return ovr_[clubId] = sq.empty() ? 0 : clubStrength(sq).ovr;
}

void SquadCache::invalidate(const std::string& clubId) {
  squads_.erase(clubId);
  ovr_.erase(clubId);
}

// ---------------------------------------------------------------------------
// Values and wages
// ---------------------------------------------------------------------------
namespace {

int ageOf(const Player& p, const Date& on) { return p.age(on).value_or(26); }

double positionFactor(Pos p) {
  switch (p) {
    case Pos::GK: return 0.65;
    case Pos::CB: return 0.85;
    case Pos::LB:
    case Pos::RB:
    case Pos::LWB:
    case Pos::RWB: return 0.85;
    case Pos::CDM: return 0.9;
    case Pos::CM:
    case Pos::LM:
    case Pos::RM: return 1.0;
    case Pos::CAM:
    case Pos::LW:
    case Pos::RW:
    case Pos::ST: return 1.1;
  }
  return 1.0;
}

double ageValueFactor(int age) {
  if (age <= 20) return 1.15;
  if (age <= 23) return 1.1;
  if (age <= 27) return 1.0;
  static const double kOld[] = {0.9, 0.8, 0.68, 0.55, 0.45, 0.35, 0.27};  // 28..34
  if (age <= 34) return kOld[age - 28];
  return 0.2;
}

// the span of the contracts a club gives a player of this age
int contractSpan(int age) {
  if (age <= 23) return 5;
  if (age <= 28) return 4;
  if (age <= 31) return 3;
  return 2;
}

}  // namespace

double marketValue(const Player& p, const Date& on, int left) {
  const int ovr = p.overall();
  const int age = ageOf(p, on);
  double v = 0.5e6 * std::pow(1.19, ovr - 60);
  v *= ageValueFactor(age);
  if (age <= 23) v *= 1.0 + std::max(0, p.potential - ovr) * 0.035;
  v *= positionFactor(p.mainPos());
  if (left <= 1) v *= 0.65;
  else if (left == 2) v *= 0.85;
  return roundFee(std::max(25e3, v));
}

double wageWeight(const Player& p, const Date& on) {
  const int age = ageOf(p, on);
  double f = 1.0;
  if (age <= 19) f = 0.45;
  else if (age <= 21) f = 0.6;
  else if (age <= 23) f = 0.8;
  else if (age >= 34) f = 0.8;
  else if (age >= 32) f = 0.9;
  return std::max(0.12, std::pow(1.15, p.overall() - 75) * f);
}

double wageScale(const Database& db, const CareerSave& c, const std::string& clubId, SquadCache& squads) {
  const std::vector<Player>& sq = squads.get(clubId);
  double weights = 0;
  for (const Player& p : sq) weights += wageWeight(p, c.currentDate);
  if (weights <= 0) return 0;
  if (clubId == c.clubId) {
    double bill = 0;
    for (const Player& p : sq) {
      auto it = c.world.contracts.find(p.id);
      if (it != c.world.contracts.end()) bill += it->second.wageWeekly;
    }
    if (bill <= 0) bill = toEur(c.finances.wagesWeekly, c.finances.currency);
    return bill / weights;
  }
  const Club* cl = db.club(clubId);
  if (!cl) return 0;
  const CareerFinances f = estimateFinances(cl->country, squads.overall(clubId));
  return toEur(f.wagesWeekly, f.currency) / weights;
}

double wageDemand(const Database& db, const CareerSave& c, const Player& p, const std::string& clubId, SquadCache& squads) {
  const double w = wageWeight(p, c.currentDate);
  const double target = wageScale(db, c, clubId, squads) * w;
  const std::string from = clubOfPlayer(db, c, p.id);
  double now = 0;
  if (from == c.clubId) {
    auto it = c.world.contracts.find(p.id);
    if (it != c.world.contracts.end()) now = it->second.wageWeekly;
  } else if (!from.empty()) {
    now = contractOf(db, c, p, squads).wageWeekly;
  }
  // a move: at least what he earns and a little more; a renewal: what the
  // club pays a player like him, never less than now
  const double ask = from == clubId ? std::max(target, now * 1.08) : std::max(target * 1.05, now * 1.1);
  return roundWage(from.empty() ? target * 0.95 : ask);
}

Date contractEnd(const CareerSave& c, int years) { return addYears(c.seasonEnd, std::max(1, years) - 1); }

int yearsLeft(const CareerSave& c, const Contract& k) {
  if (k.until.year <= 0 || k.until < c.currentDate) return 0;
  int n = 1;
  Date d = c.seasonEnd;
  for (int guard = 0; guard < 20 && d < k.until; ++guard) {
    d = addYears(d, 1);
    ++n;
  }
  return n;
}

Contract contractOf(const Database& db, const CareerSave& c, const Player& p, SquadCache& squads) {
  auto it = c.world.contracts.find(p.id);
  if (it != c.world.contracts.end()) return it->second;
  Contract k;
  const std::string club = clubOfPlayer(db, c, p.id);
  if (club.empty()) return k;  // a free agent
  // renewed by his club when it ends: one season less each year, then a new one
  const int span = contractSpan(ageOf(p, c.currentDate));
  const int phase = static_cast<int>(hashString(p.id + "|contract") % static_cast<uint64_t>(span));
  const int left = span - ((c.seasonNumber - 1 + phase) % span);
  k.until = contractEnd(c, left);
  k.wageWeekly = roundWage(wageScale(db, c, club, squads) * wageWeight(p, c.currentDate));
  return k;
}

void refreshWages(CareerSave& c) {
  double bill = 0;
  for (const Player& p : c.squad) {
    auto it = c.world.contracts.find(p.id);
    if (it == c.world.contracts.end()) continue;
    bill += it->second.wageWeekly * (it->second.loanFrom.empty() ? 1.0 : it->second.loanWageShare);
  }
  // our players on loan elsewhere: the share the other club does not pay
  for (const auto& [id, k] : c.world.contracts)
    if (k.loanFrom == c.clubId) bill += k.wageWeekly * (1.0 - k.loanWageShare);
  c.finances.wagesWeekly = std::round(fromEur(bill, c.finances.currency) / 1000.0) * 1000.0;
}

void ensureSquadContracts(const Database& db, CareerSave& c) {
  if (c.finances.currency.empty()) c.finances.currency = "\xE2\x82\xAC";
  std::vector<const Player*> missing;
  double weights = 0;
  for (const Player& p : c.squad) {
    weights += wageWeight(p, c.currentDate);
    if (!c.world.contracts.count(p.id)) missing.push_back(&p);
  }
  if (!missing.empty() && weights > 0) {
    // the club's wage bill estimate, shared by the players' weights
    SquadCache squads(db, c);
    const double scale = missing.size() == c.squad.size() ? toEur(c.finances.wagesWeekly, c.finances.currency) / weights
                                                          : wageScale(db, c, c.clubId, squads);
    for (const Player* p : missing) {
      Contract k;
      const int span = contractSpan(ageOf(*p, c.currentDate));
      const int phase = static_cast<int>(hashString(p->id + "|contract") % static_cast<uint64_t>(span));
      k.until = contractEnd(c, span - ((c.seasonNumber - 1 + phase) % span));
      k.wageWeekly = roundWage(scale * wageWeight(*p, c.currentDate));
      c.world.contracts[p->id] = k;
    }
  }
  refreshWages(c);
  if (c.finances.incomeWeekly <= 0)  // tickets, TV and commercial: a little more than the wage budget
    c.finances.incomeWeekly = std::round(std::max(c.finances.wageBudgetWeekly, c.finances.wagesWeekly) * 1.04 / 1000.0) * 1000.0;
}

// ---------------------------------------------------------------------------
// Moves
// ---------------------------------------------------------------------------
namespace {

int freeNumber(const std::vector<Player>& squad, const Player& p) {
  std::set<int> taken;
  for (const Player& q : squad)
    if (q.id != p.id && q.number > 0) taken.insert(q.number);
  if (p.number > 0 && !taken.count(p.number)) return p.number;
  if (p.isGoalkeeper())
    for (int n : {1, 12, 13, 23, 31, 40})
      if (!taken.count(n)) return n;
  for (int n = 2; n <= 99; ++n)
    if (!taken.count(n)) return n;
  return 0;
}

void dropFrom(std::vector<std::string>& list, const std::string& id) { list.erase(std::remove(list.begin(), list.end(), id), list.end()); }

}  // namespace

void movePlayer(const Database& db, CareerSave& c, const std::string& playerId, const std::string& to, double fee,
                const std::string& kind, const Contract* contract) {
  const std::string from = clubOfPlayer(db, c, playerId);
  std::optional<Player> found = careerPlayer(db, c, playerId);
  if (!found) return;
  Player p = std::move(*found);
  // from now on his data is the career's copy (the seasons baked in)
  c.world.evolution.erase(playerId);
  if (from == c.clubId) {
    c.squad.erase(std::remove_if(c.squad.begin(), c.squad.end(), [&](const Player& q) { return q.id == playerId; }), c.squad.end());
    c.status.erase(std::remove_if(c.status.begin(), c.status.end(), [&](const SquadStatus& s) { return s.playerId == playerId; }),
                   c.status.end());
  }
  if (to == c.clubId) {
    p.number = freeNumber(c.squad, p);
    p.clubId = c.clubId;
    c.squad.push_back(p);
    c.world.players.erase(playerId);
    SquadStatus& st = statusOf(c, playerId);
    st.morale = std::max(st.morale, 75);  // a new start
    st.training.ovrAtSeasonStart = p.overall();
  } else {
    if (!to.empty()) p.number = freeNumber(clubSquad(db, c, to), p);
    p.clubId = to;
    if (to == kRetired) c.world.players.erase(playerId);
    else c.world.players[playerId] = p;  // the career's copy
  }
  if (contract) c.world.contracts[playerId] = *contract;
  else if (to != c.clubId) {
    // a loan out of the managed club keeps his contract with it; any other
    // move to a club of the AI: his new club's estimated contract
    auto it = c.world.contracts.find(playerId);
    if (it != c.world.contracts.end() && !(kind == "loan" && from == c.clubId)) c.world.contracts.erase(it);
  }
  c.world.clubOf[playerId] = to;
  PlayerMove mv;
  mv.playerId = playerId;
  mv.from = from;
  mv.to = to;
  mv.date = c.currentDate;
  mv.fee = fee;
  mv.kind = kind;
  c.world.moves.push_back(std::move(mv));
  dropFrom(c.world.forSale, playerId);
  dropFrom(c.world.forLoan, playerId);
  if (to == c.clubId) dropFrom(c.world.shortlist, playerId);
  for (TransferOffer& o : c.world.offers)
    if (o.playerId == playerId && (o.state == "pending" || o.state == "countered" || o.state == "agreed")) {
      o.state = "withdrawn";
      o.note = "O jogador já se transferiu.";
    }
  for (PendingDeal& d : c.world.pending)
    if (d.playerId == playerId) d.fallsThrough = true;
  refreshWages(c);
}

// ---------------------------------------------------------------------------
// The seasons of the universe
// ---------------------------------------------------------------------------
namespace {

// the yearly change of a player's overall by age (the clubs of the AI: the
// managed club's players train, see Training.cpp)
int seasonDelta(const Player& p, int age, Rng& rng) {
  int d = 0;
  if (age <= 21) d = rng.range(1, 4);
  else if (age <= 24) d = rng.range(0, 3);
  else if (age <= 28) d = rng.range(0, 1);
  else if (age <= 31) d = rng.range(-1, 0);
  else if (age <= 33) d = rng.range(-2, -1);
  else d = rng.range(-4, -2);
  if (d > 0) d = std::min(d, std::max(0, p.potential - p.overall()));
  return d;
}

double retireChance(int age, int ovr, bool freeAgent) {
  if (freeAgent && age >= 33 && ovr < 72) return 0.5;
  if (age >= 38) return 0.9;
  if (age == 37) return 0.6;
  if (age == 36) return 0.35;
  if (age == 35) return 0.15;
  return 0.0;
}

std::vector<std::string> universeClubs(const Database& db) {
  std::vector<std::string> out;
  for (const League& l : db.leagues())
    if (l.tier == 1)
      for (const std::string& id : l.clubs) out.push_back(id);
  return out;
}

// the positions a squad lacks most
Pos neededPosition(const std::vector<Player>& squad, Rng& rng) {
  static const Pos kPos[] = {Pos::GK, Pos::CB, Pos::LB, Pos::RB, Pos::CDM, Pos::CM, Pos::CAM, Pos::LW, Pos::RW, Pos::ST};
  static const int kWant[] = {3, 4, 2, 2, 2, 3, 2, 2, 2, 3};
  int best = -100;
  std::vector<Pos> options;
  for (size_t i = 0; i < std::size(kPos); ++i) {
    int have = 0;
    for (const Player& p : squad)
      if (p.mainPos() == kPos[i]) ++have;
    const int deficit = kWant[i] - have;
    if (deficit > best) {
      best = deficit;
      options = {kPos[i]};
    } else if (deficit == best) {
      options.push_back(kPos[i]);
    }
  }
  return options[static_cast<size_t>(rng.range(0, static_cast<int>(options.size()) - 1))];
}

}  // namespace

Player generateYouth(const Database& db, const CareerSave& c, const std::string& clubId, int index, int clubOvr) {
  Rng rng(hashString(c.id + "|base|" + clubId + "|" + std::to_string(c.seasonNumber) + "|" + std::to_string(index)));
  const Club* club = db.club(clubId);
  const std::string country = club ? club->country : "BRA";
  const std::vector<Player> squad = clubSquad(db, c, clubId);
  Player p;
  p.id = str::fmt("base-%s-%d-%d", clubId.c_str(), c.seasonNumber, index);
  const Pos pos = neededPosition(squad, rng);
  p.positions = {pos};
  // the name: a first name and a surname of the country's players (a new combination)
  std::vector<std::string> firsts, lasts;
  std::set<std::string> taken;
  const Player* tmpl = nullptr;
  int tmplGap = 1000;
  const int target = std::clamp(clubOvr - 22 + rng.range(-4, 4), 45, 68);
  for (const std::string& cid : universeClubs(db))
    for (const Player& q : db.squad(cid)) {
      taken.insert(q.name);
      if (q.nationality == country) {
        std::vector<std::string> parts = str::split(q.name, ' ');
        parts.erase(std::remove(parts.begin(), parts.end(), std::string()), parts.end());
        if (parts.size() >= 2) {
          firsts.push_back(parts.front());
          lasts.push_back(parts.back());
        }
      }
      if (q.mainPos() == pos) {
        const int gap = std::abs(q.overall() - (target + 10));
        if (gap < tmplGap) {
          tmplGap = gap;
          tmpl = &q;
        }
      }
    }
  for (const auto& [id, q] : c.world.players) taken.insert(q.name);  // the youth of the career so far
  for (const Player& q : c.squad) taken.insert(q.name);
  if (firsts.empty()) firsts = {"Lucas", "Gabriel", "Mateus", "Rafael"};
  if (lasts.empty()) lasts = {"Silva", "Souza", "Costa", "Pereira"};
  for (int guard = 0; guard < 40; ++guard) {
    p.name = firsts[static_cast<size_t>(rng.range(0, static_cast<int>(firsts.size()) - 1))] + " " +
             lasts[static_cast<size_t>(rng.range(0, static_cast<int>(lasts.size()) - 1))];
    if (!taken.count(p.name)) break;
  }
  p.fullName = p.name;
  p.shortName = p.name;
  p.nationality = country;
  const int age = rng.range(17, 18);
  p.birthDate = c.seasonStart.addDays(-(age * 365 + rng.range(30, 330)));
  p.heightCm = pos == Pos::GK ? rng.range(186, 198) : pos == Pos::CB ? rng.range(182, 195) : rng.range(168, 188);
  // the attributes: a player of the position, scaled to the target
  if (tmpl) p.attributes = tmpl->attributes;
  const int shift = tmpl ? tmpl->overall() - target : 0;
  for (int a = 0; a < kAttrCount; ++a)
    p.attributes.set(attrAt(a), std::clamp(p.attributes.get(attrAt(a)) - shift + rng.range(-3, 3), 15, 95));
  for (int guard = 0; guard < 80 && p.overall() != target; ++guard) {
    const int d = p.overall() > target ? -1 : 1;
    const Attr a = attrAt(rng.range(0, kAttrCount - 1));
    p.attributes.set(a, std::clamp(p.attributes.get(a) + d, 15, 95));
  }
  p.potential = std::clamp(p.overall() + rng.range(10, 24) + (clubOvr - 75) / 3, p.overall() + 5, 90);
  p.source = "Base RSF27 (jogador gerado pelo jogo)";
  p.clubId = clubId;
  return p;
}

std::vector<std::string> worldSeasonEnd(const Database& db, CareerSave& c) {
  std::vector<std::string> told;
  Rng rng(hashString(c.id + "|temporada|" + std::to_string(c.seasonNumber)));
  // the players of the AI's clubs and the free agents: a season older
  std::vector<std::string> ids;
  for (const std::string& cid : universeClubs(db)) {
    if (cid == c.clubId) continue;
    for (const Player& p : clubSquad(db, c, cid)) ids.push_back(p.id);
  }
  for (const Player& p : freeAgents(db, c)) ids.push_back(p.id);
  for (const std::string& id : ids) {
    auto pl = careerPlayer(db, c, id);
    if (!pl) continue;
    const int age = pl->age(c.seasonEnd).value_or(26);
    const std::string club = clubOfPlayer(db, c, id);
    Rng prng(hashString(id + "|" + c.id + "|" + std::to_string(c.seasonNumber)));
    if (prng.uniform() < retireChance(age, pl->overall(), club.empty())) {
      c.world.clubOf[id] = kRetired;
      c.world.players.erase(id);
      c.world.evolution.erase(id);
      c.world.contracts.erase(id);
      if (pl->overall() >= 80)
        addNews(c, "destaque", pl->name + " anuncia a aposentadoria",
                str::fmt("Aos %d anos, ", age) + pl->name + " encerra a carreira" + (club.empty() ? "." : " no " + clubLabel(db, club) + "."),
                {club}, 1, id);
      continue;
    }
    const int d = seasonDelta(*pl, age, prng);
    if (d == 0) continue;
    if (auto it = c.world.players.find(id); it != c.world.players.end()) {
      Player& q = it->second;
      for (int a = 0; a < kAttrCount; ++a) q.attributes.set(attrAt(a), std::clamp(q.attributes.get(attrAt(a)) + d, 1, 99));
      if (q.potential < q.overall()) q.potential = q.overall();
    } else {
      c.world.evolution[id] += d;
    }
  }
  // the managed club's veterans
  std::vector<std::string> leaving;
  for (const Player& p : c.squad) {
    const int age = p.age(c.seasonEnd).value_or(26);
    Rng prng(hashString(p.id + "|" + c.id + "|" + std::to_string(c.seasonNumber)));
    if (prng.uniform() < retireChance(age, p.overall(), false)) leaving.push_back(p.id);
  }
  for (const std::string& id : leaving) {
    const Player* p = findPlayer(db, c, id);
    const std::string who = p ? p->name : id;
    movePlayer(db, c, id, kRetired, 0, "retire");
    told.push_back(who + " encerrou a carreira.");
    addNews(c, "destaque", who + " anuncia a aposentadoria", who + " se despede do " + clubLabel(db, c.clubId) + " e encerra a carreira.",
            {c.clubId}, 2, id);
  }
  // the youth teams: one to three players promoted at each club
  SquadCache squads(db, c);
  for (const std::string& cid : universeClubs(db)) {
    const int size = static_cast<int>(squads.get(cid).size());
    const int ovr = squads.overall(cid);
    int n = cid == c.clubId ? (size >= 34 ? 0 : 2) : size < 24 ? 3 : size < 28 ? 2 : size < 32 ? 1 : 0;
    // a squad left too short (contracts not renewed): the youth team completes it
    const int shortBy = 18 - size;
    if (cid == c.clubId && shortBy > n) {
      n = shortBy;
      told.push_back(str::fmt("O elenco ficaria com %d jogadores: a diretoria promoveu mais jovens da base para completar 18.", size));
    }
    for (int i = 0; i < n; ++i) {
      Player y = generateYouth(db, c, cid, i, ovr);
      if (cid == c.clubId) {
        Contract k;
        k.until = contractEnd(c, 3);
        k.wageWeekly = roundWage(wageScale(db, c, c.clubId, squads) * wageWeight(y, c.seasonEnd) * 0.8);
        c.world.players[y.id] = y;
        c.world.clubOf[y.id] = "";  // a moment without a club, then signed by his club
        movePlayer(db, c, y.id, c.clubId, 0, "base", &k);
        told.push_back(str::fmt("%s (%s, %d anos, geral %d, potencial %d) foi promovido das categorias de base.", y.name.c_str(),
                                posCode(y.mainPos()), y.age(c.seasonEnd).value_or(17), y.overall(), y.potential));
      } else {
        c.world.players[y.id] = y;
        c.world.clubOf[y.id] = cid;
      }
      squads.invalidate(cid);
    }
  }
  (void)rng;
  return told;
}

}  // namespace rsf::career
