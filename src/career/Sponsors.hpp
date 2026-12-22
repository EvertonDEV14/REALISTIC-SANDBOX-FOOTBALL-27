#pragma once
// The career's sponsors (official Etapa 3, item 2.5). Three properties of
// the club (the shirt's front, the sleeve, the training kit), each with a
// deal: the money of a season (paid month by month), how many seasons, and
// a target with a bonus when it is met and, in the more demanding deals, a
// cut of the next season's money when it is missed. The brands are
// fictional, made by the game from invented syllables: never real brands.
// The offers are fitted to the club: its size (its wage bill), the fans'
// mood and what the club can achieve (its strength in its league and cups).
#include <string>
#include <vector>

#include "career/Career.hpp"

namespace rsf {
class Database;
}

namespace rsf::career {

inline constexpr const char* kSponsorSlots[] = {"master", "manga", "treino"};

const char* sponsorSlotName(const std::string& slot);  // "Patrocínio master (frente da camisa)"
// "Terminar a liga entre os 4 primeiros", "Vencer 20 jogos da liga"...
std::string sponsorGoalText(const CareerSave& c, const SponsorDeal& d);

struct GoalProgress {
  int now = 0, target = 0;
  bool met = false, failed = false;
  bool applies = true;  // false: the competition of the target is not played this season
  std::string text;     // "12 de 20 vitórias", "6º lugar (meta: 4º)"...
};
GoalProgress sponsorProgress(const CareerSave& c, const SponsorDeal& d);

// The deals of a slot: the one signed for this season, or nullptr.
const SponsorDeal* activeSponsor(const CareerSave& c, const std::string& slot);
bool dealActive(const CareerSave& c, const SponsorDeal& d);  // signed and in force this season
int seasonsLeft(const CareerSave& c, const SponsorDeal& d);   // this season included
// The money of the deals in force this season (the club's currency).
double sponsorIncomeSeason(const CareerSave& c);

// New offers for a slot (three brands with different terms).
std::vector<SponsorDeal> sponsorOffers(const Database& db, const CareerSave& c, const std::string& slot, int count = 3);
// A career with no sponsors yet (a new one, or an older save): the shirt's
// current sponsor and offers for the empty slots.
void ensureSponsors(const Database& db, CareerSave& c);
// Signs an offer (the deal of the slot must have ended). "" or why not.
std::string signSponsor(const Database& db, CareerSave& c, const std::string& offerId);
// Turns an offer down.
void declineSponsor(CareerSave& c, const std::string& offerId);

// A day: the monthly payments, the targets met or missed, the offers that expire.
void sponsorDay(const Database& db, CareerSave& c);
// The season's end: the rest of the money, the targets, the deals that end.
// Returns the lines for the season review.
std::vector<std::string> sponsorSeasonEnd(const Database& db, CareerSave& c);
// The new season (after its competitions exist): the money of the deals
// that continue (cut when a target was missed) and offers for the empty slots.
void sponsorSeasonStart(const Database& db, CareerSave& c);

}  // namespace rsf::career
