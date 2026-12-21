#include "matchday/Cinematics.hpp"

#include <algorithm>
#include <cmath>

#include "raymath.h"

namespace rsf::matchday {

using match::Body;
using match::Ceremony;
using match::CeremonyKind;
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
    case CineShot::ReplayCloseUp: return "Close na finalização";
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
constexpr float kFoulBefore = 2.6f, kFoulAfter = 1.0f;
constexpr float kGoalBefore = 7.0f, kGoalAfter = 1.8f;
constexpr float kCardShownFor = 1.35f;  // the card held up on the screen at least this long (s)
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
constexpr float kCornerBallShot = 1.2f;  // a corner: the ball in the arc as he gets to it
// the cameras stay inside the advertising boards
constexpr float kInsideX = kHalfLength + 3.7f, kInsideZ = kHalfWidth + 3.7f;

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
Vector2 insideBoards(Vector2 p) { return Vector2{match::clampf(p.x, -kInsideX, kInsideX), match::clampf(p.y, -kInsideZ, kInsideZ)}; }
bool onPitch(Vector2 p) { return std::fabs(p.x) < kHalfLength + 0.4f && std::fabs(p.y) < kHalfWidth + 0.4f; }
// The camera at `want` metres from `centre`, square to `along`, on the side
// with more room inside the boards (the main camera's side when equal).
Vector2 roomySide(Vector2 centre, Vector2 along, float want) {
  Vector2 n = sideOf(along);
  Vector2 a = insideBoards(add(centre, mul(n, want))), b = insideBoards(sub(centre, mul(n, want)));
  return match::dist(a, centre) + 1.0f >= match::dist(b, centre) ? a : b;
}
// A camera ahead of someone walking to `to` (the ball), a little to the side
// with more room: him coming towards it, at most `want` metres away.
Vector2 aheadOf(Vector2 who, Vector2 to, float want) {
  Vector2 dir = unit(sub(to, who), Vector2{1.0f, 0.0f});
  float d = match::dist(who, to);
  return roomySide(add(who, mul(dir, std::min(want, d * 0.8f))), dir, 2.5f);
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
struct Framing {
  Vector3 target{};
  float fov = 30.0f;
  float need = 0.0f;  // the field of view all of them need (degrees)
};
Framing frameAllOf(Vector3 pos, const Vector3* pts, int n, float aspect, float margin, float lo, float hi);
// The same, the first point (the ball) always in: when they do not all fit
// within `hi`, those farthest from it are left out first.
Framing frameAll(Vector3 pos, const Vector3* pts, int n, float aspect, float margin, float lo, float hi) {
  Framing f = frameAllOf(pos, pts, n, aspect, margin, lo, hi);
  if (f.need <= hi || n <= 1) return f;
  Vector3 kept[8];
  int m = std::min(n, 8);
  for (int i = 0; i < m; ++i) kept[i] = pts[i];
  while (m > 1 && f.need > hi) {
    int far = 1;
    for (int i = 2; i < m; ++i)
      if (Vector3Distance(kept[i], kept[0]) > Vector3Distance(kept[far], kept[0])) far = i;
    kept[far] = kept[--m];
    f = frameAllOf(pos, kept, m, aspect, margin, lo, hi);
  }
  return f;
}
Framing frameAllOf(Vector3 pos, const Vector3* pts, int n, float aspect, float margin, float lo, float hi) {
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
  const float half = std::max(0.5f * (y1 - y0), 0.5f * (x1 - x0) / std::max(0.5f, aspect)) * (1.0f + margin);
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

bool prepStage(PrepStage s) {
  return s == PrepStage::Fetch || s == PrepStage::Carry || s == PrepStage::Place || s == PrepStage::StepBack;
}

}  // namespace

// ---------------------------------------------------------------------------
// Setup, events, skip
// ---------------------------------------------------------------------------

void CinematicDirector::setup(const render::StandVolumes& stands, uint32_t seed) {
  CinematicPrefs prefs = prefs_;
  *this = CinematicDirector{};
  prefs_ = prefs;
  stands_ = stands;
  seed_ = seed != 0 ? seed : 1U;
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
  const Ceremony& c = m.ceremony();
  if (prefs_.scenes != CinematicLevel::Off && c.kind == CeremonyKind::Goal && m.phase() == Phase::GoalPause) {
    start(SceneKind::Goal);
    actor_ = c.actor;
    team_ = c.team;
    from_ = c.actor >= 0 ? m.players[static_cast<size_t>(c.actor)].body.pos : Vector2{0.0f, 0.0f};
    settling_ = false;
  } else if (active()) {
    end(Handback::Cut);  // whatever was shown gives way (the replay follows when it can)
  }
}

void CinematicDirector::onCard(const Match& m, const match::CardRecord& r) {
  // the foul again after the card given for it
  foulReplayNext_ = prefs_.replays == ReplayLevel::GoalsAndFouls && foul_.time >= 0.0f && foul_.player == r.player &&
                    m.simTime() - foul_.time < kFoulCardWindow && m.phase() != Phase::GoalPause;
  const Ceremony& c = m.ceremony();
  const bool shown = c.kind == CeremonyKind::Card && c.actor == r.player;
  if (prefs_.scenes == CinematicLevel::Off || !shown || scene_ == SceneKind::Goal || scene_ == SceneKind::GoalReplay) return;
  start(SceneKind::Card);
  actor_ = r.player;
  other_ = c.confrontation ? c.other : -1;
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
      if (!startFoulReplay(m)) end(Handback::Cut);
      break;
    case SceneKind::FoulReplay:
    case SceneKind::GoalReplay:
      // back to the game: a goal's kick-off set (if the transition had not set it yet)
      if (scene_ == SceneKind::GoalReplay && m.phase() == Phase::GoalPause) m.skipCeremony();
      foulReplayNext_ = goalReplayNext_ = false;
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
      // the taker at his mark, the ball on the spot (people moved: a cut)
      m.skipRestartPrep();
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
  foulReplayNext_ = goalReplayNext_ = false;
  if (active()) end(Handback::Cut);
  m.setPresentationHold(false);
  m.setPresentation(match::Presentation::Live);
}

bool CinematicDirector::presents(RestartKind kind, int serial, float attackDepth, bool shooting) const {
  if (prefs_.scenes == CinematicLevel::Off) return false;
  if (kind == RestartKind::Penalty) return true;  // always (item 10.3)
  if (prefs_.scenes != CinematicLevel::Full) return false;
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
      v.skipLabel = "pular o replay";
      break;
    case SceneKind::Miss:
      v.holdRestart = true;
      v.letterbox = decisive_ ? 1.0f : 0.0f;
      v.vignette = decisive_ ? 0.6f : 0.0f;
      v.skipLabel = "pular a cena";
      break;
    case SceneKind::PenaltyPrep:
      v.holdRestart = true;  // its presentation always comes before the kick (item 10.3)
      v.letterbox = 1.0f;
      v.skipLabel = "pular a preparação";
      break;
    case SceneKind::CornerPrep:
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
  while (cardsSeen_ < m.stats.cards.size()) onCard(m, m.stats.cards[cardsSeen_++]);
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
      restartWanted_ = presents(r.kind, restartSerial_, depth, restartShooting_);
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
  if (prefs_.scenes == CinematicLevel::Off) return;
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
      k = SceneKind::PenaltyPrep;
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
  start(k);
  actor_ = r.taker;
  team_ = r.team;
  humanTaker_ = m.config().humanTeam >= 0 && r.team == m.config().humanTeam;
  readyAt_ = -1.0f;
  if (k == SceneKind::FreeKickPrep) {
    shootingFk_ = restartShooting_ && r.stage != PrepStage::None;
    // the player brought down: only if the scene comes straight after the foul
    // (not after a card and its replay, not after an offside)
    const bool fresh = foul_.time >= 0.0f && m.simTime() - foul_.time < kFoulFresh && foul_.other >= 0 &&
                       foul_.other < render::kScenePlayers && foul_.team == 1 - r.team;
    other_ = fresh ? foul_.other : -1;
  }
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
  CineShot want = shot_;
  if (on) {
    const float react = cardKind_ == 3 ? 1.55f : 0.35f;
    // the card held up is on the screen long enough to be seen (official
    // Etapa 3, bug 4 of item 9); then his reaction (begun as it was shown)
    // (a second yellow: the yellow, then the red held up as long)
    const float shown = cardKind_ == 3 ? 1.2f + kCardShownFor * 0.75f : std::max(react + 0.15f, kCardShownFor);
    if (c.cardAt < 0.0f) {
      want = CineShot::CardTwoShot;
    } else {
      const float t = c.time - c.cardAt;
      if (t < shown) want = CineShot::CardShown;
      else if (t < std::max(react + 2.1f, shown + 1.5f)) want = CineShot::CardReaction;
      else want = sentOff ? CineShot::CardSentOff : CineShot::CardWalkAway;
    }
  } else {
    // the ceremony is over: the one sent off is followed until he is off the pitch
    if (endedAt_ < 0.0f) endedAt_ = sceneT_;
    if (sentOff && mp.leaving && onPitch(mp.body.pos) && sceneT_ - endedAt_ < 7.0f) {
      want = CineShot::CardSentOff;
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
  const float gap = match::dist(P, R);
  const Vector2 u = unit(sub(P, R), match::fromAngle(pb.facing + PI));  // from the referee to the player
  const Vector2 n = sideOf(u);
  switch (shot_) {
    case CineShot::CardTwoShot: {
      // the referee walking up to him, both in the picture
      Vector2 c2 = mid(P, R);
      Vector2 cp = roomySide(c2, u, 8.5f + 0.6f * gap);
      float d = match::dist(cp, c2);
      aim(v3(cp, 1.75f), v3(c2, 1.35f), fovToFit(0.5f * gap + 1.4f, d, aspect_, 18.0f, 40.0f), 4.0f);
      focusOn(v3(c2, 1.3f), 0.5f * gap + 1.0f, 0.6f);
      break;
    }
    case CineShot::CardShown: {
      // over the player's shoulder, face to face with the referee: him from
      // the knees up and the card held up over his head, large in the
      // picture, the card's face to the camera (it is shown to the player)
      Vector2 cp = insideBoards(add(add(P, mul(u, 2.2f)), mul(n, 0.75f)));
      const Vector3 pos = v3(cp, 1.75f);
      const Vector3 keys[3] = {v3(R, 2.55f), v3(R, 0.6f), v3(add(R, mul(n, -0.35f)), 1.6f)};
      Framing f = frameAll(pos, keys, 3, aspect_, 0.12f, 18.0f, 40.0f);
      aim(pos, f.target, f.fov, 6.0f);
      focusOn(v3(R, 1.7f), 0.8f, 1.0f);
      break;
    }
    case CineShot::CardReaction: {
      if (other_ >= 0 && other_ < render::kScenePlayers && live.active[static_cast<size_t>(other_)]) {
        // a teammate steps in: both of them
        Vector2 O = live.players[static_cast<size_t>(other_)].pos;
        Vector2 c2 = mid(P, O);
        Vector2 cp = insideBoards(add(sub(c2, mul(u, 3.6f)), mul(n, 2.2f)));
        float half = 0.5f * match::dist(P, O) + 0.9f;
        aim(v3(cp, 1.6f), v3(c2, 1.45f), fovToFit(half, match::dist(cp, c2), aspect_, 22.0f, 40.0f), 5.0f);
        focusOn(v3(c2, 1.4f), half, 1.0f);
      } else {
        // close on his face
        Vector2 cp = insideBoards(add(sub(P, mul(u, 2.4f)), mul(n, 1.7f)));
        aim(v3(cp, 1.65f), v3(P, 1.62f), 24.0f, 5.0f);
        focusOn(v3(P, 1.5f), 0.8f, 1.0f);
      }
      break;
    }
    case CineShot::CardWalkAway: {
      // walking back to his place (or standing there, still protesting)
      Vector2 face = match::fromAngle(pb.facing);
      Vector2 cp = insideBoards(add(sub(P, mul(face, 5.5f)), mul(sideOf(face), 2.5f)));
      aim(v3(cp, 1.7f), v3(P, 1.3f), 28.0f, 3.0f);
      focusOn(v3(P, 1.3f), 1.0f, 0.8f);
      break;
    }
    case CineShot::CardSentOff: {
      // sent off (more dramatic): a long lens from ahead of him as he walks
      // off, then wide from behind, the pitch he leaves in the picture
      view_.vignette = 0.6f;
      Vector2 to = unit(sub(mp.exitTo, P), match::fromAngle(pb.facing));
      if (beat_ == 0 && shotT_ > 3.0f) {
        beat_ = 1;
        cut_ = true;
      }
      if (beat_ == 0) {
        Vector2 cp = insideBoards(add(add(P, mul(to, 14.0f)), mul(sideOf(to), 3.0f)));
        float d = match::dist(cp, P);
        aim(v3(cp, 1.3f), v3(P, 1.3f), fovForHeight(1.4f, d, 9.0f, 30.0f), 3.0f);
      } else {
        Vector2 cp = insideBoards(add(sub(P, mul(to, 8.0f)), mul(sideOf(to), 2.0f)));
        aim(v3(cp, 2.4f), v3(add(P, mul(to, 3.0f)), 1.0f), 34.0f, 2.5f);
      }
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
  std::vector<Segment> segs;
  foulSegments(segs);
  if (segs.empty()) return false;
  replayActor_ = foul_.player;
  replayOther_ = foul_.other;
  replayEnd_ = 1;
  replayKickT_ = foul_.time;
  Vector2 a = foul_.player >= 0 ? foul_.clip.playerAt(foul_.player, foul_.time) : g2(foul_.clip.ballAt(foul_.time));
  Vector2 b = foul_.other >= 0 ? foul_.clip.playerAt(foul_.other, foul_.time) : a;
  replayAnchor_ = mid(a, b);
  startReplay(SceneKind::FoulReplay, foul_.clip, std::move(segs));
  return true;
}

void CinematicDirector::foulSegments(std::vector<Segment>& out) const {
  const ReplayClip& c = foul_.clip;
  const float t = foul_.time;
  auto seg = [&](CineShot s, float a, float b, float speed) {
    a = std::max(a, c.start());
    b = std::min(b, c.end());
    if (b - a > 0.3f) out.push_back(Segment{s, a, b, speed});
  };
  seg(CineShot::ReplayBroadcast, t - 2.0f, t + 0.6f, 1.0f);
  seg(CineShot::ReplayReverse, t - 0.9f, t + 0.5f, 0.5f);
  seg(CineShot::ReplayCloseUp, t - 0.5f, t + 0.4f, 0.35f);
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
  if (!settling_) {
    CineShot want = shot_;
    if (shot_ == CineShot::None) want = human ? CineShot::GoalRun : CineShot::GoalScorer;
    else if ((shot_ == CineShot::GoalScorer || shot_ == CineShot::GoalRun) &&
             ((c.arrived >= 0.0f && c.time - c.arrived > 1.8f) || (shot_ == CineShot::GoalScorer && shotT_ > 6.4f)))
      want = c.mateCount > 0 ? CineShot::GoalTeammates : CineShot::GoalCrowd;
    else if (shot_ == CineShot::GoalTeammates && shotT_ > 2.8f) want = CineShot::GoalCrowd;
    if (want == CineShot::GoalCrowd && crowd < 0) {
      finishGoal(m);
      return;
    }
    if (shot_ == CineShot::GoalCrowd && shotT_ > 3.0f) {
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
    case CineShot::GoalTeammates: {
      // round the group, the crowd behind them
      if (shotT_ <= dt_ + 1e-4f) {
        orbit0_ = match::angleOf(Vector2{-spot.x, -spot.y});
        orbitDir_ = spot.y >= 0.0f ? -1.0f : 1.0f;
      }
      Vector2 centre = S;
      int n = 1;
      for (int k = 0; k < c.mateCount && k < 6; ++k) {
        int j = c.mates[k];
        if (j < 0 || j >= render::kScenePlayers || !live.active[static_cast<size_t>(j)]) continue;
        Vector2 q = live.players[static_cast<size_t>(j)].pos;
        if (match::dist(q, S) > 4.0f) continue;
        centre = add(centre, q);
        ++n;
      }
      centre = mul(centre, 1.0f / static_cast<float>(n));
      float a = orbit0_ + orbitDir_ * 10.0f * DEG2RAD * shotT_;
      Vector2 cp = insideBoards(add(centre, mul(match::fromAngle(a), 6.5f)));
      aim(v3(cp, 2.0f), v3(centre, 1.2f), 34.0f, 8.0f);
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
  goalSegments(segs);
  if (segs.empty()) return false;
  startReplay(SceneKind::GoalReplay, goal_.clip, std::move(segs));
  // the keeper beaten: the other side's
  replayKeeper_ = -1;
  for (int i = 0; i < static_cast<int>(m.players.size()) && i < render::kScenePlayers; ++i)
    if (m.players[static_cast<size_t>(i)].keeper && m.players[static_cast<size_t>(i)].active && m.teamOf(i) != goal_.team) replayKeeper_ = i;
  return true;
}

void CinematicDirector::goalSegments(std::vector<Segment>& out) const {
  const ReplayClip& c = goal_.clip;
  const float goalT = goal_.time;
  // the strike: the scorer's last kick (or header) before the goal; an own
  // goal, the last one by anybody
  const TimedEvent* k = goal_.player >= 0 ? c.findLast(EventType::Kick, goal_.player, goalT + 1e-3f) : nullptr;
  if (k == nullptr) k = c.findLast(EventType::Kick, -1, goalT + 1e-3f);
  const float kickT = match::clampf(k != nullptr ? k->time : goalT - 1.0f, c.start(), goalT);
  const int kicker = k != nullptr ? k->event.player : -1;
  const Vector2 kickAt = kicker >= 0 ? c.playerAt(kicker, kickT) : g2(c.ballAt(kickT));
  const Vector2 goalAt{static_cast<float>(goal_.end) * kHalfLength, 0.0f};
  const float shotDist = match::dist(kickAt, goalAt);
  const bool header = k != nullptr && static_cast<KickType>(k->event.extra) == KickType::Header;
  auto seg = [&](CineShot s, float a, float b, float speed) {
    a = std::max(a, c.start());
    b = std::min(b, c.end());
    if (b - a > 0.3f) out.push_back(Segment{s, a, b, speed});
  };
  // chosen by the situation, never at random (item 11.1)
  if (goal_.penalty) {
    seg(CineShot::ReplayBehindGoal, kickT - 1.2f, goalT + 0.8f, 0.6f);
    seg(CineShot::ReplayCloseUp, kickT - 0.8f, goalT + 0.5f, 0.35f);  // (on to the net: the keeper beaten too)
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
  if (goals_ % 2 == 0) seg(CineShot::ReplaySide, kickT - 1.2f, goalT + 0.4f, 0.65f);
  else seg(CineShot::ReplayCinematic, kickT - 1.0f, goalT + 0.4f, 0.3f);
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
      playT_ += dt_ * segments_[seg_].speed;
      bool last = false;
      if (playT_ >= segments_[seg_].to) {
        if (seg_ + 1 < segments_.size()) {
          ++seg_;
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
      view_.wipe = match::clampf(stageT_ / kWipeIn, 0.0f, 1.0f);
      if (!segments_.empty()) replayCamera(segments_[std::min(seg_, segments_.size() - 1)]);
      if (stageT_ >= kWipeIn) {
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
      else aim(Vector3{sg.x * 0.9f, 14.0f, sg.y + 30.0f}, Vector3{sg.x, 0.9f, sg.y}, 16.0f, 4.0f, true);
      break;
    }
    case CineShot::ReplayBehindGoal: {
      float x = static_cast<float>(replayEnd_) * std::min(kHalfLength + stands_.front - 1.0f, kHalfLength + 7.0f);
      Vector3 pos{x, 3.4f, match::clampf(replayAnchor_.y * 0.2f, -3.0f, 3.0f)};
      if (goal) {
        frameKeys(pos, 0.18f, 26.0f, 58.0f, 6.0f);
      } else {
        Vector3 tgt{sg.x, match::clampf(sub3.y, 0.5f, 2.5f), sg.y};
        if (std::fabs(tgt.x) > std::fabs(endX) - 1.0f) tgt.x = endX - static_cast<float>(replayEnd_) * 1.0f;  // never behind the camera
        aim(pos, tgt, 30.0f, 6.0f);
      }
      break;
    }
    case CineShot::ReplaySide: {
      // low on the near touchline, turning with the ball
      float x = match::clampf((replayAnchor_.x + endX) * 0.5f, -48.0f, 48.0f);
      if (goal) frameKeys(Vector3{x, 1.7f, kHalfWidth + 3.4f}, 0.2f, 22.0f, 56.0f, 5.0f);
      else aim(Vector3{x, 1.7f, kHalfWidth + 3.4f}, Vector3{sg.x, sub3.y * 0.6f + 0.4f, sg.y}, 26.0f, 5.0f);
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
      Vector2 cp = insideBoards(sub(add(at, mul(sideOf(dir), 4.2f)), mul(dir, 1.6f)));
      Vector2 who = replayActor_ >= 0 ? clip_.playerAt(replayActor_, playT_) : at;
      if (goal) {
        const float back = match::smooth01((playT_ - replayKickT_) / 0.45f);
        Vector2 cp1 = insideBoards(sub(add(at, mul(sideOf(dir), 2.4f)), mul(dir, 4.5f)));
        Vector3 pos = Vector3Lerp(v3(cp, 1.0f), v3(cp1, 2.1f), back);
        frameKeys(pos, 0.15f, 24.0f, 58.0f, 5.0f);
        if (playT_ < replayKickT_) focusOn(v3(who, 0.9f), 0.9f, 1.0f);
        else focusOn(sub3, std::max(2.0f, 0.5f * focusFar + 1.0f), 0.55f);
      } else {
        aim(v3(cp, 1.0f), v3(sg, 0.8f), 30.0f, 4.0f);
        focusOn(v3(who, 0.9f), 0.9f, 1.0f);
      }
      break;
    }
    case CineShot::ReplayCinematic: {
      // round the scorer as he strikes it, very slow; then after the ball
      // (the keeper and the net in the picture)
      if (shotT_ <= dt_ + 1e-4f) orbit0_ = match::angleOf(sub(Vector2{0.0f, kHalfWidth + 10.0f}, replayAnchor_));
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
      Vector2 cp = insideBoards(Vector2{replayAnchor_.x + 3.0f, replayAnchor_.y - 13.0f});
      aim(v3(cp, 2.2f), Vector3{sg.x, 0.8f, sg.y}, 24.0f, 5.0f);
      focusOn(Vector3{sg.x, 0.8f, sg.y}, 2.0f, 0.7f);
      break;
    }
    default: aim(Vector3{sg.x * 0.85f, 21.0f, sg.y + 46.0f}, sub3, 24.0f, 4.0f, true); break;
  }
}

int CinematicDirector::replaySegment() const {
  if (scene_ != SceneKind::FoulReplay && scene_ != SceneKind::GoalReplay) return -1;
  return stage_ == ReplayStage::Play ? static_cast<int>(seg_) : -1;
}

void CinematicDirector::fillReplay(render::SceneFrame& f) const {
  if (clip_.empty()) return;
  clip_.sample(playT_, f);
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

  switch (scene_) {
    case SceneKind::GoalKickPrep: {
      // the keeper fetching the ball, putting it down, walking back
      if (r.stage == PrepStage::Fetch || r.stage == PrepStage::Carry) want = CineShot::PrepTaker;
      else if (r.stage == PrepStage::Place) want = CineShot::PrepPlacing;
      else if (r.stage == PrepStage::StepBack) want = CineShot::PrepStepBack;
      else {
        end(Handback::Smooth);
        return;
      }
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      const float endX = B.x >= 0.0f ? kHalfLength : -kHalfLength;
      const float sz = T.y >= 0.0f ? 1.0f : -1.0f;
      const Vector2 kick = unit(r.kickDir, Vector2{-endX / kHalfLength, 0.0f});
      if (shot_ == CineShot::PrepTaker) {
        // a long lens from the corner of the box
        Vector2 cp{endX - (endX > 0.0f ? 1.0f : -1.0f) * 18.0f, sz * (match::kPenaltyAreaHalfWidth + 6.0f)};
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
      // a hand-held camera on the taker, the ball put down in the arc, the
      // walk back (item 10.2)
      const bool staged = r.stage != PrepStage::None;
      // (the ball shot, once cut to, has its moment even though the corner
      // is ready by then: it is not held, and the controls come back with
      // the handback a moment later)
      const bool ballShotDue = !staged && shot_ == CineShot::PrepPlacing && shotT_ < kCornerBallShot;
      if ((r.ready || r.stage == PrepStage::Set || r.stage == PrepStage::RunUp) && !ballShotDue) {
        end(Handback::Smooth);
        return;
      }
      if (staged) {
        if (r.stage == PrepStage::Fetch || r.stage == PrepStage::Carry) want = CineShot::PrepTaker;
        else if (r.stage == PrepStage::Place) want = CineShot::PrepPlacing;
        else want = CineShot::PrepStepBack;
      } else {
        // (no preparation of its own: walking up to the ball, then over it)
        bool there = r.placed && match::dist(T, B) < 1.6f;
        if (shot_ == CineShot::None || shot_ == CineShot::PrepTaker) want = there && shotT_ > 1.0f ? CineShot::PrepPlacing : CineShot::PrepTaker;
        if (shot_ == CineShot::PrepPlacing && shotT_ > 1.8f) {
          end(Handback::Smooth);
          return;
        }
      }
      if (sceneT_ > 12.0f) {
        end(Handback::Smooth);
        return;
      }
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      const Vector2 in = unit(Vector2{-B.x * 0.25f, -B.y}, Vector2{0.0f, -1.0f});  // from the flag into the pitch
      const Vector2 along = sideOf(in);
      const Vector3 shake = handheld(sceneT_ * 1.6f, 0.05f);
      if (shot_ == CineShot::PrepTaker) {
        // still far from the flag: ahead of him on his way there; near it,
        // from the pitch with the flag and the stand behind him
        Vector2 cp = match::dist(T, B) > 10.0f ? insideBoards(aheadOf(T, B, 7.0f))
                                               : insideBoards(add(add(B, mul(in, 9.0f)), mul(along, 2.0f)));
        aim(Vector3Add(v3(cp, 1.7f), shake), v3(T, 1.3f), 28.0f, 4.0f);
        focusOn(v3(T, 1.3f), 1.2f, 0.9f);
      } else if (shot_ == CineShot::PrepPlacing) {
        Vector2 cp = insideBoards(add(add(B, mul(in, 2.6f)), mul(along, 0.8f)));
        aim(Vector3Add(v3(cp, 0.6f), Vector3Scale(shake, 0.5f)), v3(B, 0.3f), 34.0f, 6.0f);
        focusOn(v3(B, 0.3f), 0.6f, 1.0f);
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
      if (r.ready && readyAt_ < 0.0f) readyAt_ = sceneT_;
      if (r.ready && (humanTaker_ || sceneT_ - readyAt_ > 0.9f)) {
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
        Vector2 cp{match::clampf(B.x + along.x * 7.0f, -kHalfLength, kHalfLength), sz * (kHalfWidth + 1.5f)};
        if (match::dist(T, B) > 10.0f) cp = insideBoards(aheadOf(T, B, 7.0f));  // still on his way to the ball
        aim(v3(cp, 1.2f), v3(T, 1.2f), 26.0f, 4.0f);
        focusOn(v3(T, 1.2f), 1.0f, 0.9f);
      } else {
        Vector2 cp = insideBoards(add(add(T, mul(in, 3.4f)), mul(along, 1.2f)));
        aim(v3(cp, 1.5f), v3(T, 1.65f), 30.0f, 5.0f);
        focusOn(v3(T, 1.6f), 0.8f, 1.0f);
      }
      break;
    }
    case SceneKind::PenaltyPrep: {
      // always (item 10.3): the taker walking to his mark, the ball on the
      // spot, the keeper on his line; then the penalty camera
      const Vector2 goal{static_cast<float>(m.attackDir(r.team)) * kHalfLength, 0.0f};
      const Vector2 toGoal = unit(sub(goal, B), attack);
      const Vector2 n = sideOf(toGoal);
      const int keeper = m.keeperOf(1 - r.team);
      if (shot_ == CineShot::None) want = CineShot::PrepTaker;
      else if (shot_ == CineShot::PrepTaker && shotT_ > 1.2f && (match::dist(T, r.mark) < 0.7f || shotT_ > 6.0f || r.ready))
        want = CineShot::PrepBall;
      else if (shot_ == CineShot::PrepBall && shotT_ > 1.4f) want = keeper >= 0 ? CineShot::PrepKeeper : CineShot::None;
      else if (shot_ == CineShot::PrepKeeper && shotT_ > 1.5f) want = CineShot::None;
      if (want == CineShot::None) {
        end(Handback::Cut);  // the penalty camera cuts in
        return;
      }
      if (want != shot_) setShot(want);
      defaultsFor(scene_);
      if (shot_ == CineShot::PrepTaker) {
        Vector2 cp = insideBoards(add(sub(T, mul(toGoal, 3.5f)), mul(n, 0.8f)));
        aim(v3(cp, 1.7f), v3(add(T, mul(toGoal, 2.0f)), 1.2f), 30.0f, 4.0f);
        focusOn(v3(T, 1.3f), 1.0f, 0.9f);
      } else if (shot_ == CineShot::PrepBall) {
        Vector2 cp = sub(add(B, mul(n, 0.9f)), mul(toGoal, 1.8f));
        aim(v3(cp, 0.45f), v3(B, 0.15f), 30.0f, 6.0f);
        focusOn(v3(B, 0.12f), 0.4f, 1.0f);
      } else {
        Vector2 K = live.players[static_cast<size_t>(keeper)].pos;
        Vector2 cp = sub(add(B, mul(n, 0.5f)), mul(toGoal, 2.0f));
        aim(v3(cp, 1.6f), v3(K, 1.35f), fovForHeight(2.0f, match::dist(cp, K), 10.0f, 30.0f), 5.0f);
        focusOn(v3(K, 1.3f), 1.0f, 1.0f);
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
        else if (r.stage == PrepStage::Place) want = CineShot::PrepPlacing;
        else want = r.wallCount > 0 ? CineShot::PrepWall : CineShot::PrepStepBack;
        // (the walk to the ball and the ball put down keep the screen for
        // their moment: the ball is down at two thirds of the action)
        if ((shot_ == CineShot::PrepTaker && shotT_ < kPrepShotMin) || (shot_ == CineShot::PrepPlacing && shotT_ < kPlacingShotMin))
          want = shot_;
        if (atMark && (shot_ == CineShot::PrepWall || shot_ == CineShot::PrepStepBack) && shotT_ > kWallShot) {
          end(Handback::Cut);  // the free-kick camera cuts in
          return;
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
        // low, on the far side of him from the referee: him on the grass in
        // front, the referee coming over behind him (far off: him alone)
        const Vector2 V = live.players[static_cast<size_t>(other_)].pos;
        const Vector2 R = live.officials[0].pos;
        const float dVR = match::dist(V, R);
        const Vector2 away = unit(sub(V, R), n);
        const Vector2 cp = insideBoards(add(add(V, mul(away, 4.2f)), mul(sideOf(away), 1.3f)));
        const bool both = dVR < 14.0f;
        const Vector2 look = both ? add(V, mul(sub(R, V), 0.3f)) : V;
        const float fov = both ? fovToFit(dVR * 0.5f + 2.0f, match::dist(cp, look), aspect_, 26.0f, 46.0f) : 30.0f;
        aim(Vector3Add(v3(cp, 1.0f), shake), v3(look, both ? 0.8f : 0.5f), fov, 4.0f);
        focusOn(v3(V, 0.5f), 1.6f, 0.8f);
      } else if (shot_ == CineShot::PrepTaker) {
        // ahead of him on his way to the ball; near it, from beyond the ball
        // (towards the goal): him walking up to it
        Vector2 cp = match::dist(T, B) > 10.0f ? insideBoards(aheadOf(T, B, 7.0f))
                                               : insideBoards(add(add(B, mul(toGoal, 5.0f)), mul(n, 2.2f)));
        aim(Vector3Add(v3(cp, 1.5f), shake), v3(T, 1.2f), 28.0f, 4.0f);
        focusOn(v3(T, 1.2f), 1.2f, 0.9f);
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

}  // namespace rsf::matchday
