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

TEST_CASE("banco: estádios editados, criados, restaurados e excluídos") {
  AppPaths paths = testPaths("stadiums");
  std::string err, customId, freeId;
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    const Stadium* m = db.stadium("bra-maracana");
    REQUIRE(m != nullptr);
    CHECK(!m->custom);
    CHECK(!db.isStadiumModified("bra-maracana"));
    auto users = db.clubsAtStadium("bra-maracana");
    REQUIRE(users.size() >= 1);
    for (size_t i = 1; i < users.size(); ++i) CHECK(users[i - 1]->name <= users[i]->name);  // sorted by name
    CHECK(db.clubsAtStadium("").empty());

    Stadium s = *m;
    s.name = "Maracanã Editado";
    s.layout.size = "large";
    s.layout.roof = "open";
    s.layout.clubSeats = false;
    s.layout.seatColor = Rgb{10, 20, 30};
    REQUIRE(db.saveStadium(s, &err));
    CHECK(db.isStadiumModified("bra-maracana"));
    CHECK(!db.stadium("bra-maracana")->custom);  // an edited original stays an original

    Stadium n;
    n.id = db.makeStadiumId("Arena Nova");
    n.name = "Arena Nova";
    n.country = "BRA";
    n.capacity = 12000;
    CHECK_EQ(n.id, std::string("custom-arena-nova"));
    REQUIRE(db.saveStadium(n, &err));
    customId = n.id;
    REQUIRE(db.stadium(customId) != nullptr);
    CHECK(db.stadium(customId)->custom);
    CHECK(!db.isStadiumModified(customId));  // created, not an edited original
    CHECK(db.makeStadiumId("Arena Nova") != customId);

    Stadium unused;
    unused.id = db.makeStadiumId("Estádio Livre");
    unused.name = "Estádio Livre";
    unused.country = "BRA";
    REQUIRE(db.saveStadium(unused, &err));
    freeId = unused.id;

    Stadium nameless;
    nameless.id = "custom-sem-nome";
    CHECK(!db.saveStadium(nameless, &err));  // a name is required

    Club c;
    c.name = "Clube da Arena";
    c.shortName = "CDA";
    c.country = "BRA";
    c.stadiumId = customId;
    auto cid = db.createClub(c, &err);
    REQUIRE(cid.has_value());
    CHECK_EQ(db.clubsAtStadium(customId).size(), static_cast<size_t>(1));
    err.clear();
    CHECK(!db.deleteCustomStadium(customId, &err));  // still the home of a club
    CHECK(err.find("Clube da Arena") != std::string::npos);
    CHECK(!db.deleteCustomStadium("bra-maracana", &err));  // originals are never deleted
    CHECK(db.deleteCustomStadium(freeId, &err));
    CHECK(db.stadium(freeId) == nullptr);
  }
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    CHECK(db.warnings().empty());
    const Stadium* m = db.stadium("bra-maracana");
    REQUIRE(m != nullptr);
    CHECK_EQ(m->name, std::string("Maracanã Editado"));
    CHECK_EQ(m->layout.size, std::string("large"));
    CHECK_EQ(m->layout.roof, std::string("open"));
    CHECK(!m->layout.clubSeats);
    CHECK(m->layout.seatColor == (Rgb{10, 20, 30}));
    CHECK(db.isStadiumModified("bra-maracana"));
    REQUIRE(db.stadium(customId) != nullptr);
    CHECK(db.stadium(customId)->custom);
    CHECK(db.stadium(freeId) == nullptr);

    CHECK(db.restoreStadium("bra-maracana", &err));
    CHECK_EQ(db.stadium("bra-maracana")->name, std::string("Maracanã"));
    CHECK(db.stadium("bra-maracana")->layout.clubSeats);
    CHECK(!db.isStadiumModified("bra-maracana"));
    CHECK(!db.restoreStadium(customId, &err));  // nothing original to go back to

    // deleting the club also removes the stadium created only for it
    REQUIRE(db.customClubs().size() == 1);
    CHECK(db.deleteCustomClub(db.customClubs().front()->id, &err));
    CHECK(db.stadium(customId) == nullptr);
  }
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    CHECK_EQ(db.stadium("bra-maracana")->name, std::string("Maracanã"));
    CHECK(!db.isStadiumModified("bra-maracana"));
    CHECK(db.stadium(customId) == nullptr);
    CHECK(db.customClubs().empty());
  }
  std::filesystem::remove_all(paths.saves);
}
