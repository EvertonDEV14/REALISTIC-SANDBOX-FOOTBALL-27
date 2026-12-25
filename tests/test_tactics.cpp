// Tactics during the match (Etapa 3, P2): the team shape dragged in a pause
// (always inside the pitch, never two slots on top of each other, a slot
// taken to another zone turns into that position), the role of each
// position (it moves the player and changes his decisions) and
// substitutions (made at a stoppage: the player walks off by the nearest
// point of the line, the substitute comes on at halfway; five of them in
// three stoppages; nobody substituted stays in the game).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "core/Random.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/Tactics.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "players/RatingModel.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& tacDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("tactics-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig tacConfig(uint64_t seed, int humanTeam, float halfMinutes = 10.0f) {
  Database& db = tacDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = humanTeam;
  cfg.halfMinutes = halfMinutes;
  cfg.seed = seed;
  return cfg;
}

// Steps until the ball is in play (the kick-off taken).
void toPlay(Match& m) {
  for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) {
    if (m.phase() == Phase::Kickoff && m.restart.ready && m.restart.taker >= 0 && m.restart.taker == m.controlled()) {
      PlayerCommand c;
      c.kick = true;
      c.order = KickOrder{KickType::Pass, Vector2{0.0f, 8.0f}, 0.3f, -1, -1.0f};
      m.setHumanCommand(c);
    } else {
      m.setHumanCommand(PlayerCommand{});
    }
    m.step();
  }
}

// Steps with no human input; counts the events of a type.
int stepFor(Match& m, float seconds, EventType count = EventType::Substitution) {
  int n = 0;
  for (int k = 0; k < static_cast<int>(seconds / kDt); ++k) {
    m.setHumanCommand(PlayerCommand{});
    m.step();
    for (const MatchEvent& e : m.events) n += e.type == count ? 1 : 0;
  }
  return n;
}

int slotPlayer(const Match& m, int team, int slot) { return m.playerInSlot(team, slot); }

int firstOutfieldBench(const Match& m, int team) {
  const TeamState& ts = m.teams[team];
  for (size_t b = 0; b < ts.bench.size(); ++b)
    if (!ts.benchUsed[b] && !ts.bench[b].isGoalkeeper()) return static_cast<int>(b);
  return -1;
}

float shapeGapMin(const Match& m, int team) {
  auto used = m.usedSlots(team);
  float g = 1e9f;
  for (int a = 1; a < 11; ++a)
    for (int b = a + 1; b < 11; ++b) {
      if (!used[static_cast<size_t>(a)] || !used[static_cast<size_t>(b)]) continue;
      Vector2 p = m.slotSpot(team, a), q = m.slotSpot(team, b);
      g = std::min(g, std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y)));
    }
  return g;
}

// A throw-in for `team` level with the halfway line on the far side.
void throwIn(Match& m, int team) { MatchAccess::startRestart(m, RestartKind::ThrowIn, team, Vector2{5.0f, -kHalfWidth}); }

// Steps until the ball is back in play (a restart of the computer's team);
// false if it is not within `limit` seconds.
bool untilPlay(Match& m, float limit = 20.0f) {
  for (float t = 0.0f; t < limit; t += kDt) {
    if (m.phase() == Phase::Play) return true;
    stepFor(m, kDt);
  }
  return m.phase() == Phase::Play;
}

}  // namespace

TEST_CASE("táticas: as formações da lista respeitam as zonas e o espaço mínimo") {
  for (const Formation& f : formations()) {
    for (int s = 1; s < 11; ++s) {
      const FormationSlot& fs = f.slots[static_cast<size_t>(s)];
      Pos p = posForSpot(Vector2{fs.x, fs.y});
      CHECK(p == fs.pos);
      if (p != fs.pos) std::printf("  %s slot %d: %s -> %s\n", f.id.c_str(), s, posCode(fs.pos), posCode(p));
      for (int t = s + 1; t < 11; ++t) {
        const FormationSlot& g = f.slots[static_cast<size_t>(t)];
        CHECK(std::hypot(fs.x - g.x, fs.y - g.y) >= kShapeMinGap);
      }
      CHECK(fs.x >= kShapeMinX && fs.x <= kShapeMaxX && fs.y >= kShapeMinY && fs.y <= kShapeMaxY);
    }
    // every position offers its roles, the natural one first
    for (int s = 0; s < 11; ++s) {
      Pos p = f.slots[static_cast<size_t>(s)].pos;
      CHECK(rolesFor(p).size() >= 2);
      CHECK(naturalRole(p) == rolesFor(p).front());
      RoleTuning n = roleTuning(p, naturalRole(p));
      CHECK(n.attackDepth == 0.0f && n.defendDepth == 0.0f && n.width == 1.0f && n.shoot == 0.0f && n.dribble == 0.0f &&
            n.pass == 0.0f && n.through == 0.0f && n.cross == 0.0f && n.sweep == 0.0f);
    }
  }
}

TEST_CASE("táticas: arrastar a formação mantém as posições válidas e sem sobreposição") {
  Match m(tacConfig(11, 0));
  const Formation& f = formationById("4-3-3");
  for (int s = 0; s < 11; ++s) {
    CHECK(m.slotSpot(0, s).x == f.slots[static_cast<size_t>(s)].x);
    CHECK(m.slotSpot(0, s).y == f.slots[static_cast<size_t>(s)].y);
    CHECK(m.slotRole(0, s) == naturalRole(f.slots[static_cast<size_t>(s)].pos));
  }
  // the goalkeeper's slot does not move
  Vector2 gk = m.slotSpot(0, 0);
  CHECK(!m.moveSlot(0, 0, Vector2{0.5f, 0.5f}));
  CHECK(m.slotSpot(0, 0).x == gk.x && m.slotSpot(0, 0).y == gk.y);
  // out of the pitch: brought back inside the area
  CHECK(m.moveSlot(0, 9, Vector2{2.0f, 1.6f}));
  CHECK(m.slotSpot(0, 9).x <= kShapeMaxX + 1e-6f && m.slotSpot(0, 9).y <= kShapeMaxY + 1e-6f);
  // dropped right on top of a teammate: the nearest free spot
  Vector2 other = m.slotSpot(0, 6);
  CHECK(m.moveSlot(0, 5, other));
  Vector2 got = m.slotSpot(0, 5);
  float d = std::hypot(got.x - other.x, got.y - other.y);
  CHECK(d >= kShapeMinGap - 1e-4f);
  CHECK(d <= kShapeMinGap + 0.02f);
  // many drags anywhere: never outside the area, never two slots too close
  Rng rng(7);
  for (int k = 0; k < 400; ++k) {
    int s = rng.range(1, 10);
    m.moveSlot(0, s, Vector2{frand(rng, -0.2f, 1.2f), frand(rng, -0.2f, 1.2f)});
  }
  CHECK(shapeGapMin(m, 0) >= kShapeMinGap - 1e-4f);
  for (int s = 1; s < 11; ++s) {
    Vector2 p = m.slotSpot(0, s);
    CHECK(p.x >= kShapeMinX - 1e-6f && p.x <= kShapeMaxX + 1e-6f && p.y >= kShapeMinY - 1e-6f && p.y <= kShapeMaxY + 1e-6f);
    // the position played follows the zone, its role always one of that position's
    CHECK(roleFits(m.slotPos(0, s), m.slotRole(0, s)));
    int i = slotPlayer(m, 0, s);
    CHECK(i >= 0 && m.players[i].role == m.slotPos(0, s));
  }
  CHECK(m.teams[0].shapeEdited);
}

TEST_CASE("táticas: um meio-campista levado ao ataque vira atacante e joga mais à frente") {
  Match m(tacConfig(12, 0));
  toPlay(m);
  int i = slotPlayer(m, 0, 5);  // 4-3-3: left central midfielder
  CHECK(m.players[i].role == Pos::CM);
  float dir = static_cast<float>(m.attackDir(0));
  float before = m.shapePosition(i).x * dir;
  m.setSlotRole(0, 5, PlayerRole::DefensiveMidfielder);
  CHECK(m.moveSlot(0, 5, Vector2{0.30f, 0.80f}));
  CHECK(m.slotPos(0, 5) == Pos::ST);
  CHECK(m.players[i].role == Pos::ST);
  CHECK(m.slotRole(0, 5) == PlayerRole::Striker);  // a volante's role does not fit a forward
  float after = m.shapePosition(i).x * dir;
  std::printf("  shape x: CM %.1f -> ST %.1f\n", before, after);
  CHECK(after > before + 8.0f);
  // a short drag inside the same zone keeps the position and the role
  m.setSlotRole(0, 5, PlayerRole::Poacher);
  CHECK(m.moveSlot(0, 5, Vector2{0.33f, 0.83f}));
  CHECK(m.slotPos(0, 5) == Pos::ST);
  CHECK(m.slotRole(0, 5) == PlayerRole::Poacher);
}

TEST_CASE("táticas: a função muda onde ele joga e o que faz com a bola") {
  // shape: a volante deeper, an attacking midfielder higher, in the same slot
  {
    Match m(tacConfig(13, 0));
    toPlay(m);
    int i = slotPlayer(m, 0, 5);
    float dir = static_cast<float>(m.attackDir(0));
    m.setSlotRole(0, 5, PlayerRole::DefensiveMidfielder);
    float vol = m.shapePosition(i).x * dir;
    m.setSlotRole(0, 5, PlayerRole::AttackingMidfielder);
    float mo = m.shapePosition(i).x * dir;
    bool attacking = m.possessionTeam() == 0;
    std::printf("  shape x (%s): volante %.1f, meia ofensivo %.1f\n", attacking ? "attack" : "defence", vol, mo);
    // 5 m deeper / higher than a central midfielder with the ball, 3 and 2 without it
    CHECK(mo - vol > (attacking ? 9.5f : 4.5f));
    CHECK(!m.setSlotRole(0, 5, PlayerRole::Winger));  // not a midfielder's role
    CHECK(m.tuningOf(i).runs > 0.9f);
    m.setSlotRole(0, 5, PlayerRole::DefensiveMidfielder);
    CHECK(m.tuningOf(i).runs == 0.0f);
    CHECK(m.tuningOf(i).shoot < 0.0f);
  }
  // in a match: the attacking midfielder plays higher up among his teammates
  // than the volante (measured from them: where the whole team is depends on
  // where the ball happens to be)
  auto average = [](PlayerRole role, uint64_t seed) {
    Match m(tacConfig(seed, -1));
    m.setSlotRole(0, 5, role);
    toPlay(m);
    int i = slotPlayer(m, 0, 5);
    float dir = static_cast<float>(m.attackDir(0));
    double sum = 0.0;
    int n = 0;
    for (int k = 0; k < 60 * 120; ++k) {
      m.step();
      if (m.phase() != Phase::Play || m.possessionTeam() != 0) continue;
      float mates = 0.0f;
      int count = 0;
      for (int j = m.first(0); j < m.first(0) + kPlayersPerTeam; ++j)
        if (j != i && m.players[j].active && !m.players[j].keeper) mates += m.players[j].body.pos.x * dir, ++count;
      sum += m.players[i].body.pos.x * dir - mates / static_cast<float>(std::max(1, count));
      ++n;
    }
    return n > 0 ? static_cast<float>(sum / n) : 0.0f;
  };
  constexpr int kMatches = 8;
  float vol = 0.0f, mo = 0.0f;
  int higher = 0;
  for (int k = 0; k < kMatches; ++k) {
    const float deep = average(PlayerRole::DefensiveMidfielder, 21 + static_cast<uint64_t>(k)), high = average(PlayerRole::AttackingMidfielder, 21 + static_cast<uint64_t>(k));
    vol += deep / kMatches, mo += high / kMatches;
    higher += high > deep;
  }
  std::printf("  metres ahead of his teammates with the ball in %d matches: volante %.1f, meia ofensivo %.1f (higher in %d)\n", kMatches, vol, mo, higher);
  CHECK(mo > vol + 4.0f);
  CHECK_EQ(higher, kMatches);
  // with the ball at the edge of the box: an atacante de área shoots more than a falso 9
  auto shots = [](PlayerRole role) {
    Match m(tacConfig(31, -1));
    toPlay(m);
    int st = slotPlayer(m, 0, 9);
    m.setSlotRole(0, 9, role);
    float dir = static_cast<float>(m.attackDir(0));
    int n = 0;
    for (int k = 0; k < 300; ++k) {
      MatchPlayer& p = m.players[st];
      p.body.pos = Vector2{dir * (kHalfLength - 15.0f), 1.5f};
      p.body.facing = dir > 0 ? 0.0f : PI;
      m.ball.pos = Vector3{p.body.pos.x + dir * 0.5f, kBallRadius, p.body.pos.y};
      m.ball.vel = Vector3{0.0f, 0.0f, 0.0f};
      MatchAccess::giveBall(m, st, true);
      m.lastBallTouchTime = m.simTime() - 5.0f;
      p.aiThink = 0.0f;
      m.commands[st] = PlayerCommand{};
      carrierCommand(m, st);
      if (m.commands[st].kick && isShot(m.commands[st].order.type)) ++n;
    }
    return n;
  };
  int poacher = shots(PlayerRole::Poacher);
  int falseNine = shots(PlayerRole::FalseNine);
  std::printf("  shots out of 300: atacante de área %d, falso 9 %d\n", poacher, falseNine);
  CHECK(poacher > falseNine);
}

TEST_CASE("táticas: trocar a formação na partida reorganiza os jogadores") {
  Match m(tacConfig(14, 0));
  toPlay(m);
  int keeper = m.keeperOf(0);
  m.setFormation(0, formationById("4-4-2"));
  const Formation& f = formationById("4-4-2");
  CHECK(m.teams[0].formation == &f);
  CHECK(!m.teams[0].shapeEdited);
  for (int s = 0; s < 11; ++s) {
    CHECK(m.slotPos(0, s) == f.slots[static_cast<size_t>(s)].pos);
    CHECK(m.slotRole(0, s) == naturalRole(f.slots[static_cast<size_t>(s)].pos));
  }
  CHECK(m.players[keeper].slot == 0);
  std::set<int> slots;
  for (int k = 0; k < kPlayersPerTeam; ++k) slots.insert(m.players[m.first(0) + k].slot);
  CHECK(slots.size() == 11u);
  // with a man sent off: nine outfield players in nine different slots
  int gone = slotPlayer(m, 0, 7);
  m.players[gone].active = false;
  m.setFormation(0, formationById("4-3-3"));
  std::set<int> used;
  int outfield = 0;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& p = m.players[m.first(0) + k];
    if (!p.active || p.keeper) continue;
    ++outfield;
    CHECK(p.slot >= 1 && p.slot <= 10);
    used.insert(p.slot);
  }
  CHECK(outfield == 9);
  CHECK(used.size() == 9u);
  // two players exchange places; not the goalkeeper
  int a = slotPlayer(m, 0, 2), b = slotPlayer(m, 0, 9);
  CHECK(m.swapSlots(0, 2, 9));
  CHECK(m.players[a].slot == 9 && m.players[b].slot == 2);
  CHECK(m.players[a].role == m.slotPos(0, 9));
  CHECK(!m.swapSlots(0, 0, 3));
}

TEST_CASE("formação (3.2): o nome sai das linhas — cada formação da lista dá o próprio nome") {
  for (const Formation& f : formations()) {
    Shape sh{};
    std::array<bool, 11> used{};
    for (int s = 0; s < 11; ++s) {
      sh[static_cast<size_t>(s)] = Vector2{f.slots[static_cast<size_t>(s)].x, f.slots[static_cast<size_t>(s)].y};
      used[static_cast<size_t>(s)] = s > 0;
    }
    std::string name = formationName(sh, used);
    if (name != f.id) std::printf("  %s lida como %s\n", f.id.c_str(), name.c_str());
    CHECK(name == f.id);
    ShapeLines l = shapeLines(sh, used);
    int total = 0;
    for (int c : l.count) total += c;
    CHECK_EQ(total, 10);
    CHECK_EQ(l.line[0], -1);  // the goalkeeper is in no line
  }
  // in a match, from the formation chosen
  Match m(tacConfig(15, 0));
  for (const char* id : {"4-3-3", "4-2-3-1", "3-5-2", "5-3-2"}) {
    m.setFormation(0, formationById(id));
    CHECK(m.formationName(0) == id);
  }
  // a man sent off: the formation loses him in his line
  Shape sh{};
  std::array<bool, 11> used{};
  const Formation& f = formationById("4-3-3");
  for (int s = 0; s < 11; ++s) {
    sh[static_cast<size_t>(s)] = Vector2{f.slots[static_cast<size_t>(s)].x, f.slots[static_cast<size_t>(s)].y};
    used[static_cast<size_t>(s)] = s > 0;
  }
  used[10] = false;  // a winger
  CHECK(formationName(sh, used) == "4-3-2");
  used[10] = true;
  used[1] = false;  // the left-back
  CHECK(formationName(sh, used) == "3-3-3");
  used[1] = true;
  // a midfielder a little ahead of the others is still in their line...
  sh[5] = Vector2{0.28f, 0.55f};
  CHECK(formationName(sh, used) == "4-3-3");
  // ...and in a line of his own once he is an attacking midfielder, the two
  // holding players together
  sh[5] = Vector2{0.28f, 0.62f};
  CHECK(formationName(sh, used) == "4-2-1-3");
  ShapeLines staggered = shapeLines(sh, used);
  CHECK_EQ(staggered.line[6], staggered.line[7]);
  CHECK_EQ(staggered.line[6], static_cast<int>(ShapeLine::Midfield));
  CHECK_EQ(staggered.line[5], static_cast<int>(ShapeLine::Attacking));
}

TEST_CASE("formação (3.2): o campo em zonas — área adversária atacante, pontas, meio, zaga, laterais, gol") {
  CHECK(posForSpot(Vector2{0.50f, 0.86f}) == Pos::ST);   // near the opponents' area: striker
  CHECK(posForSpot(Vector2{0.10f, 0.80f}) == Pos::LW);   // the attacking flanks: wingers
  CHECK(posForSpot(Vector2{0.90f, 0.80f}) == Pos::RW);
  CHECK(posForSpot(Vector2{0.50f, 0.50f}) == Pos::CM);   // midfield
  CHECK(posForSpot(Vector2{0.50f, 0.20f}) == Pos::CB);   // the middle of the defence: centre-back
  CHECK(posForSpot(Vector2{0.10f, 0.20f}) == Pos::LB);   // the defensive flanks: full-backs
  CHECK(posForSpot(Vector2{0.90f, 0.20f}) == Pos::RB);
  CHECK(posForSpot(Vector2{0.08f, 0.46f}) == Pos::LWB);  // wide, between them: wing-back
  CHECK(posForSpot(Vector2{0.50f, 0.38f}) == Pos::CDM);
  CHECK(posForSpot(Vector2{0.50f, 0.65f}) == Pos::CAM);
  // near the team's own goal: the goalkeeper's (not the corners by it)
  CHECK(inKeeperZone(Vector2{0.50f, 0.04f}));
  CHECK(inKeeperZone(Vector2{0.62f, 0.08f}));
  CHECK(!inKeeperZone(Vector2{0.50f, 0.13f}));
  CHECK(!inKeeperZone(Vector2{0.10f, 0.05f}));
  CHECK(!inKeeperZone(Vector2{0.90f, 0.02f}));
  // the lines of the spots, back to front
  CHECK(lineForSpot(Vector2{0.50f, 0.20f}) == ShapeLine::Defence);
  CHECK(lineForSpot(Vector2{0.08f, 0.33f}) == ShapeLine::Defence);  // a back five's wing-back
  CHECK(lineForSpot(Vector2{0.50f, 0.40f}) == ShapeLine::Holding);
  CHECK(lineForSpot(Vector2{0.10f, 0.46f}) == ShapeLine::Midfield);  // a back three's wing-back
  CHECK(lineForSpot(Vector2{0.50f, 0.64f}) == ShapeLine::Attacking);
  CHECK(lineForSpot(Vector2{0.50f, 0.80f}) == ShapeLine::Attack);
  // the names shown for them (the board's labels)
  tacDb();
  CHECK(std::string(ratingModel().position(Pos::CB).shortLabel) == "ZAG");
  CHECK(std::string(ratingModel().position(Pos::ST).shortLabel) == "ATA");
  CHECK(std::string(ratingModel().position(Pos::GK).shortLabel) == "GOL");
}

TEST_CASE("formação (3.2): as zonas mostradas no quadro são as do jogo — cada bloco é uma posição só, sem pedaços soltos") {
  const PositionZones& z = positionZones();
  REQUIRE(z.cols() >= 3);
  REQUIRE(z.rows() >= 5);
  REQUIRE(static_cast<int>(z.cells.size()) == z.cols() * z.rows());
  CHECK(z.xs.front() == kShapeMinX);
  CHECK(z.xs.back() == kShapeMaxX);
  CHECK(z.ys.front() == kShapeMinY);
  CHECK(z.ys.back() == kShapeMaxY);
  for (size_t k = 1; k < z.xs.size(); ++k) CHECK(z.xs[k] > z.xs[k - 1]);
  for (size_t k = 1; k < z.ys.size(); ++k) CHECK(z.ys[k] > z.ys[k - 1]);
  // every point of a cell is played as that cell's position (posForSpot)
  int bad = 0;
  for (int r = 0; r < z.rows(); ++r)
    for (int c = 0; c < z.cols(); ++c)
      for (int i = 0; i <= 8; ++i)
        for (int j = 0; j <= 8; ++j) {
          float fx = 0.001f + 0.998f * static_cast<float>(i) / 8.0f, fy = 0.001f + 0.998f * static_cast<float>(j) / 8.0f;
          auto cs = static_cast<size_t>(c), rs = static_cast<size_t>(r);
          Vector2 p{z.xs[cs] + (z.xs[cs + 1] - z.xs[cs]) * fx, z.ys[rs] + (z.ys[rs + 1] - z.ys[rs]) * fy};
          if (posForSpot(p) != z.at(c, r)) ++bad;
        }
  CHECK_EQ(bad, 0);
  // the thirteen outfield positions, each one block in one piece
  std::vector<Pos> seen;
  for (Pos p : z.cells)
    if (std::find(seen.begin(), seen.end(), p) == seen.end()) seen.push_back(p);
  CHECK_EQ(static_cast<int>(seen.size()), 13);
  CHECK(std::find(seen.begin(), seen.end(), Pos::GK) == seen.end());
  for (Pos p : seen) {
    std::vector<int> mark(z.cells.size(), 0);
    int pieces = 0;
    for (int start = 0; start < static_cast<int>(z.cells.size()); ++start) {
      if (z.cells[static_cast<size_t>(start)] != p || mark[static_cast<size_t>(start)]) continue;
      ++pieces;
      std::vector<int> todo{start};
      mark[static_cast<size_t>(start)] = 1;
      while (!todo.empty()) {
        int at = todo.back();
        todo.pop_back();
        int c = at % z.cols(), r = at / z.cols();
        const int nc[4] = {c - 1, c + 1, c, c}, nr[4] = {r, r, r - 1, r + 1};
        for (int k = 0; k < 4; ++k) {
          if (nc[k] < 0 || nc[k] >= z.cols() || nr[k] < 0 || nr[k] >= z.rows()) continue;
          int n = nr[k] * z.cols() + nc[k];
          if (z.cells[static_cast<size_t>(n)] == p && !mark[static_cast<size_t>(n)]) mark[static_cast<size_t>(n)] = 1, todo.push_back(n);
        }
      }
    }
    CHECK_EQ(pieces, 1);
  }
  // the goal of the team: below the outfield area, in the middle
  CHECK(kKeeperZoneTop < kShapeMinY);
  CHECK(inKeeperZone(kKeeperSpot));
}

TEST_CASE("formação (3.2): meio-campista levado à defesa — 4-3-3 vira 5-2-3, ele é zagueiro e joga na linha dos zagueiros") {
  Match m(tacConfig(16, 0));
  toPlay(m);
  CHECK(m.formationName(0) == "4-3-3");
  CHECK(!m.teams[0].shapeEdited);
  int i = slotPlayer(m, 0, 5);  // 4-3-3: the left central midfielder
  REQUIRE(i >= 0);
  REQUIRE(m.moveSlot(0, 5, Vector2{0.50f, 0.21f}));
  CHECK(m.slotPos(0, 5) == Pos::CB);
  CHECK(m.players[i].role == Pos::CB);
  CHECK(m.slotRole(0, 5) == PlayerRole::CentreBack);
  CHECK(m.formationName(0) == "5-2-3");
  ShapeLines l = m.shapeLines(0);
  CHECK_EQ(l.count[static_cast<size_t>(ShapeLine::Defence)], 5);
  CHECK_EQ(l.line[5], static_cast<int>(ShapeLine::Defence));
  CHECK(m.teams[0].shapeEdited);
  // in the match he takes his place in the back line: as deep as the
  // centre-backs, between them, with or without the ball
  int lcb = slotPlayer(m, 0, 2), rcb = slotPlayer(m, 0, 3);
  const float dir = static_cast<float>(m.attackDir(0));
  for (int phase = 0; phase < 2; ++phase) {
    if (phase == 1) MatchAccess::startRestart(m, RestartKind::ThrowIn, 1, Vector2{-10.0f * dir, kHalfWidth});  // the other side's throw
    Vector2 a = m.shapePosition(i), b = m.shapePosition(lcb), c = m.shapePosition(rcb);
    std::printf("  %s: ele a %.1f m de profundidade, zagueiros a %.1f e %.1f; lado %.1f entre %.1f e %.1f\n",
                phase == 0 ? "com a bola" : "sem a bola", a.x * dir, b.x * dir, c.x * dir, a.y * dir, b.y * dir, c.y * dir);
    CHECK(std::fabs(a.x * dir - b.x * dir) < 1.5f);
    CHECK(std::fabs(a.x * dir - c.x * dir) < 1.5f);
    float za = a.y * dir, zb = b.y * dir, zc = c.y * dir;
    CHECK(za > std::min(zb, zc));
    CHECK(za < std::max(zb, zc));
  }
  // and back to the midfield: 4-3-3 again
  REQUIRE(m.moveSlot(0, 5, Vector2{0.28f, 0.48f}));
  CHECK(m.slotPos(0, 5) == Pos::CM);
  CHECK(m.formationName(0) == "4-3-3");
  // a centre-back taken to the midfield: 3-4-3
  REQUIRE(m.moveSlot(0, 2, Vector2{0.40f, 0.52f}));
  CHECK(m.slotPos(0, 2) == Pos::CM);
  CHECK(m.formationName(0) == "3-4-3");
}

TEST_CASE("formação (3.2): a formação arrastada antes do jogo entra em campo — escalação, ficha do time e partida") {
  Database& db = tacDb();
  const Club* club = db.club("bra-flamengo");
  REQUIRE(club != nullptr);
  const auto& squad = db.squad(club->id);
  Lineup l = autoLineup(squad, formationById("4-3-3"), 9);
  CHECK(l.shape.empty());
  for (int s = 0; s < 11; ++s) CHECK(lineupSlots(l)[static_cast<size_t>(s)].pos == formationById("4-3-3").slots[static_cast<size_t>(s)].pos);
  TeamRatings before = teamRatings(squad, l);
  // the left central midfielder taken to the middle of the back line (as the board does it)
  std::array<FormationSlot, 11> slots = lineupSlots(l);
  l.shape.assign(slots.begin(), slots.end());
  l.shape[5] = FormationSlot{posForSpot(Vector2{0.50f, 0.21f}), 0.50f, 0.21f};
  CHECK(lineupSlots(l)[5].pos == Pos::CB);
  CHECK(lineupSlots(l)[0].pos == Pos::GK);
  // the ratings count him where he plays now
  TeamRatings after = teamRatings(squad, l);
  std::printf("  meio %d -> %d, defesa %d -> %d, geral %d -> %d\n", before.mid, after.mid, before.def, after.def, before.ovr, after.ovr);
  CHECK(after.ovr <= before.ovr);
  CHECK(after.mid != before.mid);
  // the team sheet carries it and the match starts with it
  TeamSheet sheet = makeTeamSheet(db, *club, "home", l);
  CHECK_EQ(static_cast<int>(sheet.shape.size()), 11);
  MatchConfig cfg = tacConfig(18, 0);
  cfg.teams[0] = sheet;
  Match m(cfg);
  CHECK(m.formationName(0) == "5-2-3");
  CHECK(m.teams[0].shapeEdited);
  CHECK(m.slotPos(0, 5) == Pos::CB);
  CHECK(m.slotRole(0, 5) == PlayerRole::CentreBack);
  CHECK(m.players[static_cast<size_t>(m.first(0) + 5)].role == Pos::CB);
  CHECK(m.slotSpot(0, 5).y == 0.21f);
  CHECK(m.slotSpot(0, 0).y == formationById("4-3-3").slots[0].y);  // the goalkeeper's slot is the formation's
  CHECK(m.formationName(1) == "4-4-2");                            // (the other side as chosen)
  CHECK(!m.teams[1].shapeEdited);
  // a shape outside the area outfield players may use is brought inside it
  l.shape[9] = FormationSlot{Pos::ST, 0.50f, 1.40f};
  MatchConfig cfg2 = tacConfig(19, 0);
  cfg2.teams[0] = makeTeamSheet(db, *club, "home", l);
  Match m2(cfg2);
  CHECK(m2.slotSpot(0, 9).y <= kShapeMaxY);
  // another formation: its own slots
  Lineup l2 = changeFormation(squad, l, formationById("4-4-2"));
  CHECK(l2.shape.empty());
  CHECK(makeTeamSheet(db, *club, "home", l2).shape.empty());
}

TEST_CASE("formação (3.2): jogador levado ao gol troca com o goleiro — ele vai para o gol, o goleiro para o lugar dele") {
  Match m(tacConfig(17, 0));
  toPlay(m);
  int gk = m.keeperOf(0), st = slotPlayer(m, 0, 9);  // 4-3-3: the striker
  REQUIRE(gk >= 0);
  REQUIRE(st >= 0);
  CHECK(!m.swapKeeper(0, 0));  // (the goal is his already)
  // the ball in the keeper's hands: not now
  m.players[gk].body.holdingBall = true;
  CHECK(!m.swapKeeper(0, 9));
  m.players[gk].body.holdingBall = false;
  REQUIRE(m.swapKeeper(0, 9));
  CHECK_EQ(m.keeperOf(0), st);
  CHECK(m.players[st].keeper);
  CHECK(m.players[st].role == Pos::GK);
  CHECK(!m.players[gk].keeper);
  CHECK_EQ(m.playerInSlot(0, 9), gk);
  CHECK(m.players[gk].role == m.slotPos(0, 9));
  std::array<bool, 11> used = m.usedSlots(0);
  CHECK(used[9]);
  CHECK(!used[0]);
  CHECK(m.formationName(0) == "4-3-3");  // the same shape: only who plays where changed
  // in the match: the new keeper goes to the goal, the old one up front
  Vector2 own = m.ownGoal(0);
  float keeperFrom = dist(m.players[st].body.pos, own), outFrom = dist(m.players[gk].body.pos, own);
  stepFor(m, 12.0f);
  float keeperTo = dist(m.players[st].body.pos, own), outTo = dist(m.players[gk].body.pos, own);
  std::printf("  novo goleiro: %.0f m -> %.0f m do gol; antigo goleiro: %.0f m -> %.0f m\n", keeperFrom, keeperTo, outFrom, outTo);
  CHECK(keeperTo < 18.0f);
  CHECK(outTo > outFrom + 15.0f);
  // and back again (as soon as the ball is not in his hands: he is the
  // user's, and plays it when told to)
  for (int k = 0; k < 60 * 20 && !m.swapKeeper(0, 9); ++k) {
    CHECK(m.players[st].body.holdingBall || m.phase() != Phase::Play);
    PlayerCommand c;
    if (m.players[st].body.holdingBall && m.controlled() == st) {
      c.kick = true;
      c.order = KickOrder{KickType::Pass, Vector2{25.0f, 0.0f}, 0.5f, -1, -1.0f};
    }
    m.setHumanCommand(c);
    m.step();
  }
  CHECK_EQ(m.keeperOf(0), gk);
  CHECK_EQ(m.playerInSlot(0, 9), st);
  CHECK(m.players[st].role == Pos::ST);
}

TEST_CASE("substituição: feita na parada, sai pela linha mais próxima e entra pelo meio-campo") {
  MatchConfig cfg = tacConfig(41, 0);
  cfg.cpuSubstitutions = false;
  Match m(cfg);
  toPlay(m);
  int out = slotPlayer(m, 0, 5);
  int b = firstOutfieldBench(m, 0);
  CHECK(b >= 0);
  std::string oldId = m.players[out].info.id;
  std::string newId = m.teams[0].bench[static_cast<size_t>(b)].id;
  CHECK(m.requestSubstitution(0, out, b) == SubCheck::Ok);
  CHECK(m.pendingSubs().size() == 1u);
  CHECK(m.subsLeft(0) == kMaxSubstitutions - 1);
  // in play nothing happens
  CHECK(stepFor(m, 2.0f) == 0);
  CHECK(m.players[out].active && !m.players[out].leaving && m.players[out].info.id == oldId);
  // a stoppage: he walks off by the nearest point of the line
  throwIn(m, 1);
  m.step();
  CHECK(m.players[out].leaving && !m.players[out].active);
  CHECK(m.substitutionUnderway());
  CHECK(m.teams[0].subStops == 1);
  Vector2 from = m.players[out].body.pos;
  Vector2 ex = m.players[out].exitTo;
  float toTouch = kHalfWidth - std::fabs(from.y), toLine = kHalfLength - std::fabs(from.x);
  if (toTouch <= toLine) CHECK(std::fabs(ex.y) > kHalfWidth && std::fabs(ex.x - from.x) < 2.5f);
  else CHECK(std::fabs(ex.x) > kHalfLength);
  // nobody takes the throw while he is still on his way
  int events = 0;
  float t = 0.0f;
  bool readyWhileLeaving = false;
  while (t < kLeaveTimeout + 1.0f && events == 0) {
    events += stepFor(m, kDt);
    t += kDt;
    if (m.players[out].leaving && m.restart.ready) readyWhileLeaving = true;
  }
  std::printf("  off after %.1f s (%.1f m)\n", t, dist(from, ex));
  CHECK(events == 1);
  CHECK(!readyWhileLeaving);
  CHECK(t < kLeaveTimeout);
  // the substitute plays with that match index; the other is gone
  const MatchPlayer& sub = m.players[out];
  CHECK(sub.info.id == newId);
  CHECK(sub.active && !sub.leaving);
  CHECK(sub.energy > 0.99f && sub.yellows == 0);
  CHECK(std::fabs(sub.body.pos.x) < 2.0f && sub.body.pos.y > kHalfWidth - 0.5f);
  for (const MatchPlayer& p : m.players) CHECK(p.info.id != oldId);
  CHECK(m.teams[0].benchUsed[static_cast<size_t>(b)]);
  CHECK(m.teams[0].subsMade == 1 && m.stats.team[0].substitutions == 1);
  CHECK(m.stats.subs.size() == 1u);
  CHECK(m.stats.subs[0].outId == oldId && m.stats.subs[0].inId == newId && m.stats.subs[0].player == out);
  CHECK(m.pendingSubs().empty());
  // then the game goes on: the throw is taken and he runs on to his place
  CHECK(untilPlay(m, 15.0f));
  stepFor(m, 4.0f);
  CHECK(std::fabs(m.players[out].body.pos.y) < kHalfWidth - 1.0f);
}

TEST_CASE("substituição: cinco trocas em três paradas; quem saiu não volta") {
  // computer against computer: every restart is taken without a key pressed
  MatchConfig cfg = tacConfig(42, -1);
  cfg.cpuSubstitutions = false;
  Match m(cfg);
  toPlay(m);
  std::vector<std::string> offIds;
  // three at the same stoppage: one stoppage used
  for (int s : {5, 6, 7}) {
    int out = slotPlayer(m, 0, s);
    offIds.push_back(m.players[out].info.id);
    CHECK(m.requestSubstitution(0, out, firstOutfieldBench(m, 0) + (s - 5)) == SubCheck::Ok);
  }
  int dup = slotPlayer(m, 0, 5);
  CHECK(m.requestSubstitution(0, dup, firstOutfieldBench(m, 0) + 3) == SubCheck::Pending);
  throwIn(m, 1);
  CHECK(stepFor(m, kLeaveTimeout + 2.0f) == 3);
  CHECK(m.teams[0].subsMade == 3 && m.teams[0].subStops == 1);
  // a bench player who came on cannot come on again
  int used = -1;
  for (size_t b = 0; b < m.teams[0].bench.size(); ++b)
    if (m.teams[0].benchUsed[b]) used = static_cast<int>(b);
  CHECK(m.requestSubstitution(0, slotPlayer(m, 0, 9), used) == SubCheck::BenchInvalid);
  // the ones taken off are not on the bench: they cannot come back
  for (const Player& p : m.teams[0].bench)
    for (const std::string& id : offIds) CHECK(p.id != id);
  // two more at the next stoppage: five, two stoppages
  CHECK(untilPlay(m));
  stepFor(m, 1.0f);
  CHECK(untilPlay(m));
  CHECK(m.requestSubstitution(0, slotPlayer(m, 0, 9), firstOutfieldBench(m, 0)) == SubCheck::Ok);
  CHECK(m.requestSubstitution(0, slotPlayer(m, 0, 10), firstOutfieldBench(m, 0) + 1) == SubCheck::Ok);
  CHECK(m.requestSubstitution(0, slotPlayer(m, 0, 8), firstOutfieldBench(m, 0) + 2) == SubCheck::NoneLeft);
  throwIn(m, 1);
  CHECK(stepFor(m, kLeaveTimeout + 2.0f) == 2);
  CHECK(m.teams[0].subsMade == 5 && m.teams[0].subStops == 2);
  CHECK(m.subsLeft(0) == 0);
  // nobody twice on the pitch, nobody left walking
  std::set<std::string> ids;
  for (const MatchPlayer& p : m.players) {
    CHECK(!p.leaving);
    ids.insert(p.info.id);
  }
  CHECK(ids.size() == m.players.size());
  // a player sent off cannot be replaced
  MatchConfig cfg2 = tacConfig(43, -1);
  cfg2.cpuSubstitutions = false;
  Match m2(cfg2);
  toPlay(m2);
  int off = slotPlayer(m2, 0, 4);
  m2.players[off].active = false;
  CHECK(m2.requestSubstitution(0, off, firstOutfieldBench(m2, 0)) == SubCheck::NotOnPitch);
  // one at a time, at three stoppages: the fourth stoppage is refused
  for (int s : {5, 6, 7}) {
    CHECK(m2.requestSubstitution(0, slotPlayer(m2, 0, s), firstOutfieldBench(m2, 0)) == SubCheck::Ok);
    throwIn(m2, 1);
    CHECK(stepFor(m2, kLeaveTimeout + 2.0f) == 1);
    CHECK(untilPlay(m2));
    stepFor(m2, 0.5f);
    CHECK(untilPlay(m2));
  }
  CHECK(m2.teams[0].subStops == 3 && m2.teams[0].subsMade == 3);
  CHECK(m2.requestSubstitution(0, slotPlayer(m2, 0, 9), firstOutfieldBench(m2, 0)) == SubCheck::NoStopsLeft);
}

TEST_CASE("substituição: no intervalo é feita na hora e não gasta parada") {
  MatchConfig cfg = tacConfig(44, 0);
  cfg.cpuSubstitutions = false;
  Match m(cfg);
  toPlay(m);
  // asked for in play, still waiting when the half ends: made in the dressing room
  int a = slotPlayer(m, 0, 6);
  CHECK(m.requestSubstitution(0, a, firstOutfieldBench(m, 0)) == SubCheck::Ok);
  MatchAccess::endHalf(m);
  CHECK(m.phase() == Phase::HalfTime);
  CHECK(m.teams[0].subsMade == 1);
  CHECK(m.pendingSubs().empty());
  // asked for at half-time: at once
  int b = slotPlayer(m, 0, 7);
  std::string id = m.teams[0].bench[static_cast<size_t>(firstOutfieldBench(m, 0))].id;
  CHECK(m.requestSubstitution(0, b, firstOutfieldBench(m, 0)) == SubCheck::Ok);
  CHECK(m.players[b].info.id == id && m.players[b].active);
  CHECK(m.teams[0].subsMade == 2 && m.teams[0].subStops == 0);
  CHECK(m.stats.subs.back().halfTime);
  // the second half starts with everybody in place
  m.continueAfterBreak();
  CHECK(m.phase() == Phase::Kickoff);
  CHECK(m.players[b].body.pos.x * static_cast<float>(m.attackDir(0)) < 0.0f);
  CHECK(std::fabs(m.players[b].body.pos.y) < kHalfWidth);
}

TEST_CASE("substituição: goleiro reserva e jogador controlado") {
  MatchConfig cfg = tacConfig(45, 0);
  cfg.cpuSubstitutions = false;
  Match m(cfg);
  toPlay(m);
  // the reserve goalkeeper in for the goalkeeper: he is the keeper
  int gk = m.keeperOf(0);
  int benchGk = -1;
  for (size_t b = 0; b < m.teams[0].bench.size(); ++b)
    if (m.teams[0].bench[b].isGoalkeeper()) benchGk = static_cast<int>(b);
  CHECK(benchGk >= 0);
  CHECK(m.requestSubstitution(0, gk, benchGk) == SubCheck::Ok);
  // the player's own man is taken off too: the control goes to someone else
  int mine = m.controlled();
  CHECK(mine >= 0 && mine != gk);
  CHECK(m.requestSubstitution(0, mine, firstOutfieldBench(m, 0)) == SubCheck::Ok);
  throwIn(m, 1);
  m.step();
  CHECK(m.players[mine].leaving);
  stepFor(m, 0.1f);
  CHECK(m.controlled() != mine && m.controlled() >= 0 && m.players[m.controlled()].active);
  CHECK(stepFor(m, kLeaveTimeout + 2.0f) == 2);
  CHECK(m.keeperOf(0) == gk);
  CHECK(m.players[gk].keeper && m.players[gk].role == Pos::GK);
  CHECK(m.players[gk].info.isGoalkeeper());
}

TEST_CASE("substituição: o computador troca os cansados a partir do minuto 58") {
  int total = 0;
  for (uint64_t seed : {51u, 52u}) {
    Match m(tacConfig(seed, -1, 3.0f));
    std::array<float, 2> minEnergy{1.0f, 1.0f};
    // the coach asks as a stoppage begins; the change comes a few seconds
    // later (some minutes of this short match's clock)
    float stopped = 0.0f;
    bool inPlay = true;
    size_t made = 0;
    for (int k = 0; k < 60 * 60 * 9 && m.phase() != Phase::FullTime; ++k) {
      if (m.phase() == Phase::HalfTime) m.continueAfterBreak();
      m.step();
      if (inPlay && m.phase() != Phase::Play) stopped = (m.half() == 1 ? 0.0f : 45.0f) + m.clockSeconds() / 60.0f;
      inPlay = m.phase() == Phase::Play;
      for (; made < m.stats.subs.size(); ++made) {
        CHECK(stopped >= 58.0f && stopped <= 85.0f);
        CHECK(static_cast<float>(m.stats.subs[made].minute) >= std::floor(stopped));
      }
      for (int i = 0; i < static_cast<int>(m.players.size()); ++i)
        if (m.players[i].active) minEnergy[static_cast<size_t>(m.teamOf(i))] = std::min(minEnergy[static_cast<size_t>(m.teamOf(i))], m.players[i].energy);
    }
    CHECK(m.phase() == Phase::FullTime);
    std::printf("  seed %llu: substitutions %d + %d (stoppages %d + %d), lowest energy %.2f / %.2f\n",
                static_cast<unsigned long long>(seed), m.teams[0].subsMade, m.teams[1].subsMade, m.teams[0].subStops,
                m.teams[1].subStops, minEnergy[0], minEnergy[1]);
    for (int t = 0; t < 2; ++t) {
      CHECK(m.teams[t].subsMade <= kMaxSubstitutions);
      CHECK(m.teams[t].subStops <= kMaxSubstitutionStops);
      total += m.teams[t].subsMade;
    }
    for (const SubRecord& r : m.stats.subs) {
      std::printf("    %d' %s: %s -> %s\n", r.minute, r.team == 0 ? "casa" : "fora", r.outName.c_str(), r.inName.c_str());
      CHECK(r.outId != r.inId);
    }
    std::set<std::string> ids;
    for (const MatchPlayer& p : m.players) {
      CHECK(!p.leaving);
      ids.insert(p.info.id);
    }
    CHECK(ids.size() == m.players.size());
  }
  CHECK(total > 0);
}
