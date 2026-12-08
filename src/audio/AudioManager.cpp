#include "audio/AudioManager.hpp"

#include <algorithm>
#include <cstring>

#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"

namespace rsf {

// Detects the container from the file signature (extensions can lie).
const char* audioFileType(const std::vector<unsigned char>& b) {
  auto starts = [&](const char* sig, size_t off = 0) {
    size_t n = std::strlen(sig);
    return b.size() >= off + n && std::memcmp(b.data() + off, sig, n) == 0;
  };
  if (starts("RIFF") && starts("WAVE", 8)) return ".wav";
  if (starts("OggS")) return ".ogg";
  if (starts("fLaC")) return ".flac";
  if (starts("ID3") || (b.size() > 2 && b[0] == 0xFF && (b[1] & 0xE0) == 0xE0)) return ".mp3";
  return nullptr;
}

namespace {
Sound soundFromSamples(const std::vector<int16_t>& samples) {
  Wave w{};
  w.frameCount = static_cast<unsigned int>(samples.size());
  w.sampleRate = sfx::kSampleRate;
  w.sampleSize = 16;
  w.channels = 1;
  w.data = const_cast<int16_t*>(samples.data());
  return LoadSoundFromWave(w);  // copies the samples
}
}  // namespace

bool AudioManager::init() {
  InitAudioDevice();
  ready_ = IsAudioDeviceReady();
  if (!ready_) {
    log::warn("Dispositivo de áudio indisponível: o jogo seguirá sem som.");
    return false;
  }
  for (int i = 0; i < sfx::kBuiltinCount; ++i) builtin_[static_cast<size_t>(i)] = soundFromSamples(sfx::synthesize(static_cast<sfx::Builtin>(i)));
  setVolumes(master_, music_, effects_);
  return true;
}

void AudioManager::shutdown() {
  if (!ready_) return;
  unloadTrack(preview_);
  unloadTrack(menu_);
  for (size_t i = 0; i < builtin_.size(); ++i) {
    UnloadSound(builtin_[i]);
    if (hasOverride_[i]) UnloadSound(override_[i]);
    hasOverride_[i] = false;
  }
  CloseAudioDevice();
  ready_ = false;
}

void AudioManager::setVolumes(float master, float music, float effects) {
  master_ = std::clamp(master, 0.0f, 1.0f);
  music_ = std::clamp(music, 0.0f, 1.0f);
  effects_ = std::clamp(effects, 0.0f, 1.0f);
  if (!ready_) return;
  SetMasterVolume(muted_ ? 0.0f : master_);
  applyMusicVolume();
}

void AudioManager::setMuted(bool muted) {
  if (muted == muted_) return;
  muted_ = muted;
  if (ready_) SetMasterVolume(muted_ ? 0.0f : master_);
}

void AudioManager::applyMusicVolume() {
  if (!ready_) return;
  if (menu_.loaded) SetMusicVolume(menu_.music, music_ * menuFade_);
  if (preview_.loaded) SetMusicVolume(preview_.music, previewVolume_);
}

void AudioManager::update(float dt) {
  if (!ready_) return;
  bool previewing = previewPlaying();
  float target = previewing || menuSuspended_ ? 0.0f : 1.0f;
  float speed = dt / 0.6f;
  if (menuFade_ < target) menuFade_ = std::min(target, menuFade_ + speed);
  else if (menuFade_ > target) menuFade_ = std::max(target, menuFade_ - speed * 2.0f);
  if (menu_.loaded) {
    if (menuFade_ <= 0.0f && IsMusicStreamPlaying(menu_.music)) PauseMusicStream(menu_.music);
    else if (menuFade_ > 0.0f && !IsMusicStreamPlaying(menu_.music)) ResumeMusicStream(menu_.music);
    UpdateMusicStream(menu_.music);
  }
  if (preview_.loaded) {
    UpdateMusicStream(preview_.music);
    // Stop at the end instead of looping.
    if (previewing && previewLength() > 0 && previewPosition() >= previewLength() - 0.05f) {
      StopMusicStream(preview_.music);
    }
  }
  applyMusicVolume();
}

void AudioManager::play(sfx::Builtin which) {
  if (!ready_) return;
  size_t i = static_cast<size_t>(which);
  Sound& s = hasOverride_[i] ? override_[i] : builtin_[i];
  SetSoundVolume(s, effects_);
  PlaySound(s);
}

bool AudioManager::setEffectOverride(sfx::Builtin which, const std::filesystem::path& file, std::string* err) {
  if (!ready_) return false;
  size_t i = static_cast<size_t>(which);
  if (hasOverride_[i]) {
    UnloadSound(override_[i]);
    hasOverride_[i] = false;
  }
  if (file.empty()) return true;
  std::vector<unsigned char> bytes;
  if (!readFileBytes(file, bytes, err)) return false;
  const char* type = audioFileType(bytes);
  if (!type) {
    if (err) *err = "Formato de áudio não reconhecido.";
    return false;
  }
  Wave w = LoadWaveFromMemory(type, bytes.data(), static_cast<int>(bytes.size()));
  if (!w.data || w.frameCount == 0) {
    if (w.data) UnloadWave(w);
    if (err) *err = "Não foi possível decodificar o efeito sonoro.";
    return false;
  }
  // Interface effects should be short: keep at most 3 seconds.
  unsigned int maxFrames = w.sampleRate * 3;
  if (w.frameCount > maxFrames) WaveCrop(&w, 0, static_cast<int>(maxFrames));
  override_[i] = LoadSoundFromWave(w);
  UnloadWave(w);
  hasOverride_[i] = true;
  return true;
}

bool AudioManager::loadTrack(Track& t, const std::filesystem::path& file, std::string* err) {
  unloadTrack(t);
  if (!ready_) {
    if (err) *err = "Dispositivo de áudio indisponível.";
    return false;
  }
  if (!readFileBytes(file, t.data, err)) return false;
  const char* type = audioFileType(t.data);
  if (!type) {
    t.data.clear();
    if (err) *err = "Formato de áudio não reconhecido.";
    return false;
  }
  t.music = LoadMusicStreamFromMemory(type, t.data.data(), static_cast<int>(t.data.size()));
  if (t.music.stream.buffer == nullptr || t.music.frameCount == 0) {
    if (t.music.stream.buffer) UnloadMusicStream(t.music);
    t.data.clear();
    if (err) *err = "Não foi possível decodificar o áudio.";
    return false;
  }
  t.file = file;
  t.loaded = true;
  return true;
}

void AudioManager::unloadTrack(Track& t) {
  if (t.loaded) {
    StopMusicStream(t.music);
    UnloadMusicStream(t.music);
  }
  t = Track{};
}

bool AudioManager::setMenuMusic(const std::filesystem::path& file, std::string* err) {
  if (file.empty()) {
    unloadTrack(menu_);
    return true;
  }
  if (menu_.loaded && menu_.file == file) return true;
  if (!loadTrack(menu_, file, err)) {
    log::warn("Música do menu não carregada: %s", err ? err->c_str() : "");
    return false;
  }
  menu_.music.looping = true;
  menuFade_ = 0.0f;
  SetMusicVolume(menu_.music, 0.0f);
  PlayMusicStream(menu_.music);
  return true;
}

bool AudioManager::previewOpen(const std::filesystem::path& file, std::string* err) {
  if (previewIsFile(file)) return true;
  if (!loadTrack(preview_, file, err)) return false;
  preview_.music.looping = false;
  SetMusicVolume(preview_.music, previewVolume_);
  return true;
}

void AudioManager::previewClose() { unloadTrack(preview_); }

void AudioManager::previewPlay() {
  if (!preview_.loaded) return;
  if (previewLength() > 0 && previewPosition() >= previewLength() - 0.06f) SeekMusicStream(preview_.music, 0.0f);
  if (!IsMusicStreamPlaying(preview_.music)) {
    if (GetMusicTimePlayed(preview_.music) > 0.0f) ResumeMusicStream(preview_.music);
    else PlayMusicStream(preview_.music);
  }
}

void AudioManager::previewPause() {
  if (preview_.loaded) PauseMusicStream(preview_.music);
}

void AudioManager::previewToggle() {
  if (previewPlaying()) previewPause();
  else previewPlay();
}

bool AudioManager::previewPlaying() const { return preview_.loaded && IsMusicStreamPlaying(preview_.music); }

float AudioManager::previewPosition() const { return preview_.loaded ? GetMusicTimePlayed(preview_.music) : 0.0f; }

float AudioManager::previewLength() const { return preview_.loaded ? GetMusicTimeLength(preview_.music) : 0.0f; }

void AudioManager::previewSeek(float seconds) {
  if (!preview_.loaded) return;
  SeekMusicStream(preview_.music, std::clamp(seconds, 0.0f, std::max(0.0f, previewLength() - 0.1f)));
}

void AudioManager::setPreviewVolume(float v) {
  previewVolume_ = std::clamp(v, 0.0f, 1.0f);
  if (preview_.loaded) SetMusicVolume(preview_.music, previewVolume_);
}

}  // namespace rsf
