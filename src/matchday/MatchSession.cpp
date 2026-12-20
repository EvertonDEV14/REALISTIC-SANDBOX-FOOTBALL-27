#include "matchday/MatchSession.hpp"

#include <algorithm>
#include <cmath>

namespace rsf::matchday {

using namespace rsf::match;

namespace {

Body lerpBody(const Body& a, const Body& b, float t) {
  Body o = b;
  o.pos = {lerpf(a.pos.x, b.pos.x, t), lerpf(a.pos.y, b.pos.y, t)};
  // a teleport (restart positions) is not interpolated
  if (dist2(a.pos, b.pos) > 4.0f) o.pos = b.pos;
  o.vel = {lerpf(a.vel.x, b.vel.x, t), lerpf(a.vel.y, b.vel.y, t)};
  o.facing = wrapAngle(a.facing + wrapAngle(b.facing - a.facing) * t);
  if (std::fabs(b.stride - a.stride) < 2.0f) o.stride = lerpf(a.stride, b.stride, t);
  o.lean = lerpf(a.lean, b.lean, t);
  o.turn = lerpf(a.turn, b.turn, t);
  if (a.act == b.act) o.actTime = lerpf(a.actTime, b.actTime, t);
  if (a.act == b.act && a.actEta >= 0.0f && b.actEta >= 0.0f) o.actEta = lerpf(a.actEta, b.actEta, t);
  if (a.holdingBall && b.holdingBall) o.holdTime = lerpf(a.holdTime, b.holdTime, t);
  return o;
}

}  // namespace

MatchSession::MatchSession(const MatchConfig& cfg) : match_(std::make_unique<Match>(cfg)) { snapshot(); }

void MatchSession::snapshot() {
  for (int i = 0; i < render::kScenePlayers && i < static_cast<int>(match_->players.size()); ++i)
    prevPlayers_[static_cast<size_t>(i)] = match_->players[static_cast<size_t>(i)].body;
  for (int k = 0; k < render::kSceneOfficials; ++k) prevOfficials_[static_cast<size_t>(k)] = match_->officials[static_cast<size_t>(k)].body;
  prevBall_ = match_->ball;
}

void MatchSession::frame(float dt, bool simulate, const controls::ControlMap& map, const controls::AimInfo& aim, bool inputEnabled) {
  events_.clear();
  if (!simulate) {
    human_.frame(*match_, map, aim, dt, false);
    crowd_.update(dt, *match_);  // the stands stay alive while the clock is stopped
    return;
  }
  human_.frame(*match_, map, aim, dt, inputEnabled);
  acc_ += std::min(dt, 0.1f);
  int steps = 0;
  while (acc_ >= kDt && steps < 8) {
    snapshot();
    match_->setHumanCommand(human_.commandForStep(*match_));
    match_->step();
    for (const MatchEvent& e : match_->events) {
      events_.push_back(e);
      crowd_.onEvent(e, *match_);
    }
    acc_ -= kDt;
    simSeconds_ += kDt;
    ++steps;
  }
  if (steps >= 8) acc_ = 0.0f;  // the computer cannot keep up: drop time instead of spiralling
  crowd_.update(dt, *match_);
}

Body MatchSession::playerBody(int i) const {
  float t = std::clamp(acc_ / kDt, 0.0f, 1.0f);
  return lerpBody(prevPlayers_[static_cast<size_t>(i)], match_->players[static_cast<size_t>(i)].body, t);
}

Vector3 MatchSession::ballPosition() const {
  float t = std::clamp(acc_ / kDt, 0.0f, 1.0f);
  if (Vector3DistanceSqr(prevBall_.pos, match_->ball.pos) > 9.0f) return match_->ball.pos;
  return Vector3Lerp(prevBall_.pos, match_->ball.pos, t);
}

void MatchSession::fillFrame(render::SceneFrame& out, float presentationTime) const {
  const Match& m = *match_;
  float t = std::clamp(acc_ / kDt, 0.0f, 1.0f);
  for (int i = 0; i < render::kScenePlayers && i < static_cast<int>(m.players.size()); ++i) {
    auto k = static_cast<size_t>(i);
    out.players[k] = lerpBody(prevPlayers_[k], m.players[k].body, t);
    out.active[k] = m.players[k].active || m.players[k].leaving;  // drawn while walking off
  }
  for (int j = 0; j < render::kSceneOfficials; ++j) {
    auto k = static_cast<size_t>(j);
    out.officials[k] = lerpBody(prevOfficials_[k], m.officials[k].body, t);
  }
  out.officialsVisible = true;
  out.ball = m.ball;
  out.ball.pos = ballPosition();
  out.ball.rot = QuaternionSlerp(prevBall_.rot, m.ball.rot, t);
  out.ballVisible = true;
  bool human = m.config().humanTeam >= 0;
  out.controlled = human ? m.controlled() : -1;
  out.controlledTeam = std::max(0, m.config().humanTeam);
  out.passTarget = human ? human_.previewReceiver() : -1;
  out.showAim = human && human_.charging() && human_.aimValid();
  out.aimPoint = human_.aimPoint();
  out.power = human_.power();
  out.freeKickAim = human && human_.freeKickAiming() && !human_.freeKickPath().empty();
  out.aimPathCount = 0;
  if (out.freeKickAim) {
    const std::vector<Vector3>& path = human_.freeKickPath();
    out.aimPathCount = static_cast<int>(std::min(path.size(), out.aimPath.size()));
    for (int k = 0; k < out.aimPathCount; ++k) out.aimPath[static_cast<size_t>(k)] = path[static_cast<size_t>(k)];
    out.aimGoal = human_.freeKickTarget();
  }
  // the penalty circle: shown while it pulses, then as it was at the release
  // until the run-up
  bool penShown = human && human_.penaltyTaking() && m.restart.stage != match::PrepStage::RunUp &&
                  (human_.penaltyRingLive() || human_.penaltyLockedRing() >= 0.0f);
  out.penaltyRing = penShown;
  if (penShown) {
    float size = human_.penaltyRingLive() ? human_.penaltyRing() : human_.penaltyLockedRing();
    out.penaltyRingRadius = controls::HumanController::penaltyRingRadius(size);
    out.penaltyRingColor = controls::HumanController::penaltyRingColor(size);
  }
  out.penaltyAim = penaltyAimShown_ && human && human_.penaltyTaking() && m.restart.ready;
  out.penaltyAimPoint = human_.penaltyTarget();
  out.wear = wear();
  out.time = presentationTime;
  out.tunnelGateOpen = false;
}

float MatchSession::wear() const {
  const Match& m = *match_;
  float minutes = (m.half() - 1) * 45.0f + std::min(m.clockSeconds() / 60.0f, 50.0f);
  return std::clamp(0.08f + minutes / 90.0f * 0.5f, 0.0f, 0.6f);
}

}  // namespace rsf::matchday
