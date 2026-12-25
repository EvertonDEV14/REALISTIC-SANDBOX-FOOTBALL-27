// Referee (diagonal system, keeps a clear view of play without getting in
// the way) and the two assistants (following the second-to-last defender).
#include <algorithm>
#include <cmath>

#include "ai/AiCommon.hpp"
#include "match/Traffic.hpp"

namespace rsf::match {

namespace {

constexpr float kStepAside = 4.0f;  // m/s

// What takes the referee to somebody instead of following the play.
struct Errand {
  int toPlayer = -1;         // the player he walks straight up to (a card to show him), not kept away from
  bool standGround = false;  // players round him (a penalty contested): he stays where he is, turned to
                             // `toPlayer`, instead of keeping his distance from them
  bool among = false;        // two of them at each other: in among them to part them, round whoever is in
                             // his way there, turned to `watch`
  bool shows = false;        // the card is out: he stays there, whoever else comes near
  Vector2 watch{0.0f, 0.0f};
  float room = 2.5f;  // left to every player where he goes (m)
};

// `shuffle`: an assistant on the touchline, who side-steps along it square
// to the play for longer than the referee does.
void moveOfficial(Official& o, Vector2 target, float dt, const Match& m, bool shuffle, const Errand& errand = {}) {
  const int toPlayer = errand.toPlayer;
  const bool standGround = errand.standGround || errand.among || errand.shows;
  Body& b = o.body;
  // avoid players and the ball
  for (int i = 0; i < static_cast<int>(m.players.size()) && !standGround; ++i) {
    const MatchPlayer& p = m.players[i];
    if (!p.active || i == toPlayer) continue;
    Vector2 d{target.x - p.body.pos.x, target.y - p.body.pos.y};
    float l = len(d);
    if (l < errand.room && l > 0.01f) target = Vector2{target.x + d.x / l * (errand.room - l), target.y + d.y / l * (errand.room - l)};
  }
  Vector2 d{target.x - b.pos.x, target.y - b.pos.y};
  float l = len(d);
  const bool straight = toPlayer >= 0;  // purposeful: a run up to him that stops there
  float want = l < 0.4f ? 0.0f : std::min(o.topSpeed, l * (straight ? 1.8f : 1.2f));
  if (l > 15.0f) want = o.topSpeed;
  else if (l < 6.0f && !straight) want = std::min(want, 4.0f);
  Vector2 desired = l > 0.01f ? Vector2{d.x / l * want, d.y / l * want} : Vector2{0.0f, 0.0f};
  if ((!straight && !standGround) || (errand.among && l > 1.6f)) {
    // round whoever is on his way there (as the players do: traffic::steer)
    desired = traffic::round(m, -1, b.pos, desired, o.bend, -1, dt);
  } else {
    o.bend = 0.0f;
  }
  Vector2 dv{desired.x - b.vel.x, desired.y - b.vel.y};
  float acc = (straight ? 6.5f : 5.0f) * dt;
  float dl = len(dv);
  if (dl > acc) dv = Vector2{dv.x / dl * acc, dv.y / dl * acc};
  b.vel = Vector2{b.vel.x + dv.x, b.vel.y + dv.y};
  b.pos = Vector2{b.pos.x + b.vel.x * dt, b.pos.y + b.vel.y * dt};
  // ... and somebody who comes at him all the same: he steps out of the way
  for (const MatchPlayer& p : m.players) {
    if ((!p.active && !p.leaving) || errand.standGround) continue;
    const Vector2 away{b.pos.x - p.body.pos.x, b.pos.y - p.body.pos.y};
    const float gap = len(away);
    if (gap >= 2.0f * kPlayerRadius || gap < 1e-4f) continue;
    const float step = std::min(2.0f * kPlayerRadius - gap, kStepAside * dt);
    b.pos = Vector2{b.pos.x + away.x / gap * step, b.pos.y + away.y / gap * step};
  }
  float sp = len(b.vel);
  b.stride += sp * dt / (1.05f + 0.10f * sp);
  // Watching the ball: square to it while walking or side-stepping, turned
  // towards the way he runs when he runs (nobody runs backwards or sideways
  // at speed), the head turned to the ball the rest of the way.
  // (Showing a card: the player he walks up to instead of the ball; close to
  // him, square to him all along, the card held up included, so that it is
  // shown face to face and he never snaps round as it goes up: official
  // Etapa 3, bug 4 of item 9.)
  float old = b.facing;
  Vector2 bp = errand.among ? errand.watch : toPlayer >= 0 ? m.players[toPlayer].body.pos : m.ballGround();
  Vector2 f{bp.x - b.pos.x, bp.y - b.pos.y};
  float lookYaw = len(f) > 0.1f ? angleOf(f) : b.facing;
  bool free = b.act != Act::Signal && b.act != Act::Card;
  if (toPlayer >= 0 && len(f) < 6.0f) {
    b.facing = approachAngle(b.facing, lookYaw, 7.0f * dt);
  } else if (free) {
    b.facing = approachAngle(b.facing, headingFor(b.facing, facingWay(b.vel, desired), lookYaw, shuffle), 7.0f * dt);
  }
  b.turn = wrapAngle(b.facing - old) / dt;
  float wantLook = free ? clampf(wrapAngle(lookYaw - b.facing), -kMaxLookTurn, kMaxLookTurn) : 0.0f;
  b.lookTurn += clampf(wantLook - b.lookTurn, -8.0f * dt, 8.0f * dt);
  if (b.act != Act::None) {
    b.actTime += dt;
    if (b.actTime >= b.actDur) b.act = Act::None;
  }
}

// Where the assistant stands for a corner taken by his flag (`end`, `side`:
// which one): behind it, as near the line of the goal line as the taker
// leaves him, who fetches the ball beside the flag and steps back over the
// lines to his mark.
Vector2 behindFlag(const RestartState& r, float end, float side) {
  constexpr float kRoom = 2.0f;  // from the taker's mark
  const Vector2 at{end * kHalfLength, side * (kHalfWidth + kBoardsBehind - 0.7f)};
  if (r.stage == PrepStage::None) return at;
  const float dy = at.y - r.mark.y, aside = std::sqrt(std::max(0.0f, kRoom * kRoom - dy * dy));
  if (std::fabs(at.x - r.mark.x) >= aside) return at;
  return Vector2{r.mark.x + ((at.x - r.mark.x) * end >= 0.0f ? end : -end) * aside, at.y};
}

}  // namespace

void officialsUpdate(Match& m) {
  Vector2 bp = m.ballGround();
  // ---- Referee: diagonal, 12-18 m from the ball ----
  Official& ref = m.officials[0];
  float sx = bp.x >= 0.0f ? 1.0f : -1.0f;
  Vector2 tgt{bp.x - sx * 9.0f, bp.y - 11.0f};
  if (bp.y < -14.0f) tgt.y = bp.y + 12.0f;  // ball near the far touchline: stay inside
  if (m.phase() == Phase::Restart && m.restart.kind == RestartKind::Penalty) {
    float end = m.restart.spot.x > 0 ? 1.0f : -1.0f;
    tgt = Vector2{m.restart.spot.x - end * 3.0f, -7.0f};
  }
  // a goal kick: to the middle, where it will come down, while the keeper
  // fetches the ball
  if (m.phase() == Phase::Restart && m.restart.kind == RestartKind::GoalKick) tgt = Vector2{m.restart.spot.x > 0.0f ? 14.0f : -14.0f, -9.0f};
  if (m.phase() == Phase::HalfTime || m.phase() == Phase::FullTime) tgt = Vector2{0.0f, -6.0f};
  // a goal: back towards the centre circle for the kick-off
  if (m.phase() == Phase::GoalPause) tgt = Vector2{0.0f, -6.0f};
  // a card: up to the player, a couple of metres from him, to show it
  const Ceremony& cer = m.ceremony();
  bool showing = cer.kind == CeremonyKind::Card;
  // a penalty contested (item 6.2 of the official Etapa 3): he stands his
  // ground where he gave it, facing the one who leads them, then walks away
  // to his place for the kick
  bool contested = cer.kind == CeremonyKind::Protest && cer.time < cer.refLeaves;
  if (showing || contested) tgt = cer.refSpot;
  else tgt = clampToRect(tgt, kHalfLength - 4.0f, kHalfWidth - 3.0f);
  Errand errand;
  if (showing || contested) errand.toPlayer = cer.actor;
  errand.standGround = contested;
  errand.among = m.clashOn();  // (before a straight red, now and then)
  errand.shows = showing && cer.cardAt >= 0.0f;
  errand.watch = cer.refLook;
  moveOfficial(ref, tgt, kDt, m, false, errand);
  if (!m.events.empty()) {
    for (const auto& e : m.events) {
      if ((e.type == EventType::Whistle || e.type == EventType::Foul || e.type == EventType::Goal) && ref.body.act == Act::None) {
        ref.body.act = Act::Whistle;
        ref.body.actTime = 0.0f;
        ref.body.actDur = 0.6f;
      }
    }
  }
  // ---- Assistants ----
  for (int a = 1; a <= 2; ++a) {
    Official& o = m.officials[a];
    // assistant 1 covers the left half (x < 0) on the far touchline,
    // assistant 2 the right half on the near touchline
    float halfSign = a == 1 ? -1.0f : 1.0f;
    int defendingTeam = m.attackDir(0) == static_cast<int>(halfSign) ? 1 : 0;  // team whose goal is on that half
    float line = m.offsideLine(defendingTeam);
    float x = halfSign > 0 ? std::max(line, bp.x) : std::min(line, bp.x);
    if (x * halfSign < 0.0f) x = 0.0f;
    x = clampf(x, -kHalfLength, kHalfLength);
    const float side = a == 1 ? -1.0f : 1.0f;
    Vector2 place{x, side * (kHalfWidth + 1.3f)};
    Errand post;
    const RestartState& r = m.restart;
    if (m.phase() == Phase::Restart && r.kind == RestartKind::Corner && r.spot.x * halfSign > 0.0f && r.spot.y * side > 0.0f) {
      place = behindFlag(r, halfSign, side);
      post.room = 1.9f;
    }
    o.topSpeed = 7.2f;
    moveOfficial(o, place, kDt, m, true, post);
    if (o.flagUp > 0.0f) o.flagUp -= kDt;
  }
}

}  // namespace rsf::match
