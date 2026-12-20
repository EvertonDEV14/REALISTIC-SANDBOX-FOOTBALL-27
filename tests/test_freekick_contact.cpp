// The free kick struck where the kicker chooses (Etapa 3, 3.4): the point of
// the ball the foot meets (the small square in the big one round the ball)
// decides the spin, the pace and the height of the flight; the preferred foot
// decides which side of the ball is struck with the inside of the foot (his
// natural curl) and which with the outside (the "trivela": less curl, less
// pace, more error), and the side his run-up comes from; the HUD says it in
// words, and the aim line is one continuous line.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Kick.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchHud.hpp"
#include "players/Player.hpp"
#include "raymath.h"
#include "render/MatchScene.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& contactDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("freekick-contact-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig contactConfig(uint64_t seed, int humanTeam) {
  Database& db = contactDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = humanTeam;
  cfg.halfMinutes = 10.0f;
  cfg.seed = seed;
  return cfg;
}

// A match past its kick-off (the human's kick-off taken for him).
struct ContactLab {
  Match m;
  explicit ContactLab(uint64_t seed, int humanTeam = -1) : m(contactConfig(seed, humanTeam)) {
    for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
      PlayerCommand c;
      if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled()) {
        c.kick = true;
        c.order = KickOrder{KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
      }
      m.setHumanCommand(c);
      m.step();
    }
    m.setHumanCommand(PlayerCommand{});
  }
  Vector2 spotFor(int team, float fromGoal, float side) const {
    return Vector2{static_cast<float>(m.attackDir(team)) * (kHalfLength - fromGoal), side};
  }
  // every player of `team` kicks with `foot`
  void footOf(int team, Foot foot) {
    for (int k = 0; k < kPlayersPerTeam; ++k) m.players[static_cast<size_t>(m.first(team) + k)].info.foot = foot;
  }
};

Skills specialist() {
  Skills s{};
  s.finishing = 0.85f;
  s.shotPower = 0.8f;
  s.longShots = 0.85f;
  s.crossing = 0.85f;
  s.composure = 0.8f;
  s.control = 0.8f;
  return s;
}

// A free kick struck at `contact` by a right- or left-footed taker.
KickInput contactKick(const Skills& sk, Vector2 from, Vector2 target, float aimHeight, Vector2 contact, bool rightFooted,
                      float power = 0.7f) {
  KickInput in;
  in.order = KickOrder{KickType::Shot, target, power, -1, aimHeight};
  in.order.shaped = true;
  in.order.contactSet = true;
  in.order.contact = contact;
  in.ballPos = Vector3{from.x, kBallRadius, from.y};
  in.playerPos = Vector2{from.x - 0.5f, from.y};
  in.playerFacing = angleOf(Vector2{target.x - from.x, target.y - from.y});
  in.attackDir = target.x > 0.0f ? 1 : -1;
  in.sk = &sk;
  in.exact = true;
  in.rightFooted = rightFooted;
  return in;
}

bool crossingX(const std::vector<Vector3>& path, float goalX, Vector3* hit, size_t* at = nullptr) {
  for (size_t k = 1; k < path.size(); ++k) {
    float a = path[k - 1].x - goalX, b = path[k].x - goalX;
    if ((a <= 0.0f) != (b <= 0.0f)) {
      *hit = Vector3Lerp(path[k - 1], path[k], a / (a - b));
      if (at) *at = k;
      return true;
    }
  }
  return false;
}

// Largest sideways distance of a path from the straight line between its
// first point and `end`, signed: + to the right of the kicker looking along it.
float sideways(const std::vector<Vector3>& path, Vector3 end) {
  Vector2 a{path[0].x, path[0].z}, b{end.x, end.z};
  Vector2 d = norm(Vector2{b.x - a.x, b.y - a.y});
  Vector2 right{-d.y, d.x};
  float best = 0.0f;
  for (const Vector3& p : path) {
    if ((p.x - a.x) * d.x + (p.z - a.y) * d.y > dist(a, b)) break;
    float s = (p.x - a.x) * right.x + (p.z - a.y) * right.y;
    if (std::fabs(s) > std::fabs(best)) best = s;
  }
  return best;
}

// Lateral offset of a run-up mark from the line of the kick: + to the
// kicker's left (a right-footed angle).
float markSide(const RestartState& r) {
  Vector2 d = r.kickDir;
  Vector2 left{d.y, -d.x};
  return (r.mark.x - r.spot.x) * left.x + (r.mark.y - r.spot.y) * left.y;
}

}  // namespace

TEST_CASE("falta (contato): no lado direito da bola curva para a esquerda, no esquerdo para a direita — destro e canhoto") {
  BallPhysics physics;
  Skills sk = specialist();
  Vector2 from{kHalfLength - 23.0f, -1.0f};
  Vector2 target{kHalfLength, 1.5f};
  for (bool rightFooted : {true, false}) {
    float bend[2] = {};
    for (int side = 0; side < 2; ++side) {
      Vector2 c{side == 0 ? 0.6f : -0.6f, -0.25f};  // under the middle, on the right / left side
      std::vector<Vector3> path = kickPath(contactKick(sk, from, target, 0.6f, c, rightFooted), physics, 1.0f / 60.0f, 3.0f);
      Vector3 hit;
      REQUIRE(crossingX(path, kHalfLength, &hit));
      bend[side] = sideways(path, hit);
      CHECK(std::fabs(hit.z - target.y) < 0.3f);  // still where it was aimed
    }
    std::printf("    %s: tocada à direita, desvio %+.2f m (curva para a esquerda); à esquerda, %+.2f m (curva para a direita)\n",
                rightFooted ? "destro" : "canhoto", bend[0], bend[1]);
    // a ball bending to the left goes out to the right of the straight line first
    CHECK(bend[0] > 0.2f);
    CHECK(bend[1] < -0.2f);
    // the inside of his foot (the right side of the ball for a right-footed
    // taker) bends it more than the outside of it
    float inside = rightFooted ? bend[0] : -bend[1], outside = rightFooted ? -bend[1] : bend[0];
    CHECK(inside > outside + 0.08f);
  }
}

TEST_CASE("falta (contato): embaixo no centro a trajetória é a mais alta; no centro, a mais direta e rápida; em cima cai mais rápido") {
  BallPhysics physics;
  Skills sk = specialist();
  Vector2 from{kHalfLength - 22.0f, 0.0f};
  Vector2 target{kHalfLength, 2.5f};
  struct Flight {
    float apex = 0.0f, time = 0.0f, fall = 0.0f, launch = 0.0f;
  };
  auto fly = [&](Vector2 c) {
    std::vector<Vector3> path = kickPath(contactKick(sk, from, target, 0.55f, c, true), physics, 1.0f / 60.0f, 3.0f);
    Flight f;
    for (const Vector3& p : path) f.apex = std::max(f.apex, p.y);
    Vector3 hit;
    size_t at = 0;
    REQUIRE(crossingX(path, kHalfLength, &hit, &at));
    f.time = static_cast<float>(at) / 60.0f;
    f.fall = at > 6 ? (path[at - 6].y - path[at - 1].y) * 12.0f : 0.0f;
    Rng rng(1);
    KickResult r = solveKick(contactKick(sk, from, target, 0.55f, c, true), physics, rng);
    f.launch = Vector3Length(r.vel);
    return f;
  };
  Flight under = fly({0.0f, -0.75f}), middle = fly({0.0f, 0.0f}), over = fly({0.0f, 0.75f});
  std::printf("    embaixo: ápice %.2f m, %.2f s, %.1f m/s | centro: %.2f m, %.2f s, %.1f m/s | em cima: %.2f m, %.2f s, %.1f m/s\n",
              under.apex, under.time, under.launch, middle.apex, middle.time, middle.launch, over.apex, over.time, over.launch);
  std::printf("    queda nos últimos 0,1 s: embaixo %.1f, centro %.1f, em cima %.1f m/s\n", under.fall, middle.fall, over.fall);
  CHECK(under.apex > middle.apex + 0.2f);  // the highest
  CHECK(under.apex > over.apex);
  CHECK(middle.apex < over.apex);          // the most direct
  CHECK(middle.launch > under.launch + 1.0f);
  CHECK(middle.time < under.time);         // and gets there first
  CHECK(over.fall > middle.fall + 0.4f);   // over the middle: it dips
}

TEST_CASE("falta (contato): trivela e borda da bola erram mais; a trivela sai mais devagar que a parte interna") {
  BallPhysics physics;
  Skills sk = specialist();
  Vector2 from{kHalfLength - 24.0f, 2.0f};
  Vector2 target{kHalfLength, -2.0f};
  auto spread = [&](Vector2 c, float* pace) {
    double sum = 0.0;
    float speed = 0.0f;
    for (uint64_t seed = 1; seed <= 400; ++seed) {
      KickInput in = contactKick(sk, from, target, 0.6f, c, true);
      in.exact = false;
      Rng rng(seed * 7919u);
      KickResult r = solveKick(in, physics, rng);
      sum += std::fabs(r.errorAngle);
      speed += Vector3Length(r.vel);
    }
    *pace = speed / 400.0f;
    return static_cast<float>(sum / 400.0);
  };
  float paceIn, paceOut, paceEdge;
  float inside = spread({0.55f, -0.2f}, &paceIn), outside = spread({-0.55f, -0.2f}, &paceOut);
  float edge = spread({0.97f, -0.2f}, &paceEdge);
  std::printf("    erro médio: parte interna %.4f rad, trivela %.4f rad, borda %.4f rad | velocidade %.1f / %.1f m/s\n", inside, outside,
              edge, paceIn, paceOut);
  CHECK(outside > inside * 1.15f);
  CHECK(edge > inside * 1.05f);
  CHECK(paceOut < paceIn);
}

TEST_CASE("falta (contato): ordens antigas (curva e altura do efeito) dão o mesmo ponto; o ponto fica na bola") {
  KickOrder o;
  o.shaped = true;
  o.curl = 0.6f;
  o.dip = -0.3f;
  Vector2 c = kickContact(o);
  CHECK(std::fabs(c.x - -0.6f) < 1e-6f);  // curl to the right: struck on the left of the ball
  CHECK(std::fabs(c.y - -0.3f) < 1e-6f);
  o.contactSet = true;
  o.contact = Vector2{0.2f, 0.4f};
  c = kickContact(o);
  CHECK(std::fabs(c.x - 0.2f) < 1e-6f);
  CHECK(std::fabs(c.y - 0.4f) < 1e-6f);
  o.contact = Vector2{3.0f, -4.0f};  // off the ball: brought back to its edge
  c = kickContact(o);
  CHECK(std::fabs(std::sqrt(c.x * c.x + c.y * c.y) - 1.0f) < 1e-5f);
  CHECK(std::fabs(c.x - 0.6f) < 1e-5f);
  // the inside of the foot: the right side of the ball for a right-footed kicker
  CHECK(insideOfFoot({0.5f, 0.0f}, true) > 0.0f);
  CHECK(insideOfFoot({0.5f, 0.0f}, false) < 0.0f);
}

TEST_CASE("falta (pé preferido): destro vem pela esquerda, canhoto pela direita; parte interna abre a corrida, centro e trivela fecham") {
  for (Foot foot : {Foot::Right, Foot::Left}) {
    ContactLab lab(41, 0);
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    lab.footOf(0, foot);
    MatchAccess::startRestart(m, RestartKind::FreeKick, 0, lab.spotFor(0, 22.0f, 3.0f));
    for (int k = 0; k < 60 && !m.skipRestartPrep(); ++k) m.step();
    REQUIRE(m.restart.stage == PrepStage::Set);
    int taker = m.restart.taker;
    REQUIRE(taker >= 0);
    bool right = foot == Foot::Right;
    CHECK(m.players[static_cast<size_t>(taker)].info.rightFooted() == right);
    float natural = markSide(m.restart);  // nothing chosen yet: his natural curl, the widest angle
    // the inside of his foot, the middle of the ball, the outside of his foot
    float in = right ? 0.6f : -0.6f;
    m.setFreeKickContact(Vector2{in, -0.2f});
    float wide = markSide(m.restart);
    m.setFreeKickContact(Vector2{0.0f, 0.0f});
    float middle = markSide(m.restart);
    m.setFreeKickContact(Vector2{-in, -0.2f});
    float outside = markSide(m.restart);
    std::printf("    %s: marca a %+.2f m da linha do chute (natural), %+.2f (parte interna), %+.2f (centro), %+.2f (trivela)\n",
                right ? "destro" : "canhoto", natural, wide, middle, outside);
    float sign = right ? 1.0f : -1.0f;  // + to his left
    CHECK(natural * sign > 1.5f);
    CHECK(wide * sign > 1.4f);
    CHECK(middle * sign > 0.6f);
    CHECK(middle * sign < wide * sign - 0.3f);
    CHECK(outside * sign > 0.2f);
    CHECK(outside * sign < middle * sign - 0.2f);
    // he walks to the start of the run-up that strike needs
    for (int k = 0; k < 60 * 4; ++k) m.step();
    CHECK(dist(m.players[static_cast<size_t>(taker)].body.pos, m.restart.mark) < 0.45f);
    CHECK(m.phase() == Phase::Restart);
    // the penalty: the run-up on the side of his kicking foot too
    MatchAccess::startRestart(m, RestartKind::Penalty, 0, Vector2{static_cast<float>(m.attackDir(0)) * (kHalfLength - 11.0f), 0.0f});
    REQUIRE(m.restart.taker >= 0);
    std::printf("      pênalti: marca a %+.2f m da linha do chute\n", markSide(m.restart));
    CHECK(markSide(m.restart) * sign > 0.4f);
  }
}

TEST_CASE("falta (chute): o batedor bate com o pé preferido e o corpo guarda o ponto de contato para a animação") {
  ContactLab lab(43, 0);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  lab.footOf(0, Foot::Left);
  MatchAccess::startRestart(m, RestartKind::FreeKick, 0, lab.spotFor(0, 24.0f, -2.0f));
  for (int k = 0; k < 60 && !m.skipRestartPrep(); ++k) m.step();
  REQUIRE(m.restart.stage == PrepStage::Set);
  int taker = m.restart.taker;
  Vector2 contact{-0.5f, -0.3f};  // the inside of his left foot, under the middle
  m.setFreeKickContact(contact);
  KickOrder o{KickType::Shot, Vector2{m.oppGoal(0).x, 2.4f}, 0.72f, -1, 0.7f};
  o.shaped = true;
  o.contactSet = true;
  o.contact = contact;
  o.curl = -contact.x;
  o.dip = contact.y;
  bool sawKick = false, shaped = false;
  Vector2 kept{9.0f, 9.0f};
  for (int k = 0; k < 60 * 10 && m.phase() == Phase::Restart; ++k) {
    PlayerCommand c;
    if (m.restart.ready && m.restart.stage == PrepStage::Set && !m.restart.runQueued) {
      c.kick = true;
      c.order = o;
    }
    m.setHumanCommand(c);
    m.step();
    const Body& b = m.players[static_cast<size_t>(taker)].body;
    if (b.act == Act::Kick && !sawKick) {
      sawKick = true;
      shaped = b.actShaped;
      kept = b.actContact;
    }
  }
  REQUIRE(sawKick);
  CHECK(shaped);
  CHECK(dist(kept, contact) < 1e-4f);
  CHECK(m.lastKicker == taker);
  // a ball bending to the right off the inside of the left foot
  for (int k = 0; k < 10; ++k) m.step();
  Vector3 fwd = m.ball.vel;
  float spinSide = m.ball.spin.y;
  CHECK(Vector3Length(fwd) > 10.0f);
  CHECK(std::fabs(spinSide) > 5.0f);
}

TEST_CASE("falta (CPU): o cobrador bate quase sempre com a parte interna do pé, nunca na borda da bola") {
  int shots = 0, inside = 0, edge = 0, lefties = 0;
  for (uint64_t seed = 300; seed < 330; ++seed) {
    ContactLab lab(seed);
    Match& m = lab.m;
    if (m.phase() != Phase::Play) continue;
    if (seed % 3 == 0) lab.footOf(0, Foot::Left);
    MatchAccess::startRestart(m, RestartKind::FreeKick, 0, lab.spotFor(0, 20.0f + static_cast<float>(seed % 7),
                                                                         static_cast<float>(static_cast<int>(seed % 9) - 4)));
    for (int k = 0; k < 60 * 40 && m.phase() == Phase::Restart && m.restart.stage != PrepStage::RunUp; ++k) m.step();
    if (m.restart.stage != PrepStage::RunUp) continue;
    const KickOrder& o = m.restart.runOrder;
    if (!o.shaped) continue;  // played short
    ++shots;
    bool right = m.players[static_cast<size_t>(m.restart.taker)].info.rightFooted();
    lefties += right ? 0 : 1;
    CHECK(o.contactSet);
    inside += insideOfFoot(o.contact, right) > 0.0f ? 1 : 0;
    edge += len(o.contact) > 0.81f ? 1 : 0;
  }
  std::printf("    %d cobranças diretas (%d de canhotos): %d com a parte interna do pé, %d na borda da bola\n", shots, lefties, inside,
              edge);
  CHECK(shots >= 12);
  CHECK(lefties >= 3);
  CHECK(inside * 100 >= shots * 70);
  CHECK(edge == 0);
}

TEST_CASE("jogador: pé preferido salvo só quando escolhido; arquivos sem ele continuam iguais (pé gerado)") {
  Player p;
  p.id = "teste-pe";
  p.name = "Teste";
  p.positions = {Pos::CM};
  Json j = playerToJson(p);
  CHECK(!j.contains("preferredFoot"));  // nothing chosen: nothing written
  Player back;
  REQUIRE(playerFromJson(j, back, nullptr));
  CHECK(!back.foot.has_value());
  CHECK(back.preferredFoot() == generatedFoot("teste-pe"));
  p.foot = Foot::Left;
  j = playerToJson(p);
  REQUIRE(j.contains("preferredFoot"));
  CHECK(j["preferredFoot"].get<std::string>() == "left");
  REQUIRE(playerFromJson(j, back, nullptr));
  REQUIRE(back.foot.has_value());
  CHECK(*back.foot == Foot::Left);
  CHECK(!back.rightFooted());
  j["preferredFoot"] = "ambos";  // not a foot: the generated one
  REQUIRE(playerFromJson(j, back, nullptr));
  CHECK(!back.foot.has_value());
  CHECK(footFromKey("right") == Foot::Right);
  CHECK(std::string(footNamePt(Foot::Left)) == "Esquerdo");
  // drawn for the players of the database: about four in five right-footed
  int right = 0, total = 0;
  for (const Club* club : contactDb().allClubs()) {
    for (const Player& q : contactDb().squad(club->id)) {
      right += q.rightFooted() ? 1 : 0;
      ++total;
      CHECK(!q.foot.has_value());  // (not in the data: the game draws it)
    }
  }
  std::printf("    %d jogadores do banco de dados: %d destros (%.0f%%)\n", total, right, 100.0 * right / std::max(1, total));
  REQUIRE(total > 500);
  CHECK(right * 100 > total * 70);
  CHECK(right * 100 < total * 86);
}

TEST_CASE("HUD da falta: o ponto de contato em palavras — onde na bola, o que a bola faz, o pé e a parte dele") {
  using matchday::freeKickContactText;
  matchday::ContactText t = freeKickContactText({0.6f, -0.5f}, true);
  CHECK(t.where == "Embaixo à direita");
  CHECK(t.effect.find("Curva para a esquerda") == 0);
  CHECK(t.effect.find("trajetória alta") != std::string::npos);
  CHECK(t.foot == "Pé direito · parte interna");
  t = freeKickContactText({-0.6f, -0.5f}, true);
  CHECK(t.where == "Embaixo à esquerda");
  CHECK(t.effect.find("Curva para a direita") == 0);
  CHECK(t.foot == "Pé direito · parte externa (trivela)");
  t = freeKickContactText({-0.6f, -0.5f}, false);
  CHECK(t.foot == "Pé esquerdo · parte interna");
  t = freeKickContactText({0.0f, -0.6f}, true);
  CHECK(t.where == "Embaixo");
  CHECK(t.effect.find("Sem curva") == 0);
  t = freeKickContactText({0.0f, 0.0f}, true);
  CHECK(t.where == "No meio da bola");
  CHECK(t.effect == "Mais direta e mais forte");
  CHECK(t.foot == "Pé direito · peito do pé");
  t = freeKickContactText({0.1f, 0.6f}, false);
  CHECK(t.where == "Em cima");
  CHECK(t.effect.find("cai rápido") != std::string::npos);
  t = freeKickContactText({-0.7f, 0.0f}, true);
  CHECK(t.where == "No lado esquerdo");

  // the big square round the ball, the small one where the foot meets it
  Rectangle f = matchday::MatchHud::contactFrame({960.0f, 600.0f}, 1.0f);
  CHECK(std::fabs(f.x + f.width * 0.5f - 960.0f) < 0.01f);
  CHECK(std::fabs(f.y + f.height * 0.5f - 600.0f) < 0.01f);
  Vector2 c{f.x + f.width * 0.5f, f.y + f.height * 0.5f};
  Vector2 br = matchday::MatchHud::contactMarker(f, {0.6f, -0.5f});
  CHECK(br.x > c.x + 20.0f);  // to the right
  CHECK(br.y > c.y + 20.0f);  // and down (the bottom of the ball)
  Vector2 edgeP = matchday::MatchHud::contactMarker(f, {5.0f, 0.0f});  // kept on the ball's outline
  CHECK(std::fabs(edgeP.x - (c.x + f.width * matchday::MatchHud::kContactBall * 0.5f)) < 0.01f);
  // kept on the screen, above the free-kick panel
  Rectangle low = matchday::MatchHud::contactFrame({1900.0f, 1060.0f}, 1.0f);
  CHECK(low.x + low.width <= 1920.0f);
  CHECK(low.y + low.height <= 1080.0f - 200.0f);
}

TEST_CASE("mira da falta: a trajetória é uma linha contínua, da bola até onde é mostrada") {
  // a real preview: a curled, dipping free kick
  BallPhysics physics;
  Skills sk = specialist();
  Vector2 from{kHalfLength - 25.0f, -3.0f};
  std::vector<Vector3> path =
      kickPath(contactKick(sk, from, Vector2{kHalfLength, 2.6f}, 0.75f, Vector2{0.55f, -0.3f}, true), physics, 1.0f / 30.0f, 3.2f);
  REQUIRE(path.size() > 10);
  float shown = 0.55f * 25.0f;
  std::vector<Vector3> line = render::MatchScene::flightLine(path.data(), static_cast<int>(path.size()), shown);
  REQUIRE(line.size() > 20);
  float worstGap = 0.0f, lastAlong = -1.0f;
  bool forward = true;
  for (size_t k = 1; k < line.size(); ++k) {
    worstGap = std::max(worstGap, Vector3Distance(line[k - 1], line[k]));
    float along = std::fabs(line[k].x - from.x);
    forward = forward && along >= lastAlong - 1e-4f;
    lastAlong = along;
  }
  std::printf("    %zu pontos, maior trecho entre dois %.3f m, termina a %.2f m (mostrado %.2f m)\n", line.size(), worstGap,
              std::fabs(line.back().x - from.x), shown);
  CHECK(Vector3Distance(line.front(), path.front()) < 1e-5f);  // out of the ball
  CHECK(worstGap < 0.3f);                                       // no gaps: one line
  CHECK(forward);
  CHECK(std::fabs(std::fabs(line.back().x - from.x) - shown) < 0.01f);  // up to where it is shown
  // it follows the path: every point of the path within the part shown is on it
  for (const Vector3& p : path) {
    if (std::fabs(p.x - from.x) > shown) break;
    float best = 1e9f;
    for (const Vector3& q : line) best = std::min(best, Vector3Distance(p, q));
    CHECK(best < 1e-3f);
  }
}
