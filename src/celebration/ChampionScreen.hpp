#pragma once
// The champion's screen (official Etapa 3, item 5.4): "CAMPEÃO DO [NOME DA
// COMPETIÇÃO]" and the club's name, its crest and the competition's 3D
// trophy turning in the light, confetti in the club's colours and moving
// spotlights: nothing on it is a static picture. Shown after the title
// ceremony of a final played in 3D, and when a tournament or a competition
// of the career gets its champion otherwise.
#include <memory>
#include <string>
#include <vector>

#include "app/Screen.hpp"
#include "celebration/ChampionInfo.hpp"

namespace rsf {

// "CAMPEÃO DA COPA NACIONAL", "CAMPEÃO DO CAMPEONATO BRASILEIRO SÉRIE A":
// the article agrees with the competition's name (DO when unknown).
std::string championHeadline(const std::string& competitionName);

std::unique_ptr<Screen> makeChampionScreen(ChampionInfo info);

}  // namespace rsf
