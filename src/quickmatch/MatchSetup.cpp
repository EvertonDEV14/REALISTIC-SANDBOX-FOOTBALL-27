#include "quickmatch/MatchSetup.hpp"

namespace rsf {

std::vector<std::string> clubCollections(const Database& db) {
  std::vector<std::string> out;
  for (const auto& l : db.leagues()) out.push_back(l.id);
  if (!db.customClubs().empty()) out.push_back(kCustomCollection);
  return out;
}

std::vector<const Club*> clubsInCollection(const Database& db, const std::string& collection) {
  if (collection == kCustomCollection) return db.customClubs();
  return db.clubsInLeague(collection);
}

std::string collectionLabel(const Database& db, const std::string& collection) {
  if (collection == kCustomCollection) return "Clubes criados";
  const League* l = db.league(collection);
  return l ? l->name : collection;
}

std::string competitionLabel(const Database& db, const MatchSetup& m) {
  const Club* h = db.club(m.home.clubId);
  const Club* a = db.club(m.away.clubId);
  if (h && a && !h->leagueId.empty() && h->leagueId == a->leagueId) {
    if (const League* l = db.league(h->leagueId)) return l->name + " " + l->season;
  }
  return "Amistoso";
}

std::vector<const Kit*> selectableKits(const Club& c) {
  auto kits = c.outfieldKits();
  if (kits.empty()) kits.push_back(&c.homeKit());
  return kits;
}

const Kit& kitOrHome(const Club& c, const std::string& kitId) {
  if (const Kit* k = c.kitById(kitId)) return *k;
  return c.homeKit();
}

std::string chooseAwayKit(const Club& away, const Kit& homeKit) {
  for (const Kit* k : selectableKits(away))
    if (!kitsClash(*k, homeKit)) return k->id;
  return away.homeKit().id;
}

void prepareMatchDefaults(const Database& db, MatchSetup& m, const Settings& prefs) {
  const Club* h = db.club(m.home.clubId);
  const Club* a = db.club(m.away.clubId);
  if (!h || !a) return;
  if (m.preparedHome != h->id) {
    m.home.kitId = h->homeKit().id;
    m.home.lineup = autoLineup(db.squad(h->id), formationById("4-3-3"));
    m.stadiumId = h->stadiumId;
  }
  if (m.preparedAway != a->id || m.preparedHome != h->id) {
    m.away.kitId = chooseAwayKit(*a, kitOrHome(*h, m.home.kitId));
    if (m.preparedAway != a->id) m.away.lineup = autoLineup(db.squad(a->id), formationById("4-3-3"));
  }
  if (m.preparedHome.empty() && m.preparedAway.empty()) {
    m.halfLengthMinutes = prefs.halfLengthMinutes;
    m.difficulty = prefs.difficulty;
    m.weather = prefs.weather;
    m.timeOfDay = prefs.timeOfDay;
  }
  m.preparedHome = h->id;
  m.preparedAway = a->id;
}

}  // namespace rsf
