#pragma once
// The career's world (official Etapa 3, items 2.1 and 2.4): who plays where
// after the career's transfers, the contracts, the market values and the
// wages. The game's database is never changed: each career keeps its own
// record of the moves, so the original leagues and squads stay as they are
// for the other modes and the other careers.
//
// Values, fees and wages are RSF27 estimates kept in euros and shown in the
// club's currency at fixed rates of the game (not live exchange rates): the
// data has no contracts, fees or wages.
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "career/Career.hpp"

namespace rsf {
class Database;
}

namespace rsf::career {

// ---- money ----
double eurPerUnit(const std::string& currency);  // fixed RSF27 rates: "€" 1, "£" 1.17, "R$" 0.17
double toEur(double amount, const std::string& currency);
double fromEur(double euros, const std::string& currency);
// Rounded the way clubs talk about a fee (steps of 25 mil, 100 mil, 500 mil).
double roundFee(double euros);
// Rounded to a step of 500 (wages).
double roundWage(double euros);
// Euros in the managed club's currency ("R$ 12,5 mi").
std::string moneyFor(const CareerSave& c, double euros);

// ---- where the players are ----
// The "club" of a retired player.
inline constexpr const char* kRetired = "#aposentado";
// The club of a player in this career ("" = sem clube, kRetired).
std::string clubOfPlayer(const Database& db, const CareerSave& c, const std::string& playerId);
// His record (the managed squad's copy, a moved player's copy or the
// database's, without the seasons of the career): for names. nullptr when
// unknown.
const Player* findPlayer(const Database& db, const CareerSave& c, const std::string& playerId);
// His data in this career, the seasons of the career included.
std::optional<Player> careerPlayer(const Database& db, const CareerSave& c, const std::string& playerId);
// A club's squad in this career: the database's without the players who
// left and with those who arrived; the managed club's is its career squad.
std::vector<Player> clubSquad(const Database& db, const CareerSave& c, const std::string& clubId);
// The players without a club (released, contracts ended).
std::vector<Player> freeAgents(const Database& db, const CareerSave& c);

// The squads of the universe, built once and kept until a move (the market
// and the simulations ask for them many times a day).
class SquadCache {
 public:
  SquadCache(const Database& db, const CareerSave& c) : db_(db), c_(c) {}
  const std::vector<Player>& get(const std::string& clubId);
  int overall(const std::string& clubId);  // the best XI's overall
  void invalidate(const std::string& clubId);

 private:
  const Database& db_;
  const CareerSave& c_;
  std::map<std::string, std::vector<Player>> squads_;
  std::map<std::string, int> ovr_;
};

// ---- values, wages, contracts ----
// The estimated market value in euros (overall, age, potential, position,
// years left on the contract).
double marketValue(const Player& p, const Date& on, int yearsLeft = 3);
// How much a player weighs in a wage bill (overall and age): the wages of a
// squad are shared by these weights.
double wageWeight(const Player& p, const Date& on);
// What a club pays (euros a week) for one unit of wageWeight.
double wageScale(const Database& db, const CareerSave& c, const std::string& clubId, SquadCache& squads);
// The weekly wage (euros) a player asks to join `clubId` (at least what he
// earns now; more when he goes to a richer club).
double wageDemand(const Database& db, const CareerSave& c, const Player& p, const std::string& clubId, SquadCache& squads);

// The contract of a player: the career's when it has one, or the one the
// game estimates for a player of another club (one to five years, renewed
// by his club when it ends).
Contract contractOf(const Database& db, const CareerSave& c, const Player& p, SquadCache& squads);
// Seasons left on a contract counting the current one (0: it has ended).
int yearsLeft(const CareerSave& c, const Contract& k);
// The end of the season `years - 1` seasons after the current one.
Date contractEnd(const CareerSave& c, int years);

// The managed squad's contracts (created when missing: the club's wage bill
// estimate shared by the players' weights) and the weekly bill.
void ensureSquadContracts(const Database& db, CareerSave& c);
void refreshWages(CareerSave& c);

// ---- moves ----
// Moves a player in this career: out of or into the managed squad (its
// statuses and lists), the copies, the contracts and the record. `to` ""
// = sem clube. A player joining the managed club needs `contract`.
void movePlayer(const Database& db, CareerSave& c, const std::string& playerId, const std::string& to, double fee,
                const std::string& kind, const Contract* contract = nullptr);

// ---- the seasons of the universe ----
// The end of a season for the clubs of the AI and the free agents: the
// young grow and the veterans decline, the oldest retire (the managed
// club's too), each club promotes youth players (generated by the game:
// fictional names made from the names of the data, marked "Base RSF27").
// Returns what the managed club should be told (retirements, promotions).
std::vector<std::string> worldSeasonEnd(const Database& db, CareerSave& c);
// A youth player generated for a club (deterministic for the career, the
// season and `index`).
Player generateYouth(const Database& db, const CareerSave& c, const std::string& clubId, int index, int clubOvr);

// The club names, for the texts.
std::string clubLabel(const Database& db, const std::string& clubId);  // "sem clube" for ""

}  // namespace rsf::career
