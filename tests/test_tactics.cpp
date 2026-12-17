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
  // in a match: the attacking midfielder plays higher up than the volante
  auto average = [](PlayerRole role) {
    Match m(tacConfig(21, -1));
    m.setSlotRole(0, 5, role);
    toPlay(m);
    int i = slotPlayer(m, 0, 5);
    float dir = static_cast<float>(m.attackDir(0));
    double sum = 0.0;
    int n = 0;
    for (int k = 0; k < 60 * 120; ++k) {
      m.step();
      if (m.phase() == Phase::Play && m.possessionTeam() == 0) {
        sum += m.players[i].body.pos.x * dir;
        ++n;
      }
    }
    return n > 0 ? static_cast<float>(sum / n) : 0.0f;
  };
  float vol = average(PlayerRole::DefensiveMidfielder);
  float mo = average(PlayerRole::AttackingMidfielder);
  std::printf("  average x with the ball: volante %.1f, meia ofensivo %.1f\n", vol, mo);
  CHECK(mo > vol + 4.0f);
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
  CHECK(sub.energy == 1.0f && sub.yellows == 0);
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
    for (int k = 0; k < 60 * 60 * 9 && m.phase() != Phase::FullTime; ++k) {
      if (m.phase() == Phase::HalfTime) m.continueAfterBreak();
      m.step();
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
      CHECK(r.minute >= 58 && r.minute <= 86);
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
