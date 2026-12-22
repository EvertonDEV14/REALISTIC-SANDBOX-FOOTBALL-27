// The playable season of the career (official Etapa 3, item 2.1): the
// competitions, the calendar without clashes, the days going by with the
// other matches simulated, the club's matches (simulated or played in 3D),
// the squad's condition, injuries and bans, a whole season to the end, the
// history, the next season and the saves (version 2 and the migration of
// version 1).
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "TestFramework.hpp"
#include "career/CareerMatch.hpp"
#include "career/CareerStore.hpp"
#include "career/Season.hpp"
#include "core/Version.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/MatchOutcome.hpp"
#include "storage/Settings.hpp"

using namespace rsf;

namespace {

struct World {
  AppPaths paths;
  Database db;
  explicit World(const char* name) {
    paths.root = rsftest::root();
    paths.saves = rsftest::tempDir(name);
    std::string err;
    loaded = db.loadAll(paths, &err);
  }
  ~World() { std::filesystem::remove_all(paths.saves); }
  bool loaded = false;
};

bool newCareer(const Database& db, const std::string& club, CareerSave& c) {
  NewCareerOptions opt;
  opt.clubId = club;
  opt.managerName = "Treinador Teste";
  std::string err;
  const bool ok = createCareer(db, opt, c, &err);
  if (!ok) std::printf("    %s\n", err.c_str());
  return ok;
}

// Plays the season to its end, simulating the club's matches. Returns the
// club's matches played.
int playSeason(const Database& db, CareerSave& c) {
  int mine = 0;
  for (int guard = 0; guard < 400; ++guard) {
    const career::AdvanceReport r = career::advance(db, c);
    if (r.stop == career::StopReason::SeasonOver) break;
    if (r.stop == career::StopReason::MatchDay) {
      if (!career::simulateMyMatch(db, c)) break;
      ++mine;
    } else if (r.stop == career::StopReason::Limit) {
      break;
    }
  }
  return mine;
}

std::string weakestOf(const Database& db, const std::string& leagueId) {
  const auto table = leagueStrengthTable(db, leagueId);
  return table.empty() ? std::string() : table.back().clubId;
}

}  // namespace

TEST_CASE("carreira: a temporada tem a liga, a Copa Nacional e a copa internacional, sem jogos colados no calendário") {
  World w("cs-setup");
  REQUIRE(w.loaded);
  const auto quotas = career::internationalQuotas(w.db);
  int total = 0;
  for (const auto& [lid, q] : quotas) total += q;
  CHECK_EQ(total, 16);
  CHECK_EQ(quotas.size(), static_cast<size_t>(3));
  for (const char* club : {"bra-flamengo", "eng-arsenal", "esp-real-madrid"}) {
    CareerSave c;
    REQUIRE(newCareer(w.db, club, c));
    REQUIRE(c.competitions.size() == static_cast<size_t>(3));
    const comp::Competition* lg = c.league();
    const comp::Competition* nat = c.competition(career::kNationalCupId);
    const comp::Competition* intl = c.competition(career::kInternationalCupId);
    REQUIRE(lg && nat && intl);
    CHECK_EQ(lg->fixtures.size(), static_cast<size_t>(380));
    CHECK_EQ(nat->clubs.size(), static_cast<size_t>(20));
    CHECK_EQ(intl->clubs.size(), static_cast<size_t>(16));
    CHECK_EQ(intl->stages.front().groups.size(), static_cast<size_t>(4));
    // the league plays on weekends, within the season
    for (const comp::Fixture& f : lg->fixtures) {
      CHECK(f.date.weekday() >= 5);
      CHECK(!(f.date < c.seasonStart) && !(c.seasonEnd < f.date));
    }
    // the cups midweek, every date of them planned in order
    for (const comp::Competition* k : {nat, intl}) {
      Date prev{1900, 1, 1};
      for (const comp::Stage& s : k->stages)
        for (const Date& d : s.dates) {
          CHECK(d.weekday() >= 1 && d.weekday() <= 3);
          CHECK(prev < d);
          prev = d;
        }
    }
    const auto clashes = career::calendarClashes(c, 2);
    for (size_t i = 0; i < clashes.size() && i < 5; ++i) std::printf("    conflito: %s\n", clashes[i].c_str());
    CHECK(clashes.empty());
    // the strongest clubs of every country in the international cup
    std::set<std::string> countries(intl->countries.begin(), intl->countries.end());
    CHECK_EQ(countries.size(), static_cast<size_t>(3));
    std::printf("  %s: liga %s a %s, Copa Nacional %zu datas, Copa Internacional %zu clubes (%s)\n", club,
                lg->fixtures.front().date.br().c_str(), lg->fixtures.back().date.br().c_str(), nat->stages.size(),
                intl->clubs.size(), comp::takesPart(*intl, club) ? "com o clube" : "sem o clube");
  }
}

TEST_CASE("carreira: avançar até o dia de jogo, simular a partida e as outras da rodada; o elenco cansa, descansa e pode se lesionar") {
  World w("cs-day");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "eng-arsenal", c));
  const auto first = career::nextMatch(c);
  REQUIRE(first.has_value());
  const Date matchDate = career::fixtureOf(c, *first)->date;
  CHECK(c.currentDate < matchDate);
  // nothing pending before the match day
  CHECK(!career::matchToday(c));
  CHECK(!career::simulateMyMatch(w.db, c));
  career::AdvanceReport r = career::advance(w.db, c);
  CHECK(r.stop == career::StopReason::MatchDay);
  CHECK(c.currentDate == matchDate);
  REQUIRE(career::matchToday(c).has_value());
  // the day does not move while the match is pending
  career::AdvanceReport again = career::advance(w.db, c);
  CHECK(again.stop == career::StopReason::MatchDay);
  CHECK_EQ(again.days, 0);
  CHECK(c.currentDate == matchDate);
  const auto rep = career::simulateMyMatch(w.db, c);
  REQUIRE(rep.has_value());
  const comp::Fixture* f = career::fixtureOf(c, rep->ref);
  REQUIRE(f && f->played);
  CHECK_EQ(static_cast<int>(f->goals.size()), f->hg + f->ag);
  // the rest of the round was played the same day
  int sameDay = 0;
  const comp::Competition* k = career::competitionOf(c, rep->ref);
  for (const comp::Fixture& g : k->fixtures)
    if (g.date == matchDate) {
      CHECK(g.played);
      ++sameDay;
    }
  CHECK(sameDay >= 2);
  CHECK(!rep->others.empty());
  int tired = 0;
  for (const SquadStatus& s : c.status)
    if (s.apps == 1) {
      CHECK(s.fitness < 100);
      ++tired;
    }
  CHECK(tired >= 14);
  // a week later they are rested
  for (int i = 0; i < 7 && !career::matchToday(c); ++i) career::advance(w.db, c, 1);
  int rested = 0;
  for (const SquadStatus& s : c.status) rested += s.fitness >= 95 || s.injuryDays > 0 ? 1 : 0;
  CHECK_EQ(rested, static_cast<int>(c.status.size()));
  std::printf("  estreia em %s: %d x %d; %d jogos no mesmo dia; %d jogadores em campo\n", matchDate.br().c_str(), f->hg, f->ag,
              sameDay, tired);
}

TEST_CASE("carreira: uma temporada inteira até o fim — campeões, histórico, objetivo e a temporada seguinte um ano depois") {
  World w("cs-season");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "bra-palmeiras", c));
  const std::string season = c.season;
  const Date start = c.seasonStart;
  const int mine = playSeason(w.db, c);
  REQUIRE(career::seasonOver(c));
  int expected = 0;
  for (const comp::Competition& k : c.competitions)
    for (const comp::Fixture& f : k.fixtures) expected += f.involves(c.clubId) ? 1 : 0;
  CHECK_EQ(mine, expected);
  for (const comp::Competition& k : c.competitions) {
    CHECK(k.finished);
    CHECK(!k.champion.empty());
    for (const comp::Fixture& f : k.fixtures) CHECK(f.played);
  }
  int injuries = 0, bans = 0, goals = 0;
  for (const SquadStatus& s : c.status) {
    CHECK(s.fitness >= 0 && s.fitness <= 100);
    CHECK(s.injuryDays >= 0);
    goals += s.goals;
    bans += s.yellowCards + s.redCards;
  }
  for (const InboxMessage& m : c.inbox) injuries += m.subject.rfind("Lesão:", 0) == 0 ? 1 : 0;
  CHECK(goals > 20);
  CHECK(bans > 10);
  CHECK(c.clubPosition() >= 1);
  const comp::Competition* lg = c.league();
  REQUIRE(lg);
  std::printf("  %d jogos do clube; %dº na liga (campeão %s); Copa Nacional: %s; %d gols do elenco; %d lesões; %d cartões\n", mine,
              c.clubPosition(), lg->champion.c_str(), comp::reachedLabel(*c.competition(career::kNationalCupId), c.clubId).c_str(),
              goals, injuries, bans);
  // the leading scorer: about a third of the club's goals, as in the leagues
  // of the data (25 to 35%), never nearly half of them
  int best = 0;
  for (const SquadStatus& s : c.status) best = std::max(best, s.goals);
  const double share = goals > 0 ? static_cast<double>(best) / goals : 0.0;
  std::printf("  artilheiro do clube: %d de %d gols (%.0f%%)\n", best, goals, 100.0 * share);
  // one season varies (injuries, who plays): a loose bound here, the
  // expectation is checked over thousands of matches below
  CHECK(share >= 0.12);
  CHECK(share <= 0.55);
  const std::string nationalChampion = c.competition(career::kNationalCupId)->champion;
  std::string err;
  REQUIRE(career::startNextSeason(w.db, c, &err));
  CHECK_EQ(c.season, career::nextSeasonLabel(season));
  CHECK_EQ(c.seasonNumber, 2);
  CHECK(c.seasonStart == career::addYears(start, 1));
  REQUIRE(c.history.size() == static_cast<size_t>(1));
  const SeasonRecord& h = c.history.front();
  CHECK_EQ(h.season, season);
  CHECK_EQ(h.played, mine);
  CHECK_EQ(h.won + h.drawn + h.lost, h.played);
  CHECK(h.competitions.size() >= 2);
  CHECK(h.otherLeagues.size() >= 2);  // the other leagues' champions
  CHECK_EQ(c.lastOrder.size(), static_cast<size_t>(3));
  CHECK_EQ(c.lastCupWinners["BRA"], nationalChampion);
  // the next international cup: the top of each final table (and the cup winner)
  const comp::Competition* intl = c.competition(career::kInternationalCupId);
  REQUIRE(intl);
  const auto& order = c.lastOrder[c.leagueId];
  CHECK(comp::takesPart(*intl, order[0]));
  CHECK(comp::takesPart(*intl, nationalChampion));
  CHECK(career::calendarClashes(c).empty());
  CHECK(career::nextMatch(c).has_value());
  CHECK(c.currentDate < career::fixtureOf(c, *career::nextMatch(c))->date);
  for (const SquadStatus& s : c.status) CHECK_EQ(s.apps, 0);
  // the history survives saving
  Json j = careerToJson(c);
  CareerSave back;
  REQUIRE(careerFromJson(j, back, &err));
  REQUIRE(back.history.size() == static_cast<size_t>(1));
  CHECK_EQ(back.history[0].played, h.played);
  CHECK(careerToJson(back) == j);
}

TEST_CASE("carreira: partida jogada em 3D — gols e cartões registrados, suspensão na competição certa, empate no mata-mata decidido") {
  World w("cs-3d");
  REQUIRE(w.loaded);
  CareerSave c;
  const std::string club = weakestOf(w.db, "eng-premier-league");
  REQUIRE(newCareer(w.db, club, c));
  // to the club's first national cup match (the weakest clubs play the first round)
  bool cupDay = false;
  for (int guard = 0; guard < 200 && !cupDay; ++guard) {
    const career::AdvanceReport r = career::advance(w.db, c);
    if (r.stop != career::StopReason::MatchDay) break;
    const auto m = career::matchToday(c);
    if (career::competitionOf(c, *m)->id == career::kNationalCupId) cupDay = true;
    else REQUIRE(career::simulateMyMatch(w.db, c));
  }
  REQUIRE(cupDay);
  const auto ref = *career::matchToday(c);
  const comp::Fixture before = *career::fixtureOf(c, ref);
  REQUIRE(comp::decider(*career::competitionOf(c, ref), before).needed);
  const bool home = before.home == club;
  career::PlayedMatch pm;
  pm.hg = 1;
  pm.ag = 1;
  const Player& scorer = c.squad.front();
  // the player sent off: one free to play in both competitions before the
  // match (the career's id is random, so earlier simulated matches can leave
  // anyone injured or suspended)
  const Player* sentOffP = nullptr;
  for (auto it = c.squad.rbegin(); it != c.squad.rend() && !sentOffP; ++it)
    if (it->id != scorer.id && career::unavailableReason(c, *it, c.leagueId).empty() &&
        career::unavailableReason(c, *it, career::kNationalCupId).empty())
      sentOffP = &*it;
  REQUIRE(sentOffP != nullptr);
  const Player& sentOff = *sentOffP;
  // the league matches before the cup counted already
  const int appsBefore = career::statusOf(c, scorer.id).apps, goalsBefore = career::statusOf(c, scorer.id).goals;
  pm.goals.push_back({30, home, scorer.id, false, false});
  pm.goals.push_back({70, !home, "", false, false});
  pm.cards.push_back({sentOff.id, 2});
  for (size_t i = 0; i < 11 && i < c.squad.size(); ++i) pm.played.push_back(c.squad[i].id);
  std::string err;
  const auto rep = career::recordMyMatch(w.db, c, pm, &err);
  REQUIRE(rep.has_value());
  CHECK(rep->simulatedDecider);
  CHECK(rep->result.extraTime);
  const comp::Fixture* f = career::fixtureOf(c, ref);
  REQUIRE(f->played);
  CHECK(f->extraTime);
  CHECK(f->penalties || f->hg != f->ag);
  CHECK(!comp::tieWinner(*career::competitionOf(c, ref), before, rep->result).empty());
  CHECK_EQ(career::statusOf(c, scorer.id).goals, goalsBefore + 1);
  CHECK_EQ(career::statusOf(c, scorer.id).apps, appsBefore + 1);
  // the red card: two matches out of the cup, free in the league
  CHECK(!career::unavailableReason(c, sentOff, career::kNationalCupId).empty());
  const std::string inLeague = career::unavailableReason(c, sentOff, c.leagueId);
  CHECK(inLeague.rfind("Suspenso", 0) != 0);
  if (!inLeague.empty()) std::printf("    (fora da liga por outro motivo: %s)\n", inLeague.c_str());
  CHECK_EQ(career::statusOf(c, sentOff.id).bans[c.leagueId], 0);
  CHECK_EQ(career::statusOf(c, sentOff.id).bans[career::kNationalCupId], 2);
  bool noted = false;
  for (const auto& n : rep->notes) noted = noted || n.find("simulad") != std::string::npos;
  CHECK(noted);
  // a match left before the end: the rest is simulated from the score
  CareerSave d;
  REQUIRE(newCareer(w.db, "eng-arsenal", d));
  REQUIRE(career::advance(w.db, d).stop == career::StopReason::MatchDay);
  career::PlayedMatch left;
  left.hg = 2;
  left.goals.push_back({10, true, "", false, false});
  left.goals.push_back({20, true, "", false, false});
  left.abandoned = true;
  left.minute = 60;
  const auto rep2 = career::recordMyMatch(w.db, d, left, &err);
  REQUIRE(rep2.has_value());
  CHECK(rep2->result.hg >= 2);
  int early = 0;
  for (const auto& g : rep2->result.goals) early += g.minute <= 60 ? 1 : 0;
  CHECK_EQ(early, 2);
}

TEST_CASE("carreira: salvar no meio da temporada, carregar e seguir igual; o save da versão 1 vira a versão 2 com o mesmo calendário") {
  World w("cs-save");
  REQUIRE(w.loaded);
  CareerSave a;
  REQUIRE(newCareer(w.db, "esp-sevilla", a));
  for (int i = 0; i < 6; ++i) {
    if (career::advance(w.db, a).stop != career::StopReason::MatchDay) break;
    REQUIRE(career::simulateMyMatch(w.db, a));
  }
  CareerStore store(w.paths);
  std::string err;
  REQUIRE(store.save(a, &err));
  CareerSave b;
  REQUIRE(store.load(a.id, b, &err));
  career::completeLoad(w.db, b);
  CHECK(careerToJson(a) == careerToJson(b));
  for (int i = 0; i < 6; ++i) {
    const auto ra = career::advance(w.db, a), rb = career::advance(w.db, b);
    CHECK(ra.stop == rb.stop);
    if (ra.stop != career::StopReason::MatchDay) break;
    const auto ma = career::simulateMyMatch(w.db, a), mb = career::simulateMyMatch(w.db, b);
    REQUIRE(ma && mb);
    CHECK_EQ(ma->result.hg, mb->result.hg);
    CHECK_EQ(ma->result.ag, mb->result.ag);
  }
  CHECK(careerToJson(a) == careerToJson(b));

  // a save of version 1: its league calendar, nothing played
  CareerSave fresh;
  REQUIRE(newCareer(w.db, "esp-sevilla", fresh));
  Json v1 = careerToJson(fresh);
  v1["id"] = "career-v1";
  v1["saveVersion"] = 1;
  Json fixtures = Json::array();
  for (const comp::Fixture& f : fresh.league()->fixtures)
    fixtures.push_back(Json{{"round", f.round}, {"date", f.date.iso()}, {"home", f.home}, {"away", f.away}, {"played", false},
                            {"homeGoals", 0}, {"awayGoals", 0}});
  v1["fixtures"] = fixtures;
  v1["table"] = Json::array();
  for (const char* key : {"competitions", "squadStatus", "history", "lastOrder", "lastCupWinners", "boardConfidence", "seasonNumber"})
    v1.erase(key);
  REQUIRE(saveJsonFile(w.paths.careers() / "career-v1.json", v1, &err));
  CareerSave m;
  REQUIRE(store.load("career-v1", m, &err));
  CHECK(std::filesystem::exists(w.paths.careers() / "career-v1.json.v1.bak"));
  CHECK_EQ(m.saveVersion, kCareerSaveVersion);  // migrated when read (the original kept in the .v1.bak)
  CHECK(m.needsSetup);
  REQUIRE(m.competitions.size() == static_cast<size_t>(1));
  career::completeLoad(w.db, m);
  CHECK(!m.needsSetup);
  CHECK_EQ(m.competitions.size(), static_cast<size_t>(3));
  const comp::Competition* lg = m.league();
  REQUIRE(lg);
  CHECK_EQ(lg->name, fresh.league()->name);
  REQUIRE(lg->fixtures.size() == fresh.league()->fixtures.size());
  for (size_t i = 0; i < lg->fixtures.size(); ++i) {
    CHECK(lg->fixtures[i].date == fresh.league()->fixtures[i].date);
    CHECK_EQ(lg->fixtures[i].home, fresh.league()->fixtures[i].home);
  }
  CHECK(career::calendarClashes(m).empty());
  // and it plays on
  REQUIRE(career::advance(w.db, m).stop == career::StopReason::MatchDay);
  REQUIRE(career::simulateMyMatch(w.db, m).has_value());
  CHECK(m.clubPosition() >= 1);
  REQUIRE(store.save(m, &err));
  Json written;
  REQUIRE(loadJsonFile(w.paths.careers() / "career-v1.json", written, &err));
  CHECK_EQ(jint(written, "saveVersion", 0), kCareerSaveVersion);
  CHECK(!written.contains("v1Fixtures"));
}

TEST_CASE("carreira: partida 3D completa (CPU x CPU) com o elenco da carreira — o resultado volta para a temporada") {
  World w("cs-3d-full");
  REQUIRE(w.loaded);
  CareerSave c;
  REQUIRE(newCareer(w.db, "bra-palmeiras", c));
  REQUIRE(career::advance(w.db, c).stop == career::StopReason::MatchDay);
  // a tired player and a suspended one: the setup takes the career's squad
  const auto ref = *career::matchToday(c);
  const comp::Fixture before = *career::fixtureOf(c, ref);
  const comp::Competition* k = career::competitionOf(c, ref);
  const bool home = before.home == c.clubId;
  SquadStatus* tired = nullptr;
  for (SquadStatus& st : c.status)
    if (!tired) tired = &st;
  REQUIRE(tired);
  tired->fitness = 60;
  const std::string tiredId = tired->playerId;
  SquadStatus& banned = c.status.back();
  banned.bans[k->id] = 1;
  Settings prefs;
  std::string err;
  auto setup = career::matchSetupFor(w.db, c, prefs, &err);
  REQUIRE(setup != nullptr);
  CHECK(!setup->context.active());  // the hub sets where the result goes
  setup->context.onFinished = [](const MatchOutcome&) {};
  CHECK(setup->context.active());
  CHECK_EQ(setup->context.competitionId, k->id);
  CHECK_EQ(setup->humanSide, home ? 0 : 1);
  CHECK_EQ(setup->context.lockedSide, home ? 1 : 0);
  const TeamSelection& mine = home ? setup->home : setup->away;
  // the banned one is out (and anyone hurt in the pre-season's training:
  // the sessions' injuries depend on the career, as in a real one)
  size_t available = 0;
  for (const Player& p : c.squad) available += career::unavailableReason(c, p, k->id).empty() ? 1 : 0;
  CHECK(available <= c.squad.size() - 1);
  CHECK_EQ(mine.squad.size(), available);
  for (const Player& p : mine.squad) CHECK(p.id != banned.playerId);
  CHECK(mine.condition.at(tiredId) < 0.61f);
  // the match as the match screen plays it (the computer on both sides)
  matchday::MatchBundle b = matchday::buildMatch(w.db, *setup, prefs, w.paths);
  CHECK_EQ(b.competitionId, k->id);
  b.config.humanTeam = -1;
  b.config.halfMinutes = 3.0f;
  const match::TeamSheet& sheet = b.config.teams[home ? 0 : 1];
  for (const Player& p : sheet.starters) CHECK(p.id != banned.playerId);
  {
    // the tired player starts tired (when he is in the team)
    match::Match first(b.config);
    for (size_t i = 0; i < first.players.size(); ++i)
      if (first.players[i].info.id == tiredId) CHECK(first.players[i].energy < 0.85f);
  }
  // played to the end. A goal of the club and a yellow card in the middle of
  // it (the engine's own goal and card, set up: the computer scores little
  // in a short match), to see their authors come back by player id.
  match::Match m(b.config);
  const int team = home ? 0 : 1;
  int striker = -1, booked = -1;
  for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
    const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
    if (p.team != team || p.keeper) continue;
    if (striker < 0 || p.info.mainPos() == Pos::ST) striker = i;
    if (booked < 0 && p.info.mainPos() == Pos::CB) booked = i;
  }
  REQUIRE(striker >= 0);
  REQUIRE(booked >= 0);
  const std::string strikerId = m.players[static_cast<size_t>(striker)].info.id;
  const std::string bookedId = m.players[static_cast<size_t>(booked)].info.id;
  bool scoredSet = false, bookedSet = false;
  int steps = 0, strikes = 0, scoreAtStrike = -1;
  while (m.phase() != match::Phase::FullTime && steps < 400000) {
    m.step();
    ++steps;
    // the half-time screen: the second half starts when the player goes on
    if (m.phase() == match::Phase::HalfTime && m.phaseTime() > 2.0f) m.continueAfterBreak();
    // the strike, again until it goes in (the keeper of the day can save one:
    // the calendar, and so the opponent, changes with each career)
    if (!scoredSet && scoreAtStrike >= 0 && m.teams[team].score > scoreAtStrike) scoredSet = true;
    if (!scoredSet && strikes < 10 && m.displayMinute() >= 20 && m.displayMinute() < 80 && m.phase() == match::Phase::Play &&
        !m.shotInFlight) {
      const int s0 = m.teams[team].score;
      if (match::MatchAccess::strikeToScore(m, striker)) {
        ++strikes;
        scoreAtStrike = s0;
      }
    }
    if (!bookedSet && m.half() == 2 && m.displayMinute() >= 60 && m.phase() == match::Phase::Play &&
        m.players[static_cast<size_t>(booked)].active) {
      match::MatchAccess::book(m, booked, 1, 1 - team, m.players[static_cast<size_t>(booked)].body.pos);
      bookedSet = true;
    }
  }
  REQUIRE(m.phase() == match::Phase::FullTime);
  const MatchOutcome o = outcomeOf(m, false);
  const int tries = 1;
  bool strikerScored = false;
  for (const auto& g : o.goals) strikerScored = strikerScored || (g.home == home && g.playerId == strikerId);
  CHECK(strikerScored);
  bool bookedCame = false;
  for (const auto& cd : o.cards) bookedCame = bookedCame || (cd.home == home && cd.playerId == bookedId && cd.kind == 1);
  CHECK(bookedCame);
  REQUIRE(o.played[home ? 0 : 1].size() >= static_cast<size_t>(11));
  std::set<std::string> squadIds;
  for (const Player& p : c.squad) squadIds.insert(p.id);
  for (const std::string& id : o.played[home ? 0 : 1]) CHECK(squadIds.count(id) == 1);
  // every goal of the club by a player of the squad (an own goal by the opponent aside)
  for (const auto& g : o.goals)
    if (g.home == home && !g.ownGoal) CHECK(squadIds.count(g.playerId) == 1);
  std::map<std::string, int> goalsBefore, appsBefore;
  for (const SquadStatus& st : c.status) {
    goalsBefore[st.playerId] = st.goals;
    appsBefore[st.playerId] = st.apps;
  }
  const auto rep = career::recordMyMatch(w.db, c, career::playedFrom(c, o), &err);
  REQUIRE(rep.has_value());
  const comp::Fixture* f = career::fixtureOf(c, ref);
  REQUIRE(f->played);
  CHECK_EQ(f->hg, o.homeGoals);
  CHECK_EQ(f->ag, o.awayGoals);
  CHECK_EQ(f->goals.size(), o.goals.size());
  int scored = 0;
  for (const SquadStatus& st : c.status) scored += st.goals - goalsBefore[st.playerId];
  int mineScored = 0;
  for (const auto& g : o.goals) mineScored += g.home == home && !g.ownGoal ? 1 : 0;
  CHECK_EQ(scored, mineScored);
  for (const std::string& id : o.played[home ? 0 : 1]) CHECK_EQ(career::statusOf(c, id).apps, appsBefore[id] + 1);
  // the ban was served in this match; the yellow card counts
  CHECK_EQ(career::statusOf(c, banned.playerId).bans[k->id], 0);
  CHECK(career::statusOf(c, bookedId).yellowCards >= 1);
  // the other matches of the round were played the same day
  int sameDay = 0;
  for (const comp::Fixture& x : k->fixtures) sameDay += x.played && x.date == before.date ? 1 : 0;
  std::printf("    %s %d x %d %s em %d passos (%d partida(s) jogada(s)); %zu gols, %zu cartões, %zu jogadores do clube em campo; "
              "%d jogos no dia\n",
              before.home.c_str(), o.homeGoals, o.awayGoals, before.away.c_str(), steps, tries, o.goals.size(), o.cards.size(),
              o.played[home ? 0 : 1].size(), sameDay);
  CHECK(mineScored > 0);
  CHECK(sameDay >= 9);

  // a match left at the half-time interval: the rest simulated from the score
  REQUIRE(career::advance(w.db, c).stop == career::StopReason::MatchDay);
  const auto ref2 = *career::matchToday(c);
  auto setup2 = career::matchSetupFor(w.db, c, prefs, &err);
  REQUIRE(setup2 != nullptr);
  matchday::MatchBundle b2 = matchday::buildMatch(w.db, *setup2, prefs, w.paths);
  b2.config.humanTeam = -1;
  b2.config.halfMinutes = 2.0f;
  match::Match m2(b2.config);
  steps = 0;
  while (m2.half() == 1 && m2.phase() != match::Phase::HalfTime && steps < 100000) {
    m2.step();
    ++steps;
  }
  const MatchOutcome o2 = outcomeOf(m2, true);
  CHECK(o2.abandoned);
  CHECK(o2.minute >= 44 && o2.minute <= 46);
  const auto rep2 = career::recordMyMatch(w.db, c, career::playedFrom(c, o2), &err);
  REQUIRE(rep2.has_value());
  const comp::Fixture* f2 = career::fixtureOf(c, ref2);
  REQUIRE(f2->played);
  CHECK(f2->hg >= o2.homeGoals);
  CHECK(f2->ag >= o2.awayGoals);
  bool noted = false;
  for (const auto& n : rep2->notes) noted = noted || n.find("simulado") != std::string::npos;
  CHECK(noted);
}

TEST_CASE("carreira: artilheiros — o principal marca cerca de um terço dos gols do time, com os pênaltis") {
  World w("cs-scorers");
  REQUIRE(w.loaded);
  // the leading scorers of the leagues in the data get 25 to 35% of their
  // team's goals; the simulation, over 3000 matches of each club
  for (const char* club : {"bra-palmeiras", "eng-arsenal", "esp-real-madrid", "bra-flamengo"}) {
    CareerSave c;
    REQUIRE(newCareer(w.db, club, c));
    const auto s = career::sideStrength(c.squad, c.formationId);
    CHECK(!s.penaltyTaker.empty());
    const auto opp = career::sideStrength(w.db.squad("bra-vitoria"), "4-4-2");
    std::map<std::string, int> goals;
    int total = 0, penalties = 0, takerPens = 0;
    Rng rng(42);
    comp::Rules rules;
    for (int i = 0; i < 3000; ++i) {
      const comp::Result r = comp::simulateMatch(s, opp, false, comp::Decider{}, rules, rng);
      for (const auto& g : r.goals)
        if (g.home && !g.ownGoal) {
          goals[g.player]++;
          ++total;
          penalties += g.penalty ? 1 : 0;
          takerPens += g.penalty && g.player == s.penaltyTaker ? 1 : 0;
        }
    }
    int best = 0;
    for (const auto& [id, n] : goals) best = std::max(best, n);
    const double share = static_cast<double>(best) / std::max(1, total);
    std::printf("  %s: %d gols em 3000 jogos; artilheiro com %.1f%%; pênaltis %.1f%% (todos do batedor: %s)\n", club, total,
                100.0 * share, 100.0 * penalties / std::max(1, total), takerPens == penalties ? "sim" : "não");
    CHECK(share >= 0.25);
    CHECK(share <= 0.35);
    CHECK_EQ(takerPens, penalties);
  }
}
