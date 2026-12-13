#pragma once
#include <cstdint>
#include <vector>

namespace rsf::sfx {

// Original match sounds synthesized from noise, oscillators and filters at
// load time (no recordings are shipped): stadium beds, the supporters' drum
// sections and chanting, the referee's whistle, ball contacts and crowd
// reactions. Nothing is a melody or a tune: the crowd is many untrained
// voices shouting in rhythm, each at its own pitch, and the drums are played
// by people in the stands (loose timing, the tempo breathing) and heard
// through the stadium. A club or stadium can replace the beds and chants
// with imported files.
enum class MatchLoop : uint8_t {
  CrowdBed,      // murmur of the stands (always on)
  CrowdTension,  // agitated stands: attacks near the box, shots
  ChantHome,     // home supporters: drum section (surdos, bumbos, caixas, repiques), chanting and claps
  ChantAway,     // away supporters: their own drums and chanting
  Ambience,      // wind and the city around the stadium
};
inline constexpr int kMatchLoopCount = 5;

enum class MatchShot : uint8_t {
  WhistleShort,   // restart / foul
  WhistleDouble,  // half time
  WhistleEnd,     // three blasts: full time
  KickPass,
  KickShot,
  Header,
  Touch,
  Bounce,
  Catch,    // goalkeeper holds the ball
  Parry,    // goalkeeper punches / deflects
  Post,     // ball hits the woodwork
  Net,      // ball in the net
  Boards,   // ball hits the advertising boards
  Tackle,
  Roar,     // crowd: goal
  Groan,    // crowd: chance missed
  Gasp,     // crowd: post / crossbar
  Applause,
  Jeers,    // crowd whistling and booing
  Ole,      // crowd: collective "o-lé!" on each pass of a long possession
};
inline constexpr int kMatchShotCount = 20;

struct Pcm {
  int sampleRate = 44100;
  int channels = 1;
  std::vector<int16_t> samples;  // interleaved
  float seconds() const {
    return channels > 0 && sampleRate > 0 ? static_cast<float>(samples.size()) / static_cast<float>(channels * sampleRate) : 0.0f;
  }
};

const char* matchLoopName(MatchLoop l);
const char* matchShotName(MatchShot s);

// Loops are seamless (the tail is cross-faded into the head).
Pcm synthesizeLoop(MatchLoop which, uint32_t seed);
Pcm synthesizeShot(MatchShot which, uint32_t seed);

// Crowd reactions are synthesized in several takes (different seeds), so the
// same reaction is not heard twice in a row; other sounds have one.
int matchShotVariants(MatchShot s);
inline constexpr int kMaxShotVariants = 3;

// Structure of a synthesized chant loop (ChantHome, ChantAway): the drum
// section starts with a repique call and ends with a break, a unison hit and
// a silent gap, where the stream can stop, or start again, without cutting a
// phrase. Computed without rendering audio.
struct ChantLayout {
  float seconds = 0.0f;   // loop length
  float gapStart = 0.0f;  // the silence after the final hit, up to the end
  float bpm = 0.0f;       // nominal tempo (the drummers drift around it)
  int bars = 0;           // 2/4 bars
};
ChantLayout chantLayout(MatchLoop which, uint32_t seed);

// Drum hits of a chant loop (diagnostics and tests): when the hit sounds,
// where the bar grid puts it, which instrument and which of its drummers.
enum class Drum : uint8_t { Surdo1, Surdo2, Surdo3, Bumbo, Caixa, Repique };
struct DrumHit {
  float time = 0.0f, grid = 0.0f;
  Drum drum = Drum::Surdo1;
  uint8_t drummer = 0;
  float gain = 0.0f;
};
std::vector<DrumHit> chantDrumHits(MatchLoop which, uint32_t seed);

// RIFF/WAVE (16-bit PCM) image of the samples, for streaming from memory.
std::vector<unsigned char> encodeWav(const Pcm& pcm);

}  // namespace rsf::sfx
