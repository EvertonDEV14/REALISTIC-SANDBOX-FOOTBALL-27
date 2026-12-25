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
//
// Corner (official Etapa 3, item 6.3): the ball comes back by the corner
// flag, just beyond the touchline (a ball boy, not shown); the taker goes to
// it, picks it up, puts it down in the arc, takes a few steps back and
// raises an arm to the box (PrepStage::Signal); then it can be taken, the
// cross struck at the end of his short run-up.
//
// Penalty (item 6.4): the ball still in the area is picked up where it lies,
// one that went away comes back beside the spot. The taker waits by it while
// the defenders contest the decision (the protest, MatchCeremony.cpp), then
// picks it up, puts it on the spot, squares up over it (PrepStage::Adjust),
// walks back to the start of his run-up and waits there for the keeper on
// his line and the whistle.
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
constexpr float kCornerBack = 2.7f;      // a corner: a few steps back from the ball...
constexpr float kCornerSide = 0.8f;      // ...out to the side of his kicking foot
constexpr float kSignalTime = 0.9f;      // a corner: the arm up this long before it can be taken
constexpr float kAdjustTime = 1.25f;     // a penalty: squaring up over the ball
constexpr float kPenaltyLies = 16.0f;    // a penalty: a ball this close to the spot, in the area, is picked up where it lies
constexpr float kFetchGiveUp = 18.0f;    // the ball put down for a taker who never got to it (held up)

// The taker can pick up the ball lying at `ball`.
bool canPickUp(RestartState& r, const Body& b, Vector2 ball, float scale) {
  r.byBall = dist(b.pos, ball) < 1.2f && b.act == Act::None ? r.byBall + kDt : 0.0f;
  return r.stageTime > 0.6f && b.act == Act::None && hold::overBall(b, at(ball, kBallRadius), scale, r.byBall);
}

// A corner: where the ball comes back (by a ball boy, not shown): just
// beyond the touchline, a couple of metres along it from the flag.
Vector2 cornerBallPoint(Vector2 spot) {
  const float end = spot.x > 0.0f ? 1.0f : -1.0f, side = spot.y > 0.0f ? 1.0f : -1.0f;
  return Vector2{end * (kHalfLength - 1.8f), side * (kHalfWidth + 0.75f)};
}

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
  restart.placeDir = restart.kickDir;
}

// A penalty: he picks the ball up (where it lies in the area, or beside the
// spot where it is brought back), puts it on the spot, squares up over it and
// goes to the start of an angled run-up; once everyone is in place (the
// keeper on his line) and he has had his moment there, he is Set: the kick,
// once ordered, is struck at the end of the run-up, as he takes it
// (PenaltyStyle: his own, the one he always takes; the player may choose
// another for this kick before ordering it).
void Match::beginPenaltyPrep() {
  RestartState& r = restart;
  r.stage = PrepStage::Fetch;
  r.stageTime = 0.0f;
  r.spare = false;
  r.fetchOwn = false;
  r.ballBack = false;
  r.fetchAt = r.spot;
  Vector2 g = oppGoal(r.team);
  r.kickDir = norm(Vector2{g.x - r.spot.x, g.y - r.spot.y});
  r.placeDir = r.kickDir;
  PenaltyStyle style = r.taker >= 0 ? players[r.taker].info.penaltyStyle() : PenaltyStyle::Normal;
  setPenaltyStyle(style);
}

// A corner: the ball comes back by the flag; he puts it down in the arc
// facing across the pitch from beyond the touchline (the flag beside him, not
// in his way), steps back, raises an arm and crosses it towards the box.
void Match::beginCornerPrep() {
  RestartState& r = restart;
  r.stage = PrepStage::Fetch;
  r.stageTime = 0.0f;
  r.spare = false;
  r.fetchOwn = false;
  r.ballBack = false;
  r.fetchAt = cornerBallPoint(r.spot);
  const float end = r.spot.x > 0.0f ? 1.0f : -1.0f, side = r.spot.y > 0.0f ? 1.0f : -1.0f;
  r.kickDir = norm(Vector2{-r.spot.x * 0.2f, -r.spot.y});  // towards the penalty spot (as the set-piece AI places him)
  r.placeDir = norm(Vector2{0.35f * end, -side});
  placeRunUpMark();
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
    const PenaltyRun& run = penaltyRun(r.penStyle);
    back = run.back;
    side = run.side;
  } else if (r.kind == RestartKind::FreeKick) {
    float inside = r.contactSet ? insideOfFoot(r.contact, rightFoot) : 1.0f;
    back = kFreeKickBack;
    side = kFreeKickSide * clampf(0.55f + 0.75f * inside, 0.25f, 1.0f);
  } else if (r.kind == RestartKind::Corner) {
    back = kCornerBack;
    side = kCornerSide;
  }
  if (!rightFoot) side = -side;
  r.mark = Vector2{s.x - d.x * back + left.x * side, s.y - d.y * back + left.y * side};
  if (r.kind == RestartKind::Corner) {
    // beyond the lines, short of the advertising boards
    const float bx = kHalfLength + kBoardsBehind - 0.7f, bz = kHalfWidth + kBoardsBehind - 0.7f;
    r.mark.x = clampf(r.mark.x, -bx, bx);
    r.mark.y = clampf(r.mark.y, -bz, bz);
    return;
  }
  // the mark stays on the pitch
  r.mark.x = clampf(r.mark.x, -kHalfLength + 0.3f, kHalfLength - 0.3f);
  r.mark.y = clampf(r.mark.y, -kHalfWidth + 0.3f, kHalfWidth - 0.3f);
}

void Match::beginGoalKickFetch() {
  restart.stage = PrepStage::Fetch;
  restart.stageTime = 0.0f;
  restart.spare = false;
  restart.fetchOwn = false;
  restart.ballBack = false;
  // he heads for the spare balls on the side the ball went out
  float side = std::fabs(ball.pos.z) > 0.05f ? (ball.pos.z > 0.0f ? 1.0f : -1.0f) : (restart.spot.y >= 0.0f ? 1.0f : -1.0f);
  restart.fetchAt = spareStand(restart.spot.x > 0.0f ? 1 : -1, side);
  restart.kickDir = norm(Vector2{-restart.spot.x * 0.2f, -restart.spot.y});
  restart.placeDir = restart.kickDir;
}

// He comes to a spare ball where they are kept (restart.fetchAt): the ball that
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
  } else if (freeKick || restart.kind == RestartKind::Corner || restart.kind == RestartKind::Penalty) {
    s = restart.spot;  // the foul's spot, the arc, the penalty mark (his hands put it there within a few centimetres)
  }
  restart.spot = s;
  ball = BallState{};
  ball.pos = at(s, kBallRadius);
  ball.onGround = true;
  restart.placed = true;
  // (a penalty: he squares up over it first)
  restart.stage = restart.kind == RestartKind::Penalty ? PrepStage::Adjust : PrepStage::StepBack;
  restart.stageTime = 0.0f;
  placeRunUpMark();
}

void Match::updatePrep() {
  RestartState& r = restart;
  if (watchesClash(r.taker)) return;  // (he has not set about it yet)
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
        const float turned = std::fabs(wrapAngle(b.facing - angleOf(r.kickDir)));
        if (r.ballBack && canPickUp(r, b, r.spot, scale) && (turned < 0.35f || r.byBall > hold::kHeldUp)) {
          hold::pickUp(b, ball.pos, scale);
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
      if (r.kind == RestartKind::Corner || r.kind == RestartKind::Penalty) {
        // The ball comes back to him: a corner's by the flag, a penalty's
        // beside the spot (not shown); a penalty's still in the area, at rest
        // or nearly, is picked up where it lies.
        const bool penalty = r.kind == RestartKind::Penalty;
        if (!r.ballBack && !r.fetchOwn && r.timer > 0.9f) {
          const Vector3 bp = ball.pos;
          const bool lies = penalty && ball.inGoal == 0 && bp.y < 0.3f && ball.groundSpeed() < 2.0f &&
                            std::fabs(bp.x) < kHalfLength - 0.3f && std::fabs(bp.z) < kHalfWidth - 0.3f &&
                            dist(ballGround(), r.spot) < kPenaltyLies;
          if (lies) {
            r.fetchOwn = true;
          } else {
            if (penalty) {
              // beside the spot, on the side he comes from
              Vector2 n{-r.kickDir.y, r.kickDir.x};
              float s = (b.pos.x - r.spot.x) * n.x + (b.pos.y - r.spot.y) * n.y >= 0.0f ? 1.0f : -1.0f;
              r.fetchAt = Vector2{r.spot.x - r.kickDir.x * 1.6f + n.x * s * 1.1f, r.spot.y - r.kickDir.y * 1.6f + n.y * s * 1.1f};
            } else {
              r.fetchAt = cornerBallPoint(r.spot);
            }
            ball = BallState{};
            ball.pos = at(r.fetchAt, kBallRadius);
            ball.onGround = true;
            r.ballBack = true;
          }
        }
        if (r.fetchOwn) r.fetchAt = ballGround();
        // (a penalty: not while they are at the referee about it)
        const bool waiting = penalty && ceremony_.kind == CeremonyKind::Protest;
        const bool still = (r.ballBack || r.fetchOwn) && ball.groundSpeed() < 0.9f && ball.pos.y < 0.4f;
        if (!waiting && still && canPickUp(r, b, ballGround(), scale)) {
          hold::pickUp(b, ball.pos, scale);
          ball.vel = ball.spin = Vector3{0.0f, 0.0f, 0.0f};
          r.stage = PrepStage::Carry;
          r.stageTime = 0.0f;
        } else if (r.stageTime > kFetchGiveUp && !waiting) {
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
      if (r.spare && !r.ballBack && dist(b.pos, pick) < 0.95f) {
        takePrepSpare();
        r.ballBack = true;
      }
      const bool still = (r.spare && r.ballBack) || (r.fetchOwn && ball.groundSpeed() < 0.9f && ball.pos.y < 0.4f);
      if (still && canPickUp(r, b, pick, scale)) {
        hold::pickUp(b, ball.pos, scale);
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
      // will be kicked (a corner: across the pitch): he puts it down
      Vector2 d = r.placeDir;
      Vector2 stand{r.spot.x - d.x * hold::kPlaceAhead * scale, r.spot.y - d.y * hold::kPlaceAhead * scale};
      float turned = std::fabs(wrapAngle(b.facing - angleOf(d)));
      bool there = dist(b.pos, stand) < 0.35f && len(b.vel) < 1.3f && turned < 0.35f;
      bool gathered = b.holdTime >= hold::gatherTime(b, p.keeper);
      if (b.act == Act::None && gathered && (there || r.stageTime > 12.0f)) {
        b.act = Act::PlaceBall;
        b.actTime = 0.0f;
        b.actDur = kPlaceDur;
        // a free kick goes exactly on the spot of the foul, a corner in the
        // arc, a penalty on the mark: the hands put it there
        b.placeOnSpot = r.kind == RestartKind::FreeKick || r.kind == RestartKind::Corner || r.kind == RestartKind::Penalty;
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
    case PrepStage::Adjust:
      // a penalty: up from the ball, a short step back, squared up to the
      // goal and the keeper (restartPrepCommand); then the walk back
      if (r.stageTime >= kAdjustTime && b.act != Act::PlaceBall) {
        r.stage = PrepStage::StepBack;
        r.stageTime = 0.0f;
      }
      break;
    case PrepStage::StepBack:
      if ((dist(b.pos, r.mark) < 0.45f && len(b.vel) < 1.2f) || r.stageTime > 7.0f) {
        r.stageTime = 0.0f;
        if (r.kind == RestartKind::Corner) {
          // an arm raised to the box: the one opposite his kicking foot
          r.stage = PrepStage::Signal;
          const Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
          gesture(tk, Gesture::RaiseArm, 1.25f, p.info.rightFooted() ? left : Vector2{-left.x, -left.y});
        } else {
          r.stage = PrepStage::Set;
        }
      }
      break;
    case PrepStage::Signal:
      if (r.stageTime >= kSignalTime) {
        r.stage = PrepStage::Set;
        r.stageTime = 0.0f;
      }
      break;
    case PrepStage::RunUp:
      // a penalty's check before the ball (the stutter: a stride and a half
      // out he all but stops, watching the keeper; the pause: the last
      // stride held for an instant): how long he has been in it
      if (r.kind == RestartKind::Penalty) {
        const PenaltyRun& run = penaltyRun(r.runOrder.penStyle);
        if (run.holdTo > 0.0f) {
          const float slow = run.holdPace * MatchPlayer::kJog * p.maxSpeed();
          if (r.stutter >= 0.0f) r.stutter += kDt;
          else if (dist(b.pos, ballGround()) < run.holdTo + checkLength(run, len(b.vel), slow, p.braking())) r.stutter = 0.0f;
        }
      }
      break;
    case PrepStage::Set:
    case PrepStage::None: break;
  }
}

bool Match::skipRestartPrep() {
  RestartState& r = restart;
  if (phase_ != Phase::Restart) return false;
  const bool penalty = r.kind == RestartKind::Penalty;
  // a penalty: the protest at the referee, the walk up to the spot and to the
  // mark, everyone out of the area
  bool penaltyWalk = penalty && r.stage == PrepStage::None && !r.ready;
  if (!penaltyWalk && !preparingStage(r.stage)) return false;
  if (penalty && ceremony_.kind == CeremonyKind::Protest) skipCeremony();
  int tk = r.taker;
  if (tk >= 0) {
    Body& b = players[tk].body;
    b.holdingBall = false;
    if (b.act == Act::PlaceBall || b.act == Act::React) b.act = Act::None;
  }
  if (!r.placed) putPrepBallDown(at(r.spot, kBallRadius));
  if (penalty) {
    // the keeper on his line, in the middle of the goal
    int gk = keeperOf(other(r.team));
    if (gk >= 0 && players[gk].active) {
      Body& k = players[gk].body;
      float end = static_cast<float>(attackDir(r.team));
      k.pos = Vector2{end * (kHalfLength - 0.25f), 0.0f};
      k.vel = Vector2{0.0f, 0.0f};
      k.facing = angleOf(Vector2{r.spot.x - k.pos.x, r.spot.y - k.pos.y});
      k.lookTurn = k.turn = 0.0f;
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
    q.lookTurn = q.turn = 0.0f;
    // on his feet: a fall or a get-up after the foul is over by the cut
    q.act = Act::None;
    q.actTime = 0.0f;
    q.actHit = q.actEta = -1.0f;
  }
  r.stage = PrepStage::Set;
  // (a penalty: the moment at his mark taken as had: it can be taken at once)
  r.stageTime = penalty ? 1.0f : 0.0f;
  return true;
}

// The taker's command for the stage, and the kick at the end of the run-up.
void Match::prepTakerCommand() {
  RestartState& r = restart;
  int tk = r.taker;
  if (tk < 0 || !players[tk].active) return;
  PlayerCommand ordered = commands[tk];  // a kick ordered this step (the CPU or the human)
  commands[tk] = restartPrepCommand(*this);
  // ordered over the ball, on the way back to the mark or at it: kept until it can be taken
  if (ordered.kick && !r.runQueued &&
      (r.stage == PrepStage::Adjust || r.stage == PrepStage::StepBack || r.stage == PrepStage::Signal || r.stage == PrepStage::Set)) {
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
  if (!penaltyRun(o.penStyle).reAim) return;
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
