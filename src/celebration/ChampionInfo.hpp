#pragma once
// What the title ceremony and the champion's screen show (official Etapa 3,
// item 5): the competition, its champion, its trophy and the campaign, and
// the title a match decides. Pure data and logic (nothing drawn): the match
// setup carries it from the career and the tournament to the match screen.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/Color.hpp"

namespace rsf {

class Database;
namespace comp {
struct Competition;
struct Fixture;
}  // namespace comp

struct ChampionInfo {
  std::string competitionName;  // as the competition is called
  std::string clubId;
  int trophy = 0;                    // the trophy model (0..2)
  Rgb primary{40, 60, 160}, secondary{255, 255, 255};  // the competition's colours (the trophy's ribbons)
  std::vector<std::string> lines;    // the campaign ("Final: ...", "Artilheiro: ...")
};

// A player's name from his id ("" when unknown): each mode knows its own
// players (the career's transfers, the tournament's database).
using PlayerNameFn = std::function<std::string(const std::string&)>;

// The champion of a finished competition and its campaign: the final's
// score (with the aggregate of a two-legged one) or the league's points, the
// runner-up and the top scorer.
ChampionInfo championInfoOf(const Database& db, const comp::Competition& c, const PlayerNameFn& playerName);

// The title a match decides (item 5.3): the side that lifts the trophy in
// the ceremony after the final whistle, and the champion's screen after it.
struct TitleDecision {
  int side = 0;  // the champion in the match: 0 home, 1 away
  ChampionInfo info;
  // How it was decided when not in the 3D match, which has no extra time
  // and no shoot-out: "Prorrogação e pênaltis simulados: ..." ("": in it).
  std::string decidedBy;
};

// The title fixture `fixtureId` of `c` gave, `c` holding its result (and
// whatever was played with it): the competition is finished and its
// champion played that match. `simulatedDecider`: its extra time and
// shoot-out were simulated (a 3D match), which `decidedBy` then says.
std::optional<TitleDecision> titleDecidedIn(const Database& db, const comp::Competition& c, int fixtureId, bool simulatedDecider,
                                            const PlayerNameFn& playerName);

// "2 x 1", "1 x 1  (pên. 4 x 3)", "2 x 2  (prorr.)"
std::string fixtureScoreText(const comp::Fixture& f);

}  // namespace rsf
