#include "audio/CrowdDirector.hpp"

#include <algorithm>
#include <cmath>

#include "core/Strings.hpp"

namespace rsf {

namespace {

constexpr float kFadeOut = 0.35f;    // a reaction replaced by a more important one fades out in this time
constexpr float kBusyShare = 0.65f;  // past this share of its length a reaction is in its tail
constexpr float kRoarDuck = 3.5f;    // seconds the goal roar covers the singing and the agitation
constexpr float kHush = 12.0f;       // seconds the fans of the team that conceded hardly sing
constexpr float kHushReturn = 4.0f;  // ... the last of which they find their voice again

float approach(float v, float target, float dt, float up, float down) {
  float tau = target > v ? up : down;
  return v + (target - v) * (1.0f - std::exp(-dt / std::max(1e-3f, tau)));
}

}  // namespace

sfx::MatchShot CrowdDirector::shotFor(render::CrowdShout kind) {
  using render::CrowdShout;
  switch (kind) {
    case CrowdShout::GoalRoar:
    case CrowdShout::Cheer: return sfx::MatchShot::Roar;
    case CrowdShout::Groan: return sfx::MatchShot::Groan;
    case CrowdShout::Gasp: return sfx::MatchShot::Gasp;
    case CrowdShout::Applause: return sfx::MatchShot::Applause;
    case CrowdShout::Whistles: return sfx::MatchShot::Jeers;
    case CrowdShout::Ole: return sfx::MatchShot::Ole;
  }
  return sfx::MatchShot::Applause;
}

int CrowdDirector::priority(render::CrowdShout kind) {
  using render::CrowdShout;
  switch (kind) {
    case CrowdShout::GoalRoar: return 5;
    case CrowdShout::Gasp:
    case CrowdShout::Cheer: return 4;
    case CrowdShout::Groan: return 3;
    case CrowdShout::Whistles:
    case CrowdShout::Ole: return 2;
    case CrowdShout::Applause: return 1;
  }
  return 0;
}

float CrowdDirector::rnd() {
  rng_ = rng_ * 1664525u + 1013904223u;
  return static_cast<float>(rng_ >> 8) / 16777216.0f;
}

void CrowdDirector::reset(const std::array<ChantTrack, 2>& chants, const std::array<float, sfx::kMatchShotCount>& shotSeconds,
                          const std::array<int, sfx::kMatchShotCount>& variants, uint32_t seed) {
  *this = CrowdDirector{};
  rng_ = seed ? seed : 0x2545F491u;
  shotSeconds_ = shotSeconds;
  variants_ = variants;
  lastVariant_.fill(-1);
  for (int s = 0; s < 2; ++s) {
    Side& d = sides_[static_cast<size_t>(s)];
    d.track = chants[static_cast<size_t>(s)];
    // the home section sings from the walk-out, the away one waits its turn
    d.rest = s == 0 ? 0.0f : 12.0f + 10.0f * rnd();
    d.singing = s == 0;
    d.spell = s == 0 ? 22.0f : 9.0f;
  }
}

void CrowdDirector::startSong(int s, bool forced) {
  Side& d = sides_[static_cast<size_t>(s)];
  d.running = true;
  d.singing = true;
  d.startPending = true;
  d.lastPos = 0.0f;
  // a spell of one to three songs (a celebration goes on for two at least)
  int spell = s == 0 ? 1 + static_cast<int>(3.0f * rnd()) : 1 + static_cast<int>(2.0f * rnd());
  d.songsLeft = std::max(forced ? 2 : 1, std::min(3, spell));
}

bool CrowdDirector::takeChantStart(int side) {
  Side& d = sides_[static_cast<size_t>(side & 1)];
  bool start = d.startPending;
  d.startPending = false;
  return start;
}

void CrowdDirector::updateSide(int s, float dt, const CrowdFeel& feel, float pos) {
  Side& d = sides_[static_cast<size_t>(s)];
  const bool forced = feel.joy[static_cast<size_t>(s)] > 0.3f || feel.presentation > 0.3f;
  if (!d.track.loaded) {
    d.running = d.singing = false;
    d.on = 0.0f;
    return;
  }
  if (!d.track.song) {
    // an imported recording loops; the section sings for a while and rests
    d.running = true;
    d.spell -= dt;
    if (d.spell <= 0.0f) {
      d.singing = !d.singing;
      d.spell = d.singing ? 18.0f + 22.0f * rnd() : 8.0f + 14.0f * rnd();
    }
    d.on = approach(d.on, (d.singing || forced) ? 1.0f : 0.0f, dt, 1.5f, 1.5f);
    return;
  }
  if (d.running) {
    if (pos + 1.0f < d.lastPos) d.songsLeft = std::max(0, d.songsLeft - 1);  // a song ended, the next began
    d.lastPos = pos;
    // the spell ends in the silence after a song's final hit
    if (pos >= d.track.gapStart && !forced && d.songsLeft <= 1 && !d.startPending) {
      d.running = d.singing = false;
      d.rest = s == 0 ? 6.0f + 12.0f * rnd() : 10.0f + 20.0f * rnd();
      // the other section answers after a breath, not on the same beat
      Side& other = sides_[static_cast<size_t>(1 - s)];
      if (!other.running) other.rest = std::max(other.rest, 1.0f + 2.0f * rnd());
    }
  } else {
    d.rest -= dt;
    Side& other = sides_[static_cast<size_t>(1 - s)];
    const bool awayCelebrates = feel.joy[1] > 0.3f;
    // the two drum sections take turns, so their songs never pile up: when
    // the home fans want to sing again the visitors end their spell with the
    // song they are playing (unless they are celebrating), and the home fans
    // start in its silence; the visitors sing while the home fans rest
    if (s == 0 && d.rest <= 0.0f && other.running && !awayCelebrates) other.songsLeft = std::min(other.songsLeft, 1);
    const bool mayStart = !other.running && !(s == 0 && awayCelebrates);
    if (forced || (d.rest <= 0.0f && mayStart)) startSong(s, forced);
  }
  // a song starts at its full level (its call must be heard) and stops in
  // its gap, where nothing is playing
  d.on = d.running ? 1.0f : approach(d.on, 0.0f, dt, 0.3f, 0.3f);
}

void CrowdDirector::update(float dt, const CrowdFeel& f, const std::array<float, 2>& chantPos) {
  if (dt <= 0.0f) return;
  roarAge_ += dt;
  for (float& h : hush_) h = std::max(0.0f, h - dt);
  for (Slot& sl : slots_) {
    if (sl.id == 0) continue;
    sl.age += dt;
    if (sl.age > sl.length) sl = Slot{};
  }
  for (Fade& fd : fades_) {
    fd.gain = std::max(0.0f, fd.gain - dt / kFadeOut);
    if (fd.gain <= 0.0f) fd.silent += dt;
  }
  fades_.erase(std::remove_if(fades_.begin(), fades_.end(), [](const Fade& fd) { return fd.silent > 2.0f; }), fades_.end());

  for (int s = 0; s < 2; ++s) updateSide(s, dt, f, chantPos[static_cast<size_t>(s)]);

  const float pres = std::clamp(f.presentation, 0.0f, 1.0f);
  float excite = 0.0f, joy = 0.0f;
  for (size_t s = 0; s < 2; ++s) {
    excite = std::max(excite, std::max(f.tension[s], f.pulse[s]) * (s == 0 ? 1.0f : 0.85f));
    joy = std::max(joy, f.joy[s]);
  }
  const bool roar = goalRoaring();
  const float loud = std::clamp(0.3f + 0.4f * excite + 0.6f * joy, 0.0f, 1.0f);
  levels_.bed = approach(levels_.bed, 0.5f + 0.3f * loud + 0.2f * pres, dt, 0.4f, 1.2f);
  float agitation = std::clamp(excite * 0.95f + pres * 0.35f, 0.0f, 1.0f) * (roar ? 0.45f : 1.0f);
  levels_.agitation = approach(levels_.agitation, agitation, dt, 0.15f, 1.2f);
  for (size_t s = 0; s < 2; ++s) {
    float lift = std::clamp((s == 0 ? 0.45f : 0.5f) + 0.45f * f.joy[s] + 0.2f * pres, 0.0f, 1.0f);
    float watch = std::clamp(std::max(f.tension[s], f.pulse[s]), 0.0f, 1.0f);  // they stop singing to watch the attack
    // after conceding they go quiet, then find their voice again
    float quiet = hush_[s] > kHushReturn ? 0.15f : 0.15f + 0.85f * (1.0f - hush_[s] / kHushReturn);
    float target = sides_[s].on * lift * quiet * (1.0f - 0.4f * std::clamp(f.sadness[s], 0.0f, 1.0f)) * (1.0f - 0.45f * watch) *
                   (roar ? 0.4f : 1.0f);
    if (sides_[s].startPending) levels_.chant[s] = target;
    else levels_.chant[s] = approach(levels_.chant[s], target, dt, 0.25f, 0.8f);
  }
}

std::optional<CrowdCue> CrowdDirector::react(const render::CrowdReaction& r) {
  const int s = r.side & 1;
  const sfx::MatchShot shot = shotFor(r.kind);
  const int prio = priority(r.kind);
  Slot& cur = slots_[static_cast<size_t>(s)];
  if (cur.id != 0 && cur.age < cur.length * kBusyShare) {
    if (prio < cur.prio) return std::nullopt;
    if (prio == cur.prio && r.strength < cur.strength + 0.2f) return std::nullopt;
    fades_.push_back({cur.id, 1.0f, 0.0f});  // the more important reaction takes over
  }
  const int n = std::max(1, variants_[static_cast<size_t>(shot)]);
  int v = static_cast<int>(rnd() * static_cast<float>(n)) % n;
  const Slot& other = slots_[static_cast<size_t>(1 - s)];
  const bool otherSame = other.id != 0 && other.shot == shot;
  for (int k = 0; k < n && n > 1; ++k) {
    if (v != lastVariant_[static_cast<size_t>(shot)] && !(otherSame && v == other.variant)) break;
    v = (v + 1) % n;
  }
  lastVariant_[static_cast<size_t>(shot)] = v;
  CrowdCue c;
  c.id = nextId_++;
  c.shot = shot;
  c.variant = v;
  c.side = s;
  float strength = r.kind == render::CrowdShout::Cheer ? r.strength * 0.7f : r.strength;
  c.gain = std::clamp(strength * (0.9f + 0.15f * rnd()), 0.0f, 1.0f);
  c.pitch = 0.96f + 0.08f * rnd();
  cur = Slot{c.id, shot, prio, r.strength, 0.0f, std::max(0.3f, shotSeconds_[static_cast<size_t>(shot)]), v};
  if (r.kind == render::CrowdShout::GoalRoar) {
    roarAge_ = 0.0f;
    hush_[static_cast<size_t>(1 - s)] = kHush;
  }
  return c;
}

float CrowdDirector::cueFade(uint32_t id) const {
  for (const Fade& fd : fades_)
    if (fd.id == id) return fd.gain;
  return 1.0f;
}

bool CrowdDirector::goalRoaring() const { return roarAge_ < kRoarDuck; }

std::string CrowdDirector::describe() const {
  auto state = [&](int s) -> const char* {
    const Side& d = sides_[static_cast<size_t>(s)];
    if (!d.track.loaded) return "sem canto";
    return d.singing ? "cantando" : "descansando";
  };
  return str::fmt("torcida da casa %s, visitante %s", state(0), state(1));
}

}  // namespace rsf
