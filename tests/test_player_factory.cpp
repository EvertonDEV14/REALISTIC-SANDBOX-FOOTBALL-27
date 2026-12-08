#include <algorithm>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "core/Paths.hpp"
#include "customization/SquadActions.hpp"
#include "leagues/Database.hpp"
#include "players/HairPaint.hpp"
#include "players/PlayerFactory.hpp"
#include "players/RatingModel.hpp"

using namespace rsf;

namespace {

Player withPos(Pos p, int number = 0) {
  Player out;
  out.positions = {p};
  out.number = number;
  return out;
}

size_t countLine(const std::vector<Pos>& v, Line l) {
  return static_cast<size_t>(std::count_if(v.begin(), v.end(), [l](Pos p) { return posLine(p) == l; }));
}

}  // namespace

TEST_CASE("jogadores: atributos gerados por posição e nível") {
  const RatingModel& rm = ratingModel();
  for (int i = 0; i < kPosCount; ++i) {
    Pos pos = posAt(i);
    for (int target : {45, 60, 75, 88}) {
      uint32_t seed = 1234u + static_cast<uint32_t>(i);
      Attributes a = profileAttributes(pos, target, seed);
      CHECK(std::abs(rm.overall(a, pos) - target) <= 1);
      CHECK(a == profileAttributes(pos, target, seed));  // same seed, same player
    }
  }
  Attributes st = profileAttributes(Pos::ST, 80, 7);
  CHECK(st.get(Attr::Finishing) > st.get(Attr::Tackling));
  CHECK(st.get(Attr::GkDiving) < 20);
  CHECK(st.get(Attr::GkReflexes) < 20);
  Attributes cb = profileAttributes(Pos::CB, 80, 7);
  CHECK(cb.get(Attr::Marking) > cb.get(Attr::Finishing));
  Attributes gk = profileAttributes(Pos::GK, 80, 7);
  CHECK(gk.get(Attr::GkReflexes) > gk.get(Attr::Finishing) + 20);
  CHECK(!(profileAttributes(Pos::ST, 80, 8) == st));  // another seed varies the details
}

TEST_CASE("jogadores: posições que faltam, números livres e genéricos") {
  std::vector<Pos> need = missingSquadPositions({});
  CHECK_EQ(need.size(), static_cast<size_t>(kFullSquadSize));
  CHECK_EQ(countLine(need, Line::Goalkeeper), static_cast<size_t>(2));
  CHECK_EQ(countLine(need, Line::Defense), static_cast<size_t>(6));
  CHECK_EQ(countLine(need, Line::Midfield), static_cast<size_t>(6));
  CHECK_EQ(countLine(need, Line::Attack), static_cast<size_t>(4));

  // one keeper and two centre backs: the gaps are the other keeper, the full
  // backs and one more centre back
  std::vector<Player> squad{withPos(Pos::GK, 1), withPos(Pos::CB, 3), withPos(Pos::CB, 4)};
  need = missingSquadPositions(squad);
  CHECK_EQ(need.size(), static_cast<size_t>(kFullSquadSize - 3));
  CHECK_EQ(countLine(need, Line::Goalkeeper), static_cast<size_t>(1));
  CHECK_EQ(countLine(need, Line::Defense), static_cast<size_t>(4));
  CHECK(std::count(need.begin(), need.end(), Pos::RB) == 1);
  CHECK(std::count(need.begin(), need.end(), Pos::LB) == 2);
  CHECK(std::count(need.begin(), need.end(), Pos::CB) == 1);

  // numbers: keepers try 1, 12 and 23; the others the smallest free from 2
  CHECK_EQ(freeShirtNumber(squad, Pos::GK), 12);
  CHECK_EQ(freeShirtNumber(squad, Pos::ST), 2);
  squad.push_back(withPos(Pos::RB, 2));
  CHECK_EQ(freeShirtNumber(squad, Pos::ST), 5);

  Player g = makeGenericPlayer("generico-3-teste", 3, Pos::CM, 70, "BRA", 8);
  CHECK_EQ(g.name, std::string("Genérico 3"));
  CHECK(g.custom);
  CHECK(isGenericPlayer(g));
  CHECK(g.source.find("fictício") != std::string::npos);
  CHECK(!g.birthDate.has_value());
  CHECK(!g.look.custom);  // generated look from the id
  CHECK_EQ(g.number, 8);
  CHECK(std::abs(g.overall() - 70) <= 1);
  CHECK(g.heightCm >= 170 && g.heightCm <= 195);
  Player named = g;
  named.name = "Genérico Silva";
  CHECK(!isGenericPlayer(named));

  std::vector<Player> levels{g, makeGenericPlayer("generico-4-teste", 4, Pos::ST, 80, "BRA", 9)};
  CHECK(std::abs(squadLevel(levels) - 75) <= 1);
  CHECK_EQ(squadLevel({}), 0);
}

TEST_CASE("banco: elenco montado no editor persiste (genéricos, criados, aparência)") {
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("squad-editor");
  std::string err, clubId, editedId, newId, removedId;
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    Club c;
    c.name = "Clube do Elenco";
    c.shortName = "CDE";
    c.country = "BRA";
    auto id = db.createClub(c, &err);
    REQUIRE(id.has_value());
    clubId = *id;
    CHECK(db.squad(clubId).empty());

    CHECK_EQ(completeSquad(db, clubId, &err), kFullSquadSize);
    const std::vector<Player>& sq = db.squad(clubId);
    REQUIRE(sq.size() == static_cast<size_t>(kFullSquadSize));
    std::set<int> numbers;
    std::set<std::string> ids;
    for (const Player& p : sq) {
      CHECK(isGenericPlayer(p));
      CHECK(p.number > 0);
      numbers.insert(p.number);
      ids.insert(p.id);
    }
    CHECK_EQ(numbers.size(), sq.size());
    CHECK_EQ(ids.size(), sq.size());
    CHECK_EQ(completeSquad(db, clubId, &err), 0);  // nothing missing any more

    // edit a generic player: new name and a painted hair layer
    std::vector<Player> edit = db.squad(clubId);
    Player& p = edit[3];
    editedId = p.id;
    p.name = "Craque Inventado";
    p.look = p.appearance();
    p.look.custom = true;
    HairLayer layer;
    layer.name = "Mechas";
    hairpaint::ensureMask(layer.mask);
    hairpaint::dab(layer.mask, 32, 2, hairpaint::Stroke{});
    p.look.hairLayers.push_back(layer);
    // and a player created by hand
    Player n;
    n.id = db.makePlayerId("Novo Atacante");
    n.name = "Novo Atacante";
    n.nationality = "BRA";
    n.positions = {Pos::ST, Pos::RW};
    n.number = 77;
    n.custom = true;
    n.attributes = profileAttributes(Pos::ST, 77, 5);
    newId = n.id;
    edit.push_back(n);
    REQUIRE(db.saveSquad(clubId, edit, &err));
    CHECK(db.isCustom(clubId));

    // only players created in the editor can be removed
    CHECK(!removeCustomPlayer(db, "pedro-1997", &err));
    CHECK(db.player("pedro-1997") != nullptr);
    removedId = db.squad(clubId).front().id;
    CHECK(removeCustomPlayer(db, removedId, &err));
    CHECK(db.player(removedId) == nullptr);
    CHECK(!removeCustomPlayer(db, "nao-existe", &err));
    CHECK_EQ(db.squad(clubId).size(), static_cast<size_t>(kFullSquadSize));
  }
  {
    Database db;
    REQUIRE(db.loadAll(paths, &err));
    CHECK_EQ(db.squad(clubId).size(), static_cast<size_t>(kFullSquadSize));
    CHECK(db.player(removedId) == nullptr);
    const Player* p = db.player(editedId);
    REQUIRE(p != nullptr);
    CHECK_EQ(p->name, std::string("Craque Inventado"));
    CHECK(p->look.custom);
    REQUIRE(p->look.hairLayers.size() == 1);
    CHECK(!hairpaint::isEmpty(p->look.hairLayers[0].mask));
    const Player* n = db.player(newId);
    REQUIRE(n != nullptr);
    CHECK(n->custom);
    CHECK_EQ(n->number, 77);
    CHECK(n->playsAt(Pos::RW));
    CHECK(std::abs(n->overall() - 77) <= 1);
    // the club's next generic player continues the numbering
    std::vector<Player> sq = db.squad(clubId);
    sq.erase(std::remove_if(sq.begin(), sq.end(), [](const Player& q) { return q.isGoalkeeper(); }), sq.end());
    REQUIRE(db.saveSquad(clubId, sq, &err));
    CHECK_EQ(completeSquad(db, clubId, &err), 2);
    int keepers = 0;
    for (const Player& q : db.squad(clubId))
      if (q.isGoalkeeper()) {
        ++keepers;
        CHECK(q.name == "Genérico 19" || q.name == "Genérico 20");
      }
    CHECK_EQ(keepers, 2);
  }
}
