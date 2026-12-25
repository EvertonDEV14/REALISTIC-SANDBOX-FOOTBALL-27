#include "matchday/Replay.hpp"

#include <algorithm>
#include <cmath>

namespace rsf::matchday {

using namespace rsf::match;

Body lerpBody(const Body& a, const Body& b, float t, float dt) {
  if (dist2(a.pos, b.pos) > 4.0f) return b;  // a teleport (restart positions)
  const float left = (1.0f - t) * dt;  // how long before the second one
  // Another action: it began as long before the second step as its clock
  // says (one that just ended, or took the clock over, changed at that step).
  const bool another = a.act != b.act || b.actTime < a.actTime;
  const float since = (b.act != Act::None && b.actTime < 1.5f * dt ? b.actTime : 0.0f) - left;
  const bool still = another && since < 0.0f;  // (still at what he did)
  Body o = still ? a : b;
  o.pos = {lerpf(a.pos.x, b.pos.x, t), lerpf(a.pos.y, b.pos.y, t)};
  o.vel = {lerpf(a.vel.x, b.vel.x, t), lerpf(a.vel.y, b.vel.y, t)};
  o.facing = wrapAngle(a.facing + wrapAngle(b.facing - a.facing) * t);
  if (std::fabs(b.stride - a.stride) < 2.0f) o.stride = lerpf(a.stride, b.stride, t);
  o.turn = lerpf(a.turn, b.turn, t);
  if (!another) {
    o.actTime = lerpf(a.actTime, b.actTime, t);
    if (a.actEta >= 0.0f && b.actEta >= 0.0f) o.actEta = lerpf(a.actEta, b.actEta, t);
    if (a.actMeets && b.actMeets) o.actBall = Vector3Lerp(a.actBall, b.actBall, t);
    if ((a.actMeets && b.actMeets) || b.act == Act::Tackle) o.actOff = a.actOff + wrapAngle(b.actOff - a.actOff) * t;
  } else if (still) {
    o.actTime = a.actTime + t * dt;
    if (a.actEta >= 0.0f) o.actEta = std::max(0.0f, a.actEta - t * dt);
  } else {
    if (b.act != Act::None && b.actTime < 1.5f * dt) o.actTime = since;
    if (b.actEta >= 0.0f) o.actEta = b.actEta + left;
  }
  if (a.holdingBall && b.holdingBall) o.holdTime = lerpf(a.holdTime, b.holdTime, t);
  o.jostle = lerpf(a.jostle, b.jostle, t);
  // The contact he felt last: a new one from the moment it came (with the
  // fall it is the start of).
  const Body& felt = b.hitAge < a.hitAge && b.hitAge < left && (still || !another) ? a : b;
  o.hitPush = felt.hitPush;
  o.hitHeight = felt.hitHeight;
  o.stumble = felt.stumble;
  o.fallVel = felt.fallVel;
  o.hitAge = &felt == &a ? a.hitAge + t * dt : std::max(0.0f, b.hitAge - left);
  return o;
}

namespace {

// The two frames around t, how far between them (0 at the first) and how far
// apart they are (s).
struct Span {
  size_t a = 0, b = 0;
  float f = 0.0f, dt = kDt;
};

Span spanAt(const std::vector<ReplayFrame>& frames, float t) {
  Span s;
  if (frames.empty()) return s;
  if (t <= frames.front().time) return s;
  if (t >= frames.back().time) {
    s.a = s.b = frames.size() - 1;
    return s;
  }
  auto it = std::upper_bound(frames.begin(), frames.end(), t, [](float v, const ReplayFrame& f) { return v < f.time; });
  s.b = static_cast<size_t>(it - frames.begin());
  s.a = s.b - 1;
  s.dt = std::max(0.0f, frames[s.b].time - frames[s.a].time);
  s.f = s.dt > 1e-6f ? std::clamp((t - frames[s.a].time) / s.dt, 0.0f, 1.0f) : 0.0f;
  return s;
}

Vector3 lerpBall(const BallState& a, const BallState& b, float f) {
  if (Vector3DistanceSqr(a.pos, b.pos) > 9.0f) return b.pos;  // put back on a spot
  return Vector3Lerp(a.pos, b.pos, f);
}

}  // namespace

void ReplayClip::sample(float t, render::SceneFrame& out) const {
  if (frames.empty()) return;
  Span s = spanAt(frames, t);
  const ReplayFrame& A = frames[s.a];
  const ReplayFrame& B = frames[s.b];
  for (size_t i = 0; i < out.players.size(); ++i) {
    out.players[i] = lerpBody(A.players[i], B.players[i], s.f, s.dt);
    out.active[i] = s.f < 0.5f ? A.active[i] : B.active[i];
  }
  for (size_t k = 0; k < out.officials.size(); ++k) out.officials[k] = lerpBody(A.officials[k], B.officials[k], s.f, s.dt);
  out.officialsVisible = true;
  out.ball = s.f < 0.5f ? A.ball : B.ball;
  out.ball.pos = lerpBall(A.ball, B.ball, s.f);
  out.ball.rot = QuaternionSlerp(A.ball.rot, B.ball.rot, s.f);
  out.ballVisible = true;
  // nothing of the player's controls in a replay
  out.controlled = -1;
  out.passTarget = -1;
  out.showAim = false;
  out.freeKickAim = false;
  out.aimPathCount = 0;
  out.penaltyRing = false;
  out.penaltyAim = false;
  out.tunnelGateOpen = false;
  out.moment = std::clamp(t, start(), end());
  out.mayReturn = false;
}

Vector3 ReplayClip::ballAt(float t) const {
  if (frames.empty()) return Vector3{0.0f, kBallRadius, 0.0f};
  Span s = spanAt(frames, t);
  return lerpBall(frames[s.a].ball, frames[s.b].ball, s.f);
}

Body ReplayClip::playerBody(int i, float t) const {
  if (frames.empty() || i < 0 || i >= render::kScenePlayers) return Body{};
  Span s = spanAt(frames, t);
  return lerpBody(frames[s.a].players[static_cast<size_t>(i)], frames[s.b].players[static_cast<size_t>(i)], s.f, s.dt);
}

Vector2 ReplayClip::playerAt(int i, float t) const { return playerBody(i, t).pos; }

const TimedEvent* ReplayClip::find(EventType type, int player, float from) const {
  for (const TimedEvent& e : events)
    if (e.event.type == type && e.time >= from && (player < 0 || e.event.player == player)) return &e;
  return nullptr;
}

const TimedEvent* ReplayClip::findLast(EventType type, int player, float before) const {
  const TimedEvent* best = nullptr;
  for (const TimedEvent& e : events)
    if (e.event.type == type && e.time <= before && (player < 0 || e.event.player == player)) best = &e;
  return best;
}

// ---------------------------------------------------------------------------

ReplayRecorder::ReplayRecorder(float seconds) {
  size_t n = static_cast<size_t>(std::max(1.0f, seconds) / kDt) + 1;
  ring_.resize(n);
}

void ReplayRecorder::clear() {
  head_ = count_ = 0;
  events_.clear();
}

float ReplayRecorder::earliest() const { return count_ ? at(0).time : 0.0f; }
float ReplayRecorder::latest() const { return count_ ? at(count_ - 1).time : 0.0f; }

void ReplayRecorder::record(const Match& m) {
  ReplayFrame& f = ring_[head_];
  f.time = m.simTime();
  const size_t n = std::min(f.players.size(), m.players.size());
  for (size_t i = 0; i < n; ++i) {
    f.players[i] = m.players[i].body;
    f.active[i] = m.players[i].active || m.players[i].leaving;  // drawn while walking off
  }
  for (size_t k = 0; k < f.officials.size() && k < m.officials.size(); ++k) f.officials[k] = m.officials[k].body;
  f.ball = m.ball;
  head_ = (head_ + 1) % ring_.size();
  count_ = std::min(count_ + 1, ring_.size());
  for (const MatchEvent& e : m.events) {
    // what changes nothing on the screen is not kept
    if (e.type == EventType::Possession || e.type == EventType::Danger) continue;
    events_.push_back(TimedEvent{f.time, e});
  }
  // events older than the oldest frame are of no use any more
  const float oldest = earliest();
  size_t drop = 0;
  while (drop < events_.size() && events_[drop].time < oldest) ++drop;
  if (drop > 0) events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(drop));
}

ReplayClip ReplayRecorder::clip(float from, float to) const {
  ReplayClip c;
  if (count_ == 0 || to < from) return c;
  for (size_t k = 0; k < count_; ++k) {
    const ReplayFrame& f = at(k);
    if (f.time < from - 1e-4f) continue;
    if (f.time > to + 1e-4f) break;
    c.frames.push_back(f);
  }
  for (const TimedEvent& e : events_)
    if (e.time >= from - 1e-4f && e.time <= to + 1e-4f) c.events.push_back(e);
  return c;
}

}  // namespace rsf::matchday
