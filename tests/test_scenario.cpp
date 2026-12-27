// The scenario creator (official Etapa 3, item 4) and the careers played in
// a scenario (item 2.7): the game's universe copied as it is, clubs moved,
// replaced and copied, divisions with promotion and relegation, scenarios
// saved and opened, and whole seasons of careers in them. Nothing done to a
// scenario may change the game's leagues and competitions.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "TestFramework.hpp"
#include "career/Season.hpp"
#include "career/Universe.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "scenario/Scenario.hpp"
#include "tournament/Tournament.hpp"

using namespace rsf;

namespace {

struct ScWorld {
  AppPaths paths;
  Database db;
  explicit ScWorld(const char* name) {
    paths.root = rsftest::root();
    paths.saves = rsftest::tempDir(name);
    std::string err;
    loaded = db.loadAll(paths, &err);
  }
  ~ScWorld() { std::filesystem::remove_all(paths.saves); }
  bool loaded = false;
};

bool has(const std::vector<std::string>& v, const std::string& id) { return std::find(v.begin(), v.end(), id) != v.end(); }

bool anyProblem(const std::vector<std::string>& list, const std::string& part) {
  for (const std::string& p : list)
    if (p.find(part) != std::string::npos) return true;
  return false;
}

// The Brazilian league split in two divisions by strength: the best ten in
// "Série Ouro", the others in "Série Prata", two going down and up.
Scenario twoDivisions(const Database& db) {
  Scenario s = scenario::blank("Brasil em duas divisões");
  const std::vector<std::string> ranked = tournament::bySeed(db, db.league("bra-serie-a")->clubs);
  ScenarioLeague a = scenario::newLeague(db, s, "Série Ouro", "BRA");
  s.leagues.push_back(a);
  ScenarioLeague b = scenario::newLeague(db, s, "Série Prata", "BRA");
  s.leagues.push_back(b);
  for (size_t i = 0; i < ranked.size(); ++i) scenario::addClub(s, i < 10 ? s.leagues[0].id : s.leagues[1].id, ranked[i]);
  s.leagues[0].below = s.leagues[1].id;
  s.leagues[0].relegated = 2;
  ScenarioCup cup = scenario::newCup(s, "Copa do Cenário");
  cup.sources.push_back({s.leagues[0].id, 0});
  cup.sources.push_back({s.leagues[1].id, 4});
  s.cups.push_back(cup);
  scenario::computeTiers(s);
  return s;
}

int playSeason(const Database& db, CareerSave& c) {
  int mine = 0;
  for (int guard = 0; guard < 500; ++guard) {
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

}  // namespace

TEST_CASE("cenário: cópia do universo do jogo — as mesmas ligas, clubes e copas, pronta para a carreira") {
  ScWorld w("sc-game");
  REQUIRE(w.loaded);
  const Scenario s = scenario::fromGame(w.db, "Universo do jogo");
  REQUIRE(s.leagues.size() == w.db.leagues().size());
  for (size_t i = 0; i < s.leagues.size(); ++i) {
    const League& g = w.db.leagues()[i];
    const ScenarioLeague& l = s.leagues[i];
    CHECK_EQ(l.origin, g.id);
    CHECK(l.id != g.id);  // the scenario's own id
    CHECK(l.clubs == g.clubs);
    CHECK_EQ(l.name, g.name);
    CHECK_EQ(l.country, g.country);
    CHECK(l.seasonStart == g.seasonStart);
    CHECK_EQ(l.tier, 1);
    CHECK(l.below.empty());
    const League back = scenario::asLeague(l);
    CHECK(back.clubs == g.clubs);
    CHECK_EQ(back.season, g.season);
  }
  // a national cup for each country and the international cup with the game's quotas
  int national = 0, international = 0;
  for (const ScenarioCup& c : s.cups) {
    if (c.origin.rfind("copa-nacional:", 0) == 0) {
      ++national;
      REQUIRE(c.sources.size() == static_cast<size_t>(1));
      CHECK_EQ(c.sources[0].top, 0);
      CHECK_EQ(scenario::cupKind(w.db, s, c), std::string("cup"));
    }
    if (c.origin == career::kInternationalCupId) {
      ++international;
      int total = 0;
      for (const CupSource& src : c.sources) total += src.top;
      CHECK_EQ(total, 16);
      CHECK(c.rules.format == comp::Format::GroupsKnockout);
      CHECK_EQ(scenario::cupKind(w.db, s, c), std::string("international"));
      // its zones: the places a league sends to it
      for (const CupSource& src : c.sources) CHECK_EQ(scenario::zoneUp(s, *s.league(src.league)), src.top);
    }
  }
  CHECK_EQ(national, 3);
  CHECK_EQ(international, 1);
  const auto issues = scenario::problems(w.db, s);
  for (const std::string& p : issues) std::printf("    %s\n", p.c_str());
  CHECK(issues.empty());
  // ids are unique in the scenario
  std::set<std::string> ids;
  for (const ScenarioLeague& l : s.leagues) CHECK(ids.insert(l.id).second);
  for (const ScenarioCup& c : s.cups) CHECK(ids.insert(c.id).second);
  CHECK_EQ(scenario::summary(s), std::string("3 ligas  •  60 clubes  •  4 competições"));
}

TEST_CASE("cenário: transferir, substituir e copiar clubes — os dados do jogo não mudam e os ids não se repetem") {
  ScWorld w("sc-clubs");
  REQUIRE(w.loaded);
  const std::vector<std::string> braBefore = w.db.league("bra-serie-a")->clubs;
  const std::vector<std::string> engBefore = w.db.league("eng-premier-league")->clubs;
  Scenario s = scenario::fromGame(w.db, "Trocas");
  const std::string bra = s.leagueOf("bra-flamengo");
  const std::string eng = s.leagueOf("eng-arsenal");
  REQUIRE(!bra.empty());
  REQUIRE(!eng.empty());
  // a transfer: Flamengo moves to the English league of the scenario
  CHECK_EQ(scenario::addClub(s, eng, "bra-flamengo"), bra);
  CHECK_EQ(s.leagueOf("bra-flamengo"), eng);
  CHECK(!has(s.league(bra)->clubs, "bra-flamengo"));
  CHECK_EQ(s.league(eng)->clubs.size(), static_cast<size_t>(21));
  CHECK_EQ(s.league(bra)->clubs.size(), static_cast<size_t>(19));
  CHECK_EQ(scenario::addClub(s, eng, "bra-flamengo"), std::string());  // already there
  // a replacement: Palmeiras takes Arsenal's place (Arsenal leaves the league)
  std::string left;
  CHECK(scenario::replaceClub(s, eng, "eng-arsenal", "bra-palmeiras", &left));
  CHECK_EQ(left, bra);
  CHECK(!has(s.league(eng)->clubs, "eng-arsenal"));
  CHECK(has(s.league(eng)->clubs, "bra-palmeiras"));
  CHECK_EQ(s.leagueOf("eng-arsenal"), std::string());
  CHECK(!scenario::replaceClub(s, eng, "eng-arsenal", "bra-santos"));  // Arsenal is not there any more
  // the game's leagues and clubs are as they were
  CHECK(w.db.league("bra-serie-a")->clubs == braBefore);
  CHECK(w.db.league("eng-premier-league")->clubs == engBefore);
  CHECK_EQ(w.db.club("bra-flamengo")->leagueId, std::string("bra-serie-a"));
  CHECK_EQ(w.db.club("eng-arsenal")->leagueId, std::string("eng-premier-league"));

  // a copy: a new club of the player, its own ids, the same players
  const std::vector<Player> original = w.db.squad("bra-palmeiras");
  std::string err;
  const auto copy = scenario::copyClub(w.db, "bra-palmeiras", "Palmeiras Reserva", &err);
  REQUIRE(copy.has_value());
  const Club* cc = w.db.club(*copy);
  REQUIRE(cc);
  CHECK(cc->custom);
  CHECK(cc->leagueId.empty());
  CHECK_EQ(cc->name, std::string("Palmeiras Reserva"));
  CHECK(*copy != "bra-palmeiras");
  const Club* src = w.db.club("bra-palmeiras");
  CHECK(cc->primary == src->primary);
  CHECK_EQ(cc->stadiumId, src->stadiumId);
  CHECK_EQ(cc->kits.size(), src->kits.size());
  const std::vector<Player>& sq = w.db.squad(*copy);
  REQUIRE(sq.size() == original.size());
  std::set<std::string> newIds;
  for (size_t i = 0; i < sq.size(); ++i) {
    const Player& q = sq[i];
    const Player& p = original[i];
    CHECK(q.id != p.id);
    CHECK(newIds.insert(q.id).second);
    CHECK_EQ(q.name, p.name);
    CHECK_EQ(q.overall(), p.overall());
    CHECK(q.preferredFoot() == p.preferredFoot());
    CHECK_EQ(q.appearance().skin, p.appearance().skin);
    CHECK(q.appearance().hair == p.appearance().hair);
    // each id points to its own club
    const Player* found = w.db.player(q.id);
    REQUIRE(found);
    CHECK_EQ(found->clubId, *copy);
    const Player* orig = w.db.player(p.id);
    REQUIRE(orig);
    CHECK_EQ(orig->clubId, std::string("bra-palmeiras"));
  }
  CHECK(w.db.squad("bra-palmeiras").size() == original.size());
  // a second copy gets another id
  const auto copy2 = scenario::copyClub(w.db, "bra-palmeiras", "", &err);
  REQUIRE(copy2.has_value());
  CHECK(*copy2 != *copy);
  CHECK_EQ(w.db.club(*copy2)->name, std::string("Palmeiras (cópia)"));
  // into the scenario in Santos' place
  CHECK(scenario::replaceClub(s, bra, "bra-santos", *copy));
  CHECK_EQ(s.leagueOf(*copy), bra);
  CHECK(scenario::problems(w.db, s).empty());
}

TEST_CASE("cenário: divisões — níveis, zonas, regras e o que impede uma carreira") {
  ScWorld w("sc-divisions");
  REQUIRE(w.loaded);
  Scenario s = twoDivisions(w.db);
  const ScenarioLeague& a = s.leagues[0];
  const ScenarioLeague& b = s.leagues[1];
  CHECK_EQ(a.tier, 1);
  CHECK_EQ(b.tier, 2);
  CHECK(scenario::above(s, b.id) == &a);
  CHECK(scenario::above(s, a.id) == nullptr);
  CHECK_EQ(scenario::zoneUp(s, b), 4);  // the cup takes its best four (more than the two going up)
  CHECK_EQ(scenario::zoneUp(s, a), 0);
  const comp::Rules ra = scenario::leagueRules(s, a);
  CHECK_EQ(ra.relegated, 2);
  CHECK(ra.format == comp::Format::League);
  CHECK_EQ(ra.legs, 2);
  CHECK(ra.tieBreaks.back() == comp::TieBreak::Lots);
  CHECK_EQ(scenario::leagueRules(s, b).relegated, 0);
  // the cup's clubs: all of the first division and the best four of the second
  const std::vector<std::string> cupClubs = scenario::cupClubs(s, s.cups[0], scenario::strengthRanking(w.db));
  CHECK_EQ(cupClubs.size(), static_cast<size_t>(14));
  for (const std::string& id : a.clubs) CHECK(has(cupClubs, id));
  CHECK_EQ(scenario::cupKind(w.db, s, s.cups[0]), std::string("cup"));
  auto issues = scenario::problems(w.db, s);
  for (const std::string& p : issues) std::printf("    %s\n", p.c_str());
  CHECK(issues.empty());

  // too many going down
  Scenario bad = s;
  bad.leagues[0].relegated = 6;
  CHECK(anyProblem(scenario::problems(w.db, bad), "mais que a metade"));
  // relegation without a division below
  bad = s;
  bad.leagues[0].below.clear();
  CHECK(anyProblem(scenario::problems(w.db, bad), "sem ter uma divisão abaixo"));
  // a cycle
  bad = s;
  bad.leagues[1].below = bad.leagues[0].id;
  scenario::computeTiers(bad);
  CHECK(anyProblem(scenario::problems(w.db, bad), "ciclo"));
  // two leagues above the same one
  bad = s;
  ScenarioLeague c3 = scenario::newLeague(w.db, bad, "Série Bronze", "BRA");
  c3.clubs = {"eng-arsenal", "eng-chelsea"};
  c3.below = bad.leagues[1].id;
  bad.leagues.push_back(c3);
  CHECK(anyProblem(scenario::problems(w.db, bad), "duas ligas"));
  // a league of one club; a club without eleven players; a club in two leagues
  bad = s;
  ScenarioLeague tiny = scenario::newLeague(w.db, bad, "Liga Mínima", "ENG");
  tiny.clubs = {"eng-arsenal"};
  bad.leagues.push_back(tiny);
  CHECK(anyProblem(scenario::problems(w.db, bad), "pelo menos 2 clubes"));
  Club empty;
  empty.name = "Clube Sem Elenco";
  std::string err;
  const auto emptyId = w.db.createClub(empty, &err);
  REQUIRE(emptyId.has_value());
  bad = s;
  scenario::addClub(bad, bad.leagues[1].id, *emptyId);
  CHECK(anyProblem(scenario::problems(w.db, bad), "mínimo 11"));
  bad = s;
  bad.leagues[1].clubs.push_back(bad.leagues[0].clubs[0]);
  CHECK(anyProblem(scenario::problems(w.db, bad), "duas ligas"));
  // a competition asking for more clubs than a league has
  bad = s;
  bad.cups[0].sources[1].top = 30;
  CHECK(anyProblem(scenario::problems(w.db, bad), "pede os 30 melhores"));
  // removing a league: nobody keeps it below and the cups stop using it
  bad = s;
  scenario::removeLeague(bad, bad.leagues[1].id);
  CHECK(bad.leagues[0].below.empty());
  CHECK_EQ(bad.leagues[0].relegated, 0);
  CHECK_EQ(bad.cups[0].sources.size(), static_cast<size_t>(1));
  // no name
  bad = s;
  bad.name = "  ";
  CHECK(anyProblem(scenario::problems(w.db, bad), "nome ao cenário"));
}

TEST_CASE("cenário: salvar, listar, abrir e apagar; um cenário de versão mais nova não abre") {
  ScWorld w("sc-store");
  REQUIRE(w.loaded);
  ScenarioStore store(w.paths.scenarios());
  Scenario s = twoDivisions(w.db);
  s.description = "Teste de gravação";
  std::string err;
  REQUIRE(store.save(s, &err));
  CHECK(!s.id.empty());
  CHECK(!s.createdAt.empty());
  CHECK(store.exists(s.id));
  const auto listed = store.list();
  REQUIRE(listed.size() == static_cast<size_t>(1));
  const ScenarioSummary first = listed[0];
  CHECK_EQ(first.name, s.name);
  CHECK_EQ(first.leagues, 2);
  CHECK_EQ(first.clubs, 20);
  CHECK_EQ(first.cups, 1);
  CHECK(first.compatible);
  Scenario back;
  REQUIRE(store.load(s.id, back, &err));
  CHECK(scenarioToJson(back) == scenarioToJson(s));
  CHECK_EQ(back.leagues[1].tier, 2);  // derived again when read
  // a newer version is refused, and listed as such
  Json j = scenarioToJson(s);
  j["saveVersion"] = kScenarioSaveVersion + 1;
  Scenario newer;
  CHECK(!scenarioFromJson(j, newer, &err));
  CHECK(err.find("mais nova") != std::string::npos);
  REQUIRE(saveJsonFile(w.paths.scenarios() / "futuro.json", j, &err));
  bool refused = false;
  for (const ScenarioSummary& x : store.list())
    if (x.id == "futuro") refused = !x.compatible;
  CHECK(refused);
  REQUIRE(store.remove(s.id, &err));
  CHECK(!store.exists(s.id));
  CHECK(!store.load("../fora", back, &err));
}

TEST_CASE("carreira em cenário: duas divisões, temporada inteira, acesso e rebaixamento — o cenário salvo e os dados do jogo não mudam") {
  ScWorld w("sc-career");
  REQUIRE(w.loaded);
  const std::vector<std::string> gameLeague = w.db.league("bra-serie-a")->clubs;
  ScenarioStore store(w.paths.scenarios());
  Scenario s = twoDivisions(w.db);
  std::string err;
  REQUIRE(store.save(s, &err));
  const Json saved = scenarioToJson(s);
  // the strongest club of the second division: a career there
  const std::string club = tournament::bySeed(w.db, s.leagues[1].clubs).front();
  NewCareerOptions opt;
  opt.clubId = club;
  opt.managerName = "Treinador Teste";
  opt.scenario = s;
  CareerSave c;
  REQUIRE(createCareer(w.db, opt, c, &err));
  CHECK(career::inScenario(c));
  CHECK_EQ(c.leagueId, s.leagues[1].id);
  const comp::Competition* lg = c.league();
  REQUIRE(lg);
  CHECK_EQ(lg->name, std::string("Série Prata"));
  CHECK_EQ(lg->clubs.size(), static_cast<size_t>(10));
  CHECK_EQ(lg->rules.promoted, 4);  // the cup's four (two of them go up)
  CHECK_EQ(lg->rules.relegated, 0);
  // the season: the league and the scenario's cup, nothing of the game's universe
  CHECK_EQ(c.competitions.size(), static_cast<size_t>(2));
  const comp::Competition* cup = c.competition(s.cups[0].id);
  REQUIRE(cup);
  CHECK_EQ(cup->clubs.size(), static_cast<size_t>(14));
  CHECK(comp::takesPart(*cup, club));
  CHECK(c.competition(career::kNationalCupId) == nullptr);
  CHECK(c.competition(career::kInternationalCupId) == nullptr);
  CHECK(career::calendarClashes(c).empty());
  // the universe of the market: the scenario's twenty clubs
  CHECK_EQ(career::universeClubs(w.db, c).size(), static_cast<size_t>(20));
  CHECK_EQ(career::universeLeagues(w.db, c).size(), static_cast<size_t>(2));
  CHECK_EQ(career::universeLeagueOf(w.db, c, club), s.leagues[1].id);
  // saved and read back, the scenario comes with it
  Json j = careerToJson(c);
  CareerSave back;
  REQUIRE(careerFromJson(j, back, &err));
  CHECK_EQ(back.scenario.name, s.name);
  CHECK(careerToJson(back) == j);

  const int mine = playSeason(w.db, c);
  REQUIRE(career::seasonOver(c));
  CHECK(mine >= 18);
  const std::vector<std::string> before0 = c.scenario.leagues[0].clubs, before1 = c.scenario.leagues[1].clubs;
  REQUIRE(career::startNextSeason(w.db, c, &err));
  // the tables of both divisions, and the moves between them
  const std::vector<std::string>& order0 = c.lastOrder[s.leagues[0].id];
  const std::vector<std::string>& order1 = c.lastOrder[s.leagues[1].id];
  REQUIRE(order0.size() == static_cast<size_t>(10));
  REQUIRE(order1.size() == static_cast<size_t>(10));
  const ScenarioLeague& top = c.scenario.leagues[0];
  const ScenarioLeague& second = c.scenario.leagues[1];
  CHECK_EQ(top.clubs.size(), static_cast<size_t>(10));
  CHECK_EQ(second.clubs.size(), static_cast<size_t>(10));
  for (size_t i = 0; i < 2; ++i) {
    CHECK(has(top.clubs, order1[i]));       // the best two went up
    CHECK(has(second.clubs, order0[8 + i]));  // the last two went down
  }
  for (size_t i = 2; i < 10; ++i) CHECK(has(second.clubs, order1[i]));
  for (size_t i = 0; i < 8; ++i) CHECK(has(top.clubs, order0[i]));
  // the club: up when it finished in the first two
  const bool promoted = order1[0] == club || order1[1] == club;
  CHECK_EQ(c.leagueId, promoted ? s.leagues[0].id : s.leagues[1].id);
  std::printf("  %s: %s (%d jogos)\n", club.c_str(), promoted ? "subiu para a Série Ouro" : "continua na Série Prata", mine);
  bool told = false;
  for (const InboxMessage& m : c.inbox) told = told || m.subject == "Acessos e rebaixamentos";
  CHECK(told);
  // the next season in the club's league, with the clubs that moved
  const comp::Competition* next = c.league();
  REQUIRE(next);
  CHECK_EQ(next->id, c.leagueId);
  for (const std::string& id : c.scenario.league(c.leagueId)->clubs) CHECK(comp::takesPart(*next, id));
  CHECK(c.competition(s.cups[0].id) != nullptr);
  CHECK(career::calendarClashes(c).empty());
  CHECK(c.scenario.leagues[0].clubs != before0);
  CHECK(c.scenario.leagues[1].clubs != before1);
  // the scenario's file and the game's data did not change
  Scenario file;
  REQUIRE(store.load(s.id, file, &err));
  CHECK(scenarioToJson(file) == saved);
  CHECK(w.db.league("bra-serie-a")->clubs == gameLeague);
}

TEST_CASE("carreira em cenário: uma liga criada com clubes de três países ao lado de uma liga e das copas importadas — quem já joga em outra liga fica nela, e a temporada se joga até o fim") {
  ScWorld w("sc-import");
  REQUIRE(w.loaded);
  const std::vector<std::string> game = w.db.league("bra-serie-a")->clubs;
  Scenario s = scenario::blank("Ligas misturadas");
  s.leagues.push_back(scenario::newLeague(w.db, s, "Liga dos Amigos", "BRA"));
  const std::string own = s.leagues[0].id;
  const std::vector<std::string> brazilians = {"bra-flamengo", "bra-palmeiras", "bra-santos"};
  for (const std::string& id : brazilians) CHECK_EQ(scenario::addClub(s, own, id), std::string());
  for (const char* id : {"eng-arsenal", "eng-chelsea", "esp-racing-santander"}) CHECK_EQ(scenario::addClub(s, own, id), std::string());

  // the game's league beside it: the three that play in the player's stay there
  std::vector<std::string> kept;
  const ScenarioLeague brought = scenario::importLeague(w.db, s, "bra-serie-a", &kept);
  CHECK_EQ(brought.origin, std::string("bra-serie-a"));
  CHECK_EQ(brought.clubs.size(), game.size() - brazilians.size());
  CHECK_EQ(kept.size(), brazilians.size());
  for (const std::string& id : game) {
    const bool stays = has(brazilians, id);
    CHECK_EQ(has(kept, id), stays);
    CHECK_EQ(has(brought.clubs, id), !stays);
  }
  s.leagues.push_back(brought);
  // once more: its own id, and nobody left to bring
  kept.clear();
  const ScenarioLeague again = scenario::importLeague(w.db, s, "bra-serie-a", &kept);
  CHECK(again.id != brought.id);
  CHECK(again.clubs.empty());
  CHECK_EQ(kept.size(), game.size());
  CHECK(scenario::importLeague(w.db, s, "liga-que-nao-existe").id.empty());

  // the game's cups, played by the scenario's clubs: the national one by those
  // of both leagues of the country, the international one by the best of them
  scenario::computeTiers(s);
  for (const auto& [origin, title] : scenario::gameCups(w.db, s)) {
    CHECK(!title.empty());
    s.cups.push_back(scenario::importCup(w.db, s, origin));
  }
  REQUIRE(s.cups.size() == static_cast<size_t>(2));
  const std::vector<std::string> national = scenario::cupClubs(s, s.cups[0], scenario::strengthRanking(w.db));
  CHECK_EQ(national.size(), static_cast<size_t>(s.clubCount()));
  CHECK(has(national, "eng-arsenal"));
  CHECK(scenario::cupClubs(s, s.cups[1], scenario::strengthRanking(w.db)).size() >= 2);
  CHECK(scenario::importCup(w.db, s, "copa-que-nao-existe").id.empty());
  const auto issues = scenario::problems(w.db, s);
  for (const std::string& p : issues) std::printf("    %s\n", p.c_str());
  REQUIRE(issues.empty());

  // a career in the player's league, a whole season
  NewCareerOptions opt;
  opt.clubId = "eng-arsenal";
  opt.managerName = "Treinador Teste";
  opt.scenario = s;
  CareerSave c;
  std::string err;
  const bool created = createCareer(w.db, opt, c, &err);
  if (!created) std::printf("    %s\n", err.c_str());
  REQUIRE(created);
  CHECK_EQ(c.leagueId, own);
  CHECK_EQ(career::universeLeagues(w.db, c).size(), static_cast<size_t>(2));
  CHECK(career::calendarClashes(c).empty());
  const int mine = playSeason(w.db, c);
  REQUIRE(career::seasonOver(c));
  CHECK(mine >= 10);
  for (const comp::Competition& k : c.competitions) {
    CHECK(k.finished);
    CHECK(comp::takesPart(k, k.champion));
    std::printf("    %s: %s (%d clubes)\n", k.name.c_str(), k.champion.c_str(), static_cast<int>(k.clubs.size()));
  }
  // the next season has the same leagues: nobody goes up or down without divisions
  REQUIRE(career::startNextSeason(w.db, c, &err));
  CHECK(c.scenario.league(own)->clubs == s.leagues[0].clubs);
  CHECK(c.scenario.league(brought.id)->clubs == brought.clubs);
  // and the game's league is as it was
  CHECK(w.db.league("bra-serie-a")->clubs == game);
  CHECK_EQ(w.db.club("bra-flamengo")->leagueId, std::string("bra-serie-a"));
}

TEST_CASE("carreira em cenário: um clube copiado substitui um da liga e a carreira começa com ele") {
  ScWorld w("sc-copy-career");
  REQUIRE(w.loaded);
  Scenario s = scenario::fromGame(w.db, "Com o meu clube");
  std::string err;
  const auto copy = scenario::copyClub(w.db, "bra-flamengo", "Flamengo do Futuro", &err);
  REQUIRE(copy.has_value());
  const std::string bra = s.leagueOf("bra-vasco");
  REQUIRE(scenario::replaceClub(s, bra, "bra-vasco", *copy));
  REQUIRE(scenario::problems(w.db, s).empty());
  NewCareerOptions opt;
  opt.clubId = *copy;
  opt.managerName = "Treinador Teste";
  opt.scenario = s;
  CareerSave c;
  const bool created = createCareer(w.db, opt, c, &err);
  if (!created) std::printf("    %s\n", err.c_str());
  REQUIRE(created);
  CHECK_EQ(c.clubId, *copy);
  CHECK_EQ(c.leagueId, bra);
  CHECK_EQ(c.squad.size(), w.db.squad(*copy).size());
  const comp::Competition* lg = c.league();
  REQUIRE(lg);
  CHECK(comp::takesPart(*lg, *copy));
  CHECK(!comp::takesPart(*lg, "bra-vasco"));
  CHECK(lg->rules.promoted > 0);  // the international cup's places
  // the scenario's cups of the club's world: its country's national cup and
  // the international cup (the other countries' cups are not played)
  bool national = false;
  int cups = 0, international = 0;
  for (const comp::Competition& k : c.competitions) {
    if (k.kind == "cup" && comp::takesPart(k, *copy)) national = true;
    cups += k.kind == "cup" ? 1 : 0;
    international += k.kind == "international" ? 1 : 0;
  }
  CHECK(national);
  CHECK_EQ(cups, 1);
  CHECK_EQ(international, 1);
  CHECK_EQ(c.competitions.size(), static_cast<size_t>(3));
  const auto clubs = career::universeClubs(w.db, c);
  CHECK(has(clubs, *copy));
  CHECK(!has(clubs, "bra-vasco"));
  CHECK(career::calendarClashes(c).empty());
  // a club outside the scenario's leagues cannot start a career in it
  NewCareerOptions out = opt;
  out.clubId = "bra-vasco";
  CareerSave none;
  CHECK(!createCareer(w.db, out, none, &err));
  CHECK(err.find("cenário") != std::string::npos);
  // a scenario with problems cannot either
  NewCareerOptions broken = opt;
  broken.scenario.leagues[0].relegated = 3;  // no division below
  CHECK(!createCareer(w.db, broken, none, &err));
  CHECK(err.find("pendências") != std::string::npos);
}
