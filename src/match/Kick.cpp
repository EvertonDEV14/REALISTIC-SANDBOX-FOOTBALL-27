#include "match/Kick.hpp"

#include <vector>

namespace rsf::match {

const char* kickTypeName(KickType t) {
  switch (t) {
    case KickType::Pass: return "pass";
    case KickType::Through: return "through";
    case KickType::Lofted: return "lofted";
    case KickType::Cross: return "cross";
    case KickType::Shot: return "shot";
    case KickType::Finesse: return "finesse";
    case KickType::LowShot: return "low-shot";
    case KickType::Lob: return "lob";
    case KickType::Clear: return "clear";
    case KickType::Header: return "header";
    case KickType::ThrowShort: return "throw-short";
    case KickType::ThrowLong: return "throw-long";
    case KickType::GoalKick: return "goal-kick";
    case KickType::Penalty: return "penalty";
  }
  return "?";
}

const char* penaltyStyleLabel(PenaltyStyle s) {
  switch (s) {
    case PenaltyStyle::Normal: return "NORMAL";
    case PenaltyStyle::Stutter: return "PARADINHA";
    case PenaltyStyle::Quick: return "RÁPIDA";
  }
  return "NORMAL";
}

// Magnus acceleration is k * (spin x vel). For a ball travelling along d
// (ground direction (dx, dz)), spin (-dz, 0, dx) * w gives +Y (lift), and a
// positive spin.y pushes it towards (vz, -vx).
Vector3 backspinFor(float yaw, float rate) {
  Vector2 d = fromAngle(yaw);
  return Vector3{-d.y * rate, 0.0f, d.x * rate};
}

Vector3 topspinFor(float yaw, float rate) { return Vector3Scale(backspinFor(yaw, rate), -1.0f); }

float sideSpinTowards(float yaw, Vector2 side, float rate) {
  Vector2 d = fromAngle(yaw);
  Vector2 positiveBend{d.y, -d.x};
  return dot(positiveBend, side) >= 0.0f ? rate : -rate;
}

float groundPassSpeed(const BallEnvironment& env, float distance, float endSpeed) {
  // Rolling: dv/dx = -(a + c v^2) / v  =>  v0^2 = ((a + c ve^2) e^{2cx} - a) / c
  float a = env.rollingDecel, c = env.rollingDrag();
  float x = std::max(0.0f, distance);
  float v2 = ((a + c * endSpeed * endSpeed) * std::exp(2.0f * c * x) - a) / c;
  return std::sqrt(std::max(0.0f, v2));
}

float groundRollTime(const BallEnvironment& env, float distance, float launch) {
  // dv/dt = -(a + c v^2): atan(k v) = atan(k v0) - sqrt(a c) t, with k = sqrt(c / a)
  float a = env.rollingDecel, c = env.rollingDrag();
  if (distance <= 0.0f) return 0.0f;
  if (launch <= 0.0f || a <= 0.0f || c <= 0.0f) return -1.0f;
  float v2 = ((a + c * launch * launch) * std::exp(-2.0f * c * distance) - a) / c;
  if (v2 <= 0.0f) return -1.0f;
  float k = std::sqrt(c / a);
  return (std::atan(k * launch) - std::atan(k * std::sqrt(v2))) / std::sqrt(a * c);
}

float maxStrikeSpeed(const Skills& sk) { return 22.0f + 8.0f * sk.shotPower + 2.0f * sk.strength; }

float groundPassArrival(KickType type, float distance, float power, float pressure, const Skills& sk) {
  float d = clampf(distance, 0.0f, 50.0f);
  power = clampf(power, 0.0f, 1.0f);
  pressure = clampf(pressure, 0.0f, 1.0f);
  float technique = lerpf(sk.shortPass, sk.longPass, clampf((distance - 15.0f) / 25.0f, 0.0f, 1.0f));
  float crisp = 1.6f * (clampf(technique, 0.0f, 1.0f) - 0.65f);  // good passers play crisper balls
  if (type == KickType::Through) return 5.0f + 4.5f * power + 0.10f * d + 1.0f * pressure + 0.8f * crisp;
  return 5.8f + 4.8f * power + 0.07f * d + 1.2f * pressure + crisp;
}

float groundPassLaunch(const BallEnvironment& env, KickType type, float distance, float power, float pressure,
                       const Skills& sk) {
  float speed = groundPassSpeed(env, distance, groundPassArrival(type, distance, power, pressure, sk));
  return std::min(speed, 0.85f * maxStrikeSpeed(sk));  // a side-foot pass, not a full-blooded shot
}

float groundPassTime(const BallEnvironment& env, KickType type, float distance, float power, float pressure,
                     const Skills& sk) {
  float launch = groundPassLaunch(env, type, distance, power, pressure, sk);
  float t = groundRollTime(env, distance, launch);
  return t >= 0.0f ? t : distance / std::max(1.0f, 0.5f * launch);
}

namespace {

Vector3 velocityFrom(float yaw, float elevation, float speed) {
  return Vector3{std::cos(yaw) * std::cos(elevation) * speed, std::sin(elevation) * speed,
                 std::sin(yaw) * std::cos(elevation) * speed};
}

// Flies a kicked ball and reports where it first touches the ground after
// leaving it (false when it never lands within the time limit).
bool landingPoint(const BallPhysics& physics, Vector3 start, Vector3 vel, Vector3 spin, Vector3* out) {
  BallState s;
  s.pos = start;
  s.vel = vel;
  s.spin = spin;
  s.onGround = false;
  std::vector<BallContact> contacts;
  bool rose = start.y > kBallRadius + 0.01f;
  for (int i = 0; i < 60 * 8; ++i) {
    contacts.clear();
    physics.step(s, kDt, &contacts);
    if (s.pos.y > kBallRadius + 0.05f) rose = true;
    for (const auto& c : contacts) {
      if (c.kind == ContactKind::Bounce && rose) {
        *out = c.point;
        return true;
      }
    }
    if (rose && s.onGround) {
      *out = s.pos;
      return true;
    }
  }
  *out = s.pos;
  return false;
}

// The spin turned to a new direction of travel: the top- or backspin about
// the axis across it, the side spin (about the vertical) unchanged.
Vector3 alignedSpin(Vector3 spin, float yaw) {
  float rate = std::sqrt(spin.x * spin.x + spin.z * spin.z);
  if (rate <= 0.01f) return spin;
  Vector3 back = backspinFor(yaw, rate);
  bool isBack = (spin.x * back.x + spin.z * back.z) > 0.0f;
  Vector3 aligned = isBack ? back : Vector3Scale(back, -1.0f);
  aligned.y = spin.y;
  return aligned;
}

// Flies a ball and reports where it crosses the plane x = planeX.
bool crossingAt(const BallPhysics& physics, Vector3 start, Vector3 vel, Vector3 spin, float planeX, Vector3* hit) {
  BallState s;
  s.pos = start;
  s.vel = vel;
  s.spin = spin;
  s.onGround = start.y <= kBallRadius + 0.01f && vel.y <= 0.0f;
  float t = physics.timeToPlaneX(s, planeX, 4.0f, hit, true);  // through the goal frame (see timeToPlaneX)
  return t >= 0.0f;
}

float baseError(KickType t) {
  switch (t) {
    case KickType::Pass: return 0.030f;
    case KickType::Through: return 0.040f;
    case KickType::Lofted: return 0.050f;
    case KickType::Cross: return 0.060f;
    case KickType::Shot: return 0.072f;
    case KickType::Finesse: return 0.056f;
    case KickType::LowShot: return 0.066f;
    case KickType::Lob: return 0.060f;
    case KickType::Clear: return 0.110f;
    case KickType::Header: return 0.090f;
    case KickType::ThrowShort: return 0.040f;
    case KickType::ThrowLong: return 0.060f;
    case KickType::GoalKick: return 0.050f;
    case KickType::Penalty: return 0.028f;
  }
  return 0.05f;
}

// Adjusts yaw and speed so a curling lofted ball still lands on `target`.
void correctLanding(const BallPhysics& physics, Vector3 start, Vector2 target, float elevation, float* yaw,
                    float* speed, float backRate, float sideSpin) {
  Vector2 from = ground(start);
  Vector2 want{target.x - from.x, target.y - from.y};
  float wantLen = len(want);
  if (wantLen < 1.0f) return;
  for (int pass = 0; pass < 3; ++pass) {
    Vector3 spin = backspinFor(*yaw, backRate);
    spin.y = sideSpin;
    Vector3 land;
    if (!landingPoint(physics, start, velocityFrom(*yaw, elevation, *speed), spin, &land)) return;
    Vector2 got{land.x - from.x, land.z - from.y};
    float gotLen = len(got);
    if (gotLen < 0.5f) return;
    if (dist(ground(land), target) < 0.4f) return;
    *yaw += wrapAngle(angleOf(want) - angleOf(got));
    *speed *= clampf(std::sqrt(wantLen / gotLen), 0.85f, 1.2f);
  }
}

}  // namespace

float loftedSpeed(const BallPhysics& physics, float distance, float elevation, float startHeight, float backspin) {
  float lo = 2.0f, hi = 48.0f;
  Vector3 start{0.0f, startHeight, 0.0f};
  Vector3 spin{0.0f, 0.0f, backspin};  // backspin for travel along +X
  for (int i = 0; i < 18; ++i) {
    float mid = 0.5f * (lo + hi);
    Vector3 land;
    bool landed = landingPoint(physics, start, velocityFrom(0.0f, elevation, mid), spin, &land);
    if (landed && land.x < distance) lo = mid;
    else hi = mid;
  }
  return 0.5f * (lo + hi);
}

Vector2 kickContact(const KickOrder& o) {
  Vector2 c = o.contactSet ? o.contact : Vector2{-clampf(o.curl, -1.0f, 1.0f), clampf(o.dip, -1.0f, 1.0f)};
  float l = std::sqrt(c.x * c.x + c.y * c.y);
  if (l > 1.0f) c = Vector2{c.x / l, c.y / l};
  return c;
}

float insideOfFoot(Vector2 contact, bool rightFooted) { return rightFooted ? contact.x : -contact.x; }

KickResult solveKick(const KickInput& in, const BallPhysics& physics, Rng& rng) {
  KickResult out;
  const Skills& sk = *in.sk;
  const KickOrder& o = in.order;
  Vector2 from = ground(in.ballPos);
  Vector2 to = o.target;
  Vector2 delta{to.x - from.x, to.y - from.y};
  float distance = std::max(0.5f, len(delta));
  float yaw = angleOf(delta);
  float power = clampf(o.power, 0.0f, 1.0f);
  float elevation = 0.0f;
  float speed = 10.0f;
  Vector3 spin{0.0f, 0.0f, 0.0f};
  float startH = in.ballPos.y;

  // Skill that governs the accuracy of this kick.
  float skill = sk.shortPass;
  switch (o.type) {
    case KickType::Pass:
    case KickType::Through: skill = lerpf(sk.shortPass, sk.longPass, clampf((distance - 15.0f) / 25.0f, 0, 1)); break;
    case KickType::Lofted:
    case KickType::Clear: skill = sk.longPass; break;
    case KickType::Cross: skill = sk.crossing; break;
    case KickType::Shot:
    case KickType::LowShot:
    case KickType::Lob: skill = lerpf(sk.finishing, sk.longShots, clampf((distance - 16.0f) / 14.0f, 0, 1)); break;
    case KickType::Finesse: skill = 0.6f * sk.finishing + 0.4f * sk.crossing; break;
    case KickType::Penalty: skill = 0.6f * sk.finishing + 0.4f * sk.composure; break;
    case KickType::Header: skill = sk.heading; break;
    case KickType::ThrowShort:
    case KickType::ThrowLong: skill = 0.5f * (sk.shortPass + sk.strength); break;
    case KickType::GoalKick: skill = in.keeper ? sk.gkKicking : sk.longPass; break;
  }
  if (in.keeper && (o.type == KickType::Pass || o.type == KickType::Lofted || o.type == KickType::Clear))
    skill = std::max(skill, sk.gkKicking);
  // A shaped free kick: the finish, the curl (crossing) and the striking from
  // distance together (there is no separate free-kick attribute).
  const bool shaped = o.shaped && (o.type == KickType::Shot || o.type == KickType::Finesse || o.type == KickType::LowShot);
  if (shaped) skill = 0.35f * sk.finishing + 0.35f * sk.crossing + 0.30f * sk.longShots;
  // where the foot meets the ball, and with which part of the preferred foot
  const Vector2 contact = shaped ? kickContact(o) : Vector2{0.0f, 0.0f};
  const float offCentre = std::sqrt(contact.x * contact.x + contact.y * contact.y);
  const float inside = shaped ? insideOfFoot(contact, in.rightFooted) : 0.0f;

  switch (o.type) {
    case KickType::Pass:
    case KickType::Through: {
      speed = groundPassLaunch(physics.env, o.type, distance, power, in.pressure, sk);
      elevation = startH > 0.3f ? -0.05f : 0.0f;
      break;
    }
    case KickType::Lofted:
    case KickType::Clear:
    case KickType::GoalKick:
    case KickType::Cross: {
      float base = o.type == KickType::Cross ? 0.36f : (o.type == KickType::Clear ? 0.62f : 0.52f);
      if (o.type == KickType::GoalKick) base = 0.58f;
      // Power decides how the ball travels: soft = floated (higher, slower),
      // firm = driven (flatter, faster), for long passes and crosses.
      float powerLift = 0.08f * power;
      if (o.type == KickType::Lofted) {
        base = 0.50f;
        powerLift = 0.20f * power;
      } else if (o.type == KickType::Cross) {
        powerLift = 0.14f * power;
      }
      elevation = base + 0.10f * clampf((distance - 30.0f) / 30.0f, -1.0f, 1.0f) - powerLift;
      if (o.type == KickType::Cross) elevation = clampf(elevation, 0.20f, 0.5f);
      // backspin keeps lofted balls in the air a little longer
      float backRate = o.type == KickType::Clear ? 7.0f : 12.0f;
      speed = loftedSpeed(physics, distance, elevation, startH, backRate);
      // nobody drives a ball faster than he can strike it: a weaker kicker
      // has to float a long pass higher to get it there
      float cap = maxStrikeSpeed(sk);
      if (o.type == KickType::Lofted || o.type == KickType::Cross) {
        for (int i = 0; i < 6 && speed > cap && elevation < 0.68f; ++i) {
          elevation += 0.04f;
          speed = loftedSpeed(physics, distance, elevation, startH, backRate);
        }
      }
      if (o.type == KickType::Clear) speed *= 1.0f + 0.15f * power;
      float side = 0.0f;
      if (o.type == KickType::Cross) {
        // inswinging cross: curls towards the goal
        Vector2 goal = goalCenter(in.attackDir);
        Vector2 mid{0.5f * (from.x + to.x), 0.5f * (from.y + to.y)};
        side = sideSpinTowards(yaw, Vector2{goal.x - mid.x, goal.y - mid.y}, 14.0f + 10.0f * sk.crossing);
        correctLanding(physics, in.ballPos, to, elevation, &yaw, &speed, backRate, side);
      }
      spin = backspinFor(yaw, backRate);
      spin.y = side;
      break;
    }
    case KickType::ThrowShort:
    case KickType::ThrowLong: {
      elevation = o.type == KickType::ThrowShort ? 0.22f : 0.5f;
      speed = std::min(o.type == KickType::ThrowShort ? 14.0f : 20.0f + 4.0f * sk.strength,
                       loftedSpeed(physics, distance, elevation, startH));
      break;
    }
    case KickType::Header: {
      speed = 7.0f + 9.0f * (0.4f + 0.6f * sk.heading) * (0.5f + 0.5f * power);
      float aimY = o.aimHeight >= 0.0f ? o.aimHeight * kGoalHeight : 0.6f;
      elevation = std::atan2(aimY - startH, distance) + (o.aimHeight < 0.0f ? 0.25f : 0.0f);
      break;
    }
    case KickType::Shot:
    case KickType::Finesse:
    case KickType::LowShot:
    case KickType::Penalty:
    case KickType::Lob: {
      float goalX = goalLineX(in.attackDir);
      bool towardsGoal = std::fabs(to.x - goalX) < 3.0f;
      if (o.type == KickType::Lob) {
        // chip with backspin: high over the keeper, dropping under the bar
        elevation = 0.78f;
        spin = backspinFor(yaw, 10.0f);
        if (!towardsGoal) {
          speed = loftedSpeed(physics, distance, elevation, startH, 10.0f);
          break;
        }
        float aimY = o.aimHeight >= 0.0f ? 0.6f + clampf(o.aimHeight, 0.0f, 1.0f) * 1.4f : 1.5f;
        float lo = 4.0f, hi = 36.0f;
        for (int i = 0; i < 16; ++i) {
          float mid = 0.5f * (lo + hi);
          Vector3 hit;
          if (!crossingAt(physics, in.ballPos, velocityFrom(yaw, elevation, mid), spin, goalX, &hit) ||
              hit.y < aimY)
            lo = mid;
          else
            hi = mid;
        }
        speed = 0.5f * (lo + hi);
        break;
      }
      if (o.type == KickType::Finesse) speed = lerpf(13.0f, 21.5f, power) + 3.0f * sk.shotPower;
      else if (o.type == KickType::Penalty) speed = lerpf(15.0f, 26.0f + 5.0f * sk.shotPower, power);
      else speed = lerpf(13.0f, 22.0f + 12.0f * sk.shotPower, power);
      if (o.type == KickType::LowShot) speed *= 0.95f;
      float aimY;
      if (o.aimHeight >= 0.0f) aimY = 0.15f + clampf(o.aimHeight, 0.0f, 1.0f) * (kGoalHeight - 0.35f);
      else if (o.type == KickType::LowShot) aimY = 0.12f;
      else if (o.type == KickType::Finesse) aimY = 0.45f + power * 1.2f;
      else aimY = 0.35f + power * 1.55f;
      if (shaped) {
        // Where the foot meets the ball decides the spin: struck on its
        // right it bends to the left (and the other way round), under the
        // middle it rises with backspin, over it it dips with topspin,
        // through the middle it flies straightest and fastest. The further
        // from the middle, the less of the strike drives the ball on; under
        // it most of it lifts the ball: a softer flight that has to go
        // higher to get there.
        float curl = -contact.x, dip = contact.y;
        speed *= 1.0f + 0.05f * (1.0f - offCentre) - 0.10f * std::fabs(curl) - 0.18f * std::max(0.0f, -dip) +
                 0.06f * std::max(0.0f, dip);
        spin = dip >= 0.0f ? topspinFor(yaw, dip * (20.0f + 15.0f * sk.shotPower)) : backspinFor(yaw, -dip * 18.0f);
        Vector2 right{-std::sin(yaw), std::cos(yaw)};  // the kicker's right, looking along the kick
        Vector2 side = curl >= 0.0f ? right : Vector2{-right.x, -right.y};
        // The inside of the preferred foot wraps round the ball (his natural
        // curl); the outside of it, on the other side of the ball, puts less
        // spin on it and less pace. (A specialist puts 6-7 revolutions a
        // second on it.)
        float sideRate = inside < 0.0f ? 1.0f - 0.38f * std::min(1.0f, -inside / 0.6f) : 1.0f;
        if (inside < 0.0f) speed *= 1.0f - 0.03f * std::min(1.0f, -inside);
        spin.y = sideSpinTowards(yaw, side, std::fabs(curl) * sideRate * (22.0f + 24.0f * sk.crossing));
      } else if (o.type == KickType::Finesse) {
        // far-post curler: starts wide and bends back towards the shooter's side
        float sideZ = from.y - to.y;
        float bend = std::fabs(sideZ) > 0.5f ? (sideZ > 0 ? 1.0f : -1.0f) : (to.y > 0 ? -1.0f : 1.0f);
        spin.y = sideSpinTowards(yaw, Vector2{0.0f, bend}, 26.0f + 14.0f * sk.crossing);
      } else if (o.type == KickType::LowShot) {
        spin = topspinFor(yaw, 20.0f);
      }
      if (!towardsGoal) {
        // shooting at a point away from the goal: straight drive
        elevation = std::atan2(aimY - startH, distance) + 0.04f;
        break;
      }
      // Solve the elevation so the ball crosses the goal line at aimY, then
      // correct the yaw for the bend caused by the spin.
      Vector3 target{goalX, aimY, to.y};
      float aimYaw = yaw;
      const int passes = shaped ? 6 : 3;  // a strongly curled ball needs a few more corrections
      for (int pass = 0; pass < passes; ++pass) {
        // (the top- or backspin turns with the aim, as it will be struck)
        Vector3 passSpin = alignedSpin(spin, aimYaw);
        float lo = -0.25f, hi = 0.75f;
        Vector3 hit{0, 0, 0};
        for (int i = 0; i < 14; ++i) {
          float mid = 0.5f * (lo + hi);
          if (!crossingAt(physics, in.ballPos, velocityFrom(aimYaw, mid, speed), passSpin, goalX, &hit)) {
            lo = mid;  // fell short (rolled to a stop): lift it
            continue;
          }
          if (hit.y < target.y) lo = mid;
          else hi = mid;
        }
        elevation = 0.5f * (lo + hi);
        if (!crossingAt(physics, in.ballPos, velocityFrom(aimYaw, elevation, speed), passSpin, goalX, &hit)) break;
        float dz = target.z - hit.z;
        if (std::fabs(dz) < 0.05f) break;
        float along = std::fabs(goalX - in.ballPos.x) + 0.1f;
        aimYaw += std::atan2(dz, along) * (std::cos(aimYaw) >= 0 ? 1.0f : -1.0f);
      }
      yaw = aimYaw;
      break;
    }
  }

  // ---- Error (bounded, attribute based) ----
  float sigma = baseError(o.type) * (1.6f - 1.2f * clampf(skill, 0.0f, 1.0f));
  sigma *= 1.0f + 0.8f * in.pressure * (1.0f - sk.composure);
  float bodyAngle = std::fabs(wrapAngle(yaw - in.playerFacing));
  sigma *= 1.0f + 0.7f * (bodyAngle / PI);
  float incoming = Vector3Length(in.ballVel);
  if (incoming > 4.0f) sigma *= 1.0f + clampf((incoming - 4.0f) / 25.0f, 0.0f, 0.8f) * (1.0f - 0.5f * sk.control);
  if (isShot(o.type) && o.type != KickType::Penalty) sigma *= 1.0f + std::max(0.0f, distance - 16.0f) / 22.0f;
  if (shaped) {
    // the outside of the foot is harder to place; so is the very edge of the ball
    if (inside < 0.0f) sigma *= 1.0f + 0.35f * std::min(1.0f, -inside / 0.6f);
    sigma *= 1.0f + 0.35f * std::max(0.0f, offCentre - 0.75f) / 0.25f;
  }
  if (o.type == KickType::Penalty) {
    // struck with the accuracy ring at its smallest (green) or at its largest
    // (red); a stop in the run-up breaks the rhythm, a quick one is rushed
    // the circle: small and green, truer than without it; large and red,
    // far wider (it grows quicker towards the red)
    if (o.timing >= 0.0f) sigma *= 0.55f + 2.65f * std::pow(clampf(o.timing, 0.0f, 1.0f), 1.6f);
    if (o.penStyle == PenaltyStyle::Stutter) sigma *= 1.2f;
    else if (o.penStyle == PenaltyStyle::Quick) sigma *= 1.12f;
  }
  // a pass struck very firmly is a little harder to place
  bool passKick = o.type == KickType::Pass || o.type == KickType::Through || o.type == KickType::Lofted ||
                  o.type == KickType::Cross;
  if (passKick) sigma *= 1.0f + 0.3f * clampf((power - 0.6f) / 0.4f, 0.0f, 1.0f);
  float overPower = isShot(o.type) ? std::max(0.0f, power - 0.82f) * 3.0f : 0.0f;
  sigma *= (1.0f + overPower) / std::max(0.4f, in.skillScale);
  // (the aim preview: the kick as intended, without the random part of the
  // error; striking it too hard still lifts it)
  float yawErr = in.exact ? 0.0f : clampf(gauss(rng) * sigma, -3.0f * sigma, 3.0f * sigma);
  float elevErr = in.exact ? 0.0f : clampf(gauss(rng) * sigma * 0.6f, -3.0f * sigma, 3.0f * sigma);
  if (isShot(o.type)) elevErr += overPower * sigma * 0.8f;
  if (o.type == KickType::Pass || o.type == KickType::Through) {
    elevErr = 0.0f;
    if (!in.exact) speed *= 1.0f + clampf(gauss(rng) * sigma * 0.8f, -0.12f, 0.12f);
  }
  yaw += yawErr;
  elevation += elevErr;
  out.errorAngle = std::sqrt(yawErr * yawErr + elevErr * elevErr);

  out.vel = velocityFrom(yaw, elevation, speed);
  // A pass along the grass is struck through the top half of the ball: it
  // rolls from the start rather than skidding (the speed it was given is the
  // speed it rolls on with, as groundPassLaunch reckons).
  if (o.type == KickType::Pass || o.type == KickType::Through)
    spin = topspinFor(yaw, speed * std::cos(elevation) / kBallRadius);
  // keep the spin aligned with the final direction of travel
  out.spin = alignedSpin(spin, yaw);
  return out;
}

std::vector<Vector3> kickPath(const KickInput& in, const BallPhysics& physics, float dt, float maxTime) {
  KickInput exact = in;
  exact.exact = true;
  Rng rng(1);  // (not drawn from: the kick has no random error)
  KickResult r = solveKick(exact, physics, rng);
  BallState b;
  b.pos = in.ballPos;
  b.vel = r.vel;
  b.spin = r.spin;
  // as Match::executeKick leaves it
  b.onGround = b.pos.y <= kBallRadius + 0.01f && r.vel.y <= 0.05f;
  if (!b.onGround && b.pos.y <= kBallRadius + 0.01f) b.pos.y = kBallRadius + 0.012f;
  std::vector<Vector3> out{b.pos};
  int sub = std::max(1, static_cast<int>(dt / kDt + 0.5f));
  for (float t = 0.0f; t < maxTime;) {
    for (int k = 0; k < sub; ++k) physics.step(b, kDt, nullptr);
    t += static_cast<float>(sub) * kDt;
    out.push_back(b.pos);
    if (std::fabs(b.pos.x) > kHalfLength + 0.5f) break;     // past a goal line
    if (b.onGround && b.groundSpeed() < 0.3f) break;         // it stopped
  }
  return out;
}

}  // namespace rsf::match
