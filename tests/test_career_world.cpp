// The career's world (official Etapa 3, items 2.2 to 2.6): the contracts,
// the transfer market (the managed club's offers and the AI's deals), the
// seasons of the universe (growth, retirements, youth teams), the
// sponsors, the press conferences, the training and the news centre.
// Each test checks what the system does to the career, not only that a
// screen shows it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "TestFramework.hpp"
#include "career/CareerStore.hpp"
#include "career/Market.hpp"
#include "career/News.hpp"
#include "career/Press.hpp"
#include "career/Season.hpp"
#include "career/Sponsors.hpp"
#include "career/Training.hpp"
#include "career/World.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "storage/Settings.hpp"

using namespace rsf;

namespace {

struct CwWorld {
  AppPaths paths;
  Database db;
  explicit CwWorld(const char* name) {
    paths.root = rsftest::root();
    paths.saves = rsftest::tempDir(name);
    std::string err;
    loaded = db.loadAll(paths, &err);
  }
  ~CwWorld() { std::filesystem::remove_all(paths.saves); }
  bool loaded = false;
};

bool newCareer(const Database& db, const std::string& club, CareerSave& c) {
  NewCareerOptions opt;
  opt.clubId = club;
  opt.managerName = "Treinador Teste";
  std::string err;
  const bool ok = createCareer(db, opt, c, &err);
  if (!ok) std::printf("    %s\n", err.c_str());
  return ok;
}

int playSeason(const Database& db, CareerSave& c) {
  int mine = 0;
  for (int guard = 0; guard < 400; ++guard) {
    const career::AdvanceReport r = career::advance(db, c);
    if (r.stop == career::StopReason::SeasonOver) break;
    if (r.stop == career::StopReason::MatchDay) {
      if (!career::simulateMyMatch(db, c)) break;
      ++mine;
    } else if (r.stop == career::StopReason::Limit) {
      break;
    }
  }
  return mine;
}

// Days until `until` (the club's matches simulated on the way).
void playUntil(const Database& db, CareerSave& c, const Date& until) {
  for (int guard = 0; guard < 400 && c.currentDate < until; ++guard) {
    const auto r = career::advance(db, c, until.toDays() - c.currentDate.toDays());
    if (r.stop == career::StopReason::MatchDay) {
      if (!career::simulateMyMatch(db, c)) break;
    } else if (r.stop == career::StopReason::SeasonOver) {
      break;
    }
  }
}

std::vector<std::string> universeClubs(const Database& db) {
  std::vector<std::string> out;
  for (const League& l : db.leagues())
    if (l.tier == 1)
      for (const std::string& id : l.clubs) out.push_back(id);
  return out;
}

// Every player of the universe is in one squad at most.
int duplicatedPlayers(const Database& db, const CareerSave& c) {
  std::map<std::string, int> seen;
  for (const std::string& cid : universeClubs(db))
    for (const Player& p : career::clubSquad(db, c, cid)) ++seen[p.id];
  for (const Player& p : career::freeAgents(db, c)) ++seen[p.id];
  int dup = 0;
  for (const auto& [id, n] : seen)
    if (n > 1) {
      if (dup < 3) std::printf("    %s em %d lugares\n", id.c_str(), n);
      ++dup;
    }
  return dup;
}

// A player of another club his club sells (not one of its three best).
std::optional<Player> sellable(const Database& db, const CareerSave& c, int minRank, int maxRank) {
  career::SquadCache squads(db, c);
  for (const std::string& cid : universeClubs(db)) {
    if (cid == c.clubId) continue;
    for (const Player& p : squads.get(cid)) {
      const career::SaleView v = career::saleView(db, c, p, c.clubId, squads);
      if (v.forSale && v.rank >= minRank && v.rank <= maxRank && !p.isGoalkeeper()) return p;
    }
  }
  return std::nullopt;
}

double avgMorale(const CareerSave& c) {
  double sum = 0;
  for (const SquadStatus& s : c.status) sum += s.morale;
  return c.status.empty() ? 0 : sum / static_cast<double>(c.status.size());
}

bool hasPlaceholder(const std::string& s) { return s.find('{') != std::string::npos || s.find('}') != std::string::npos; }

}  // namespace

TEST_CASE("carreira/mundo: contratos e salários do elenco, valores de mercado coerentes com geral, idade e contrato") {
  CwWorld w("cw-contracts");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "bra-flamengo", c));
  double sum = 0;
  int missing = 0;
  for (const Player& p : c.squad) {
    auto it = c.world.contracts.find(p.id);
    if (it == c.world.contracts.end()) {
      ++missing;
      continue;
    }
    CHECK(it->second.wageWeekly >= 500);
    CHECK(c.currentDate < it->second.until);
    sum += career::fromEur(it->second.wageWeekly, c.finances.currency);
  }
  CHECK_EQ(missing, 0);
  CHECK(std::abs(sum - c.finances.wagesWeekly) <= 500.0);  // the bill is shown rounded to the thousand
  CHECK(c.finances.incomeWeekly > c.finances.wagesWeekly);
  CHECK(c.finances.wagesWeekly <= c.finances.wageBudgetWeekly + 1);
  // the values
  const Player& base = c.squad.front();
  Player better = base, older = base;
  for (int a = 0; a < kAttrCount; ++a) better.attributes.set(attrAt(a), std::min(99, base.attributes.get(attrAt(a)) + 6));
  older.birthDate = c.currentDate.addDays(-34 * 365);
  CHECK(career::marketValue(better, c.currentDate) > career::marketValue(base, c.currentDate) * 1.5);
  CHECK(career::marketValue(older, c.currentDate) < career::marketValue(base, c.currentDate));
  CHECK(career::marketValue(base, c.currentDate, 1) < career::marketValue(base, c.currentDate, 3));
  // the best players are worth tens of millions, the weakest much less
  double top = 0, low = 1e18;
  for (const Player& p : c.squad) {
    top = std::max(top, career::marketValue(p, c.currentDate));
    low = std::min(low, career::marketValue(p, c.currentDate));
  }
  std::printf("    valores no elenco: de %s a %s\n", career::moneyFor(c, low).c_str(), career::moneyFor(c, top).c_str());
  CHECK(top > 8e6);
  CHECK(low < top / 8);
  // other clubs' contracts: estimated, one to five seasons
  career::SquadCache squads(w.db, c);
  for (const Player& p : squads.get("eng-arsenal")) {
    const Contract k = career::contractOf(w.db, c, p, squads);
    const int years = career::yearsLeft(c, k);
    CHECK(years >= 1 && years <= 5);
    CHECK(k.wageWeekly > 0);
  }
}

TEST_CASE("carreira/mercado: proposta recusada, contraproposta, acordo, contrato do jogador e a contratação") {
  CwWorld w("cw-buy");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "bra-flamengo", c));
  REQUIRE(career::windowOn(c, c.currentDate).has_value());  // the career starts in the pre-season window
  c.finances.transferBudget = 2e9;
  c.finances.wageBudgetWeekly = 1e9;
  auto target = sellable(w.db, c, 6, 14);
  REQUIRE(target.has_value());
  const std::string seller = career::clubOfPlayer(w.db, c, target->id);
  career::SquadCache squads(w.db, c);
  const career::SaleView view = career::saleView(w.db, c, *target, c.clubId, squads);
  std::printf("    alvo: %s (%s), valor %s, pedido %s\n", target->name.c_str(), seller.c_str(), career::moneyFor(c, view.value).c_str(),
              career::moneyFor(c, view.asking).c_str());
  CHECK(view.asking >= view.value * 0.84);
  // too little
  career::Answer a = career::makeOffer(w.db, c, target->id, view.asking * 0.5, false);
  CHECK(!a.ok);
  CHECK_EQ(career::findOffer(c, a.offerId)->state, std::string("rejected"));
  // close to it: they ask for the price
  a = career::makeOffer(w.db, c, target->id, view.asking * 0.85, false);
  CHECK(a.ok);
  const TransferOffer* o = career::findOffer(c, a.offerId);
  REQUIRE(o);
  CHECK_EQ(o->state, std::string("countered"));
  CHECK(std::abs(o->counter - view.asking) < 1);
  a = career::acceptCounter(w.db, c, a.offerId);
  CHECK(a.ok);
  CHECK_EQ(career::findOffer(c, a.offerId)->state, std::string("agreed"));
  // the player's terms
  const double demand = career::askedWage(w.db, c, target->id);
  const auto [ymin, ymax] = career::yearsWanted(*target, c.currentDate);
  career::Answer t = career::offerTerms(w.db, c, a.offerId, demand * 0.5, ymin);
  CHECK(!t.ok);
  CHECK(t.text.find("pede") != std::string::npos);
  t = career::offerTerms(w.db, c, a.offerId, demand, ymax + 3);
  CHECK(!t.ok);
  const double budgetBefore = c.finances.transferBudget;
  const size_t squadBefore = c.squad.size();
  t = career::offerTerms(w.db, c, a.offerId, demand, ymin);
  std::printf("    %s\n", t.text.c_str());
  REQUIRE(t.ok);
  CHECK_EQ(c.squad.size(), squadBefore + 1);
  CHECK_EQ(career::clubOfPlayer(w.db, c, target->id), c.clubId);
  const auto old = career::clubSquad(w.db, c, seller);
  CHECK(std::none_of(old.begin(), old.end(), [&](const Player& p) { return p.id == target->id; }));
  CHECK(c.world.contracts.count(target->id) == 1);
  CHECK(std::abs((budgetBefore - c.finances.transferBudget) - career::fromEur(view.asking, c.finances.currency)) < 1);
  CHECK(career::findStatus(c, target->id) != nullptr);
  CHECK(std::any_of(c.news.begin(), c.news.end(), [&](const NewsItem& n) { return n.category == "mercado" && n.playerId == target->id; }));
  CHECK(!c.world.moves.empty() && c.world.moves.back().playerId == target->id && c.world.moves.back().kind == "transfer");
  CHECK_EQ(duplicatedPlayers(w.db, c), 0);
}

TEST_CASE("carreira/mercado: três propostas baixas recusadas encerram as negociações por 14 dias") {
  CwWorld w("cw-closed");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "bra-flamengo", c));
  c.finances.transferBudget = 2e9;
  auto target = sellable(w.db, c, 6, 14);
  REQUIRE(target.has_value());
  career::SquadCache squads(w.db, c);
  const career::SaleView view = career::saleView(w.db, c, *target, c.clubId, squads);
  // three low offers: each one a new offer, the rounds add up
  std::vector<std::string> ids;
  for (int i = 0; i < 3; ++i) {
    const career::Answer a = career::makeOffer(w.db, c, target->id, view.asking * 0.4, false);
    CHECK(!a.ok);
    const TransferOffer* o = career::findOffer(c, a.offerId);
    REQUIRE(o);
    CHECK_EQ(o->state, std::string("rejected"));
    CHECK_EQ(o->rounds, i + 1);
    ids.push_back(a.offerId);
  }
  CHECK(ids[0] != ids[1] && ids[1] != ids[2]);  // the ids never repeat
  REQUIRE(c.world.talksClosed.count(target->id) == 1);
  CHECK(c.world.talksClosed[target->id] == c.currentDate.addDays(14));
  CHECK(career::findOffer(c, ids[2])->note.find("Negociações encerradas por 14 dias") != std::string::npos);
  // even the asking price is turned down now, with the reason
  career::SquadCache again(w.db, c);
  const career::SaleView closed = career::saleView(w.db, c, *target, c.clubId, again);
  CHECK(!closed.forSale);
  CHECK(closed.reason.find("encerrou as negociações") != std::string::npos);
  const career::Answer full = career::makeOffer(w.db, c, target->id, view.asking, false);
  CHECK(!full.ok);
  CHECK(full.text.find("encerrou as negociações") != std::string::npos);
  // two weeks later the club listens again; offers older than 14 days no longer count
  c.currentDate = c.currentDate.addDays(15);
  career::SquadCache later(w.db, c);
  CHECK(career::saleView(w.db, c, *target, c.clubId, later).forSale);
  if (career::windowOn(c, c.currentDate)) {
    const career::Answer a = career::makeOffer(w.db, c, target->id, view.asking * 0.4, false);
    const TransferOffer* o = career::findOffer(c, a.offerId);
    REQUIRE(o);
    CHECK_EQ(o->rounds, 1);
  }
}

TEST_CASE("carreira/mercado: janela fechada, agentes livres, empréstimo, renovação e rescisão") {
  CwWorld w("cw-rules");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "esp-sevilla", c));
  c.finances.transferBudget = 2e9;
  c.finances.wageBudgetWeekly = 1e9;
  // a loan in the window: a player who is not a starter at his club
  auto loanee = sellable(w.db, c, 15, 40);
  REQUIRE(loanee.has_value());
  const std::string parent = career::clubOfPlayer(w.db, c, loanee->id);
  career::SquadCache squads(w.db, c);
  const career::SaleView lv = career::saleView(w.db, c, *loanee, c.clubId, squads);
  CHECK(lv.loanable);
  career::Answer a = career::makeOffer(w.db, c, loanee->id, career::roundFee(lv.value * 0.03) + 25e3, true, 1.0);
  CHECK(a.ok);
  CHECK_EQ(career::findOffer(c, a.offerId)->state, std::string("agreed"));
  a = career::offerTerms(w.db, c, a.offerId, 0, 1);
  std::printf("    %s\n", a.text.c_str());
  REQUIRE(a.ok);
  REQUIRE(c.world.contracts.count(loanee->id) == 1);
  CHECK_EQ(c.world.contracts.at(loanee->id).loanFrom, parent);
  CHECK(c.world.contracts.at(loanee->id).loanUntil == c.seasonEnd);
  // the renewal of a player of the squad
  const Player* mine = nullptr;
  for (const Player& p : c.squad)
    if (p.id != loanee->id && !c.world.contracts.at(p.id).loanFrom.size()) mine = &p;
  REQUIRE(mine);
  const std::string mineId = mine->id;
  const auto [ymin, ymax] = career::yearsWanted(*mine, c.currentDate);
  const double asks = career::renewalWage(w.db, c, mineId);
  CHECK(!career::renewContract(w.db, c, mineId, asks * 0.6, ymin).ok);
  const Date before = c.world.contracts.at(mineId).until;
  const career::Answer r = career::renewContract(w.db, c, mineId, asks, ymax);
  CHECK(r.ok);
  CHECK(before <= c.world.contracts.at(mineId).until);
  // the window closes
  Date closed = c.currentDate;
  while (career::windowOn(c, closed)) closed = closed.addDays(1);
  c.currentDate = closed;
  auto other = sellable(w.db, c, 6, 20);
  REQUIRE(other.has_value());
  a = career::makeOffer(w.db, c, other->id, 1e9, false);
  CHECK(!a.ok);
  CHECK(a.text.find("janela") != std::string::npos);
  // the release of the weakest player: he becomes a free agent, the club pays half of what is left
  const Player* weakest = nullptr;
  for (const Player& p : c.squad)
    if (c.world.contracts.at(p.id).loanFrom.empty() && (!weakest || p.overall() < weakest->overall())) weakest = &p;
  REQUIRE(weakest);
  const std::string freeId = weakest->id;
  const double cost = career::releaseCost(w.db, c, freeId);
  const double balance = c.finances.balance;
  CHECK(career::releasePlayer(w.db, c, freeId).ok);
  CHECK(std::abs((balance - c.finances.balance) - cost) < 1);
  CHECK_EQ(career::clubOfPlayer(w.db, c, freeId), std::string());
  const auto frees = career::freeAgents(w.db, c);
  CHECK(std::any_of(frees.begin(), frees.end(), [&](const Player& p) { return p.id == freeId; }));
  // a free agent signs outside the window
  a = career::makeOffer(w.db, c, freeId, 0, false);
  CHECK(a.ok);
  const double demand = career::askedWage(w.db, c, freeId);
  const auto yrs = career::yearsWanted(*career::careerPlayer(w.db, c, freeId), c.currentDate);
  a = career::offerTerms(w.db, c, a.offerId, demand, yrs.first);
  CHECK(a.ok);
  CHECK_EQ(career::clubOfPlayer(w.db, c, freeId), c.clubId);
  // the loan ends with the season
  const auto lines = career::marketSeasonEnd(w.db, c);
  CHECK_EQ(career::clubOfPlayer(w.db, c, loanee->id), parent);
  CHECK(c.world.contracts.count(loanee->id) == 0);
  CHECK(!lines.empty());
  CHECK_EQ(duplicatedPlayers(w.db, c), 0);
}

TEST_CASE("carreira/mercado: a IA negocia na janela — rumores, transferências, nenhum jogador em dois clubes") {
  CwWorld w("cw-ai");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "eng-arsenal", c));
  const auto win = career::windowOn(c, c.currentDate);
  REQUIRE(win.has_value());
  playUntil(w.db, c, win->close.addDays(2));
  int aiTransfers = 0, rumours = 0, completed = 0;
  for (const PlayerMove& m : c.world.moves)
    if (m.from != c.clubId && m.to != c.clubId && (m.kind == "transfer" || m.kind == "free" || m.kind == "loan")) ++aiTransfers;
  for (const NewsItem& n : c.news) {
    rumours += n.category == "rumor";
    completed += n.category == "mercado";
  }
  std::printf("    janela até %s: %d transferências da IA, %d rumores, %d notícias de mercado, %zu propostas\n", win->close.br().c_str(),
              aiTransfers, rumours, completed, c.world.offers.size());
  CHECK(aiTransfers >= 5);
  CHECK(rumours >= 3);
  CHECK_EQ(duplicatedPlayers(w.db, c), 0);
  career::SquadCache squads(w.db, c);
  for (const std::string& cid : universeClubs(w.db)) {
    const size_t n = squads.get(cid).size();
    CHECK(n >= 16 && n <= 40);
  }
  CHECK(c.world.pending.empty());  // the window closed: nothing left half done
  for (const TransferOffer& o : c.world.offers) CHECK(!career::offerOpen(o));
  // the AI's deals are coherent: the buyer had a need and the player improves its weakest place
  int upgrades = 0, checked = 0;
  for (const PlayerMove& m : c.world.moves) {
    if (m.kind != "transfer" || m.from == c.clubId || m.to == c.clubId) continue;
    auto p = career::careerPlayer(w.db, c, m.playerId);
    if (!p) continue;
    ++checked;
    const auto sq = squads.get(m.to);
    int rank = 1;
    for (const Player& q : sq)
      if (q.overall() > p->overall()) ++rank;
    if (rank <= 18) ++upgrades;
  }
  std::printf("    %d de %d contratações da IA entre os 18 melhores do novo clube\n", upgrades, checked);
  CHECK(checked == 0 || upgrades * 10 >= checked * 8);
}

TEST_CASE("carreira/mundo: fim de temporada — evolução, aposentadorias e jogadores da base em todos os clubes") {
  CwWorld w("cw-season");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "bra-palmeiras", c));
  playSeason(w.db, c);
  REQUIRE(career::seasonOver(c));
  int veterans = 0;
  for (const std::string& cid : universeClubs(w.db))
    for (const Player& p : career::clubSquad(w.db, c, cid)) veterans += p.age(c.seasonEnd).value_or(0) >= 36;
  std::string err;
  REQUIRE(career::startNextSeason(w.db, c, &err));
  int retired = 0, youth = 0, clubsWithYouth = 0, mineYouth = 0;
  for (const auto& [id, club] : c.world.clubOf) retired += club == career::kRetired;
  std::set<std::string> names;
  for (const std::string& cid : universeClubs(w.db)) {
    bool any = false;
    for (const Player& p : career::clubSquad(w.db, c, cid))
      if (p.id.rfind("base-", 0) == 0) {
        ++youth;
        any = true;
        CHECK(!p.name.empty());
        CHECK(p.potential > p.overall());
        const int age = p.age(c.currentDate).value_or(0);
        CHECK(age >= 16 && age <= 20);
        CHECK(p.overall() >= 40 && p.overall() <= 72);
        CHECK(names.insert(p.name).second);
        if (cid == c.clubId) ++mineYouth;
      }
    clubsWithYouth += any;
  }
  std::printf("    %d veteranos (36+), %d aposentados, %d jogadores da base em %d clubes (%d no clube), %zu evoluções\n", veterans, retired,
              youth, clubsWithYouth, mineYouth, c.world.evolution.size());
  CHECK(!c.world.evolution.empty());
  CHECK(veterans == 0 || retired > 0);
  CHECK(clubsWithYouth * 10 >= static_cast<int>(universeClubs(w.db).size()) * 7);
  CHECK(mineYouth >= 1);
  CHECK_EQ(duplicatedPlayers(w.db, c), 0);
  // the evolution is applied: a young player of another club grew
  int grew = 0, young = 0;
  for (const auto& [id, d] : c.world.evolution)
    if (const Player* p = w.db.player(id))
      if (p->age(c.currentDate).value_or(30) <= 21) {
        ++young;
        grew += d > 0;
      }
  CHECK(young == 0 || grew * 2 >= young);
  // the new season plays with these squads
  CHECK(career::advance(w.db, c).stop == career::StopReason::MatchDay);
  CHECK(career::simulateMyMatch(w.db, c).has_value());
}

TEST_CASE("carreira/patrocínios: patrocinador master, ofertas com metas, pagamento mensal, bônus e corte") {
  CwWorld w("cw-sponsors");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "esp-real-madrid", c));
  const SponsorDeal* master = career::activeSponsor(c, "master");
  REQUIRE(master);
  CHECK(master->perSeason > 0);
  CHECK(!master->brand.empty());
  std::set<std::string> brands;
  int offers = 0;
  for (const SponsorDeal& d : c.sponsors) {
    CHECK(brands.insert(d.brand).second);
    CHECK(!d.sector.empty());
    CHECK(!hasPlaceholder(career::sponsorGoalText(c, d)));
    if (!d.signedDeal) {
      ++offers;
      CHECK(d.slot == "manga" || d.slot == "treino");
    }
  }
  CHECK_EQ(offers, 6);
  // the shirt's sponsor is worth more than the sleeve's
  const SponsorDeal* sleeve = nullptr;
  for (const SponsorDeal& d : c.sponsors)
    if (!d.signedDeal && d.slot == "manga") sleeve = &d;
  REQUIRE(sleeve);
  CHECK(master->perSeason > sleeve->perSeason * 2);
  const std::string sleeveId = sleeve->id;
  CHECK_EQ(career::signSponsor(w.db, c, sleeveId), std::string());
  CHECK(career::activeSponsor(c, "manga") != nullptr);
  for (const SponsorDeal& d : c.sponsors) CHECK(!((!d.signedDeal) && d.slot == "manga"));
  CHECK(std::any_of(c.news.begin(), c.news.end(), [](const NewsItem& n) { return n.category == "patrocinio"; }));
  CHECK(career::signSponsor(w.db, c, sleeveId) != std::string());  // twice: no
  // the month's money
  SponsorDeal& m = *std::find_if(c.sponsors.begin(), c.sponsors.end(), [](const SponsorDeal& d) { return d.slot == "master" && d.signedDeal; });
  Date first = c.seasonStart;
  while (first.day != 1) first = first.addDays(1);
  c.currentDate = first;
  const double bal = c.finances.balance;
  career::sponsorDay(w.db, c);
  CHECK(m.paidThisSeason > 0);
  CHECK(m.paidThisSeason < m.dueThisSeason);
  CHECK(c.finances.balance > bal);
  // a target met pays the bonus; one missed cuts the next season
  m.goalKind = "wins";
  m.goalValue = 0;
  const double before = c.finances.balance;
  career::sponsorDay(w.db, c);  // the same day: no second installment
  CHECK_EQ(m.metSeason, c.seasonNumber);
  CHECK(std::abs(c.finances.balance - before - m.bonus) < 1);
  SponsorDeal& s = *std::find_if(c.sponsors.begin(), c.sponsors.end(), [](const SponsorDeal& d) { return d.slot == "manga" && d.signedDeal; });
  s.goalKind = "unbeaten";
  s.goalValue = -1;
  s.cutIfMissed = 0.2;
  s.seasons = 2;
  career::sponsorDay(w.db, c);
  CHECK_EQ(s.missedSeason, c.seasonNumber);
  // the season ends: the rest is paid, the cut applies the next season
  const auto lines = career::sponsorSeasonEnd(w.db, c);
  CHECK(!lines.empty());
  ++c.seasonNumber;
  career::sponsorSeasonStart(w.db, c);
  const SponsorDeal* cut = career::activeSponsor(c, "manga");
  REQUIRE(cut);
  CHECK(std::abs(cut->dueThisSeason - std::round(cut->perSeason * 0.8)) < 1);
}

TEST_CASE("carreira/coletivas: perguntas do contexto do jogo, respostas mudam moral, diretoria e torcida; promessa cobrada") {
  CwWorld w("cw-press");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "bra-flamengo", c));
  bool promiseTested = false;
  std::set<std::string> ids;
  std::string lastIds;
  for (int match = 0; match < 12; ++match) {
    REQUIRE(career::advance(w.db, c).stop == career::StopReason::MatchDay);
    auto pc = career::preMatchConference(w.db, c);
    REQUIRE(pc.has_value());
    CHECK_EQ(pc->questions.size(), static_cast<size_t>(3));
    std::string theseIds;
    for (const career::PressQuestion& q : pc->questions) {
      CHECK(!q.text.empty() && !hasPlaceholder(q.text));
      CHECK(!q.reporter.empty());
      CHECK_EQ(q.answers.size(), static_cast<size_t>(3));
      for (const career::PressAnswer& a : q.answers) CHECK(!a.text.empty() && !hasPlaceholder(a.text) && !hasPlaceholder(a.headline));
      ids.insert(q.id);
      theseIds += q.id + " ";
    }
    // the first answer with a promise, else the first ones
    std::vector<int> answers(pc->questions.size(), 0);
    bool promised = false;
    int expectTeam = 0;
    for (size_t i = 0; i < pc->questions.size(); ++i) {
      for (size_t k = 0; k < pc->questions[i].answers.size(); ++k)
        if (!promiseTested && pc->questions[i].answers[k].promise) {
          answers[i] = static_cast<int>(k);
          promised = true;
        }
      expectTeam += pc->questions[i].answers[static_cast<size_t>(answers[i])].team;
    }
    // the morale moves by the answers (from 50, no clamping)
    int playerSum = 0;
    for (size_t i = 0; i < pc->questions.size(); ++i)
      if (!pc->questions[i].playerId.empty()) playerSum += pc->questions[i].answers[static_cast<size_t>(answers[i])].player;
    for (SquadStatus& s : c.status) s.morale = 50;
    const double moraleBefore = avgMorale(c);
    const career::PressOutcome out = career::holdConference(w.db, c, *pc, answers);
    CHECK(!out.lines.empty());
    const double expected = expectTeam + static_cast<double>(playerSum) / static_cast<double>(c.status.size());
    CHECK(std::abs((avgMorale(c) - moraleBefore) - expected) < 0.01);
    CHECK(career::conferenceHeld(c, pc->key));
    CHECK(!career::preMatchConference(w.db, c).has_value());  // once
    if (promised) CHECK_EQ(c.press.promise, pc->key);
    const int fans = c.press.fanSupport;
    auto rep = career::simulateMyMatch(w.db, c);
    REQUIRE(rep.has_value());
    if (promised) {
      promiseTested = true;
      CHECK(c.press.promise.empty());
      const NewsItem& n = c.news.back();
      std::printf("    promessa: %s\n", n.headline.c_str());
      const bool kept = std::any_of(c.news.begin(), c.news.end(), [](const NewsItem& x) { return x.headline.find("cumpre a promessa") != std::string::npos; });
      const bool broken = std::any_of(c.news.begin(), c.news.end(), [](const NewsItem& x) { return x.headline.find("Promessa não cumprida") != std::string::npos; });
      CHECK(kept || broken);
      CHECK(kept ? c.press.fanSupport >= fans : c.press.fanSupport < fans);
    }
    auto post = career::postMatchConference(w.db, c, *rep);
    REQUIRE(post.has_value());
    CHECK(!post->questions.empty());
    for (const career::PressQuestion& q : post->questions) CHECK(!hasPlaceholder(q.text));
    if (match % 2) career::skipConference(w.db, c, *post);
    else career::holdConference(w.db, c, *post, {2, 2, 2});
    CHECK(!career::postMatchConference(w.db, c, *rep).has_value());
    CHECK(theseIds != lastIds);
    lastIds = theseIds;
  }
  std::printf("    %zu perguntas diferentes em 12 coletivas pré-jogo; torcida %d (%s)\n", ids.size(), c.press.fanSupport,
              career::fanMoodLabel(c.press.fanSupport));
  CHECK(promiseTested);
  CHECK(ids.size() >= 10);
  // a signing's presentation
  c.press.special.clear();  // (a crisis or a title may be waiting)
  c.press.special.push_back("signing:" + c.squad.front().id);
  auto sp = career::specialConference(w.db, c);
  REQUIRE(sp.has_value());
  CHECK(sp->title.find(c.squad.front().name) != std::string::npos);
  career::statusOf(c, c.squad.front().id).morale = 50;
  const int playerMorale = 50;
  career::holdConference(w.db, c, *sp, {0, 0, 0});
  CHECK(career::findStatus(c, c.squad.front().id)->morale > playerMorale);
  CHECK(!career::specialConference(w.db, c).has_value());
}

TEST_CASE("carreira/treinos: carga intensa rende mais e machuca mais; recuperação e preparação contam no jogo") {
  CwWorld w("cw-training");
  REQUIRE(w.loaded);
  CareerSave hard, soft;
  REQUIRE(newCareer(w.db, "bra-palmeiras", hard));
  REQUIRE(newCareer(w.db, "bra-palmeiras", soft));
  hard.training.focus = TrainingFocus::Physical;
  hard.training.load = TrainingLoad::Intense;
  hard.training.autoAdjust = false;
  soft.training.focus = TrainingFocus::Recovery;
  soft.training.load = TrainingLoad::Light;
  soft.training.autoAdjust = false;
  // the weeks of training only (no matches in the way)
  hard.competitions.clear();
  soft.competitions.clear();
  // the same days, without matches: train
  int hardInjuries = 0, softInjuries = 0;
  double hardXp = 0, softXp = 0;
  for (int day = 0; day < 120; ++day) {
    for (CareerSave* c : {&hard, &soft}) {
      c->currentDate = c->currentDate.addDays(1);
      for (SquadStatus& s : c->status) {
        s.injuryDays = 0;
        s.fitness = std::min(s.fitness, 90);
      }
      const size_t inbox = c->inbox.size();
      career::trainingDay(w.db, *c);
      for (size_t i = inbox; i < c->inbox.size(); ++i)
        if (c->inbox[i].subject.rfind("Lesão no treino", 0) == 0) ++(c == &hard ? hardInjuries : softInjuries);
    }
  }
  for (const SquadStatus& s : hard.status)
    for (float x : s.training.xp) hardXp += x;
  for (const SquadStatus& s : soft.status)
    for (float x : s.training.xp) softXp += x;
  int hardGrowth = 0, softGrowth = 0;
  for (const SquadStatus& s : hard.status) hardGrowth += s.training.growth;
  for (const SquadStatus& s : soft.status) softGrowth += s.training.growth;
  std::printf("    120 dias: intenso/físico %d lesões, evolução %d (+xp %.0f); leve/recuperação %d lesões, evolução %d (+xp %.0f)\n",
              hardInjuries, hardGrowth, hardXp, softInjuries, softGrowth, softXp);
  CHECK(hardInjuries > softInjuries);
  CHECK(hardGrowth + hardXp / 100.0 > softGrowth + softXp / 100.0);
  // the edge in a match: bounded, better with morale and preparation
  std::vector<std::string> xi;
  for (size_t i = 0; i < 11 && i < hard.squad.size(); ++i) xi.push_back(hard.squad[i].id);
  for (SquadStatus& s : hard.status) s.morale = 100;
  hard.training.cohesion = 100;
  hard.training.prepared = 3;
  hard.training.preparedFor = "x:1";
  const int high = career::trainingEdge(hard, xi, "x:1");
  for (SquadStatus& s : hard.status) s.morale = 10;
  hard.training.cohesion = 0;
  const int low = career::trainingEdge(hard, xi, "y:2");
  std::printf("    vantagem no jogo: %d (moral e entrosamento no máximo, jogo preparado) e %d (no mínimo)\n", high, low);
  CHECK(high > 0 && high <= 4);
  CHECK(low < 0 && low >= -4);
  // the automatic plan: recovery the day after a match, preparation the day before
  CareerSave auto_;
  REQUIRE(newCareer(w.db, "bra-palmeiras", auto_));
  REQUIRE(career::advance(w.db, auto_).stop == career::StopReason::MatchDay);
  CHECK(career::focusToday(auto_) == TrainingFocus::MatchPrep);
  REQUIRE(career::simulateMyMatch(w.db, auto_));
  career::advance(w.db, auto_, 1);
  CHECK(career::focusToday(auto_) == TrainingFocus::Recovery);
}

TEST_CASE("carreira/notícias: resultados, rodada, tabela, lesões e mercado viram notícias, sem manchete repetida no mesmo dia") {
  CwWorld w("cw-news");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "eng-arsenal", c));
  for (int i = 0; i < 10; ++i) {
    if (career::advance(w.db, c).stop != career::StopReason::MatchDay) break;
    REQUIRE(career::simulateMyMatch(w.db, c));
  }
  std::map<std::string, int> cats;
  std::set<std::string> perDay;
  int dup = 0;
  for (const NewsItem& n : c.news) {
    ++cats[n.category];
    CHECK(!n.headline.empty());
    CHECK(!n.body.empty());
    CHECK(!hasPlaceholder(n.headline) && !hasPlaceholder(n.body));
    if (!perDay.insert(n.date.iso() + n.headline).second) ++dup;
  }
  std::string list;
  for (const auto& [k, n] : cats) list += k + " " + std::to_string(n) + ", ";
  std::printf("    %zu notícias: %s\n", c.news.size(), list.c_str());
  CHECK(c.news.size() >= 15);
  CHECK(cats["resultado"] >= 8);
  CHECK(cats["rumor"] + cats["mercado"] >= 3);
  CHECK_EQ(dup, 0);
  CHECK(career::unreadNews(c) > 0);
  int club = 0;
  for (const NewsItem& n : c.news) club += career::newsMatchesFilter(n, 1);
  CHECK(club >= 10);
}

TEST_CASE("carreira: save com mercado, patrocínios, notícias, treinos e coletivas — carregar e seguir igual; duas temporadas inteiras") {
  CwWorld w("cw-save");
  REQUIRE(w.loaded);
  CareerSave a;
  REQUIRE(newCareer(w.db, "bra-palmeiras", a));
  for (int i = 0; i < 5; ++i) {
    if (career::advance(w.db, a).stop != career::StopReason::MatchDay) break;
    if (auto pc = career::preMatchConference(w.db, a)) career::holdConference(w.db, a, *pc, {1, 1, 1});
    REQUIRE(career::simulateMyMatch(w.db, a));
  }
  CareerStore store(w.paths);
  std::string err;
  REQUIRE(store.save(a, &err));
  CareerSave b;
  REQUIRE(store.load(a.id, b, &err));
  career::completeLoad(w.db, b);
  CHECK(careerToJson(a) == careerToJson(b));
  for (int i = 0; i < 4; ++i) {
    const auto ra = career::advance(w.db, a), rb = career::advance(w.db, b);
    CHECK(ra.stop == rb.stop);
    if (ra.stop != career::StopReason::MatchDay) break;
    REQUIRE(career::simulateMyMatch(w.db, a));
    REQUIRE(career::simulateMyMatch(w.db, b));
  }
  CHECK(careerToJson(a) == careerToJson(b));
  // two whole seasons with every system running
  for (int season = 0; season < 2; ++season) {
    playSeason(w.db, a);
    REQUIRE(career::seasonOver(a));
    REQUIRE(career::startNextSeason(w.db, a, &err));
    // each sponsor slot: a deal in force, or offers valid on the new season's first day (they
    // used to be dated from the old season's end and expire before the first day of the new one)
    career::sponsorDay(w.db, a);
    for (const char* slot : career::kSponsorSlots) {
      bool covered = career::activeSponsor(a, slot) != nullptr;
      for (const SponsorDeal& d : a.sponsors)
        if (!d.signedDeal && d.slot == slot && !(d.offerExpires < a.currentDate)) covered = true;
      CHECK(covered);
    }
    CHECK_EQ(duplicatedPlayers(w.db, a), 0);
    CHECK(a.squad.size() >= static_cast<size_t>(career::kMinSquad));
    CHECK(a.squad.size() <= static_cast<size_t>(career::kMaxSquad));
    CHECK(std::isfinite(a.finances.balance));
    CHECK(a.news.size() <= 500);
    CHECK(a.inbox.size() <= 400);
    for (const Player& p : a.squad) CHECK(a.world.contracts.count(p.id) == 1);
  }
  std::printf("    depois de 2 temporadas: elenco %zu, saldo %s, %zu notícias, %zu transferências registradas\n", a.squad.size(),
              str::money(a.finances.balance, a.finances.currency).c_str(), a.news.size(), a.world.moves.size());
  CHECK_EQ(a.history.size(), static_cast<size_t>(2));
}
