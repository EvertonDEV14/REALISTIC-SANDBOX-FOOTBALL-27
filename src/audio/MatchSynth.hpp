#pragma once
#include <cstdint>
#include <vector>

namespace rsf::sfx {

// Original match sounds synthesized from noise, oscillators and filters at
// load time (no recordings are shipped): stadium beds, two chants, the
// referee's whistle, ball contacts and crowd reactions. A club or stadium
// can replace the beds and chants with imported files.
enum class MatchLoop : uint8_t {
  CrowdBed,      // murmur of the stands (always on)
  CrowdTension,  // rising "ooh/aah" layer for attacks near the box
  ChantHome,     // drums, claps and a sung melody (home supporters)
  ChantAway,     // another rhythm and melody (away supporters)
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
};
inline constexpr int kMatchShotCount = 19;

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

// RIFF/WAVE (16-bit PCM) image of the samples, for streaming from memory.
std::vector<unsigned char> encodeWav(const Pcm& pcm);

}  // namespace rsf::sfx
