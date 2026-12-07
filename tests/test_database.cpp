#include <set>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "players/RatingModel.hpp"
#include "teams/Formation.hpp"

using namespace rsf;

namespace {
AppPaths testPaths(const std::string& name) {
  AppPaths p;
  p.root = rsftest::root();
  p.saves = rsftest::tempDir(name);
  return p;
}
}  // namespace

TEST_CASE("banco: carrega ligas, clubes e jogadores sem avisos") {
  AppPaths paths = testPaths("db");
  Database db;
  std::string err;
  REQUIRE(db.loadAll(paths, &err));
  for (const auto& w : db.warnings()) std::printf("    aviso: %s\n", w.c_str());
  CHECK(db.warnings().empty());
  CHECK_EQ(db.leagues().size(), static_cast<size_t>(3));
  CHECK_EQ(db.allClubs().size(), static_cast<size_t>(60));
  CHECK_EQ(db.playerCount(), static_cast<size_t>(1700));
  for (const auto& l : db.leagues()) {
    CHECK_EQ(l.clubs.size(), static_cast<size_t>(20));
    CHECK(l.seasonStart.has_value() && l.seasonEnd.has_value());
    for (const auto& id : l.promoted) CHECK(std::find(l.clubs.begin(), l.clubs.end(), id) != l.clubs.end());
  }
  CHECK(db.club("bra-flamengo") != nullptr);
  CHECK(db.club("bra-remo") != nullptr);
  CHECK(db.club("eng-coventry-city") != nullptr);
  CHECK(db.club("esp-racing-santander") != nullptr);
  std::set<std::string> ids;
  for (const Club* c : db.allClubs()) {
    CHECK(!c->custom);
    CHECK(c->kitByType(KitType::Home) && c->kitByType(KitType::Away) && c->goalkeeperKit());
    CHECK(db.stadium(c->stadiumId) != nullptr);
    CHECK(db.country(c->country) != nullptr);
    const auto& sq = db.squad(c->id);
    CHECK(sq.size() >= 18);
    int gks = 0;
    for (const auto& p : sq) {
      CHECK(ids.insert(p.id).second);
      CHECK(db.country(p.nationality) != nullptr);
      int ovr = p.overall();
      CHECK(ovr >= 40 && ovr <= 95);
      if (p.isGoalkeeper()) ++gks;
    }
    CHECK(gks >= 2);
  }
  std::filesystem::remove_all(paths.saves);
}

TEST_CASE("banco: força dos clubes é plausível") {
  AppPaths paths = testPaths("strength");
  Database db;
  std::string err;
  REQUIRE(db.loadAll(paths, &err));
  auto rm = clubStrength(db.squad("esp-real-madrid"));
  auto remo = clubStrength(db.squad("bra-remo"));
  CHECK(rm.ovr >= 82);
  CHECK(rm.ovr > remo.ovr);
  CHECK(rm.stars >= 4.5f);
  for (const Club* c : db.allClubs()) {
    auto t = clubStrength(db.squad(c->id));
    CHECK(t.ovr >= 60 && t.ovr <= 90);
    CHECK(t.att > 0 && t.mid > 0 && t.def > 0);
  }
  std::filesystem::remove_all(paths.saves);
}

TEST_CASE("banco: edições do usuário persistem e podem ser desfeitas") {
  AppPaths paths = testPaths("override");
  std::string err;
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    Club c = *db.club("bra-flamengo");
    c.name = "Flamengo Editado";
    c.crestImage = "media/crests/teste.png";
    REQUIRE(db.saveClub(c, &err));
    auto squad = db.squad("bra-flamengo");
    REQUIRE(!squad.empty());
    squad[0].name = "Goleiro Editado";
    Player novo;
    novo.id = db.makePlayerId("Novo Jogador");
    novo.name = novo.shortName = novo.fullName = "Novo Jogador";
    novo.nationality = "BRA";
    novo.positions = {Pos::ST};
    novo.custom = true;
    squad.push_back(novo);
    REQUIRE(db.saveSquad("bra-flamengo", squad, &err));
    CHECK(db.player(novo.id) != nullptr);
    Club nc;
    nc.name = "Clube Criado";
    nc.shortName = "CCR";
    nc.country = "BRA";
    auto id = db.createClub(nc, &err);
    REQUIRE(id.has_value());
    CHECK(db.isCustom(*id));
  }
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    CHECK(db.warnings().empty());
    CHECK_EQ(db.club("bra-flamengo")->name, std::string("Flamengo Editado"));
    CHECK_EQ(db.club("bra-flamengo")->crestImage, std::string("media/crests/teste.png"));
    CHECK(db.isModified("bra-flamengo"));
    CHECK_EQ(db.squad("bra-flamengo").front().name, std::string("Goleiro Editado"));
    CHECK_EQ(db.customClubs().size(), static_cast<size_t>(1));
    CHECK_EQ(db.allClubs().size(), static_cast<size_t>(61));
    std::string customId = db.customClubs().front()->id;
    CHECK(db.restoreClub("bra-flamengo", &err));
    CHECK_EQ(db.club("bra-flamengo")->name, std::string("Flamengo"));
    CHECK(!db.isModified("bra-flamengo"));
    CHECK(!db.deleteCustomClub("bra-flamengo", &err));  // registered clubs cannot be deleted
    CHECK(db.deleteCustomClub(customId, &err));
  }
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    CHECK_EQ(db.club("bra-flamengo")->name, std::string("Flamengo"));
    CHECK(db.customClubs().empty());
    CHECK_EQ(db.playerCount(), static_cast<size_t>(1700));
  }
  std::filesystem::remove_all(paths.saves);
}

TEST_CASE("formações: estrutura e escalação automática") {
  CHECK_EQ(formations().size(), static_cast<size_t>(8));
  for (const auto& f : formations()) {
    int gk = 0;
    for (const auto& s : f.slots) {
      if (s.pos == Pos::GK) ++gk;
      CHECK(s.x >= 0.0f && s.x <= 1.0f && s.y >= 0.0f && s.y <= 1.0f);
    }
    CHECK_EQ(gk, 1);
  }
  AppPaths paths = testPaths("lineup");
  Database db;
  std::string err;
  REQUIRE(db.loadAll(paths, &err));
  for (const Club* c : db.allClubs()) {
    const auto& sq = db.squad(c->id);
    for (const auto& f : formations()) {
      Lineup l = autoLineup(sq, f);
      std::set<int> used;
      for (int i = 0; i < 11; ++i) {
        REQUIRE(l.starters[i] >= 0);
        CHECK(used.insert(l.starters[i]).second);
      }
      CHECK(sq[l.starters[0]].isGoalkeeper());
      CHECK(l.bench.size() <= 9u);
      CHECK_EQ(11 + l.bench.size() + l.reserves.size(), sq.size());
      if (!l.bench.empty()) CHECK(sq[l.bench[0]].isGoalkeeper());
    }
  }
  CHECK_EQ(starsForOverall(83), 5.0f);
  CHECK_EQ(starsForOverall(74), 3.5f);
  std::filesystem::remove_all(paths.saves);
}
