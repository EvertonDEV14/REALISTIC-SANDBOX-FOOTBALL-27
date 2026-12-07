#include <map>
#include <set>

#include "TestFramework.hpp"
#include "career/CareerStore.hpp"
#include "career/Fixtures.hpp"
#include "leagues/Database.hpp"

using namespace rsf;

TEST_CASE("calendário: turno e returno completos") {
  std::vector<std::string> clubs;
  for (int i = 0; i < 20; ++i) clubs.push_back("c" + std::to_string(i));
  Date start{2026, 8, 21}, end{2027, 5, 30};
  auto fx = generateDoubleRoundRobin(clubs, 7, start, end);
  CHECK_EQ(fx.size(), static_cast<size_t>(380));
  std::map<std::string, int> games, home;
  std::set<std::string> pairs;
  std::map<int, std::set<std::string>> perRound;
  for (const auto& f : fx) {
    CHECK(f.homeId != f.awayId);
    games[f.homeId]++;
    games[f.awayId]++;
    home[f.homeId]++;
    CHECK(pairs.insert(f.homeId + ">" + f.awayId).second);  // each ordered pair once
    CHECK(perRound[f.round].insert(f.homeId).second);
    CHECK(perRound[f.round].insert(f.awayId).second);
    CHECK(!(f.date < start) && !(end < f.date));
  }
  for (const auto& c : clubs) {
    CHECK_EQ(games[c], 38);
    CHECK_EQ(home[c], 19);
  }
  CHECK_EQ(perRound.size(), static_cast<size_t>(38));
  CHECK_EQ(fx.front().date.iso(), std::string("2026-08-21"));
  // Rounds are in chronological order.
  for (size_t i = 1; i < fx.size(); ++i)
    if (fx[i].round > fx[i - 1].round) CHECK(fx[i - 1].date < fx[i].date);
  // Odd number of clubs uses byes.
  clubs.pop_back();
  auto odd = generateDoubleRoundRobin(clubs, 1, start, end);
  CHECK_EQ(odd.size(), static_cast<size_t>(19 * 18));
}

TEST_CASE("carreira: criação, salvamento e carregamento") {
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("career");
  Database db;
  std::string err;
  REQUIRE(db.loadAll(paths, &err));
  NewCareerOptions opt;
  opt.clubId = "eng-arsenal";
  opt.managerName = "Treinador Teste";
  CareerSave c;
  REQUIRE(createCareer(db, opt, c, &err));
  CHECK_EQ(c.leagueId, std::string("eng-premier-league"));
  CHECK_EQ(c.fixtures.size(), static_cast<size_t>(380));
  CHECK_EQ(c.clubFixtures().size(), static_cast<size_t>(38));
  CHECK_EQ(c.table.size(), static_cast<size_t>(20));
  CHECK(c.currentDate < c.seasonStart);
  CHECK_EQ(c.seasonStart.iso(), std::string("2026-08-21"));
  CHECK(c.unreadCount() >= 3);
  CHECK(c.nextFixture() != nullptr);
  CHECK(!c.objective.empty());
  CHECK(c.finances.transferBudget > 0);
  CHECK_EQ(c.squad.size(), db.squad("eng-arsenal").size());
  CHECK(c.clubPosition(db) >= 1);

  CareerStore store(paths);
  REQUIRE(store.save(c, &err));
  auto list = store.list();
  REQUIRE(list.size() == 1u);
  CHECK_EQ(list[0].id, c.id);
  CHECK(store.latest().has_value());
  CareerSave loaded;
  REQUIRE(store.load(c.id, loaded, &err));
  CHECK_EQ(loaded.fixtures.size(), c.fixtures.size());
  CHECK_EQ(loaded.inbox.size(), c.inbox.size());
  CHECK_EQ(loaded.squad.size(), c.squad.size());
  CHECK_EQ(loaded.managerName, std::string("Treinador Teste"));
  CHECK(loaded.squad.front().attributes == c.squad.front().attributes);

  // Saves written by a newer version are listed as incompatible and never loaded.
  Json future = careerToJson(c);
  future["id"] = "career-futuro";
  future["saveVersion"] = 99;
  REQUIRE(saveJsonFile(paths.careers() / "career-futuro.json", future, &err));
  CareerSave none;
  CHECK(!store.load("career-futuro", none, &err));
  bool flagged = false;
  for (const auto& s : store.list())
    if (s.id == "career-futuro") flagged = !s.compatible;
  CHECK(flagged);
  // Old saves (no version) are migrated with a backup.
  Json old = careerToJson(c);
  old["id"] = "career-antiga";
  old.erase("saveVersion");
  old.erase("inbox");
  REQUIRE(saveJsonFile(paths.careers() / "career-antiga.json", old, &err));
  CareerSave migrated;
  CHECK(store.load("career-antiga", migrated, &err));
  CHECK(std::filesystem::exists(paths.careers() / "career-antiga.json.v0.bak"));
  CHECK(!store.load("../fora", none, &err));
  CHECK(store.remove(c.id, &err));
  std::filesystem::remove_all(paths.saves);
}

TEST_CASE("carreira: clube sem liga é recusado") {
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("career2");
  Database db;
  std::string err;
  REQUIRE(db.loadAll(paths, &err));
  Club nc;
  nc.name = "Avulso";
  auto id = db.createClub(nc, &err);
  REQUIRE(id.has_value());
  NewCareerOptions opt;
  opt.clubId = *id;
  opt.managerName = "X";
  CareerSave c;
  CHECK(!createCareer(db, opt, c, &err));
  CHECK(!err.empty());
  CHECK_EQ(boardObjectiveFor(1, 20), std::string("Brigar pelo título"));
  CHECK_EQ(boardObjectiveFor(19, 20), std::string("Evitar o rebaixamento"));
  std::filesystem::remove_all(paths.saves);
}
