#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "audio/SfxSynth.hpp"
#include "raylib.h"

namespace rsf {

// Container of an audio file detected from its signature (".wav", ".ogg",
// ".flac", ".mp3"), nullptr when unknown. Extensions can lie.
const char* audioFileType(const std::vector<unsigned char>& bytes);

// Sound output of the game: interface effects (built-in or imported), the
// menu music and a preview player used by the media manager and editors.
// Every file is read through std::filesystem and decoded from memory, so
// Unicode paths work on Windows. Without an audio device the game stays
// silent instead of failing.
class AudioManager {
 public:
  bool init();
  void shutdown();
  bool ready() const { return ready_; }

  // Volumes 0..1 (master is multiplied with the others).
  void setVolumes(float master, float music, float effects);
  void setMuted(bool muted);  // e.g. window lost focus
  void update(float dt);

  void play(sfx::Builtin which);
  // Imported replacement for a built-in effect (empty path = built-in).
  bool setEffectOverride(sfx::Builtin which, const std::filesystem::path& file, std::string* err);

  // Menu music (looped). Empty path = silence.
  bool setMenuMusic(const std::filesystem::path& file, std::string* err);
  const std::filesystem::path& menuMusicFile() const { return menu_.file; }
  bool menuMusicPlaying() const { return menu_.loaded; }
  // Fades the menu music out while a match owns the sound (and back in).
  void setMenuSuspended(bool suspended) { menuSuspended_ = suspended; }

  // Preview player (one file at a time).
  bool previewOpen(const std::filesystem::path& file, std::string* err);
  void previewClose();
  bool previewLoaded() const { return preview_.loaded; }
  bool previewIsFile(const std::filesystem::path& file) const { return preview_.loaded && preview_.file == file; }
  void previewPlay();
  void previewPause();
  void previewToggle();
  bool previewPlaying() const;
  float previewPosition() const;
  float previewLength() const;
  void previewSeek(float seconds);
  float previewVolume() const { return previewVolume_; }
  void setPreviewVolume(float v);

 private:
  struct Track {
    Music music{};
    std::vector<unsigned char> data;  // must outlive the stream (decoded on the fly)
    std::filesystem::path file;
    bool loaded = false;
  };
  bool loadTrack(Track& t, const std::filesystem::path& file, std::string* err);
  void unloadTrack(Track& t);
  void applyMusicVolume();

  bool ready_ = false;
  bool muted_ = false;
  float master_ = 0.8f, music_ = 0.6f, effects_ = 0.8f;
  std::array<Sound, sfx::kBuiltinCount> builtin_{};
  std::array<Sound, sfx::kBuiltinCount> override_{};
  std::array<bool, sfx::kBuiltinCount> hasOverride_{};
  Track menu_, preview_;
  float menuFade_ = 0.0f;  // 0..1 (ducked while previewing)
  float previewVolume_ = 1.0f;
  bool previewWasPlaying_ = false;
  bool menuSuspended_ = false;
};

}  // namespace rsf
