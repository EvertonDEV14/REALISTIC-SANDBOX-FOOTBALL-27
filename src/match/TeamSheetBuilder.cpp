#include "match/TeamSheetBuilder.hpp"

#include "quickmatch/MatchSetup.hpp"

namespace rsf::match {

TeamSheet makeTeamSheet(const Database& db, const Club& club, const std::string& kitId, const Lineup& lineupIn,
                        const std::string& keeperKitId, const std::vector<Player>* squadOverride,
                        const std::map<std::string, float>* condition) {
  TeamSheet s;
  s.clubId = club.id;
  s.name = club.name;
  s.shortName = club.shortName.empty() ? club.name.substr(0, 3) : club.shortName;
  s.primary = club.primary;
  s.secondary = club.secondary;
  s.kit = kitOrHome(club, kitId);
  if (!club.goalkeeperKits().empty()) {
    s.keeperKit = keeperKitOr(club, keeperKitId);
  } else {
    s.keeperKit = s.kit;
    s.keeperKit.type = KitType::Goalkeeper;
    s.keeperKit.primary = Rgb{40, 40, 44};
  }
  const auto& squad = squadOverride && !squadOverride->empty() ? *squadOverride : db.squad(club.id);
  if (condition) s.condition = *condition;
  Lineup lineup = lineupIn;
  bool valid = !squad.empty();
  for (int idx : lineup.starters) valid = valid && idx >= 0 && idx < static_cast<int>(squad.size());
  if (!valid) lineup = autoLineup(squad, formationById(lineup.formationId), 9);
  s.formationId = lineup.formationId;
  if (lineup.shape.size() == 11) s.shape = lineup.shape;
  for (int idx : lineup.starters) {
    if (idx >= 0 && idx < static_cast<int>(squad.size())) s.starters.push_back(squad[idx]);
  }
  for (int idx : lineup.bench) {
    if (idx >= 0 && idx < static_cast<int>(squad.size())) s.bench.push_back(squad[idx]);
  }
  for (auto& p : s.starters) p.clubId = club.id;
  for (auto& p : s.bench) p.clubId = club.id;
  return s;
}

}  // namespace rsf::match
