#include "career/CareerMatch.hpp"

#include "career/World.hpp"
#include "competitions/Competition.hpp"
#include "core/Random.hpp"
#include "leagues/Database.hpp"
#include "storage/Settings.hpp"
#include "teams/Formation.hpp"

namespace rsf::career {

std::shared_ptr<MatchSetup> matchSetupFor(const Database& db, const CareerSave& c, const Settings& prefs, std::string* err) {
  auto fail = [&](const std::string& e) -> std::shared_ptr<MatchSetup> {
    if (err) *err = e;
    return nullptr;
  };
  const auto ref = matchToday(c);
  if (!ref) return fail("Não há partida do clube hoje.");
  const comp::Competition* k = competitionOf(c, *ref);
  const comp::Fixture* f = fixtureOf(c, *ref);
  if (!k || !f || !db.club(f->home) || !db.club(f->away)) return fail("Os clubes desta partida não estão mais nos dados do jogo.");
  auto m = std::make_shared<MatchSetup>();
  m->collection = k->id;
  m->home.clubId = f->home;
  m->away.clubId = f->away;
  const bool home = f->home == c.clubId;
  TeamSelection& mine = home ? m->home : m->away;
  for (const Player& p : c.squad)
    if (unavailableReason(c, p, k->id).empty()) {
      mine.squad.push_back(p);
      const SquadStatus* st = findStatus(c, p.id);
      mine.condition[p.id] = (st ? st->fitness : 100) / 100.0f;
    }
  if (mine.squad.size() < 11) return fail("Jogadores insuficientes para a partida (lesões e suspensões).");
  // the opponent's squad in this career (its transfers)
  TeamSelection& theirs = home ? m->away : m->home;
  theirs.squad = clubSquad(db, c, theirs.clubId);
  if (theirs.squad.size() < 11) theirs.squad.clear();  // never: the database's squad then
  m->humanSide = home ? 0 : 1;
  prepareMatchDefaults(db, *m, prefs);
  // the career's formation; the venue of a final
  mine.lineup = autoLineup(mine.squad, formationById(c.formationId));
  if (!f->venue.empty() && db.stadium(f->venue)) m->stadiumId = f->venue;
  // midweek at night; weekends in the afternoon or the evening; the weather
  // of the day (the same each time this match is opened)
  Rng rng(hashString(c.id) ^ static_cast<uint64_t>(f->date.toDays()));
  m->timeOfDay = f->date.weekday() >= 5 ? (rng.uniform() < 0.5 ? "afternoon" : "evening") : "night";
  const double w = rng.uniform();
  m->weather = w < 0.18 ? "rain" : w < 0.45 ? "cloudy" : "clear";
  m->context.competitionId = k->id;
  m->context.competitionName = k->name;
  m->context.stageLabel = matchLabel(*k, *f);
  m->context.lockedSide = home ? 1 : 0;
  m->context.hubScreen = "career-hub";
  // a final: its walk-out and, in the match that decides it, the trophy
  FinalShow& fs = m->context.finalShow;
  fs.on = comp::isFinal(*k, *f);
  fs.trophyOnShow = comp::decidesFinal(*k, *f);
  fs.titleAtStake = comp::mayDecideTitle(*k, *f);
  fs.trophy = k->trophy;
  fs.primary = k->primary;
  fs.secondary = k->secondary;
  if (fs.on) m->timeOfDay = "night";
  return m;
}

PlayedMatch playedFrom(const CareerSave& c, const MatchOutcome& o) {
  PlayedMatch pm;
  const auto ref = matchToday(c);
  const comp::Fixture* f = ref ? fixtureOf(c, *ref) : nullptr;
  const bool home = !f || f->home == c.clubId;
  pm.hg = o.homeGoals;
  pm.ag = o.awayGoals;
  for (const MatchOutcome::Goal& g : o.goals) pm.goals.push_back({g.minute, g.home, g.playerId, g.ownGoal, g.penalty});
  for (const MatchOutcome::Card& cd : o.cards)
    if (cd.home == home && !cd.playerId.empty()) pm.cards.push_back({cd.playerId, cd.kind});
  pm.played = o.played[home ? 0 : 1];
  pm.abandoned = o.abandoned;
  pm.minute = o.minute;
  return pm;
}

std::string careerPlayerName(const Database& db, const CareerSave& c, const std::string& playerId) {
  const Player* p = findPlayer(db, c, playerId);
  return p ? p->name : std::string();
}

std::optional<TitleDecision> titleDecidedBy(const Database& db, const CareerSave& c, const MatchOutcome& o) {
  if (o.abandoned) return std::nullopt;  // left: the rest is simulated when the hub records it
  const auto ref = matchToday(c);
  if (!ref) return std::nullopt;
  const comp::Competition* before = competitionOf(c, *ref);
  if (!before || before->finished) return std::nullopt;
  CareerSave copy = c;
  const auto rep = recordMyMatch(db, copy, playedFrom(copy, o));
  if (!rep) return std::nullopt;
  const comp::Competition* k = competitionOf(copy, rep->ref);
  if (!k) return std::nullopt;
  return titleDecidedIn(db, *k, rep->ref.fixture, rep->simulatedDecider,
                        [&db, &copy](const std::string& id) { return careerPlayerName(db, copy, id); });
}

}  // namespace rsf::career
