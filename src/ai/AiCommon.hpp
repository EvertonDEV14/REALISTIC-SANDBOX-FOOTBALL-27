#pragma once
// Small helpers shared by the AI modules.
#include "match/Match.hpp"

namespace rsf::match::ai {

// Steers a player to `target`. `urgency` 0 (walk) .. 1 (sprint when far).
inline void moveTo(PlayerCommand& c, const MatchPlayer& p, Vector2 target, float urgency, float arriveRadius = 0.6f) {
  Vector2 d{target.x - p.body.pos.x, target.y - p.body.pos.y};
  float l = len(d);
  if (l < arriveRadius * 0.5f) {
    c.move = Vector2{0.0f, 0.0f};
    return;
  }
  Vector2 dir{d.x / l, d.y / l};
  // slow down when arriving (jog speed is 64% of the top speed)
  float jog = 0.64f * p.maxSpeed();
  float want = std::min(1.0f, l / 3.0f);
  bool sprint = urgency > 0.55f && l > 4.5f - 3.0f * (urgency - 0.55f);
  if (!sprint && l < 6.0f) want = std::min(want, std::max(0.25f, std::sqrt(2.0f * 4.0f * l) / std::max(1.0f, jog)));
  c.move = Vector2{dir.x * want, dir.y * want};
  c.sprint = sprint;
}

// Turns the body to face `point` (aiming a kick, squaring up to a shot).
inline void face(PlayerCommand& c, Vector2 point) {
  c.hasFace = true;
  c.lookOnly = false;
  c.face = point;
}

// Watches `point` (the ball, an opponent): the body faces it only as far as
// the speed it runs at allows, the head turns the rest of the way (see
// PlayerCommand::lookOnly).
inline void look(PlayerCommand& c, Vector2 point) {
  c.hasFace = true;
  c.lookOnly = true;
  c.face = point;
}

// Nearest active opponent of `team` to `pos`.
inline int nearestOpponent(const Match& m, int team, Vector2 pos, float* outDist) {
  int best = -1;
  float bd = 1e9f;
  int o = other(team);
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = m.first(o) + k;
    const MatchPlayer& q = m.players[j];
    if (!q.active) continue;
    float d = dist(q.body.pos, pos);
    if (d < bd) {
      bd = d;
      best = j;
    }
  }
  if (outDist) *outDist = bd;
  return best;
}

// Relative forward coordinate (towards the opponent goal) of an absolute X.
inline float fwd(const Match& m, int team, float x) { return x * static_cast<float>(m.attackDir(team)); }

// How dangerous a position is for `team` (0..1): close to the opponent goal and central.
inline float threat(const Match& m, int team, Vector2 pos) {
  Vector2 g = m.oppGoal(team);
  float d = dist(pos, g);
  float central = 1.0f - clampf(std::fabs(pos.y) / kHalfWidth, 0.0f, 1.0f);
  float v = clampf(1.0f - d / 60.0f, 0.0f, 1.0f);
  return v * v * (0.6f + 0.4f * central);
}

// Probability-like safety of a ground pass from `from` to `to` (0 blocked .. 1 clear).
float laneSafety(const Match& m, int team, Vector2 from, Vector2 to, float ballSpeed, bool lofted);
// Rough chance that a shot from `pos` scores (0..1), considering blockers and the keeper.
float shotQuality(const Match& m, int shooter, Vector2 pos);

}  // namespace rsf::match::ai
