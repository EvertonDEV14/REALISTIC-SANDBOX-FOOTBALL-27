#include "render/CrowdMood.hpp"

#include <algorithm>
#include <cmath>

#include "match/Match.hpp"

namespace rsf::render {

namespace {

bool isShot(int kickType) {
  using match::KickType;
  auto k = static_cast<KickType>(kickType);
  return k == KickType::Shot || k == KickType::Finesse || k == KickType::LowShot || k == KickType::Lob ||
         k == KickType::Penalty;
}

float smooth01(float a, float b, float x) {
  float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

bool validSide(int t) { return t == 0 || t == 1; }

bool isPass(int kickType) {
  using match::KickType;
  auto k = static_cast<KickType>(kickType);
  return k == KickType::Pass || k == KickType::Through || k == KickType::Lofted;
}

}  // namespace

void CrowdMoodTracker::reset() { *this = CrowdMoodTracker{}; }

void CrowdMoodTracker::push(CrowdShout kind, int side, float strength) {
  if (!validSide(side) || pending_.size() >= 24) return;
  pending_.push_back({kind, side, std::clamp(strength, 0.0f, 1.0f)});
}

void CrowdMoodTracker::onEvent(const match::MatchEvent& e, const match::Match& m) {
  using match::EventType;
  const int t = e.team;
  switch (e.type) {
    case EventType::Goal:
      passes_ = 0;
      if (!validSide(t)) break;
      cheer_[t] = 1.0f;
      dejected_[1 - t] = 1.0f;
      tension_[0] = tension_[1] = 0.0f;
      pulse_[0] = pulse_[1] = 0.0f;
      push(CrowdShout::GoalRoar, t, 1.0f);
      break;
    case EventType::Kick: {
      if (!validSide(t)) break;
      if (isShot(e.extra)) pulse_[t] = std::max(pulse_[t], 0.75f);
      if (!isPass(e.extra)) {
        passes_ = 0;  // a shot, a clearance or a restart ends the spell of passes
        break;
      }
      passes_ = passTeam_ == t ? passes_ + 1 : 1;
      passTeam_ = t;
      // a long spell of passes: the stand shouts "olé" with each one (sooner
      // when the team is ahead, as fans do)
      int lead = m.teams[t].score - m.teams[1 - t].score;
      int needed = lead > 0 ? 5 : 8;
      if (passes_ >= needed) push(CrowdShout::Ole, t, 0.45f + 0.06f * static_cast<float>(passes_ - needed));
      break;
    }
    case EventType::Possession:
      if (t != passTeam_) passes_ = 0;
      break;
    case EventType::NearMiss:
      if (!validSide(t)) break;
      pulse_[t] = 1.0f;
      push(CrowdShout::Groan, t, 0.75f);
      break;
    case EventType::Post:
    case EventType::Crossbar: {
      // after the whistle the ball is out of the game: a post is only a sound
      if (m.phase() == match::Phase::HalfTime || m.phase() == match::Phase::FullTime) break;
      int s = validSide(m.shotTeam) ? m.shotTeam : m.lastTeam;
      if (!validSide(s)) break;
      pulse_[s] = 1.0f;
      push(CrowdShout::Gasp, s, 1.0f);
      push(CrowdShout::Gasp, 1 - s, 0.7f);
      break;
    }
    case EventType::Save:
      if (!validSide(t)) break;
      push(CrowdShout::Applause, t, std::clamp(0.45f + e.value * 0.012f, 0.45f, 0.85f));
      push(CrowdShout::Groan, 1 - t, 0.55f);
      pulse_[1 - t] = std::max(pulse_[1 - t], 0.8f);
      break;
    case EventType::Tackle:
      if (e.value > 0.5f) passes_ = 0;  // the ball was won
      if (validSide(t) && e.value > 0.5f && tackleCooldown_ <= 0.0f) {
        push(CrowdShout::Applause, t, 0.3f);
        tackleCooldown_ = 8.0f;
      }
      break;
    case EventType::Foul:
      passes_ = 0;
      // fans of the fouled team whistle the offender
      if (validSide(t) && whistleCooldown_ <= 0.0f) {
        push(CrowdShout::Whistles, 1 - t, std::clamp(0.35f + e.value * 0.5f, 0.3f, 0.9f));
        whistleCooldown_ = 3.0f;
      }
      break;
    case EventType::Card:
      // the punished team's fans protest; a red card for the rival is celebrated
      if (!validSide(t)) break;
      push(CrowdShout::Whistles, t, e.value >= 2.0f ? 0.9f : 0.55f);
      if (e.value >= 2.0f) push(CrowdShout::Cheer, 1 - t, 0.6f);
      break;
    case EventType::Offside:
      passes_ = 0;
      if (validSide(t)) push(CrowdShout::Groan, t, 0.35f);
      break;
    case EventType::Whistle:
      passes_ = 0;
      // a penalty: its team's fans roar, the others protest
      if (validSide(t) && e.extra == static_cast<int>(match::RestartKind::Penalty)) {
        push(CrowdShout::Cheer, t, 0.85f);
        push(CrowdShout::Whistles, 1 - t, 0.85f);
      }
      break;
    case EventType::HalfTime:
      push(CrowdShout::Applause, 0, 0.45f);
      push(CrowdShout::Applause, 1, 0.35f);
      break;
    case EventType::FullTime: {
      int h = m.teams[0].score, a = m.teams[1].score;
      if (h > a) {
        push(CrowdShout::GoalRoar, 0, 0.6f);
        push(CrowdShout::Whistles, 1, 0.3f);
      } else if (a > h) {
        push(CrowdShout::Whistles, 0, 0.8f);
        push(CrowdShout::GoalRoar, 1, 0.6f);
      } else {
        push(CrowdShout::Applause, 0, 0.5f);
        push(CrowdShout::Applause, 1, 0.4f);
      }
      break;
    }
    default:
      break;
  }
}

void CrowdMoodTracker::update(float dt, const match::Match& m) {
  if (dt <= 0.0f) return;
  tackleCooldown_ = std::max(0.0f, tackleCooldown_ - dt);
  whistleCooldown_ = std::max(0.0f, whistleCooldown_ - dt);
  held_ = std::max(0.0f, held_ - 2.0f * dt);
  Vector2 b = m.ballGround();
  int pos = m.possessionTeam();
  for (int t = 0; t < 2; ++t) {
    float dir = static_cast<float>(m.attackDir(t));
    float progress = (b.x * dir + 52.5f) / 105.0f;  // 0 own goal line .. 1 opponent goal line
    float central = 1.0f - 0.5f * std::clamp((std::fabs(b.y) - 9.0f) / 25.0f, 0.0f, 1.0f);
    float target = smooth01(0.62f, 0.92f, progress) * central * (pos == t ? 1.0f : 0.45f);
    match::Phase ph = m.phase();
    if (ph == match::Phase::Restart) {
      const auto& r = m.restart;
      if (r.team == t && r.kind == match::RestartKind::Penalty) target = 1.0f;
      else if (r.team == t && (r.kind == match::RestartKind::Corner || r.kind == match::RestartKind::FreeKick))
        target = std::max(target, 0.55f);
      else target *= 0.6f;
    } else if (ph != match::Phase::Play) {
      target = 0.0f;
    }
    tension_[t] += (target - tension_[t]) * std::min(1.0f, dt * 1.4f);
    pulse_[t] *= std::exp(-1.3f * dt);
    // the scorer's fans stay on their feet while the players celebrate (the
    // goal pause, the crowd shot of the goal scene in it); with the ball
    // back on the spot they sit down
    cheer_[t] = std::max(0.0f, cheer_[t] - dt / (ph == match::Phase::GoalPause ? 30.0f : 9.0f));
    dejected_[t] = std::max(0.0f, dejected_[t] - dt / 7.0f);
  }
}

CrowdMood CrowdMoodTracker::mood() const {
  CrowdMood out;
  float ex0 = std::clamp(std::max(tension_[0], pulse_[0]), 0.0f, 1.0f);
  float ex1 = std::clamp(std::max(tension_[1], pulse_[1]), 0.0f, 1.0f);
  out.excite = {ex0, ex1, std::max(0.35f * (ex0 + ex1), 0.65f * held_)};
  out.cheer = {cheer_[0], cheer_[1], 0.3f * std::max(cheer_[0], cheer_[1]) * (1.0f - held_)};
  out.dejected = {dejected_[0], dejected_[1], 0.0f};
  return out;
}

float CrowdMoodTracker::loudness() const {
  float t = std::max(std::max(tension_[0], pulse_[0]), std::max(tension_[1], pulse_[1]));
  float c = std::max(cheer_[0], cheer_[1]);
  return std::clamp(0.3f + 0.4f * t + 0.6f * c, 0.0f, 1.0f);
}

void CrowdMoodTracker::hold(int side, float joy, float sadness, float excite) {
  const int s = side & 1;
  cheer_[s] = std::clamp(joy, 0.0f, 1.0f);
  dejected_[s] = std::clamp(sadness, 0.0f, 1.0f);
  pulse_[s] = std::max(pulse_[s], std::clamp(excite, 0.0f, 1.0f));
  held_ = 1.0f;
}

std::vector<CrowdReaction> CrowdMoodTracker::takeReactions() {
  std::vector<CrowdReaction> out;
  out.swap(pending_);
  return out;
}

}  // namespace rsf::render
