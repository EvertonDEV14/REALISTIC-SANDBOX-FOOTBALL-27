#include "match/MatchPlayer.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace rsf::match {

Skills skillsFrom(const Player& p) {
  const Attributes& a = p.attributes;
  auto f = [&](Attr x) { return attr01(a.get(x)); };
  Skills s{};
  s.acceleration = f(Attr::Acceleration);
  s.pace = f(Attr::SprintSpeed);
  s.agility = f(Attr::Agility);
  s.reactions = f(Attr::Reactions);
  s.balance = 0.5f * (f(Attr::Agility) + f(Attr::Strength));
  s.control = f(Attr::BallControl);
  s.dribbling = f(Attr::Dribbling);
  s.composure = f(Attr::Composure);
  s.vision = f(Attr::Vision);
  s.shortPass = f(Attr::ShortPassing);
  s.longPass = f(Attr::LongPassing);
  s.crossing = f(Attr::Crossing);
  s.finishing = f(Attr::Finishing);
  s.shotPower = f(Attr::ShotPower);
  s.longShots = f(Attr::LongShots);
  s.heading = f(Attr::Heading);
  s.jumping = f(Attr::Jumping);
  s.strength = f(Attr::Strength);
  s.stamina = f(Attr::Stamina);
  s.aggression = f(Attr::Aggression);
  s.tackling = f(Attr::Tackling);
  s.marking = f(Attr::Marking);
  s.interceptions = f(Attr::Interceptions);
  s.positioning = f(Attr::Positioning);
  s.gkDiving = f(Attr::GkDiving);
  s.gkHandling = f(Attr::GkHandling);
  s.gkKicking = f(Attr::GkKicking);
  s.gkReflexes = f(Attr::GkReflexes);
  s.gkPositioning = f(Attr::GkPositioning);
  return s;
}

void setPhysique(Body& b, const Player& p, const Skills& sk) {
  b.height = p.heightCm > 0 ? static_cast<float>(p.heightCm) / 100.0f : 1.80f;
  // build: 0.88 slim .. 1.14 strong (the 3D look)
  float build = std::clamp(p.appearance().build, 0.85f, 1.18f);
  float bmi = 22.6f + 9.0f * (build - 1.0f) + 1.6f * (sk.strength - 0.5f);
  b.mass = std::clamp(bmi * b.height * b.height, 52.0f, 110.0f);
  b.firm = std::clamp(0.55f * sk.strength + 0.45f * sk.balance, 0.0f, 1.0f);
}

namespace {
// What a match takes from an outfield player with average stamina: about a
// third of what he had, whatever its length. Standing costs a little, running
// more and more with the speed.
constexpr float kReserveDrain = 0.00092f;  // per second at an effort of 1
constexpr float kReserveLow = 0.3f;
constexpr float kHalfTimeRest = 0.10f;
// Above this share of his top speed the breath goes; below it comes back,
// the more the slower he goes.
constexpr float kBreathless = 0.70f;
constexpr float kBreathDrain = 0.075f;     // per second at the top speed
constexpr float kBreathBack = 0.036f;      // per second standing
constexpr float kBreathLow = 0.12f;
// What an outfield player usually has of it while the ball is in play: his
// ratings stand for how he runs with that.
constexpr float kUsualBreath = 0.8f;
}  // namespace

void MatchPlayer::setFresh(float level) {
  energy = reserve = clampf(level, kReserveLow, 1.0f);
  still = 0.0f;
  resting = false;
  body.tired = 0.0f;
}

void MatchPlayer::breathe(float speed, float dt, float share) {
  const float u = clampf(speed / std::max(1.0f, topSpeed), 0.0f, 1.1f);
  // (a keeper hardly runs)
  const float effort = (0.45f + 2.2f * u * u) * (keeper ? 0.4f : 1.0f);
  reserve = std::max(kReserveLow, reserve - dt * share * kReserveDrain * (1.55f - sk.stamina) * effort);
  if (u > kBreathless) energy -= dt * kBreathDrain * (1.45f - 0.8f * sk.stamina) * (u - kBreathless) / (1.0f - kBreathless);
  else energy += dt * kBreathBack * (0.6f + 0.6f * sk.stamina) * (1.0f - u / kBreathless);
  energy = clampf(energy, kBreathLow, reserve);
  still = speed < 0.3f ? still + dt : std::min(still, 0.0f);
  // (it shows from below three quarters on, all of it near the end of it)
  const float shown = clampf((0.76f - energy) / 0.42f, 0.0f, 1.0f);
  body.tired += clampf(shown - body.tired, -0.5f * dt, 0.5f * dt);
}

void MatchPlayer::halfTime() {
  reserve = std::min(1.0f, reserve + kHalfTimeRest);
  energy = reserve;
}

float MatchPlayer::freshness() const { return clampf(energy, 0.0f, 1.0f) - (keeper ? 1.0f : kUsualBreath); }

float MatchPlayer::maxSpeed() const {
  // (a sprint too many costs some 10% of it, a fresh start gives a little more)
  return topSpeed * (1.0f + 0.18f * freshness());
}

namespace {
// What tired legs still give (acceleration, braking, turning).
float legs(const MatchPlayer& p) { return 1.0f + 0.14f * p.freshness(); }
// The body his legs have to stop and turn: a heavier one carries on further
// (75 kg: 1; the legs of a heavy player are stronger too, so by much less
// than the mass itself).
float inertia(float mass) { return std::pow(75.0f / std::max(40.0f, mass), 0.35f); }
}  // namespace

float MatchPlayer::accel() const { return (4.6f + 3.4f * sk.acceleration) * legs(*this); }

float MatchPlayer::braking(float grip) const {
  return (5.6f + 2.8f * sk.agility) * inertia(body.mass) * legs(*this) * grip;
}

motion::Limits MatchPlayer::limits(float speed, float grip) const {
  motion::Limits l;
  // the drive falls with the square of the speed, a fifth of it left at the top
  const float u = std::min(1.0f, speed / std::max(1.0f, maxSpeed()));
  l.drive = 1.2f * accel() * (1.0f - 0.8f * u * u);
  l.brake = braking(grip);
  // quick feet when slow; at speed each step holds him for an instant only
  l.turn = (4.4f + 2.6f * sk.agility) * (1.25f - 0.45f * clampf(speed / 8.0f, 0.0f, 1.0f)) * inertia(body.mass) *
           legs(*this) * grip;
  // knocked off his stride: the legs are busy keeping him up
  const float shaken = stagger::now(body);
  l.drive *= 1.0f - 0.75f * shaken;
  l.brake *= 1.0f - 0.45f * shaken;
  l.turn *= 1.0f - 0.65f * shaken;
  return l;
}

float MatchPlayer::stopDistance(float speed, float grip) const {
  return 0.5f * speed * speed / std::max(1.0f, braking(grip));
}

float MatchPlayer::arriveSpeed(float distance, float share) const {
  return std::sqrt(2.0f * share * braking() * std::max(0.0f, distance));
}

namespace motion {

Vector2 change(Vector2 vel, Vector2 want, const Limits& l, float dt) {
  Vector2 dv{want.x - vel.x, want.y - vel.y};
  const float need = len(dv);
  if (need < 1e-5f) return dv;
  // along the way he goes (standing, any way he wants to go) and across it
  const float v = len(vel);
  const Vector2 way = v > 0.3f ? Vector2{vel.x / v, vel.y / v} : Vector2{dv.x / need, dv.y / need};
  const float along = dot(dv, way), across = std::sqrt(std::max(0.0f, need * need - along * along));
  const float t = std::hypot(along / std::max(0.5f, along >= 0.0f ? l.drive : l.brake), across / std::max(0.5f, l.turn));
  return t <= dt ? dv : Vector2{dv.x * dt / t, dv.y * dt / t};
}

float turning(float rate, float off, float most, float dt) {
  const float up = kTurnUp * most * dt, down = kTurnDown * most * dt;
  // the fastest he may go and still stop there (never past it in this step)
  const float left = std::fabs(off);
  const float want = std::copysign(std::min({most, left / dt, std::sqrt(2.0f * 0.8f * kTurnDown * most * left)}), off);
  const bool faster = want * rate >= 0.0f && std::fabs(want) > std::fabs(rate);
  if (faster) return rate + clampf(want - rate, -up, up);
  // (turning the other way: he stops first)
  if (want * rate < 0.0f && std::fabs(rate) > down) return rate - std::copysign(down, rate);
  return rate + clampf(want - rate, -down, down);
}

}  // namespace motion

namespace dive {

float topSpeed(const Skills& sk) { return 3.0f + 1.6f * sk.gkDiving + 0.4f * sk.agility; }

float handReach(const Skills& sk) { return 0.22f + 0.12f * sk.gkDiving; }

float bodyTravel(float speed, float t) {
  if (t <= 0.0f) return 0.0f;
  if (t <= kPushOff) return 0.5f * speed * t * t / kPushOff;
  float x = 0.5f * speed * kPushOff;
  float tf = std::min(t - kPushOff, kFlight);
  x += speed * (1.0f - std::exp(-1.2f * tf)) / 1.2f;
  float tl = t - kPushOff - kFlight;
  if (tl > 0.0f) x += speed * std::exp(-1.2f * kFlight) * (1.0f - std::exp(-6.0f * tl)) / 6.0f;
  return x;
}

float cover(float speed, float t, float reach) {
  return bodyTravel(speed, t) + kArm * clampf(t / kArmTime, 0.0f, 1.0f) + reach;
}

Vector3 hands(const Body& b) {
  float ext = kArm * clampf(b.actTime / kArmTime, 0.0f, 1.0f);
  return Vector3{b.pos.x + b.actDir.x * ext, 0.25f + b.actParam * 1.9f, b.pos.y + b.actDir.y * ext};
}

}  // namespace dive

float maxFacingOffset(float speed, bool shuffle) {
  // {speed m/s, largest angle rad}: walking anything (backwards included),
  // jogging backwards only slowly, sideways up to a quick shuffle, running
  // almost straight on (the head turns to watch): sideways it never goes
  // much faster than about 2.5 m/s. The shuffle of a keeper, a jockeying
  // defender or an assistant on his line stays square a little faster (up to
  // about 2.8 m/s sideways; faster than that they turn and run).
  static const float k[][2] = {{1.4f, PI}, {1.8f, 2.3f}, {2.3f, 1.5f}, {3.0f, 0.9f},
                               {4.0f, 0.55f}, {5.5f, 0.35f}, {7.5f, 0.25f}, {9.0f, 0.2f}};
  float v = shuffle ? speed / 1.15f : speed;
  if (v <= k[0][0]) return k[0][1];
  for (size_t i = 1; i < std::size(k); ++i)
    if (v <= k[i][0]) return k[i - 1][1] + (k[i][1] - k[i - 1][1]) * (v - k[i - 1][0]) / (k[i][0] - k[i - 1][0]);
  return k[std::size(k) - 1][1];
}

float headingFor(float facing, Vector2 vel, float lookYaw, bool shuffle) {
  float v = len(vel);
  if (v < 0.3f) return lookYaw;
  float way = angleOf(vel);
  float rel = wrapAngle(lookYaw - way);
  float lim = maxFacingOffset(v, shuffle);
  if (std::fabs(rel) <= lim) return lookYaw;
  float side = rel >= 0.0f ? 1.0f : -1.0f;
  // looking (nearly) straight back: stay turned to the side the body is on
  if (std::fabs(rel) > PI - 0.4f) {
    float cur = wrapAngle(facing - way);
    if (std::fabs(cur) > 0.05f) side = cur >= 0.0f ? 1.0f : -1.0f;
  }
  return wrapAngle(way + side * lim);
}

Vector2 facingWay(Vector2 vel, Vector2 desired) {
  float v = len(vel), d = len(desired);
  if (d <= v || d < 0.01f) return vel;
  float ang = v > 0.05f ? std::fabs(wrapAngle(angleOf(desired) - angleOf(vel))) : 0.0f;
  float fast = std::clamp((v - 1.5f) / 2.0f, 0.0f, 1.0f);
  float t = std::clamp((ang - 0.35f) / 0.7f, 0.0f, 1.0f);
  float w = 0.8f * (1.0f - fast * t * t * (3.0f - 2.0f * t));
  return Vector2{w * desired.x + (1.0f - w) * vel.x, w * desired.y + (1.0f - w) * vel.y};
}

namespace fall {

bool knockedDown(const Body& b) { return b.act == Act::Fall && b.hitAge <= b.actTime + 0.05f; }

float speedAt(float speed, float t) {
  if (t < kAirTime) return kAirKeep * speed;
  return std::max(0.0f, kLandKeep * speed - kSlide * (t - kAirTime));
}

float distance(float speed, float t) {
  t = std::max(0.0f, t);
  float d = kAirKeep * speed * std::min(t, kAirTime);
  if (t > kAirTime) {
    const float u = kLandKeep * speed;
    const float tau = std::min(t - kAirTime, u / kSlide);
    d += u * tau - 0.5f * kSlide * tau * tau;
  }
  return d;
}

float restTime(float speed) { return kAirTime + kLandKeep * std::max(0.0f, speed) / kSlide; }

void start(Body& b, float duration, bool moved) {
  if (!moved) b.vel = Vector2{b.vel.x + b.hitPush.x, b.vel.y + b.hitPush.y};
  b.fallVel = b.vel;
  b.act = Act::Fall;
  b.actTime = 0.0f;
  b.actDur = std::max({duration, kDownAtLeast, restTime(std::hypot(b.vel.x, b.vel.y)) + kArrange});
}

}  // namespace fall

namespace stagger {

namespace {
// How low the contact came: 1 at the feet .. 0 at the hips and above.
float lowness(const Body& b) { return clampf((0.45f - b.hitHeight) / 0.35f, 0.0f, 1.0f); }
}  // namespace

float load(const Body& b) {
  const float braced = clampf((b.hitHeight - 0.45f) / 0.2f, 0.0f, 1.0f);
  return (1.0f - 0.38f * braced) * len(b.hitPush) + 0.35f * lowness(b) * len(b.vel);
}

float footing(const Skills& sk, float energy) {
  return 1.7f + 1.1f * sk.balance + 0.3f * sk.strength - 0.5f * (1.0f - clampf(energy, 0.0f, 1.0f));
}

void start(Body& b, float share, bool moved) {
  b.stumble = clampf(share, 0.0f, 1.0f);
  if (moved) return;
  const float held = 1.0f - 0.3f * lowness(b) * b.stumble;
  b.vel = Vector2{b.vel.x * held + b.hitPush.x, b.vel.y * held + b.hitPush.y};
}

float now(const Body& b) {
  if (b.stumble <= 0.0f) return 0.0f;
  const float length = kTime * (0.35f + 0.65f * b.stumble);
  if (b.hitAge >= length) return 0.0f;
  // most of it for the first steps, then back quickly
  const float u = b.hitAge / length;
  return b.stumble * (1.0f - u * u * (3.0f - 2.0f * u));
}

}  // namespace stagger

namespace slide {

float restDistance(float speed, float t) {
  // As Match moves the body: each step the speed is scaled down first, then
  // the body goes on by it; the steps left sliding, then the ones getting up.
  auto steps = [](float s) { return s > 1e-4f ? static_cast<int>(std::ceil(s / kDt - 1e-3f)) : 0; };
  int n1 = steps(kDuration - t);
  int n2 = steps(std::min(kGetUp, kDuration + kGetUp - t));
  auto run = [](float q, int n) { return q * (1.0f - std::pow(q, static_cast<float>(n))) / (1.0f - q); };
  float q1 = 1.0f - kDrag * kDt, q2 = 1.0f - kLockedDrag * kDt;
  return speed * kDt * (run(q1, n1) + std::pow(q1, static_cast<float>(n1)) * run(q2, n2));
}

Vector2 restPlace(const Body& b) {
  // (throwing himself into it: by the speed and the way he will have)
  const bool pushes = b.act == Act::Slide && b.actTime < kPushOff && b.actSpeed > 0.0f;
  const float speed = pushes ? b.actSpeed : len(b.vel);
  const Vector2 way = pushes ? b.actDir : speed > 1e-3f ? Vector2{b.vel.x / speed, b.vel.y / speed} : Vector2{0.0f, 0.0f};
  const float d = restDistance(speed, b.act == Act::Slide ? b.actTime : kDuration + b.actTime);
  return Vector2{b.pos.x + way.x * d, b.pos.y + way.y * d};
}

}  // namespace slide

}  // namespace rsf::match
