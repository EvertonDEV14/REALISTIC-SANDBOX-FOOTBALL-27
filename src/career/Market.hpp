#pragma once
// The career's transfer market (official Etapa 3, item 2.4): the windows,
// the offers for players of other clubs (the club answers: it accepts, asks
// for more or says no, by the player's value and his importance to it), the
// personal terms (the player answers: wage, years, the size of the club),
// loans both ways, renewals, the release of a player, the offers of the AI
// clubs for the managed club's players (after the rumours of their
// interest), and the AI clubs' own deals: each club looks for its weakest
// position and buys a player who improves it from a club that sells,
// within its budget (made public as a rumour, completed days later, some
// fall through). Free agents can be signed outside the windows.
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "career/Career.hpp"
#include "career/World.hpp"

namespace rsf {
class Database;
}

namespace rsf::career {

inline constexpr int kMaxSquad = 36;
inline constexpr int kMinSquad = 18;

// ---- the windows ----
struct TransferWindow {
  std::string name;
  Date open, close;
};
// The season's windows: pre-season and mid-season.
std::vector<TransferWindow> transferWindows(const CareerSave& c);
std::optional<TransferWindow> windowOn(const CareerSave& c, const Date& d);
std::optional<TransferWindow> nextWindow(const CareerSave& c);
// "Janela de pré-temporada aberta até 23/08/2026" / "Janela fechada: a próxima abre em 02/01/2027"
std::string windowStatus(const CareerSave& c);

// ---- how a club sees a sale ----
struct SaleView {
  double value = 0, asking = 0;  // euros
  bool forSale = true;
  bool loanable = false;
  std::string reason;  // why it does not sell
  int rank = 0;        // the player's place in his club by overall (1 = its best)
};
SaleView saleView(const Database& db, const CareerSave& c, const Player& p, const std::string& buyer, SquadCache& squads);

// ---- answers ----
struct Answer {
  bool ok = false;   // the step went through
  std::string text;  // the other side's answer (or why nothing was sent)
  std::string offerId;
};

// ---- the managed club buys or borrows ----
// An offer for a player of another club (a free agent: straight to his terms).
Answer makeOffer(const Database& db, CareerSave& c, const std::string& playerId, double fee, bool loan, double wageShare = 1.0);
// The managed club accepts the other club's counter-offer.
Answer acceptCounter(const Database& db, CareerSave& c, const std::string& offerId);
// The player's personal terms (wage in euros a week, years): when he agrees
// the move is done (a loan: he only has to agree to come).
Answer offerTerms(const Database& db, CareerSave& c, const std::string& offerId, double wage, int years);
void withdrawOffer(CareerSave& c, const std::string& offerId);
// What a player asks to join the managed club (euros a week) and the
// contract lengths he accepts (min, max years).
double askedWage(const Database& db, const CareerSave& c, const std::string& playerId);
std::pair<int, int> yearsWanted(const Player& p, const Date& on);

// ---- the managed club's players ----
Answer renewContract(const Database& db, CareerSave& c, const std::string& playerId, double wage, int years);
double renewalWage(const Database& db, const CareerSave& c, const std::string& playerId);  // euros a week
double releaseCost(const Database& db, const CareerSave& c, const std::string& playerId);  // the club's currency
Answer releasePlayer(const Database& db, CareerSave& c, const std::string& playerId);
void setListed(CareerSave& c, const std::string& playerId, bool forSale, bool forLoan);
bool listedForSale(const CareerSave& c, const std::string& playerId);
bool listedForLoan(const CareerSave& c, const std::string& playerId);
void toggleShortlist(CareerSave& c, const std::string& playerId);
bool shortlisted(const CareerSave& c, const std::string& playerId);
// The offers received for them.
Answer acceptIncoming(const Database& db, CareerSave& c, const std::string& offerId);
Answer rejectIncoming(const Database& db, CareerSave& c, const std::string& offerId);
Answer counterIncoming(const Database& db, CareerSave& c, const std::string& offerId, double fee);

TransferOffer* findOffer(CareerSave& c, const std::string& offerId);
const TransferOffer* findOffer(const CareerSave& c, const std::string& offerId);
bool offerOpen(const TransferOffer& o);  // pending, countered or agreed
int offersWaiting(const CareerSave& c);  // received and waiting for an answer
// "Aguardando sua resposta", "Contraproposta", "Acordo entre os clubes"...
const char* offerStateLabel(const TransferOffer& o, const std::string& managedClub);

// ---- the search ----
struct PlayerFilter {
  std::string text;      // part of the name
  int group = 0;         // 0 all, 1 goalkeepers, 2 defenders, 3 midfielders, 4 forwards
  int minOvr = 0, maxAge = 99;
  double maxValue = 0;   // euros (0: any)
  bool freeOnly = false;
  std::string leagueId;  // "" all
};
struct MarketRow {
  std::string playerId, clubId;
  int ovr = 0, pot = 0, age = 0;
  double value = 0;  // euros
};
std::vector<MarketRow> searchPlayers(const Database& db, const CareerSave& c, const PlayerFilter& f, size_t limit = 400);
int positionGroup(Pos p);  // 1 goalkeepers, 2 defenders, 3 midfielders, 4 forwards

// ---- the days ----
// A day of the market (called at the end of every day): the expiries, the
// AI's deals, the interest in the managed club's players and their offers.
void marketDay(const Database& db, CareerSave& c);
// The end of a season: the loans end, the managed club's contracts that
// end leave, the offers close. Returns the lines for the season review.
std::vector<std::string> marketSeasonEnd(const Database& db, CareerSave& c);
// The start of a season: the AI clubs' money for transfers.
void marketSeasonStart(const Database& db, CareerSave& c);

}  // namespace rsf::career
