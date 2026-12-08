#include "audio/MatchAudio.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "audio/AudioManager.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "match/MatchPlayer.hpp"

namespace rsf {

using sfx::MatchLoop;
using sfx::MatchShot;

namespace {

// Bump when the synthesis changes so cached files are rebuilt.
constexpr const char* kCacheTag = "match-audio-v1";

// Synthesized sounds of this session (WAV images): built once (or read
// from the disk cache) and shared by every match.
struct SynthCache {
  std::array<std::vector<unsigned char>, sfx::kMatchLoopCount> loops;
  std::array<std::vector<unsigned char>, sfx::kMatchShotCount> shots;
};
SynthCache& synthCache() {
  static SynthCache c;
  return c;
}

bool isWav(const std::vector<unsigned char>& b) {
  const char* t = audioFileType(b);
  return b.size() > 44 && t && std::string(t) == ".wav";
}

template <class Fn>
std::vector<unsigned char> obtain(const std::filesystem::path& dir, const char* name, Fn synth, float* seconds) {
  std::filesystem::path file = dir.empty() ? std::filesystem::path() : dir / (std::string(name) + ".wav");
  if (!file.empty()) {
    std::vector<unsigned char> b;
    if (readFileBytes(file, b, nullptr) && isWav(b)) return b;
  }
  auto t0 = std::chrono::steady_clock::now();
  std::vector<unsigned char> wav = sfx::encodeWav(synth());
  *seconds += std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
  if (!file.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::string err;
    if (!writeFileBytes(file, wav.data(), wav.size(), &err)) log::warn("Cache de áudio não gravado: %s", err.c_str());
  }
  return wav;
}

int poolSize(MatchShot s) {
  switch (s) {
    case MatchShot::KickPass:
    case MatchShot::Touch:
    case MatchShot::Bounce: return 4;
    case MatchShot::KickShot:
    case MatchShot::Tackle:
    case MatchShot::Applause:
    case MatchShot::Jeers:
    case MatchShot::Groan: return 2;
    default: return 1;
  }
}

bool crowdShot(MatchShot s) { return static_cast<int>(s) >= static_cast<int>(MatchShot::Roar); }

}  // namespace

bool MatchAudio::init(const MatchAudioSetup& setup, std::vector<std::string>* warnings) {
  shutdown();
  setup_ = setup;
  synthSeconds_ = 0.0f;
  if (!IsAudioDeviceReady()) return false;
  SynthCache& c = synthCache();
  std::filesystem::path dir = setup.cacheDir.empty() ? std::filesystem::path() : setup.cacheDir / kCacheTag;
  for (int i = 0; i < sfx::kMatchLoopCount; ++i) {
    auto& slot = c.loops[static_cast<size_t>(i)];
    if (slot.empty())
      slot = obtain(dir, sfx::matchLoopName(static_cast<MatchLoop>(i)),
                    [i] { return sfx::synthesizeLoop(static_cast<MatchLoop>(i), 0x5EED0100u); }, &synthSeconds_);
  }
  for (int i = 0; i < sfx::kMatchShotCount; ++i) {
    auto& slot = c.shots[static_cast<size_t>(i)];
    if (slot.empty())
      slot = obtain(dir, sfx::matchShotName(static_cast<MatchShot>(i)), [i] { return sfx::synthesizeShot(static_cast<MatchShot>(i), 7u); },
                    &synthSeconds_);
  }
  if (synthSeconds_ > 0.0f) log::info("Sons da partida sintetizados em %.2f s.", synthSeconds_);

  for (int i = 0; i < sfx::kMatchShotCount; ++i) {
    const auto& bytes = c.shots[static_cast<size_t>(i)];
    Wave w = LoadWaveFromMemory(".wav", bytes.data(), static_cast<int>(bytes.size()));
    if (w.data == nullptr) continue;
    Pool& p = shots_[static_cast<size_t>(i)];
    p.base = LoadSoundFromWave(w);
    UnloadWave(w);
    if (p.base.stream.buffer == nullptr) continue;
    p.count = std::min<int>(static_cast<int>(p.alias.size()), poolSize(static_cast<MatchShot>(i)) - 1);
    for (int k = 0; k < p.count; ++k) p.alias[static_cast<size_t>(k)] = LoadSoundAlias(p.base);
    p.loaded = true;
  }

  auto synthLoop = [&](MatchLoop l) { openStream(loops_[static_cast<size_t>(l)], c.loops[static_cast<size_t>(l)], true); };
  synthLoop(MatchLoop::CrowdBed);
  synthLoop(MatchLoop::CrowdTension);
  if (setup.homeChant.empty() || !openFile(loops_[static_cast<size_t>(MatchLoop::ChantHome)], setup.homeChant, true, warnings, "cântico do mandante"))
    synthLoop(MatchLoop::ChantHome);
  if (setup.awayChant.empty() || !openFile(loops_[static_cast<size_t>(MatchLoop::ChantAway)], setup.awayChant, true, warnings, "cântico do visitante"))
    synthLoop(MatchLoop::ChantAway);
  if (setup.stadiumAmbience.empty() ||
      !openFile(loops_[static_cast<size_t>(MatchLoop::Ambience)], setup.stadiumAmbience, true, warnings, "ambiente do estádio"))
    synthLoop(MatchLoop::Ambience);
  if (!setup.whistle.empty()) openShot(whistleFile_, setup.whistle, 3, warnings, "apito importado");
  if (!setup.goalEffect.empty()) openShot(goalFx_, setup.goalEffect, 2, warnings, "efeito de gol importado");
  if (!setup.homeAnthem.empty()) openFile(anthem_, setup.homeAnthem, false, warnings, "hino do mandante");
  if (!setup.homeGoal.empty()) openFile(goalSong_[0], setup.homeGoal, false, warnings, "som de gol do mandante");
  if (!setup.awayGoal.empty()) openFile(goalSong_[1], setup.awayGoal, false, warnings, "som de gol do visitante");

  for (Stream& s : loops_) {
    if (!s.loaded) continue;
    SetMusicVolume(s.music, 0.0f);
    PlayMusicStream(s.music);
  }
  chantTimer_ = {22.0f, 9.0f};
  chanting_ = {true, false};
  chantLevel_ = {0.0f, 0.0f};
  ready_ = true;
  return true;
}

bool MatchAudio::openStream(Stream& s, std::vector<unsigned char> bytes, bool loop) {
  closeStream(s);
  const char* type = audioFileType(bytes);
  if (!type) return false;
  s.bytes = std::move(bytes);
  s.music = LoadMusicStreamFromMemory(type, s.bytes.data(), static_cast<int>(s.bytes.size()));
  if (s.music.stream.buffer == nullptr || s.music.frameCount == 0) {
    if (s.music.stream.buffer) UnloadMusicStream(s.music);
    s = Stream{};
    return false;
  }
  s.music.looping = loop;
  s.loop = loop;
  s.loaded = true;
  s.level = 0.0f;
  SetMusicVolume(s.music, 0.0f);
  return true;
}

bool MatchAudio::openFile(Stream& s, const std::filesystem::path& file, bool loop, std::vector<std::string>* warnings, const char* what) {
  std::vector<unsigned char> bytes;
  std::string err;
  if (!readFileBytes(file, bytes, &err)) {
    if (warnings) warnings->push_back(str::fmt("Arquivo de %s não encontrado: usando o som padrão.", what));
    return false;
  }
  if (!openStream(s, std::move(bytes), loop)) {
    if (warnings) warnings->push_back(str::fmt("Não foi possível decodificar o %s: usando o som padrão.", what));
    return false;
  }
  s.imported = true;
  return true;
}

bool MatchAudio::openShot(Pool& p, const std::filesystem::path& file, int voices, std::vector<std::string>* warnings,
                          const char* what) {
  closePool(p);
  std::vector<unsigned char> bytes;
  const char* type = nullptr;
  if (readFileBytes(file, bytes, nullptr)) type = audioFileType(bytes);
  Wave w{};
  if (type) w = LoadWaveFromMemory(type, bytes.data(), static_cast<int>(bytes.size()));
  if (w.data == nullptr || w.frameCount == 0) {
    if (w.data) UnloadWave(w);
    if (warnings) warnings->push_back(str::fmt("Não foi possível usar o %s; usando o som padrão.", what));
    return false;
  }
  // one-shots stay short: long files are cut at 12 s
  unsigned int maxFrames = w.sampleRate * 12u;
  if (w.frameCount > maxFrames) WaveCrop(&w, 0, static_cast<int>(maxFrames));
  p.base = LoadSoundFromWave(w);
  UnloadWave(w);
  if (p.base.stream.buffer == nullptr) {
    p = Pool{};
    return false;
  }
  p.count = std::clamp(voices - 1, 0, static_cast<int>(p.alias.size()));
  for (int k = 0; k < p.count; ++k) p.alias[static_cast<size_t>(k)] = LoadSoundAlias(p.base);
  p.loaded = true;
  return true;
}

void MatchAudio::closePool(Pool& p) {
  if (!p.loaded) return;
  for (int k = 0; k < p.count; ++k) {
    StopSound(p.alias[static_cast<size_t>(k)]);
    UnloadSoundAlias(p.alias[static_cast<size_t>(k)]);
  }
  StopSound(p.base);
  UnloadSound(p.base);
  p = Pool{};
}

void MatchAudio::closeStream(Stream& s) {
  if (s.loaded) {
    StopMusicStream(s.music);
    UnloadMusicStream(s.music);
  }
  s = Stream{};
}

void MatchAudio::shutdown() {
  if (!ready_) return;
  for (Stream& s : loops_) closeStream(s);
  closeStream(anthem_);
  closeStream(goalSong_[0]);
  closeStream(goalSong_[1]);
  for (Pool& p : shots_) closePool(p);
  closePool(whistleFile_);
  closePool(goalFx_);
  whistleQueue_.clear();
  anthemOn_ = false;
  goalPlaying_ = -1;
  suspended_ = false;
  ready_ = false;
}

void MatchAudio::setListener(const Camera3D& cam) { listener_ = cam; }

void MatchAudio::suspend(bool suspended) {
  if (!ready_ || suspended == suspended_) return;
  suspended_ = suspended;
  auto apply = [&](Stream& st) {
    if (!st.loaded) return;
    if (suspended) PauseMusicStream(st.music);
    else ResumeMusicStream(st.music);
  };
  for (Stream& st : loops_) apply(st);
  if (anthemOn_) apply(anthem_);
  if (goalPlaying_ >= 0) apply(goalSong_[goalPlaying_]);
  if (!suspended) return;
  whistleQueue_.clear();
  auto stop = [](Pool& p) {
    if (!p.loaded) return;
    StopSound(p.base);
    for (int k = 0; k < p.count; ++k) StopSound(p.alias[static_cast<size_t>(k)]);
  };
  for (Pool& p : shots_) stop(p);
  stop(whistleFile_);
  stop(goalFx_);
}

float MatchAudio::panOf(Vector3 pos) const {
  float fx = listener_.target.x - listener_.position.x, fz = listener_.target.z - listener_.position.z;
  float len = std::sqrt(fx * fx + fz * fz);
  if (len < 1e-4f) return 0.0f;
  fx /= len;
  fz /= len;
  // right of the view direction (the broadcast camera looks along -Z: right = +X)
  float rx = -fz, rz = fx;
  float x = ((pos.x - listener_.target.x) * rx + (pos.z - listener_.target.z) * rz) / 38.0f;
  return std::clamp(x, -1.0f, 1.0f) * 0.85f;
}

float MatchAudio::distanceGain(Vector3 pos) const {
  float dx = pos.x - listener_.target.x, dz = pos.z - listener_.target.z;
  return std::clamp(1.1f - std::sqrt(dx * dx + dz * dz) / 85.0f, 0.45f, 1.0f);
}

void MatchAudio::play(MatchShot which, float gain, float pan, float pitch) {
  playPool(shots_[static_cast<size_t>(which)], gain, pan, pitch, crowdShot(which));
}

void MatchAudio::playPool(Pool& p, float gain, float pan, float pitch, bool crowd) {
  if (!ready_ || paused_) return;
  if (!p.loaded) return;
  float g = gain * (vol_.muted ? 0.0f : vol_.master) * (crowd ? vol_.crowd : vol_.effects);
  if (g <= 0.002f) return;
  int total = 1 + p.count;
  auto voice = [&](int k) -> Sound& { return k == 0 ? p.base : p.alias[static_cast<size_t>(k - 1)]; };
  int chosen = p.next % total;
  for (int k = 0; k < total; ++k) {
    int idx = (p.next + k) % total;
    if (!IsSoundPlaying(voice(idx))) {
      chosen = idx;
      break;
    }
  }
  p.next = (chosen + 1) % total;
  Sound& s = voice(chosen);
  SetSoundVolume(s, std::clamp(g, 0.0f, 1.0f));
  // raylib: pan 1 = left, 0 = right
  SetSoundPan(s, 0.5f - 0.5f * std::clamp(pan, -1.0f, 1.0f));
  SetSoundPitch(s, pitch);
  PlaySound(s);
  ++played_;
}

void MatchAudio::playAt(MatchShot which, float gain, Vector3 pos, float pitch) {
  play(which, gain * distanceGain(pos), panOf(pos), pitch);
}

void MatchAudio::whistle(MatchShot which) {
  if (!whistleFile_.loaded) {
    play(which, 0.85f, 0.0f);
    return;
  }
  // the imported whistle is blown twice for half time and three times at the end
  playPool(whistleFile_, 0.85f, 0.0f, 1.0f, false);
  if (which == MatchShot::WhistleDouble) whistleQueue_ = {0.42f};
  else if (which == MatchShot::WhistleEnd) whistleQueue_ = {0.42f, 0.84f};
}

void MatchAudio::setAnthem(bool playing) {
  if (!anthem_.loaded) return;
  if (playing && !anthemOn_) {
    SeekMusicStream(anthem_.music, 0.0f);
    PlayMusicStream(anthem_.music);
    anthem_.level = 0.0f;
  }
  anthemOn_ = playing;
}

void MatchAudio::onEvent(const match::MatchEvent& e) {
  if (!ready_) return;
  rng_ = rng_ * 1664525u + 1013904223u;
  float jitter = 0.94f + 0.12f * static_cast<float>(rng_ >> 8) / 16777216.0f;
  using match::EventType;
  using match::KickType;
  switch (e.type) {
    case EventType::Kick: {
      auto k = static_cast<KickType>(e.extra);
      float speed = e.value;
      if (k == KickType::ThrowShort || k == KickType::ThrowLong) break;
      if (k == KickType::Header) playAt(MatchShot::Header, std::clamp(0.35f + speed / 40.0f, 0.3f, 0.9f), e.pos, jitter);
      else if (match::isShot(k) || k == KickType::Clear || k == KickType::GoalKick || k == KickType::Penalty)
        playAt(MatchShot::KickShot, std::clamp(0.45f + speed / 45.0f, 0.4f, 1.0f), e.pos, jitter);
      else playAt(MatchShot::KickPass, std::clamp(0.3f + speed / 50.0f, 0.25f, 0.8f), e.pos, jitter);
      break;
    }
    case EventType::Touch: playAt(MatchShot::Touch, 0.32f, e.pos, jitter); break;
    case EventType::Bounce:
      if (e.value > 1.5f) playAt(MatchShot::Bounce, std::clamp(e.value / 12.0f, 0.08f, 0.5f), e.pos, jitter);
      break;
    case EventType::Post:
    case EventType::Crossbar: playAt(MatchShot::Post, 1.0f, e.pos, jitter); break;
    case EventType::Net: playAt(MatchShot::Net, std::clamp(e.value / 22.0f, 0.4f, 1.0f), e.pos, jitter); break;
    case EventType::OuterNet: playAt(MatchShot::Net, 0.4f, e.pos, jitter); break;
    case EventType::Boards: playAt(MatchShot::Boards, std::clamp(e.value / 20.0f, 0.3f, 0.9f), e.pos, jitter); break;
    case EventType::Save: playAt(e.extra == 0 ? MatchShot::Catch : MatchShot::Parry, 0.9f, e.pos, jitter); break;
    case EventType::Block: playAt(MatchShot::Tackle, 0.6f, e.pos, jitter); break;
    case EventType::Tackle: playAt(MatchShot::Tackle, e.value > 0.5f ? 0.55f : 0.4f, e.pos, jitter); break;
    case EventType::Foul: playAt(MatchShot::Tackle, 0.8f, e.pos, jitter * 0.95f); break;
    case EventType::Whistle: {
      if (e.extra == 200) whistle(MatchShot::WhistleDouble);
      else if (e.extra == 201) whistle(MatchShot::WhistleEnd);
      else if (e.extra < 100) {
        auto rk = static_cast<match::RestartKind>(e.extra);
        if (rk == match::RestartKind::FreeKick || rk == match::RestartKind::IndirectFreeKick || rk == match::RestartKind::Penalty ||
            rk == match::RestartKind::DropBall)
          whistle(MatchShot::WhistleShort);
      }
      break;
    }
    case EventType::Goal: {
      int t = e.team;
      playPool(goalFx_, 0.9f, 0.0f, 1.0f, false);
      if ((t == 0 || t == 1) && goalSong_[t].loaded) {
        if (goalPlaying_ >= 0) StopMusicStream(goalSong_[goalPlaying_].music);
        SeekMusicStream(goalSong_[t].music, 0.0f);
        PlayMusicStream(goalSong_[t].music);
        goalSong_[t].level = 0.0f;
        goalPlaying_ = t;
      }
      break;
    }
    default: break;
  }
}

void MatchAudio::drive(Stream& s, float target, float dt, float rate) {
  if (!s.loaded) return;
  s.level += (target - s.level) * (1.0f - std::exp(-dt / rate));
  SetMusicVolume(s.music, std::clamp(s.level, 0.0f, 1.0f));
}

void MatchAudio::update(float dt, const render::CrowdMoodTracker& c, const std::vector<render::CrowdReaction>& reactions) {
  if (!ready_ || suspended_) return;
  const float master = vol_.muted ? 0.0f : vol_.master;
  const float fillK = 0.35f + 0.65f * std::clamp(setup_.fill, 0.0f, 1.0f);
  const float pres = std::clamp(presentation_, 0.0f, 1.0f);
  const float pauseK = paused_ ? 0.35f : 1.0f;
  const float crowd = vol_.crowd * fillK * pauseK;
  const float awayShare = std::clamp(setup_.awayShare, 0.0f, 0.5f);
  const float homeK = std::clamp((1.0f - awayShare) * 1.1f, 0.2f, 1.0f);
  const float awayK = std::clamp(awayShare * 4.0f, 0.15f, 1.0f);

  // chant cycles: sing for a while, rest, sing again; joy forces singing
  for (int s = 0; s < 2; ++s) {
    chantTimer_[static_cast<size_t>(s)] -= dt;
    if (chantTimer_[static_cast<size_t>(s)] <= 0.0f) {
      chanting_[static_cast<size_t>(s)] = !chanting_[static_cast<size_t>(s)];
      rng_ = rng_ * 1664525u + 1013904223u;
      float u = static_cast<float>(rng_ >> 8) / 16777216.0f;
      chantTimer_[static_cast<size_t>(s)] = chanting_[static_cast<size_t>(s)] ? 18.0f + 22.0f * u : 8.0f + 14.0f * u;
    }
    bool forced = c.joy(s) > 0.3f || pres > 0.3f;
    float want = (chanting_[static_cast<size_t>(s)] || forced) ? 1.0f : 0.0f;
    want *= 1.0f - 0.8f * c.sadness(s);
    chantLevel_[static_cast<size_t>(s)] += (want - chantLevel_[static_cast<size_t>(s)]) * (1.0f - std::exp(-dt / 1.5f));
  }
  float duck = goalPlaying_ >= 0 ? 0.35f : 1.0f;
  if (anthemOn_ && anthem_.loaded) duck = std::min(duck, 0.3f);
  const float tension = std::max(c.tension(0), c.tension(1));
  const float loud = c.loudness();

  float target[sfx::kMatchLoopCount];
  target[static_cast<int>(MatchLoop::CrowdBed)] = crowd * (0.5f + 0.3f * loud + 0.2f * pres);
  target[static_cast<int>(MatchLoop::CrowdTension)] = crowd * std::clamp(tension * 0.95f + pres * 0.35f, 0.0f, 1.0f) * duck;
  target[static_cast<int>(MatchLoop::ChantHome)] =
      crowd * homeK * std::clamp(0.3f + 0.45f * c.joy(0) + 0.2f * pres, 0.0f, 1.0f) * chantLevel_[0] * duck;
  target[static_cast<int>(MatchLoop::ChantAway)] = crowd * awayK * std::clamp(0.35f + 0.5f * c.joy(1), 0.0f, 1.0f) * chantLevel_[1] * duck;
  target[static_cast<int>(MatchLoop::Ambience)] = vol_.ambience * 0.55f;
  // the beds are mixed about 3 dB above their stored level (measured: crowd
  // around -24 dBFS at the default volumes, kicks and roars still below 0 dBFS)
  constexpr float kBedGain = 1.4f;
  for (int i = 0; i < sfx::kMatchLoopCount; ++i) {
    Stream& s = loops_[static_cast<size_t>(i)];
    if (!s.loaded) continue;
    drive(s, master * target[i] * kBedGain, dt);
    if (i == static_cast<int>(MatchLoop::ChantAway)) SetMusicPan(s.music, 0.5f - 0.5f * panOf(setup_.awaySector) * 0.7f);
    UpdateMusicStream(s.music);
  }
  if (anthem_.loaded) {
    drive(anthem_, anthemOn_ ? vol_.music * master : 0.0f, dt, anthemOn_ ? 0.4f : 0.8f);
    if (!anthemOn_ && anthem_.level < 0.003f && IsMusicStreamPlaying(anthem_.music)) StopMusicStream(anthem_.music);
    if (IsMusicStreamPlaying(anthem_.music)) UpdateMusicStream(anthem_.music);
  }
  if (goalPlaying_ >= 0) {
    Stream& g = goalSong_[goalPlaying_];
    drive(g, vol_.music * master * pauseK, dt, 0.25f);
    UpdateMusicStream(g.music);
    if (!IsMusicStreamPlaying(g.music)) goalPlaying_ = -1;
  }

  if (paused_) return;
  for (size_t i = 0; i < whistleQueue_.size();) {
    whistleQueue_[i] -= dt;
    if (whistleQueue_[i] <= 0.0f) {
      playPool(whistleFile_, 0.85f, 0.0f, 1.0f, false);
      whistleQueue_.erase(whistleQueue_.begin() + static_cast<std::ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
  for (const render::CrowdReaction& r : reactions) {
    MatchShot shot = MatchShot::Applause;
    switch (r.kind) {
      case render::CrowdShout::GoalRoar: shot = MatchShot::Roar; break;
      case render::CrowdShout::Groan: shot = MatchShot::Groan; break;
      case render::CrowdShout::Gasp: shot = MatchShot::Gasp; break;
      case render::CrowdShout::Applause: shot = MatchShot::Applause; break;
      case render::CrowdShout::Whistles: shot = MatchShot::Jeers; break;
    }
    float side = r.side == 1 ? awayK : homeK;
    float pan = r.side == 1 ? panOf(setup_.awaySector) * 0.7f : 0.0f;
    play(shot, std::clamp(r.strength, 0.0f, 1.0f) * side * fillK, pan, 1.0f);
  }
}

std::string MatchAudio::describe() const {
  if (!ready_) return "Áudio da partida: sem dispositivo de som";
  int imported = 0;
  for (const Stream& s : loops_) imported += s.imported ? 1 : 0;
  imported += anthem_.imported + goalSong_[0].imported + goalSong_[1].imported + whistleFile_.loaded + goalFx_.loaded;
  return str::fmt("Áudio: %d camadas (%d importadas), cânticos %.0f%%/%.0f%%, %d efeitos tocados", sfx::kMatchLoopCount, imported,
                  chantLevel_[0] * 100.0f, chantLevel_[1] * 100.0f, played_);
}

}  // namespace rsf
