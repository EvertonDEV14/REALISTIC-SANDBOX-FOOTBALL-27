#include "matchday/Cinematics.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "match/BallHold.hpp"
#include "matchday/ClearShot.hpp"
#include "raymath.h"

namespace rsf::matchday {

using match::Body;
using match::Ceremony;
using match::CeremonyKind;
using match::ClashStage;
using match::EventType;
using match::KickType;
using match::Match;
using match::MatchEvent;
using match::Phase;
using match::PrepStage;
using match::RestartKind;
using match::RestartState;
using match::kBoardsBehind;
using match::kGoalHalfWidth;
using match::kHalfLength;
using match::kHalfWidth;

CinematicLevel cinematicLevelFromKey(const std::string& key) {
  if (key == "off") return CinematicLevel::Off;
  if (key == "essential") return CinematicLevel::Essential;
  return CinematicLevel::Full;
}

ReplayLevel replayLevelFromKey(const std::string& key) {
  if (key == "off") return ReplayLevel::Off;
  if (key == "goals") return ReplayLevel::Goals;
  return ReplayLevel::GoalsAndFouls;
}

ExtendedLevel extendedLevelFromKey(const std::string& key) {
  if (key == "off") return ExtendedLevel::Off;
  if (key == "always") return ExtendedLevel::Always;
  return ExtendedLevel::Important;
}

const char* sceneKindLabel(SceneKind k) {
  switch (k) {
    case SceneKind::Card: return "Cartão";
    case SceneKind::FoulReplay: return "Replay da falta";
    case SceneKind::Goal: return "Comemoração do gol";
    case SceneKind::GoalReplay: return "Replay do gol";
    case SceneKind::Miss: return "Chance perdida";
    case SceneKind::CornerPrep: return "Preparação do escanteio";
    case SceneKind::ThrowInPrep: return "Preparação do lateral";
    case SceneKind::GoalKickPrep: return "Preparação do tiro de meta";
    case SceneKind::PenaltyPrep: return "Preparação do pênalti";
    case SceneKind::FreeKickPrep: return "Preparação da falta";
    case SceneKind::PenaltyProtest: return "Reclamação do pênalti";
    default: return "Jogo";
  }
}

const char* cineShotLabel(CineShot s) {
  switch (s) {
    case CineShot::CardTwoShot: return "Árbitro e jogador";
    case CineShot::CardShown: return "O cartão";
    case CineShot::CardReaction: return "A reação";
    case CineShot::CardWalkAway: return "De volta ao lugar";
    case CineShot::CardSentOff: return "Expulso: deixando o campo";
    case CineShot::GoalScorer: return "O autor do gol";
    case CineShot::GoalRun: return "A corrida do autor do gol";
    case CineShot::GoalTeammates: return "Os companheiros";
    case CineShot::GoalCrowd: return "A torcida";
    case CineShot::ReplayBroadcast: return "Câmera principal";
    case CineShot::ReplayBehindGoal: return "Câmera atrás do gol";
    case CineShot::ReplaySide: return "Câmera lateral";
    case CineShot::ReplayCloseUp: return "Close no lance";
    case CineShot::ReplayCinematic: return "Câmera cinematográfica";
    case CineShot::ReplayReverse: return "Ângulo invertido";
    case CineShot::MissReaction: return "A reação";
    case CineShot::MissDecisive: return "A chance decisiva";
    case CineShot::PrepTaker: return "O cobrador";
    case CineShot::PrepPlacing: return "Ajeitando a bola";
    case CineShot::PrepStepBack: return "Voltando para a corrida";
    case CineShot::PrepKeeper: return "O goleiro";
    case CineShot::PrepBall: return "A bola na marca";
    case CineShot::PrepPickUp: return "A bola nas mãos";
    case CineShot::FoulDown: return "A falta";
    case CineShot::PrepWall: return "A barreira";
    case CineShot::ProtestAward: return "Pênalti marcado";
    case CineShot::ProtestGroup: return "A reclamação";
    case CineShot::ProtestReaction: return "Inconformado";
    case CineShot::ProtestWalkAway: return "O árbitro mantém a decisão";
    case CineShot::PrepAdjust: return "Ajeitando-se na bola";
    case CineShot::PrepTension: return "Cobrador e goleiro";
    case CineShot::PrepSignal: return "O braço levantado";
    case CineShot::GoalConceded: return "Quem sofreu o gol";
    case CineShot::PrepBox: return "A área";
    case CineShot::PrepGoalView: return "A barreira vista do gol";
    case CineShot::ClashArrives: return "Vem tirar satisfação";
    case CineShot::ClashPair: return "Frente a frente";
    case CineShot::ClashGrip: return "Agarrados pela camisa";
    case CineShot::ClashParted: return "O árbitro separa os dois";
    default: return "";
  }
}

const char* cineShotKey(CineShot s) {
  switch (s) {
    case CineShot::CardTwoShot: return "card-two";
    case CineShot::CardShown: return "card-shown";
    case CineShot::CardReaction: return "card-reaction";
    case CineShot::CardWalkAway: return "card-walk";
    case CineShot::CardSentOff: return "card-sentoff";
    case CineShot::GoalScorer: return "goal-scorer";
    case CineShot::GoalRun: return "goal-run";
    case CineShot::GoalTeammates: return "goal-mates";
    case CineShot::GoalCrowd: return "goal-crowd";
    case CineShot::ReplayBroadcast: return "replay-broadcast";
    case CineShot::ReplayBehindGoal: return "replay-behind";
    case CineShot::ReplaySide: return "replay-side";
    case CineShot::ReplayCloseUp: return "replay-close";
    case CineShot::ReplayCinematic: return "replay-cinematic";
    case CineShot::ReplayReverse: return "replay-reverse";
    case CineShot::MissReaction: return "miss";
    case CineShot::MissDecisive: return "miss-decisive";
    case CineShot::PrepTaker: return "prep-taker";
    case CineShot::PrepPlacing: return "prep-placing";
    case CineShot::PrepStepBack: return "prep-stepback";
    case CineShot::PrepKeeper: return "prep-keeper";
    case CineShot::PrepBall: return "prep-ball";
    case CineShot::PrepPickUp: return "prep-pickup";
    case CineShot::FoulDown: return "foul-down";
    case CineShot::PrepWall: return "prep-wall";
    case CineShot::ProtestAward: return "protest-award";
    case CineShot::ProtestGroup: return "protest-group";
    case CineShot::ProtestReaction: return "protest-reaction";
    case CineShot::ProtestWalkAway: return "protest-walk";
    case CineShot::PrepAdjust: return "prep-adjust";
    case CineShot::PrepTension: return "prep-tension";
    case CineShot::PrepSignal: return "prep-signal";
    case CineShot::GoalConceded: return "goal-conceded";
    case CineShot::PrepBox: return "prep-box";
    case CineShot::PrepGoalView: return "prep-goalview";
    case CineShot::ClashArrives: return "clash-arrives";
    case CineShot::ClashPair: return "clash-pair";
    case CineShot::ClashGrip: return "clash-grip";
    case CineShot::ClashParted: return "clash-parted";
    default: return "";
  }
}

namespace {

// the replays' transition: rising over the screen, holding it (the logo),
// clearing; the way back is the same
constexpr float kWipeIn = 0.45f;
constexpr float kWipeHold = 0.4f;
constexpr float kWipeClear = 0.4f;
constexpr float kSettleMax = 0.6f;  // the kick-off is set behind the transition within this
// the moments kept for the replays (seconds of match before and after)
// (kComeIn: of it before the first picture, for everybody to come into it
// already moving)
constexpr float kComeIn = 0.6f;
constexpr float kFoulBefore = 2.0f + kComeIn, kFoulAfter = 1.0f;
constexpr float kGoalBefore = 7.0f + kComeIn, kGoalAfter = 1.8f;
constexpr float kCardShownFor = 1.35f;  // the card held up on the screen at least this long (s)
// A confrontation before the card: the match camera keeps the foul itself
// this long, then each shot has at least its moment (s).
constexpr float kClashFrom = 0.45f, kClashShotMin = 1.1f;
// The referee this near him a second after the scene begins (m): the card is
// out in a moment, the scene begins with it.
constexpr float kByHim = 2.9f;
// The one sent off with so little way left to walk (m): no new shot for it.
constexpr float kExitWayLeast = 5.0f;
// a foul again: the offender in the picture while no farther than this from
// the one brought down (the main camera; the nearer ones), and the ball (m)
constexpr float kFoulWide = 18.0f, kFoulApart = 11.0f, kFoulBall = 4.0f;
// a card is replayed only if it was given for this foul (not long after it)
constexpr float kFoulCardWindow = 25.0f;
// a free kick's scene shows the player brought down only if it starts this
// soon after the foul (after a card and its replay he is long back on his feet)
constexpr float kFoulFresh = 1.0f;
constexpr float kFoulDownShot = 2.0f;  // how long he is shown on the grass (the fall, getting up)
constexpr float kWallShot = 1.8f;      // the wall is shown at least this long (the kick waits for it)
// A set piece's preparation: no shot is cut away from before it has had its
// moment (the engine's stages can follow each other within a fraction of a
// second: a cut on each would flash by)
constexpr float kPrepShotMin = 1.0f;     // the taker going to the ball
constexpr float kPlacingShotMin = 1.4f;  // the ball put down: his hands, then it resting on the spot
// (a corner's and a penalty's: shorter, the steps back follow at once)
constexpr float kCornerPlacingShot = 1.2f, kPenaltyPlacingShot = 1.1f;
constexpr float kCornerBallShot = 1.2f;  // a corner: the ball in the arc as he gets to it
// A corner's scene opens on the taker already by the flag (item 6.3 of the
// official Etapa 3): until he is this close to the ball the match camera
// shows him going there
constexpr float kCornerNear = 3.5f;
constexpr float kSignalShot = 1.1f;   // a corner: the arm raised, on the screen at least this long
constexpr float kPickUpShot = 1.1f;   // the ball picked up and carried
constexpr float kAdjustShot = 1.0f;   // a penalty: him squaring up over the ball
constexpr float kComesDown = 0.75f;   // m: the ball put down is in the shot of the spot from here on
constexpr float kRoundFirst = 0.9f, kRoundHim = 0.75f;  // rad, rad/s: how the camera gets round him with the ball
constexpr float kKeeperShot = 1.4f;   // a penalty: the keeper on his line
constexpr float kTensionShot = 1.8f;  // a penalty: the taker and the keeper, the wait
// a penalty contested (item 6.2): the award, the group round the referee,
// one of them close, the referee walking away
constexpr float kProtestGroupAt = 1.2f;
constexpr float kProtestShotMin = 1.2f;
// The extended scenes (item 6.5 of the official Etapa 3): what each adds,
// never much (the match is not to become slow).
constexpr float kGoalLonger = 1.6f;      // a goal: the celebration this much longer (the fans held on screen)
constexpr float kConcededAt = 1.0f;      // ... the cut to the beaten side, this far into it (as they react)
constexpr float kConcededShot = 1.7f;    // ... and for this long, then back to the scorer
constexpr float kCrowdShot = 3.0f, kCrowdShotLong = 4.2f;  // the fans
// The teammates round the scorer are shown once the first of them is this
// close to him (m), or this long into the celebration at the latest (s).
constexpr float kMatesNear = 3.2f, kMatesWait = 5.0f;
constexpr float kHugWait = 2.8f;         // ... and for one of them to go into his arms, this long into it at the latest
constexpr float kMatesShot = 2.8f;       // ... and for this long
constexpr float kBoxShot = 1.8f;         // a corner: the box waiting for it (the kick waits)
constexpr float kGoalViewShot = 1.8f;    // a free kick at goal: the wall from the goal (the kick waits)
// what makes a moment important (CinematicDirector::extendedFor)
constexpr float kLateMinute = 75.0f;     // the last quarter of an hour
constexpr float kLateGoalMinute = 70.0f; // a goal that levels it or puts a side ahead

Vector3 v3(Vector2 g, float h) { return Vector3{g.x, h, g.y}; }
Vector2 g2(Vector3 p) { return Vector2{p.x, p.z}; }
Vector2 add(Vector2 a, Vector2 b) { return Vector2{a.x + b.x, a.y + b.y}; }
Vector2 sub(Vector2 a, Vector2 b) { return Vector2{a.x - b.x, a.y - b.y}; }
Vector2 mul(Vector2 a, float k) { return Vector2{a.x * k, a.y * k}; }
Vector2 mid(Vector2 a, Vector2 b) { return Vector2{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}; }
Vector2 unit(Vector2 v, Vector2 fallback) {
  float l = match::len(v);
  return l > 1e-3f ? Vector2{v.x / l, v.y / l} : fallback;
}
// perpendicular to d, on the side of the main camera (+Z) when it is not along the pitch
Vector2 sideOf(Vector2 d) {
  Vector2 n{-d.y, d.x};
  if (n.y < 0.0f || (std::fabs(n.y) < 1e-3f && n.x < 0.0f)) n = Vector2{-n.x, -n.y};
  return n;
}
bool onPitch(Vector2 p) { return std::fabs(p.x) < kHalfLength + 0.4f && std::fabs(p.y) < kHalfWidth + 0.4f; }
// The camera at `want` metres from `centre`, square to `along`, on the side
// with more room inside the boards (the main camera's side when equal).
Vector2 roomySide(Vector2 centre, Vector2 along, float want) {
  Vector2 n = sideOf(along);
  Vector2 a = insideBoards(add(centre, mul(n, want))), b = insideBoards(sub(centre, mul(n, want)));
  return match::dist(a, centre) + 1.0f >= match::dist(b, centre) ? a : b;
}
// Vertical field of view (degrees) that shows `halfWidth` metres either side
// of a subject `distance` away on a screen `aspect` wide.
float fovToFit(float halfWidth, float distance, float aspect, float lo, float hi) {
  float v = 2.0f * std::atan(halfWidth / (std::max(0.5f, distance) * std::max(0.5f, aspect))) * RAD2DEG;
  return match::clampf(v, lo, hi);
}
// ... that shows `halfHeight` metres above and below it.
float fovForHeight(float halfHeight, float distance, float lo, float hi) {
  return match::clampf(2.0f * std::atan(halfHeight / std::max(0.5f, distance)) * RAD2DEG, lo, hi);
}

// What a camera at `pos` must keep in the picture (a replay: the ball, the
// striker, the keeper...): aimed so that all of them are inside, centred,
// with `margin` (a fraction) to spare, the vertical field of view (degrees)
// between `lo` and `hi` (wider than `hi`: the middle of them in the middle).
// `clear`: the part of the picture's height the black bars leave free
// (CinematicDirector::clearHeight), which is where they must be.
struct Framing {
  Vector3 target{};
  float fov = 30.0f;
  float need = 0.0f;  // the field of view all of them need (degrees)
};
Framing frameAllOf(Vector3 pos, const Vector3* pts, int n, float aspect, float margin, float lo, float hi, float clear);
// The same, the first point (the ball) always in: when they do not all fit
// within `hi`, those farthest from it are left out first.
Framing frameAll(Vector3 pos, const Vector3* pts, int n, float aspect, float margin, float lo, float hi, float clear = 1.0f) {
  Framing f = frameAllOf(pos, pts, n, aspect, margin, lo, hi, clear);
  if (f.need <= hi || n <= 1) return f;
  Vector3 kept[8];
  int m = std::min(n, 8);
  for (int i = 0; i < m; ++i) kept[i] = pts[i];
  while (m > 1 && f.need > hi) {
    int far = 1;
    for (int i = 2; i < m; ++i)
      if (Vector3Distance(kept[i], kept[0]) > Vector3Distance(kept[far], kept[0])) far = i;
    kept[far] = kept[--m];
    f = frameAllOf(pos, kept, m, aspect, margin, lo, hi, clear);
  }
  return f;
}
Framing frameAllOf(Vector3 pos, const Vector3* pts, int n, float aspect, float margin, float lo, float hi, float clear) {
  Framing f;
  if (n <= 0) return f;
  Vector3 c{0.0f, 0.0f, 0.0f};
  for (int i = 0; i < n; ++i) c = Vector3Add(c, pts[i]);
  c = Vector3Scale(c, 1.0f / static_cast<float>(n));
  Vector3 fw = Vector3Subtract(c, pos);
  const float dist = Vector3Length(fw);
  if (dist < 0.3f) {
    f.target = c;
    f.fov = hi;
    return f;
  }
  fw = Vector3Scale(fw, 1.0f / dist);
  Vector3 rt = Vector3CrossProduct(fw, Vector3{0.0f, 1.0f, 0.0f});
  if (Vector3Length(rt) < 1e-4f) rt = Vector3{1.0f, 0.0f, 0.0f};
  rt = Vector3Normalize(rt);
  const Vector3 up = Vector3CrossProduct(rt, fw);
  // where each one is on the screen through the middle (tangents)
  float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
  for (int i = 0; i < n; ++i) {
    Vector3 v = Vector3Subtract(pts[i], pos);
    float z = std::max(0.5f, Vector3DotProduct(v, fw));
    float x = Vector3DotProduct(v, rt) / z, y = Vector3DotProduct(v, up) / z;
    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
  }
  // centred on them, wide enough for them
  Vector3 dir = Vector3Normalize(Vector3Add(fw, Vector3Add(Vector3Scale(rt, 0.5f * (x0 + x1)), Vector3Scale(up, 0.5f * (y0 + y1)))));
  f.target = Vector3Add(pos, Vector3Scale(dir, dist));
  const float half = std::max(0.5f * (y1 - y0) / std::max(0.5f, clear), 0.5f * (x1 - x0) / std::max(0.5f, aspect)) * (1.0f + margin);
  f.need = 2.0f * std::atan(half) * RAD2DEG;
  f.fov = match::clampf(f.need, lo, hi);
  return f;
}

uint32_t mix(uint32_t h) {
  h ^= h >> 16;
  h *= 0x7feb352dU;
  h ^= h >> 15;
  h *= 0x846ca68bU;
  h ^= h >> 16;
  return h;
}
float hash01(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = mix(a * 0x9E3779B9U ^ mix(b + 0x632BE5ABU) ^ mix(c * 0x85EBCA6BU + 1U));
  return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}
// a hand-held camera: a small, slow wander (metres)
Vector3 handheld(float t, float amount) {
  return Vector3{amount * (std::sin(t * 1.7f) * 0.6f + std::sin(t * 4.3f + 1.0f) * 0.25f),
                 amount * (std::sin(t * 2.3f + 0.5f) * 0.4f + std::sin(t * 5.1f) * 0.15f),
                 amount * (std::cos(t * 1.3f + 2.0f) * 0.6f + std::sin(t * 3.7f) * 0.2f)};
}

bool prepStage(PrepStage s) { return match::preparingStage(s); }
Vector2 facingDir(const Body& b) { return Vector2{std::cos(b.facing), std::sin(b.facing)}; }

// How many people stand in the way of a camera at `cam` looking at
// `subject` (between the two, within `width` of the line): who would hide
// him. `skip` (a player) and the referee when `skipRef` are not counted,
// nor anybody standing where the subject is.
int blockers(Vector2 cam, Vector2 subject, const render::SceneFrame& live, int skip, bool skipRef, float width = 0.6f) {
  std::array<Vector2, render::kScenePlayers + render::kSceneOfficials> people;
  size_t n = 0;
  for (int i = 0; i < render::kScenePlayers; ++i)
    if (live.active[static_cast<size_t>(i)] && i != skip) people[n++] = live.players[static_cast<size_t>(i)].pos;
  if (live.officialsVisible)
    for (int i = skipRef ? 1 : 0; i < render::kSceneOfficials; ++i) people[n++] = live.officials[static_cast<size_t>(i)].pos;
  return matchday::blockers(cam, subject, std::span<const Vector2>(people.data(), n), width);
}

// A camera and the one or two people it must show, at a moment of its shot
// (on the ground).
struct Sight {
  Vector2 cam{0.0f, 0.0f};
  std::array<Vector2, 2> who{};
  size_t count = 1;
  float room = 0.0f;  // no nearer to the camera than this (somebody running by: he would leave the picture)
};
constexpr uint32_t sceneBit(int k) { return k >= 0 ? 1U << static_cast<uint32_t>(k) : 0U; }  // (0-21 players, 22-24 officials)

// Of `n` places for a camera (`at(k, t)`: what it has before it `t` seconds
// into the shot, from the place k), the one where the fewest people get in
// front of those it shows, or against its lens, while the shot lasts
// (`secs`): the others go on as they run now, and slow down, or go to where
// they are known to be going (`goes(id, to)`). Between equals the first.
// `mine`: the bits of those who belong to the picture.
template <class At, class Goes>
int clearest(int n, At at, const render::SceneFrame& live, uint32_t mine, float secs, Goes goes) {
  constexpr int kLooks = 8;
  constexpr float kAgainst = 1.8f;  // metres from the lens
  constexpr size_t kMost = render::kScenePlayers + render::kSceneOfficials;
  std::array<std::array<Vector2, kMost>, kLooks> there{};
  size_t people = 0;
  auto walks = [&](int id, const Body& b) {
    if ((mine & sceneBit(id)) != 0) return;
    if (b.act == match::Act::Fall && b.actDur - b.actTime > secs) return;  // (lying there he hides nobody)
    Vector2 to = b.pos;
    const bool known = goes(id, to);
    const float far = match::dist(b.pos, to), pace = std::max(match::len(b.vel), 2.5f);
    for (int l = 0; l < kLooks; ++l) {
      const float t = secs * static_cast<float>(l) / static_cast<float>(kLooks - 1);
      there[static_cast<size_t>(l)][people] = known ? add(b.pos, mul(sub(to, b.pos), std::min(1.0f, pace * t / std::max(far, 0.01f))))
                                                    : add(b.pos, mul(b.vel, 1.1f * (1.0f - std::exp(-t / 1.1f))));
    }
    ++people;
  };
  for (int i = 0; i < render::kScenePlayers; ++i)
    if (live.active[static_cast<size_t>(i)]) walks(i, live.players[static_cast<size_t>(i)]);
  if (live.officialsVisible)
    for (int i = 0; i < render::kSceneOfficials; ++i) walks(render::kScenePlayers + i, live.officials[static_cast<size_t>(i)]);
  int best = 0;
  float least = 1e9f;
  for (int k = 0; k < n; ++k) {
    float cost = 0.15f * static_cast<float>(k);
    for (int l = 0; l < kLooks; ++l) {
      const float sure = (1.0f - 0.6f * static_cast<float>(l) / static_cast<float>(kLooks - 1)) * 4.0f / static_cast<float>(kLooks);
      const std::span<const Vector2> others(there[static_cast<size_t>(l)].data(), people);
      const Sight s = at(k, secs * static_cast<float>(l) / static_cast<float>(kLooks - 1));
      const Vector2 cam = insideBoards(s.cam);
      cost += 2.4f / static_cast<float>(kLooks) * match::dist(cam, s.cam);  // (pushed in by the boards)
      for (size_t w = 0; w < s.count; ++w) {
        cost += 4.0f * sure * static_cast<float>(matchday::blockers(cam, s.who[w], others, 0.55f));
        if (s.room > 0.0f) cost += 3.0f * sure * std::max(0.0f, 1.0f - match::dist(cam, s.who[w]) / s.room);
      }
      const float look = match::angleOf(sub(s.count > 1 ? mid(s.who[0], s.who[1]) : s.who[0], cam));
      for (const Vector2& q : others) {
        const float d = match::dist(q, cam);
        if (d < kAgainst && std::fabs(match::wrapAngle(match::angleOf(sub(q, cam)) - look)) < 0.55f + std::atan(0.3f / std::max(d, 0.1f))) cost += 5.0f * sure;
      }
    }
    if (cost < least) least = cost, best = k;
  }
  return best;
}

template <class At>
int clearest(int n, At at, const render::SceneFrame& live, uint32_t mine, float secs) {
  return clearest(n, at, live, mine, secs, [](int, Vector2&) { return false; });
}

// The same for a foul shown again (`clip`, from `from` to `to`; it happened at
// `when`): everybody's way through it is known. Counted are those who get in
// front of the two of it, against the lens, the one of the two behind the
// other, and either of them come too near; most of all as it happens.
template <class At>
int clearestAgain(int n, At at, const ReplayClip& clip, std::array<int, 2> two, float from, float to, float when) {
  constexpr float kEvery = 0.1f, kAgainst = 1.6f, kBehind = 0.45f;  // s; m from the lens; m off the line past the other
  constexpr float kNear = 3.0f;                                      // m
  std::vector<float> cost(static_cast<size_t>(n), 0.0f);
  for (int k = 0; k < n; ++k) cost[static_cast<size_t>(k)] = 0.15f * static_cast<float>(k);
  render::SceneFrame f;
  std::vector<Vector2> others;
  for (float t = from; t <= to; t += kEvery) {
    clip.sample(t, f);
    others.clear();
    for (int i = 0; i < render::kScenePlayers; ++i)
      if (f.active[static_cast<size_t>(i)] && i != two[0] && i != two[1]) others.push_back(f.players[static_cast<size_t>(i)].pos);
    for (const Body& o : f.officials) others.push_back(o.pos);
    const float off = (t - when) / 0.35f, weight = 0.5f + 1.5f * std::exp(-off * off);
    for (int k = 0; k < n; ++k) {
      const Vector2 cam = insideBoards(at(k));
      float& c = cost[static_cast<size_t>(k)];
      for (const int who : two) {
        if (who < 0) continue;
        const Vector2 p = f.players[static_cast<size_t>(who)].pos;
        c += weight * (static_cast<float>(matchday::blockers(cam, p, others, 0.5f)) + 1.5f * std::max(0.0f, kNear - match::dist(p, cam)));
      }
      if (two[0] >= 0 && two[1] >= 0) {
        const Vector2 a = sub(f.players[static_cast<size_t>(two[0])].pos, cam), b = sub(f.players[static_cast<size_t>(two[1])].pos, cam);
        const float far = std::max({match::len(a), match::len(b), 0.5f});
        if (std::fabs(match::cross(a, b)) / far < kBehind) c += 0.7f * weight;
      }
      for (const Vector2& q : others)
        if (match::dist(q, cam) < kAgainst) c += 2.0f * weight;
    }
  }
  return static_cast<int>(std::min_element(cost.begin(), cost.end()) - cost.begin());
}

// Places laid out from somebody: so far along an axis and so far to the side
// (sideOf) of it.
Vector2 placed(Vector2 from, Vector2 axis, Vector2 alongSide) {
  return add(from, add(mul(axis, alongSide.x), mul(sideOf(axis), alongSide.y)));
}

}  // namespace

// ---------------------------------------------------------------------------
// Setup, events, skip
// ---------------------------------------------------------------------------

void CinematicDirector::setup(const render::StandVolumes& stands, uint32_t seed, bool bigMatch) {
  CinematicPrefs prefs = prefs_;
  *this = CinematicDirector{};
  prefs_ = prefs;
  stands_ = stands;
  seed_ = seed != 0 ? seed : 1U;
  bigMatch_ = bigMatch;
}

bool CinematicDirector::extendedFor(const Match& m, Moment what, bool severe) const {
  if (prefs_.extended == ExtendedLevel::Off) return false;
  if (prefs_.extended == ExtendedLevel::Always) return true;
  if (bigMatch_) return true;  // a final, a title at stake: all of it
  const float minute = m.matchMinute();
  const int diff = std::abs(m.teams[0].score - m.teams[1].score);
  const bool lateAndClose = minute >= kLateMinute && diff <= 1;
  switch (what) {
    case Moment::Penalty: return true;  // always one of the moments of a match
    case Moment::Card: return severe || lateAndClose;
    // (the score with it: level, or a side one up: the equaliser, the lead)
    case Moment::Goal: return minute >= kLateGoalMinute && diff <= 1;
    case Moment::Corner:
    case Moment::FreeKick: return lateAndClose;
  }
  return false;
}

void CinematicDirector::onEvents(const std::vector<MatchEvent>& events, const Match& m) {
  for (const MatchEvent& e : events) {
    if (e.type != EventType::Foul) continue;
    foul_ = Memo{};
    foul_.time = eventTime(EventType::Foul, e.player, m.simTime());
    foul_.player = e.player;
    foul_.other = e.other;
    foul_.team = e.team;
    foul_.penalty = e.extra == 1;
  }
}

float CinematicDirector::eventTime(EventType type, int player, float fallback) const {
  // when it happened, to the step (the replay recorder kept it)
  if (rec_ != nullptr) {
    const std::vector<TimedEvent>& ev = rec_->events();
    for (size_t k = ev.size(); k-- > 0;) {
      if (ev[k].time < fallback - 1.0f) break;
      if (ev[k].event.type == type && (player < 0 || ev[k].event.player == player)) return ev[k].time;
    }
  }
  return fallback;
}

void CinematicDirector::onGoal(const Match& m, const match::GoalRecord& g) {
  goal_ = Memo{};
  goal_.time = eventTime(EventType::Goal, g.scorer, m.simTime());
  goal_.player = g.scorer;
  goal_.other = g.assist;
  goal_.team = g.team;
  goal_.end = m.attackDir(g.team);
  goal_.penalty = g.penalty;
  ++goals_;
  goalReplayNext_ = prefs_.replays != ReplayLevel::Off;
  foulReplayNext_ = false;
  goalExtended_ = extendedFor(m, Moment::Goal);
  const Ceremony& c = m.ceremony();
  if (prefs_.scenes != CinematicLevel::Off && c.kind == CeremonyKind::Goal && m.phase() == Phase::GoalPause) {
    start(SceneKind::Goal);
    actor_ = c.actor;
    team_ = c.team;
    from_ = c.actor >= 0 ? m.players[static_cast<size_t>(c.actor)].body.pos : Vector2{0.0f, 0.0f};
    settling_ = false;
    extended_ = goalExtended_;
  } else if (active()) {
    end(Handback::Cut);  // whatever was shown gives way (the replay follows when it can)
  }
}

void CinematicDirector::onCard(const Match& m, const match::CardRecord& r) {
  // the foul again after the card given for it
  foulReplayNext_ = prefs_.replays == ReplayLevel::GoalsAndFouls && foul_.time >= 0.0f && foul_.player == r.player &&
                    m.simTime() - foul_.time < kFoulCardWindow && m.phase() != Phase::GoalPause;
  foulSevere_ = r.kind >= 2;
  const Ceremony& c = m.ceremony();
  const bool shown = c.kind == CeremonyKind::Card && c.actor == r.player;
  if (prefs_.scenes == CinematicLevel::Off || !shown || scene_ == SceneKind::Goal || scene_ == SceneKind::GoalReplay) return;
  // (after a confrontation its scene is already on the screen)
  if (scene_ != SceneKind::Card || actor_ != r.player) start(SceneKind::Card);
  actor_ = r.player;
  other_ = c.confrontation ? c.other : -1;
  team_ = c.team;
  cardKind_ = c.cardKind;
  endedAt_ = -1.0f;
}

void CinematicDirector::hearCards(const Match& m) {
  while (cardsSeen_ < m.stats.cards.size()) onCard(m, m.stats.cards[cardsSeen_++]);
}

void CinematicDirector::onClash(const Match& m) {
  const Ceremony& c = m.ceremony();
  if (prefs_.scenes == CinematicLevel::Off || active() || c.time < kClashFrom) return;
  start(SceneKind::Card);
  actor_ = c.actor;
  team_ = c.team;
  cardKind_ = c.cardKind;
  endedAt_ = -1.0f;
}

bool CinematicDirector::skip(Match& m) {
  if (!active() || !view_.skippable) return false;
  switch (scene_) {
    case SceneKind::Card:
      // the card shown at once, the one sent off already off the pitch; then the foul again
      if (m.ceremony().kind == CeremonyKind::Card) m.skipCeremony();
      hearCards(m);  // (a confrontation skipped: its card, given only now)
      if (!startFoulReplay(m)) end(Handback::Cut);
      break;
    case SceneKind::FoulReplay:
    case SceneKind::GoalReplay:
      // back to the game: a goal's kick-off set (if the transition had not set it yet)
      if (scene_ == SceneKind::GoalReplay && m.phase() == Phase::GoalPause) m.skipCeremony();
      // a penalty's foul again (its extended scene): the preparation that
      // would follow it is skipped too, as with the protest before it
      if (penaltyReplay_) m.skipRestartPrep();
      foulReplayNext_ = goalReplayNext_ = penaltyReplayDue_ = false;
      end(stage_ == ReplayStage::Reveal ? Handback::None : Handback::Cut);
      break;
    case SceneKind::Goal:
      // the celebration skipped: straight to the replay (or the kick-off)
      if (!startGoalReplay(m)) {
        if (m.ceremony().kind == CeremonyKind::Goal || m.phase() == Phase::GoalPause) m.skipCeremony();
        end(Handback::Cut);
      }
      break;
    case SceneKind::Miss:
      if (m.ceremony().kind == CeremonyKind::Miss) m.skipCeremony();
      end(Handback::Smooth);
      break;
    case SceneKind::CornerPrep:
    case SceneKind::GoalKickPrep:
    case SceneKind::PenaltyPrep:
    case SceneKind::PenaltyProtest:
      // the taker at his mark, the ball on the spot (people moved: a cut);
      // a penalty contested: the protest over too (and the replay of the
      // foul that would follow it), all in one press
      m.skipRestartPrep();
      penaltyReplayDue_ = false;
      end(Handback::Cut);
      break;
    case SceneKind::ThrowInPrep: end(Handback::Smooth); break;
    case SceneKind::FreeKickPrep:
      // a shot at goal: the taker at his mark, the ball on the spot (people
      // moved: a cut); one played short: the match camera eases back
      end(m.skipRestartPrep() ? Handback::Cut : Handback::Smooth);
      break;
    default: end(Handback::Smooth); break;
  }
  m.setPresentationHold(active() && view_.holdRestart);
  m.setPresentation(presentationNow());
  return true;
}

// What is on screen for the match clock (Match::clockMode): a replay (the
// match held still) stops it, any other scene runs it at 1:1.
match::Presentation CinematicDirector::presentationNow() const {
  if (!active()) return match::Presentation::Live;
  return view_.freeze ? match::Presentation::Replay : match::Presentation::Scene;
}

void CinematicDirector::stop(Match& m) {
  foulReplayNext_ = goalReplayNext_ = penaltyReplayDue_ = false;
  clearWipe_ = 0.0f;
  if (active()) end(Handback::Cut);
  m.setPresentationHold(false);
  m.setPresentation(match::Presentation::Live);
}

bool CinematicDirector::presents(RestartKind kind, int serial, float attackDepth, bool shooting, bool extended) const {
  if (prefs_.scenes == CinematicLevel::Off) return false;
  if (kind == RestartKind::Penalty) return true;  // always (item 10.3)
  if (prefs_.scenes != CinematicLevel::Full) return false;
  // the extended scene of an important moment: a corner always, a free kick
  // always in the half it attacks
  if (extended && kind == RestartKind::Corner) return true;
  if (extended && (kind == RestartKind::FreeKick || kind == RestartKind::IndirectFreeKick) && attackDepth > 0.0f) return true;
  float p = 0.0f;
  switch (kind) {
    case RestartKind::Corner: p = 0.75f; break;
    case RestartKind::GoalKick: p = 0.40f; break;
    case RestartKind::ThrowIn: p = attackDepth > 1.0f / 3.0f ? 0.35f : 0.22f; break;
    case RestartKind::FreeKick:
    case RestartKind::IndirectFreeKick:
      // a shot at goal: always; elsewhere the nearer the goal it attacks, the more often
      if (shooting) return true;
      p = attackDepth > 1.0f / 3.0f ? 0.45f : attackDepth > -1.0f / 3.0f ? 0.25f : 0.12f;
      break;
    default: return false;
  }
  return hash01(seed_, static_cast<uint32_t>(serial), static_cast<uint32_t>(kind)) < p;
}

// ---------------------------------------------------------------------------
// Scenes: start, end, the shot
// ---------------------------------------------------------------------------

void CinematicDirector::start(SceneKind k) {
  scene_ = k;
  sceneT_ = shotT_ = 0.0f;
  shot_ = CineShot::None;
  beat_ = 0;
  cut_ = true;
  handback_ = Handback::None;  // a scene follows another: the match camera does not come back in between
  actor_ = other_ = team_ = -1;
  decisive_ = false;
  extended_ = lengthened_ = concededShown_ = penaltyReplay_ = false;
  view_ = CineView{};
  view_.scene = k;
}

void CinematicDirector::end(Handback h) {
  scene_ = SceneKind::None;
  shot_ = CineShot::None;
  view_ = CineView{};
  segments_.clear();
  clip_ = ReplayClip{};
  settling_ = false;
  handback_ = h;
}

void CinematicDirector::setShot(CineShot s) {
  shot_ = s;
  shotT_ = 0.0f;
  beat_ = 0;
  cut_ = true;
}

void CinematicDirector::aim(Vector3 pos, Vector3 target, float fov, float rate, bool xray) {
  if (cam_ == nullptr) return;
  if (cut_) {
    cam_->shot(pos, target, fov, 0.0f, dt_, xray);
    cam_->snap();
    cut_ = false;
  } else {
    cam_->shot(pos, target, fov, rate, dt_, xray);
  }
}

void CinematicDirector::focusOn(Vector3 subject, float range, float strength) {
  if (cam_ == nullptr) return;
  const Camera3D& c = cam_->camera();
  Vector3 f = Vector3Normalize(Vector3Subtract(c.target, c.position));
  float d = Vector3DotProduct(Vector3Subtract(subject, c.position), f);
  view_.dof.on = d > 0.5f;
  view_.dof.focus = std::max(0.5f, d);
  view_.dof.range = range;
  view_.dof.ramp = std::max(2.5f, d * 0.6f);
  view_.dof.strength = strength;
}

int CinematicDirector::crowdSection(int team) const {
  // home: the organised supporters behind the left goal; away: their block
  // at the right end; otherwise any stand there is
  int want = team == 1 ? render::kRight : render::kLeft;
  if (stands_.present[static_cast<size_t>(want)]) return want;
  static constexpr int kOrder[4] = {render::kNear, render::kFar, render::kLeft, render::kRight};
  for (int s : kOrder)
    if (stands_.present[static_cast<size_t>(s)]) return s;
  return -1;
}

void CinematicDirector::defaultsFor(SceneKind k) {
  CineView v;
  v.scene = k;
  v.shot = shot_;
  v.camera = true;
  v.skippable = true;
  switch (k) {
    case SceneKind::Card:
      v.holdRestart = true;
      v.letterbox = 1.0f;
      v.vignette = cardKind_ >= 2 ? 0.45f : 0.2f;
      v.skippable = sceneT_ >= kCardLock;
      v.lockLeft = std::max(0.0f, kCardLock - sceneT_);
      v.skipLabel = "pular o cartão";
      break;
    case SceneKind::Goal:
      v.holdRestart = true;
      v.skipLabel = goalReplayNext_ ? "ir para o replay" : "pular a comemoração";
      break;
    case SceneKind::FoulReplay:
    case SceneKind::GoalReplay:
      v.holdRestart = true;
      // (a penalty's foul again: the preparation after it is skipped too)
      v.skipLabel = penaltyReplay_ ? "pular o replay e a preparação" : "pular o replay";
      break;
    case SceneKind::Miss:
      v.holdRestart = true;
      v.letterbox = decisive_ ? 1.0f : 0.0f;
      v.vignette = decisive_ ? 0.6f : 0.0f;
      v.skipLabel = "pular a cena";
      break;
    case SceneKind::PenaltyPrep:
    case SceneKind::PenaltyProtest:
      v.holdRestart = true;  // its presentation always comes before the kick (item 10.3)
      v.letterbox = 1.0f;
      // (the protest: one press skips it and the taker's preparation)
      v.skipLabel = "pular a preparação";
      break;
    case SceneKind::CornerPrep:
      // its extended scene holds the computer's kick for the box shot after
      // the arm (the player's is his to take whenever he wants)
      v.holdRestart = extended_ && !humanTaker_;
      v.skipLabel = "pular a preparação";
      break;
    case SceneKind::ThrowInPrep:
    case SceneKind::GoalKickPrep:
      v.skipLabel = "pular a preparação";
      break;
    case SceneKind::FreeKickPrep:
      // a shot at goal: the bars, and the kick waits for its presentation;
      // one played short is not held up
      v.holdRestart = shootingFk_;
      v.letterbox = shootingFk_ ? 1.0f : 0.0f;
      v.skipLabel = "pular a preparação";
      break;
    default: v.camera = false; break;
  }
  view_ = v;
}

// ---------------------------------------------------------------------------
// Each frame
// ---------------------------------------------------------------------------

void CinematicDirector::capture(const Match& m, bool force) {
  if (rec_ == nullptr || rec_->empty()) return;
  const float now = m.simTime();
  auto grab = [&](Memo& memo, float before, float after) {
    if (memo.time < 0.0f || memo.captured) return;
    if (now < memo.time + after && !force) return;
    memo.clip = rec_->clip(memo.time - before, std::min(now, memo.time + after));
    memo.captured = true;
  };
  grab(foul_, kFoulBefore, kFoulAfter);
  grab(goal_, kGoalBefore, kGoalAfter);
}

void CinematicDirector::update(Match& m, const ReplayRecorder& rec, const render::SceneFrame& live, render::MatchCamera& cam,
                               float dt, float aspect) {
  rec_ = &rec;
  cam_ = &cam;
  dt_ = std::max(0.0f, dt);
  aspect_ = std::max(0.5f, aspect);
  // the goals and cards the match has just recorded (in play, or given by the tour)
  if (!primed_) {
    primed_ = true;
    goalsSeen_ = m.stats.goals.size();
    cardsSeen_ = m.stats.cards.size();
  }
  while (goalsSeen_ < m.stats.goals.size()) onGoal(m, m.stats.goals[goalsSeen_++]);
  hearCards(m);
  if (m.clashOn()) onClash(m);
  capture(m, false);
  if (m.phase() == Phase::HalfTime || m.phase() == Phase::FullTime) {
    // the half is over: nothing more is shown, nothing waits
    stop(m);
    return;
  }
  sceneT_ += dt_;
  shotT_ += dt_;
  // a scene that ends may give way to another in the same frame (the card
  // to its replay, a miss to the corner's preparation): the match camera
  // does not come back for one frame in between
  for (int pass = 0; pass < 3; ++pass) {
    if (!active()) pollNewScenes(m);
    if (!active()) break;
    SceneKind before = scene_;
    updateScene(m, live);
    if (scene_ == before) break;
  }
  if (!active()) view_ = CineView{};
  else view_.shot = shot_;
  // a scene that follows a replay under its transition (a penalty's
  // preparation after its foul again): the transition clears off it
  if (clearWipe_ > 0.0f) {
    clearWipe_ = std::max(0.0f, clearWipe_ - dt_);
    if (active() && !view_.replay) view_.wipe = std::max(view_.wipe, clearWipe_ / kWipeClear);
  }
  m.setPresentationHold(active() && view_.holdRestart);
  m.setPresentation(presentationNow());
}

void CinematicDirector::updateScene(Match& m, const render::SceneFrame& live) {
  switch (scene_) {
    case SceneKind::Card: updateCard(m, live); break;
    case SceneKind::Goal: updateGoal(m, live); break;
    case SceneKind::Miss: updateMiss(m, live); break;
    case SceneKind::CornerPrep:
    case SceneKind::ThrowInPrep:
    case SceneKind::GoalKickPrep:
    case SceneKind::PenaltyPrep:
    case SceneKind::FreeKickPrep: updatePrep(m, live); break;
    case SceneKind::PenaltyProtest: updateProtest(m, live); break;
    case SceneKind::FoulReplay:
    case SceneKind::GoalReplay: updateReplay(m); break;
    default: break;
  }
}

void CinematicDirector::pollNewScenes(Match& m) {
  const RestartState& r = m.restart;
  // the restart under way, noted once: its number decides whether it is shown
  if (m.phase() == Phase::Restart) {
    if (!restartSeen_ || r.kind != restartKind_ || match::dist(r.spot, restartSpot_) > 0.5f) {
      restartSeen_ = true;
      ++restartSerial_;
      restartKind_ = r.kind;
      restartSpot_ = r.spot;
      restartPresented_ = false;
      float depth = r.team >= 0 ? r.spot.x * static_cast<float>(m.attackDir(r.team)) / kHalfLength : 0.0f;
      restartShooting_ = r.team >= 0 && match::shootingFreeKick(r.kind, r.spot, m.oppGoal(r.team));
      // its extended scene (item 6.5 of the official Etapa 3), decided now
      restartExtended_ = r.kind == RestartKind::Corner ? extendedFor(m, Moment::Corner)
                         : r.kind == RestartKind::FreeKick || r.kind == RestartKind::IndirectFreeKick
                             ? extendedFor(m, Moment::FreeKick)
                             : r.kind == RestartKind::Penalty ? extendedFor(m, Moment::Penalty)
                                                              : false;
      penaltyReplayDue_ = false;
      restartWanted_ = presents(r.kind, restartSerial_, depth, restartShooting_, restartExtended_);
      if (presentNext_ && prefs_.scenes != CinematicLevel::Off &&
          (r.kind == RestartKind::Corner || r.kind == RestartKind::ThrowIn || r.kind == RestartKind::GoalKick ||
           r.kind == RestartKind::FreeKick || r.kind == RestartKind::IndirectFreeKick)) {
        restartWanted_ = true;
        presentNext_ = false;
      }
    }
  } else {
    restartSeen_ = false;
  }
  // 1. a replay waiting for its clip (a card or a goal shown without its
  //    scene); a goal's, once the celebration (shown by the match camera)
  //    is nearly over: the transition covers the screen as it ends
  if (goalReplayNext_ && goal_.time >= 0.0f && m.simTime() >= goal_.time + kGoalAfter &&
      (m.phase() != Phase::GoalPause || m.goalPauseLeft() <= kWipeIn + 0.15f) && startGoalReplay(m))
    return;
  if (foulReplayNext_ && foul_.time >= 0.0f && m.simTime() >= foul_.time + kFoulAfter && m.ceremony().kind != CeremonyKind::Card) {
    if (m.phase() == Phase::Restart || m.phase() == Phase::Kickoff) {
      if (startFoulReplay(m)) return;
    } else {
      foulReplayNext_ = false;  // play went on: too late for it
    }
  }
  if (prefs_.scenes == CinematicLevel::Off || m.clashOn()) return;
  // 2. a big chance missed, the ball out of play (never over live play)
  const Ceremony& c = m.ceremony();
  if (c.kind == CeremonyKind::Miss && c.actor >= 0 && m.phase() == Phase::Restart) {
    float began = m.simTime() - c.time;
    if (std::fabs(began - missSeen_) > 0.5f) {
      missSeen_ = began;
      if (c.decisive || prefs_.scenes == CinematicLevel::Full) {
        start(SceneKind::Miss);
        actor_ = c.actor;
        team_ = c.team;
        decisive_ = c.decisive;
        return;
      }
    }
  }
  // 3. a set piece being prepared
  if (m.phase() != Phase::Restart || !restartWanted_ || restartPresented_) return;
  bool early = false;
  SceneKind k = SceneKind::None;
  switch (r.kind) {
    case RestartKind::Corner:
      k = SceneKind::CornerPrep;
      early = !r.ready && (r.stage == PrepStage::None || prepStage(r.stage));
      // (it opens on him already by the flag, item 6.3 of the official
      // Etapa 3: until then the match camera shows him going there)
      if (early && r.stage == PrepStage::Fetch && r.taker >= 0 &&
          match::dist(m.players[static_cast<size_t>(r.taker)].body.pos, r.fetchAt) > kCornerNear)
        return;
      break;
    case RestartKind::ThrowIn:
      k = SceneKind::ThrowInPrep;
      early = !r.ready;
      break;
    case RestartKind::GoalKick:
      k = SceneKind::GoalKickPrep;
      early = r.stage == PrepStage::Fetch || r.stage == PrepStage::Carry || r.stage == PrepStage::Place;
      break;
    case RestartKind::Penalty:
      // the defenders at the referee about it first (item 6.2 of the
      // official Etapa 3), then the taker's preparation (item 6.4)
      k = m.ceremony().kind == CeremonyKind::Protest ? SceneKind::PenaltyProtest : SceneKind::PenaltyPrep;
      early = !r.ready;
      break;
    case RestartKind::FreeKick:
    case RestartKind::IndirectFreeKick:
      // a shot at goal: while the taker still prepares it (the ball to put
      // down, the walk back); one played short: before he is at the ball
      k = SceneKind::FreeKickPrep;
      early = r.stage != PrepStage::None ? prepStage(r.stage) : !r.ready;
      break;
    default: break;
  }
  if (k == SceneKind::None) return;
  restartPresented_ = true;
  if (!early) return;
  // a penalty in its extended scene: the foul it was given for again, once
  // the protest is over (nobody contesting it: straight away), then the
  // taker's preparation
  if (k == SceneKind::PenaltyPrep && penaltyReplayWanted(m) && startPenaltyReplay(m)) return;
  startPrep(m, k);
  if (k == SceneKind::PenaltyProtest) penaltyReplayDue_ = penaltyReplayWanted(m);
  if (k == SceneKind::FreeKickPrep) {
    shootingFk_ = restartShooting_ && r.stage != PrepStage::None;
    // the player brought down: only if the scene comes straight after the foul
    // (not after a card and its replay, not after an offside)
    const bool fresh = foul_.time >= 0.0f && m.simTime() - foul_.time < kFoulFresh && foul_.other >= 0 &&
                       foul_.other < render::kScenePlayers && foul_.team == 1 - r.team;
    other_ = fresh ? foul_.other : -1;
  }
}

void CinematicDirector::startPrep(const Match& m, SceneKind k) {
  const RestartState& r = m.restart;
  start(k);
  actor_ = r.taker;
  team_ = r.team;
  humanTaker_ = m.config().humanTeam >= 0 && r.team == m.config().humanTeam;
  readyAt_ = -1.0f;
  extended_ = restartExtended_;
}

// ---------------------------------------------------------------------------
// The card (items 2.1 to 2.5)
// ---------------------------------------------------------------------------

void CinematicDirector::updateCard(Match& m, const render::SceneFrame& live) {
  const Ceremony& c = m.ceremony();
  const int p = actor_;
  if (p < 0 || p >= render::kScenePlayers) {
    end(Handback::Smooth);
    return;
  }
  const bool on = c.kind == CeremonyKind::Card && c.actor == p;
  const bool sentOff = cardKind_ >= 2;
  const match::MatchPlayer& mp = m.players[static_cast<size_t>(p)];
  // his way off the pitch has shots of its own if it is long enough for them
  // (sent off by the line: the camera stays on him as he goes)
  const float exitWay = match::dist(mp.body.pos, mp.exitTo);
  const CineShot leaves = shot_ != CineShot::CardReaction || exitWay > kExitWayLeast ? CineShot::CardSentOff : shot_;
  CineShot want = shot_;
  if (on) {
    const float react = cardKind_ == 3 ? 1.55f : 0.35f;
    // the card held up is on the screen long enough to be seen (official
    // Etapa 3, bug 4 of item 9); then his reaction (begun as it was shown)
    // (a second yellow: the yellow, then the red held up as long)
    const float shown = cardKind_ == 3 ? 1.2f + kCardShownFor * 0.75f : std::max(react + 0.15f, kCardShownFor);
    if (c.cardAt < 0.0f) {
      bool byHim = shot_ == CineShot::CardShown;
      if (shot_ == CineShot::None) {
        const Body& ref = m.officials[0].body;
        const Vector2 way = sub(mp.body.pos, ref.pos);
        const float gapTo = std::max(match::len(way), 0.01f);
        byHim = gapTo - std::max(0.0f, match::dot(sub(ref.vel, mp.body.vel), way) / gapTo) < kByHim;
      }
      want = byHim ? CineShot::CardShown : CineShot::CardTwoShot;
      if (c.clash.rival >= 0) {
        switch (c.clash.stage) {
          case ClashStage::Comes: want = CineShot::ClashArrives; break;
          case ClashStage::FaceOff:
          case ClashStage::Shove:
          case ClashStage::Back: want = CineShot::ClashPair; break;
          case ClashStage::Grab: want = CineShot::ClashGrip; break;
          case ClashStage::Parted: want = CineShot::ClashParted; break;
          // (taken apart, the referee turns to him: no cut for that)
          case ClashStage::Over:
            if (shot_ == CineShot::ClashParted) want = shot_;
            break;
          default: break;
        }
        if (shot_ != CineShot::None && want != shot_ && shotT_ < kClashShotMin) want = shot_;
      }
    } else {
      const float t = c.time - c.cardAt;
      if (t < shown) want = CineShot::CardShown;
      else if (t < std::max(react + 2.1f, shown + 1.5f)) want = CineShot::CardReaction;
      else want = sentOff ? leaves : CineShot::CardWalkAway;
    }
  } else {
    // the ceremony is over: the one sent off is followed until he is off the pitch
    if (endedAt_ < 0.0f) endedAt_ = sceneT_;
    if (sentOff && mp.leaving && onPitch(mp.body.pos) && sceneT_ - endedAt_ < 7.0f) {
      want = leaves;
    } else {
      finishCard(m);
      return;
    }
  }
  if (want != shot_) setShot(want);
  defaultsFor(SceneKind::Card);

  const Body& pb = live.players[static_cast<size_t>(p)];
  const Body& rb = live.officials[0];
  const Vector2 P = pb.pos, R = rb.pos;
  const Vector2 u = unit(sub(P, R), match::fromAngle(pb.facing + PI));  // from the referee to the player
  const Vector2 n = sideOf(u);
  // a confrontation: the others in it go to their places by the two
  auto byThem = [&](Vector2 middle) {
    return [&m, &c, middle](int id, Vector2& to) {
      const match::Clash& k = c.clash;
      if (id != render::kScenePlayers && id != k.holds[0] && id != k.holds[1] && id != k.others[0] && id != k.others[1]) return false;
      to = m.clashPlace(id, middle);
      return true;
    };
  };
  switch (shot_) {
    case CineShot::ClashArrives:
    case CineShot::CardTwoShot: {
      // the referee walking up to him (a confrontation: the rival running at
      // him), both in the picture (from far away he comes into it): from the
      // side, turned as much as needed for nobody to come between
      const bool clash = shot_ == CineShot::ClashArrives && c.clash.rival >= 0;
      const Vector2 him = clash ? live.players[static_cast<size_t>(c.clash.rival)].pos : R;
      const float gapTo = match::dist(P, him);
      const Vector2 uTo = clash ? unit(sub(P, him), u) : u;
      constexpr float kApart = 7.5f;  // metres of the way to him in the picture
      constexpr std::array<float, 5> kTurns{0.0f, 0.4f, -0.4f, 0.8f, -0.8f};
      auto shownRef = [&](float far) { return sub(P, mul(uTo, std::min(far, kApart))); };
      auto from = [&](int k, Vector2 ref) {
        const Vector2 way = Vector2Rotate(axis_, kTurns[static_cast<size_t>(k / 2)]);
        return add(mid(P, ref), mul(way, (k % 2 == 0 ? 1.0f : -1.0f) * (8.5f + 0.6f * match::dist(P, ref))));
      };
      if (cut_) {
        const float comes = clash ? 6.5f : 5.5f, to = clash ? 0.7f : 2.1f;  // (m/s; m from him)
        axis_ = clash ? sideOf(uTo) : n;
        auto sight = [&](int k, float t) {
          const Vector2 ref = shownRef(std::max(std::min(gapTo, to), gapTo - comes * t));
          return Sight{from(k, ref), {P, ref}, 2};
        };
        const int places = static_cast<int>(2 * kTurns.size());
        const float secs = match::clampf(gapTo / comes, 0.6f, 4.0f);
        // (they are at each other a moment longer than it takes him to come)
        if (clash) place_ = clearest(places, sight, live, sceneBit(p) | sceneBit(c.clash.rival), secs + 0.8f, byThem(c.clash.spot));
        else place_ = clearest(places, sight, live, sceneBit(p) | sceneBit(render::kScenePlayers), secs);
      }
      const Vector2 ref = shownRef(gapTo), c2 = mid(P, ref), cp = insideBoards(from(place_, ref));
      const float half = 0.5f * match::dist(P, ref) + 1.4f;
      aim(v3(cp, 1.75f), v3(c2, 1.25f), fovToFit(half, match::dist(cp, c2), aspect_, 18.0f, 40.0f), 4.0f);
      focusOn(v3(c2, 1.3f), half - 0.4f, 0.6f);
      break;
    }
    case CineShot::ClashPair:
    case CineShot::ClashGrip: {
      // the two of them from the side, more from behind the one or the other,
      // on the side of their line the last camera was, and round with them as
      // they turn (neither hides the other); by the shirt: closer, held by hand
      const bool grip = shot_ == CineShot::ClashGrip;
      if (!grip && beat_ == 0 && c.clash.stage == ClashStage::Back && c.clash.returns && !c.clash.shoved && shotT_ > 2.0f) {
        beat_ = 1;  // (he comes back at him: now the other's face)
        cut_ = true;
      }
      const size_t rival = static_cast<size_t>(std::max(0, c.clash.rival));
      const Vector2 B = live.players[rival].pos, c2 = mid(P, B);
      constexpr std::array<float, 6> kTurns{0.35f, 0.55f, 0.1f, -0.15f, -0.35f, -0.55f};
      const Vector2 way = unit(sub(B, P), match::fromAngle(pb.facing));
      constexpr int kSides = static_cast<int>(kTurns.size());
      constexpr float kTurnRound = 0.4f;  // (rad/s: holding each other they go round so fast, about)
      const float far = grip ? 4.4f : 5.6f, other = grip || beat_ == 1 ? -1.0f : 1.0f;
      auto from = [&](int k, Vector2 at) {
        const float turn = other * kTurns[static_cast<size_t>(k % kSides)], side = k < kSides ? far : -far;
        const Vector2 across{-axis_.y, axis_.x};  // (axis_: from him to the other)
        return add(at, add(mul(across, side * std::cos(turn)), mul(axis_, -far * std::sin(turn))));
      };
      if (cut_) {
        axis_ = way;
        const Vector2 last = sub(g2(cam_->camera().position), c2);
        const bool turned = match::cross(axis_, last) < 0.0f;
        const float secs = grip ? 2.0f : 2.8f;
        place_ = clearest(2 * kSides, [&](int k, float) { return Sight{from(turned ? (k + kSides) % (2 * kSides) : k, c2), {P, B}, 2}; }, live,
                          sceneBit(p) | sceneBit(static_cast<int>(rival)), secs, [&, by = byThem(c2)](int id, Vector2& to) {
                            if (by(id, to)) return true;
                            if (!grip) return false;
                            // (they turn, everybody by them and the camera too:
                            // whoever just stands there comes round to it)
                            to = add(c2, Vector2Rotate(sub(to, c2), -kTurnRound * secs));
                            return true;
                          });
        if (turned) place_ = (place_ + kSides) % (2 * kSides);
      } else {
        constexpr float kRound = 0.7f;  // (rad/s)
        const float off = match::wrapAngle(match::angleOf(way) - match::angleOf(axis_));
        axis_ = Vector2Rotate(axis_, match::clampf(off * match::clampf(3.0f * dt_, 0.0f, 1.0f), -kRound * dt_, kRound * dt_));
      }
      const Vector2 cp = insideBoards(from(place_, c2));
      const float low = grip ? 1.0f : 0.7f;
      const Vector3 pts[4] = {v3(P, pb.height + 0.12f), v3(B, live.players[rival].height + 0.12f), v3(P, low), v3(B, low)};
      const Vector3 pos = v3(cp, grip ? 1.55f : 1.65f);
      const Framing f = frameAll(pos, pts, 4, aspect_, 0.1f, 12.0f, 40.0f, clearHeight());
      const Vector3 shake = handheld(sceneT_ * 1.5f, grip ? 0.05f : 0.02f);
      aim(Vector3Add(pos, shake), Vector3Add(f.target, Vector3Scale(shake, 0.5f)), f.fov, 4.0f);
      focusOn(v3(c2, 1.4f), 0.5f * match::dist(P, B) + 0.6f, 0.9f);
      break;
    }
    case CineShot::ClashParted: {
      // the referee in the middle with his arms out, each of the two held
      // back by a teammate: wide, from in front of him if it can be; then he
      // turns to the one he sends off
      const size_t rival = static_cast<size_t>(std::max(0, c.clash.rival));
      const Vector2 B = live.players[rival].pos;
      constexpr std::array<float, 5> kTurns{0.0f, 0.3f, -0.3f, 0.6f, -0.6f};
      auto from = [&](int k, Vector2 at) {
        return add(at, mul(Vector2Rotate(axis_, kTurns[static_cast<size_t>(k % 5)]), k < 5 ? 7.2f : -7.2f));
      };
      if (cut_) {
        axis_ = unit(c.clash.side, n);
        from_ = mid(P, B);
        uint32_t mine = sceneBit(p) | sceneBit(static_cast<int>(rival)) | sceneBit(render::kScenePlayers);
        for (const int h : c.clash.holds) mine |= sceneBit(h);
        // (each of them is led back a step or two)
        const Vector2 back = mul(unit(sub(B, P), Vector2{1.0f, 0.0f}), 1.4f);
        place_ = clearest(10, [&](int k, float t) {
          const Vector2 off = mul(back, std::min(1.0f, t));
          return Sight{from(k, from_), {sub(P, off), add(B, off)}, 2};
        }, live, mine, 3.0f, byThem(from_));
      }
      const bool card = c.clash.stage == ClashStage::Over;
      const Vector2 cp = insideBoards(from(place_, from_));
      const Vector3 pos = v3(cp, 1.75f);
      const Vector3 pts[4] = {v3(P, 1.95f), v3(card ? R : B, 1.95f), v3(P, 0.55f), v3(card ? R : B, 0.55f)};
      const Framing f = frameAll(pos, pts, 4, aspect_, 0.16f, 16.0f, 42.0f, clearHeight());
      aim(pos, f.target, f.fov, 2.5f);
      focusOn(v3(mid(P, card ? R : B), 1.4f), 2.6f, 0.6f);
      break;
    }
    case CineShot::CardShown: {
      // past the player's shoulder, face to face with the referee: him from
      // the knees up and the card held up over his head, large in the
      // picture, the card's face to the camera (it is shown to the player)
      constexpr std::array<Vector2, 8> kPlaces{{{2.2f, 1.3f}, {2.2f, -1.3f}, {1.6f, 1.9f}, {1.6f, -1.9f}, {2.9f, 1.4f}, {2.9f, -1.4f}, {0.8f, 2.4f}, {0.8f, -2.4f}}};
      if (cut_) {
        axis_ = u;
        place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float) { return Sight{placed(P, u, kPlaces[static_cast<size_t>(k)]), {R}, 1}; }, live,
                          sceneBit(p) | sceneBit(render::kScenePlayers), kCardShownFor);
      }
      const Vector2 place = kPlaces[static_cast<size_t>(place_)];
      const Vector3 pos = v3(insideBoards(placed(P, axis_, place)), 1.75f);
      // (a little of the player at the edge of the picture)
      const Vector3 keys[3] = {v3(R, 2.55f), v3(R, 0.6f), v3(add(R, mul(sideOf(axis_), place.y > 0.0f ? -0.35f : 0.35f)), 1.6f)};
      Framing f = frameAll(pos, keys, 3, aspect_, 0.12f, 18.0f, 44.0f, clearHeight());
      aim(pos, f.target, f.fov, 6.0f);
      focusOn(v3(R, 1.7f), 0.8f, 1.0f);
      break;
    }
    case CineShot::CardReaction: {
      const bool two = other_ >= 0 && other_ < render::kScenePlayers && live.active[static_cast<size_t>(other_)];
      const Vector2 O = two ? live.players[static_cast<size_t>(other_)].pos : P;
      // in front of him, off the line to the referee; two of them (a
      // teammate steps in): a little further off
      constexpr std::array<Vector2, 8> kPlaces{{{-2.4f, 1.7f}, {-2.4f, -1.7f}, {-1.75f, 2.35f}, {-1.75f, -2.35f}, {-2.65f, 1.25f}, {-2.65f, -1.25f}, {-0.8f, 2.8f}, {-0.8f, -2.8f}}};
      const float far = two ? 1.45f : 1.0f;
      const Vector2 c2 = mid(P, O);
      if (cut_) {
        axis_ = u;
        place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float) { return Sight{placed(c2, u, mul(kPlaces[static_cast<size_t>(k)], far)), {P, O}, two ? size_t{2} : size_t{1}}; },
                          live, sceneBit(p), 1.5f);  // (the teammate not in front of him either)
      }
      const Vector2 cp = insideBoards(placed(c2, axis_, mul(kPlaces[static_cast<size_t>(place_)], far)));
      if (two) {
        const float half = 0.5f * match::dist(P, O) + 0.9f;
        aim(v3(cp, 1.6f), v3(c2, 1.45f), fovToFit(half, match::dist(cp, c2), aspect_, 22.0f, 40.0f), 5.0f);
        focusOn(v3(c2, 1.4f), half, 1.0f);
      } else {
        // close on his face
        aim(v3(cp, 1.65f), v3(P, 1.62f), 24.0f, 5.0f);
        focusOn(v3(P, 1.5f), 0.8f, 1.0f);
      }
      break;
    }
    case CineShot::CardWalkAway: {
      // walking back to his place, from behind him; or standing there, still
      // protesting: from the referee's side
      constexpr std::array<Vector2, 8> kPlaces{{{-5.5f, 2.5f}, {-5.5f, -2.5f}, {-4.5f, 4.0f}, {-4.5f, -4.0f}, {-6.0f, 1.0f}, {-6.0f, -1.0f}, {-2.8f, 5.2f}, {-2.8f, -5.2f}}};
      const bool goes = on && (c.card == match::CardScene::YellowAccept || c.card == match::CardScene::YellowHandsOnHips);
      if (cut_) {
        axis_ = goes ? Vector2{static_cast<float>(-m.attackDir(mp.team)), 0.0f} : u;
        place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float t) {
          const Vector2 at = goes ? add(P, mul(axis_, 1.3f * t)) : P;
          return Sight{placed(at, axis_, kPlaces[static_cast<size_t>(k)]), {at}, 1};
        }, live, sceneBit(p), 1.4f);
      }
      const Vector2 cp = insideBoards(placed(P, axis_, kPlaces[static_cast<size_t>(place_)]));
      aim(v3(cp, 1.7f), v3(P, 1.3f), 28.0f, 3.0f);
      focusOn(v3(P, 1.3f), 1.0f, 0.8f);
      break;
    }
    case CineShot::CardSentOff: {
      // sent off (more dramatic): a long lens from ahead of him as he walks
      // off, then wide from behind, the pitch he leaves in the picture
      view_.vignette = 0.6f;
      constexpr std::array<Vector2, 8> kAhead{{{14.0f, 3.0f}, {14.0f, -3.0f}, {13.0f, 6.0f}, {13.0f, -6.0f}, {15.0f, 0.8f}, {15.0f, -0.8f}, {9.0f, 5.0f}, {9.0f, -5.0f}}};
      constexpr std::array<Vector2, 8> kBehind{{{-8.0f, 2.0f}, {-8.0f, -2.0f}, {-7.0f, 4.0f}, {-7.0f, -4.0f}, {-9.0f, 0.8f}, {-9.0f, -0.8f}, {-5.0f, 6.0f}, {-5.0f, -6.0f}}};
      if (beat_ == 0 && shotT_ > 3.0f && exitWay > kExitWayLeast) {
        beat_ = 1;
        cut_ = true;
      }
      const std::array<Vector2, 8>& places = beat_ == 0 ? kAhead : kBehind;
      if (cut_) {
        axis_ = unit(sub(mp.exitTo, P), match::fromAngle(pb.facing));
        place_ = clearest(static_cast<int>(places.size()), [&](int k, float t) {
          const Vector2 at = add(P, mul(axis_, 2.2f * t));
          return Sight{placed(at, axis_, places[static_cast<size_t>(k)]), {at}, 1};
        }, live, sceneBit(p), 3.0f);
      }
      const Vector2 cp = insideBoards(placed(P, axis_, places[static_cast<size_t>(place_)]));
      if (beat_ == 0) aim(v3(cp, 1.3f), v3(P, 1.15f), fovForHeight(1.3f / clearHeight(), match::dist(cp, P), 9.0f, 30.0f), 3.0f);
      else aim(v3(cp, 2.4f), v3(add(P, mul(axis_, 3.0f)), 1.0f), 34.0f, 2.5f);
      focusOn(v3(P, 1.3f), 1.2f, 1.0f);
      break;
    }
    default: break;
  }
}

void CinematicDirector::finishCard(Match& m) {
  if (startFoulReplay(m)) return;
  foulReplayNext_ = false;
  end(Handback::Smooth);
}

bool CinematicDirector::startFoulReplay(const Match& m) {
  if (!foulReplayNext_ || foul_.time < 0.0f) return false;
  capture(m, true);
  foulReplayNext_ = false;
  if (foul_.clip.empty() || foul_.clip.length() < 1.0f) return false;
  // a decision of the referee: one camera more in its extended scene
  const bool ext = extendedFor(m, Moment::Card, foulSevere_);
  std::vector<Segment> segs;
  foulSegments(segs, ext);
  if (segs.empty()) return false;
  replayActor_ = foul_.player;
  replayOther_ = foul_.other;
  replayEnd_ = 1;
  replayKickT_ = foul_.time;
  Vector2 a = foul_.player >= 0 ? foul_.clip.playerAt(foul_.player, foul_.time) : g2(foul_.clip.ballAt(foul_.time));
  Vector2 b = foul_.other >= 0 ? foul_.clip.playerAt(foul_.other, foul_.time) : a;
  replayAnchor_ = mid(a, b);
  startReplay(SceneKind::FoulReplay, foul_.clip, std::move(segs));
  extended_ = ext;
  foul_.replayed = true;
  return true;
}

// The penalty's extended scene (item 6.5 of the official Etapa 3): the
// foul it was given for, again, from the main camera, from behind the goal
// and close (the decision the defenders contested); then the preparation.
// Only with the replays of fouls on (Configurações > Partida > Replays), the
// foul fresh, and not shown again already (a card's replay).
bool CinematicDirector::penaltyReplayWanted(const Match& m) const {
  return restartExtended_ && prefs_.replays == ReplayLevel::GoalsAndFouls && foul_.time >= 0.0f && foul_.penalty &&
         !foul_.replayed && m.simTime() - foul_.time < kFoulCardWindow;
}

bool CinematicDirector::startPenaltyReplay(const Match& m) {
  penaltyReplayDue_ = false;
  if (foul_.time < 0.0f || !foul_.penalty || foul_.replayed) return false;
  capture(m, true);
  if (foul_.clip.empty() || foul_.clip.length() < 1.0f) return false;
  std::vector<Segment> segs;
  foulSegments(segs, true, true);
  if (segs.empty()) return false;
  replayActor_ = foul_.player;
  replayOther_ = foul_.other;
  replayKickT_ = foul_.time;
  Vector2 a = foul_.player >= 0 ? foul_.clip.playerAt(foul_.player, foul_.time) : g2(foul_.clip.ballAt(foul_.time));
  Vector2 b = foul_.other >= 0 ? foul_.clip.playerAt(foul_.other, foul_.time) : a;
  replayAnchor_ = mid(a, b);
  replayEnd_ = replayAnchor_.x >= 0.0f ? 1 : -1;  // the goal the foul was in front of
  startReplay(SceneKind::FoulReplay, foul_.clip, std::move(segs));
  extended_ = true;
  penaltyReplay_ = true;
  foul_.replayed = true;
  return true;
}

void CinematicDirector::foulSegments(std::vector<Segment>& out, bool extended, bool penalty) const {
  const ReplayClip& c = foul_.clip;
  const float t = foul_.time;
  auto seg = [&](CineShot s, float a, float b, float speed) {
    a = std::max(a, c.start());
    b = std::min(b, c.end());
    if (b - a > 0.3f) out.push_back(Segment{s, a, b, speed});
  };
  seg(CineShot::ReplayBroadcast, t - 2.0f, t + 0.6f, 1.0f);
  // a penalty's: from behind the goal (in the box, the way the referee had
  // to judge it); a card's: from the far side
  if (penalty) seg(CineShot::ReplayBehindGoal, t - 1.0f, t + 0.5f, 0.5f);
  else seg(CineShot::ReplayReverse, t - 0.9f, t + 0.5f, 0.5f);
  seg(CineShot::ReplayCloseUp, t - 0.5f, t + 0.4f, 0.35f);
  // the extended scene of a decision: low from the touchline too
  if (extended && !penalty) seg(CineShot::ReplaySide, t - 1.0f, t + 0.5f, 0.55f);
}

// ---------------------------------------------------------------------------
// The goal (items 3, 4 and 7)
// ---------------------------------------------------------------------------

void CinematicDirector::updateGoal(Match& m, const render::SceneFrame& live) {
  const Ceremony& c = m.ceremony();
  defaultsFor(SceneKind::Goal);
  if (settling_) {
    // no replay: the kick-off is set behind the crowd shot, then a cut to it
    view_.holdRestart = false;
    if (m.phase() != Phase::GoalPause || sceneT_ > 30.0f) {
      end(Handback::Cut);
      return;
    }
    if (m.ceremony().kind == CeremonyKind::Goal) m.skipCeremony();
  } else if (c.kind != CeremonyKind::Goal || m.phase() != Phase::GoalPause) {
    // the celebration is gone (cut short): the replay, or back to the game
    finishGoal(m);
    return;
  }
  const int s = c.kind == CeremonyKind::Goal ? c.actor : actor_;
  if (s < 0 || s >= render::kScenePlayers) {
    finishGoal(m);
    return;
  }
  const int crowd = crowdSection(team_);
  // the player's own goal (Match::celebrationControl): he runs the scorer
  // where he wants, the camera after him, and celebrates on the key
  const bool human = !settling_ && c.kind == CeremonyKind::Goal && c.human;
  // the extended scene (item 6.5 of the official Etapa 3): the celebration a
  // little longer (the fans held on screen) and, as it sinks in, the beaten
  // side (the computer's celebration: the player's scorer is never taken
  // from him)
  if (extended_ && !settling_ && !lengthened_ && c.kind == CeremonyKind::Goal) {
    m.lengthenCeremony(kGoalLonger);
    lengthened_ = true;
  }
  const bool beatenThere = c.kind == CeremonyKind::Goal && c.keeper >= 0 && c.keeper < render::kScenePlayers &&
                           live.active[static_cast<size_t>(c.keeper)];
  if (!settling_) {
    CineShot want = shot_;
    if (shot_ == CineShot::None) want = human ? CineShot::GoalRun : CineShot::GoalScorer;
    else if (shot_ == CineShot::GoalScorer && extended_ && !human && !concededShown_ && beatenThere && c.time >= kConcededAt &&
             c.arrived < 0.0f) {
      want = CineShot::GoalConceded;
      concededShown_ = true;
    } else if (shot_ == CineShot::GoalConceded) {
      if (shotT_ >= kConcededShot || !beatenThere) want = CineShot::GoalScorer;  // back to him
    } else if ((shot_ == CineShot::GoalScorer || shot_ == CineShot::GoalRun) &&
               ((c.arrived >= 0.0f && c.time - c.arrived > 1.8f) || (shot_ == CineShot::GoalScorer && shotT_ > 6.4f))) {
      // (one far ahead of his side, on a counter-attack, has the screen to
      // himself until the first of them is with him)
      float nearest = 1e9f;
      for (int k = 0; k < c.mateCount; ++k) {
        const int j = c.mates[k];
        if (j >= 0 && j < render::kScenePlayers)
          nearest = std::min(nearest, match::dist(live.players[static_cast<size_t>(j)].pos, live.players[static_cast<size_t>(s)].pos));
      }
      // (... and the two of them in each other's arms, or nearly)
      const bool alone = c.arrived >= 0.0f && ((nearest > kMatesNear && c.time - c.arrived < kMatesWait) ||
                                               (c.hugger < 0 && c.time - c.arrived < kHugWait));
      if (c.mateCount <= 0) want = CineShot::GoalCrowd;
      else if (!alone) want = CineShot::GoalTeammates;
    } else if (shot_ == CineShot::GoalTeammates && shotT_ > kMatesShot) {
      want = CineShot::GoalCrowd;
    }
    if (want == CineShot::GoalCrowd && crowd < 0) {
      finishGoal(m);
      return;
    }
    if (shot_ == CineShot::GoalCrowd && shotT_ > (extended_ ? kCrowdShotLong : kCrowdShot)) {
      finishGoal(m);
      if (scene_ != SceneKind::Goal || settling_) return;
    }
    if (want != shot_) setShot(want);
  }
  view_.shot = shot_;
  if (human && m.celebrationControl()) {
    view_.control = true;
    view_.controlYaw = -0.5f * PI;  // up: away from the main camera's side, as in play
    view_.controlLabel = "comemorar";
    view_.skipLabel = goalReplayNext_ ? "ir para o replay" : "pular a comemoração";
  }

  const Body& sb = live.players[static_cast<size_t>(s)];
  const Vector2 S = sb.pos;
  const Vector2 spot = c.kind == CeremonyKind::Goal ? c.spot : S;
  switch (shot_) {
    case CineShot::GoalRun: {
      // after him wherever the player takes him: from the main camera's side
      // (the controls as in play), close and a little high, held by hand (a
      // subtle shake); near the near boards from just behind them, higher
      // and steeper (never in the stand: its first row is 7.5 m back at least)
      const float lineToCam = kHalfWidth + kBoardsBehind + 1.4f;
      const float back = match::clampf(lineToCam - S.y, 2.6f, 9.0f);
      const float up = 2.3f + (9.0f - back) * 0.45f;
      const Vector2 lead{S.x + match::clampf(sb.vel.x, -9.0f, 9.0f) * 0.22f, S.y};  // a little room ahead of him
      const Vector3 shake = handheld(sceneT_ * 1.5f, 0.06f);
      Vector3 pos = Vector3Add(v3(Vector2{lead.x, S.y + back}, up), shake);
      const float d = std::sqrt(back * back + (up - 1.1f) * (up - 1.1f));
      aim(pos, Vector3Add(v3(lead, 1.1f), Vector3Scale(shake, 0.5f)), fovForHeight(2.6f, d, 24.0f, 52.0f), 5.0f);
      focusOn(v3(S, 1.15f), 2.2f, 0.55f);
      break;
    }
    case CineShot::GoalScorer: {
      // from beyond the spot he runs to: him coming at the camera, the
      // framing keeping his size as he comes
      Vector2 run = unit(sub(spot, from_), unit(spot, Vector2{1.0f, 0.0f}));
      if (match::dist(spot, from_) < 3.0f) run = unit(spot, Vector2{1.0f, 0.0f});
      Vector2 cp = insideBoards(add(spot, mul(run, 7.5f)));
      float d = std::max(2.0f, match::dist(cp, S));
      const Vector3 shake = handheld(sceneT_ * 1.4f, 0.045f);  // held by hand: a subtle shake
      aim(Vector3Add(v3(cp, 1.4f), shake), Vector3Add(v3(S, 1.25f), Vector3Scale(shake, 0.4f)), fovForHeight(1.9f, d, 14.0f, 40.0f),
          6.0f);
      focusOn(v3(S, 1.2f), 1.2f, 0.9f);
      break;
    }
    case CineShot::GoalConceded: {
      // the other side, beaten: the keeper (on the grass, sitting, at a
      // defender, hands on his hips) and the defenders near him with their
      // hands on their heads; from the pitch, the goal behind them, from
      // where nobody stands in front of him
      const Vector2 K = live.players[static_cast<size_t>(c.keeper)].pos;
      const Vector2 out{-static_cast<float>(c.end), 0.0f};  // from the goal into the pitch
      if (cut_) {
        int fewest = 1 << 20;
        orbit0_ = 0.0f;
        for (float ang : {0.35f, -0.35f, 0.7f, -0.7f, 0.0f, 1.0f, -1.0f}) {
          const Vector2 cp = insideBoards(add(K, mul(Vector2Rotate(out, ang), 9.0f)));
          const int b = blockers(cp, K, live, c.keeper, false);
          if (b < fewest) {
            fewest = b;
            orbit0_ = ang;
          }
        }
      }
      const Vector3 cp = v3(insideBoards(add(K, mul(Vector2Rotate(out, orbit0_), 9.0f))), 1.5f);
      Vector3 pts[4];
      int np = 0;
      pts[np++] = v3(K, 0.9f);
      const int conceding = 1 - c.team;
      for (int k = 0; k < match::kPlayersPerTeam && np < 4; ++k) {
        const int j = conceding * match::kPlayersPerTeam + k;
        if (j == c.keeper || j >= render::kScenePlayers || !live.active[static_cast<size_t>(j)]) continue;
        const Body& b = live.players[static_cast<size_t>(j)];
        if (b.act == match::Act::React && match::dist(b.pos, K) < 13.0f) pts[np++] = v3(b.pos, 1.75f);
      }
      const Framing fr = frameAll(cp, pts, np, aspect_, 0.22f, 16.0f, 40.0f);
      const Vector3 shake = handheld(sceneT_ * 1.3f, 0.04f);
      aim(Vector3Add(cp, shake), fr.target, fr.fov, 4.0f);
      focusOn(v3(K, 0.9f), 2.5f, 0.7f);
      break;
    }
    case CineShot::GoalTeammates: {
      // The scorer and the teammate in his arms (or the nearest one, on his
      // way there), the others round them: from where nobody stands before
      // the two of them, no teammate still running up passes the lens and the
      // others are seen from the front as far as it goes; turned a little.
      constexpr float kRound = 6.2f, kTurn = 10.0f * DEG2RAD, kPast = 2.9f;
      int with = c.hugger;
      if (with < 0) {
        float nearest = 1e9f;
        for (int k = 0; k < c.mateCount && k < 6; ++k) {
          const int j = c.mates[k];
          if (j < 0 || j >= render::kScenePlayers || !live.active[static_cast<size_t>(j)]) continue;
          const float d = match::dist(live.players[static_cast<size_t>(j)].pos, S);
          if (d < nearest) nearest = d, with = j;
        }
        if (nearest > 4.0f) with = -1;
      }
      const Vector2 H = with >= 0 ? live.players[static_cast<size_t>(with)].pos : S;
      const Vector2 centre = mid(S, H);
      if (cut_) {
        std::array<Vector2, render::kScenePlayers + render::kSceneOfficials> people;
        std::array<Vector2, render::kScenePlayers> coming;
        size_t n = 0, comers = 0;
        float faces = 0.0f, heads = 0.0f;  // the way the others look
        for (int i = 0; i < render::kScenePlayers; ++i) {
          if (i == s || i == with || !live.active[static_cast<size_t>(i)]) continue;
          Vector2 q = live.players[static_cast<size_t>(i)].pos;
          for (int k = 0; k < c.mateCount && k < 6; ++k) {
            if (c.mates[k] != i) continue;
            if (match::dist(q, S) > kRound - kPast) coming[comers++] = q;
            if (c.arrived >= 0.0f) q = c.ring[k];  // (where he will stand)
            faces += S.x - q.x, heads += S.y - q.y;
          }
          people[n++] = q;
        }
        if (live.officialsVisible)
          for (const Body& o : live.officials) people[n++] = o.pos;
        const std::span<const Vector2> others(people.data(), n);
        const Vector2 look = unit(Vector2{faces, heads}, Vector2{0.0f, 0.0f}), pair = unit(sub(H, S), Vector2{0.0f, 0.0f});
        const Vector2 stands = unit(sub(match::dist(spot, S) < 0.1f ? S : spot, Vector2{0.0f, 0.0f}), Vector2{0.0f, 1.0f});
        float least = 1e9f;
        for (int k = 0; k < 48; ++k) {
          const float a = static_cast<float>(k / 2) * 15.0f * DEG2RAD, way = k % 2 == 0 ? 1.0f : -1.0f;
          float cost = 0.0f;
          for (const float t : {0.0f, 0.5f, 1.0f}) {
            const Vector2 cp = insideBoards(add(centre, mul(match::fromAngle(a + way * kTurn * kMatesShot * t), kRound)));
            cost += 4.0f * static_cast<float>(matchday::blockers(cp, S, others, 0.7f) + matchday::blockers(cp, H, others, 0.7f));
            for (size_t q = 0; q < comers; ++q) cost += segmentDistance(cp, coming[q], S) < kPast ? 4.0f : 0.0f;
            if (inGoal(cp) || inGoal(mid(cp, centre))) cost += 8.0f;
            cost += 2.0f * std::max(0.0f, kRound - 1.0f - match::dist(cp, centre));
          }
          // (the two from the side rather than one behind the other, the
          // others' faces rather than their backs, the fans behind)
          const Vector2 to = match::fromAngle(a);
          const float across = to.x * pair.x + to.y * pair.y;
          cost += 1.2f * across * across - 1.0f * (to.x * look.x + to.y * look.y) + 0.5f * (to.x * stands.x + to.y * stands.y);
          if (cost < least) least = cost, orbit0_ = a, orbitDir_ = way;
        }
      }
      const float a = orbit0_ + orbitDir_ * kTurn * shotT_;
      const Vector2 cp = insideBoards(add(centre, mul(match::fromAngle(a), kRound)));
      const float d = std::max(2.0f, match::dist(cp, centre));
      aim(v3(cp, 1.75f), v3(centre, 1.12f), fovForHeight(1.32f / clearHeight(), d, 18.0f, 44.0f), 5.0f);
      focusOn(v3(centre, 1.2f), 1.6f, 0.8f);
      break;
    }
    case CineShot::GoalCrowd: {
      // the scoring team's fans: shouting, jumping, flags (item 7)
      const BoundingBox& b = stands_.box[static_cast<size_t>(crowd)];
      Vector3 target{(b.min.x + b.max.x) * 0.5f, 0.0f, (b.min.z + b.max.z) * 0.5f};
      Vector2 into{0.0f, 0.0f};  // from the pitch into the stand
      switch (crowd) {
        case render::kLeft: into = Vector2{-1.0f, 0.0f}; target.x = b.max.x - 4.0f; break;
        case render::kRight:
          into = Vector2{1.0f, 0.0f};
          target.x = b.min.x + 4.0f;
          if (team_ == 1) target.z = match::clampf((std::max(b.min.z, -30.0f) + 6.0f) * 0.5f, b.min.z + 3.0f, 4.0f);  // the away block
          break;
        case render::kNear: into = Vector2{0.0f, 1.0f}; target.z = b.min.z + 4.0f; break;
        default: into = Vector2{0.0f, -1.0f}; target.z = b.max.z - 4.0f; break;
      }
      target.y = std::min(b.max.y - 1.0f, 3.6f);
      Vector2 t2 = g2(target);
      // on the pitch, diagonal to the stand and clear of the goal
      Vector2 across{-into.y, into.x};
      Vector2 base = sub(t2, mul(into, 22.0f));
      Vector2 a = add(base, mul(across, 13.0f)), bb = sub(base, mul(across, 13.0f));
      auto goalClear = [&](Vector2 cp) {  // how far the line of sight passes from the goal mouth
        if (std::fabs(into.x) < 0.5f) return 99.0f;
        float gx = into.x > 0.0f ? kHalfLength : -kHalfLength;
        float f = (gx - cp.x) / (t2.x - cp.x);
        float z = cp.y + (t2.y - cp.y) * match::clampf(f, 0.0f, 1.0f);
        return std::fabs(z) - kGoalHalfWidth;
      };
      Vector2 cp = goalClear(a) >= goalClear(bb) ? a : bb;
      cp = insideBoards(cp);
      if (std::fabs(into.x) > 0.5f) cp.x = match::clampf(cp.x, -(kHalfLength - 6.0f), kHalfLength - 6.0f);
      else cp.y = match::clampf(cp.y, -(kHalfWidth - 6.0f), kHalfWidth - 6.0f);
      Vector3 pos = Vector3Add(v3(cp, 1.9f), handheld(sceneT_, 0.12f));
      float fov = 28.0f - 6.0f * match::smooth01(shotT_ / 3.0f);  // a slow push in
      aim(pos, Vector3Add(target, handheld(sceneT_ + 7.0f, 0.25f)), fov, 5.0f);
      focusOn(target, 8.0f, 0.35f);
      break;
    }
    default: break;
  }
}

void CinematicDirector::finishGoal(Match& m) {
  if (startGoalReplay(m)) return;
  goalReplayNext_ = false;
  if (m.phase() != Phase::GoalPause) {
    end(Handback::Cut);
    return;
  }
  // no replay: the kick-off is set behind the last shot, then a cut to it
  settling_ = true;
  if (m.ceremony().kind == CeremonyKind::Goal) m.skipCeremony();
  view_.holdRestart = false;
}

bool CinematicDirector::startGoalReplay(const Match& m) {
  if (!goalReplayNext_ || goal_.time < 0.0f) return false;
  capture(m, true);
  goalReplayNext_ = false;
  if (goal_.clip.empty() || goal_.clip.length() < 1.0f) return false;
  std::vector<Segment> segs;
  goalSegments(segs, goalExtended_);
  if (segs.empty()) return false;
  startReplay(SceneKind::GoalReplay, goal_.clip, std::move(segs));
  extended_ = goalExtended_;
  // the keeper beaten: the other side's
  replayKeeper_ = -1;
  for (int i = 0; i < static_cast<int>(m.players.size()) && i < render::kScenePlayers; ++i)
    if (m.players[static_cast<size_t>(i)].keeper && m.players[static_cast<size_t>(i)].active && m.teamOf(i) != goal_.team) replayKeeper_ = i;
  return true;
}

void CinematicDirector::goalSegments(std::vector<Segment>& out, bool extended) const {
  const ReplayClip& c = goal_.clip;
  const float goalT = goal_.time;
  // the strike: the scorer's last kick (or header) before the goal; an own
  // goal, the last one by anybody
  const TimedEvent* k = goal_.player >= 0 ? c.findLast(EventType::Kick, goal_.player, goalT + 1e-3f) : nullptr;
  if (k == nullptr) k = c.findLast(EventType::Kick, -1, goalT + 1e-3f);
  const float kickT = match::clampf(k != nullptr ? k->time : goalT - 1.0f, c.start(), goalT);
  const float first = std::min(c.start() + kComeIn, kickT);
  const int kicker = k != nullptr ? k->event.player : -1;
  const Vector2 kickAt = kicker >= 0 ? c.playerAt(kicker, kickT) : g2(c.ballAt(kickT));
  const Vector2 goalAt{static_cast<float>(goal_.end) * kHalfLength, 0.0f};
  const float shotDist = match::dist(kickAt, goalAt);
  const bool header = k != nullptr && static_cast<KickType>(k->event.extra) == KickType::Header;
  auto seg = [&](CineShot s, float a, float b, float speed) {
    a = std::max(a, first);
    b = std::min(b, c.end());
    if (b - a > 0.3f) out.push_back(Segment{s, a, b, speed});
  };
  // chosen by the situation, never at random (item 11.1)
  if (goal_.penalty) {
    seg(CineShot::ReplayBehindGoal, kickT - 1.2f, goalT + 0.8f, 0.6f);
    seg(CineShot::ReplayCloseUp, kickT - 0.8f, goalT + 0.5f, 0.35f);  // (on to the net: the keeper beaten too)
    // the extended scene: from the touchline too (the keeper's dive)
    if (extended) seg(CineShot::ReplaySide, kickT - 1.0f, goalT + 0.4f, 0.6f);
    return;
  }
  // the whole move first: from the pass that set it up (a teammate's, not
  // long before), otherwise from a little before the strike
  float buildUp = kickT - 2.5f;
  if (const TimedEvent* pass = c.findLast(EventType::Kick, -1, kickT - 0.05f)) {
    const int p = pass->event.player;
    if (p >= 0 && p != kicker && kicker >= 0 && p / match::kPlayersPerTeam == kicker / match::kPlayersPerTeam && kickT - pass->time < 6.5f)
      buildUp = std::min(buildUp, pass->time - 1.2f);
  }
  seg(CineShot::ReplayBroadcast, buildUp, goalT + 1.0f, 1.0f);
  // (each camera on until the ball is in the net: the strike, its flight and the keeper)
  if (shotDist >= 16.0f || header) seg(CineShot::ReplayBehindGoal, kickT - 0.6f, goalT + 0.6f, 0.6f);
  else seg(CineShot::ReplayCloseUp, kickT - 0.9f, goalT + 0.4f, 0.35f);
  // low from the touchline, or slow round the scorer, in turn; the extended
  // scene (item 6.5 of the official Etapa 3) shows both, one camera more
  // (more of the goal, not a slow one)
  if (extended || goals_ % 2 == 0) seg(CineShot::ReplaySide, kickT - 1.2f, goalT + 0.4f, 0.65f);
  if (extended || goals_ % 2 != 0) seg(CineShot::ReplayCinematic, kickT - 1.0f, goalT + 0.4f, 0.3f);
}

// ---------------------------------------------------------------------------
// The replays (items 2.5 and 11)
// ---------------------------------------------------------------------------

void CinematicDirector::startReplay(SceneKind k, const ReplayClip& clip, std::vector<Segment> segments) {
  liveUnder_ = !(active() && view_.camera);  // no scene before it: the match camera stays until the screen is covered
  start(k);
  clip_ = clip;
  segments_ = std::move(segments);
  seg_ = 0;
  ++replayCut_;
  playT_ = segments_.empty() ? clip_.start() : segments_[0].from;
  stage_ = ReplayStage::WipeIn;
  stageT_ = 0.0f;
  settleAsked_ = false;
  if (k == SceneKind::GoalReplay) {
    // the strike: the close cameras are set round where it was struck
    const TimedEvent* kick = goal_.player >= 0 ? clip_.findLast(EventType::Kick, goal_.player, goal_.time + 1e-3f) : nullptr;
    if (kick == nullptr) kick = clip_.findLast(EventType::Kick, -1, goal_.time + 1e-3f);
    replayActor_ = kick != nullptr ? kick->event.player : goal_.player;
    replayOther_ = -1;
    replayEnd_ = goal_.end;
    replayKickT_ = kick != nullptr ? kick->time : goal_.time - 1.0f;
    replayAnchor_ = replayActor_ >= 0 ? clip_.playerAt(replayActor_, replayKickT_) : g2(clip_.ballAt(replayKickT_));
    // the teammate whose pass set it up (kept in the picture until the strike)
    replayPasser_ = -1;
    replayPassT_ = -1.0f;
    if (const TimedEvent* pass = clip_.findLast(EventType::Kick, -1, replayKickT_ - 0.05f)) {
      const int p = pass->event.player;
      if (p >= 0 && replayActor_ >= 0 && p != replayActor_ && p / match::kPlayersPerTeam == replayActor_ / match::kPlayersPerTeam &&
          replayKickT_ - pass->time < 6.5f) {
        replayPasser_ = p;
        replayPassT_ = pass->time;
      }
    }
  } else {
    replayKeeper_ = replayPasser_ = -1;
    replayPassT_ = -1.0f;
  }
  smoothSubject_ = clip_.ballAt(playT_);
  actor_ = replayActor_;
}

void CinematicDirector::updateReplay(Match& m) {
  defaultsFor(scene_);
  stageT_ += dt_;
  // the wall time of the cameras (the progress bar)
  float total = 0.0f, done = 0.0f;
  for (size_t i = 0; i < segments_.size(); ++i) {
    const Segment& s = segments_[i];
    float w = (s.to - s.from) / std::max(0.05f, s.speed);
    total += w;
    if (i < seg_) done += w;
    else if (i == seg_ && stage_ == ReplayStage::Play) done += (playT_ - s.from) / std::max(0.05f, s.speed);
  }
  if (stage_ == ReplayStage::WipeOut || stage_ == ReplayStage::Reveal) done = total;
  view_.replayProgress = total > 0.0f ? match::clampf(done / total, 0.0f, 1.0f) : 0.0f;

  switch (stage_) {
    case ReplayStage::WipeIn:
      // the transition rises over the shot on screen (the match goes on behind it)
      view_.wipe = match::clampf(stageT_ / kWipeIn, 0.0f, 1.0f);
      if (liveUnder_) view_.camera = false;
      if (stageT_ >= kWipeIn) {
        stage_ = scene_ == SceneKind::GoalReplay ? ReplayStage::Settle : ReplayStage::Cover;
        stageT_ = 0.0f;
      }
      return;
    case ReplayStage::Settle:
      // a goal: the kick-off set while the screen is covered (a goal at the
      // end of the half: the half ends after the replay)
      view_.wipe = 1.0f;
      view_.holdRestart = false;
      if (liveUnder_) view_.camera = false;
      if (m.phase() == Phase::GoalPause && !m.timeUp()) {
        if (!settleAsked_) {
          settleAsked_ = true;
          if (m.ceremony().kind == CeremonyKind::Goal) m.skipCeremony();
        }
        if (stageT_ < kSettleMax) return;
      }
      view_.holdRestart = true;
      stage_ = ReplayStage::Cover;
      stageT_ = 0.0f;
      return;
    case ReplayStage::Cover:
      // the logo; the replay waits at its first moment behind it
      view_.wipe = 1.0f;
      view_.freeze = true;
      view_.replay = true;
      view_.camera = true;
      view_.pace = 0.0f;
      if (!segments_.empty()) {
        cut_ = true;
        setShot(segments_[0].shot);
        replayCamera(segments_[0]);
      }
      if (stageT_ >= kWipeHold) {
        stage_ = ReplayStage::Play;
        stageT_ = 0.0f;
        seg_ = 0;
        if (!segments_.empty()) playT_ = segments_[0].from;
      }
      return;
    case ReplayStage::Play: {
      view_.freeze = true;
      view_.replay = true;
      view_.wipe = 1.0f - match::clampf(stageT_ / kWipeClear, 0.0f, 1.0f);
      if (seg_ >= segments_.size()) {
        stage_ = ReplayStage::WipeOut;
        stageT_ = 0.0f;
        return;
      }
      // the clip moves on first, so the camera frames the moment this frame
      // shows (a new angle starts with its own camera, not one frame of the last)
      const float before = playT_;
      playT_ += dt_ * segments_[seg_].speed;
      bool last = false;
      if (playT_ >= segments_[seg_].to) {
        if (seg_ + 1 < segments_.size()) {
          ++seg_;
          ++replayCut_;
          playT_ = segments_[seg_].from;
          setShot(segments_[seg_].shot);
          smoothSubject_ = clip_.ballAt(playT_);
        } else {
          playT_ = segments_[seg_].to;
          last = true;
        }
      }
      const Segment& s = segments_[seg_];
      view_.replaySpeed = s.speed;
      // (its last frame stops at the end of the segment, short of a full step)
      view_.pace = last && dt_ > 1e-5f ? std::max(0.0f, (playT_ - before) / dt_) : s.speed;
      if (shot_ != s.shot) setShot(s.shot);
      replayCamera(s);
      if (last) {
        stage_ = ReplayStage::WipeOut;
        stageT_ = 0.0f;
      }
      return;
    }
    case ReplayStage::WipeOut:
      // the transition back over the last moment of the replay
      view_.freeze = true;
      view_.replay = true;
      view_.pace = 0.0f;
      view_.wipe = match::clampf(stageT_ / kWipeIn, 0.0f, 1.0f);
      if (!segments_.empty()) replayCamera(segments_[std::min(seg_, segments_.size() - 1)]);
      if (stageT_ >= kWipeIn) {
        // a penalty's foul again: its preparation follows under the transition
        if (penaltyReplay_ && m.phase() == Phase::Restart && m.restart.kind == RestartKind::Penalty) {
          startPrep(m, SceneKind::PenaltyPrep);
          clearWipe_ = kWipeClear;
          return;
        }
        // covered: the match camera takes over with a cut, the game goes on behind
        stage_ = ReplayStage::Reveal;
        stageT_ = 0.0f;
        handback_ = Handback::Cut;
      }
      return;
    case ReplayStage::Reveal:
      view_.camera = false;
      view_.wipe = 1.0f - match::clampf(stageT_ / kWipeClear, 0.0f, 1.0f);
      if (stageT_ >= kWipeClear) end(Handback::None);
      return;
  }
}

void CinematicDirector::replayCamera(const Segment& s) {
  const bool goal = scene_ == SceneKind::GoalReplay;
  // the subject: the ball (a goal), the two players of the foul
  Vector3 subject;
  if (goal) {
    subject = clip_.ballAt(playT_);
    subject.y = match::clampf(subject.y, 0.3f, 3.0f);
  } else {
    Vector2 a = replayActor_ >= 0 ? clip_.playerAt(replayActor_, playT_) : replayAnchor_;
    Vector2 b = replayOther_ >= 0 ? clip_.playerAt(replayOther_, playT_) : a;
    subject = v3(mid(a, b), 0.9f);
  }
  // the subject put somewhere else between two moments of the clip (the
  // ball placed for a restart inside the window): a cut, not a pan across
  // the pitch (a ball in flight moves well under a metre a frame)
  if (!cut_ && Vector3Distance(subject, lastSubject_) > kReplayJump) cut_ = true;
  lastSubject_ = subject;
  float k = cut_ ? 1.0f : 1.0f - std::exp(-6.0f * dt_);
  smoothSubject_ = Vector3Lerp(smoothSubject_, subject, k);
  const Vector3 sub3 = smoothSubject_;
  const Vector2 sg = g2(sub3);
  const float endX = static_cast<float>(replayEnd_) * kHalfLength;
  // A goal: every camera keeps in the picture what makes the move (official
  // Etapa 3, bug 3 of item 9): the ball always; the teammate whose pass set
  // it up until the strike; the striker until just after it; the keeper
  // from just before it (the ball on its way to him) to the net. No camera
  // stays on what is near it while the ball goes out of the picture.
  Vector3 keys[8];
  int nk = 0;
  float focusFar = 0.0f;  // how deep they are (the focus range)
  if (goal) {
    keys[nk++] = clip_.ballAt(playT_);  // where it really is (high in the air too), not the camera's eased subject
    auto add2 = [&](int who, float top) {
      if (who < 0 || nk > 6) return;
      const Vector2 p = clip_.playerAt(who, playT_);
      keys[nk++] = v3(p, top);
      keys[nk++] = v3(p, 0.05f);
    };
    if (replayPasser_ >= 0 && playT_ < replayKickT_ - 0.2f && playT_ > replayPassT_ - 1.5f) add2(replayPasser_, 1.8f);
    if (playT_ < replayKickT_ + 0.3f) add2(replayActor_, 1.85f);
    if (playT_ > replayKickT_ - 0.4f) add2(replayKeeper_, 1.95f);
  } else {
    // A foul: the one brought down, wherever he ends up, and the one who did
    // it (unless he is far away), from head to foot; the ball as long as it
    // is played there.
    const std::array<int, 2> two{replayOther_ >= 0 ? replayOther_ : replayActor_, replayOther_ >= 0 ? replayActor_ : -1};
    Vector2 first = replayAnchor_;
    for (const int who : two) {
      if (who < 0) continue;
      const Body b = clip_.playerBody(who, playT_);
      if (who == two[0]) first = b.pos;
      else if (match::dist(b.pos, first) > (s.shot == CineShot::ReplayBroadcast ? kFoulWide : kFoulApart)) continue;
      const bool down = b.act == match::Act::Fall || b.act == match::Act::Slide;
      const Vector2 out = mul(down ? facingDir(b) : Vector2{0.0f, 0.0f}, 0.8f);
      keys[nk++] = v3(add(b.pos, out), down ? 0.45f : b.height);
      keys[nk++] = v3(sub(b.pos, out), 0.05f);
    }
    const Vector3 ball = clip_.ballAt(playT_);
    if (playT_ < replayKickT_ + 0.2f && ball.y < 2.5f && match::dist(g2(ball), first) < kFoulBall) keys[nk++] = ball;
  }
  auto frameKeys = [&](Vector3 pos, float margin, float lo, float hi, float rate, bool xray = false) {
    Framing f = frameAll(pos, keys, nk, aspect_, margin, lo, hi);
    aim(pos, f.target, f.fov, rate, xray);
    // in focus: the ball after the strike (and all of them), the striker before it
    float near = 1e9f, far = 0.0f;
    for (int i = 0; i < nk; ++i) {
      float d = Vector3Distance(pos, keys[i]);
      near = std::min(near, d), far = std::max(far, d);
    }
    focusFar = far - near;
  };
  switch (s.shot) {
    case CineShot::ReplayBroadcast: {
      // the main camera's view (from over the near stand), tighter on a foul
      if (goal) frameKeys(Vector3{sg.x * 0.85f, 21.0f, sg.y + 46.0f}, 0.25f, 22.0f, 40.0f, 4.0f, true);
      else frameKeys(Vector3{sg.x * 0.9f, 14.0f, sg.y + 30.0f}, 0.45f, 12.0f, 26.0f, 4.0f, true);
      break;
    }
    case CineShot::ReplayBehindGoal: {
      float x = static_cast<float>(replayEnd_) * std::min(kHalfLength + stands_.front - 1.0f, kHalfLength + 7.0f);
      Vector3 pos{x, 3.4f, match::clampf(replayAnchor_.y * 0.2f, -3.0f, 3.0f)};
      if (goal) {
        frameKeys(pos, 0.18f, 26.0f, 58.0f, 6.0f);
      } else {
        frameKeys(pos, 0.45f, 14.0f, 45.0f, 6.0f);
      }
      break;
    }
    case CineShot::ReplaySide: {
      // low on the near touchline, turning with the ball
      float x = match::clampf((replayAnchor_.x + endX) * 0.5f, -48.0f, 48.0f);
      if (goal) frameKeys(Vector3{x, 1.7f, kHalfWidth + 3.4f}, 0.2f, 22.0f, 56.0f, 5.0f);
      else {
        constexpr std::array<float, 5> kAlong{0.0f, 7.0f, -7.0f, 14.0f, -14.0f};
        auto from = [&](int k) { return Vector2{match::clampf(replayAnchor_.x + kAlong[static_cast<size_t>(k)], -50.0f, 50.0f), kHalfWidth + 3.4f}; };
        if (cut_) place_ = clearestAgain(static_cast<int>(kAlong.size()), from, clip_, {replayOther_, replayActor_}, s.from, s.to, replayKickT_);
        frameKeys(v3(from(place_), 1.7f), 0.45f, 9.0f, 40.0f, 5.0f);
      }
      break;
    }
    case CineShot::ReplayCloseUp: {
      // close on the strike (on the foul), slow motion; a goal's then draws
      // back and up behind the striker as the ball goes, the ball and the
      // keeper in the picture to the net
      Vector2 at = replayAnchor_;
      Vector2 dir = goal ? unit(sub(Vector2{endX, 0.0f}, at), Vector2{1.0f, 0.0f})
                         : unit(sub(replayOther_ >= 0 ? clip_.playerAt(replayOther_, replayKickT_) : at,
                                    replayActor_ >= 0 ? clip_.playerAt(replayActor_, replayKickT_) : at),
                                Vector2{1.0f, 0.0f});
      auto from = [&](Vector2 off) { return insideBoards(add(at, add(mul(dir, off.x), mul(sideOf(dir), off.y)))); };
      const Vector2 cp = from(Vector2{-1.6f, 4.2f});
      Vector2 who = replayActor_ >= 0 ? clip_.playerAt(replayActor_, playT_) : at;
      if (goal) {
        const float back = match::smooth01((playT_ - replayKickT_) / 0.45f);
        Vector2 cp1 = insideBoards(sub(add(at, mul(sideOf(dir), 2.4f)), mul(dir, 4.5f)));
        Vector3 pos = Vector3Lerp(v3(cp, 1.0f), v3(cp1, 2.1f), back);
        frameKeys(pos, 0.15f, 24.0f, 58.0f, 5.0f);
        if (playT_ < replayKickT_) focusOn(v3(who, 0.9f), 0.9f, 1.0f);
        else focusOn(sub3, std::max(2.0f, 0.5f * focusFar + 1.0f), 0.55f);
      } else {
        // (square to the way he came at him: neither hides the other)
        constexpr std::array<Vector2, 8> kPlaces{{{-1.6f, 4.2f}, {-1.6f, -4.2f}, {1.2f, 4.4f}, {1.2f, -4.4f}, {-3.2f, 3.6f}, {-3.2f, -3.6f}, {3.2f, 3.8f}, {3.2f, -3.8f}}};
        if (cut_) {
          place_ = clearestAgain(static_cast<int>(kPlaces.size()), [&](int k) { return from(kPlaces[static_cast<size_t>(k)]); }, clip_, {replayOther_, replayActor_}, s.from,
                                 s.to, replayKickT_);
        }
        frameKeys(v3(from(kPlaces[static_cast<size_t>(place_)]), 1.0f), 0.18f, 26.0f, 58.0f, 4.0f);
        focusOn(v3(sg, 0.8f), 0.9f + 0.5f * focusFar, 1.0f);
      }
      break;
    }
    case CineShot::ReplayCinematic: {
      // round the scorer as he strikes it, very slow; then after the ball
      // (the keeper and the net in the picture)
      if (cut_) orbit0_ = match::angleOf(sub(Vector2{0.0f, kHalfWidth + 10.0f}, replayAnchor_));
      Vector2 who = replayActor_ >= 0 ? clip_.playerAt(replayActor_, playT_) : replayAnchor_;
      float a = orbit0_ + 0.35f * shotT_;
      Vector2 cp = insideBoards(add(replayAnchor_, mul(match::fromAngle(a), 5.0f)));
      const Vector3 pos = v3(cp, 0.9f + 0.3f * match::smooth01(shotT_ / 4.0f));
      if (goal && playT_ >= replayKickT_) {
        frameKeys(Vector3Add(pos, Vector3{0.0f, 0.8f * match::smooth01((playT_ - replayKickT_) / 0.4f), 0.0f}), 0.15f, 26.0f, 58.0f, 4.0f);
        focusOn(sub3, std::max(2.0f, 0.5f * focusFar + 1.0f), 0.55f);
      } else {
        aim(pos, v3(who, 0.9f), 30.0f, 5.0f);
        focusOn(v3(who, 0.9f), 0.9f, 1.0f);
      }
      break;
    }
    case CineShot::ReplayReverse: {
      // the foul from the far side
      constexpr std::array<Vector2, 7> kPlaces{{{3.0f, -13.0f}, {-3.0f, -13.0f}, {7.0f, -11.5f}, {-7.0f, -11.5f}, {0.0f, -13.5f}, {10.0f, -9.0f}, {-10.0f, -9.0f}}};
      auto from = [&](int k) { return add(replayAnchor_, kPlaces[static_cast<size_t>(k)]); };
      if (cut_) place_ = clearestAgain(static_cast<int>(kPlaces.size()), from, clip_, {replayOther_, replayActor_}, s.from, s.to, replayKickT_);
      frameKeys(v3(insideBoards(from(place_)), 2.2f), 0.4f, 17.0f, 40.0f, 5.0f);
      focusOn(Vector3{sg.x, 0.8f, sg.y}, 2.0f + 0.5f * focusFar, 0.7f);
      break;
    }
    default: aim(Vector3{sg.x * 0.85f, 21.0f, sg.y + 46.0f}, sub3, 24.0f, 4.0f, true); break;
  }
}

int CinematicDirector::replaySegment() const {
  if (scene_ != SceneKind::FoulReplay && scene_ != SceneKind::GoalReplay) return -1;
  return stage_ == ReplayStage::Play ? static_cast<int>(seg_) : -1;
}

bool CinematicDirector::fillReplay(render::SceneFrame& f, float before) const {
  if (clip_.empty() || playT_ - before < clip_.start() - 1e-4f) return false;
  clip_.sample(playT_ - before, f);
  return true;
}

// ---------------------------------------------------------------------------
// A big chance missed (item 13)
// ---------------------------------------------------------------------------

void CinematicDirector::updateMiss(Match& m, const render::SceneFrame& live) {
  const Ceremony& c = m.ceremony();
  const bool on = c.kind == CeremonyKind::Miss && c.actor == actor_;
  const float length = decisive_ ? std::max(4.2f, on ? c.length + 0.3f : 4.2f) : 2.6f;  // (decisive: as long as his reaction)
  if (actor_ < 0 || actor_ >= render::kScenePlayers || sceneT_ >= length || (!on && sceneT_ > 1.2f) ||
      (m.phase() != Phase::Restart && m.phase() != Phase::Kickoff)) {
    end(Handback::Smooth);
    return;
  }
  if (shot_ == CineShot::None) setShot(decisive_ ? CineShot::MissDecisive : CineShot::MissReaction);
  defaultsFor(SceneKind::Miss);
  const Body& b = live.players[static_cast<size_t>(actor_)];
  const Vector2 S = b.pos;
  const int t = team_ >= 0 ? team_ : m.teamOf(actor_);
  const Vector2 goal{static_cast<float>(m.attackDir(t)) * kHalfLength, 0.0f};
  const Vector2 toGoal = unit(sub(goal, S), Vector2{1.0f, 0.0f});
  const Vector2 n = sideOf(toGoal);
  if (decisive_) {
    // low, slowly closer: him on his knees, face down on the grass, up on
    // his knees again (the frame holds him kneeling or lying)
    float k = match::smooth01(sceneT_ / length);
    float d = match::lerpf(7.5f, 4.0f, k);
    Vector2 cp = insideBoards(add(add(S, mul(toGoal, d * 0.85f)), mul(n, d * 0.5f)));
    aim(v3(cp, match::lerpf(1.0f, 0.8f, k)), v3(S, 0.6f), 24.0f, 4.0f);
    focusOn(v3(S, 0.6f), 0.9f, 1.0f);
  } else {
    // his face: from between him and the goal
    Vector2 cp = insideBoards(add(add(S, mul(toGoal, 4.2f)), mul(n, 2.2f)));
    aim(v3(cp, 1.6f), v3(S, 1.45f), 26.0f, 5.0f);
    focusOn(v3(S, 1.4f), 0.9f, 0.9f);
  }
}

// ---------------------------------------------------------------------------
// The preparation of set pieces (item 10)
// ---------------------------------------------------------------------------

void CinematicDirector::updatePrep(Match& m, const render::SceneFrame& live) {
  const RestartState& r = m.restart;
  const bool same = m.phase() == Phase::Restart && r.kind == restartKind_ && match::dist(r.spot, restartSpot_) < 0.5f;
  if (!same) {
    end(Handback::Smooth);  // taken (or replaced by another restart)
    return;
  }
  if (r.taker >= 0) actor_ = r.taker;
  if (actor_ < 0 || actor_ >= render::kScenePlayers) {
    end(Handback::Smooth);
    return;
  }
  const Body& tb = live.players[static_cast<size_t>(actor_)];
  const Vector2 T = tb.pos, B = r.spot;
  const Vector2 attack{static_cast<float>(m.attackDir(r.team)), 0.0f};
  CineShot want = shot_;
  // from `cp`, between the black bars: all of him, from the grass to the top
  // of his head; or him and the ball he picks up, carries or puts down
  auto whole = [&](Vector3 cp, const Body& b, float margin, float lo, float hi) {
    const Vector3 pts[2] = {v3(b.pos, 1.03f * b.height), v3(b.pos, 0.0f)};
    return frameAll(cp, pts, 2, aspect_, margin, lo, hi, clearHeight());
  };
  auto withBall = [&](Vector3 cp, const Body& b, Vector3 ball, float lo, float hi) {
    if (b.holdingBall) ball = match::hold::ballPoint(b, false);
    // (being put down: room for it on the grass already)
    const float low = b.act == match::Act::PlaceBall ? 0.0f : ball.y - 0.15f;
    const Vector3 pts[2] = {Vector3{ball.x, low, ball.z}, v3(b.pos, 1.03f * b.height)};
    return frameAll(cp, pts, 2, aspect_, 0.14f, lo, hi, clearHeight());
  };
  // (the shot of the ball put down on the grass comes when it is on its way
  // down there, not with it still at his chest)
  const bool stillUp = tb.holdingBall && match::hold::ballPoint(tb, false).y > kComesDown;
  // The shot of him on his way to `to`: of `n` places (`at(k)`) the one where
  // nobody gets between him and the camera, or against it, taken at the cut.
  auto clearWay = [&](int n, auto at, Vector2 to) {
    const float far = match::dist(T, to), pace = std::max(match::len(tb.vel), 2.6f);
    place_ = clearest(n, [&](int k, float t) {
      return Sight{at(k), {far > 0.1f ? add(T, mul(sub(to, T), std::min(1.0f, pace * t / far))) : T}, 1, 4.6f};
    }, live, sceneBit(actor_), match::clampf(far / pace, 1.4f, 4.0f));
  };
  // (following him at a run the camera would trail behind him: it is aimed
  // where he will be when it gets there)
  constexpr float kFollows = 4.0f;
  auto follow = [&](Vector3 cp, float lo, float hi, Vector3 shake) {
    Body b = tb;
    b.pos = add(tb.pos, mul(tb.vel, 1.0f / kFollows));
    const Framing fr = whole(cp, b, 0.35f, lo, hi);
    aim(Vector3Add(cp, shake), cut_ ? whole(cp, tb, 0.35f, lo, hi).target : fr.target, fr.fov, kFollows);
    focusOn(v3(T, 1.2f), 1.2f, 0.9f);
  };

  switch (scene_) {
    case SceneKind::GoalKickPrep: {
      // the keeper fetching the ball, putting it down, walking back
      const float least = shot_ == CineShot::PrepPlacing ? kPlacingShotMin : shot_ == CineShot::PrepStepBack ? kPrepShotMin : 0.0f;
      if (r.stage == PrepStage::Fetch || r.stage == PrepStage::Carry) want = CineShot::PrepTaker;
      else if (r.stage == PrepStage::Place) want = stillUp && shot_ == CineShot::PrepTaker ? CineShot::PrepTaker : CineShot::PrepPlacing;
      else if (r.stage == PrepStage::StepBack) want = CineShot::PrepStepBack;
      else if (r.stage != PrepStage::RunUp && shotT_ < least) want = shot_;
      else {
        end(Handback::Smooth);
        return;
      }
      // (all but back at his mark already: no walk left to show)
      if (shot_ == CineShot::PrepPlacing && (shotT_ < least || (want == CineShot::PrepStepBack && match::dist(T, r.mark) < 0.8f))) want = shot_;
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      const float endX = B.x >= 0.0f ? kHalfLength : -kHalfLength;
      const Vector2 kick = unit(r.kickDir, Vector2{-endX / kHalfLength, 0.0f});
      if (shot_ == CineShot::PrepTaker) {
        // a long lens from beside the box, on the side the kick is taken from
        // (or across from it), the same one all the way
        constexpr std::array<Vector2, 6> kPlaces{{{18.0f, 1.0f}, {12.0f, 1.0f}, {7.0f, 1.0f}, {18.0f, -1.0f}, {12.0f, -1.0f}, {7.0f, -1.0f}}};
        auto from = [&](int k) {
          const Vector2 p = kPlaces[static_cast<size_t>(k)];
          return Vector2{endX - (endX > 0.0f ? 1.0f : -1.0f) * p.x, (B.y >= 0.0f ? p.y : -p.y) * (match::kPenaltyAreaHalfWidth + 6.0f)};
        };
        if (cut_) clearWay(static_cast<int>(kPlaces.size()), from, r.stage == PrepStage::Fetch ? Vector2{m.ball.pos.x, m.ball.pos.z} : B);
        const Vector2 cp = from(place_);
        float d = match::dist(cp, T);
        aim(v3(cp, 2.4f), v3(T, 1.15f), fovForHeight(2.2f, d, 10.0f, 30.0f), 5.0f);
        focusOn(v3(T, 1.1f), 1.5f, 0.8f);
      } else if (shot_ == CineShot::PrepPlacing) {
        Vector2 cp = insideBoards(add(add(B, mul(kick, 3.0f)), mul(sideOf(kick), 1.2f)));
        aim(v3(cp, 0.65f), v3(B, 0.35f), 34.0f, 6.0f);
        focusOn(v3(B, 0.3f), 0.6f, 1.0f);
      } else {
        Vector2 cp = insideBoards(add(add(B, mul(kick, 5.5f)), mul(sideOf(kick), 1.8f)));
        aim(v3(cp, 1.4f), v3(T, 1.3f), 30.0f, 4.0f);
        focusOn(v3(T, 1.2f), 1.0f, 0.9f);
      }
      break;
    }
    case SceneKind::CornerPrep: {
      // with a hand-held camera (item 6.3 of the official Etapa 3): him
      // already by the flag, the ball picked up there and put down in the
      // arc, his steps back, the arm raised to the box; then the corner
      // camera (the corner is not held for it)
      const bool staged = r.stage != PrepStage::None;
      const bool armUp = tb.act == match::Act::React && match::gestureOf(tb.actParam) == match::Gesture::RaiseArm;
      // (the ball shot, once cut to, has its moment even though the corner
      // is ready by then: it is not held, and the controls come back with
      // the handback a moment later)
      const bool ballShotDue = !staged && shot_ == CineShot::PrepPlacing && shotT_ < kCornerBallShot;
      if (r.stage == PrepStage::RunUp || sceneT_ > 16.0f) {
        end(Handback::Smooth);
        return;
      }
      if (staged) {
        switch (r.stage) {
          case PrepStage::Fetch: want = CineShot::PrepTaker; break;
          case PrepStage::Carry: want = CineShot::PrepPickUp; break;
          case PrepStage::Place: want = stillUp && shot_ == CineShot::PrepPickUp ? CineShot::PrepPickUp : CineShot::PrepPlacing; break;
          case PrepStage::StepBack: want = CineShot::PrepStepBack; break;
          default: want = CineShot::PrepSignal; break;  // the arm raised (and its moment out once set)
        }
        // each shot has its moment (the stages can follow each other within
        // a fraction of a second)
        const float least = shot_ == CineShot::PrepTaker     ? kPrepShotMin
                            : shot_ == CineShot::PrepPickUp  ? kPickUpShot
                            : shot_ == CineShot::PrepPlacing ? kCornerPlacingShot
                            : shot_ == CineShot::PrepStepBack ? kPrepShotMin
                                                              : 0.0f;
        if (shot_ != CineShot::None && want != shot_ && shotT_ < least) want = shot_;
        const bool setNow = r.ready || r.stage == PrepStage::Set;
        // the arm seen (or already down: nothing more to show of him): the
        // corner camera; in the extended scene first the box waiting for it
        // (item 6.5 of the official Etapa 3: the kick waits for it)
        const bool signalled = setNow && want == CineShot::PrepSignal && !armUp &&
                               (shot_ != CineShot::PrepSignal || shotT_ >= kSignalShot);
        if (shot_ == CineShot::PrepBox) {
          if (shotT_ >= kBoxShot) {
            end(Handback::Smooth);
            return;
          }
          want = CineShot::PrepBox;
        } else if (signalled) {
          if (!extended_) {
            end(Handback::Smooth);
            return;
          }
          want = CineShot::PrepBox;
        }
      } else {
        if (r.ready && !ballShotDue && shot_ != CineShot::None) {
          end(Handback::Smooth);
          return;
        }
        // (no preparation of its own: walking up to the ball, then over it)
        bool there = r.placed && match::dist(T, B) < 1.6f;
        if (shot_ == CineShot::None || shot_ == CineShot::PrepTaker) want = there && shotT_ > 1.0f ? CineShot::PrepPlacing : CineShot::PrepTaker;
        if (shot_ == CineShot::PrepPlacing && shotT_ > 1.8f) {
          end(Handback::Smooth);
          return;
        }
      }
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      const Vector2 in = unit(Vector2{-B.x * 0.25f, -B.y}, Vector2{0.0f, -1.0f});  // from the flag into the pitch
      const Vector2 along = sideOf(in);
      const Vector2 flag{B.x >= 0.0f ? kHalfLength : -kHalfLength, B.y >= 0.0f ? kHalfWidth : -kHalfWidth};
      const Vector3 shake = handheld(sceneT_ * 1.6f, 0.05f);
      if (shot_ == CineShot::PrepTaker) {
        // from the pitch: him by the flag (the flag and the stand behind him)
        const Vector3 cp = v3(insideBoards(add(add(B, mul(in, 8.5f)), mul(along, 2.0f))), 1.6f);
        const Vector3 pts[3] = {v3(T, 1.03f * tb.height), v3(T, 0.0f), v3(flag, 1.3f)};
        const Framing fr = frameAll(cp, pts, 3, aspect_, 0.2f, 22.0f, 44.0f, clearHeight());
        aim(Vector3Add(cp, shake), fr.target, fr.fov, 4.0f);
        focusOn(v3(T, 1.3f), 1.6f, 0.8f);
      } else if (shot_ == CineShot::PrepPickUp) {
        // closer, following him: he bends down to the ball looking out of the
        // pitch, then turns to the flag with it. The camera is between the two
        // ways he looks (never behind his back), where nobody hides him, nor
        // the flag in the wind.
        constexpr std::array<Vector2, 7> kPlaces{{{4.4f, 0.0f}, {4.1f, 1.5f}, {4.1f, -1.5f}, {3.7f, 2.4f}, {3.7f, -2.4f}, {3.1f, 3.1f}, {3.1f, -3.1f}}};
        auto from = [&](int k, Vector2 him) { return insideBoards(placed(him, axis_, kPlaces[static_cast<size_t>(k)])); };
        if (cut_) {
          const Vector2 ball = m.ballGround(), first = unit(sub(ball, T), mul(in, -1.0f)), then = unit(sub(B, ball), first);
          axis_ = unit(add(first, then), first);
          const Vector2 there = sub(B, mul(then, match::hold::kPlaceAhead));  // (where he puts it down)
          std::array<int, kPlaces.size()> order{};
          std::iota(order.begin(), order.end(), 0);
          std::stable_partition(order.begin(), order.end(), [&](int k) {
            return std::min(match::segmentDistance(flag, from(k, T), T), match::segmentDistance(flag, from(k, there), there)) > 0.5f;
          });
          place_ = order[static_cast<size_t>(clearest(static_cast<int>(order.size()), [&](int k, float t) {
            const Vector2 him = add(T, mul(sub(there, T), match::smooth01((t - 0.9f) / 1.0f)));
            return Sight{from(order[static_cast<size_t>(k)], him), {him}, 1};
          }, live, sceneBit(actor_), 1.9f))];
        }
        const Vector3 cp = v3(from(place_, T), 1.2f);
        const Framing fr = withBall(cp, tb, m.ball.pos, 18.0f, 40.0f);
        aim(Vector3Add(cp, Vector3Scale(shake, 0.7f)), fr.target, fr.fov, 5.0f);
        focusOn(v3(T, 1.0f), 0.9f, 0.9f);
      } else if (shot_ == CineShot::PrepPlacing) {
        Vector2 cp = insideBoards(add(add(B, mul(in, 2.6f)), mul(along, 0.8f)));
        aim(Vector3Add(v3(cp, 0.6f), Vector3Scale(shake, 0.5f)), v3(B, 0.3f), 34.0f, 6.0f);
        focusOn(v3(B, 0.3f), 0.6f, 1.0f);
      } else if (shot_ == CineShot::PrepSignal) {
        // low, from the box: him with the arm up to it, the flag and the stand behind
        const Vector2 box{B.x >= 0.0f ? kHalfLength - 11.0f : -(kHalfLength - 11.0f), 0.0f};
        const Vector2 toBox = unit(sub(box, T), in);
        const Vector2 cp = insideBoards(add(add(T, mul(toBox, 6.5f)), mul(sideOf(toBox), 1.2f)));
        const float d = match::dist(cp, T);
        aim(Vector3Add(v3(cp, 1.0f), Vector3Scale(shake, 0.6f)), v3(T, 1.45f), fovForHeight(1.45f, d, 16.0f, 34.0f), 4.0f);
        focusOn(v3(T, 1.4f), 1.0f, 0.9f);
      } else if (shot_ == CineShot::PrepBox) {
        // high behind the goal, on the far side from the flag: the box
        // waiting for the corner, attackers and defenders side by side
        const float ex = B.x >= 0.0f ? 1.0f : -1.0f, sy = B.y >= 0.0f ? 1.0f : -1.0f;
        const Vector3 cp = v3(insideBoards(Vector2{ex * (kHalfLength + 3.4f), -sy * 6.5f}), 5.4f);
        Vector3 pts[16];
        int np = 0;
        pts[np++] = v3(Vector2{ex * (kHalfLength - 8.0f), 0.0f}, 0.6f);  // (between the spot and the six-yard box, always)
        for (int i = 0; i < render::kScenePlayers && np < 16; ++i) {
          if (!live.active[static_cast<size_t>(i)] || i == actor_) continue;
          const Vector2 P = live.players[static_cast<size_t>(i)].pos;
          if (P.x * ex > kHalfLength - match::kPenaltyAreaDepth && std::fabs(P.y) < match::kPenaltyAreaHalfWidth)
            pts[np++] = v3(P, 1.85f);
        }
        const Framing fr = frameAll(cp, pts, np, aspect_, 0.08f, 22.0f, 54.0f);
        aim(Vector3Add(cp, Vector3Scale(shake, 0.5f)), fr.target, fr.fov, 3.0f);
        focusOn(v3(Vector2{ex * (kHalfLength - 7.0f), 0.0f}, 1.2f), 7.0f, 0.3f);
      } else {
        Vector2 cp = insideBoards(add(add(B, mul(in, 6.0f)), mul(along, -1.5f)));
        aim(Vector3Add(v3(cp, 1.5f), shake), v3(T, 1.3f), 30.0f, 4.0f);
        focusOn(v3(T, 1.3f), 1.0f, 0.9f);
      }
      break;
    }
    case SceneKind::ThrowInPrep: {
      // now and then: the taker walking up, the ball picked up and held
      // overhead (item 10.1); a human taker gets the game back at once
      if (r.ready && (humanTaker_ || (shot_ == CineShot::PrepPickUp && shotT_ >= kPrepShotMin))) {
        end(Handback::Smooth);
        return;
      }
      if (sceneT_ > 9.0f) {
        end(Handback::Smooth);
        return;
      }
      want = r.ready ? CineShot::PrepPickUp : CineShot::PrepTaker;
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      const float sz = B.y >= 0.0f ? 1.0f : -1.0f;
      const Vector2 in{0.0f, -sz};
      const Vector2 along = attack;
      if (shot_ == CineShot::PrepTaker) {
        // him walking up to it, from the line further on or from the pitch
        // (the assistant is on the line too), a long lens that opens as he comes
        constexpr std::array<Vector2, 8> kPlaces{{{7.0f, -1.5f}, {6.0f, 2.6f}, {-7.0f, -1.5f}, {-6.0f, 2.6f}, {4.0f, 4.8f}, {-4.0f, 4.8f}, {8.5f, 1.0f}, {-8.5f, 1.0f}}};
        auto from = [&](int k) {
          const Vector2 p = kPlaces[static_cast<size_t>(k)];
          return insideBoards(add(B, add(mul(along, p.x), mul(in, p.y))));
        };
        if (cut_) clearWay(static_cast<int>(kPlaces.size()), from, B);
        follow(v3(from(place_), 1.2f), 9.0f, 40.0f, Vector3{});
      } else {
        // from the pitch: down to the ball and up with it, from the waist up
        // once he holds it over his head
        const Vector3 cp = v3(insideBoards(add(add(T, mul(in, 3.9f)), mul(along, 1.4f))), 1.4f);
        const Vector3 ball = tb.holdingBall ? match::hold::ballPoint(tb, false) : m.ball.pos;
        const Vector3 pts[3] = {v3(T, 1.03f * tb.height), Vector3{ball.x, ball.y + 0.14f, ball.z}, v3(T, match::clampf(ball.y - 0.5f, 0.0f, 0.8f))};
        const Framing fr = frameAll(cp, pts, 3, aspect_, 0.14f, 20.0f, 44.0f, clearHeight());
        aim(cp, fr.target, fr.fov, 5.0f);
        focusOn(v3(T, 1.4f), 0.9f, 1.0f);
      }
      break;
    }
    case SceneKind::PenaltyPrep: {
      // always (item 10.3), the sequence of item 6.4 of the official Etapa 3:
      // the taker going to the ball, picking it up and carrying it to the
      // spot, putting it down there, squaring up over it, walking back to
      // his mark; the keeper on his line, then the two of them, the wait,
      // from behind the goal; then the penalty camera (the kick waits)
      const Vector2 goal{static_cast<float>(m.attackDir(r.team)) * kHalfLength, 0.0f};
      const Vector2 toGoal = unit(sub(goal, B), attack);
      const Vector2 n = sideOf(toGoal);
      const int keeper = m.keeperOf(1 - r.team);
      const Vector2 ballAt = m.ballGround();
      const bool atMark = r.stage == PrepStage::Set || r.stage == PrepStage::RunUp || r.ready ||
                          (r.stage == PrepStage::None && match::dist(T, r.mark) < 0.7f);
      auto rank = [](CineShot s) {
        switch (s) {
          case CineShot::PrepTaker: return 1;
          case CineShot::PrepPickUp: return 2;
          case CineShot::PrepPlacing: return 3;
          case CineShot::PrepAdjust: return 4;
          case CineShot::PrepStepBack: return 5;
          case CineShot::PrepKeeper: return 6;
          case CineShot::PrepTension: return 7;
          default: return 0;
        }
      };
      switch (r.stage) {
        case PrepStage::Fetch: want = match::dist(T, ballAt) < 1.4f ? CineShot::PrepPickUp : CineShot::PrepTaker; break;
        case PrepStage::Carry: want = CineShot::PrepPickUp; break;
        case PrepStage::Place: {
          want = stillUp && shot_ == CineShot::PrepPickUp ? CineShot::PrepPickUp : CineShot::PrepPlacing;
          break;
        }
        case PrepStage::Adjust: want = CineShot::PrepAdjust; break;
        case PrepStage::StepBack: want = CineShot::PrepStepBack; break;
        default: want = atMark ? CineShot::PrepKeeper : CineShot::PrepTaker; break;
      }
      // each shot has its moment (the stages can follow each other within a
      // fraction of a second), and the story never goes back
      const float least = shot_ == CineShot::PrepTaker     ? kPrepShotMin
                          : shot_ == CineShot::PrepPickUp  ? kPickUpShot
                          : shot_ == CineShot::PrepPlacing ? kPenaltyPlacingShot
                          : shot_ == CineShot::PrepAdjust  ? kAdjustShot
                          : shot_ == CineShot::PrepStepBack ? 0.9f
                                                            : 0.0f;
      if (shot_ != CineShot::None && want != shot_ && (shotT_ < least || rank(want) < rank(shot_))) want = shot_;
      if (shot_ == CineShot::PrepKeeper && shotT_ >= kKeeperShot && atMark) want = CineShot::PrepTension;
      if (want == CineShot::PrepKeeper && keeper < 0) want = CineShot::PrepTension;
      if (shot_ == CineShot::PrepTension) {
        want = CineShot::PrepTension;
        const bool settled = r.stage != PrepStage::Set || r.stageTime > 0.9f;
        if (shotT_ >= kTensionShot && settled) {
          end(Handback::Cut);  // the penalty camera cuts in
          return;
        }
      }
      if (sceneT_ > 30.0f) {
        end(Handback::Cut);
        return;
      }
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      const float markSide = Vector2DotProduct(sub(r.mark, B), n) >= 0.0f ? 1.0f : -1.0f;
      if (shot_ == CineShot::PrepTaker) {
        // ahead of him on his way to the ball, all of him in the picture
        // (already near it, after the protest or the replay, the camera is
        // near him too: wider, not his head cut off)
        // (picking it up already: the camera stays where it is, whichever way
        // he turns with it)
        Vector3 cp = cam_ != nullptr ? cam_->camera().position : Vector3{};
        if (cut_ || !tb.holdingBall) {
          const Vector2 to = unit(sub(ballAt, T), toGoal);
          const float ahead = match::clampf(match::dist(T, ballAt) * 0.8f, 3.8f, 6.0f);
          cp = v3(insideBoards(roomySide(add(T, mul(to, ahead)), to, 2.5f)), 1.5f);
        }
        const Framing fr = whole(cp, tb, 0.2f, 24.0f, 46.0f);
        aim(cp, fr.target, fr.fov, 4.0f);
        focusOn(v3(T, 1.2f), 1.2f, 0.9f);
      } else if (shot_ == CineShot::PrepPickUp) {
        // close, in front of him: the ball picked up off the grass, then in
        // his hands to the spot (closer as it comes up to his chest). It is
        // on the side he will go to with it as he bends down already, and
        // when he turns it goes round him at a walk, at its distance.
        const float before = std::atan2(1.6f, 3.4f), away = std::hypot(3.4f, 1.6f);  // (from him: a little aside)
        if (cut_) {
          const Vector2 go = sub(B, T);
          const float turns = match::len(go) > 1.2f ? match::wrapAngle(std::atan2(go.y, go.x) - tb.facing) : 0.0f;
          const float front = tb.facing + match::clampf(turns, -kRoundFirst, kRoundFirst);
          const Vector2 f = match::fromAngle(front), at = sub(roomySide(add(T, mul(f, 3.4f)), f, 1.6f), T);
          roundHim_ = std::atan2(at.y, at.x);
        } else {
          const float off = match::wrapAngle(tb.facing - roundHim_), over = std::max(0.0f, std::fabs(off) - before);
          roundHim_ = match::wrapAngle(roundHim_ + std::copysign(std::min(over, kRoundHim * match::smooth01(over / 0.4f) * dt_), off));
        }
        const Vector3 cp = v3(insideBoards(add(T, mul(match::fromAngle(roundHim_), away))), 1.2f);
        const Framing fr = withBall(cp, tb, m.ball.pos, 18.0f, 44.0f);
        aim(cp, fr.target, fr.fov, 8.0f);
        focusOn(v3(T, 1.0f), 0.9f, 0.9f);
      } else if (shot_ == CineShot::PrepPlacing) {
        // low, from the goal: the ball put down on the spot
        const Vector2 cp = insideBoards(add(add(B, mul(toGoal, 2.3f)), mul(n, 0.8f)));
        aim(v3(cp, 0.55f), v3(B, 0.3f), 34.0f, 6.0f);
        focusOn(v3(B, 0.3f), 0.7f, 1.0f);
      } else if (shot_ == CineShot::PrepAdjust) {
        // from the goal: him over the ball, squaring up, looking at it (the
        // ball at his feet and his head both in the picture)
        const Vector3 cp = v3(insideBoards(add(add(B, mul(toGoal, 4.2f)), mul(n, 0.7f))), 1.1f);
        const Vector3 pts[2] = {v3(T, 1.85f), v3(B, 0.0f)};
        const Framing fr = frameAll(cp, pts, 2, aspect_, 0.12f, 16.0f, 40.0f, clearHeight());
        aim(cp, fr.target, fr.fov, 5.0f);
        focusOn(v3(T, 1.0f), 1.2f, 0.9f);
      } else if (shot_ == CineShot::PrepStepBack) {
        // from the side: the steps back to his mark
        const Vector3 cp = v3(insideBoards(add(mid(B, r.mark), mul(n, 5.5f * markSide))), 1.4f);
        const Framing fr = whole(cp, tb, 0.18f, 20.0f, 40.0f);
        aim(cp, fr.target, fr.fov, 4.0f);
        focusOn(v3(T, 1.2f), 1.0f, 0.9f);
      } else if (shot_ == CineShot::PrepKeeper) {
        // just behind the ball, on the other side from his mark: the keeper on his line
        const Vector2 K = keeper >= 0 ? live.players[static_cast<size_t>(keeper)].pos : goal;
        const Vector2 cp = sub(sub(B, mul(toGoal, 1.3f)), mul(n, markSide * 0.9f));
        aim(v3(cp, 1.5f), v3(K, 1.35f), fovForHeight(2.0f, match::dist(cp, K), 10.0f, 30.0f), 5.0f);
        focusOn(v3(K, 1.3f), 1.0f, 1.0f);
      } else {
        // the wait: from high behind the goal, over the crossbar, off to the
        // side away from his mark (the keeper never in front of him): the
        // keeper below through the net, soft, the taker sharp at his mark
        const Vector2 K = keeper >= 0 ? live.players[static_cast<size_t>(keeper)].pos : goal;
        const Vector3 cp = v3(insideBoards(add(add(goal, mul(toGoal, 3.4f)), mul(n, -markSide * 1.7f))), 3.4f);
        const Vector3 pts[3] = {v3(T, 1.85f), v3(T, 0.0f), v3(K, 1.5f)};
        const Framing fr = frameAll(cp, pts, 3, aspect_, 0.12f, 12.0f, 36.0f, clearHeight());
        aim(cp, fr.target, fr.fov, 3.0f);
        focusOn(v3(T, 1.2f), 1.8f, 0.8f);
      }
      break;
    }
    case SceneKind::FreeKickPrep: {
      // a foul's free kick: straight after the foul, the player brought down
      // and the referee coming over; the taker going to the ball. A shot at
      // goal: the ball put down on the spot, then the wall and the keeper
      // from behind it while he walks back to his mark, and the free-kick
      // camera cuts in (the kick waits for the presentation). One played
      // short: the match camera eases back once he is at the ball.
      const Vector2 goal = m.oppGoal(r.team);
      const Vector2 toGoal = unit(sub(goal, B), attack);
      const Vector2 n = sideOf(toGoal);
      const bool atMark = r.ready || r.stage == PrepStage::Set || r.stage == PrepStage::RunUp;
      if (other_ >= 0 && (shot_ == CineShot::None || (shot_ == CineShot::FoulDown && shotT_ < kFoulDownShot))) {
        want = CineShot::FoulDown;
      } else if (shootingFk_) {
        if (r.stage == PrepStage::Fetch || r.stage == PrepStage::Carry) want = CineShot::PrepTaker;
        else if (r.stage == PrepStage::Place) want = stillUp && shot_ == CineShot::PrepTaker ? CineShot::PrepTaker : CineShot::PrepPlacing;
        else want = r.wallCount > 0 ? CineShot::PrepWall : CineShot::PrepStepBack;
        // (the walk to the ball and the ball put down keep the screen for
        // their moment: the ball is down at two thirds of the action)
        if ((shot_ == CineShot::PrepTaker && shotT_ < kPrepShotMin) || (shot_ == CineShot::PrepPlacing && shotT_ < kPlacingShotMin))
          want = shot_;
        if (shot_ == CineShot::PrepGoalView) {
          // (the extended scene's last shot, then the free-kick camera)
          if (shotT_ > kGoalViewShot) {
            end(Handback::Cut);
            return;
          }
          want = CineShot::PrepGoalView;
        } else if (atMark && (shot_ == CineShot::PrepWall || shot_ == CineShot::PrepStepBack) && shotT_ > kWallShot) {
          // the free-kick camera cuts in; in the extended scene (item 6.5 of
          // the official Etapa 3) first the wall seen from the goal
          if (!extended_ || r.wallCount <= 0) {
            end(Handback::Cut);
            return;
          }
          want = CineShot::PrepGoalView;
        }
      } else {
        want = CineShot::PrepTaker;
        if (r.ready && readyAt_ < 0.0f) readyAt_ = sceneT_;
        if (r.ready && shot_ == CineShot::PrepTaker && shotT_ > 1.0f && (humanTaker_ || sceneT_ - readyAt_ > 0.5f)) {
          end(Handback::Smooth);
          return;
        }
      }
      if (sceneT_ > 16.0f) {
        end(shootingFk_ ? Handback::Cut : Handback::Smooth);
        return;
      }
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      const Vector3 shake = handheld(sceneT_ * 1.4f, 0.04f);
      if (shot_ == CineShot::FoulDown) {
        // low, on the far side of him from the referee: him on the grass (or
        // up, if he took it on his feet) in front, the referee coming over
        // behind him (far off: him alone)
        const Body& vb = live.players[static_cast<size_t>(other_)];
        const Vector2 V = vb.pos;
        const Vector2 R = live.officials[0].pos;
        const float dVR = match::dist(V, R);
        const bool both = dVR < 14.0f;
        constexpr std::array<Vector2, 8> kPlaces{{{4.2f, 1.3f}, {4.2f, -1.3f}, {3.6f, 2.6f}, {3.6f, -2.6f}, {2.5f, 3.7f}, {2.5f, -3.7f}, {0.9f, 4.4f}, {0.9f, -4.4f}}};
        auto from = [&](int k) { return insideBoards(placed(V, axis_, kPlaces[static_cast<size_t>(k)])); };
        if (cut_) {
          axis_ = unit(sub(V, R), n);
          const Vector2 comes = mul(sub(V, R), std::max(0.0f, 1.0f - 2.5f / std::max(dVR, 0.1f)));  // (up to him)
          place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float t) {
            return Sight{from(k), {V, add(R, mul(comes, std::min(1.0f, 4.0f * t / std::max(match::len(comes), 0.1f))))}, both ? size_t{2} : size_t{1}};
          }, live, sceneBit(other_) | sceneBit(render::kScenePlayers), kFoulDownShot);
        }
        const Vector2 cp = from(place_);
        if (vb.act == match::Act::Fall || vb.act == match::Act::GetUp) {
          const Vector2 look = both ? add(V, mul(sub(R, V), 0.3f)) : V;
          const float fov = both ? fovToFit(dVR * 0.5f + 2.0f, match::dist(cp, look), aspect_, 26.0f, 46.0f) : 30.0f;
          aim(Vector3Add(v3(cp, 1.0f), shake), v3(look, both ? 0.8f : 0.5f), fov, 4.0f);
          focusOn(v3(V, 0.5f), 1.6f, 0.8f);
        } else {
          const Vector3 eye = v3(cp, 1.0f);
          const Vector3 pts[4] = {v3(V, 1.03f * vb.height), v3(V, 0.0f), v3(R, 1.85f), v3(R, 0.9f)};
          const Framing fr = frameAll(eye, pts, both ? 4 : 2, aspect_, 0.12f, 26.0f, 50.0f, clearHeight());
          aim(Vector3Add(eye, shake), fr.target, fr.fov, 5.0f);
          focusOn(v3(V, 1.2f), 1.6f, 0.8f);
        }
      } else if (shot_ == CineShot::PrepTaker) {
        // him walking up to the ball, from beyond it (already by it: from the
        // goal's side), a long lens that opens as he comes
        constexpr std::array<Vector2, 8> kPlaces{{{5.0f, 2.2f}, {5.0f, -2.2f}, {3.8f, 3.8f}, {3.8f, -3.8f}, {6.2f, 0.9f}, {6.2f, -0.9f}, {1.6f, 5.2f}, {1.6f, -5.2f}}};
        auto from = [&](int k) { return insideBoards(placed(B, axis_, kPlaces[static_cast<size_t>(k)])); };
        if (cut_) {
          axis_ = match::dist(T, B) > 3.0f ? unit(sub(B, T), toGoal) : toGoal;
          clearWay(static_cast<int>(kPlaces.size()), from, B);
        }
        follow(v3(from(place_), 1.5f), 9.0f, 40.0f, shake);
      } else if (shot_ == CineShot::PrepPlacing) {
        // close on the ball put down on the spot of the foul, from in front of it
        Vector2 cp = insideBoards(add(add(B, mul(toGoal, 2.4f)), mul(n, 0.9f)));
        aim(Vector3Add(v3(cp, 0.6f), Vector3Scale(shake, 0.5f)), v3(B, 0.3f), 34.0f, 6.0f);
        focusOn(v3(B, 0.3f), 0.6f, 1.0f);
      } else if (shot_ == CineShot::PrepWall) {
        // from behind the ball, on the other side of it from his mark (he
        // walks back past the other side): the wall, the keeper and the goal
        const float markSide = Vector2DotProduct(sub(r.mark, B), n) >= 0.0f ? 1.0f : -1.0f;
        const Vector2 cp = insideBoards(add(sub(B, mul(toGoal, 4.0f)), mul(n, -markSide * 1.6f)));
        const Vector2 W = r.wallCount > 0 ? r.wallCenter : add(B, mul(toGoal, 9.15f));
        const Vector2 look = add(W, mul(sub(goal, W), 0.3f));
        const float fov = fovToFit(4.2f, match::dist(cp, W), aspect_, 14.0f, 30.0f);
        aim(Vector3Add(v3(cp, 1.75f), Vector3Scale(shake, 0.6f)), v3(look, 1.2f), fov, 3.0f);
        focusOn(v3(W, 1.3f), 3.0f, 0.7f);
      } else if (shot_ == CineShot::PrepGoalView) {
        // high behind the goal (as a camera on the first rows of the stand),
        // to the other side from the wall: the wall from behind (their backs
        // to the keeper), and over and past it the ball and the taker. (High
        // enough to see the ball over the wall from 30 m: a camera at the
        // crossbar's height sees the wall's backs and nothing else.)
        const Vector2 W = r.wallCount > 0 ? r.wallCenter : add(B, mul(toGoal, 9.15f));
        const float wallSide = Vector2DotProduct(sub(W, B), n) >= 0.0f ? 1.0f : -1.0f;
        const Vector3 cp = v3(insideBoards(add(add(goal, mul(toGoal, 3.4f)), mul(n, -wallSide * 2.6f))), 6.8f);
        // the whole wall (its backs, from their heads to their legs, end to
        // end), the ball and the taker
        const float wallHalf = 0.3f * static_cast<float>(std::max(1, r.wallCount));
        const Vector3 pts[6] = {v3(add(W, mul(n, wallHalf)), 1.9f), v3(sub(W, mul(n, wallHalf)), 1.9f), v3(W, 0.3f),
                                v3(B, 0.0f), v3(T, 1.85f), v3(T, 0.0f)};
        const Framing fr = frameAll(cp, pts, 6, aspect_, 0.1f, 12.0f, 38.0f, clearHeight());
        aim(Vector3Add(cp, Vector3Scale(shake, 0.4f)), fr.target, fr.fov, 3.0f);
        focusOn(v3(W, 1.4f), 4.0f, 0.6f);
      } else {
        // no wall: him walking back to his mark, from in front of the ball
        Vector2 cp = insideBoards(add(add(B, mul(toGoal, 5.5f)), mul(n, 1.8f)));
        aim(v3(cp, 1.4f), v3(T, 1.3f), 30.0f, 4.0f);
        focusOn(v3(T, 1.2f), 1.0f, 0.9f);
      }
      break;
    }
    default: end(Handback::Smooth); return;
  }
}

// ---------------------------------------------------------------------------
// A penalty contested (item 6.2 of the official Etapa 3)
// ---------------------------------------------------------------------------

// The defenders at the referee (MatchCeremony.cpp): the award, the group
// round him (hand-held), one of them close (the one whose arms say most at
// that moment), the referee walking away from them; then, on the same screen,
// the taker's preparation. The kick waits for it; one press skips both.
void CinematicDirector::updateProtest(Match& m, const render::SceneFrame& live) {
  const RestartState& r = m.restart;
  const Ceremony& c = m.ceremony();
  const bool same = m.phase() == Phase::Restart && r.kind == RestartKind::Penalty && match::dist(r.spot, restartSpot_) < 0.5f;
  if (!same) {
    end(Handback::Smooth);
    return;
  }
  const int lead = c.kind == CeremonyKind::Protest && c.crowdCount > 0 ? c.crowd[0] : -1;
  if (lead < 0 || lead >= render::kScenePlayers) {
    // over: the foul again (its extended scene), then the taker's preparation
    if (penaltyReplayDue_ && startPenaltyReplay(m)) return;
    startPrep(m, SceneKind::PenaltyPrep);
    return;
  }
  const float t = c.time;
  const float reactAt = std::max(kProtestGroupAt + kProtestShotMin, c.refLeaves - (c.heated ? 1.6f : 1.1f));
  const float walkAt = std::max(reactAt + kProtestShotMin, c.refLeaves + (c.heated ? 0.0f : 0.3f));
  const CineShot want = t < kProtestGroupAt ? CineShot::ProtestAward
                        : t < reactAt       ? CineShot::ProtestGroup
                        : t < walkAt        ? CineShot::ProtestReaction
                                            : CineShot::ProtestWalkAway;

  const Body& rb = live.officials[0];
  const Vector2 R = rb.pos;
  const Vector2 L = live.players[static_cast<size_t>(lead)].pos;
  Vector2 G{0.0f, 0.0f};
  int count = 0;
  Vector3 heads[1 + Ceremony::kProtesters];
  int nh = 0;
  heads[nh++] = v3(R, 1.7f);
  for (int k = 0; k < c.crowdCount; ++k) {
    const int i = c.crowd[k];
    if (i < 0 || i >= render::kScenePlayers) continue;
    const Vector2 P = live.players[static_cast<size_t>(i)].pos;
    G = add(G, P);
    ++count;
    heads[nh++] = v3(P, 1.75f);
  }
  G = count > 0 ? mul(G, 1.0f / static_cast<float>(count)) : L;
  // from the referee to them
  const Vector2 u = unit(sub(G, R), unit(sub(L, R), Vector2{1.0f, 0.0f}));

  if (want != shot_) {
    setShot(want);
    if (want == CineShot::ProtestReaction) {
      // the one whose arms say most now (the hands on the head, the
      // pleading...), the others before the leader, who has had the screen
      int best = lead, bestScore = -1;
      for (int pass = 0; pass < c.crowdCount; ++pass) {
        const int k = (pass + 1) % c.crowdCount;
        const int i = c.crowd[k];
        if (i < 0 || i >= render::kScenePlayers) continue;
        const Body& b = live.players[static_cast<size_t>(i)];
        int score = 0;
        if (b.act == match::Act::React) {
          const match::Gesture g = match::gestureOf(b.actParam);
          score = g == match::Gesture::HandsOnHead || g == match::Gesture::Plead ? 3
                  : g == match::Gesture::Protest || g == match::Gesture::WaveOff ? 2
                                                                                 : 1;
        }
        if (score > bestScore) {
          bestScore = score;
          best = i;
        }
      }
      other_ = best;
    }
  }
  defaultsFor(SceneKind::PenaltyProtest);
  view_.vignette = c.heated ? 0.3f : 0.12f;
  const Vector3 shake = handheld(sceneT_ * 1.5f, 0.05f);

  // (who the pictures are of: the others stand in the way)
  uint32_t group = sceneBit(render::kScenePlayers);
  for (int k = 0; k < c.crowdCount; ++k) group |= sceneBit(c.crowd[k]);

  if (shot_ == CineShot::ProtestAward) {
    // from the side: the referee's arm out to the spot, them coming at him
    constexpr std::array<Vector2, 8> kPlaces{{{2.0f, 6.5f}, {2.0f, -6.5f}, {4.5f, 5.4f}, {4.5f, -5.4f}, {-0.5f, 6.6f}, {-0.5f, -6.6f}, {6.0f, 3.6f}, {6.0f, -3.6f}}};
    if (cut_) {
      axis_ = unit(sub(L, R), u);
      const float far = match::dist(L, R);
      place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float ahead) {
        return Sight{placed(R, axis_, kPlaces[static_cast<size_t>(k)]), {R, add(R, mul(axis_, std::max(std::min(far, 1.4f), far - 6.0f * ahead)))}, 2};
      }, live, sceneBit(render::kScenePlayers) | sceneBit(lead), kProtestGroupAt);
    }
    const Vector3 cp = v3(insideBoards(placed(R, axis_, kPlaces[static_cast<size_t>(place_)])), 1.6f);
    const Vector3 pts[2] = {v3(R, 1.6f), v3(L, 1.6f)};
    const Framing fr = frameAll(cp, pts, 2, aspect_, 0.3f, 24.0f, 44.0f, clearHeight());
    aim(Vector3Add(cp, Vector3Scale(shake, 0.6f)), fr.target, fr.fov, 4.0f);
    focusOn(v3(R, 1.4f), 2.5f, 0.6f);
  } else if (shot_ == CineShot::ProtestGroup) {
    // over the referee's shoulder, a little to the side: their faces and
    // arms, him in the foreground
    constexpr std::array<Vector2, 6> kPlaces{{{-3.0f, 2.2f}, {-3.0f, -2.2f}, {-2.3f, 3.0f}, {-2.3f, -3.0f}, {-3.6f, 1.5f}, {-3.6f, -1.5f}}};
    if (cut_) {
      axis_ = u;
      place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float) { return Sight{placed(R, u, kPlaces[static_cast<size_t>(k)]), {R, G}, 2}; }, live, group, 1.8f);
    }
    const Vector3 cp = v3(insideBoards(placed(R, axis_, kPlaces[static_cast<size_t>(place_)])), 1.8f);
    const Framing fr = frameAll(cp, heads, nh, aspect_, 0.22f, 26.0f, 52.0f, clearHeight());
    aim(Vector3Add(cp, shake), fr.target, fr.fov, 3.0f);
    focusOn(v3(L, 1.5f), 2.5f, 0.6f);
  } else if (shot_ == CineShot::ProtestReaction) {
    // close, in front of him, off the line to the referee (who would be in
    // the way); the side chosen at the cut: the camera does not swing round him
    // (a turn from the way he faces, and how far away)
    constexpr std::array<Vector2, 12> kPlaces{{{0.8f, 2.7f}, {-0.8f, 2.7f}, {0.5f, 2.7f}, {-0.5f, 2.7f}, {1.15f, 2.7f}, {-1.15f, 2.7f},
                                               {0.8f, 1.9f}, {-0.8f, 1.9f}, {0.45f, 1.9f}, {-0.45f, 1.9f}, {1.2f, 1.9f}, {-1.2f, 1.9f}}};
    const int who = other_ >= 0 && other_ < render::kScenePlayers ? other_ : lead;
    const Body& pb = live.players[static_cast<size_t>(who)];
    const Vector2 P = pb.pos;
    auto from = [&](int k) {
      const Vector2 at = kPlaces[static_cast<size_t>(k)];
      return add(P, mul(Vector2Rotate(axis_, at.x), at.y));
    };
    if (cut_) {
      axis_ = facingDir(pb);
      place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float) { return Sight{from(k), {P}, 1}; }, live, sceneBit(who), 1.4f);
    }
    const Vector2 cp = insideBoards(from(place_));
    const float d = match::dist(cp, P);
    aim(Vector3Add(v3(cp, 1.55f), Vector3Scale(shake, 0.6f)), v3(P, 1.45f), fovForHeight(0.8f / clearHeight(), d, 14.0f, 38.0f), 5.0f);
    focusOn(v3(P, 1.5f), 0.8f, 1.0f);
  } else {
    // ahead of the referee as he walks away from them, the decision stands;
    // them behind him; turned as little as needed for nobody to hide him
    constexpr std::array<Vector2, 8> kPlaces{{{7.0f, 1.6f}, {7.0f, -1.6f}, {6.0f, 3.8f}, {6.0f, -3.8f}, {4.6f, 5.4f}, {4.6f, -5.4f}, {2.6f, 6.5f}, {2.6f, -6.5f}}};
    if (cut_) {
      axis_ = match::len(rb.vel) > 0.4f ? unit(rb.vel, u) : unit(sub(R, G), Vector2{-u.x, -u.y});
      place_ = clearest(static_cast<int>(kPlaces.size()), [&](int k, float ahead) {
        const Vector2 at = add(R, mul(axis_, 1.4f * ahead));
        return Sight{placed(at, axis_, kPlaces[static_cast<size_t>(k)]), {at}, 1};
      }, live, sceneBit(render::kScenePlayers), 1.6f);
    }
    const Vector3 cp = v3(insideBoards(placed(R, axis_, kPlaces[static_cast<size_t>(place_)])), 1.6f);
    const Vector3 pts[2] = {v3(R, 1.6f), v3(L, 1.6f)};
    const Framing fr = frameAll(cp, pts, 2, aspect_, 0.3f, 22.0f, 42.0f, clearHeight());
    aim(Vector3Add(cp, shake), fr.target, fr.fov, 3.0f);
    focusOn(v3(R, 1.4f), 2.0f, 0.6f);
  }
}

}  // namespace rsf::matchday
