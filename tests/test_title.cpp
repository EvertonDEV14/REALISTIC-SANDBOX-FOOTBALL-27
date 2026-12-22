// The title decided in a match played in 3D (official Etapa 3, item 5): the
// match knows it is a final (the walk-out and the trophy), it goes back to
// the screen that started it, and at the final whistle the title it decides
// is worked out on a copy of the mode's save, the same as the one the mode
// records afterwards (the career and the tournament).
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "TestFramework.hpp"
#include "career/CareerMatch.hpp"
#include "career/Season.hpp"
#include "celebration/ChampionInfo.hpp"
#include "competitions/Competition.hpp"
#include "leagues/Database.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "storage/Settings.hpp"
#include "tournament/Tournament.hpp"

using namespace rsf;

namespace {

struct TitleWorld {
  AppPaths paths;
  Database db;
  explicit TitleWorld(const char* name) {
    paths.root = rsftest::root();
    paths.saves = rsftest::tempDir(name);
    std::string err;
    loaded = db.loadAll(paths, &err);
  }
  ~TitleWorld() { std::filesystem::remove_all(paths.saves); }
  bool loaded = false;
};

const tournament::Preset* presetOf(const std::vector<tournament::Preset>& list, const std::string& key) {
  for (const auto& p : list)
    if (p.key == key) return &p;
  return nullptr;
}

// A result for a fixture: `hg` x `ag`, the goals scored by the first player
// of each squad.
MatchOutcome outcomeFor(const Database& db, const comp::Fixture& f, int hg, int ag) {
  MatchOutcome o;
  o.homeGoals = hg;
  o.awayGoals = ag;
  for (int i = 0; i < hg; ++i) o.goals.push_back({10 + 20 * i, true, db.squad(f.home).front().id, false, false});
  for (int i = 0; i < ag; ++i) o.goals.push_back({15 + 20 * i, false, db.squad(f.away).front().id, false, false});
  return o;
}

// A knockout tournament simulated up to its final (the one match left).
bool toTheFinal(const Database& db, TournamentSave& t, int& finalId) {
  for (int guard = 0; guard < 50 && !t.comp.finished; ++guard) {
    const std::vector<int> round = tournament::roundFixtures(t);
    if (round.empty()) return false;
    const comp::Fixture* f = t.comp.fixture(round.front());
    if (round.size() == 1 && f && comp::decidesFinal(t.comp, *f)) {
      finalId = f->id;
      return true;
    }
    tournament::simulateRound(db, t, true);
  }
  return false;
}

}  // namespace

TEST_CASE("título: a final do torneio em 3D — hub de volta, apresentação da final e o campeão decidido") {
  TitleWorld w("title_tn_final");
  REQUIRE(w.loaded);
  const auto list = tournament::presets(w.db);
  const tournament::Preset* eng = presetOf(list, "copa-nacional:ENG");
  REQUIRE(eng != nullptr);
  TournamentSave t;
  t.comp = eng->comp;
  std::string err;
  REQUIRE(tournament::create(w.db, t, &err));

  // a first-round match: not a final, no title
  {
    const std::vector<int> round = tournament::roundFixtures(t);
    REQUIRE(!round.empty());
    const comp::Fixture* f = t.comp.fixture(round.front());
    REQUIRE(f != nullptr);
    Settings prefs;
    auto m = tournament::matchSetup(w.db, t, f->id, prefs, true, &err);
    REQUIRE(m != nullptr);
    CHECK_EQ(m->context.hubScreen, std::string("tournament-hub"));
    CHECK(!m->context.finalShow.on);
    CHECK(!tournament::titleDecidedBy(w.db, t, f->id, outcomeFor(w.db, *f, 2, 0)).has_value());
  }

  int finalId = -1;
  REQUIRE(toTheFinal(w.db, t, finalId));
  const comp::Fixture* f = t.comp.fixture(finalId);
  REQUIRE(f != nullptr);
  CHECK(comp::isFinal(t.comp, *f));

  // the final's setup: the walk-out of a final with the competition's trophy
  Settings prefs;
  auto m = tournament::matchSetup(w.db, t, finalId, prefs, true, &err);
  REQUIRE(m != nullptr);
  CHECK_EQ(m->context.hubScreen, std::string("tournament-hub"));
  CHECK(m->context.finalShow.on);
  CHECK(m->context.finalShow.trophyOnShow);
  CHECK_EQ(m->context.finalShow.trophy, t.comp.trophy);
  CHECK(m->context.finalShow.primary == t.comp.primary);
  CHECK_EQ(m->timeOfDay, std::string("night"));

  // left before the end: no ceremony (the rest is simulated by the hub)
  MatchOutcome left = outcomeFor(w.db, *f, 1, 0);
  left.abandoned = true;
  left.minute = 50;
  CHECK(!tournament::titleDecidedBy(w.db, t, finalId, left).has_value());

  // won by the away side: the title is theirs, worked out on a copy
  const MatchOutcome o = outcomeFor(w.db, *f, 0, 2);
  const auto d = tournament::titleDecidedBy(w.db, t, finalId, o);
  REQUIRE(d.has_value());
  CHECK_EQ(d->side, 1);
  CHECK_EQ(d->info.clubId, f->away);
  CHECK_EQ(d->info.competitionName, t.comp.name);
  CHECK_EQ(d->info.trophy, t.comp.trophy);
  CHECK(d->decidedBy.empty());
  REQUIRE(!d->info.lines.empty());
  CHECK(d->info.lines.front().rfind("Final: ", 0) == 0);
  // the tournament itself did not change
  CHECK(!t.comp.finished);
  CHECK(!t.comp.fixture(finalId)->played);

  // the hub records it: the same champion
  TournamentSave real = t;
  std::vector<std::string> notes;
  REQUIRE(tournament::recordPlayed(w.db, real, finalId, o, &notes, &err));
  CHECK_EQ(tournament::completeTitleRound(w.db, real), 0);
  CHECK(real.comp.finished);
  CHECK_EQ(real.comp.champion, d->info.clubId);
  const ChampionInfo info = championInfoOf(w.db, real.comp, [&](const std::string& id) { return tournament::playerName(w.db, id); });
  CHECK_EQ(info.clubId, d->info.clubId);
  CHECK(info.lines == d->info.lines);

  // a draw: the extra time and the shoot-out are simulated, and said so
  const MatchOutcome level = outcomeFor(w.db, *f, 1, 1);
  const auto dl = tournament::titleDecidedBy(w.db, t, finalId, level);
  REQUIRE(dl.has_value());
  CHECK(!dl->decidedBy.empty());
  CHECK(dl->decidedBy.find("simulad") != std::string::npos);
  TournamentSave real2 = t;
  REQUIRE(tournament::recordPlayed(w.db, real2, finalId, level, &notes, &err));
  CHECK_EQ(real2.comp.champion, dl->info.clubId);
  CHECK_EQ(dl->side, real2.comp.champion == f->home ? 0 : 1);
}

TEST_CASE("título: última rodada de uma liga no torneio — as outras partidas do computador decidem com ela") {
  TitleWorld w("title_tn_league");
  REQUIRE(w.loaded);
  const auto list = tournament::presets(w.db);
  const tournament::Preset* p = nullptr;
  for (const auto& q : list)
    if (q.key.rfind("liga:", 0) == 0 && q.comp.clubs.size() >= 10 && q.comp.clubs.size() <= 20) {
      p = &q;
      break;
    }
  REQUIRE(p != nullptr);
  TournamentSave t;
  t.comp = p->comp;
  t.comp.rules.legs = 1;  // (shorter)
  const std::string mine = t.comp.clubs.front();  // the strongest
  t.humanClubs = {mine};
  std::string err;
  REQUIRE(tournament::create(w.db, t, &err));
  // every round but the last, the player's matches simulated too
  for (int guard = 0; guard < 100; ++guard) {
    const std::vector<int> round = tournament::roundFixtures(t);
    REQUIRE(!round.empty());
    // the last round: no later fixture unplayed
    int later = 0;
    for (const comp::Fixture& f : t.comp.fixtures)
      if (!f.played && t.comp.fixture(round.front())->date < f.date) ++later;
    if (later == 0) break;
    tournament::simulateRound(w.db, t, true);
  }
  const std::vector<int> round = tournament::roundFixtures(t);
  REQUIRE(round.size() >= 2);
  const comp::Fixture* f = t.comp.fixture(round.front());
  REQUIRE(f != nullptr);
  REQUIRE(tournament::humanPlays(t, *f));
  CHECK(!comp::isFinal(t.comp, *f));
  // the player's match played first: the others of the round decide with it
  const MatchOutcome o = outcomeFor(w.db, *f, f->home == mine ? 4 : 0, f->home == mine ? 0 : 4);
  const auto d = tournament::titleDecidedBy(w.db, t, f->id, o);
  TournamentSave real = t;
  std::vector<std::string> notes;
  REQUIRE(tournament::recordPlayed(w.db, real, f->id, o, &notes, &err));
  CHECK(!real.comp.finished);  // the others not played yet
  const int n = tournament::completeTitleRound(w.db, real);
  CHECK_EQ(n, static_cast<int>(round.size()) - 1);
  REQUIRE(real.comp.finished);
  // the copy saw the same table: a title exactly when the champion played
  const bool inMatch = f->involves(real.comp.champion);
  CHECK_EQ(d.has_value(), inMatch);
  if (d) {
    CHECK_EQ(d->info.clubId, real.comp.champion);
    CHECK_EQ(d->side, real.comp.champion == f->home ? 0 : 1);
    REQUIRE(!d->info.lines.empty());
    CHECK(d->info.lines.front().find("pontos") != std::string::npos);
  }
}

TEST_CASE("título: na carreira, a final da copa e a última rodada da liga decididas em 3D") {
  TitleWorld w("title_career");
  REQUIRE(w.loaded);
  // the strongest club of the first league: it wins all its matches 3 x 0
  REQUIRE(!w.db.leagues().empty());
  const auto table = leagueStrengthTable(w.db, w.db.leagues().front().id);
  REQUIRE(!table.empty());
  NewCareerOptions opt;
  opt.clubId = table.front().clubId;
  opt.managerName = "Treinador Teste";
  CareerSave c;
  std::string err;
  REQUIRE(createCareer(w.db, opt, c, &err));
  // each kind of competition its own trophy (item 5.2): the league's, the
  // national cup's, the international cup's
  std::map<std::string, std::set<int>> trophies;
  for (const comp::Competition& k : c.competitions) trophies[k.kind].insert(k.trophy);
  REQUIRE(trophies.count("league") == 1);
  REQUIRE(trophies.count("cup") == 1);
  CHECK(trophies["league"] == std::set<int>{0});
  CHECK(trophies["cup"] == std::set<int>{1});
  if (trophies.count("international")) CHECK(trophies["international"] == std::set<int>{2});

  int titles = 0, finals = 0, asked = 0, mismatches = 0;
  Settings prefs;
  for (int guard = 0; guard < 400; ++guard) {
    const career::AdvanceReport r = career::advance(w.db, c);
    if (r.stop == career::StopReason::SeasonOver) break;
    if (r.stop != career::StopReason::MatchDay) break;
    const auto ref = career::matchToday(c);
    REQUIRE(ref.has_value());
    const comp::Competition* k = career::competitionOf(c, *ref);
    const comp::Fixture* f = career::fixtureOf(c, *ref);
    REQUIRE(k != nullptr);
    REQUIRE(f != nullptr);
    const bool home = f->home == c.clubId;
    MatchOutcome o;
    o.homeGoals = home ? 3 : 0;
    o.awayGoals = home ? 0 : 3;
    const std::string scorer = c.squad.front().id;
    for (int i = 0; i < 3; ++i) o.goals.push_back({20 + 20 * i, home, scorer, false, false});
    // the match setup of a final
    auto m = career::matchSetupFor(w.db, c, prefs, &err);
    REQUIRE(m != nullptr);
    CHECK_EQ(m->context.hubScreen, std::string("career-hub"));
    CHECK_EQ(m->context.finalShow.on, comp::isFinal(*k, *f));
    if (m->context.finalShow.on) {
      ++finals;
      CHECK_EQ(m->context.finalShow.trophy, k->trophy);
    }
    // the last round of a league, or a match of a knockout's last stage:
    // the title on a copy, then the same match recorded for real
    const bool lastLeagueRound = k->stages.size() == 1 && k->stages[0].kind == comp::StageKind::League &&
                                 f->round >= static_cast<int>(k->stages[0].dates.size());
    std::optional<TitleDecision> d;
    if (lastLeagueRound || comp::isFinal(*k, *f)) {
      ++asked;
      const std::string compId = k->id;
      const int fixtureId = f->id;
      d = career::titleDecidedBy(w.db, c, o);
      // the career did not change
      REQUIRE(career::matchToday(c).has_value());
      CHECK(!career::fixtureOf(c, *career::matchToday(c))->played);
      auto rep = career::recordMyMatch(w.db, c, career::playedFrom(c, o), &err);
      REQUIRE(rep.has_value());
      const comp::Competition* after = career::competitionOf(c, rep->ref);
      REQUIRE(after != nullptr);
      CHECK_EQ(after->id, compId);
      const bool decided = after->finished && after->fixture(fixtureId)->involves(after->champion);
      if (decided != d.has_value()) ++mismatches;
      if (d) {
        ++titles;
        CHECK_EQ(d->info.clubId, after->champion);
        CHECK_EQ(d->side, after->champion == after->fixture(fixtureId)->home ? 0 : 1);
        CHECK_EQ(d->info.competitionName, after->name);
        CHECK_EQ(d->info.trophy, after->trophy);
      }
    } else {
      REQUIRE(career::recordMyMatch(w.db, c, career::playedFrom(c, o), &err).has_value());
    }
  }
  std::printf("    %d jogos perguntados, %d finais, %d títulos decididos em 3D\n", asked, finals, titles);
  CHECK_EQ(mismatches, 0);
  CHECK(asked >= 1);
  // winning everything, the club takes at least the league in its last round
  CHECK(titles >= 1);
}
