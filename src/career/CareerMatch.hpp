#pragma once
#include <memory>
#include <optional>
#include <string>

#include "career/Career.hpp"
#include "career/Season.hpp"
#include "quickmatch/MatchSetup.hpp"

namespace rsf {
class Database;
struct Settings;
}  // namespace rsf

namespace rsf::career {

// The career's match of today played in 3D: the clubs, their kits, the
// stadium (a final's venue), the managed club's available players with
// their condition and the career's formation, the player on the managed
// side, the other side locked, and the competition's name and stage.
// Null (with `err`) when there is no match today or too few players.
std::shared_ptr<MatchSetup> matchSetupFor(const Database& db, const CareerSave& c, const Settings& prefs, std::string* err = nullptr);

// What the 3D match gave, for recordMyMatch: the score, every goal, the
// managed club's cards and who of the club played.
PlayedMatch playedFrom(const CareerSave& c, const MatchOutcome& o);

// The title today's 3D match decides (official Etapa 3, item 5.3): the
// result recorded on a copy of the career (with the rest of the day, as
// recordMyMatch plays it), and its competition then finished with one of
// the two clubs as the champion. The career itself is not changed.
std::optional<TitleDecision> titleDecidedBy(const Database& db, const CareerSave& c, const MatchOutcome& o);

// A player's name in the career (its transfers and created players included).
std::string careerPlayerName(const Database& db, const CareerSave& c, const std::string& playerId);

}  // namespace rsf::career
