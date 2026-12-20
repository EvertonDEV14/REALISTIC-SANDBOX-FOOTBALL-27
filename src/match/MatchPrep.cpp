// The taker's preparation of a restart (Etapa 3; PrepStage in Match.hpp).
//
// Goal kick after the ball went out over the goal line: the keeper heads for
// the space behind his goal, by the advertising boards, where the spare balls
// are kept. If the ball that went out comes to rest there (behind the goal or
// just in front of the line, within reach of the goal area) he picks up that
// one; a ball in the stands, far along the line or back on the pitch is not
// fetched: he takes a spare one, and the one that went out is withdrawn as he
// does (there is only one ball in the match, so it is that ball that comes
// into his hands: never two balls on show). He carries it in his hands to the
// goal area, puts it down (Act::PlaceBall), walks back to the start of his
// run-up and, once the kick is ordered, runs up and strikes it. The set-piece
// AI moves him through the stages (restartPrepCommand); the rules here decide
// when a stage is over.
//
// Direct free kick within shooting range: the ball is brought back to the
// spot of the foul (by a teammate or the referee, not shown), the taker walks
// up to it, picks it up, puts it down on the spot facing the goal, steps back
// to the start of a longer, angled run-up and takes aim; the kick, once
// ordered, is struck at the end of the run-up.
#include <algorithm>
#include <cmath>

#include "match/BallHold.hpp"
#include "match/Match.hpp"

namespace rsf::match {

namespace {

// Where the spare balls are kept: behind the goal at `end`, beside it on the
// side `side` (+1 towards +Z), a step in front of the advertising boards.
Vector2 spareStand(int end, float side) {
  return Vector2{static_cast<float>(end) * (kHalfLength + kBoardsBehind - 0.8f), side * (kGoalHalfWidth + 1.7f)};
}

// The ball in the stands: over the boards behind the goal or along the touchline.
bool inStands(Vector3 b) {
  return std::fabs(b.x) > kHalfLength + kBoardsBehind || std::fabs(b.z) > kHalfWidth + kBoardsBehind;
}

// A ball at rest that the keeper walks up to: behind his goal or just in front
// of the line, not further along the line than the edge of the penalty area,
// not in the goal itself (inside the net or on its roof).
bool fetchable(Vector3 b, int end) {
  if (inStands(b) || b.y > 0.3f) return false;
  if (b.x * static_cast<float>(end) < kHalfLength - 2.5f) return false;  // back on the pitch
  if (std::fabs(b.z) > kPenaltyAreaHalfWidth + 2.0f) return false;        // far along the line
  bool inGoal = std::fabs(b.x) > kHalfLength && std::fabs(b.x) < kHalfLength + kGoalDepthGround + 0.3f &&
                std::fabs(b.z) < kGoalHalfWidth + 0.3f;
  return !inGoal;
}

constexpr float kPlaceDur = 1.05f;     // Act::PlaceBall (the ball is down at hold::kPlaceRelease of it)
constexpr float kRunUpBack = 3.3f;     // the run-up starts this far behind the ball...
constexpr float kRunUpSide = 1.1f;     // ...and this far to the side of his kicking foot's angle
constexpr float kFreeKickBack = 3.6f;  // a free kick: a longer run-up...
constexpr float kFreeKickSide = 1.7f;  // ...from wider (the angle to curl it with the inside of the foot)
constexpr float kShootingRange = 35.0f;  // a free kick this close to the goal is a chance to shoot

}  // namespace

bool shootingFreeKick(RestartKind kind, Vector2 spot, Vector2 goal) {
  if (kind != RestartKind::FreeKick) return false;
  if (dist(spot, goal) > kShootingRange) return false;
  // in front of the goal, not out by the corner flag
  float fromLine = std::fabs(goal.x - spot.x);
  return fromLine > 5.0f && std::fabs(spot.y) < kPenaltyAreaHalfWidth + 6.0f;
}

void Match::beginFreeKickPrep() {
  restart.stage = PrepStage::Fetch;
  restart.stageTime = 0.0f;
  restart.spare = false;
  restart.fetchOwn = true;  // the match ball, brought back to the spot
  restart.ballBack = false;
  restart.fetchAt = restart.spot;
  Vector2 g = oppGoal(restart.team);
  restart.kickDir = norm(Vector2{g.x - restart.spot.x, g.y - restart.spot.y});
}

// A penalty: the ball is put on the spot for him (no fetching it); he goes to
// the start of an angled run-up and, once everyone is in place (the keeper on
// his line), is Set: the kick, once ordered, is struck at the end of the
// run-up, as he takes it (PenaltyStyle).
void Match::beginPenaltyPrep() {
  Vector2 g = oppGoal(restart.team);
  restart.kickDir = norm(Vector2{g.x - restart.spot.x, g.y - restart.spot.y});
  // a CPU taker: a cool head goes for a stutter more often
  PenaltyStyle style = PenaltyStyle::Normal;
  if (cfg_.humanTeam != restart.team && restart.taker >= 0) {
    float composure = players[restart.taker].sk.composure;
    float u = frand(rng_, 0.0f, 1.0f), stutter = 0.12f + 0.15f * composure;
    style = u < stutter ? PenaltyStyle::Stutter : u < stutter + 0.12f ? PenaltyStyle::Quick : PenaltyStyle::Normal;
  }
  setPenaltyStyle(style);
}

void Match::setPenaltyStyle(PenaltyStyle s) {
  RestartState& r = restart;
  if (phase_ != Phase::Restart || r.kind != RestartKind::Penalty || r.runQueued || r.stage == PrepStage::RunUp) return;
  r.penStyle = s;
  placeRunUpMark();
}

void Match::setFreeKickContact(Vector2 c) {
  RestartState& r = restart;
  if (phase_ != Phase::Restart || r.kind != RestartKind::FreeKick || r.runQueued || r.stage == PrepStage::RunUp) return;
  float l = std::sqrt(c.x * c.x + c.y * c.y);
  if (l > 1.0f) c = Vector2{c.x / l, c.y / l};
  r.contact = c;
  r.contactSet = true;
  if (r.placed) placeRunUpMark();
}

// Behind the ball along the kick, out to the side of the kicking foot: a
// right-footed kicker comes in from his left, a left-footed one from his
// right. A free kick: from wider to wrap the inside of the foot round the
// ball, straighter to strike it through the middle or with the outside of
// the foot (RestartState::contact; not chosen: the inside of the foot).
void Match::placeRunUpMark() {
  RestartState& r = restart;
  Vector2 s = r.spot, d = r.kickDir;
  Vector2 left{d.y, -d.x};
  bool rightFoot = r.taker < 0 || players[r.taker].info.rightFooted();
  float back = kRunUpBack, side = kRunUpSide;
  if (r.kind == RestartKind::Penalty) {
    int k = std::clamp(static_cast<int>(r.penStyle), 0, kPenaltyStyleCount - 1);
    back = kPenaltyRunBack[k];
    side = kPenaltyRunSide[k];
  } else if (r.kind == RestartKind::FreeKick) {
    float inside = r.contactSet ? insideOfFoot(r.contact, rightFoot) : 1.0f;
    back = kFreeKickBack;
    side = kFreeKickSide * clampf(0.55f + 0.75f * inside, 0.25f, 1.0f);
  }
  if (!rightFoot) side = -side;
  r.mark = Vector2{s.x - d.x * back + left.x * side, s.y - d.y * back + left.y * side};
  // the mark stays on the pitch
  r.mark.x = clampf(r.mark.x, -kHalfLength + 0.3f, kHalfLength - 0.3f);
  r.mark.y = clampf(r.mark.y, -kHalfWidth + 0.3f, kHalfWidth - 0.3f);
}

void Match::beginGoalKickFetch() {
  restart.stage = PrepStage::Fetch;
  restart.stageTime = 0.0f;
  restart.spare = false;
  restart.fetchOwn = false;
  // he heads for the spare balls on the side the ball went out
  float side = std::fabs(ball.pos.z) > 0.05f ? (ball.pos.z > 0.0f ? 1.0f : -1.0f) : (restart.spot.y >= 0.0f ? 1.0f : -1.0f);
  restart.fetchAt = spareStand(restart.spot.x > 0.0f ? 1 : -1, side);
  restart.kickDir = norm(Vector2{-restart.spot.x * 0.2f, -restart.spot.y});
}

// He picks up a spare ball where they are kept (restart.fetchAt): the ball that
// went out is withdrawn, and that is the ball he lifts.
void Match::takePrepSpare() {
  ball = BallState{};
  ball.pos = at(restart.fetchAt, kBallRadius);
  ball.onGround = true;
}

// The ball put down where the hands left it: that is the spot of the kick (a
// goal kick may be taken from anywhere in the goal area).
void Match::putPrepBallDown(Vector3 where) {
  int end = restart.spot.x > 0.0f ? 1 : -1;
  Vector2 s{where.x, where.z};
  bool freeKick = restart.kind == RestartKind::FreeKick;
  if (restart.kind == RestartKind::GoalKick) {
    // inside the goal area (5.5 m from the line, 9.16 m either side of the middle)
    float fromLine = clampf((kHalfLength - std::fabs(s.x)), 0.3f, 5.2f);
    s.x = static_cast<float>(end) * (kHalfLength - fromLine);
    s.y = clampf(s.y, -(kGoalHalfWidth + 5.2f), kGoalHalfWidth + 5.2f);
  } else if (freeKick) {
    s = restart.spot;  // where the foul was (his hands put it there within a few centimetres)
  }
  restart.spot = s;
  ball = BallState{};
  ball.pos = at(s, kBallRadius);
  ball.onGround = true;
  restart.placed = true;
  restart.stage = PrepStage::StepBack;
  restart.stageTime = 0.0f;
  placeRunUpMark();
}

void Match::updatePrep() {
  RestartState& r = restart;
  r.stageTime += kDt;
  int tk = r.taker;
  if (tk < 0 || !players[tk].active) return;
  MatchPlayer& p = players[tk];
  Body& b = p.body;
  const float scale = hold::bodyScale(b.height);
  switch (r.stage) {
    case PrepStage::Fetch: {
      if (r.kind == RestartKind::FreeKick) {
        // the ball is brought back to the spot; he walks up to it and picks it up
        if (!r.ballBack && r.timer > 0.9f) {
          ball = BallState{};
          ball.pos = at(r.spot, kBallRadius);
          ball.onGround = true;
          r.ballBack = true;
        }
        // (from behind it, turned to the goal: he puts it back down on the
        // spot without a step, see Carry)
        r.fetchAt = r.spot;
        Vector2 d = r.kickDir;
        Vector2 stand{r.spot.x - d.x * hold::kPlaceAhead * scale, r.spot.y - d.y * hold::kPlaceAhead * scale};
        float turned = std::fabs(wrapAngle(b.facing - angleOf(d)));
        if (r.ballBack && r.stageTime > 0.6f && dist(b.pos, stand) < 0.3f && turned < 0.6f && len(b.vel) < 1.6f &&
            b.act == Act::None) {
          b.holdingBall = true;
          b.holdTime = 0.0f;
          b.holdFrom = hold::toLocal(b, ball.pos, scale);
          ball.vel = ball.spin = Vector3{0.0f, 0.0f, 0.0f};
          r.stage = PrepStage::Carry;
          r.stageTime = 0.0f;
        } else if (r.stageTime > 14.0f) {
          // he never got to it (held up): the ball is put on the spot for him
          b.holdingBall = false;
          putPrepBallDown(at(r.spot, kBallRadius));
        }
        break;
      }
      // Where the ball ends up decides which ball he goes for. Until then he
      // heads for the spare balls.
      if (!r.spare && !r.fetchOwn) {
        int end = r.spot.x > 0.0f ? 1 : -1;
        bool settled = ball.groundSpeed() < 0.8f && ball.pos.y < 0.25f;
        if (inStands(ball.pos) && r.stageTime > 1.2f) r.spare = true;  // it went into the crowd
        else if (settled && r.stageTime > 0.6f) (fetchable(ball.pos, end) ? r.fetchOwn : r.spare) = true;
        else if (r.stageTime > 5.0f) r.spare = true;  // still rolling along the boards
      }
      if (r.fetchOwn) r.fetchAt = ballGround();
      // at the ball (the one that went out, at rest, or a spare): he picks it up
      Vector2 pick = r.fetchOwn ? ballGround() : r.fetchAt;
      bool still = r.spare || (r.fetchOwn && ball.groundSpeed() < 0.9f && ball.pos.y < 0.4f);
      if (r.stageTime > 0.6f && still && dist(b.pos, pick) < 0.75f && len(b.vel) < 2.4f && b.act == Act::None) {
        if (r.spare) takePrepSpare();
        b.holdingBall = true;
        b.holdTime = 0.0f;
        b.holdFrom = hold::toLocal(b, ball.pos, scale);
        ball.vel = ball.spin = Vector3{0.0f, 0.0f, 0.0f};
        r.stage = PrepStage::Carry;
        r.stageTime = 0.0f;
      } else if (r.stageTime > 14.0f) {
        // he never got to it (held up): the ball is put on the spot for him
        b.holdingBall = false;
        putPrepBallDown(at(r.spot, kBallRadius));
      }
      break;
    }
    case PrepStage::Carry: {
      // standing where his hands put the ball on the spot, turned the way it
      // will be kicked: he puts it down
      Vector2 d = r.kickDir;
      Vector2 stand{r.spot.x - d.x * hold::kPlaceAhead * scale, r.spot.y - d.y * hold::kPlaceAhead * scale};
      float turned = std::fabs(wrapAngle(b.facing - angleOf(d)));
      bool there = dist(b.pos, stand) < 0.35f && len(b.vel) < 1.3f && turned < 0.35f;
      bool gathered = b.holdTime >= hold::gatherTime(b, p.keeper);
      if (b.act == Act::None && gathered && (there || r.stageTime > 12.0f)) {
        b.act = Act::PlaceBall;
        b.actTime = 0.0f;
        b.actDur = kPlaceDur;
        // a free kick goes exactly on the spot of the foul: the hands put it there
        b.placeOnSpot = r.kind == RestartKind::FreeKick;
        b.placeSpot = r.spot;
        r.stage = PrepStage::Place;
        r.stageTime = 0.0f;
      }
      break;
    }
    case PrepStage::Place:
      // Act::PlaceBall puts it down (updateActions -> putPrepBallDown)
      if (b.act != Act::PlaceBall) {
        // the action was cut short (it should not be): the ball goes down where it is
        if (b.holdingBall) {
          b.holdingBall = false;
          putPrepBallDown(hold::ballPoint(b, p.keeper));
        } else if (!r.placed) {
          putPrepBallDown(ball.pos);
        }
      }
      break;
    case PrepStage::StepBack:
      if ((dist(b.pos, r.mark) < 0.45f && len(b.vel) < 1.2f) || r.stageTime > 7.0f) {
        r.stage = PrepStage::Set;
        r.stageTime = 0.0f;
      }
      break;
    case PrepStage::RunUp:
      // a penalty's stutter: a stride and a half from the ball he all but
      // stops, for a moment, watching the keeper
      if (r.kind == RestartKind::Penalty && r.runOrder.penStyle == PenaltyStyle::Stutter) {
        if (r.stutter >= 0.0f) r.stutter += kDt;
        else if (dist(b.pos, ballGround()) < 1.75f) r.stutter = 0.0f;
      }
      break;
    case PrepStage::Set:
    case PrepStage::None: break;
  }
}

bool Match::skipRestartPrep() {
  RestartState& r = restart;
  if (phase_ != Phase::Restart) return false;
  // a penalty: the walk up to the spot and to the mark, everyone out of the area
  bool penaltyWalk = r.kind == RestartKind::Penalty && r.stage == PrepStage::None && !r.ready;
  if (!penaltyWalk && r.stage != PrepStage::Fetch && r.stage != PrepStage::Carry && r.stage != PrepStage::Place &&
      r.stage != PrepStage::StepBack)
    return false;
  int tk = r.taker;
  if (tk >= 0) {
    Body& b = players[tk].body;
    b.holdingBall = false;
    if (b.act == Act::PlaceBall) b.act = Act::None;
  }
  if (!r.placed) putPrepBallDown(at(r.spot, kBallRadius));
  if (penaltyWalk) {
    // the keeper on his line, in the middle of the goal
    int gk = keeperOf(other(r.team));
    if (gk >= 0 && players[gk].active) {
      Body& k = players[gk].body;
      float end = static_cast<float>(attackDir(r.team));
      k.pos = Vector2{end * (kHalfLength - 0.25f), 0.0f};
      k.vel = Vector2{0.0f, 0.0f};
      k.facing = angleOf(Vector2{r.spot.x - k.pos.x, r.spot.y - k.pos.y});
      k.lookTurn = k.lean = k.turn = 0.0f;
      k.act = Act::None;
      k.actTime = 0.0f;
    }
  }
  if (tk >= 0) {
    Body& b = players[tk].body;
    b.pos = r.mark;
    b.vel = Vector2{0.0f, 0.0f};
    b.facing = angleOf(Vector2{r.spot.x - r.mark.x, r.spot.y - r.mark.y});
    b.lookTurn = 0.0f;
  }
  // the others where the preparation was taking them, facing the ball (the
  // keepers place themselves, the officials keep their own way)
  std::array<Vector2, 22> tgt{};
  std::array<bool, 22> has{};
  setPieceTargets(*this, tgt, has);
  for (int i = 0; i < 22; ++i) {
    MatchPlayer& p = players[i];
    if (!has[i] || !p.active || i == tk || p.keeper) continue;
    Body& q = p.body;
    q.pos = tgt[i];
    q.vel = Vector2{0.0f, 0.0f};
    if (dist(q.pos, r.spot) > 0.5f) q.facing = angleOf(Vector2{r.spot.x - q.pos.x, r.spot.y - q.pos.y});
    q.lookTurn = q.lean = q.turn = 0.0f;
    // on his feet: a fall or a get-up after the foul is over by the cut
    q.act = Act::None;
    q.actTime = 0.0f;
    q.actHit = q.actEta = -1.0f;
  }
  r.stage = PrepStage::Set;
  r.stageTime = 0.0f;
  return true;
}

// The taker's command for the stage, and the kick at the end of the run-up.
void Match::prepTakerCommand() {
  RestartState& r = restart;
  int tk = r.taker;
  if (tk < 0 || !players[tk].active) return;
  PlayerCommand ordered = commands[tk];  // a kick ordered this step (the CPU or the human)
  commands[tk] = restartPrepCommand(*this);
  // ordered on the way back to the mark or at it: kept until it can be taken
  if (ordered.kick && !r.runQueued && (r.stage == PrepStage::StepBack || r.stage == PrepStage::Set)) {
    r.runOrder = ordered.order;
    r.runQueued = true;
  }
  if (r.stage == PrepStage::Set && r.runQueued && r.ready) {
    // he runs up first, the kick goes at the ball
    r.runQueued = false;
    r.stage = PrepStage::RunUp;
    r.stageTime = 0.0f;
    r.stutter = -1.0f;
    commands[tk] = restartPrepCommand(*this);
  }
  if (r.kind == RestartKind::Penalty && commands[tk].kick) finishPenaltyOrder(commands[tk].order);
}

// The penalty struck after a stutter: where the taker aims now. The human
// may have moved his aim while he waited; a CPU taker who saw the keeper go
// early puts it the other way, if he keeps his nerve.
void Match::finishPenaltyOrder(KickOrder& o) {
  const RestartState& r = restart;
  if (o.penStyle != PenaltyStyle::Stutter) return;
  if (r.liveAim) {
    o.target = r.liveTarget;
    o.aimHeight = r.liveHeight;
    return;
  }
  int gk = keeperOf(other(r.team));
  bool human = cfg_.humanTeam == r.team && controlled_ == r.taker;
  if (human || r.keeperEarly != 1 || gk < 0 || players[gk].body.act != Act::GkDive) return;
  float diveSide = players[gk].body.actDir.y;  // + towards +Z
  if (std::fabs(diveSide) < 0.2f) return;
  const Skills& sk = players[r.taker].sk;
  if (!chance(rng_, 0.55f + 0.4f * sk.composure)) return;
  float side = diveSide > 0.0f ? -1.0f : 1.0f;
  o.target.y = side * (kGoalHalfWidth - frand(rng_, 0.6f, 1.6f));
  o.aimHeight = frand(rng_, 0.05f, 0.45f);
}

}  // namespace rsf::match
