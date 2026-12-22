#include "quickmatch/MatchSetup.hpp"

#include <algorithm>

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

const std::vector<Player>& squadOf(const Database& db, const TeamSelection& t) {
  return t.squad.empty() ? db.squad(t.clubId) : t.squad;
}

std::string competitionLabel(const Database& db, const MatchSetup& m) {
  if (!m.context.competitionName.empty()) return m.context.competitionName;
  const Club* h = db.club(m.home.clubId);
  const Club* a = db.club(m.away.clubId);
  if (h && a && !h->leagueId.empty() && h->leagueId == a->leagueId) {
    if (const League* l = db.league(h->leagueId)) return l->name + " " + l->season;
  }
  return "Amistoso";
}

std::string competitionId(const Database& db, const MatchSetup& m) {
  if (!m.context.competitionId.empty()) return m.context.competitionId;
  const Club* h = db.club(m.home.clubId);
  const Club* a = db.club(m.away.clubId);
  if (h && a && !h->leagueId.empty() && h->leagueId == a->leagueId && db.league(h->leagueId)) return h->leagueId;
  return kFriendlyCompetitionId;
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

const Kit& keeperKitOr(const Club& c, const std::string& kitId) {
  if (const Kit* k = c.kitById(kitId); k && k->type == KitType::Goalkeeper) return *k;
  if (const Kit* k = c.goalkeeperKit()) return *k;
  static const Kit fallback = [] {
    Kit k;
    k.id = "gk";
    k.name = "Goleiro";
    k.type = KitType::Goalkeeper;
    k.primary = k.shorts = k.socks = Rgb{40, 40, 44};
    k.secondary = k.tertiary = Rgb{255, 255, 255};
    return k;
  }();
  return fallback;
}

std::string chooseKeeperKit(const Club& c, const Kit& ownKit, const Kit& opponentKit, const Kit* opponentKeeper) {
  auto kits = c.goalkeeperKits();
  if (kits.empty()) return {};
  const Kit* best = kits.front();
  float bestScore = -1.0f;
  for (const Kit* k : kits) {
    bool clash = keeperKitClash(*k, ownKit) || keeperKitClash(*k, opponentKit) ||
                 (opponentKeeper && keeperKitClash(*k, *opponentKeeper));
    if (!clash) return k->id;
    float score = std::min(kitContrast(*k, ownKit), kitContrast(*k, opponentKit));
    if (opponentKeeper) score = std::min(score, kitContrast(*k, *opponentKeeper));
    if (score > bestScore) {
      bestScore = score;
      best = k;
    }
  }
  return best->id;
}

void refreshKeeperKits(const Database& db, MatchSetup& m) {
  const Club* h = db.club(m.home.clubId);
  const Club* a = db.club(m.away.clubId);
  if (!h || !a) return;
  const Kit& hk = kitOrHome(*h, m.home.kitId);
  const Kit& ak = kitOrHome(*a, m.away.kitId);
  // the kits each keeper may wear: the one the player picked, else all of the club's (primary first)
  auto options = [](const Club& c, TeamSelection& t) {
    const Kit* k = c.kitById(t.keeperKitId);
    if (t.keeperKitChosen && k && k->type == KitType::Goalkeeper) return std::vector<const Kit*>{k};
    t.keeperKitChosen = false;
    auto all = c.goalkeeperKits();
    if (all.empty()) all.push_back(&keeperKitOr(c, ""));
    return all;
  };
  auto ho = options(*h, m.home), ao = options(*a, m.away);
  // Both keepers are chosen together: the first pair (home primary kept when
  // possible) where neither keeper looks like the outfield players nor like
  // the other keeper. Failing that, keepers dressed alike are accepted (Law 4
  // lets the match go ahead when neither has another shirt) as long as each
  // stands out from the outfield players; failing that, the most distinct pair.
  const Kit *bestH = ho.front(), *bestA = ao.front();
  const Kit *alikeH = nullptr, *alikeA = nullptr;
  float bestScore = -1.0f;
  for (const Kit* x : ho) {
    for (const Kit* y : ao) {
      bool outfield = keeperKitClash(*x, hk) || keeperKitClash(*x, ak) || keeperKitClash(*y, hk) || keeperKitClash(*y, ak);
      if (!outfield && !keeperKitClash(*y, *x)) {
        m.home.keeperKitId = x->id;
        m.away.keeperKitId = y->id;
        return;
      }
      if (!outfield && !alikeH) {
        alikeH = x;
        alikeA = y;
      }
      float score = std::min({kitContrast(*x, hk), kitContrast(*x, ak), kitContrast(*y, hk), kitContrast(*y, ak), kitContrast(*x, *y)});
      if (score > bestScore) {
        bestScore = score;
        bestH = x;
        bestA = y;
      }
    }
  }
  if (alikeH) {
    bestH = alikeH;
    bestA = alikeA;
  }
  m.home.keeperKitId = bestH->id;
  m.away.keeperKitId = bestA->id;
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
    m.home.keeperKitChosen = false;
    m.home.lineup = autoLineup(squadOf(db, m.home), formationById("4-3-3"));
    m.stadiumId = h->stadiumId;
  }
  if (m.preparedAway != a->id || m.preparedHome != h->id) {
    m.away.kitId = chooseAwayKit(*a, kitOrHome(*h, m.home.kitId));
    m.away.keeperKitChosen = false;
    if (m.preparedAway != a->id) m.away.lineup = autoLineup(squadOf(db, m.away), formationById("4-3-3"));
  }
  refreshKeeperKits(db, m);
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
