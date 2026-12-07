#include "TestFramework.hpp"
#include "core/Json.hpp"
#include "players/Player.hpp"
#include "players/RatingModel.hpp"

using namespace rsf;

TEST_CASE("modelo de avaliação: JSON idêntico aos padrões compilados") {
  Json j;
  std::string err;
  REQUIRE(loadJsonFile(rsftest::root() / "data" / "rules" / "rating_model.json", j, &err));
  RatingModel fromFile;
  REQUIRE(fromFile.loadJson(j, &err));
  std::string diff;
  CHECK(fromFile.sameAs(RatingModel{}, &diff));
  if (!diff.empty()) std::printf("    diferença: %s\n", diff.c_str());
}

TEST_CASE("modelo de avaliação: pesos somam 100 e faixas cobrem 1..99") {
  RatingModel m;
  for (int i = 0; i < kPosCount; ++i) {
    int total = 0;
    for (const auto& w : m.position(posAt(i)).weights) total += w.w100;
    CHECK_EQ(total, 100);
  }
  for (bool gk : {false, true}) {
    CHECK_EQ(m.faces(gk).size(), static_cast<size_t>(6));
    for (const auto& f : m.faces(gk)) {
      int total = 0;
      for (const auto& w : f.weights) total += w.w100;
      CHECK_EQ(total, 100);
    }
  }
  for (int ovr = 1; ovr <= 99; ++ovr) CHECK(!m.bandLabel(ovr).empty());
  CHECK_EQ(m.bandLabel(91), std::string("Excepcional"));
  CHECK_EQ(m.bandLabel(45), std::string("Iniciante"));
  CHECK_EQ(m.position(Pos::RB).shortLabel, std::string("LD"));
}

TEST_CASE("modelo de avaliação: cálculo exato com arredondamento") {
  RatingModel m;
  Attributes a;
  for (int i = 0; i < kAttrCount; ++i) a.set(attrAt(i), 70);
  for (int i = 0; i < kPosCount; ++i) CHECK_EQ(m.overall(a, posAt(i)), 70);
  a.set(Attr::GkDiving, 82);
  a.set(Attr::GkHandling, 81);
  a.set(Attr::GkKicking, 71);
  a.set(Attr::GkReflexes, 79);
  a.set(Attr::GkPositioning, 85);
  a.set(Attr::Reactions, 81);
  // 82*21 + 81*21 + 71*5 + 79*23 + 85*21 + 81*9 = 8109 -> (8109+50)/100 = 81
  CHECK_EQ(m.overall(a, Pos::GK), 81);
  Attributes low;
  for (int i = 0; i < kAttrCount; ++i) low.set(attrAt(i), 0);  // clamps to 1
  CHECK_EQ(m.overall(low, Pos::ST), 1);
  // Exactly .5 rounds up: weights 45/55 on 50/51 -> 50.55 -> 51 ; 49/50 -> 49.55 -> 50
  Attributes p;
  p.set(Attr::Acceleration, 49);
  p.set(Attr::SprintSpeed, 50);
  CHECK_EQ(m.faceStat(p, 0, false), 50);
}

TEST_CASE("jogador: JSON ida e volta preserva campos desconhecidos") {
  Json j = Json::parse(R"({"id":"teste-1","name":"Fulano","positions":["CB","RB","XX"],"number":4,
    "birthDate":"2001-02-03","heightCm":188,"attributes":{"marking":80,"tackling":81},"futuro":{"a":1}})");
  Player p;
  std::string err;
  REQUIRE(playerFromJson(j, p, &err));
  CHECK_EQ(p.positions.size(), static_cast<size_t>(2));
  CHECK(p.mainPos() == Pos::CB);
  CHECK_EQ(p.attributes.get(Attr::Marking), 80);
  CHECK_EQ(p.age(Date{2026, 12, 1}).value_or(-1), 25);
  Json back = playerToJson(p);
  CHECK(back.contains("futuro"));
  CHECK_EQ(jstr(back, "birthDate"), std::string("2001-02-03"));
  Player q;
  REQUIRE(playerFromJson(back, q, &err));
  CHECK(q.attributes == p.attributes);
  Player bad;
  CHECK(!playerFromJson(Json::parse(R"({"name":"Sem id"})"), bad, &err));
}
