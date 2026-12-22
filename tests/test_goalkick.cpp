// Goal kick (Etapa 3, bug 3): the keeper does not chase a shot that is going
// out; once the referee gives the goal kick he goes behind his goal, picks up
// a ball (the one that went out if it stopped there, otherwise a spare one by
// the advertising boards), carries it, puts it down in the goal area, walks
// back to the start of his run-up and strikes it on the run. Only one ball is
// ever on show, and the preparation can be skipped into a consistent state.
#include <algorithm>
#include <cmath>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& goalKickDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("goalkick-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig goalKickConfig(uint64_t seed, int human) {
  Database& db = goalKickDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = human;
  cfg.halfMinutes = 5.0f;
  cfg.seed = seed;
  return cfg;
}

// Plays past the kick-off (the human, if any, takes it).
void pastKickoff(Match& m) {
  for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
    PlayerCommand c;
    if (m.phase() == Phase::Kickoff && m.restart.taker == m.controlled()) {
      c.kick = true;
      c.order = KickOrder{KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
    }
    m.setHumanCommand(c);
    m.step();
  }
}

// A shot by `team`'s centre forward that misses the goal at the end it
// attacks: the ball is struck from `from` with the velocity `vel` (along the
// attacking direction for x). Nobody else is near it.
void missedShot(Match& m, int team, Vector3 from, Vector3 vel) {
  int end = m.attackDir(team);
  int shooter = team * 11 + 9;
  m.ball = BallState{};
  m.ball.pos = Vector3{static_cast<float>(end) * from.x, from.y, from.z};
  m.ball.vel = Vector3{static_cast<float>(end) * vel.x, vel.y, vel.z};
  m.ball.onGround = from.y <= kBallRadius + 0.01f;
  m.owner = -1;
  m.lastTouch = shooter;
  m.lastTeam = team;
  m.lastKicker = shooter;
  m.lastKickType = KickType::Shot;
  m.players[shooter].body.pos = Vector2{static_cast<float>(end) * (from.x - 1.0f), from.z - 0.5f};
  // the defenders and attackers out of the way (they do not touch it)
  for (int i = 0; i < 22; ++i) {
    if (i == shooter || m.players[i].keeper) continue;
    Body& b = m.players[i].body;
    if (std::fabs(b.pos.x - m.ball.pos.x) < 14.0f && std::fabs(b.pos.y - m.ball.pos.z) < 12.0f)
      b.pos = Vector2{static_cast<float>(end) * 25.0f, b.pos.y};
  }
}

// What happened from the shot to the goal kick being taken.
struct GoalKickRun {
  bool goalKick = false;          // the referee gave a goal kick
  bool taken = false;             // and it was taken (the ball in play)
  int keeper = -1;
  int end = 0;                    // the goal it was taken at
  float keeperPastLine = 0.0f;    // the furthest the keeper went beyond his goal line while the ball was in play (m)
  std::vector<PrepStage> stages;  // the preparation stages, in order
  int jumps = 0;                  // steps in which the ball moved more than 0.6 m (a ball swapped)
  float jumpKeeperDist = 1e9f;    // keeper to the ball after the swap
  bool spare = false;
  bool fetchOwn = false;
  float carryDist = 0.0f;         // furthest the ball was from the keeper while he carried it
  bool kickerWasKeeper = false;
  Vector2 kickFrom{0.0f, 0.0f};   // where the ball was struck from
  float prepSeconds = 0.0f;       // from the goal kick to the ball in play
};

GoalKickRun runToGoalKick(Match& m, int defending, float maxSecs = 40.0f) {
  GoalKickRun r;
  r.keeper = m.keeperOf(defending);
  r.end = -m.attackDir(defending);
  float t0 = 0.0f;
  for (int k = 0; k < static_cast<int>(maxSecs * 60.0f); ++k) {
    m.setHumanCommand(PlayerCommand{});
    Vector3 before = m.ball.pos;
    Phase was = m.phase();
    m.step();
    const Body& kb = m.players[r.keeper].body;
    if (m.phase() == Phase::Play && was == Phase::Play && !r.goalKick)
      r.keeperPastLine = std::max(r.keeperPastLine, static_cast<float>(r.end) * kb.pos.x - kHalfLength);
    if (m.phase() == Phase::Restart && m.restart.kind == RestartKind::GoalKick) {
      if (!r.goalKick) t0 = m.simTime();
      r.goalKick = true;
      const RestartState& rs = m.restart;
      if (r.stages.empty() || r.stages.back() != rs.stage) r.stages.push_back(rs.stage);
      if (was == Phase::Restart && std::hypot(m.ball.pos.x - before.x, m.ball.pos.z - before.z) > 0.6f) {
        ++r.jumps;
        r.jumpKeeperDist = std::min(r.jumpKeeperDist, dist(kb.pos, m.ballGround()));
      }
      r.spare = r.spare || rs.spare;
      r.fetchOwn = r.fetchOwn || rs.fetchOwn;
      if (rs.stage == PrepStage::Carry && kb.holdingBall)
        r.carryDist = std::max(r.carryDist, dist(kb.pos, m.ballGround()));
    }
    if (r.goalKick && was == Phase::Restart && m.phase() == Phase::Play) {
      r.taken = true;
      r.kickerWasKeeper = m.lastKicker == r.keeper;
      r.kickFrom = Vector2{before.x, before.z};
      r.prepSeconds = m.simTime() - t0;
      break;
    }
    if (m.phase() == Phase::Restart && m.restart.kind != RestartKind::GoalKick) break;  // something else
  }
  return r;
}

bool inOrder(const std::vector<PrepStage>& got, const std::vector<PrepStage>& want) {
  size_t j = 0;
  for (PrepStage s : got)
    if (j < want.size() && s == want[j]) ++j;
  return j == want.size();
}

const std::vector<PrepStage> kFullPrep{PrepStage::Fetch, PrepStage::Carry, PrepStage::Place,
                                       PrepStage::StepBack, PrepStage::Set, PrepStage::RunUp};

}  // namespace

TEST_CASE("tiro de meta: o goleiro não persegue a bola que sai; busca a bola, carrega, coloca e bate") {
  Match m(goalKickConfig(61, -1));
  pastKickoff(m);
  REQUIRE(m.phase() == Phase::Play);
  // Palmeiras (team 1) shoot wide of the post at the goal Flamengo defend
  missedShot(m, 1, Vector3{kHalfLength - 18.0f, 0.4f, 4.0f}, Vector3{24.0f, 2.2f, 2.6f});
  GoalKickRun r = runToGoalKick(m, 0);
  REQUIRE(r.goalKick);
  REQUIRE(r.taken);
  // he did not go after the ball beyond his line
  CHECK(r.keeperPastLine < 0.3f);
  // the whole preparation, in order
  CHECK(inOrder(r.stages, kFullPrep));
  CHECK(r.kickerWasKeeper);
  // the ball was in his hands while he carried it, and put down in the goal area
  CHECK(r.carryDist < 1.0f);
  CHECK(static_cast<float>(r.end) * r.kickFrom.x > kHalfLength - kGoalAreaDepth - 0.05f);
  CHECK(std::fabs(r.kickFrom.y) < kGoalAreaHalfWidth + 0.05f);
  // one ball: it jumped at most once (a spare taken), and then in his hands
  CHECK(r.jumps <= 1);
  if (r.jumps == 1) {
    CHECK(r.spare);
    CHECK(r.jumpKeeperDist < 1.0f);
  }
  CHECK(r.prepSeconds < 30.0f);
}

TEST_CASE("goleiro: não corre atrás de bola rolando para fora pela linha de fundo") {
  // Slow balls rolling wide of the post, from several places and matches.
  // Before the fix the keeper went for some of them and ended up past his
  // own goal line (up to 1.2 m) while the ball was still in play: the point
  // where he would reach the ball was taken from its path beyond the line.
  int cases = 0, pastLine = 0;
  float worst = -9.0f;
  for (uint64_t seed = 100; seed < 106; ++seed) {
    for (float z0 : {-3.0f, 0.0f, 3.0f}) {
      for (float side : {5.5f, 7.0f, -4.6f, -6.0f}) {
        Match m(goalKickConfig(seed, -1));
        pastKickoff(m);
        for (int k = 0; k < 60 * 3; ++k) m.step();
        if (m.phase() != Phase::Play) continue;
        int end = m.attackDir(1);
        // from 18 m out, reaching the line ~2.2 s later rolling
        Vector3 from{kHalfLength - 18.0f, kBallRadius, z0};
        Vector3 vel{18.5f / 2.2f, 0.0f, (side - z0) / 2.2f};
        missedShot(m, 1, from, vel);
        m.shotInFlight = true;
        int keeper = m.keeperOf(0);
        float past = -9.0f;
        for (int k = 0; k < 60 * 6 && m.phase() == Phase::Play; ++k) {
          m.step();
          if (m.phase() != Phase::Play) break;
          past = std::max(past, static_cast<float>(end) * m.players[keeper].body.pos.x - kHalfLength);
        }
        ++cases;
        if (past > 0.3f) ++pastLine;
        worst = std::max(worst, past);
      }
    }
  }
  CHECK(cases >= 60);
  CHECK(pastLine == 0);
  CHECK(worst < 0.3f);
}

TEST_CASE("tiro de meta: a bola que para atrás do gol é a que o goleiro busca, sem trocas") {
  Match m(goalKickConfig(62, -1));
  pastKickoff(m);
  REQUIRE(m.phase() == Phase::Play);
  // a slow ball rolling over the goal line wide of the post: it stops behind it
  missedShot(m, 1, Vector3{kHalfLength - 1.5f, kBallRadius, 7.0f}, Vector3{4.5f, 0.0f, 0.3f});
  GoalKickRun r = runToGoalKick(m, 0);
  REQUIRE(r.goalKick);
  REQUIRE(r.taken);
  CHECK(r.fetchOwn);
  CHECK(!r.spare);
  CHECK(r.jumps == 0);  // the same ball, never moved by hand
  CHECK(inOrder(r.stages, kFullPrep));
  CHECK(r.kickerWasKeeper);
}

TEST_CASE("tiro de meta: bola na arquibancada, o goleiro pega uma reserva junto às placas") {
  Match m(goalKickConfig(63, -1));
  pastKickoff(m);
  REQUIRE(m.phase() == Phase::Play);
  // a shot high over the bar and into the crowd behind the goal
  missedShot(m, 1, Vector3{kHalfLength - 20.0f, 0.6f, 1.0f}, Vector3{30.0f, 7.0f, 0.4f});
  GoalKickRun r = runToGoalKick(m, 0);
  REQUIRE(r.goalKick);
  REQUIRE(r.taken);
  CHECK(r.spare);
  CHECK(!r.fetchOwn);
  // the ball that went out comes into his hands as he picks up the spare:
  // one swap, at the keeper's feet (never two balls on show)
  CHECK(r.jumps == 1);
  CHECK(r.jumpKeeperDist < 1.0f);
  CHECK(r.keeperPastLine < 0.3f);
  CHECK(inOrder(r.stages, kFullPrep));
}

TEST_CASE("tiro de meta: pular a preparação deixa bola, goleiro e regras coerentes") {
  Match m(goalKickConfig(64, -1));
  pastKickoff(m);
  REQUIRE(m.phase() == Phase::Play);
  missedShot(m, 1, Vector3{kHalfLength - 20.0f, 0.6f, 1.0f}, Vector3{30.0f, 7.0f, 0.4f});
  int keeper = m.keeperOf(0);
  for (int k = 0; k < 60 * 6 && !(m.phase() == Phase::Restart && m.restart.stageTime > 1.0f); ++k) m.step();
  REQUIRE(m.phase() == Phase::Restart);
  REQUIRE(m.restart.kind == RestartKind::GoalKick);
  REQUIRE(m.restart.stage == PrepStage::Fetch);
  CHECK(m.skipRestartPrep());
  const RestartState& rs = m.restart;
  CHECK(rs.stage == PrepStage::Set);
  CHECK(rs.placed);
  // the ball on the spot, still; the keeper at the start of his run-up, empty-handed
  CHECK(dist(m.ballGround(), rs.spot) < 0.01f);
  CHECK(Vector3Length(m.ball.vel) < 0.01f);
  CHECK(!m.players[keeper].body.holdingBall);
  CHECK(m.players[keeper].body.act == Act::None);
  CHECK(dist(m.players[keeper].body.pos, rs.mark) < 0.01f);
  // nothing more to skip
  CHECK(!m.skipRestartPrep());
  // and the goal kick is taken as usual, by him, from that spot
  Vector2 spot = rs.spot;
  bool taken = false;
  for (int k = 0; k < 60 * 15 && !taken; ++k) {
    Vector3 before = m.ball.pos;
    m.step();
    if (m.phase() == Phase::Play) {
      taken = true;
      CHECK(m.lastKicker == keeper);
      CHECK(dist(Vector2{before.x, before.z}, spot) < 0.05f);
    }
  }
  CHECK(taken);
}

TEST_CASE("tiro de meta: o humano manda bater e o goleiro corre para a bola antes do chute") {
  // Flamengo (team 0) is the human's: the keeper still fetches and places the
  // ball himself; the kick ordered at the start of his run-up goes after it
  Match m(goalKickConfig(65, 0));
  pastKickoff(m);
  REQUIRE(m.phase() == Phase::Play);
  missedShot(m, 1, Vector3{kHalfLength - 18.0f, 0.4f, 4.0f}, Vector3{24.0f, 2.2f, 2.6f});
  int keeper = m.keeperOf(0);
  std::vector<PrepStage> stages;
  bool taken = false;
  bool orderedEarly = false;
  for (int k = 0; k < 60 * 40 && !taken; ++k) {
    PlayerCommand c;
    // the human keeps asking for the kick throughout the preparation
    if (m.phase() == Phase::Restart && m.restart.kind == RestartKind::GoalKick) {
      c.kick = true;
      c.order = KickOrder{KickType::GoalKick, Vector2{0.0f, 0.0f}, 0.7f, -1, -1.0f};
      if (m.restart.stage == PrepStage::Fetch || m.restart.stage == PrepStage::Carry) orderedEarly = true;
      if (stages.empty() || stages.back() != m.restart.stage) stages.push_back(m.restart.stage);
    }
    m.setHumanCommand(c);
    Phase was = m.phase();
    m.step();
    if (was == Phase::Restart && m.phase() == Phase::Play) {
      taken = true;
      CHECK(m.lastKicker == keeper);
    }
  }
  CHECK(orderedEarly);
  CHECK(taken);
  CHECK(inOrder(stages, kFullPrep));
}

TEST_CASE("tiro de meta: só nos tiros de meta de verdade (escanteio e reinício direto não buscam bola)") {
  Match m(goalKickConfig(66, -1));
  pastKickoff(m);
  REQUIRE(m.phase() == Phase::Play);
  // a restart started directly (tests, the screenshot tour): no preparation
  int end = -m.attackDir(0);
  MatchAccess::startRestart(m, RestartKind::GoalKick, 0, Vector2{static_cast<float>(end) * (kHalfLength - 5.0f), 5.5f});
  CHECK(m.restart.stage == PrepStage::None);
  for (int k = 0; k < 60 * 20 && m.phase() != Phase::Play; ++k) m.step();
  CHECK(m.phase() == Phase::Play);

  // a defender's touch puts it out over his own line: a corner, no goal
  // kick's fetch (no spare ball from behind the goal): the corner's own
  // preparation, the ball brought back by the flag (official Etapa 3, 6.3)
  Match c(goalKickConfig(67, -1));
  pastKickoff(c);
  REQUIRE(c.phase() == Phase::Play);
  missedShot(c, 1, Vector3{kHalfLength - 3.0f, 0.3f, 12.0f}, Vector3{14.0f, 0.5f, 0.0f});
  c.lastTouch = 3;  // a Flamengo defender
  c.lastTeam = 0;
  c.lastKicker = 3;
  bool corner = false;
  for (int k = 0; k < 60 * 4 && !corner; ++k) {
    c.step();
    if (c.phase() == Phase::Restart) {
      corner = c.restart.kind == RestartKind::Corner;
      CHECK(c.restart.stage == PrepStage::Fetch);
      CHECK(!c.restart.spare);
      const Vector2 flag{c.restart.spot.x > 0.0f ? kHalfLength : -kHalfLength, c.restart.spot.y > 0.0f ? kHalfWidth : -kHalfWidth};
      CHECK(dist(c.restart.fetchAt, flag) < 3.0f);
      break;
    }
  }
  CHECK(corner);
}
