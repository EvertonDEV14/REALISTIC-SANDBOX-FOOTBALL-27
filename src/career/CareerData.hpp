#pragma once
// The data of the career systems of the official Etapa 3, items 2.2 to 2.6:
// the contracts and the transfer market, the training, the sponsors, the
// news centre and the press conferences. They live in the career save
// (version 2): every field is optional, and a save without them is
// completed when it is opened (career::completeLoad).
//
// Money: the market (fees, wages, values) is kept in euros and shown in the
// club's currency at fixed RSF27 rates; the sponsors are in the club's
// currency, like the finances. All of it is estimated by the game: the data
// has no contracts, fees, wages or sponsors.
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/Date.hpp"
#include "core/Json.hpp"
#include "players/Player.hpp"

namespace rsf {

// ---------------------------------------------------------------------------
// Contracts and the transfer market (item 2.4)
// ---------------------------------------------------------------------------
struct Contract {
  double wageWeekly = 0;      // euros
  Date until;                 // the last day of the contract (the end of a season)
  std::string loanFrom;       // on loan from this club ("" = the club's own player)
  Date loanUntil;             // a loan: the day he goes back
  double loanWageShare = 1;   // a loan: the share of his wage the borrower pays
};

// A player who changed clubs in the career.
struct PlayerMove {
  std::string playerId;
  std::string from, to;  // club ids ("" = sem clube)
  Date date;
  double fee = 0;        // euros
  // "transfer", "loan", "loan-return", "free" (a free agent signed),
  // "release" (contract terminated), "contract-end"
  std::string kind = "transfer";
};

// A deal between two clubs of the AI, agreed and made public as a rumour:
// it is completed on `completes`, unless it falls through. When the player
// is the managed club's, it is an AI club's interest: on `completes` it
// becomes an offer the managed club answers.
struct PendingDeal {
  std::string playerId, from, to;
  double fee = 0;  // euros
  bool loan = false;
  Date announced, completes;
  bool fallsThrough = false;  // decided when agreed: the rumour fades
};

// An offer between the managed club and another club, either way.
struct TransferOffer {
  std::string id;
  std::string playerId;
  std::string seller, buyer;  // club ids: the managed club is one of them
  bool loan = false;
  double fee = 0;             // euros (a loan: its fee)
  double wageShare = 1;       // a loan: the share of the wage the borrower pays
  Date made, expires;
  // "pending"   waiting for the managed club's answer (an offer received)
  // "countered" the other club asked for `counter`
  // "agreed"    the clubs agree: the player's personal terms are next
  // "done", "rejected", "withdrawn", "expired", "refused" (the player said no)
  std::string state = "pending";
  double counter = 0;  // euros
  int rounds = 0;
  std::string note;    // the last answer, in Portuguese
};

struct CareerWorld {
  std::map<std::string, std::string> clubOf;  // moved players: player id -> club ("" = sem clube)
  std::map<std::string, Player> players;      // the career's copy of the moved players who were at the managed club
  std::map<std::string, Contract> contracts;  // the contracts the career set (the managed squad's, the moved players')
  std::vector<PlayerMove> moves;              // every move of the career, the oldest first
  std::vector<PendingDeal> pending;           // the AI's agreed deals
  std::map<std::string, double> budgets;      // the AI clubs' money for transfers this season (euros)
  std::vector<TransferOffer> offers;          // with the managed club, both ways
  std::vector<std::string> shortlist;         // players the coach follows
  std::vector<std::string> forSale, forLoan;  // the managed club's players offered to the market
  std::map<std::string, Date> talksClosed;    // player id -> until when his club refuses new offers
  // the seasons of the universe: the overall each database player gained or
  // lost in the career (applied to all his attributes; the copies in
  // `players` carry their own)
  std::map<std::string, int> evolution;
};

// ---------------------------------------------------------------------------
// Training (item 2.3)
// ---------------------------------------------------------------------------
enum class TrainingFocus : uint8_t { Physical, Attacking, Defending, Technical, Tactical, Recovery, MatchPrep };
inline constexpr int kTrainingFocusCount = 7;
enum class TrainingLoad : uint8_t { Light, Normal, Intense };
inline constexpr int kTrainingLoadCount = 3;

struct TrainingPlan {
  TrainingFocus focus = TrainingFocus::Technical;
  TrainingLoad load = TrainingLoad::Normal;
  bool autoAdjust = true;  // the staff: recovery the day after a match, preparation the day before
  int cohesion = 55;       // the team's understanding of its tactics, 0..100
  int prepared = 0;        // days spent preparing the next match (0..3)
  std::string preparedFor; // ... which one ("competition:fixture")
  // what the squad trained on each day of the last week (the newest last)
  std::vector<int> lastDays;
};

// ---------------------------------------------------------------------------
// Sponsors (item 2.5)
// ---------------------------------------------------------------------------
struct SponsorDeal {
  std::string id;
  std::string slot;    // "master" (shirt front), "manga" (sleeve), "treino" (training kit)
  std::string brand;   // fictional, generated by the game
  std::string sector;  // "Seguros", "Telecomunicações"...
  double perSeason = 0;  // the club's currency
  int seasons = 1;       // how long
  int fromSeason = 1;    // the career season it starts (seasonNumber)
  // the target: "position" (the league, at most goalValue), "stage" (a cup:
  // reach the stage index goalValue of goalComp), "wins" (league wins),
  // "goals" (goals in all competitions), "unbeaten" (home league matches
  // without a defeat)
  std::string goalKind;
  int goalValue = 0;
  std::string goalComp;
  double bonus = 0;       // paid when the target is met (the club's currency)
  double cutIfMissed = 0; // 0..0.5: the share of the next season's money lost when it is missed
  bool signedDeal = false;  // false: an offer
  Date offerExpires;        // an offer: the last day to sign it
  int metSeason = 0;        // the season the target was met (0 = not yet)
  int missedSeason = 0;     // the season it was missed
  double paidThisSeason = 0;
  double dueThisSeason = 0;  // what it pays this season (less when signed during it, or cut)
  int lastPaidMonth = 0;     // year * 100 + month of the last installment
};

// ---------------------------------------------------------------------------
// News centre (item 2.6)
// ---------------------------------------------------------------------------
struct NewsItem {
  std::string id;
  Date date;
  // "resultado", "destaque", "lesao", "mercado", "rumor", "competicao",
  // "tabela", "titulo", "crise", "desempenho", "coletiva"
  std::string category;
  std::string headline, body;
  std::vector<std::string> clubs;  // the clubs it is about
  std::string playerId;
  int importance = 1;      // 1..3
  bool aboutClub = false;  // about the managed club
  bool read = false;
};

// ---------------------------------------------------------------------------
// Press conferences (item 2.2)
// ---------------------------------------------------------------------------
struct PressState {
  int fanSupport = 60;               // the fans' mood, 0..100
  std::vector<std::string> recent;   // the question templates of the last conferences (no repeats)
  std::vector<std::string> held;     // the conferences held ("pre:<comp>:<fixture>", "post:...", "special:...")
  std::vector<std::string> special;  // special conferences waiting: "signing:<player>", "title:<comp>", "crisis:<date>"
  std::string promise;               // a win promised before a match: "pre:<comp>:<fixture>"
};

// The added state of a player of the managed squad (part of SquadStatus).
struct PlayerTraining {
  std::string focus;              // individual plan ("" = the team's): see career::kIndividualPlans
  std::array<float, 6> xp{};      // training progress of each attribute group (100 = +1)
  int ovrAtSeasonStart = 0;       // the season's growth
  int growth = 0;                 // attribute points gained this season
};

// ---- serialization (CareerData.cpp) ----
Json contractToJson(const Contract& k);
Contract contractFromJson(const Json& j);
Json worldToJson(const CareerWorld& w);
void worldFromJson(const Json& j, CareerWorld& w);
Json trainingToJson(const TrainingPlan& t);
TrainingPlan trainingFromJson(const Json& j);
Json sponsorToJson(const SponsorDeal& s);
SponsorDeal sponsorFromJson(const Json& j);
Json newsToJson(const NewsItem& n);
NewsItem newsFromJson(const Json& j);
Json pressToJson(const PressState& p);
PressState pressFromJson(const Json& j);
Json playerTrainingToJson(const PlayerTraining& t);
PlayerTraining playerTrainingFromJson(const Json& j);

}  // namespace rsf
