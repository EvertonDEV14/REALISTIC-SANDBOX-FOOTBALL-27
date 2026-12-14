#include "match/MatchPlayer.hpp"

#include <algorithm>
#include <cmath>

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

float MatchPlayer::maxSpeed() const {
  // Tired players lose up to ~18% of their top speed.
  return topSpeed * (0.82f + 0.18f * clampf(energy, 0.0f, 1.0f));
}

float MatchPlayer::accel() const { return 4.6f + 3.4f * sk.acceleration; }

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

}  // namespace slide

}  // namespace rsf::match
