// The confrontation before a straight red card (match/Clash.hpp): who comes
// into it, its stages and what each of them does, the card at its end. Like
// the other ceremonies it is part of the match: people move by their commands
// and within their limits, the clock runs in real seconds, the restart waits,
// and Match::skipCeremony ends it at once with the card given.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "match/BallHold.hpp"
#include "match/CeremonyMoves.hpp"
#include "match/Clash.hpp"
#include "match/Hug.hpp"
#include "match/Match.hpp"
#include "match/Traffic.hpp"

namespace rsf::match {

const char* clashStageName(ClashStage s) {
  switch (s) {
    case ClashStage::Comes: return "vem tirar satisfação";
    case ClashStage::FaceOff: return "frente a frente";
    case ClashStage::Shove: return "empurrão";
    case ClashStage::Back: return "volta para cima";
    case ClashStage::Grab: return "agarrados pela camisa";
    case ClashStage::Parted: return "separados";
    case ClashStage::Over: return "encerrado";
    default: return "";
  }
}

namespace clash {

namespace {
// The face-off comes to the shoves and the grip in people's own time; the
// figures below are for the whole sequence to take 9 to 12 s.
float mean(const Body& a, const Body& b) { return 0.5f * (hold::bodyScale(a.height) + hold::bodyScale(b.height)); }
}  // namespace

float likely(float severity, float away) {
  if (severity <= Match::kRedFoul) return 0.0f;
  // (nearly 1.5 is the worst there is: from behind, at full speed)
  const float violent = clampf((severity - Match::kRedFoul) / 0.32f, 0.0f, 1.0f);
  const float needless = clampf((away - 1.2f) / 3.0f, 0.0f, 1.0f);
  return clampf(0.30f + 0.45f * violent + 0.25f * needless, 0.0f, 0.9f);
}

float gap(const Body& a, const Body& b, float of) { return of * mean(a, b); }

float facing(const Body& me, const Body& mate) {
  constexpr float kAside = 0.16f;  // rad (to his own left)
  const Vector2 to{mate.pos.x - me.pos.x, mate.pos.y - me.pos.y};
  const float L = len(to);
  return L > 1e-3f ? wrapAngle(angleOf(to) - kAside * smooth01((2.2f - L) / 1.2f)) : me.facing;
}

float tug(float t) {
  // (not a pendulum: jerks, one way and the other, never twice as strong)
  const float a = 2.0f * PI * t / kTug;
  return clampf((0.85f * std::sin(a) + 0.35f * std::sin(2.0f * a + 0.7f) + 0.2f * std::sin(0.37f * a)), -1.0f, 1.0f);
}

}  // namespace clash

namespace {

constexpr float kArriveMost = 6.5f;   // s: the rival is there by then, or the card comes without it
constexpr float kFollows = 0.45f;     // s: their teammates see it coming, and go after them (the others later)
constexpr float kFaceFor = 1.75f;     // s: nose to nose before the first shove
constexpr float kStagger = 0.42f;     // s: shoved, he goes back
constexpr float kBackMost = 2.2f;     // s: ... and is at him again by then
constexpr float kGrabFor = 1.9f;      // s: held by the shirt
constexpr float kGrabMost = 4.2f;     // ... with the referee still on his way
constexpr float kPartFor = 2.4f;      // s: taken apart
constexpr float kLetsGo = 0.5f;       // s: hands off somebody held (the end of Gesture::HoldBack)
constexpr float kHoldLeast = 1.1f;    // s: not worth taking hold of him for less
constexpr float kHeldOn = 1.2f;       // s: the rival is held while the referee goes to show the card
constexpr float kApart = 1.75f;       // m: how far each is taken from where they were
constexpr float kRefWaits = 2.2f;     // m: the referee by them, until he gets in between
constexpr float kDownFor = 4.6f;      // s: the one who was fouled stays on the grass
constexpr float kWalkedAway = 3.2f;   // s: the card being shown, the rival is walked away meanwhile

bool onFeet(const Body& b) {
  return b.act == Act::None || b.act == Act::React || b.act == Act::Celebrate || b.act == Act::Kick || b.act == Act::Tackle;
}

// Moving at `v` (m/s), turned to `face`.
PlayerCommand moving(const MatchPlayer& p, Vector2 v, Vector2 face) {
  PlayerCommand c;
  const float top = std::max(1.0f, p.maxSpeed()), jog = top * MatchPlayer::kJog, s = len(v);
  c.sprint = s > jog;
  const float cap = c.sprint ? top : jog;
  c.move = Vector2{v.x / cap, v.y / cap};
  c.hasFace = true;
  c.face = face;
  return c;
}

// The velocity that takes him to `gap` m from `to`, easing off as his legs
// let him; a little back when he is too near.
Vector2 upTo(const MatchPlayer& p, Vector2 to, float gap, float pace) {
  const Vector2 d{to.x - p.body.pos.x, to.y - p.body.pos.y};
  const float L = len(d), left = L - gap;
  if (L < 1e-3f) return {0.0f, 0.0f};
  const float v = left > 0.0f ? std::min({pace, p.arriveSpeed(left, 0.55f), 4.5f * left}) : std::max(-0.6f, 4.5f * left);
  return {d.x / L * v, d.y / L * v};
}

Vector2 along(Vector2 p, Vector2 u, float m) { return {p.x + u.x * m, p.y + u.y * m}; }

// ... to a place that goes along with somebody (no step behind him).
Vector2 withHim(const MatchPlayer& p, Vector2 to, float pace, const Body& him) {
  const Vector2 v = upTo(p, to, 0.0f, pace);
  const float near = clampf(1.0f - (dist(p.body.pos, to) - 0.4f) / 0.8f, 0.0f, 1.0f);
  return {v.x + him.vel.x * near, v.y + him.vel.y * near};
}

// What he is turned to, up to `mate`.
Vector2 atHim(const Body& me, const Body& mate) { return along(me.pos, fromAngle(clash::facing(me, mate)), 3.0f); }

// Where somebody stands to hold a man back: in front of him, who faces along
// `front`, a little to the side they come from; from that side as long as
// there is no room between the two of them (`apart`: how far they are).
Vector2 inFrontOf(Vector2 front, Vector2 side, float apart) {
  const float a = 1.25f + (0.26f - 1.25f) * smooth01((apart - 1.15f) / 1.1f);
  return Vector2{front.x * std::cos(a) + side.x * std::sin(a), front.y * std::cos(a) + side.y * std::sin(a)};
}

// How far from the man he holds: walking, the two of them have their legs
// between them (m).
float atArmsLength(const Body& holder, const Body& man) {
  return clash::gap(holder, man, clash::kHoldGap + 0.14f * clampf(len(man.vel) / 1.1f, 0.0f, 1.0f));
}

bool holding(const Body& b) { return b.act == Act::React && gestureOf(b.actParam) == Gesture::HoldBack; }

// The offender is clear of the one he brought down.
bool clearOfVictim(const Match& m) {
  const Ceremony& c = m.ceremony();
  if (c.clash.victim < 0) return true;
  const Body& v = m.players[c.clash.victim].body;
  return (v.act != Act::Fall && v.act != Act::GetUp) || dist(v.pos, m.players[c.actor].body.pos) > 1.9f;
}

}  // namespace

bool Match::clashOn() const {
  const Ceremony& c = ceremony_;
  return c.kind == CeremonyKind::Card && c.clash.rival >= 0 && c.clash.stage != ClashStage::None && c.clash.stage != ClashStage::Over;
}

Vector2 Match::clashSpot() const {
  const Ceremony& c = ceremony_;
  if (c.actor < 0 || c.clash.rival < 0) return Vector2{0.0f, 0.0f};
  const Vector2 a = players[c.actor].body.pos, b = players[c.clash.rival].body.pos;
  return Vector2{0.5f * (a.x + b.x), 0.5f * (a.y + b.y)};
}

Vector2 Match::clashPlace(int who, Vector2 middle) const {
  const Clash& k = ceremony_.clash;
  for (int q = 0; q < 2; ++q) {
    const float s = q == 0 ? -1.0f : 1.0f;  // (the offender's end of the line between them, the rival's)
    if (who >= 0 && who == k.holds[q]) return along(along(middle, k.side, 1.55f), k.way, 1.05f * s);
    if (who >= 0 && who == k.others[q]) return along(along(middle, k.side, 2.5f), k.way, 2.5f * s);
  }
  return along(middle, k.side, -kRefWaits);
}

bool Match::watchesClash(int i) const {
  const Ceremony& c = ceremony_;
  if (i < 0 || c.kind != CeremonyKind::Card || c.clash.rival < 0 || c.clash.stage == ClashStage::None) return false;
  if (c.clash.stage == ClashStage::Over && c.time > c.walkFrom + kWalkedAway) return false;
  return i == c.clash.victim || (i == restart.taker && !clashing(i) && dist(players[i].body.pos, clashSpot()) < 5.0f);
}

bool Match::clashing(int i) const {
  const Ceremony& c = ceremony_;
  if (i < 0 || c.kind != CeremonyKind::Card || c.clash.rival < 0) return false;
  const Clash& k = c.clash;
  if (i == c.actor || i == k.holds[0]) return true;
  // (the card being shown they all walk away from there, then back to their places)
  if (k.stage == ClashStage::Over && c.time > c.walkFrom + kWalkedAway) return false;
  return i == k.rival || i == k.holds[1] || i == k.others[0] || i == k.others[1];
}

float Match::sceneGap(int i, int j) const {
  if (hugging(i, j)) return hug::gap(players[i].body, players[j].body) - 0.02f;
  const Ceremony& c = ceremony_;
  if (c.kind != CeremonyKind::Card || c.clash.rival < 0) return 0.0f;
  const Clash& k = c.clash;
  auto pair = [&](int a, int b) { return a >= 0 && b >= 0 && ((a == i && b == j) || (a == j && b == i)); };
  const Body &a = players[i].body, &b = players[j].body;
  if (pair(c.actor, k.rival)) return clash::gap(a, b, std::min(clash::kFaceGap, clash::kGripGap)) - 0.06f;
  if (pair(c.actor, k.holds[0]) || pair(k.rival, k.holds[1])) return clash::gap(a, b, clash::kHoldGap) - 0.06f;
  return 0.0f;
}

// Whether this foul brings one. Drawn from the seed, the moment and the two
// of them, not from the match's random numbers: a match without one plays as
// it always did.
bool Match::clashComes(int offender, int victim, float severity) const {
  if (!cfg_.ceremonies || clashWish_ < 0 || ceremony_.kind == CeremonyKind::Card || players[offender].keeper) return false;
  if (clashWish_ > 0) return true;
  uint64_t x = cfg_.seed * 0x9E3779B97F4A7C15ull ^ (static_cast<uint64_t>(simTime_ * 60.0f) << 20) ^
               static_cast<uint64_t>(offender * 32 + victim);
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdull;
  x ^= x >> 33;
  const float u = static_cast<float>(static_cast<double>(x % 1000003u) / 1000003.0);
  return u < clash::likely(severity, dist(ballGround(), players[victim].body.pos));
}

void Match::startClash(int offender, int victim) {
  Ceremony c;
  c.kind = CeremonyKind::Card;
  c.actor = offender;
  c.team = teamOf(offender);
  c.cardKind = 2;
  // (how he takes the card, as startCardCeremony has it for a straight red)
  const int diff = teams[c.team].score - teams[other(c.team)].score;
  c.card = diff < 0 || (matchMinute() > 70.0f && diff <= 1) ? CardScene::RedProtest : CardScene::RedDisbelief;
  c.refSpot = officials[0].body.pos;
  c.length = 60.0f;  // set once the card is shown
  c.clash.pending = true;
  c.clash.victim = victim;
  ceremony_ = c;
}

void Match::clashStage(ClashStage s, float until) {
  Clash& k = ceremony_.clash;
  k.stage = s;
  k.at = ceremony_.time;
  k.until = until;
}

void Match::castClash() {
  Ceremony& c = ceremony_;
  Clash& k = c.clash;
  if (c.kind != CeremonyKind::Card || !k.pending) return;
  const int mine = c.team, theirs = other(mine);
  Body& down = players[k.victim].body;
  const bool fell = down.act == Act::Fall;
  // (the one who was fouled: from where he is to where he comes to rest)
  const Vector2 a = players[c.actor].body.pos, v0 = down.pos;
  const float falls = fell ? fall::distance(len(down.fallVel), 10.0f) : 0.0f;
  const Vector2 v = falls > 0.05f ? along(v0, norm(down.fallVel), falls) : v0;
  auto taken = [&](int i) {
    return i == c.actor || i == k.victim || i == k.rival || i == restart.taker || i == k.holds[0] || i == k.holds[1] ||
           i == k.others[0] || i == k.others[1];
  };
  // the nearest of a team who is free to come (`temper`: a hot head counts
  // for as many metres)
  auto nearest = [&](int team, float most, float temper) {
    int best = -1;
    float bestV = 1e9f;
    for (int q = 0; q < kPlayersPerTeam; ++q) {
      const int i = first(team) + q;
      const MatchPlayer& p = players[i];
      if (!p.active || p.keeper || taken(i) || !onFeet(p.body)) continue;
      const float d = dist(p.body.pos, a);
      if (d > most || d - temper * p.sk.aggression > bestV) continue;
      bestV = d - temper * p.sk.aggression;
      best = i;
    }
    return best;
  };
  k.rival = nearest(theirs, 24.0f, 8.0f);
  if (k.rival < 0) {
    // nobody near to come: the card straight away, as for any other
    const int who = c.actor, kind = c.cardKind;
    ceremony_ = Ceremony{};
    giveCard(who, kind);
    return;
  }
  k.holds[0] = nearest(mine, 34.0f, 0.0f);
  k.holds[1] = nearest(theirs, 34.0f, 0.0f);
  k.others[0] = nearest(mine, 28.0f, 0.0f);
  k.others[1] = nearest(theirs, 28.0f, 0.0f);
  // where he waits for the rival: off the one on the grass, and with neither
  // of them (nor a shove) going over him
  const Vector2 b = players[k.rival].body.pos;
  float best = 1e9f;
  for (int q = 0; q < 24; ++q) {
    const Vector2 u = fromAngle(2.0f * PI * static_cast<float>(q) / 24.0f);
    const Vector2 at = along(v, u, 3.0f);
    if (std::fabs(at.x) > kHalfLength - 2.5f || std::fabs(at.y) > kHalfWidth - 2.0f) continue;
    float cost = dist(a, at);
    if (segmentDistance(at, v0, v) < 2.2f) cost += 4.0f;
    for (const Vector2 body : {v0, v}) {
      if (segmentDistance(body, a, at) < std::min(0.9f, dist(a, body) - 0.05f)) cost += 1.5f;
      if (segmentDistance(body, b, at) < 1.6f) cost += 2.0f;
    }
    const Vector2 on = norm(Vector2{at.x - b.x, at.y - b.y});
    if (segmentDistance(v, at, along(at, on, 2.2f)) < 1.8f) cost += 2.5f;
    if (cost < best) best = cost, k.spot = at;
  }
  if (best > 1e8f) k.spot = clampToRect(a, kHalfLength - 2.5f, kHalfWidth - 2.0f);
  k.way = norm(Vector2{b.x - k.spot.x, b.y - k.spot.y});
  if (len(k.way) < 0.5f) k.way = Vector2{0.0f, 1.0f};
  k.side = perp(k.way);
  // (a violent one, late, or a hot head: he gives it back)
  uint32_t h = 2166136261u ^ static_cast<uint32_t>(cfg_.seed);
  for (char ch : players[c.actor].info.id) h = (h ^ static_cast<uint8_t>(ch)) * 16777619u;
  k.returns = players[c.actor].sk.aggression + 0.25f * static_cast<float>((h >> 3) & 3u) > 0.85f;
  // the one he brought down stays on the grass meanwhile
  if (fell) down.actDur = std::max(down.actDur, kDownFor);
  loseTime(10.0f, true);
  clashStage(ClashStage::Comes, kArriveMost);
}

// The card held back until now: recorded, and he is out of the match.
void Match::giveHeldCard() {
  Ceremony& c = ceremony_;
  if (c.kind != CeremonyKind::Card || !c.clash.pending) return;
  c.clash.pending = false;
  const int who = c.actor;
  if (!players[who].active) return;
  giveCard(who, c.cardKind);
  sendOff(who, 60.0f);  // (he stands there while it is shown to him: updateCeremony lets him go)
}

void Match::clashCommands() {
  const Ceremony& c = ceremony_;
  const Clash& k = c.clash;
  if (k.rival < 0) return;
  const MatchPlayer &a = players[c.actor], &b = players[k.rival];
  const Vector2 pa = a.body.pos, pb = b.body.pos;
  const Vector2 mid{0.5f * (pa.x + pb.x), 0.5f * (pa.y + pb.y)};
  const float t = c.time - k.at;
  // somebody on his way: round whoever is in it (`to`: who he goes to)
  auto round = [&](int i, Vector2 v, int to) {
    return traffic::round(*this, i, players[i].body.pos, v, players[i].bend, to, kDt);
  };
  // (one lying there is nobody to run over)
  const Body* down = k.victim >= 0 && !onFeet(players[k.victim].body) ? &players[k.victim].body : nullptr;
  // to a place of his own by the two of them, turned to them, and not
  // between them on his way there
  auto place = [&](int i, Vector2 at, float pace, Vector2 face) {
    const MatchPlayer& p = players[i];
    if (down && dist(at, down->pos) < 1.5f) at = along(down->pos, norm(Vector2{at.x - down->pos.x, at.y - down->pos.y}), 1.5f);
    const float far = dist(p.body.pos, at);
    Vector2 centre = mid;
    float room = 1.9f;
    if (const float d = down ? dist(mid, down->pos) : 9.0f; d < 3.3f && d > 0.3f) {
      // (no way through between them and him: round the lot)
      const float R = 0.5f * (d + room + 1.4f);
      centre = along(mid, norm(Vector2{down->pos.x - mid.x, down->pos.y - mid.y}), R - room);
      room = R;
    }
    Vector2 by = traffic::past(p.body.pos, at, centre, room);
    if (down) by = traffic::past(p.body.pos, by, down->pos, 1.2f);
    // (no harder on his legs than he has to: others are arriving there too)
    Vector2 v = upTo(p, at, 0.0f, std::min(pace, 1.3f + 0.75f * far));
    if (by.x != at.x || by.y != at.y) {
      const Vector2 u = norm(Vector2{by.x - p.body.pos.x, by.y - p.body.pos.y});
      const float s = len(v);
      v = Vector2{u.x * s, u.y * s};
    }
    PlayerCommand cmd = moving(p, round(i, v, -1), face);
    if (far > 2.5f) cmd.face = at, cmd.lookOnly = true;
    if (far < 0.12f) cmd.move = Vector2{0.0f, 0.0f};
    commands[i] = cmd;
  };
  const float run = 0.92f * b.maxSpeed();
  for (const int i : {k.victim, restart.taker})
    if (watchesClash(i) && players[i].active) commands[i] = moving(players[i], Vector2{0.0f, 0.0f}, mid);
  switch (k.stage) {
    case ClashStage::Comes: {
      // the offender, up from the grass, to where he meets him, his eyes on him
      const bool near = dist(pa, pb) < 2.4f;
      if (onFeet(a.body)) {
        const Vector2 v = near && clearOfVictim(*this) ? Vector2{0.0f, 0.0f} : upTo(a, k.spot, 0.0f, 1.7f);
        commands[c.actor] = moving(a, v, atHim(a.body, b.body));
      } else {
        commands[c.actor] = PlayerCommand{};
      }
      // the rival at a run, up to him (waiting for him to be on his feet)
      const float room = onFeet(a.body) && clearOfVictim(*this) ? clash::gap(a.body, b.body, clash::kFaceGap) : 1.15f;
      Vector2 v = upTo(b, pa, room, run);
      if (down && dist(pa, pb) > 1.6f) {
        const Vector2 by = traffic::past(pb, pa, down->pos, 1.3f), u = norm(Vector2{by.x - pb.x, by.y - pb.y});
        const float s = len(v);
        v = Vector2{u.x * s, u.y * s};
      }
      commands[k.rival] = moving(b, dist(pa, pb) > 2.5f ? round(k.rival, v, c.actor) : v, atHim(b.body, a.body));
      if (dist(pa, pb) > 4.0f) commands[k.rival].lookOnly = true;
      break;
    }
    case ClashStage::FaceOff: {
      // the rival right up to him, the offender stands his ground
      const float g = clash::gap(a.body, b.body, clash::kFaceGap);
      commands[c.actor] = moving(a, upTo(a, pb, g, 0.25f), atHim(a.body, b.body));
      commands[k.rival] = moving(b, upTo(b, pa, g, 1.0f), atHim(b.body, a.body));
      break;
    }
    case ClashStage::Shove: {
      const int by = k.offenderShoves ? c.actor : k.rival, on = k.offenderShoves ? k.rival : c.actor;
      const Body &from = players[by].body, &to = players[on].body;
      const Vector2 at = norm(Vector2{to.pos.x - from.pos.x, to.pos.y - from.pos.y});
      // into it with a step; the other is sent back a couple of them
      const float in = t < clash::kShoveOut ? 0.55f : 0.0f;
      commands[by] = moving(players[by], Vector2{at.x * in, at.y * in}, atHim(from, to));
      const float back = t > clash::kShoveHit && t < clash::kShoveHit + kStagger ? 1.55f : 0.0f;
      commands[on] = moving(players[on], Vector2{at.x * back, at.y * back}, atHim(to, from));
      break;
    }
    case ClashStage::Back: {
      const int by = k.offenderShoves ? k.rival : c.actor, on = k.offenderShoves ? c.actor : k.rival;
      // (right up to him if it is to shove him back)
      const float g = clash::gap(a.body, b.body, k.returns && !k.shoved ? clash::kFaceGap : clash::kGripGap);
      const MatchPlayer &p = players[by], &o = players[on];
      commands[by] = moving(p, upTo(p, o.body.pos, g, 2.6f), atHim(p.body, o.body));
      commands[on] = moving(o, upTo(o, p.body.pos, g, 0.3f), atHim(o.body, p.body));
      break;
    }
    case ClashStage::Grab: {
      // pulling and pushing, the two of them as one: along the way between
      // them and, slowly, round each other
      const float g = clash::gap(a.body, b.body, clash::kGripGap);
      const float drag = 0.45f * clash::tug(t) * clampf(t / 0.4f, 0.0f, 1.0f);
      const Vector2 turn = perp(k.way);
      auto grip = [&](int i, const MatchPlayer& p, const MatchPlayer& o, float sign) {
        const Vector2 keep = upTo(p, o.body.pos, g, 0.8f);
        const Vector2 v{keep.x + k.way.x * drag + turn.x * 0.16f * sign, keep.y + k.way.y * drag + turn.y * 0.16f * sign};
        commands[i] = moving(p, v, atHim(p.body, o.body));
      };
      grip(c.actor, a, b, -1.0f);
      grip(k.rival, b, a, 1.0f);
      break;
    }
    case ClashStage::Parted: {
      const float pace = 1.35f * clampf(t / 0.35f, 0.0f, 1.0f);
      commands[c.actor] = moving(a, upTo(a, along(k.spot, k.way, -kApart), 0.0f, pace), pb);
      commands[k.rival] = moving(b, upTo(b, along(k.spot, k.way, kApart), 0.0f, pace), pa);
      break;
    }
    case ClashStage::Over: {
      // the offender faces the referee (ceremonyCommands); the rival is
      // walked away from there
      const float gone = c.time - c.walkFrom;
      if (gone > kWalkedAway) return;
      const Vector2 off = round(k.rival, upTo(b, along(k.spot, k.way, kApart + 2.6f), 0.0f, 1.1f), k.holds[1]);
      commands[k.rival] = moving(b, off, gone < kHeldOn ? pa : along(pb, k.way, 5.0f));
      if (k.holds[1] >= 0 && players[k.holds[1]].active) {
        // (pushing him back; then beside him)
        const MatchPlayer& h = players[k.holds[1]];
        const bool holds = holding(h.body) && gone < kHeldOn;
        const Vector2 u = holds ? inFrontOf(Vector2{-k.way.x, -k.way.y}, k.side, 9.0f) : k.side;
        const float g = holds ? atArmsLength(h.body, b.body) : 0.95f;
        commands[k.holds[1]] = moving(h, withHim(h, along(pb, u, g), 2.0f, b.body), holds ? pb : along(pb, k.way, 5.0f));
      }
      for (int q = 0; q < 2; ++q)
        if (k.others[q] >= 0 && players[k.others[q]].active) {
          const Vector2 to = along(along(k.spot, k.side, 7.0f), k.way, q == 0 ? -4.0f : 4.0f);
          place(k.others[q], to, 1.5f, gone < 1.2f ? k.spot : to);
        }
      return;
    }
    default: return;
  }
  // their teammates: over to them, waiting by them on their side of the pair;
  // as they are taken apart each gets in front of his own man
  const bool parted = k.stage == ClashStage::Parted;
  for (int q = 0; q < 2; ++q) {
    const float s = q == 0 ? -1.0f : 1.0f;  // (the offender's side of the pair, the rival's)
    const Vector2 man = q == 0 ? pa : pb;
    if (k.holds[q] >= 0 && players[k.holds[q]].active) {
      const MatchPlayer& h = players[k.holds[q]];
      if (parted) {
        const Vector2 u = inFrontOf(Vector2{-k.way.x * s, -k.way.y * s}, k.side, dist(pa, pb));
        const Body& his = players[q == 0 ? c.actor : k.rival].body;
        commands[k.holds[q]] = moving(h, withHim(h, along(man, u, atArmsLength(h.body, his)), 3.0f, his), man);
      } else if (c.time > kFollows) {
        place(k.holds[q], clashPlace(k.holds[q], mid), 0.75f * h.maxSpeed(), mid);
      }
    }
    if (k.others[q] >= 0 && players[k.others[q]].active && c.time > 2.0f * kFollows)
      place(k.others[q], clashPlace(k.others[q], mid), MatchPlayer::kJog * players[k.others[q]].maxSpeed(), mid);
  }
}

// Its stages, once everybody has moved. Returns whether the card still waits.
bool Match::updateClash() {
  Ceremony& c = ceremony_;
  Clash& k = c.clash;
  if (k.rival < 0 || k.stage == ClashStage::None || k.stage == ClashStage::Over) return false;
  Official& ref = officials[0];
  MatchPlayer &a = players[c.actor], &b = players[k.rival];
  const Vector2 pa = a.body.pos, pb = b.body.pos;
  const Vector2 mid{0.5f * (pa.x + pb.x), 0.5f * (pa.y + pb.y)};
  const float t = c.time - k.at, before = c.prev - k.at, apart = dist(pa, pb);
  const Vector2 toB{pb.x - pa.x, pb.y - pa.y}, toA{pa.x - pb.x, pa.y - pb.y};
  const bool ready = onFeet(a.body) && onFeet(b.body);
  if (k.stage != ClashStage::Parted && apart > 0.2f) k.way = norm(toB);
  // the referee, whistling, up to them on his side (until he gets in between)
  const Vector2 toRef{ref.body.pos.x - mid.x, ref.body.pos.y - mid.y};
  if (k.stage == ClashStage::Comes) {
    // (which side he comes from decides where their teammates stand)
    const Vector2 u = perp(k.way);
    k.side = dot(u, toRef) > 0.0f ? Vector2{-u.x, -u.y} : u;
    const Vector2 from = len(toRef) > 0.5f ? norm(toRef) : Vector2{-k.side.x, -k.side.y};
    c.refSpot = along(mid, from, kRefWaits + 0.4f);
  } else {
    const Vector2 u = perp(k.way);
    k.side = dot(u, k.side) < 0.0f ? Vector2{-u.x, -u.y} : u;
    c.refSpot = clashPlace(-1, mid);
  }
  c.refLook = k.stage == ClashStage::Parted ? along(k.spot, k.side, 3.0f) : mid;
  auto whistle = [&] { emit(EventType::Whistle, -1, -1, 0.0f, -1, static_cast<int>(RestartKind::FreeKick)); };
  auto act = [&](int i, Gesture g, float dur, Vector2 dir, int mate, float how) {
    if (i < 0 || !players[i].active) return;
    gesture(i, g, dur, dir);
    players[i].body.mate = mate;
    players[i].body.actSpeed = how;
  };
  // nose to nose: the one who came with a finger in the other's chest, the
  // offender with his arms out: "what?"
  auto faceOff = [&](float dur) {
    act(c.actor, Gesture::FaceOff, dur, toB, k.rival, 0.0f);
    act(k.rival, Gesture::FaceOff, dur, toA, c.actor, 1.0f);
  };
  auto shove = [&](bool byOffender) {
    k.offenderShoves = byOffender;
    const int by = byOffender ? c.actor : k.rival, on = byOffender ? k.rival : c.actor;
    act(by, Gesture::Shove, clash::kShove, byOffender ? toB : toA, on, 0.0f);
    clashStage(ClashStage::Shove, clash::kShove);
  };
  // hands off him within `s` seconds
  auto letGo = [&](int i, float s) {
    if (i < 0 || !holding(players[i].body)) return;
    Body& h = players[i].body;
    h.actDur = std::min(h.actDur, h.actTime + std::max(s, kLetsGo));
  };
  auto end = [&] {  // he is shown the card
    letGo(k.holds[0], kLetsGo);
    letGo(k.holds[1], kHeldOn);
    clashStage(ClashStage::Over, 0.0f);
    c.walkFrom = c.time;
    c.confrontation = k.holds[0] >= 0;
    c.other = k.holds[0];
  };
  switch (k.stage) {
    case ClashStage::Comes: {
      // up on his feet, arms out at him: what for?
      if (!k.protests && a.body.act == Act::None && apart > 3.2f && t > 0.25f) {
        k.protests = true;
        act(c.actor, Gesture::Protest, 1.5f, toB, -1, 0.0f);
      }
      if (ready && clearOfVictim(*this) && apart < clash::gap(a.body, b.body, clash::kFaceGap) + 0.10f && len(b.body.vel) < 1.6f) {
        faceOff(kFaceFor);
        clashStage(ClashStage::FaceOff, kFaceFor);
      } else if (t > k.until) {
        end();  // (he never got there)
      }
      break;
    }
    case ClashStage::FaceOff:
      if (crossed(before, t, 0.35f)) whistle();
      if (t >= k.until - 0.1f) shove(false);
      break;
    case ClashStage::Shove: {
      const int by = k.offenderShoves ? c.actor : k.rival, on = k.offenderShoves ? k.rival : c.actor;
      if (crossed(before, t, clash::kShoveHit)) {
        // both palms on his chest: back he goes, on his feet
        Body& s = players[on].body;
        if (s.act == Act::React) s.act = Act::None, s.actTime = 0.0f, s.mate = -1;
        knock(on, by, 0.8f, 1.7f, 0.0f);
        takeContact(on, 4.0f);
      }
      if (t >= k.until) clashStage(ClashStage::Back, kBackMost);
      break;
    }
    case ClashStage::Back: {
      const int by = k.offenderShoves ? k.rival : c.actor;
      const bool again = k.returns && !k.shoved;
      if (ready && apart < clash::gap(a.body, b.body, again ? clash::kFaceGap : clash::kGripGap) + 0.12f && len(players[by].body.vel) < 1.8f) {
        if (again) {
          k.shoved = true;
          shove(!k.offenderShoves);
        } else {
          act(c.actor, Gesture::Grab, kGrabMost + 0.6f, toB, k.rival, 0.0f);
          act(k.rival, Gesture::Grab, kGrabMost + 0.6f, toA, c.actor, 1.0f);
          clashStage(ClashStage::Grab, kGrabMost);
        }
      } else if (t > k.until) {
        k.spot = mid;
        clashStage(ClashStage::Parted, kPartFor);  // (kept from him already)
      }
      break;
    }
    case ClashStage::Grab:
      if (crossed(before, t, 0.5f)) whistle();
      if ((t >= kGrabFor && dist(ref.body.pos, mid) < kRefWaits + 0.7f) || t >= k.until) {
        k.spot = mid;
        clashStage(ClashStage::Parted, kPartFor);
        act(c.actor, Gesture::FaceOff, kPartFor + 0.5f, toB, -1, 0.0f);
        act(k.rival, Gesture::FaceOff, kPartFor + 2.4f, toA, -1, 0.0f);
        ref.body.act = Act::React;
        ref.body.actParam = gestureParam(Gesture::Part);
        ref.body.actTime = 0.0f;
        ref.body.actDur = kPartFor + 0.6f;
        ref.body.actDir = k.side;
        ref.body.actSpeed = 0.0f;
      }
      break;
    case ClashStage::Parted:
      if (crossed(before, t, 0.2f)) whistle();
      for (int q = 0; q < 2; ++q) {
        // in front of his own man, both hands on his chest
        const int h = k.holds[q], man = q == 0 ? c.actor : k.rival;
        if (h < 0 || !players[h].active || players[h].body.act == Act::React) continue;
        const Body &hb = players[h].body, &mb = players[man].body;
        if (!onFeet(hb) || dist(hb.pos, mb.pos) > clash::gap(hb, mb, clash::kHoldGap) + 0.22f) continue;
        // (the offender not for the last moment: he turns to the referee then)
        if (q == 0 && t > kPartFor - kHoldLeast) continue;
        act(h, Gesture::HoldBack, 9.0f, Vector2{mb.pos.x - hb.pos.x, mb.pos.y - hb.pos.y}, man, 0.0f);
      }
      if (crossed(before, t, kPartFor - kLetsGo)) letGo(k.holds[0], kLetsGo);
      if ((t >= k.until && apart > 1.5f * kApart) || t > k.until + 1.4f) end();
      break;
    default: break;
  }
  if (k.stage == ClashStage::Parted) {
    // in between them, square to the two
    c.refSpot = apart > 1.5f ? along(k.spot, k.side, -0.15f) : along(k.spot, k.side, -1.1f);
    c.refLook = along(k.spot, k.side, 3.0f);
  }
  return k.stage != ClashStage::Over;
}

}  // namespace rsf::match
