#include "controls/HumanController.hpp"

#include <algorithm>
#include <cmath>

#include "raymath.h"

namespace rsf::controls {

using namespace rsf::match;

void HumanController::holdMove(Vector2 dir, bool sprint, float seconds) {
  const float l = len(dir);
  heldMove_ = l > 1e-3f ? Vector2{dir.x / l, dir.y / l} : Vector2{0.0f, 0.0f};
  heldSprint_ = sprint;
  heldFor_ = l > 1e-3f ? std::max(0.0f, seconds) : 0.0f;
}

void HumanController::reset() {
  heldFor_ = 0.0f;
  fkAim_ = false;
  penTake_ = penRingOn_ = false;
  penLocked_ = -1.0f;
  fkPathValid_ = false;
  fkPath_.clear();
  charging_ = false;
  kickLatched_ = false;
  tackleLatched_ = slideLatched_ = false;
  celebrateLatched_ = celebrating_ = false;
  press_ = jockey_ = shield_ = false;
  chargeTime_ = 0.0f;
  preview_ = -1;
}

float HumanController::power() const {
  if (!charging_) return 0.0f;
  float full = chargeCmd_ == Cmd::Shoot ? 0.95f : 0.8f;
  return clampf(0.12f + 0.88f * chargeTime_ / full, 0.0f, 1.0f);
}

Vector3 HumanController::penaltyAimStep(Vector3 target, float ix, float iy, float cameraYaw, float dt) {
  // the goal's width runs along the world Z: the way the screen's right
  // goes along it decides which way a push to the right moves the aim
  Vector2 fwd = fromAngle(cameraYaw);
  float way = fwd.x >= 0.0f ? 1.0f : -1.0f;  // the Z part of the screen's right on the pitch, (-fwd.y, fwd.x)
  target.z += clampf(ix, -1.0f, 1.0f) * way * kPenaltyAimAcross * dt;
  target.y += clampf(iy, -1.0f, 1.0f) * kPenaltyAimUp * dt;
  target.y = clampf(target.y, 0.1f, kGoalHeight + 0.6f);
  target.z = clampf(target.z, -(kGoalHalfWidth + 1.5f), kGoalHalfWidth + 1.5f);
  return target;
}

float HumanController::penaltyRingPeriod(float composure, bool pressure) {
  return (1.15f + 0.9f * clampf(composure, 0.0f, 1.0f)) * (pressure ? 0.8f : 1.0f);
}

float HumanController::penaltyRingAt(float t, float period) {
  return 0.5f + 0.5f * std::cos(2.0f * PI * t / std::max(0.2f, period));
}

void HumanController::setPenaltyRingTime(float t) {
  penRingTime_ = std::max(0.0f, t);
  penRing_ = penaltyRingAt(penRingTime_, penPeriod_);
}

int HumanController::penaltyRingBand(float size) {
  if (size < 0.25f) return 0;
  if (size < 0.5f) return 1;
  if (size < 0.75f) return 2;
  return 3;
}

Color HumanController::penaltyRingColor(float size) {
  static const Color kBands[4] = {{70, 220, 90, 235}, {250, 220, 60, 235}, {255, 140, 40, 235}, {235, 60, 50, 235}};
  return kBands[penaltyRingBand(size)];
}

const char* HumanController::penaltyRingName(float size) {
  static const char* kNames[4] = {"VERDE", "AMARELO", "LARANJA", "VERMELHO"};
  return kNames[penaltyRingBand(size)];
}

bool HumanController::canKickNow(const Match& m) const {
  int c = m.controlled();
  if (c < 0) return false;
  // (a penalty once the taker is at his mark and the keeper on his line)
  if (m.phase() == Phase::Restart && m.restart.kind == RestartKind::Penalty) return m.restart.taker == c && m.restart.ready;
  if (m.phase() == Phase::Restart || m.phase() == Phase::Kickoff) return m.restart.taker == c;
  if (m.phase() != Phase::Play) return false;
  if (m.owner == c) return true;
  // first-time kicks: the ball is close or coming to him
  float d = dist(m.players[c].body.pos, m.ballGround());
  return m.owner < 0 && d < 4.0f;
}

void HumanController::frame(Match& m, const ControlMap& map, const AimInfo& aim, float dt, bool inputEnabled) {
  aim_ = aim;
  int team = m.config().humanTeam;
  int c = m.controlled();
  if (!inputEnabled || team < 0 || c < 0) {
    move_ = Vector2{0, 0};
    sprint_ = false;
    heldFor_ = 0.0f;  // a held run ends with the input
    charging_ = false;
    press_ = jockey_ = shield_ = false;
    fkAim_ = false;
    penTake_ = penRingOn_ = false;
    celebrating_ = false;
    return;
  }
  // ---- movement relative to the camera ----
  float ix = 0.0f, iy = 0.0f;
  if (down(map, Cmd::MoveRight)) ix += 1.0f;
  if (down(map, Cmd::MoveLeft)) ix -= 1.0f;
  if (down(map, Cmd::MoveUp)) iy += 1.0f;
  if (down(map, Cmd::MoveDown)) iy -= 1.0f;
  Vector2 fwdV = fromAngle(aim.cameraYaw);         // screen up
  Vector2 rightV{-fwdV.y, fwdV.x};                 // screen right
  Vector2 mv{fwdV.x * iy + rightV.x * ix, fwdV.y * iy + rightV.y * ix};
  float l = len(mv);
  move_ = l > 1e-3f ? Vector2{mv.x / l, mv.y / l} : Vector2{0, 0};
  sprint_ = down(map, Cmd::Sprint);
  if (heldFor_ > 0.0f) {
    // the keys held by a script (holdMove), unless the player presses some
    heldFor_ -= dt;
    if (l <= 1e-3f) {
      move_ = heldMove_;
      sprint_ = sprint_ || heldSprint_;
    }
  }

  // ---- a goal of his celebrated by the player: he runs the scorer and the
  // shot button starts the celebration (nothing else: no kick, no tackle) ----
  celebrating_ = m.celebrationControl() && m.ceremony().actor == c;
  if (celebrating_) {
    charging_ = false;
    press_ = jockey_ = shield_ = false;
    fkAim_ = false;
    penTake_ = penRingOn_ = false;
    preview_ = -1;
    if (pressed(map, Cmd::Shoot)) celebrateLatched_ = true;
    return;
  }

  bool hasBall = m.owner == c;
  bool restartTaker = (m.phase() == Phase::Restart || m.phase() == Phase::Kickoff) && m.restart.taker == c;

  // ---- direct free kick within shooting range: aim and spin ----
  // (from the walk back to the mark until the kick: during the run-up the
  // kick is ordered and nothing changes any more)
  bool fkFree = restartTaker && m.phase() == Phase::Restart && m.restart.kind == RestartKind::FreeKick;
  bool fkRun = fkFree && (m.restart.stage == PrepStage::RunUp || m.restart.runQueued);  // the kick is ordered
  bool fkNow = fkFree && (m.restart.stage == PrepStage::StepBack || m.restart.stage == PrepStage::Set || fkRun);
  if (fkNow && !fkAim_) {
    // a new free kick: struck through the middle of the ball, aimed at the middle of the goal
    fkContact_ = Vector2{0.0f, 0.0f};
    fkTarget_ = Vector3{goalLineX(m.attackDir(team)), 1.3f, 0.0f};
    fkPathValid_ = false;
  }
  fkAim_ = fkNow;
  if (fkAim_) {
    move_ = Vector2{0.0f, 0.0f};
    sprint_ = false;
  }
  if (fkAim_ && !fkRun) {
    // the point of contact, moved round the ball by the movement keys (the
    // taker goes to the start of the run-up it needs)
    float rate = 1.3f * dt;
    setFreeKickContact(Vector2{fkContact_.x + ix * rate, fkContact_.y + iy * rate});
    m.setFreeKickContact(fkContact_);
    if (aim.goalValid) {
      float goalX = goalLineX(m.attackDir(team));
      fkTarget_ = Vector3{goalX, clampf(aim.goalPlane.y, 0.1f, kGoalHeight + 1.2f),
                          clampf(aim.goalPlane.z, -(kGoalHalfWidth + 3.0f), kGoalHalfWidth + 3.0f)};
    }
  } else {
    fkPath_.clear();
    fkPathValid_ = false;
  }
  bool attacking = hasBall || restartTaker || (m.owner < 0 && m.lastTeam == team) ||
                   (m.owner >= 0 && m.teamOf(m.owner) == team);

  // ---- penalty: the style, the circle and the aim ----
  const RestartState& rs = m.restart;
  bool penTaker = restartTaker && m.phase() == Phase::Restart && rs.kind == RestartKind::Penalty;
  bool penOrdered = penTaker && (rs.stage == PrepStage::RunUp || rs.runQueued);
  if (penTaker && !penTake_) {
    // a new penalty: aimed at the middle of the goal, the circle at rest, the
    // taker's own style (the one he always takes; another can be chosen for
    // this kick)
    penRingTime_ = 0.0f;
    penLocked_ = -1.0f;
    penTarget_ = Vector3{goalLineX(m.attackDir(team)), 1.0f, 0.0f};
    penStyle_ = m.players[static_cast<size_t>(c)].info.penaltyStyle();
    m.setPenaltyStyle(penStyle_);
  }
  penTake_ = penTaker;
  penRingOn_ = penTaker && rs.ready && !penOrdered && !kickLatched_;  // (a shot released: on its way to the match)
  if (penTaker) {
    move_ = Vector2{0.0f, 0.0f};  // he waits at his mark
    sprint_ = false;
    // the aim on the goal: before the kick is ordered, and in a stutter
    // while he waits on the keeper. The mouse puts it where it points as it
    // moves; the movement keys (a stick, later) move it from where it is,
    // so that it never depends on the mouse alone.
    const PenaltyRun& run = penaltyRun(rs.runOrder.penStyle);
    bool stutterAim = penOrdered && rs.stage == PrepStage::RunUp && run.reAim && rs.stutter >= 0.0f &&
                      rs.stutter < run.holdTime + 0.15f;
    if (!penOrdered || stutterAim) {
      float goalX = goalLineX(m.attackDir(team));
      if (aim.goalValid && aim.pointerMoved) penTarget_ = Vector3{goalX, aim.goalPlane.y, aim.goalPlane.z};
      penTarget_ = penaltyAimStep(penTarget_, ix, iy, aim.cameraYaw, dt);
      penTarget_.x = goalX;
    }
    if (stutterAim) m.setPenaltyAim(Vector2{penTarget_.x, penTarget_.z}, (penTarget_.y - 0.15f) / (kGoalHeight - 0.35f));
    if (!penOrdered && pressed(map, Cmd::PenaltyStyle)) {
      // the next style: he goes to the start of that run-up
      penStyle_ = nextPenaltyStyle(penStyle_);
      m.setPenaltyStyle(penStyle_);
    }
    if (penRingOn_) penRingTime_ += dt;
    const MatchPlayer& tk = m.players[c];
    int lead = m.teams[team].score - m.teams[1 - team].score;
    bool pressure = m.half() >= 2 && m.clockSeconds() >= 40.0f * 60.0f && lead <= 0 && lead >= -1;
    penPeriod_ = penaltyRingPeriod(tk.sk.composure, pressure);
    penRing_ = penaltyRingAt(penRingTime_, penPeriod_);
  }

  // ---- penalty against: choose the dive ----
  if (m.phase() == Phase::Restart && m.restart.kind == RestartKind::Penalty && m.restart.team != team) {
    int dir = 0;
    float h = 0.35f;
    bool any = false;
    if (down(map, Cmd::MoveLeft)) dir = -1, any = true;
    if (down(map, Cmd::MoveRight)) dir = 1, any = true;
    if (down(map, Cmd::MoveUp)) h = 0.85f, any = true;
    if (down(map, Cmd::MoveDown)) h = 0.0f, any = true;
    if (any) m.setPenaltyDive(dir, h);
  }

  // ---- kicks: hold to charge, release to kick ----
  const Cmd kickCmds[4] = {Cmd::Shoot, Cmd::Pass, Cmd::ThroughPass, Cmd::LoftedPass};
  bool canKick = canKickNow(m);
  if (!charging_ && canKick) {
    for (Cmd k : kickCmds) {
      if (pressed(map, k)) {
        charging_ = true;
        chargeCmd_ = k;
        chargeTime_ = 0.0f;
        break;
      }
    }
  }
  if (charging_) {
    chargeTime_ += dt;
    if (!down(map, chargeCmd_) || released(map, chargeCmd_)) {
      if (penRingOn_) penLocked_ = penRing_, penRingOn_ = false;  // the circle as it was at the release
      kickLatched_ = true;
      latchedCmd_ = chargeCmd_;
      latchedPower_ = power();
      latchFinesse_ = down(map, Cmd::FinesseMod);
      latchLow_ = down(map, Cmd::LowShotMod);
      latchChip_ = down(map, Cmd::ChipMod);
      charging_ = false;
    } else if (!canKick && !hasBall) {
      charging_ = false;  // the chance is gone
    }
  }

  // ---- defending ----
  press_ = jockey_ = false;
  m.humanCallsPress = false;
  m.humanKeeperRush = false;
  if (!attacking && !charging_) {
    press_ = down(map, Cmd::Press);
    jockey_ = down(map, Cmd::Jockey);
    if (pressed(map, Cmd::Tackle)) tackleLatched_ = true;
    if (pressed(map, Cmd::Slide)) slideLatched_ = true;
    m.humanCallsPress = down(map, Cmd::TeammatePress);
    m.humanKeeperRush = down(map, Cmd::KeeperRush);
  }
  if (pressed(map, Cmd::SwitchPlayer) && !hasBall) m.requestSwitch();
  shield_ = hasBall && down(map, Cmd::Shield);

  // ---- receiver preview ----
  preview_ = -1;
  if ((hasBall || restartTaker) && aim.groundValid) preview_ = chooseReceiver(m, c, aim.ground);

  // ---- the free kick as it would go: worked out again when the aim changes ----
  if (fkAim_ && !fkRun) {
    bool shooting = !charging_ || chargeCmd_ == Cmd::Shoot;
    KickOrder o = freeKickOrder(m, charging_ ? power() : 0.7f, down(map, Cmd::FinesseMod), down(map, Cmd::LowShotMod));
    bool same = fkPathValid_ && o.type == fkPathOrder_.type && std::fabs(o.contact.x - fkPathOrder_.contact.x) < 0.004f &&
                std::fabs(o.contact.y - fkPathOrder_.contact.y) < 0.004f && std::fabs(o.power - fkPathOrder_.power) < 0.01f &&
                dist(o.target, fkPathOrder_.target) < 0.02f && std::fabs(o.aimHeight - fkPathOrder_.aimHeight) < 0.004f &&
                Vector3Distance(m.ball.pos, fkPathBall_) < 0.01f;
    if (!shooting) {
      fkPath_.clear();  // a pass to a teammate: no shot to show
      fkPathValid_ = false;
    } else if (!same) {
      fkPath_ = m.previewKick(c, o);
      fkPathOrder_ = o;
      fkPathBall_ = m.ball.pos;
      fkPathValid_ = true;
    }
  }
}

void HumanController::setFreeKickContact(Vector2 c) {
  float l = std::sqrt(c.x * c.x + c.y * c.y);
  fkContact_ = l > 1.0f ? Vector2{c.x / l, c.y / l} : c;
}

void HumanController::orderKick(Cmd which, float power, bool finesse, bool low) {
  if (penRingOn_) penLocked_ = penRing_, penRingOn_ = false;
  charging_ = false;
  kickLatched_ = true;
  latchedCmd_ = which;
  latchedPower_ = clampf(power, 0.0f, 1.0f);
  latchFinesse_ = finesse;
  latchLow_ = low;
  latchChip_ = false;
}

KickOrder HumanController::freeKickOrder(const Match& m, float power, bool finesse, bool low) const {
  KickOrder o;
  int c = m.controlled();
  int team = c >= 0 ? m.players[c].team : std::max(0, m.config().humanTeam);
  o.type = low ? KickType::LowShot : (finesse ? KickType::Finesse : KickType::Shot);
  o.power = clampf(power, 0.0f, 1.0f);
  o.shaped = true;
  o.contactSet = true;
  o.contact = fkContact_;
  o.curl = -fkContact_.x;
  o.dip = fkContact_.y;
  o.target = Vector2{goalLineX(m.attackDir(team)), fkTarget_.z};
  // driven low under the wall, or at the height the cursor points at
  o.aimHeight = low ? 0.0f : clampf((fkTarget_.y - 0.15f) / (kGoalHeight - 0.35f), 0.0f, 1.0f);
  return o;
}

int HumanController::chooseReceiver(const Match& m, int self, Vector2 aim) const {
  const MatchPlayer& p = m.players[self];
  Vector2 from = p.body.pos;
  Vector2 dirAim{aim.x - from.x, aim.y - from.y};
  if (len(dirAim) < 2.5f) dirAim = fromAngle(p.body.facing);
  dirAim = norm(dirAim);
  int best = -1;
  float bestScore = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = m.first(p.team) + k;
    if (j == self) continue;
    const MatchPlayer& q = m.players[j];
    if (!q.active) continue;
    Vector2 to{q.body.pos.x - from.x, q.body.pos.y - from.y};
    float d = len(to);
    if (d < 1.0f) continue;
    float ang = std::acos(clampf(dot(norm(to), dirAim), -1.0f, 1.0f));
    if (ang > 1.05f) continue;  // outside a 60 degree cone
    float score = dist(q.body.pos, aim) + ang * 9.0f + (q.keeper ? 8.0f : 0.0f);
    if (score < bestScore) {
      bestScore = score;
      best = j;
    }
  }
  return best;
}

KickOrder HumanController::buildOrder(Match& m, Cmd which, float power) const {
  int c = m.controlled();
  const MatchPlayer& p = m.players[c];
  int team = p.team;
  float dir = static_cast<float>(m.attackDir(team));
  Vector2 bp = m.ballGround();
  Vector2 aim = aim_.groundValid ? aim_.ground : Vector2{bp.x + dir * 20.0f, bp.y};
  KickOrder o;
  o.power = power;
  bool throwIn = m.phase() == Phase::Restart && m.restart.kind == RestartKind::ThrowIn && m.restart.taker == c;
  bool penalty = m.phase() == Phase::Restart && m.restart.kind == RestartKind::Penalty && m.restart.taker == c;
  bool goalKick = m.phase() == Phase::Restart && m.restart.kind == RestartKind::GoalKick && m.restart.taker == c;

  if (which == Cmd::Shoot && fkAim_) return freeKickOrder(m, power, latchFinesse_, latchLow_);
  if (which == Cmd::Shoot && !throwIn) {
    float goalX = goalLineX(m.attackDir(team));
    if (penalty) {
      o.type = KickType::Penalty;
      o.target = Vector2{goalX, penTarget_.z};
      o.aimHeight = clampf((penTarget_.y - 0.15f) / (kGoalHeight - 0.35f), 0.0f, 1.0f);
      o.timing = penLocked_ >= 0.0f ? penLocked_ : penRing_;
      o.penStyle = penStyle_;
      return o;
    }
    o.type = latchFinesse_ ? KickType::Finesse : (latchLow_ ? KickType::LowShot : (latchChip_ ? KickType::Lob : KickType::Shot));
    Vector2 d{aim.x - bp.x, aim.y - bp.y};
    if (d.x * dir > 0.5f) {
      // aim at the point of the goal line the cursor lines up with
      float t = (goalX - bp.x) / d.x;
      o.target = Vector2{goalX, bp.y + d.y * t};
    } else {
      o.target = aim;
    }
    if (std::fabs(aim.x - goalX) < 4.0f) o.target.y = aim.y;  // cursor right on the goal mouth
    o.aimHeight = -1.0f;
    return o;
  }
  int rec = chooseReceiver(m, c, aim);
  if (throwIn) {
    Vector2 tgt = rec >= 0 ? m.players[rec].body.pos : aim;
    float d = dist(tgt, bp);
    o.type = (which == Cmd::LoftedPass || which == Cmd::Shoot || d > 14.0f) ? KickType::ThrowLong : KickType::ThrowShort;
    o.target = tgt;
    o.receiver = rec;
    return o;
  }
  switch (which) {
    case Cmd::ThroughPass: {
      o.type = KickType::Through;
      if (rec >= 0) {
        const MatchPlayer& r = m.players[rec];
        Vector2 run = len(r.body.vel) > 1.5f ? norm(r.body.vel) : Vector2{dir, 0.0f};
        float lead = 3.0f + 9.0f * power;
        o.target = clampToRect(Vector2{r.body.pos.x + run.x * lead, r.body.pos.y + run.y * lead}, kHalfLength - 1.0f,
                               kHalfWidth - 1.0f);
        o.receiver = rec;
      } else {
        o.target = aim;
      }
      break;
    }
    case Cmd::LoftedPass: {
      float fx = p.body.pos.x * dir;
      bool wide = std::fabs(p.body.pos.y) > 12.0f && fx > kHalfLength - 30.0f;
      bool aimInBox = inPenaltyArea(aim, m.attackDir(team));
      if (wide && aimInBox) {
        o.type = KickType::Cross;
        o.target = aim;
        o.receiver = rec;
      } else {
        o.type = goalKick ? KickType::GoalKick : KickType::Lofted;
        if (rec >= 0) {
          const MatchPlayer& r = m.players[rec];
          float flight = 0.9f + dist(bp, r.body.pos) / 25.0f;
          o.target = Vector2{r.body.pos.x + r.body.vel.x * flight, r.body.pos.y + r.body.vel.y * flight};
          o.receiver = rec;
        } else {
          o.target = aim;
        }
      }
      break;
    }
    default: {
      o.type = KickType::Pass;
      if (rec >= 0) {
        const MatchPlayer& r = m.players[rec];
        // lead the receiver by the time the pass will really take
        float d = dist(bp, r.body.pos);
        float lead = groundPassTime(m.physics.env, KickType::Pass, d, power, 0.0f, p.sk);
        lead = groundPassTime(m.physics.env, KickType::Pass,
                              dist(bp, Vector2{r.body.pos.x + r.body.vel.x * lead, r.body.pos.y + r.body.vel.y * lead}),
                              power, 0.0f, p.sk);
        o.target = Vector2{r.body.pos.x + r.body.vel.x * lead, r.body.pos.y + r.body.vel.y * lead};
        o.receiver = rec;
      } else {
        o.target = aim;
      }
      break;
    }
  }
  return o;
}

PlayerCommand HumanController::commandForStep(Match& m) {
  PlayerCommand cmd;
  int c = m.controlled();
  if (c < 0) return cmd;
  const MatchPlayer& p = m.players[c];
  cmd.move = move_;
  cmd.sprint = sprint_;
  if (celebrateLatched_) {
    // only while the player runs the scorer of his goal; otherwise it is dropped
    cmd.celebrate = m.celebrationControl();
    celebrateLatched_ = false;
    if (cmd.celebrate) return cmd;
  }
  // pressing: run at the ball carrier (or the ball)
  if (press_) {
    Vector2 tgt = m.ballGround();
    if (m.owner >= 0 && m.teamOf(m.owner) != p.team) {
      const Body& cb = m.players[m.owner].body;
      tgt = Vector2{cb.pos.x + cb.vel.x * 0.3f, cb.pos.y + cb.vel.y * 0.3f};
    } else if (m.owner < 0) {
      float t;
      tgt = m.interceptPoint(c, &t);
    }
    Vector2 d{tgt.x - p.body.pos.x, tgt.y - p.body.pos.y};
    if (len(d) > 0.3f) cmd.move = norm(d);
    cmd.hasFace = true;
    cmd.lookOnly = true;
    cmd.face = m.ballGround();
  }
  if (jockey_) {
    cmd.jockey = true;
    cmd.hasFace = true;
    cmd.lookOnly = true;
    cmd.face = m.ballGround();
  }
  cmd.shield = shield_;
  if (charging_ && aim_.groundValid) {
    // turn towards the aim while charging
    cmd.hasFace = true;
    cmd.lookOnly = false;
    cmd.face = aim_.ground;
  }
  if (kickLatched_) {
    cmd.kick = true;
    cmd.order = buildOrder(m, latchedCmd_, latchedPower_);
    cmd.hasFace = true;
    cmd.lookOnly = false;
    cmd.face = cmd.order.target;
    kickLatched_ = false;
  }
  if (tackleLatched_) {
    cmd.tackle = true;
    cmd.hasFace = true;
    cmd.lookOnly = false;
    cmd.face = m.ballGround();
    tackleLatched_ = false;
  }
  if (slideLatched_) {
    cmd.slide = true;
    if (len(cmd.move) < 0.1f) {
      Vector2 d{m.ballGround().x - p.body.pos.x, m.ballGround().y - p.body.pos.y};
      cmd.move = norm(d);
    }
    slideLatched_ = false;
  }
  return cmd;
}

}  // namespace rsf::controls
