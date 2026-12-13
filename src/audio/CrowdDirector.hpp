#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "audio/MatchSynth.hpp"
#include "render/CrowdMood.hpp"

namespace rsf {

// What the stands feel this frame, per side (0 home fans, 1 away fans), from
// render::CrowdMoodTracker.
struct CrowdFeel {
  std::array<float, 2> tension{};  // their team attacking near the box
  std::array<float, 2> pulse{};    // a shot, a near miss, a save
  std::array<float, 2> joy{};      // their team scored
  std::array<float, 2> sadness{};  // their team conceded
  float presentation = 0.0f;       // walk-out and line-ups
};

// A chant stream: a synthesized song of the drum section (it starts with a
// call and ends in a silent gap) or an imported recording (a plain loop).
struct ChantTrack {
  bool loaded = false;
  bool song = false;
  float seconds = 0.0f;
  float gapStart = 0.0f;
};

// Levels of the looping layers (0..1, before the volume settings).
struct CrowdLevels {
  float bed = 0.0f;        // murmur of the stands
  float agitation = 0.0f;  // the agitated layer (attacks, shots)
  std::array<float, 2> chant{};
};

// A crowd reaction to start playing.
struct CrowdCue {
  uint32_t id = 0;
  sfx::MatchShot shot = sfx::MatchShot::Applause;
  int variant = 0;
  int side = 0;
  float gain = 0.0f;
  float pitch = 1.0f;
};

// Decides what the stands sound like. It holds no audio (the match audio
// plays what it decides), so it is tested on its own:
//  - the murmur and the agitated layer follow the danger, the shots and the
//    goals, rising fast and calming down slowly;
//  - each supporters' section sings songs of its drum section and rests in
//    between; a song is never cut in a phrase (it starts with its call and
//    stops in its silent gap), the away section sings when the home one
//    rests or when its team scores, and fans stop singing to watch an attack
//    of their team, or go quiet after conceding;
//  - one reaction per side at a time: a more important one replaces the one
//    playing, which fades out instead of being cut; a less important one
//    waits its turn or is dropped; the same take is never heard twice in a
//    row and each one comes slightly higher or lower, louder or softer.
class CrowdDirector {
 public:
  void reset(const std::array<ChantTrack, 2>& chants, const std::array<float, sfx::kMatchShotCount>& shotSeconds,
             const std::array<int, sfx::kMatchShotCount>& variants, uint32_t seed);
  std::optional<CrowdCue> react(const render::CrowdReaction& r);
  // chantPos: playback position of each chant stream (seconds)
  void update(float dt, const CrowdFeel& feel, const std::array<float, 2>& chantPos);

  const CrowdLevels& levels() const { return levels_; }
  bool chantRunning(int side) const { return sides_[side & 1].running; }
  bool singing(int side) const { return sides_[side & 1].singing; }
  bool takeChantStart(int side);         // the stream must (re)start from its beginning
  float cueFade(uint32_t id) const;      // gain of a playing cue: 1, fading, or 0 (stop it)
  bool goalRoaring() const;
  std::string describe() const;

  static sfx::MatchShot shotFor(render::CrowdShout kind);
  static int priority(render::CrowdShout kind);

 private:
  struct Side {
    ChantTrack track;
    bool running = false;       // the stream plays
    bool singing = false;       // the section sings (an imported loop keeps playing while it rests)
    bool startPending = false;
    float rest = 0.0f;          // rest left before the next song
    int songsLeft = 0;          // songs still to sing in this spell (current one included)
    float lastPos = 0.0f;
    float on = 0.0f;            // smoothed 0..1
    float spell = 0.0f;         // imported loop: seconds left of this singing / resting spell
  };
  struct Slot {
    uint32_t id = 0;
    sfx::MatchShot shot = sfx::MatchShot::Applause;
    int prio = 0;
    float strength = 0.0f;
    float age = 0.0f;
    float length = 0.0f;
    int variant = 0;
  };
  struct Fade {
    uint32_t id;
    float gain;
    float silent;  // seconds since it reached zero (kept so the player can see it)
  };

  float rnd();
  void startSong(int s, bool forced);
  void updateSide(int s, float dt, const CrowdFeel& feel, float pos);

  std::array<Side, 2> sides_{};
  std::array<Slot, 2> slots_{};
  std::vector<Fade> fades_;
  std::array<float, sfx::kMatchShotCount> shotSeconds_{};
  std::array<int, sfx::kMatchShotCount> variants_{};
  std::array<int, sfx::kMatchShotCount> lastVariant_{};
  CrowdLevels levels_;
  float roarAge_ = 1e9f;  // seconds since the last goal roar started
  std::array<float, 2> hush_{};  // seconds of silence left for the fans whose team conceded
  uint32_t nextId_ = 1;
  uint32_t rng_ = 0x2545F491u;
};

}  // namespace rsf
