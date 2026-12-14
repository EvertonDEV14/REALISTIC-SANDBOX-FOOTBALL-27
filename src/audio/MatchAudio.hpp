#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "audio/CrowdDirector.hpp"
#include "audio/MatchSynth.hpp"
#include "match/MatchEvents.hpp"
#include "raylib.h"
#include "render/CrowdMood.hpp"

namespace rsf {

struct MatchAudioSetup {
  // Imported replacements (absolute paths; empty = synthesized sound, or
  // nothing for the anthem and the goal songs).
  std::filesystem::path homeChant, awayChant, homeGoal, awayGoal, homeAnthem, stadiumAmbience;
  // System sounds from the media library (one-shots; empty = synthesized whistle, no goal effect).
  std::filesystem::path whistle, goalEffect;
  std::filesystem::path cacheDir;       // synthesized sounds kept between sessions (empty = memory only)
  float fill = 0.85f;                   // occupancy of the stands 0..1
  float awayShare = 0.12f;              // share of the crowd supporting the away side
  Vector3 awaySector{60.0f, 6.0f, 4.0f};  // where the away supporters stand (panning)
};

struct MatchVolumes {
  float master = 0.8f, music = 0.6f, effects = 0.8f, ambience = 0.8f, crowd = 0.85f;
  bool muted = false;
};

// The sound the ball makes for a match event: a contact (kick, touch, save,
// block, tackle) or the ball against the ground, the woodwork, the net or
// the boards. A contact makes one sound: a Touch is silent when the event of
// the same contact (Kick, Save, Block) carries it, and a throw makes none.
struct BallSound {
  sfx::MatchShot shot = sfx::MatchShot::Touch;
  float gain = 0.0f;  // 0 = silent
};
BallSound ballSound(const match::MatchEvent& e);

// Sound of a match. Layers that loop (stadium ambience, crowd murmur, the
// agitated stands, the drum section and chanting of each side) are mixed from
// the crowd emotions; one-shots (whistle, ball contacts, crowd reactions)
// follow the match events and are panned from where they happen relative to
// the camera. What the crowd does (levels, songs, which reaction is heard) is
// decided by CrowdDirector. Every sound is synthesized (MatchSynth) unless
// the club or the stadium imported its own file. Without an audio device the
// match is silent.
class MatchAudio {
 public:
  MatchAudio() = default;
  MatchAudio(const MatchAudio&) = delete;
  MatchAudio& operator=(const MatchAudio&) = delete;
  ~MatchAudio() { shutdown(); }

  bool init(const MatchAudioSetup& setup, std::vector<std::string>* warnings);
  void shutdown();
  bool active() const { return ready_; }

  void setVolumes(const MatchVolumes& v) { vol_ = v; }
  void setListener(const Camera3D& cam);
  void setPaused(bool paused) { paused_ = paused; }
  // Another screen covers the match: streams stop instead of looping stale buffers.
  void suspend(bool suspended);
  void setPresentation(float level) { presentation_ = level; }  // crowd lift during the walk-out (0..1)
  void setAnthem(bool playing);
  bool hasAnthem() const { return anthem_.loaded; }

  void whistle(sfx::MatchShot which);
  void onEvent(const match::MatchEvent& e);
  void update(float dt, const render::CrowdMoodTracker& crowd, const std::vector<render::CrowdReaction>& reactions);

  std::string describe() const;  // diagnostics line
  float synthSeconds() const { return synthSeconds_; }

 private:
  struct Stream {
    Music music{};
    std::vector<unsigned char> bytes;  // must outlive the stream
    bool loaded = false;
    bool imported = false;
    bool loop = true;
    float level = 0.0f;  // current gain (smoothed)
  };
  struct Pool {
    Sound base{};
    std::array<Sound, 4> alias{};
    int count = 0;  // aliases loaded
    int next = 0;
    bool loaded = false;
  };

  bool openStream(Stream& s, std::vector<unsigned char> bytes, bool loop);
  bool openShot(Pool& p, const std::filesystem::path& file, int voices, std::vector<std::string>* warnings, const char* what);
  void closePool(Pool& p);
  Sound* playPool(Pool& p, float gain, float pan, float pitch, bool crowd);
  void startCue(const CrowdCue& cue, float sideGain, float pan);
  void updateCues();
  bool openFile(Stream& s, const std::filesystem::path& file, bool loop, std::vector<std::string>* warnings, const char* what);
  void closeStream(Stream& s);
  void play(sfx::MatchShot which, float gain, float pan, float pitch = 1.0f);
  void playAt(sfx::MatchShot which, float gain, Vector3 pos, float pitch = 1.0f);
  float panOf(Vector3 pos) const;
  float distanceGain(Vector3 pos) const;
  void drive(Stream& s, float target, float dt, float rate = 0.35f);

  bool ready_ = false;
  MatchAudioSetup setup_;
  MatchVolumes vol_;
  Camera3D listener_{};
  bool paused_ = false;
  bool suspended_ = false;
  float presentation_ = 0.0f;
  std::array<Stream, sfx::kMatchLoopCount> loops_;
  Stream anthem_, goalSong_[2];
  bool anthemOn_ = false;
  int goalPlaying_ = -1;
  std::array<std::array<Pool, sfx::kMaxShotVariants>, sfx::kMatchShotCount> shots_;
  Pool whistleFile_, goalFx_;        // imported system sounds
  std::vector<float> whistleQueue_;  // repeats of the imported whistle (seconds left)
  CrowdDirector director_;
  struct ActiveCue {
    uint32_t id;
    Sound* sound;
    float gain;  // before the fade of the director and the volume settings
  };
  std::vector<ActiveCue> cues_;      // crowd reactions playing
  uint32_t rng_ = 0x2545F491u;
  float synthSeconds_ = 0.0f;
  int played_ = 0;
};

}  // namespace rsf
