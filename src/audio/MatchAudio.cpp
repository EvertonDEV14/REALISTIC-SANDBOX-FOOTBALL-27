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
constexpr const char* kCacheTag = "match-audio-v2";
constexpr uint32_t kLoopSeed = 0x5EED0100u;

// Synthesized sounds of this session (WAV images): built once (or read
// from the disk cache) and shared by every match.
struct SynthCache {
  std::array<std::vector<unsigned char>, sfx::kMatchLoopCount> loops;
  std::array<std::array<std::vector<unsigned char>, sfx::kMaxShotVariants>, sfx::kMatchShotCount> shots;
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

bool crowdShot(MatchShot s) { return static_cast<int>(s) >= static_cast<int>(MatchShot::Roar); }

int poolSize(MatchShot s) {
  switch (s) {
    case MatchShot::KickPass:
    case MatchShot::Touch:
    case MatchShot::Bounce: return 4;
    case MatchShot::KickShot:
    case MatchShot::Tackle: return 2;
    default: return crowdShot(s) ? 2 : 1;  // a take of a crowd reaction may still ring when the other side uses it
  }
}

MatchLoop chantOf(int side) { return side == 1 ? MatchLoop::ChantAway : MatchLoop::ChantHome; }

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
                    [i] { return sfx::synthesizeLoop(static_cast<MatchLoop>(i), kLoopSeed); }, &synthSeconds_);
  }
  for (int i = 0; i < sfx::kMatchShotCount; ++i) {
    auto which = static_cast<MatchShot>(i);
    for (int v = 0; v < sfx::matchShotVariants(which); ++v) {
      auto& slot = c.shots[static_cast<size_t>(i)][static_cast<size_t>(v)];
      if (!slot.empty()) continue;
      std::string name = sfx::matchShotName(which);
      if (v > 0) name += "-" + std::to_string(v + 1);
      uint32_t seed = 7u + 101u * static_cast<uint32_t>(v);  // every take of a reaction is another crowd
      slot = obtain(dir, name.c_str(), [which, seed] { return sfx::synthesizeShot(which, seed); }, &synthSeconds_);
    }
  }
  if (synthSeconds_ > 0.0f) log::info("Sons da partida sintetizados em %.2f s.", synthSeconds_);

  std::array<float, sfx::kMatchShotCount> shotSeconds{};
  std::array<int, sfx::kMatchShotCount> variants{};
  for (int i = 0; i < sfx::kMatchShotCount; ++i) {
    for (int v = 0; v < sfx::kMaxShotVariants; ++v) {
      const auto& bytes = c.shots[static_cast<size_t>(i)][static_cast<size_t>(v)];
      if (bytes.empty()) break;
      Wave w = LoadWaveFromMemory(".wav", bytes.data(), static_cast<int>(bytes.size()));
      if (w.data == nullptr) break;
      float seconds = w.sampleRate ? static_cast<float>(w.frameCount) / static_cast<float>(w.sampleRate) : 0.0f;
      Pool& p = shots_[static_cast<size_t>(i)][static_cast<size_t>(v)];
      p.base = LoadSoundFromWave(w);
      UnloadWave(w);
      if (p.base.stream.buffer == nullptr) break;
      p.count = std::min<int>(static_cast<int>(p.alias.size()), poolSize(static_cast<MatchShot>(i)) - 1);
      for (int k = 0; k < p.count; ++k) p.alias[static_cast<size_t>(k)] = LoadSoundAlias(p.base);
      p.loaded = true;
      shotSeconds[static_cast<size_t>(i)] = std::max(shotSeconds[static_cast<size_t>(i)], seconds);
      variants[static_cast<size_t>(i)] = v + 1;
    }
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

  // A synthesized chant is a song of the drum section: the director starts
  // it from its call and stops it in its final silence. A recording keeps
  // looping (its level follows the director).
  std::array<ChantTrack, 2> tracks;
  for (int s = 0; s < 2; ++s) {
    const Stream& st = loops_[static_cast<size_t>(chantOf(s))];
    ChantTrack& t = tracks[static_cast<size_t>(s)];
    t.loaded = st.loaded;
    if (!st.loaded || st.imported) continue;
    sfx::ChantLayout lay = sfx::chantLayout(chantOf(s), kLoopSeed);
    float seconds = st.music.stream.sampleRate ? static_cast<float>(st.music.frameCount) / static_cast<float>(st.music.stream.sampleRate) : 0.0f;
    t.song = lay.seconds > 0.0f && std::fabs(seconds - lay.seconds) < 0.05f;  // the stream is the song the layout describes
    t.seconds = seconds;
    t.gapStart = lay.gapStart;
  }
  for (int i = 0; i < sfx::kMatchLoopCount; ++i) {
    Stream& s = loops_[static_cast<size_t>(i)];
    if (!s.loaded) continue;
    SetMusicVolume(s.music, 0.0f);
    bool song = (i == static_cast<int>(MatchLoop::ChantHome) && tracks[0].song) || (i == static_cast<int>(MatchLoop::ChantAway) && tracks[1].song);
    if (!song) PlayMusicStream(s.music);
  }
  director_.reset(tracks, shotSeconds, variants, 0x2545F491u);
  cues_.clear();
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
  cues_.clear();
  for (Stream& s : loops_) closeStream(s);
  closeStream(anthem_);
  closeStream(goalSong_[0]);
  closeStream(goalSong_[1]);
  for (auto& takes : shots_)
    for (Pool& p : takes) closePool(p);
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
  cues_.clear();
  auto stop = [](Pool& p) {
    if (!p.loaded) return;
    StopSound(p.base);
    for (int k = 0; k < p.count; ++k) StopSound(p.alias[static_cast<size_t>(k)]);
  };
  for (auto& takes : shots_)
    for (Pool& p : takes) stop(p);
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
  playPool(shots_[static_cast<size_t>(which)][0], gain, pan, pitch, crowdShot(which));
}

Sound* MatchAudio::playPool(Pool& p, float gain, float pan, float pitch, bool crowd) {
  if (!ready_ || paused_) return nullptr;
  if (!p.loaded) return nullptr;
  float g = gain * (vol_.muted ? 0.0f : vol_.master) * (crowd ? vol_.crowd : vol_.effects);
  if (g <= 0.002f) return nullptr;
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
  return &s;
}

void MatchAudio::startCue(const CrowdCue& cue, float sideGain, float pan) {
  if (cue.shot >= static_cast<MatchShot>(sfx::kMatchShotCount) || cue.variant < 0 || cue.variant >= sfx::kMaxShotVariants) return;
  float gain = std::clamp(cue.gain, 0.0f, 1.0f) * sideGain;
  Sound* s = playPool(shots_[static_cast<size_t>(cue.shot)][static_cast<size_t>(cue.variant)], gain, pan, cue.pitch, true);
  if (!s) return;
  // a voice taken over by this cue no longer belongs to an older one
  cues_.erase(std::remove_if(cues_.begin(), cues_.end(), [s](const ActiveCue& a) { return a.sound == s; }), cues_.end());
  cues_.push_back({cue.id, s, gain});
}

void MatchAudio::updateCues() {
  const float master = vol_.muted ? 0.0f : vol_.master;
  for (size_t i = 0; i < cues_.size();) {
    ActiveCue& a = cues_[i];
    float fade = director_.cueFade(a.id);
    if (fade <= 0.001f || !IsSoundPlaying(*a.sound)) {
      if (fade <= 0.001f) StopSound(*a.sound);  // faded out under a more important reaction
      cues_.erase(cues_.begin() + static_cast<std::ptrdiff_t>(i));
      continue;
    }
    SetSoundVolume(*a.sound, std::clamp(a.gain * master * vol_.crowd * fade, 0.0f, 1.0f));
    ++i;
  }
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

BallSound ballSound(const match::MatchEvent& e) {
  using match::EventType;
  using match::KickType;
  using match::TouchKind;
  switch (e.type) {
    case EventType::Kick: {
      auto k = static_cast<KickType>(e.extra);
      float speed = e.value;
      if (k == KickType::ThrowShort || k == KickType::ThrowLong) return {};  // thrown: no foot on the ball
      if (k == KickType::Header) return {MatchShot::Header, std::clamp(0.35f + speed / 40.0f, 0.3f, 0.9f)};
      if (match::isShot(k) || k == KickType::Clear || k == KickType::GoalKick || k == KickType::Penalty)
        return {MatchShot::KickShot, std::clamp(0.45f + speed / 45.0f, 0.4f, 1.0f)};
      return {MatchShot::KickPass, std::clamp(0.3f + speed / 50.0f, 0.25f, 0.8f)};
    }
    case EventType::Touch:
      switch (static_cast<TouchKind>(e.extra)) {
        case TouchKind::Control:
        case TouchKind::Deflect:
        case TouchKind::Tackle: return {MatchShot::Touch, 0.32f};
        // the keeper's hands on a ball that was not a shot (a cross, a loose ball)
        case TouchKind::Catch: return {MatchShot::Catch, std::clamp(0.3f + e.value / 35.0f, 0.3f, 0.8f)};
        case TouchKind::Parry: return {MatchShot::Parry, std::clamp(0.3f + e.value / 35.0f, 0.3f, 0.8f)};
        // Kick, Save and Block make the sound of these contacts
        case TouchKind::Strike:
        case TouchKind::Save:
        case TouchKind::Block: return {};
      }
      return {};
    case EventType::Bounce:
      if (e.value > 1.5f) return {MatchShot::Bounce, std::clamp(e.value / 12.0f, 0.08f, 0.5f)};
      return {};
    case EventType::Post:
    case EventType::Crossbar: return {MatchShot::Post, 1.0f};
    case EventType::Net: return {MatchShot::Net, std::clamp(e.value / 22.0f, 0.4f, 1.0f)};
    case EventType::OuterNet: return {MatchShot::Net, 0.4f};
    case EventType::Boards: return {MatchShot::Boards, std::clamp(e.value / 20.0f, 0.3f, 0.9f)};
    case EventType::Save: return {e.extra == 0 ? MatchShot::Catch : MatchShot::Parry, 0.9f};
    case EventType::Block: return {MatchShot::Tackle, 0.6f};
    case EventType::Tackle: return {MatchShot::Tackle, e.value > 0.5f ? 0.55f : 0.4f};
    default: return {};
  }
}

void MatchAudio::onEvent(const match::MatchEvent& e) {
  if (!ready_) return;
  rng_ = rng_ * 1664525u + 1013904223u;
  float jitter = 0.94f + 0.12f * static_cast<float>(rng_ >> 8) / 16777216.0f;
  using match::EventType;
  BallSound ball = ballSound(e);
  if (ball.gain > 0.0f) {
    playAt(ball.shot, ball.gain, e.pos, jitter);
    return;
  }
  switch (e.type) {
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

  CrowdFeel feel;
  for (int s = 0; s < 2; ++s) {
    feel.tension[static_cast<size_t>(s)] = c.tension(s);
    feel.pulse[static_cast<size_t>(s)] = c.pulse(s);
    feel.joy[static_cast<size_t>(s)] = c.joy(s);
    feel.sadness[static_cast<size_t>(s)] = c.sadness(s);
  }
  feel.presentation = pres;
  std::array<float, 2> chantPos{};
  for (int s = 0; s < 2; ++s) {
    const Stream& st = loops_[static_cast<size_t>(chantOf(s))];
    if (st.loaded && IsMusicStreamPlaying(st.music)) chantPos[static_cast<size_t>(s)] = GetMusicTimePlayed(st.music);
  }
  director_.update(dt, feel, chantPos);
  const CrowdLevels& lv = director_.levels();

  float duck = goalPlaying_ >= 0 ? 0.35f : 1.0f;
  if (anthemOn_ && anthem_.loaded) duck = std::min(duck, 0.3f);
  float target[sfx::kMatchLoopCount];
  target[static_cast<int>(MatchLoop::CrowdBed)] = crowd * lv.bed;
  target[static_cast<int>(MatchLoop::CrowdTension)] = crowd * lv.agitation * duck;
  target[static_cast<int>(MatchLoop::ChantHome)] = crowd * homeK * lv.chant[0] * duck;
  target[static_cast<int>(MatchLoop::ChantAway)] = crowd * awayK * lv.chant[1] * duck;
  target[static_cast<int>(MatchLoop::Ambience)] = vol_.ambience * 0.55f;
  // the beds are mixed about 3 dB above their stored level (measured: crowd
  // around -24 dBFS at the default volumes, kicks and roars still below 0 dBFS)
  constexpr float kBedGain = 1.4f;
  for (int i = 0; i < sfx::kMatchLoopCount; ++i) {
    Stream& s = loops_[static_cast<size_t>(i)];
    if (!s.loaded) continue;
    const float want = master * target[i] * kBedGain;
    const bool chant = i == static_cast<int>(MatchLoop::ChantHome) || i == static_cast<int>(MatchLoop::ChantAway);
    if (chant) {
      const int side = i == static_cast<int>(MatchLoop::ChantAway) ? 1 : 0;
      if (director_.takeChantStart(side)) {
        // a song of the drum section starts from its call, at once
        StopMusicStream(s.music);
        PlayMusicStream(s.music);
        s.level = want;
        SetMusicVolume(s.music, std::clamp(want, 0.0f, 1.0f));
      } else if (!director_.chantRunning(side) && IsMusicStreamPlaying(s.music) && s.level < 0.002f) {
        StopMusicStream(s.music);  // stopped in its silence: the next song starts from its call
      }
    }
    // the crowd layers come already smoothed by the director
    drive(s, want, dt, i == static_cast<int>(MatchLoop::Ambience) ? 0.35f : 0.06f);
    if (i == static_cast<int>(MatchLoop::ChantAway)) SetMusicPan(s.music, 0.5f - 0.5f * panOf(setup_.awaySector) * 0.7f);
    if (IsMusicStreamPlaying(s.music)) UpdateMusicStream(s.music);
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

  if (!paused_) {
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
      std::optional<CrowdCue> cue = director_.react(r);
      if (!cue) continue;
      float side = cue->side == 1 ? awayK : homeK;
      float pan = cue->side == 1 ? panOf(setup_.awaySector) * 0.7f : 0.0f;
      startCue(*cue, side * fillK, pan);
    }
  }
  updateCues();
}

std::string MatchAudio::describe() const {
  if (!ready_) return "Áudio da partida: sem dispositivo de som";
  int imported = 0;
  for (const Stream& s : loops_) imported += s.imported ? 1 : 0;
  imported += anthem_.imported + goalSong_[0].imported + goalSong_[1].imported + whistleFile_.loaded + goalFx_.loaded;
  const CrowdLevels& lv = director_.levels();
  return str::fmt("Áudio: %d camadas (%d importadas), %s (%.0f%%/%.0f%%), %d efeitos tocados", sfx::kMatchLoopCount, imported,
                  director_.describe().c_str(), lv.chant[0] * 100.0f, lv.chant[1] * 100.0f, played_);
}

}  // namespace rsf
