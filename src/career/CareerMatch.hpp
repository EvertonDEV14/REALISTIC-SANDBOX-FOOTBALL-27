#pragma once
#include <memory>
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

}  // namespace rsf::career
