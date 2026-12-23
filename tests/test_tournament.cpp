// The tournament mode (official Etapa 3, item 3): the game's competitions
// with their formats, tournaments made in the creator (any format, clubs by
// league, one by one or made by the player), the rounds played in 3D or
// simulated to a champion, and the tournaments saved and opened again.
// Each test plays the tournament, not only builds it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "TestFramework.hpp"
#include "celebration/ChampionScreen.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "storage/Settings.hpp"
#include "tournament/Tournament.hpp"

using namespace rsf;

namespace {

struct TnWorld {
  AppPaths paths;
  Database db;
  explicit TnWorld(const char* name) {
    paths.root = rsftest::root();
    paths.saves = rsftest::tempDir(name);
    std::string err;
    loaded = db.loadAll(paths, &err);
  }
  ~TnWorld() { std::filesystem::remove_all(paths.saves); }
  bool loaded = false;
};

const tournament::Preset* presetOf(const std::vector<tournament::Preset>& list, const std::string& key) {
  for (const auto& p : list)
    if (p.key == key) return &p;
  return nullptr;
}

// Plays it round by round (as the hub does) and returns the rounds.
int playToTheEnd(const Database& db, TournamentSave& t) {
  int rounds = 0;
  for (int guard = 0; guard < 400 && !t.comp.finished; ++guard) {
    if (tournament::roundFixtures(t).empty()) break;
    tournament::simulateRound(db, t, true);
    ++rounds;
  }
  return rounds;
}

// Every fixture played, every club's matches counted once per date.
bool calendarIsClean(const comp::Competition& c) {
  std::map<std::pair<int, std::string>, int> seen;
  for (const comp::Fixture& f : c.fixtures) {
    if (++seen[{f.date.toDays(), f.home}] > 1) return false;
    if (++seen[{f.date.toDays(), f.away}] > 1) return false;
  }
  return true;
}

}  // namespace

TEST_CASE("torneio: as competições do jogo viram modelos com os seus formatos") {
  TnWorld w("tn_presets");
  REQUIRE(w.loaded);
  const auto list = tournament::presets(w.db);
  int leagues = 0, tier1 = 0;
  for (const League& l : w.db.leagues()) {
    leagues += l.clubs.size() >= 2 ? 1 : 0;
    tier1 += l.tier == 1 && l.clubs.size() >= 4 ? 1 : 0;
  }
  // a league for each league of the data, a national cup for each country
  // and the international cup
  CHECK_EQ(static_cast<int>(list.size()), leagues + tier1 + 1);
  std::set<std::string> keys;
  for (const auto& p : list) {
    CHECK(keys.insert(p.key).second);
    CHECK(!p.title.empty());
    CHECK(!p.description.empty());
    CHECK_EQ(tournament::problem(w.db, p.comp), std::string());
  }
  for (const League& l : w.db.leagues()) {
    const tournament::Preset* p = presetOf(list, "liga:" + l.id);
    REQUIRE(p != nullptr);
    CHECK(p->comp.rules.format == comp::Format::League);
    CHECK_EQ(p->comp.rules.legs, 2);
    CHECK_EQ(p->comp.clubs.size(), l.clubs.size());
    CHECK_EQ(p->comp.name, l.name);
    // the clubs are the league's, strongest first
    std::set<std::string> a(p->comp.clubs.begin(), p->comp.clubs.end()), b(l.clubs.begin(), l.clubs.end());
    CHECK(a == b);
    for (size_t i = 1; i < p->comp.clubs.size(); ++i)
      CHECK(tournament::clubOverall(w.db, p->comp.clubs[i - 1]) >= tournament::clubOverall(w.db, p->comp.clubs[i]));
  }
  const tournament::Preset* bra = presetOf(list, "copa-nacional:BRA");
  REQUIRE(bra != nullptr);
  CHECK(bra->comp.rules.format == comp::Format::Knockout);
  CHECK_EQ(bra->comp.rules.knockoutLegs, 2);
  CHECK_EQ(bra->comp.rules.finalLegs, 2);
  const tournament::Preset* eng = presetOf(list, "copa-nacional:ENG");
  REQUIRE(eng != nullptr);
  CHECK_EQ(eng->comp.rules.knockoutLegs, 1);
  CHECK(!eng->comp.finalVenue.empty());
  const tournament::Preset* intl = presetOf(list, "copa-internacional");
  REQUIRE(intl != nullptr);
  CHECK(intl->comp.rules.format == comp::Format::GroupsKnockout);
  CHECK(intl->comp.clubs.size() >= 16);
  std::set<std::string> countries;
  for (const std::string& id : intl->comp.clubs) countries.insert(w.db.club(id)->country);
  CHECK(countries.size() >= 2);
  // making the models does not change the game's data
  for (const League& l : w.db.leagues()) CHECK(w.db.league(l.id)->clubs == l.clubs);
}

TEST_CASE("torneio: cada modelo é jogado até o campeão") {
  TnWorld w("tn_play_presets");
  REQUIRE(w.loaded);
  for (const auto& p : tournament::presets(w.db)) {
    TournamentSave t;
    t.preset = p.key;
    t.comp = p.comp;
    std::string err;
    REQUIRE(tournament::create(w.db, t, &err));
    CHECK(!t.id.empty());
    CHECK(!t.comp.stages.empty());
    const int rounds = playToTheEnd(w.db, t);
    CHECK(t.comp.finished);
    CHECK(rounds > 0);
    CHECK(std::find(t.comp.clubs.begin(), t.comp.clubs.end(), t.comp.champion) != t.comp.clubs.end());
    CHECK(!t.comp.runnerUp.empty());
    CHECK(t.comp.runnerUp != t.comp.champion);
    CHECK(!tournament::roundDate(t).has_value());
    CHECK(calendarIsClean(t.comp));
    const auto [played, total] = tournament::progress(t.comp);
    CHECK_EQ(played, total);
    CHECK_EQ(tournament::matchCount(p.comp.rules, static_cast<int>(p.comp.clubs.size())), total);
    CHECK_EQ(comp::reachedLabel(t.comp, t.comp.champion), std::string("Campeão"));
    if (p.comp.rules.format == comp::Format::League) {
      // a league: as many matches as a double round robin, the champion at the top
      const int n = static_cast<int>(p.comp.clubs.size());
      CHECK_EQ(total, n * (n - 1));
      const auto table = comp::standings(t.comp, 0, 0);
      REQUIRE(!table.empty());
      CHECK_EQ(table.front().club, t.comp.champion);
    } else {
      // a knockout: the final decided with a winner
      const comp::Stage& last = t.comp.stages.back();
      CHECK(last.kind == comp::StageKind::Knockout);
      REQUIRE(last.ties.size() == 1);
      CHECK_EQ(last.ties[0].winner, t.comp.champion);
    }
    if (p.comp.rules.format == comp::Format::GroupsKnockout) {
      CHECK(t.comp.stages.front().kind == comp::StageKind::Groups);
      CHECK_EQ(static_cast<int>(t.comp.stages.front().groups.size()), p.comp.rules.groups);
    }
    // the goals spread over the 90 minutes (extra time after it)
    int goals = 0, early = 0;
    double sum = 0;
    for (const comp::Fixture& f : t.comp.fixtures)
      for (const comp::GoalRecord& g : f.goals) {
        CHECK(g.minute >= 1);
        CHECK(g.minute <= (f.extraTime ? 120 : 90));
        if (g.minute > 90) continue;
        ++goals;
        sum += g.minute;
        early += g.minute <= 2 ? 1 : 0;
      }
    if (goals >= 40) {
      // the mean minute of goals spread evenly over 1..90 is 45.5, give or
      // take 4 standard deviations of the mean of this many (a cup has only
      // some 40-60 goals: a fixed band would fail now and then by chance)
      const double mean = sum / goals;
      const double band = 4.0 * (89.0 / std::sqrt(12.0)) / std::sqrt(static_cast<double>(goals));
      const bool spread = std::fabs(mean - 45.5) < band;
      if (!spread) std::printf("    %s: %d gols, minuto médio %.1f (45,5 +- %.1f)\n", p.key.c_str(), goals, mean, band);
      CHECK(spread);
      // and in the first two minutes about 2 in 90 of them, with the same care
      // (a tenth of the goals, as it was, failed by chance in 3 of 1000 cups)
      const double first = goals * 2.0 / 90.0;
      CHECK(early <= first + 5.0 * std::sqrt(first) + 1.0);
    }
    // the scorers come from the clubs' squads
    for (const auto& [pid, goals] : comp::topScorers(t.comp, 5)) {
      CHECK(goals > 0);
      CHECK(!tournament::playerName(w.db, pid).empty());
    }
  }
}

TEST_CASE("torneio: criador — formatos, regras e participantes misturados") {
  TnWorld w("tn_creator");
  REQUIRE(w.loaded);
  // clubs of different leagues and a club made by the player
  std::vector<std::string> clubs;
  for (const League& l : w.db.leagues())
    for (size_t i = 0; i < l.clubs.size() && i < 3; ++i) clubs.push_back(l.clubs[i]);
  std::string err;
  Club nc;
  nc.name = "Clube do Torneio";
  nc.shortName = "CDT";
  nc.country = "BRA";
  auto customId = w.db.createClub(nc, &err);
  REQUIRE(customId.has_value());

  comp::Competition c = tournament::blank();
  c.name = "Taça dos Amigos";
  c.clubs = clubs;
  c.clubs.push_back(*customId);
  // a club without 11 players cannot play
  CHECK(tournament::problem(w.db, c).find("menos de 11 jogadores") != std::string::npos);
  std::vector<Player> squad;
  for (const Player& p : w.db.squad(clubs.front())) {
    Player q = p;
    q.id = w.db.makePlayerId(p.name + " CDT");
    q.custom = true;
    squad.push_back(q);
    if (squad.size() == 16) break;
  }
  REQUIRE(w.db.saveSquad(*customId, squad, &err));
  CHECK(tournament::playable(w.db, *customId));
  CHECK_EQ(tournament::problem(w.db, c), std::string());

  // the validation messages
  comp::Competition bad = c;
  bad.name = "  ";
  CHECK_EQ(tournament::problem(w.db, bad), std::string("Dê um nome ao torneio."));
  bad = c;
  bad.clubs = {clubs.front()};
  CHECK_EQ(tournament::problem(w.db, bad), std::string("Escolha pelo menos 2 clubes."));
  bad = c;
  bad.clubs.push_back(clubs.front());
  CHECK(tournament::problem(w.db, bad).find("aparece duas vezes") != std::string::npos);
  bad = c;
  bad.clubs.push_back("clube-que-nao-existe");
  CHECK(tournament::problem(w.db, bad).find("não está mais nos dados") != std::string::npos);
  bad = c;
  bad.rules.format = comp::Format::GroupsKnockout;
  bad.rules.groups = static_cast<int>(bad.clubs.size()) + 1;
  CHECK(!tournament::problem(w.db, bad).empty());
  CHECK(tournament::problem(w.db, c, {"clube-de-fora"}).find("não está entre os participantes") != std::string::npos);

  // the three formats with the same clubs
  struct Case {
    comp::Format format;
    int legs, groups, qualifiers, knockoutLegs, finalLegs;
    bool extraTime;
  };
  const Case cases[] = {
      {comp::Format::League, 1, 1, 1, 1, 1, false},       {comp::Format::League, 2, 1, 1, 1, 1, false},
      {comp::Format::Knockout, 1, 1, 1, 2, 1, true},      {comp::Format::Knockout, 1, 1, 1, 1, 2, false},
      {comp::Format::GroupsKnockout, 1, 2, 2, 1, 1, true}, {comp::Format::GroupsKnockout, 2, 2, 1, 2, 1, true},
      {comp::Format::GroupsKnockout, 1, 3, 2, 1, 1, true},  // 6 in the knockout: byes
  };
  int i = 0;
  for (const Case& k : cases) {
    TournamentSave t;
    t.comp = c;
    t.comp.name = str::fmt("Taça dos Amigos %d", ++i);
    t.comp.rules.format = k.format;
    t.comp.rules.legs = k.legs;
    t.comp.rules.groups = k.groups;
    t.comp.rules.qualifiers = k.qualifiers;
    t.comp.rules.knockoutLegs = k.knockoutLegs;
    t.comp.rules.finalLegs = k.finalLegs;
    t.comp.rules.extraTime = k.extraTime;
    t.comp.trophy = i % 3;
    if (!comp::validate(t.comp.rules, static_cast<int>(t.comp.clubs.size())).empty()) {
      std::printf("    regras inválidas no caso %d: %s\n", i, comp::validate(t.comp.rules, static_cast<int>(t.comp.clubs.size())).c_str());
      CHECK(false);
      continue;
    }
    REQUIRE(tournament::create(w.db, t, &err));
    playToTheEnd(w.db, t);
    CHECK(t.comp.finished);
    CHECK(!t.comp.champion.empty());
    CHECK(calendarIsClean(t.comp));
    // the creator's count of the matches is the matches played
    CHECK_EQ(tournament::matchCount(t.comp.rules, static_cast<int>(t.comp.clubs.size())), static_cast<int>(t.comp.fixtures.size()));
    CHECK(!tournament::formatSummary(t.comp.rules, static_cast<int>(t.comp.clubs.size())).empty());
    // the custom club played its matches
    int customMatches = 0;
    for (const comp::Fixture& f : t.comp.fixtures) customMatches += f.involves(*customId) ? 1 : 0;
    CHECK(customMatches > 0);
    if (k.format == comp::Format::League) {
      const int n = static_cast<int>(c.clubs.size());
      CHECK_EQ(static_cast<int>(t.comp.fixtures.size()), n * (n - 1) / 2 * k.legs);
    }
  }
}

TEST_CASE("torneio: rodada com clube controlado, partida 3D e prorrogação simulada") {
  TnWorld w("tn_human");
  REQUIRE(w.loaded);
  const auto list = tournament::presets(w.db);
  const tournament::Preset* eng = presetOf(list, "copa-nacional:ENG");
  REQUIRE(eng != nullptr);
  TournamentSave t;
  t.comp = eng->comp;
  const std::string mine = t.comp.clubs.back();  // the weakest: it plays the first round
  t.humanClubs = {mine};
  std::string err;
  REQUIRE(tournament::create(w.db, t, &err));
  // the player's match is listed first and is left to be played
  const std::vector<int> round = tournament::roundFixtures(t);
  REQUIRE(!round.empty());
  const comp::Fixture* f = t.comp.fixture(round.front());
  REQUIRE(f != nullptr);
  REQUIRE(tournament::humanPlays(t, *f));
  const int simulated = tournament::simulateRound(w.db, t, false);
  CHECK_EQ(simulated, static_cast<int>(round.size()) - 1);
  CHECK(!t.comp.fixture(round.front())->played);
  CHECK(tournament::roundFixtures(t) == std::vector<int>{round.front()});

  // its setup: the player's side, the competition's name and stage
  Settings prefs;
  auto m = tournament::matchSetup(w.db, t, round.front(), prefs, false, &err);
  REQUIRE(m != nullptr);
  const int side = tournament::humanSide(t, *f);
  CHECK_EQ(m->humanSide, side);
  CHECK_EQ(m->context.competitionName, t.comp.name);
  CHECK(!m->context.stageLabel.empty());
  CHECK_EQ(m->context.lockedSide, 1 - side);
  CHECK_EQ(m->home.clubId, f->home);
  CHECK_EQ(m->away.clubId, f->away);
  auto watch = tournament::matchSetup(w.db, t, round.front(), prefs, true, &err);
  REQUIRE(watch != nullptr);
  CHECK_EQ(watch->humanSide, -1);

  // a draw in a single-leg tie: extra time and penalties simulated
  MatchOutcome o;
  o.homeGoals = 1;
  o.awayGoals = 1;
  o.goals.push_back({23, true, w.db.squad(f->home).front().id, false, false});
  o.goals.push_back({71, false, w.db.squad(f->away).front().id, false, false});
  std::vector<std::string> notes;
  REQUIRE(tournament::recordPlayed(w.db, t, round.front(), o, &notes, &err));
  const comp::Fixture* done = t.comp.fixture(round.front());
  CHECK(done->played);
  CHECK(done->extraTime);
  CHECK(done->hg >= 1);
  CHECK(done->ag >= 1);
  CHECK(done->penalties || done->hg != done->ag);
  REQUIRE(notes.size() == 1);
  CHECK(notes[0].find("prorrogação") != std::string::npos);
  // played again: refused
  CHECK(!tournament::recordPlayed(w.db, t, round.front(), o, &notes, &err));
  // the next round was drawn with the winners
  CHECK(tournament::roundDate(t).has_value());

  // a match left at 60 minutes: the rest is simulated
  TournamentSave u;
  u.comp = eng->comp;
  u.humanClubs = {mine};
  REQUIRE(tournament::create(w.db, u, &err));
  tournament::simulateRound(w.db, u, false);
  const int id = tournament::roundFixtures(u).front();
  MatchOutcome left;
  left.homeGoals = 2;
  left.abandoned = true;
  left.minute = 60;
  notes.clear();
  REQUIRE(tournament::recordPlayed(w.db, u, id, left, &notes, &err));
  CHECK(u.comp.fixture(id)->played);
  CHECK(u.comp.fixture(id)->hg >= 2);
  REQUIRE(!notes.empty());
  CHECK(notes[0].find("60 minutos") != std::string::npos);
  // to the end
  tournament::simulateAll(w.db, u);
  CHECK(u.comp.finished);
}

TEST_CASE("torneio: salvar, listar, abrir e apagar") {
  TnWorld w("tn_store");
  REQUIRE(w.loaded);
  TournamentStore store(w.paths.tournaments());
  CHECK(store.list().empty());
  const auto list = tournament::presets(w.db);
  const tournament::Preset* intl = presetOf(list, "copa-internacional");
  REQUIRE(intl != nullptr);
  TournamentSave t;
  t.preset = intl->key;
  t.comp = intl->comp;
  t.humanClubs = {t.comp.clubs[3]};
  std::string err;
  REQUIRE(tournament::create(w.db, t, &err));
  // half of it played
  for (int r = 0; r < 4; ++r) tournament::simulateRound(w.db, t, true);
  REQUIRE(store.save(t, &err));
  CHECK(store.exists(t.id));
  const auto saved = store.list();
  REQUIRE(saved.size() == 1);
  CHECK_EQ(saved[0].id, t.id);
  CHECK_EQ(saved[0].name, t.comp.name);
  CHECK(!saved[0].finished);
  CHECK(saved[0].played > 0);
  CHECK(saved[0].played < saved[0].total);

  TournamentSave back;
  REQUIRE(store.load(t.id, back, &err));
  CHECK_EQ(back.id, t.id);
  CHECK_EQ(back.preset, t.preset);
  CHECK(back.humanClubs == t.humanClubs);
  CHECK_EQ(back.comp.fixtures.size(), t.comp.fixtures.size());
  CHECK(tournament::progress(back.comp) == tournament::progress(t.comp));
  CHECK(tournament::roundDate(back) == tournament::roundDate(t));
  CHECK(tournament::roundFixtures(back) == tournament::roundFixtures(t));
  // both go on the same way: the simulation depends on the tournament only
  tournament::simulateAll(w.db, t);
  tournament::simulateAll(w.db, back);
  CHECK(back.comp.finished);
  CHECK_EQ(back.comp.champion, t.comp.champion);
  back.championSeen = true;
  REQUIRE(store.save(back, &err));
  TournamentSave again;
  REQUIRE(store.load(t.id, again, &err));
  CHECK(again.championSeen);
  const auto listed = store.list();
  REQUIRE(!listed.empty());
  CHECK(listed[0].finished);
  CHECK_EQ(listed[0].champion, t.comp.champion);

  // a damaged file is listed as such, never opened
  {
    std::FILE* fp = std::fopen((w.paths.tournaments() / "quebrado.json").string().c_str(), "wb");
    REQUIRE(fp != nullptr);
    std::fputs("{ isto não é json", fp);
    std::fclose(fp);
  }
  bool damaged = false;
  for (const auto& s : store.list()) damaged = damaged || (s.id == "quebrado" && !s.compatible);
  CHECK(damaged);
  TournamentSave none;
  CHECK(!store.load("quebrado", none, &err));
  CHECK(!store.load("../fora", none, &err));
  // a newer version's file is refused
  Json j = tournamentToJson(t);
  j["saveVersion"] = kTournamentSaveVersion + 1;
  CHECK(!tournamentFromJson(j, none, &err));
  CHECK(err.find("versão mais nova") != std::string::npos);

  REQUIRE(store.remove(t.id, &err));
  CHECK(!store.exists(t.id));
}

TEST_CASE("torneio: título da tela do campeão concorda com o nome da competição") {
  CHECK_EQ(championHeadline("Copa Nacional (Brasil)"), std::string("CAMPEÃO DA COPA NACIONAL (BRASIL)"));
  CHECK_EQ(championHeadline("Campeonato Brasileiro Série A 2026"), std::string("CAMPEÃO DO CAMPEONATO BRASILEIRO SÉRIE A 2026"));
  CHECK_EQ(championHeadline("Premier League 2026/27"), std::string("CAMPEÃO DA PREMIER LEAGUE 2026/27"));
  CHECK_EQ(championHeadline("Taça dos Amigos"), std::string("CAMPEÃO DA TAÇA DOS AMIGOS"));
  CHECK_EQ(championHeadline("Meu Torneio"), std::string("CAMPEÃO DO MEU TORNEIO"));
  CHECK_EQ(championHeadline("Torneio de Verão"), std::string("CAMPEÃO DO TORNEIO DE VERÃO"));
  CHECK_EQ(championHeadline("  Liga dos Bairros"), std::string("CAMPEÃO DA LIGA DOS BAIRROS"));
  CHECK_EQ(championHeadline("Copa Internacional de Clubes RSF27"), std::string("CAMPEÃO DA COPA INTERNACIONAL DE CLUBES RSF27"));
}
