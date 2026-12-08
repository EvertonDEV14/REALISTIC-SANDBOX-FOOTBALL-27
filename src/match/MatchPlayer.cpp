#include "match/MatchPlayer.hpp"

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

}  // namespace rsf::match
