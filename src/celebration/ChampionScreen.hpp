#pragma once
// The champion's screen (official Etapa 3, item 5.4): "CAMPEÃO DO [NOME DA
// COMPETIÇÃO]" and the club's name, its crest and the competition's 3D
// trophy turning in the light, confetti in the club's colours and moving
// spotlights: nothing on it is a static picture. Shown when a tournament
// (and, later, a career competition) gets its champion.
#include <memory>
#include <string>
#include <vector>

#include "app/Screen.hpp"
#include "core/Color.hpp"

namespace rsf {

struct ChampionInfo {
  std::string competitionName;  // as the competition is called
  std::string clubId;
  int trophy = 0;                    // the trophy model (0..2)
  Rgb primary{40, 60, 160}, secondary{255, 255, 255};  // the competition's colours (the trophy's ribbons)
  std::vector<std::string> lines;    // the campaign ("Final: ...", "Artilheiro: ...")
};

// "CAMPEÃO DA COPA NACIONAL", "CAMPEÃO DO CAMPEONATO BRASILEIRO SÉRIE A":
// the article agrees with the competition's name (DO when unknown).
std::string championHeadline(const std::string& competitionName);

std::unique_ptr<Screen> makeChampionScreen(ChampionInfo info);

}  // namespace rsf
