// Corner and penalty cameras (Etapa 2.5, item 10): the corner shows the
// taker, the ball and the box while it is prepared and follows the cross; the
// penalty camera goes through its states (preparation, taker at the ball, the
// kick, the ball, the result, back to play), follows a missed kick until the
// situation is over and never cuts when the ball crosses the goal line; going
// back to the main camera is a smooth move.
#include <algorithm>
#include <cmath>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/CameraDirector.hpp"
#include "raymath.h"
#include "render/MatchCamera.hpp"

using namespace rsf;
using match::Phase;
using match::RestartKind;
using matchday::CameraShot;

namespace {

Database& cameraLabDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("camera-lab-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

match::MatchConfig labConfig(uint64_t seed, int humanTeam = -1) {
  Database& db = cameraLabDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = humanTeam;
  cfg.halfMinutes = 10.0f;
  cfg.seed = seed;
  return cfg;
}

bool inside(Vector3 s, Rectangle r, float tol) {
  return s.z > 1.0f && s.x >= r.x - tol && s.x <= r.x + r.width + tol && s.y >= r.y - tol && s.y <= r.y + r.height + tol;
}

constexpr Rectangle kWholeScreen{0.0f, 0.0f, 1.0f, 1.0f};

// A match (CPU x CPU unless humanTeam says otherwise) with the camera
// director, stepped as the match screen does: one simulation step, then the
// camera for the frame.
struct CameraLab {
  match::Match m;
  render::MatchCamera cam;
  matchday::CameraDirector director;
  float aspect = 16.0f / 9.0f;
  float maxMove = 0.0f;    // largest camera movement in one frame since resetMotion()
  float maxTurn = 0.0f;    // largest change of the camera's direction in one frame (degrees)
  Vector3 lastPos{}, lastDir{};
  bool haveLast = false;

  explicit CameraLab(uint64_t seed, int humanTeam = -1) : m(labConfig(seed, humanTeam)) {
    for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
      match::PlayerCommand c;
      if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled()) {
        c.kick = true;
        c.order = match::KickOrder{match::KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
      }
      m.setHumanCommand(c);
      frame();
    }
    m.setHumanCommand(match::PlayerCommand{});
  }

  matchday::CameraInputs inputs() const {
    matchday::CameraInputs in;
    in.ball = m.ball.pos;
    in.ballVel = m.ball.vel;
    in.hasFocus = m.owner >= 0;
    in.focus = m.owner >= 0 ? m.players[static_cast<size_t>(m.owner)].body.pos : m.ballGround();
    in.taker = m.restart.taker >= 0 ? m.players[static_cast<size_t>(m.restart.taker)].body.pos : m.restart.spot;
    in.aspect = aspect;
    return in;
  }

  void frame() {
    m.step();
    director.update(m, cam, inputs(), match::kDt);
    const Camera3D& c = cam.camera();
    Vector3 dir = Vector3Normalize(Vector3Subtract(c.target, c.position));
    if (haveLast) {
      maxMove = std::max(maxMove, Vector3Distance(c.position, lastPos));
      maxTurn = std::max(maxTurn, std::acos(std::clamp(Vector3DotProduct(dir, lastDir), -1.0f, 1.0f)) * RAD2DEG);
    }
    lastPos = c.position;
    lastDir = dir;
    haveLast = true;
  }

  void resetMotion() { maxMove = maxTurn = 0.0f; }

  Vector3 screen(Vector3 p) const { return render::screenPoint(cam.camera(), p, aspect); }
};

}  // namespace

TEST_CASE("câmera de escanteio: cobrador, bola e área na tela nos quatro cantos") {
  match::Match m(labConfig(5));
  const Rectangle safe = render::kSetPieceSafeArea;
  for (float aspect : {16.0f / 9.0f, 4.0f / 3.0f}) {
    for (int style = 0; style < render::kCameraStyleCount; ++style) {
      for (int corner = 0; corner < 4; ++corner) {
        float end = corner & 1 ? 1.0f : -1.0f, side = corner & 2 ? 1.0f : -1.0f;
        Vector2 spot{end * 52.15f, side * 33.65f};
        Vector2 in = Vector2Normalize(Vector2{-spot.x * 0.2f, -spot.y});
        Vector2 taker{spot.x - in.x, spot.y - in.y};
        render::MatchCamera cam;
        render::CameraPrefs prefs;
        prefs.style = style;
        cam.setPrefs(prefs);
        for (int f = 0; f < 30; ++f) cam.follow(m, {0.0f, 0.11f, 0.0f}, {0, 0, 0}, {0.0f, 0.0f}, false, 1.0f / 60.0f);
        for (int f = 0; f < 240; ++f) cam.corner(spot, taker, {spot.x, 0.11f, spot.y}, {0, 0, 0}, false, aspect, 1.0f / 60.0f);
        CHECK(cam.mode() == render::CamMode::Corner);
        const Camera3D& c = cam.camera();
        // the ball, the taker (head and feet), the goal, the six-yard box and
        // the penalty spot inside the part of the screen clear of the HUD
        const Vector3 pts[] = {{spot.x, 0.11f, spot.y},       {taker.x, 1.9f, taker.y},       {taker.x, 0.0f, taker.y},
                               {end * 52.5f, 2.44f, 3.66f},   {end * 52.5f, 2.44f, -3.66f},   {end * 47.0f, 0.0f, 9.16f},
                               {end * 47.0f, 0.0f, -9.16f},   {end * 41.5f, 1.9f, 0.0f},      {end * 41.5f, 0.0f, 0.0f}};
        int outside = 0;
        for (const Vector3& p : pts)
          if (!inside(render::screenPoint(c, p, aspect), safe, 0.01f)) ++outside;
        CHECK_EQ(outside, 0);
        // seen from the main camera's side, turned at most ~15 degrees, so the
        // controls (relative to the camera) keep their sense
        float yawDeg = cam.yaw() * RAD2DEG;
        CHECK(std::fabs(yawDeg + 90.0f) < 15.5f);
        CHECK(c.position.z > c.target.z);
        CHECK(c.position.y > 8.0f);
        // never beyond the goal line, where the stand behind the goal would be hidden
        CHECK(std::fabs(c.position.x) <= 52.5f + 5.05f);
      }
    }
  }
}

TEST_CASE("câmera: volta suave à câmera de jogo, sem corte, e snap encerra a transição") {
  match::Match m(labConfig(6));
  render::MatchCamera cam, ref;
  // on the penalty camera, then back to the main camera over 1.3 s
  cam.penalty({41.5f, 0.0f}, 1, 1.0f / 60.0f);
  cam.snap();
  Vector3 start = cam.camera().position;
  Vector3 ball{30.0f, 0.11f, 8.0f};
  for (int f = 0; f < 5; ++f) ref.follow(m, ball, {0, 0, 0}, {ball.x, ball.z}, false, 1.0f / 60.0f);
  float span = Vector3Distance(start, ref.camera().position);
  REQUIRE(span > 20.0f);
  cam.smoothNextChange(1.3f);
  CHECK(cam.changing());
  float firstMove = -1.0f, maxMove = 0.0f;
  Vector3 last = start;
  for (int f = 0; f < 90; ++f) {
    cam.follow(m, ball, {0, 0, 0}, {ball.x, ball.z}, false, 1.0f / 60.0f);
    ref.follow(m, ball, {0, 0, 0}, {ball.x, ball.z}, false, 1.0f / 60.0f);
    float mv = Vector3Distance(cam.camera().position, last);
    if (firstMove < 0.0f) firstMove = mv;
    maxMove = std::max(maxMove, mv);
    last = cam.camera().position;
  }
  // it starts gently (no jump on the first frame), never moves faster than an
  // eased move over 1.3 s would, and ends on the main camera
  CHECK(firstMove < 0.01f * span);
  CHECK(maxMove < 1.6f * span / (1.3f * 60.0f));
  CHECK(!cam.changing());
  CHECK(Vector3Distance(cam.camera().position, ref.camera().position) < 0.05f);
  CHECK(cam.mode() == render::CamMode::Follow);
  // a cut (snap) ends a smooth change at once
  cam.penalty({-41.5f, 0.0f}, -1, 1.0f / 60.0f);
  cam.smoothNextChange(1.3f);
  cam.follow(m, ball, {0, 0, 0}, {ball.x, ball.z}, false, 1.0f / 60.0f);
  cam.snap();
  CHECK(!cam.changing());
}

TEST_CASE("câmera de escanteio: preparação, cruzamento acompanhado e volta ao jogo") {
  const Rectangle safe = render::kSetPieceSafeArea;
  int corners = 0;
  for (uint64_t seed : {71u, 72u}) {
    for (int k = 0; k < 2; ++k) {
      CameraLab lab(seed);
      match::Match& m = lab.m;
      REQUIRE(m.phase() == Phase::Play);
      int team = k;  // both teams, one corner on each side of the pitch
      float end = static_cast<float>(m.attackDir(team));
      float side = k == 0 ? 1.0f : -1.0f;
      Vector2 spot{end * 52.15f, side * 33.65f};
      match::MatchAccess::startRestart(m, RestartKind::Corner, team, spot);
      lab.resetMotion();
      std::vector<CameraShot> seq{lab.director.shot()};
      auto note = [&] {
        if (lab.director.shot() != seq.back()) seq.push_back(lab.director.shot());
      };
      // preparation: the ball and the taker on screen, clear of the HUD
      int setupFrames = 0, ballOut = 0, takerFrames = 0, takerOut = 0;
      float t = 0.0f;
      while (m.phase() == Phase::Restart && t < 25.0f) {
        lab.frame();
        note();
        t += match::kDt;
        if (t < 1.2f || !m.restart.placed || lab.director.shot() != CameraShot::CornerSetup) continue;
        ++setupFrames;
        if (!inside(lab.screen(m.ball.pos), safe, 0.02f)) ++ballOut;
        int tk = m.restart.taker;
        if (tk >= 0 && Vector2Distance(m.players[static_cast<size_t>(tk)].body.pos, spot) < 1.6f) {
          Vector2 p = m.players[static_cast<size_t>(tk)].body.pos;
          ++takerFrames;
          if (!inside(lab.screen({p.x, 1.85f, p.y}), safe, 0.03f) || !inside(lab.screen({p.x, 0.0f, p.y}), safe, 0.03f)) ++takerOut;
        }
      }
      REQUIRE(m.phase() == Phase::Play);
      CHECK(setupFrames > 60);
      CHECK_EQ(ballOut, 0);
      CHECK(takerFrames > 20);
      CHECK_EQ(takerOut, 0);
      // the cross: the ball stays on screen while it is followed, and the main
      // camera comes back once it has been contested or cleared
      int flightFrames = 0, flightOff = 0, elsewhere = 0;
      float back = -1.0f;
      for (int f = 0; f < 60 * 6; ++f) {
        lab.frame();
        note();
        if (lab.director.shot() == CameraShot::CornerFlight) {
          ++flightFrames;
          if (!inside(lab.screen(m.ball.pos), kWholeScreen, 0.0f)) ++flightOff;
        } else if (back < 0.0f && lab.director.shot() == CameraShot::Play) {
          back = static_cast<float>(f + 1) / 60.0f;
        }
        // (the game may bring another corner within these seconds)
        if (back >= 0.0f && lab.director.shot() == CameraShot::Play && lab.cam.mode() != render::CamMode::Follow) ++elsewhere;
      }
      CHECK(flightFrames > 10);
      CHECK_EQ(flightOff, 0);
      CHECK(back > 0.0f);
      CHECK(back < 3.4f);
      REQUIRE(seq.size() >= 4);
      CHECK(seq[0] == CameraShot::Play);
      CHECK(seq[1] == CameraShot::CornerSetup);
      CHECK(seq[2] == CameraShot::CornerFlight);
      CHECK(seq[3] == CameraShot::Play);
      CHECK_EQ(elsewhere, 0);
      // never a cut: into the corner framing, during it and back to play
      CHECK(lab.maxMove < 2.5f);
      CHECK(lab.maxTurn < 3.0f);
      ++corners;
    }
  }
  CHECK_EQ(corners, 4);
}

namespace {

// A penalty for `team`, the ball sent where `aim` says right after the kick
// (the taker's own kick replaced), and the frames until well after it. With
// keeperStays the defending side is human and its keeper waits in the
// middle of the goal (no dive).
struct PenaltyRun {
  std::vector<CameraShot> seq;
  bool kicked = false;
  float kickTime = -1.0f;      // seconds after the restart started
  float outTime = -1.0f;       // the ball left the pitch (or went in) before the main camera came back: seconds after the kick
  float placedTime = -1.0f;    // the ball was put back for the restart
  float playTime = -1.0f;      // back on the main camera: seconds after the kick
  int flightFrames = 0, flightOff = 0;     // ball off screen while the camera follows it
  int resultFrames = 0, resultOff = 0;     // ... and after the whistle, until it is put back
  bool shotAtOut = false;                  // still on the penalty camera when the ball left the pitch
  bool stuckBefore = false;                // the condition of the old stuck camera held: penaltyInProgress in open play
  bool goalKickPrepAtPlay = false;         // back on the main camera with the keeper preparing the goal kick
  float maxMoveAfterAim = 0.0f, maxTurnAfterAim = 0.0f;
  int goals = 0;  // goals the kicking team scored during the run
};

PenaltyRun runPenalty(uint64_t seed, int team, Vector3 aim, float speed, float seconds, bool keeperStays = false) {
  CameraLab lab(seed, keeperStays ? 1 - team : -1);
  match::Match& m = lab.m;
  PenaltyRun r;
  REQUIRE(m.phase() == Phase::Play);
  float end = static_cast<float>(m.attackDir(team));
  Vector2 spot{end * 41.5f, 0.0f};
  const int scoreBefore = m.teams[static_cast<size_t>(team)].score;
  match::MatchAccess::startRestart(m, RestartKind::Penalty, team, spot);
  if (keeperStays) m.setPenaltyDive(0, 0.4f);
  r.seq.push_back(lab.director.shot());
  bool aimed = false;
  float t = 0.0f, after = 0.0f;
  for (int f = 0; f < static_cast<int>((20.0f + seconds) * 60.0f); ++f) {
    bool wasPlay = m.phase() == Phase::Play;
    m.step();
    t += match::kDt;
    if (!r.kicked && m.penaltyInProgress && m.phase() == Phase::Play) {
      r.kicked = true;
      r.kickTime = t;
      Vector3 to{aim.x * end, aim.y, aim.z};
      Vector3 d = Vector3Normalize(Vector3Subtract(to, m.ball.pos));
      m.ball.vel = Vector3Scale(d, speed);
      m.ball.vel.y += 1.5f;  // a little lift against gravity over 11 m
      m.ball.spin = Vector3{0.0f, 0.0f, 0.0f};
      m.ball.onGround = false;
      if (m.ball.pos.y < 0.13f) m.ball.pos.y = 0.13f;
    }
    lab.director.update(m, lab.cam, lab.inputs(), match::kDt);
    const Camera3D& c = lab.cam.camera();
    Vector3 dir = Vector3Normalize(Vector3Subtract(c.target, c.position));
    CameraShot s = lab.director.shot();
    if (s != r.seq.back()) r.seq.push_back(s);
    if (aimed) {
      r.maxMoveAfterAim = std::max(r.maxMoveAfterAim, Vector3Distance(c.position, lab.lastPos));
      r.maxTurnAfterAim =
          std::max(r.maxTurnAfterAim, std::acos(std::clamp(Vector3DotProduct(dir, lab.lastDir), -1.0f, 1.0f)) * RAD2DEG);
    }
    if (s == CameraShot::PenaltyAim) aimed = true;
    lab.lastPos = c.position;
    lab.lastDir = dir;
    if (!r.kicked) continue;
    after += match::kDt;
    // the end of the situation the penalty camera follows (not a later goal)
    if (wasPlay && m.phase() != Phase::Play && r.outTime < 0.0f && r.playTime < 0.0f) {
      r.outTime = after;
      r.shotAtOut = lab.director.penaltyView();
    }
    if (r.outTime >= 0.0f && r.placedTime < 0.0f && m.phase() == Phase::Restart && m.restart.placed) r.placedTime = after;
    if (s == CameraShot::PenaltyFlight) {
      ++r.flightFrames;
      if (!inside(lab.screen(m.ball.pos), kWholeScreen, 0.0f)) ++r.flightOff;
    }
    if (s == CameraShot::PenaltyResult && r.outTime >= 0.0f && r.placedTime < 0.0f) {
      ++r.resultFrames;
      if (!inside(lab.screen(m.ball.pos), kWholeScreen, 0.0f)) ++r.resultOff;
    }
    if (r.playTime < 0.0f && s == CameraShot::Play) {
      r.playTime = after;
      r.stuckBefore = m.penaltyInProgress && m.phase() == Phase::Play;
      r.goalKickPrepAtPlay = m.phase() == Phase::Restart && m.restart.kind == RestartKind::GoalKick &&
                             (m.restart.stage != match::PrepStage::None || m.restart.placed);
    }
    if (after > seconds) break;
  }
  r.goals = m.teams[static_cast<size_t>(team)].score - scoreBefore;
  return r;
}

}  // namespace

TEST_CASE("câmera de pênalti: cobrança para fora acompanhada até o fim e sem corte na linha de fundo") {
  for (int team = 0; team < 2; ++team) {
    // wide of the post (3.66 m from the centre), at 24 m/s
    PenaltyRun r = runPenalty(81 + static_cast<uint64_t>(team), team, Vector3{52.5f, 1.0f, 6.5f}, 24.0f, 6.0f);
    REQUIRE(r.kicked);
    // the states: preparation (main camera) -> taker at the ball -> the kick
    // and the ball -> the result -> back to the main camera
    REQUIRE(r.seq.size() == 5);
    CHECK(r.seq[0] == CameraShot::Play);
    CHECK(r.seq[1] == CameraShot::PenaltyAim);
    CHECK(r.seq[2] == CameraShot::PenaltyFlight);
    CHECK(r.seq[3] == CameraShot::PenaltyResult);
    CHECK(r.seq[4] == CameraShot::Play);
    // the ball went out for a goal kick and was followed all the way
    CHECK(r.outTime > 0.0f);
    CHECK(r.outTime < 1.5f);
    CHECK(r.shotAtOut);
    CHECK(r.flightFrames > 10);
    CHECK_EQ(r.flightOff, 0);
    CHECK(r.resultFrames > 10);
    CHECK_EQ(r.resultOff, 0);
    // back to the main camera once the result has been shown, with the
    // keeper going for a ball for the goal kick (Etapa 3: he fetches it, it is
    // no longer put back on the spot for him)
    CHECK(r.playTime > r.outTime + 1.0f);
    CHECK(r.playTime < r.outTime + 2.5f);
    CHECK(r.goalKickPrepAtPlay);
    // after the cut to the taker, never another cut: not when the ball
    // crosses the line, nor when the main camera comes back
    CHECK(r.maxMoveAfterAim < 1.2f);
    CHECK(r.maxTurnAfterAim < 2.5f);
  }
}

TEST_CASE("câmera de pênalti: defesa do goleiro devolve a câmera de jogo com a bola viva") {
  // a soft kick at the keeper, who waits in the middle: he holds it and play
  // goes on (the old camera stayed behind the spot while penaltyInProgress
  // was still set)
  PenaltyRun r = runPenalty(91, 0, Vector3{51.8f, 0.9f, 0.0f}, 13.0f, 5.0f, true);
  REQUIRE(r.kicked);
  REQUIRE(r.seq.size() == 5);
  CHECK(r.seq[2] == CameraShot::PenaltyFlight);
  CHECK(r.seq[3] == CameraShot::PenaltyResult);
  CHECK(r.seq[4] == CameraShot::Play);
  CHECK(r.outTime < 0.0f);  // the ball stayed in play
  CHECK(r.playTime > 0.5f);
  CHECK(r.playTime < 3.0f);
  CHECK(r.stuckBefore);
  CHECK(r.maxMoveAfterAim < 1.2f);
  CHECK(r.maxTurnAfterAim < 2.5f);
}

TEST_CASE("câmera de pênalti: pênalti convertido — bola acompanhada até a rede, resultado e volta ao jogo sem corte") {
  for (int team = 0; team < 2; ++team) {
    // low and inside the post (2.5 m from the centre), the keeper waits in
    // the middle of the goal
    PenaltyRun r = runPenalty(71 + static_cast<uint64_t>(team), team, Vector3{53.0f, 0.6f, 2.5f}, 22.0f, 9.0f, true);
    REQUIRE(r.kicked);
    CHECK_EQ(r.goals, 1);
    // preparation (main camera) -> taker at the ball -> the kick and the
    // ball -> the result -> back to the main camera
    REQUIRE(r.seq.size() >= 5);
    CHECK(r.seq[0] == CameraShot::Play);
    CHECK(r.seq[1] == CameraShot::PenaltyAim);
    CHECK(r.seq[2] == CameraShot::PenaltyFlight);
    CHECK(r.seq[3] == CameraShot::PenaltyResult);
    CHECK(r.seq.back() == CameraShot::Play);
    // in the net quickly, still on the penalty camera, the ball on screen
    CHECK(r.outTime > 0.0f);
    CHECK(r.outTime < 1.5f);
    CHECK(r.shotAtOut);
    CHECK(r.flightFrames > 10);
    CHECK_EQ(r.flightOff, 0);
    CHECK(r.resultFrames > 10);
    CHECK_EQ(r.resultOff, 0);
    CHECK(r.playTime > r.outTime);
    // after the cut to the taker, never another cut
    CHECK(r.maxMoveAfterAim < 1.2f);
    CHECK(r.maxTurnAfterAim < 2.5f);
  }
}
