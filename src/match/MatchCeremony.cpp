// Ceremonies of the stoppages (Etapa 3): the referee walks up to the player
// he books and shows the card, the player reacts (and walks off when sent
// off); the scorer runs to celebrate by the corner flag and his teammates
// gather round him while the goalkeeper who conceded reacts and sends the
// ball back to halfway; a big chance missed is lamented. What happens is
// decided by the moment of the match (the minute, the score, how the goal
// came), not thrown at random; the random number generator only breaks ties,
// so a match with the same seed plays the same.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "match/BallHold.hpp"
#include "match/CeremonyMoves.hpp"
#include "match/Hug.hpp"
#include "match/Match.hpp"

namespace rsf::match {

const char* cardSceneName(CardScene s) {
  switch (s) {
    case CardScene::YellowAccept: return "amarelo aceito";
    case CardScene::YellowProtest: return "amarelo com protesto";
    case CardScene::YellowHandsOnHips: return "amarelo, mãos na cintura";
    case CardScene::YellowDisbelief: return "amarelo, mãos na cabeça";
    case CardScene::RedDisbelief: return "vermelho direto, incrédulo";
    case CardScene::RedProtest: return "vermelho direto com protesto";
    case CardScene::SecondYellowHeadDown: return "segundo amarelo, cabeça baixa";
    case CardScene::SecondYellowArgue: return "segundo amarelo com discussão";
    default: return "";
  }
}

const char* celebrationName(CelebrationStyle s) {
  switch (s) {
    case CelebrationStyle::KneeSlide: return "deslizando de joelhos";
    case CelebrationStyle::Point: return "apontando";
    case CelebrationStyle::Jump: return "salto";
    case CelebrationStyle::ArmsOpen: return "braços abertos";
    case CelebrationStyle::Group: return "abraço do grupo";
    case CelebrationStyle::ArmsUp: return "braços para o alto";
    case CelebrationStyle::BadgeKiss: return "beijando o escudo";
    case CelebrationStyle::CupEar: return "mão na orelha para a torcida";
    case CelebrationStyle::Shush: return "pedindo silêncio";
    case CelebrationStyle::SkyPoint: return "apontando para o céu";
    default: return "";
  }
}

const char* keeperReactionName(KeeperReaction r) {
  switch (r) {
    case KeeperReaction::LieDown: return "deitado no gramado";
    case KeeperReaction::Sit: return "sentado";
    case KeeperReaction::Complain: return "reclamando com a defesa";
    case KeeperReaction::LookAtBall: return "olhando a bola";
    default: return "";
  }
}

namespace {

constexpr float kWalk = kWalkPace, kJog = kJogPace, kRun = kRunPace;
constexpr float kCardWalkMax = 5.0f;  // the referee shows the card by then wherever he is
// After a confrontation he turns to the one he sends off and looks at him
// before he shows it (s).
constexpr float kSquaresUp = 1.0f;
// the decisive miss: down on the knees, face down on the grass, back on the knees (Gesture::Despair)
constexpr float kDespairLength = 5.4f;

// The moment a goal sinks in (seconds): the scorer runs on with what is left
// of his run, slowing down, before anybody celebrates (it never starts the
// instant the ball goes in); a little shorter when the player takes him over.
constexpr float kGoalReact = 0.75f, kGoalReactHuman = 0.5f;
// The player has this long to start the celebration where he wants (then it
// starts by itself where the scorer is).
constexpr float kGoalFreeRun = 7.0f;
// A player's celebration in this stadium: a metre inside the advertising
// boards, and never inside a goal (its frame and net, with room to spare).
constexpr float kCelebrationBoards = kBoardsBehind - 1.0f;
constexpr float kGoalKeepOut = 0.45f;

// How long the pause goes on once the celebration started where the player
// chose: the gesture, the teammates reaching him and the hug.
float celebrationTail(CelebrationStyle s) {
  switch (s) {
    case CelebrationStyle::ArmsOpen: return 6.2f;  // the aeroplane run, then arms up
    case CelebrationStyle::KneeSlide: return 5.0f;
    case CelebrationStyle::BadgeKiss: return 5.0f;
    case CelebrationStyle::Jump: return 4.8f;
    case CelebrationStyle::Group: return 4.8f;
    default: return 4.6f;
  }
}

// The scorer has the celebration to himself this long; then he turns to the
// first of his teammates to be with him and takes him in his arms (with the
// whole group round him, the "Group" celebration, at once).
constexpr float kOwnMoment = 1.6f;
constexpr float kHugFrom = 2.6f;  // (as near as that)
constexpr float kHugLeft = 1.6f;  // (with this much left of the pause)

// Towards the nearest stand from a point of the pitch (where a scorer turns to).
Vector2 towardStands(Vector2 p) {
  if (std::fabs(p.y) / kHalfWidth >= std::fabs(p.x) / kHalfLength)
    return Vector2{p.x, (p.y >= 0.0f ? 1.0f : -1.0f) * (kHalfWidth + 12.0f)};
  return Vector2{(p.x >= 0.0f ? 1.0f : -1.0f) * (kHalfLength + 12.0f), p.y};
}

// The keeper's reaction to the goal lasts until then (seconds into the
// ceremony); then he fetches the ball. Lying on the grass he gets up first.
float keeperReactionEnd(const Ceremony& c) { return c.keeperReaction == KeeperReaction::LieDown ? 3.5f : 2.7f; }

// Free to start a gesture (as Match.cpp's canStartAction asks of an action).
bool canStartAction(const MatchPlayer& p) {
  return p.active && p.recover <= 0.0f &&
         (p.body.act == Act::None || p.body.act == Act::GkHold || p.body.act == Act::GkCatch);
}

}  // namespace

// ---------------------------------------------------------------------------
// Common
// ---------------------------------------------------------------------------

void Match::gesture(int i, Gesture g, float dur, Vector2 dir) {
  Body& b = players[i].body;
  if (b.holdingBall) return;
  b.act = g == Gesture::KneeSlide || g == Gesture::Point || g == Gesture::Jump || g == Gesture::ArmsOpen ||
                  g == Gesture::Hug || g == Gesture::ArmsUp || g == Gesture::Applaud || g == Gesture::BadgeKiss ||
                  g == Gesture::CupEar || g == Gesture::Shush || g == Gesture::SkyPoint
              ? Act::Celebrate
              : Act::React;
  b.actParam = gestureParam(g);
  b.actTime = 0.0f;
  b.actDur = dur;
  b.actDir = len(dir) > 0.01f ? norm(dir) : Vector2{1.0f, 0.0f};
  b.actSpeed = 0.0f;  // (a keeper's last dive left its speed here)
  b.mate = -1;
  players[i].kickPending = false;
}

bool Match::ceremonyHolds() const {
  if (ceremony_.kind == CeremonyKind::Card || ceremony_.kind == CeremonyKind::Protest) return true;
  if (ceremony_.kind == CeremonyKind::Miss) return ceremony_.decisive;
  return false;
}

float Match::goalPauseLength() const {
  if (ceremony_.kind == CeremonyKind::Goal) return ceremony_.length;
  return 3.2f;
}

bool Match::celebrationControl() const {
  const Ceremony& c = ceremony_;
  return c.kind == CeremonyKind::Goal && c.human && phase_ == Phase::GoalPause && c.arrived < 0.0f && c.time >= c.react &&
         c.actor >= 0 && players[c.actor].active;
}

bool Match::celebrateNow() {
  if (!celebrationControl()) return false;
  Ceremony& c = ceremony_;
  const MatchPlayer& s = players[c.actor];
  c.style = chooseCelebration(c.actor, c.team, c.assist, len(s.body.vel) > 3.5f);
  c.spot = s.body.pos;  // the teammates come to him where he is
  beginCelebration();
  return true;
}

bool Match::hugging(int i, int j) const {
  const Ceremony& c = ceremony_;
  return c.kind == CeremonyKind::Goal && c.hugger >= 0 && ((c.actor == i && c.hugger == j) || (c.actor == j && c.hugger == i));
}

void Match::updateHug() {
  Ceremony& c = ceremony_;
  if (c.hugger >= 0 || c.arrived < 0.0f || !c.celebrated) return;
  Body& s = players[c.actor].body;
  if (!players[c.actor].active || s.holdingBall) return;
  // (up from his knees first)
  const bool gesturing = s.act == Act::Celebrate || s.act == Act::React;
  if (s.act != Act::None && !(gesturing && !groundGesture(gestureOf(s.actParam)))) return;
  if (c.style != CelebrationStyle::Group && c.time < c.arrived + kOwnMoment) return;
  // (the player's aeroplane runs on, the arms up after it)
  if (c.human && c.style == CelebrationStyle::ArmsOpen && !c.followed) return;
  const float left = c.length - c.time;
  if (left < kHugLeft) return;
  float best = kHugFrom;
  for (int k = 0; k < c.mateCount; ++k) {
    const int j = c.mates[k];
    if (j < 0 || !players[j].active || players[j].body.holdingBall) continue;
    const Body& m = players[j].body;
    if (m.act != Act::None && m.act != Act::Celebrate && m.act != Act::React) continue;
    const float d = dist(m.pos, s.pos);
    if (d < best) best = d, c.hugger = j;
  }
  if (c.hugger < 0) return;
  c.hugAt = c.time;
  c.hugFor = clampf(left + 0.4f, hug::kShortest, hug::kLength);
  c.followed = true;
  // (the pause goes on until their arms are down again)
  c.length = std::max(c.length, c.hugAt + c.hugFor + 0.4f);
  gesture(c.actor, Gesture::Hug, c.hugFor);
  gesture(c.hugger, Gesture::Hug, c.hugFor);
  s.mate = c.hugger;
  players[c.hugger].body.mate = c.actor;
}

void Match::hugCommands() {
  const Ceremony& c = ceremony_;
  if (c.hugger < 0 || c.time > c.hugAt + c.hugFor) return;
  // the scorer turns to him and waits, the other walks into his arms
  for (int k = 0; k < 2; ++k) {
    const int i = k == 0 ? c.actor : c.hugger;
    const Body &me = players[i].body, &mate = players[k == 0 ? c.hugger : c.actor].body;
    PlayerCommand cmd;
    if (k == 1) {
      const Vector2 v = hug::approach(me, mate, 2.4f);
      const float jog = std::max(1.0f, players[i].maxSpeed()) * MatchPlayer::kJog;
      cmd.move = Vector2{v.x / jog, v.y / jog};
    }
    const Vector2 way = fromAngle(hug::facing(me, mate));
    cmd.hasFace = true;
    cmd.face = Vector2{me.pos.x + 5.0f * way.x, me.pos.y + 5.0f * way.y};
    commands[i] = cmd;
  }
}

void Match::beginCelebration() {
  Ceremony& c = ceremony_;
  c.arrived = c.time;
  c.celebrated = false;  // updateCeremony starts his gesture
  if (c.human) c.length = c.time + celebrationTail(c.style);
}

Vector2 Match::celebrationBounds(Vector2 p) {
  const float bx = kHalfLength + kCelebrationBoards, by = kHalfWidth + kCelebrationBoards;
  p.x = clampf(p.x, -bx, bx);
  p.y = clampf(p.y, -by, by);
  // a goal (posts, net and the room round them) is in the way: out by its nearest face
  const float ax = std::fabs(p.x), front = kHalfLength - kGoalKeepOut, back = kHalfLength + kGoalDepthGround + kGoalKeepOut,
              side = kGoalHalfWidth + kGoalKeepOut;
  if (ax > front && ax < back && std::fabs(p.y) < side) {
    const float sx = p.x >= 0.0f ? 1.0f : -1.0f, sy = p.y >= 0.0f ? 1.0f : -1.0f;
    const float toFront = ax - front, toBack = back - ax, toSide = side - std::fabs(p.y);
    if (toFront <= toBack && toFront <= toSide) p.x = sx * front;
    else if (toBack <= toSide) p.x = sx * std::min(back, bx);
    else p.y = sy * side;
  }
  return p;
}

CelebrationStyle Match::chooseCelebration(int who, int scoring, int assist, bool running) {
  const MatchPlayer& s = players[who];
  const float minute = (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
  const int diff = teams[scoring].score - teams[other(scoring)].score;  // the goal already counted
  const bool defender = s.role == Pos::CB || s.role == Pos::LB || s.role == Pos::RB || s.role == Pos::LWB || s.role == Pos::RWB;
  const bool assistNear = assist >= 0 && dist(players[assist].body.pos, s.body.pos) < 30.0f;
  const bool away = scoring == 1;  // the visitors (team 1) play in front of the home crowd
  uint32_t h = 2166136261u;
  for (char ch : s.info.id) h = (h ^ static_cast<uint8_t>(ch)) * 16777619u;
  auto recent = [&](CelebrationStyle st, int last) {
    for (int k = 0; k < last; ++k)
      if (recentCelebrations_[static_cast<size_t>(k)] == static_cast<int8_t>(st)) return true;
    return false;
  };
  CelebrationStyle pick = CelebrationStyle::Count;
  // the moment decides first: a late equaliser or winner on the knees (if
  // he is running), a goal set up by a teammate pointing at him, a rout with
  // arms open, a defender's goal (a set piece, usually) with the whole
  // group; never the same as the goal before
  if (minute >= 80.0f && (diff == 0 || diff == 1) && running) pick = CelebrationStyle::KneeSlide;
  else if (assistNear) pick = CelebrationStyle::Point;
  else if (diff >= 3) pick = CelebrationStyle::ArmsOpen;
  else if (defender) pick = CelebrationStyle::Group;
  if (pick != CelebrationStyle::Count && recent(pick, 1)) pick = CelebrationStyle::Count;
  if (pick == CelebrationStyle::Count) {
    // otherwise one that fits him and the place, never one of the last three
    // of the match: his own celebration above all (each player has his), the
    // home crowd silenced or teased by a visitor, the crest kissed at home
    static constexpr CelebrationStyle kOwn[6] = {CelebrationStyle::ArmsUp,    CelebrationStyle::Jump,     CelebrationStyle::KneeSlide,
                                                 CelebrationStyle::BadgeKiss, CelebrationStyle::SkyPoint, CelebrationStyle::CupEar};
    float w[static_cast<size_t>(CelebrationStyle::Count)] = {};
    auto set = [&](CelebrationStyle st, float v) { w[static_cast<size_t>(st)] = v; };
    set(CelebrationStyle::KneeSlide, running ? 1.0f : 0.0f);
    set(CelebrationStyle::Point, 0.0f);
    set(CelebrationStyle::Jump, 1.0f);
    set(CelebrationStyle::ArmsOpen, running ? 1.2f : 0.5f);
    set(CelebrationStyle::Group, 0.5f);
    set(CelebrationStyle::ArmsUp, 1.0f);
    set(CelebrationStyle::BadgeKiss, away ? 0.7f : 1.4f);
    set(CelebrationStyle::CupEar, away ? 1.6f : 0.6f);
    set(CelebrationStyle::Shush, away && diff >= 0 ? 1.6f : 0.25f);
    set(CelebrationStyle::SkyPoint, 1.0f);
    const CelebrationStyle own = kOwn[h % 6];
    if (own != CelebrationStyle::KneeSlide || running) w[static_cast<size_t>(own)] *= 3.0f;
    float total = 0.0f;
    for (size_t k = 0; k < static_cast<size_t>(CelebrationStyle::Count); ++k) {
      if (recent(static_cast<CelebrationStyle>(k), 3)) w[k] = 0.0f;
      total += w[k];
    }
    if (total <= 0.0f) {
      pick = CelebrationStyle::ArmsUp;
    } else {
      // the same match plays the same: drawn from the seed, the goals so far
      // and the scorer, not from the match's random numbers (the play after
      // the goal goes on as it would)
      uint64_t x = cfg_.seed * 0x9E3779B97F4A7C15ull ^ (static_cast<uint64_t>(teams[0].score * 31 + teams[1].score) << 17) ^ h;
      x ^= x >> 33;
      x *= 0xff51afd7ed558ccdull;
      x ^= x >> 33;
      float r = static_cast<float>(static_cast<double>(x % 1000003u) / 1000003.0) * total;
      pick = CelebrationStyle::ArmsUp;
      for (size_t k = 0; k < static_cast<size_t>(CelebrationStyle::Count); ++k) {
        if (w[k] <= 0.0f) continue;
        pick = static_cast<CelebrationStyle>(k);
        if (r < w[k]) break;
        r -= w[k];
      }
    }
  }
  // remembered: the next goals celebrate otherwise
  recentCelebrations_[2] = recentCelebrations_[1];
  recentCelebrations_[1] = recentCelebrations_[0];
  recentCelebrations_[0] = static_cast<int8_t>(pick);
  return pick;
}

bool Match::skipCeremony() {
  if (ceremony_.kind == CeremonyKind::None) return false;
  giveHeldCard();  // (a confrontation: the card it would have ended with)
  auto calm = [&](int i) {
    if (i < 0) return;
    Body& b = players[i].body;
    if (b.act == Act::Celebrate || b.act == Act::React || b.act == Act::Fall || b.act == Act::GetUp) {
      b.act = Act::None;
      b.actTime = 0.0f;
    }
    b.mate = -1;
    players[i].recover = 0.0f;
  };
  // everybody's gestures stop: nobody is left frozen in one
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    Act a = players[i].body.act;
    if (a == Act::Celebrate || a == Act::React) calm(i);
  }
  Official& ref = officials[0];
  if (ref.body.act == Act::Card || ref.body.act == Act::React) ref.body.act = Act::None;
  if (ceremony_.kind == CeremonyKind::Card) {
    calm(ceremony_.actor);
    calm(ceremony_.other);
    MatchPlayer& p = players[ceremony_.actor];
    if (p.leaving && p.subBench < 0) {
      // sent off: already off the pitch
      p.leaving = false;
      p.leaveWait = 0.0f;
      p.body.pos = p.exitTo;
      p.body.vel = Vector2{0.0f, 0.0f};
    }
  } else if (ceremony_.kind == CeremonyKind::Goal) {
    calm(ceremony_.keeper);
    if (ceremony_.keeper >= 0 && players[ceremony_.keeper].body.holdingBall) {
      players[ceremony_.keeper].body.holdingBall = false;
      if (owner == ceremony_.keeper) owner = -1;
    }
    phaseTime_ = std::max(phaseTime_, ceremony_.length);  // the next step sets the kick-off
  }
  ceremony_ = Ceremony{};
  return true;
}

// ---------------------------------------------------------------------------
// Cards
// ---------------------------------------------------------------------------

void Match::startCardCeremony(int i, int kind) {
  if (!cfg_.ceremonies) return;
  if (phase_ == Phase::GoalPause || phase_ == Phase::HalfTime || phase_ == Phase::FullTime) return;
  // one card shown at a time: a second one in the same stoppage is shown at
  // once, without the walk up to the player
  if (ceremony_.kind == CeremonyKind::Goal || ceremony_.kind == CeremonyKind::Card) return;
  if (ceremony_.kind == CeremonyKind::Protest) skipCeremony();  // the card ends the protest
  MatchPlayer& p = players[i];
  Ceremony c;
  c.kind = CeremonyKind::Card;
  c.actor = i;
  c.team = p.team;
  c.cardKind = kind;
  // how he takes it: his team's situation, the minute, his position
  const float minute = (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
  const int diff = teams[p.team].score - teams[other(p.team)].score;
  const bool tense = minute > 70.0f && std::abs(diff) <= 1;
  const bool losing = diff < 0;
  const bool defender = !p.keeper && (p.role == Pos::CB || p.role == Pos::LB || p.role == Pos::RB || p.role == Pos::LWB ||
                                      p.role == Pos::RWB || p.role == Pos::CDM);
  if (kind == 1) {
    if (tense || (losing && chance(rng_, 0.6f))) c.card = chance(rng_, 0.65f) ? CardScene::YellowProtest : CardScene::YellowDisbelief;
    else if (defender) c.card = chance(rng_, 0.6f) ? CardScene::YellowHandsOnHips : CardScene::YellowAccept;
    else c.card = chance(rng_, 0.55f) ? CardScene::YellowAccept : CardScene::YellowDisbelief;
  } else if (kind == 2) {
    c.card = tense || losing ? CardScene::RedProtest : CardScene::RedDisbelief;
  } else {
    c.card = tense ? CardScene::SecondYellowArgue : CardScene::SecondYellowHeadDown;
  }
  // now and then a teammate steps in to take a protesting player away
  bool protest = c.card == CardScene::YellowProtest || c.card == CardScene::RedProtest || c.card == CardScene::SecondYellowArgue;
  if (protest && chance(rng_, (kind == 1 ? 0.14f : 0.30f) * (tense ? 1.6f : 1.0f))) {
    float best = 18.0f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = first(p.team) + k;
      if (j == i || !players[j].active || players[j].keeper) continue;
      float d = dist(players[j].body.pos, p.body.pos);
      if (d < best) best = d, c.other = j;
    }
    c.confrontation = c.other >= 0;
  }
  // the referee comes to a couple of metres from him
  Vector2 rp = officials[0].body.pos;
  Vector2 toRef{rp.x - p.body.pos.x, rp.y - p.body.pos.y};
  float L = len(toRef);
  Vector2 dir = L > 0.1f ? Vector2{toRef.x / L, toRef.y / L} : Vector2{0.0f, -1.0f};
  c.refSpot = clampToRect(Vector2{p.body.pos.x + dir.x * 2.1f, p.body.pos.y + dir.y * 2.1f}, kHalfLength - 1.0f, kHalfWidth - 1.0f);
  c.length = 30.0f;  // set once the card is shown
  restart.ready = false;
  ceremony_ = c;
  // sent off: out of the game at once; he leaves once the card is shown and
  // he has taken it in (updateCeremony lets him go)
  if (kind >= 2) sendOff(i, 60.0f);
}

// ---------------------------------------------------------------------------
// Goals
// ---------------------------------------------------------------------------

void Match::startGoalCeremony(int scoring, int scorer, int assist, int end) {
  if (!cfg_.ceremonies) return;
  Ceremony c;
  c.kind = CeremonyKind::Goal;
  c.team = scoring;
  c.end = end;
  // who celebrates: the scorer, or (own goal) the attacker nearest the goal
  int who = scorer >= 0 && teamOf(scorer) == scoring && players[scorer].active ? scorer : -1;
  if (who < 0) {
    float best = 1e9f;
    Vector2 goal{static_cast<float>(end) * kHalfLength, 0.0f};
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = first(scoring) + k;
      if (!players[j].active || players[j].keeper) continue;
      float d = dist(players[j].body.pos, goal);
      if (d < best) best = d, who = j;
    }
  }
  if (who < 0) return;
  c.actor = who;
  c.assist = assist >= 0 && teamOf(assist) == scoring && players[assist].active && assist != who ? assist : -1;
  const MatchPlayer& s = players[who];
  // the corner flag on his side of the pitch (the near side when he is in
  // the middle: the side of the main camera), or the crowd behind the
  // touchline when he scored from far out
  float side = std::fabs(s.body.pos.y) < 6.0f ? 1.0f : (s.body.pos.y >= 0.0f ? 1.0f : -1.0f);
  Vector2 corner{static_cast<float>(end) * (kHalfLength - 3.0f), side * (kHalfWidth - 3.0f)};
  if (dist(corner, s.body.pos) > 32.0f) corner = Vector2{clampf(s.body.pos.x, -kHalfLength + 8.0f, kHalfLength - 8.0f), side * (kHalfWidth - 3.0f)};
  c.spot = corner;
  const float minute = (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
  // The player's own team scored and the presentation follows the scorer:
  // the player takes him where he wants and celebrates on the button
  // (celebrateNow); otherwise the computer runs him to his spot and
  // celebrates there, the celebration chosen now from the moment of the
  // match (chooseCelebration: a late equaliser on the knees, a goal set up
  // by a teammate pointing at him, ..., never one of the last ones seen).
  c.human = cfg_.controlledCelebration && cfg_.humanTeam == scoring;
  c.react = c.human ? kGoalReactHuman : kGoalReact;
  c.freeUntil = c.react + kGoalFreeRun;
  if (c.human) {
    controlled_ = who;  // the scorer is the player's to move
    c.style = CelebrationStyle::ArmsUp;  // chosen when it starts (celebrateNow)
  } else {
    c.style = chooseCelebration(who, scoring, c.assist, true);
  }
  // up to five teammates join him (the one who set it up first), in the
  // order they come round him so that nobody runs across another: the ones
  // near where he celebrates (the player's scorer, where he is: he has no
  // corner to run to), and the three nearest however far they are
  const Vector2 meet = c.human ? s.body.pos : c.spot;
  std::vector<int> cand;
  if (c.assist >= 0) cand.push_back(c.assist);
  std::vector<std::pair<float, int>> near;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = first(scoring) + k;
    if (j == who || j == c.assist || !players[j].active || players[j].keeper) continue;
    near.emplace_back(dist(players[j].body.pos, meet), j);
  }
  std::sort(near.begin(), near.end());
  for (const auto& [d, j] : near)
    if (cand.size() < 3 || (cand.size() < 5 && d < 45.0f)) cand.push_back(j);
  std::sort(cand.begin(), cand.end(), [&](int a, int b) {
    Vector2 da{players[a].body.pos.x - meet.x, players[a].body.pos.y - meet.y};
    Vector2 db{players[b].body.pos.x - meet.x, players[b].body.pos.y - meet.y};
    return angleOf(da) < angleOf(db);
  });
  for (size_t k = 0; k < cand.size(); ++k) c.mates[k] = cand[k];
  c.mateCount = static_cast<int>(cand.size());
  // the goalkeeper who conceded, by what happened
  const int conceding = other(scoring);
  c.keeper = keeperOf(conceding);
  const int concDiff = teams[conceding].score - teams[scoring].score;
  c.rout = concDiff <= -3;
  if (c.keeper >= 0) {
    const Body& kb = players[c.keeper].body;
    int defender = -1;
    float bestD = 4.5f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = first(conceding) + k;
      if (j == c.keeper || !players[j].active) continue;
      float d = dist(players[j].body.pos, s.body.pos);
      if (d < bestD) bestD = d, defender = j;
    }
    Vector2 goal{static_cast<float>(end) * kHalfLength, 0.0f};
    float shotDistance = lastKicker >= 0 ? dist(players[lastKicker].body.pos, goal) : 0.0f;
    if (minute >= 80.0f && concDiff <= 0 && concDiff >= -1) c.keeperReaction = KeeperReaction::LieDown;
    else if (kb.act == Act::GkDive || kb.act == Act::GetUp) c.keeperReaction = KeeperReaction::Sit;
    else if (defender >= 0 && shotDistance < 18.0f) c.keeperReaction = KeeperReaction::Complain, c.complainTo = defender;
    else c.keeperReaction = KeeperReaction::LookAtBall;
  }
  // the moment it sinks in, the run to his spot, the celebration and the
  // hug; the player's, until he celebrates (then celebrationTail)
  c.length = c.human ? c.freeUntil + celebrationTail(CelebrationStyle::ArmsOpen)
                     : c.react + (c.style == CelebrationStyle::KneeSlide ? 8.6f : 8.0f);
  ceremony_ = c;
}

// ---------------------------------------------------------------------------
// Missed chances
// ---------------------------------------------------------------------------

void Match::startMissCeremony(int shooter, bool decisive) {
  if (!cfg_.ceremonies || shooter < 0 || !players[shooter].active) return;
  if (ceremony_.kind != CeremonyKind::None) return;
  Ceremony c;
  c.kind = CeremonyKind::Miss;
  c.actor = shooter;
  c.team = teamOf(shooter);
  c.decisive = decisive;
  Vector2 goal{static_cast<float>(attackDir(c.team)) * kHalfLength, 0.0f};
  float d = dist(players[shooter].body.pos, goal);
  bool saved = false;
  int k = keeperOf(other(c.team));
  if (k >= 0) saved = players[k].body.holdingBall || players[k].body.act == Act::GkDive || players[k].body.act == Act::GkCatch;
  if (decisive) c.miss = MissReaction::Kneel;
  else if (d < 8.0f) c.miss = MissReaction::Crouch;
  else if (saved) c.miss = MissReaction::LookUp;
  else if (restart.kind == RestartKind::GoalKick && phase_ == Phase::Restart && std::fabs(ball.pos.z) < kGoalHalfWidth + 1.5f)
    c.miss = MissReaction::Disbelief;  // just over or just wide
  else c.miss = MissReaction::HandsOnHead;
  c.length = decisive ? 0.3f + kDespairLength + 0.2f : 2.8f;
  c.team = teamOf(shooter);
  ceremony_ = c;
}

// ---------------------------------------------------------------------------
// A penalty contested (item 6.2 of the official Etapa 3)
// ---------------------------------------------------------------------------

namespace {
constexpr uint8_t beatOf(Gesture x) { return static_cast<uint8_t>(x); }
}  // namespace

// Each one of the group has his own gestures, one after another: the leader
// at the referee with his arms out, then pointing out of the area (it was
// outside, he got the ball), then pleading; the second waving it away ("no,
// never"), arms out, hands on the hips; the one who stays back with his
// hands on his head, then his head back to the sky; the fourth (a heated
// moment) arms out, pleading, the wave.
const ProtestBeat* protestScript(int k, int* count) {
  static const ProtestBeat lead[] = {
      {beatOf(Gesture::Protest), 1.5f}, {beatOf(Gesture::Point), 1.1f}, {beatOf(Gesture::Plead), 1.4f}};
  static const ProtestBeat second[] = {
      {beatOf(Gesture::WaveOff), 1.3f}, {beatOf(Gesture::Protest), 1.4f}, {beatOf(Gesture::HandsOnHips), 1.6f}};
  static const ProtestBeat back[] = {{beatOf(Gesture::HandsOnHead), 1.9f}, {beatOf(Gesture::LookUp), 1.4f}};
  static const ProtestBeat fourth[] = {
      {beatOf(Gesture::Protest), 1.2f}, {beatOf(Gesture::Plead), 1.2f}, {beatOf(Gesture::WaveOff), 1.1f}};
  switch (k) {
    case 0: *count = 3; return lead;
    case 1: *count = 3; return second;
    case 2: *count = 2; return back;
    default: *count = 3; return fourth;
  }
}

void Match::startProtestCeremony() {
  if (!cfg_.ceremonies || phase_ != Phase::Restart || restart.kind != RestartKind::Penalty) return;
  if (ceremony_.kind != CeremonyKind::None) return;  // a card being shown comes first (with its own reaction)
  const int def = other(restart.team);
  const Vector2 rp = officials[0].body.pos;
  Ceremony c;
  c.kind = CeremonyKind::Protest;
  c.team = def;
  // the moment: late in a close match more of them go, for longer; a team
  // well beaten hardly bothers
  const float minute = (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
  const int diff = teams[def].score - teams[restart.team].score;
  c.heated = minute > 70.0f && diff >= -1 && diff <= 1;
  int want = c.heated ? 4 : (chance(rng_, 0.45f) ? 3 : 2);
  if (diff <= -3) want = 1;
  // who: the one who gave it away leads (if he is not far off), then the nearest
  std::vector<std::pair<float, int>> nearBy;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = first(def) + k;
    const MatchPlayer& p = players[i];
    if (!p.active || p.keeper) continue;
    float d = dist(p.body.pos, rp);
    if (d < 24.0f) nearBy.push_back({d, i});
  }
  std::sort(nearBy.begin(), nearBy.end());
  int lead = -1;
  const int off = restart.offender;
  if (off >= 0 && teamOf(off) == def && players[off].active && !players[off].keeper && dist(players[off].body.pos, rp) < 24.0f)
    lead = off;
  else if (!nearBy.empty())
    lead = nearBy.front().second;
  if (lead < 0) return;
  c.crowd[c.crowdCount++] = lead;
  for (const auto& [d, i] : nearBy)
    if (i != lead && c.crowdCount < std::min(want, Ceremony::kProtesters)) c.crowd[c.crowdCount++] = i;
  c.actor = lead;
  // their places round the referee: the leader face to face, the second
  // and the fourth to either side of him, the third further back
  Vector2 u = norm(Vector2{players[lead].body.pos.x - rp.x, players[lead].body.pos.y - rp.y});
  if (len(u) < 0.5f) u = Vector2{-static_cast<float>(attackDir(restart.team)), 0.0f};
  auto turn = [](Vector2 v, float a) {
    return Vector2{v.x * std::cos(a) - v.y * std::sin(a), v.x * std::sin(a) + v.y * std::cos(a)};
  };
  float s1 = 1.0f;
  if (c.crowdCount > 1) {
    Vector2 q = players[c.crowd[1]].body.pos;
    s1 = cross(u, Vector2{q.x - rp.x, q.y - rp.y}) >= 0.0f ? 1.0f : -1.0f;
  }
  const float spread[Ceremony::kProtesters] = {0.0f, 0.95f * s1, -0.55f * s1, -1.1f * s1};
  const float reach[Ceremony::kProtesters] = {1.35f, 1.9f, 4.6f, 2.05f};
  for (int k = 0; k < c.crowdCount; ++k) {
    Vector2 v = turn(u, spread[k] + frand(rng_, -0.12f, 0.12f));
    float r = reach[k] * frand(rng_, 0.92f, 1.1f);
    c.around[k] = Vector2{v.x * r, v.y * r};
    // each from his own moment, his gestures a little longer or shorter
    c.due[k] = k == 0 ? frand(rng_, 0.0f, 0.15f) : 0.2f * static_cast<float>(k) + frand(rng_, 0.15f, 0.6f);
    c.scale[k] = frand(rng_, 0.85f, 1.2f);
    c.gap[k] = frand(rng_, 0.08f, 0.4f);
  }
  // now and then a cooler head comes to take the leader away
  if (chance(rng_, c.heated ? 0.6f : 0.35f)) {
    float best = -1.0f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int i = first(def) + k;
      const MatchPlayer& p = players[i];
      bool inCrowd = false;
      for (int j = 0; j < c.crowdCount; ++j) inCrowd = inCrowd || c.crowd[j] == i;
      if (!p.active || p.keeper || inCrowd || dist(p.body.pos, rp) > 32.0f) continue;
      if (p.sk.composure > best) best = p.sk.composure, c.calmer = i;
    }
  }
  // an attacker applauds the decision (not the taker, not the one brought down)
  if (chance(rng_, 0.7f)) {
    float best = 25.0f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int i = first(restart.team) + k;
      const MatchPlayer& p = players[i];
      if (!p.active || p.keeper || i == restart.taker || i == restart.victim) continue;
      float d = dist(p.body.pos, restart.spot);
      if (d < best) best = d, c.cheer = i;
    }
  }
  c.keeperProtests = chance(rng_, c.heated ? 0.6f : 0.35f);
  c.refSpot = clampToRect(rp, kHalfLength - 1.0f, kHalfWidth - 1.0f);
  c.refLeaves = c.heated ? 4.6f : 3.6f;
  c.length = c.refLeaves + (c.heated ? 2.2f : 1.8f);
  restart.ready = false;
  ceremony_ = c;
}

void Match::watchShot() {
  // a new shot: was it a clear chance?
  for (const MatchEvent& e : events) {
    if (e.type == EventType::Kick && isShot(static_cast<KickType>(e.extra)) && e.player >= 0) {
      const int i = e.player, t = teamOf(i);
      Vector2 at = players[i].body.pos;
      Vector2 goal{static_cast<float>(attackDir(t)) * kHalfLength, 0.0f};
      float d = dist(at, goal);
      // defenders between him and the goal (the keeper apart)
      int inWay = 0;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        int j = first(other(t)) + k;
        if (!players[j].active || players[j].keeper) continue;
        Vector2 q = players[j].body.pos;
        Vector2 toGoal{goal.x - at.x, goal.y - at.y};
        Vector2 toQ{q.x - at.x, q.y - at.y};
        float along = dot(toQ, toGoal) / std::max(0.1f, len(toGoal));
        if (along < 0.5f || along > d) continue;
        float across = std::fabs(cross(norm(toGoal), toQ));
        if (across < 1.2f + 0.12f * along) ++inWay;
      }
      bool oneOnOne = inWay == 0 && d < 18.0f && std::fabs(at.y) < 14.0f;
      const float minute = (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
      shotWatch_.shooter = i;
      shotWatch_.time = simTime_;
      shotWatch_.big = (d < 11.0f && std::fabs(at.y) < 9.0f) || oneOnOne;
      shotWatch_.decisive = oneOnOne && minute >= 85.0f && half_ == 2 && teams[t].score - teams[other(t)].score == -1;
    }
    if (e.type == EventType::Goal) shotWatch_.shooter = -1;
  }
  if (shotWatch_.shooter < 0) return;
  if (simTime_ - shotWatch_.time > 4.0f) {
    shotWatch_.shooter = -1;
    return;
  }
  // settled without a goal: out for a goal kick or a corner, or in the keeper's hands
  bool out = phase_ == Phase::Restart && (restart.kind == RestartKind::GoalKick || restart.kind == RestartKind::Corner);
  int k = keeperOf(other(teamOf(shotWatch_.shooter)));
  bool held = phase_ == Phase::Play && k >= 0 && owner == k && players[k].body.holdingBall;
  if (!out && !held) return;
  if (shotWatch_.big) startMissCeremony(shotWatch_.shooter, shotWatch_.decisive && out);
  shotWatch_.shooter = -1;
}

// ---------------------------------------------------------------------------
// Each step: what the people of the ceremony do
// ---------------------------------------------------------------------------

void Match::ceremonyCommands() {
  Ceremony& c = ceremony_;
  if (c.kind == CeremonyKind::None) return;
  if (c.kind == CeremonyKind::Card) {
    if (c.actor < 0) return;
    if (c.clash.rival >= 0) clashCommands();
    if (clashOn()) return;
    MatchPlayer& p = players[c.actor];
    Vector2 ref = officials[0].body.pos;
    if (p.active) {
      // he stops where he is and faces the referee
      goTo(commands[c.actor], p, p.body.pos, kWalk, false, ref);
      if (c.cardAt >= 0.0f && c.time > c.cardAt + 2.6f && (c.card == CardScene::YellowAccept || c.card == CardScene::YellowHandsOnHips)) {
        // then walks away, back to his place
        Vector2 back{p.body.pos.x - static_cast<float>(attackDir(p.team)) * 4.0f, p.body.pos.y};
        goTo(commands[c.actor], p, back, kWalk, false, back);
      }
    } else if (p.leaving && p.leaveWait > 0.0f) {
      // sent off, still standing there: turned to the referee
      Vector2 f{ref.x - p.body.pos.x, ref.y - p.body.pos.y};
      if (len(f) > 0.1f) p.body.facing = approachAngle(p.body.facing, angleOf(f), 5.0f * kDt);
    }
    if (c.confrontation && c.other >= 0 && players[c.other].active) {
      // the teammate comes between him and the referee (after a
      // confrontation, from the side he had him by)
      Vector2 a = p.body.pos;
      Vector2 toRef{ref.x - a.x, ref.y - a.y};
      float L = std::max(0.1f, len(toRef));
      const float s = c.clash.rival >= 0 && cross(toRef, c.clash.side) < 0.0f ? -1.0f : 1.0f;
      // (out of reach of his arms, whatever he makes of the card)
      Vector2 at{a.x + toRef.x / L * 0.65f - s * toRef.y / L * 0.80f, a.y + toRef.y / L * 0.65f + s * toRef.x / L * 0.80f};
      const MatchPlayer& mate = players[c.other];
      goTo(commands[c.other], mate, at, std::min(kRun, mate.lastSteps(dist(mate.body.pos, at)) / std::max(1.0f, MatchPlayer::kJog * mate.maxSpeed())), true, a,
           0.05f);
    }
    return;
  }
  if (c.kind == CeremonyKind::Protest) {
    // the group round the referee, each at his place; when he walks away to
    // the spot they follow him a few steps, then go to their places (the
    // set-piece AI); the cooler head between the leader and the referee; the
    // attacker who applauds stops for it
    const Vector2 rp = officials[0].body.pos;
    for (int k = 0; k < c.crowdCount; ++k) {
      const int i = c.crowd[k];
      if (i < 0 || !players[i].active) continue;
      MatchPlayer& p = players[i];
      Vector2 place{c.refSpot.x + c.around[k].x, c.refSpot.y + c.around[k].y};
      if (c.time >= c.refLeaves) {
        if (c.time > c.refLeaves + 0.7f + 0.4f * static_cast<float>(k)) continue;  // let go
        Vector2 from = norm(Vector2{p.body.pos.x - rp.x, p.body.pos.y - rp.y});
        float r = 1.7f + 0.5f * static_cast<float>(k);
        place = Vector2{rp.x + from.x * r, rp.y + from.y * r};
      }
      const float far = dist(p.body.pos, place);
      // the leader runs at him; the others come at a run, the one who stays back at a jog
      const float pace = k == 2 ? kJog : kRun;
      goTo(commands[i], p, place, pace, k == 0 && far > 8.0f, rp);
    }
    if (c.calmer >= 0 && players[c.calmer].active && c.crowd[0] >= 0 && c.time > 0.9f &&
        c.time < c.refLeaves + 1.4f) {
      const Vector2 a = players[c.crowd[0]].body.pos;
      Vector2 toRef{rp.x - a.x, rp.y - a.y};
      float L = std::max(0.1f, len(toRef));
      Vector2 at{a.x + toRef.x / L * 0.75f - toRef.y / L * 0.45f, a.y + toRef.y / L * 0.75f + toRef.x / L * 0.45f};
      goTo(commands[c.calmer], players[c.calmer], at, kRun, true, a);
    }
    if (c.cheer >= 0 && players[c.cheer].active && c.time < 2.2f) {
      MatchPlayer& q = players[c.cheer];
      goTo(commands[c.cheer], q, q.body.pos, kWalk, false, restart.spot);
    }
    return;
  }
  if (c.kind == CeremonyKind::Miss) {
    MatchPlayer& p = players[c.actor];
    // the shooter stops for his reaction (unless the player controls him and play goes on)
    if (p.active && (phase_ != Phase::Play || c.actor != controlled_) && c.time < c.length) {
      Vector2 goal{static_cast<float>(attackDir(c.team)) * kHalfLength, 0.0f};
      goTo(commands[c.actor], p, p.body.pos, kWalk, false, goal);
    }
    return;
  }
  // ---- goal: everybody ----
  const int scoring = c.team, conceding = other(scoring);
  MatchPlayer& s = players[c.actor];
  for (auto& cmd : commands) cmd = PlayerCommand{};
  // the scorer: first the moment it sinks in (he runs on with what is left
  // of his run, slowing down, his head turning to the stands: nobody
  // celebrates the instant the ball goes in); then to his spot (a knee slide
  // starts a few metres before it), or wherever the player takes him; his
  // celebration there
  {
    Vector2 d{c.spot.x - s.body.pos.x, c.spot.y - s.body.pos.y};
    float L = len(d);
    Vector2 crowd = c.human ? towardStands(s.body.pos)
                            : Vector2{c.spot.x + (c.spot.x - 0.0f) * 0.1f, c.spot.y + (c.spot.y >= 0.0f ? 8.0f : -8.0f)};
    const Vector2 v = s.body.vel;
    const float speed = len(v);
    auto ahead = [&](float metres) {
      return celebrationBounds(speed > 0.5f ? Vector2{s.body.pos.x + v.x / speed * metres, s.body.pos.y + v.y / speed * metres}
                                            : s.body.pos);
    };
    if (c.time < c.react) {
      Vector2 on = ahead(3.0f);
      goTo(commands[c.actor], s, on, kJog, false, c.human ? on : c.spot);
      commands[c.actor].hasFace = true;
      commands[c.actor].lookOnly = true;
      commands[c.actor].face = c.human ? towardStands(s.body.pos) : c.spot;
    } else if (c.human && c.arrived < 0.0f) {
      // the player's: he runs him where he wants (no kicking, no tackling);
      // the button starts the celebration there, or it starts by itself
      PlayerCommand cmd;
      cmd.move = humanCmd_.move;
      cmd.sprint = humanCmd_.sprint;
      commands[c.actor] = cmd;
      if (humanCmd_.celebrate || c.time >= c.freeUntil) celebrateNow();
    } else if (c.arrived < 0.0f) {
      if (L < 1.2f || (c.style == CelebrationStyle::KneeSlide && L < 5.0f && speed > 4.0f) || c.time > c.react + 4.5f)
        beginCelebration();
      else goTo(commands[c.actor], s, c.spot, kRun, true, crowd);
    }
    if (c.arrived >= 0.0f) {
      if (c.human && c.style == CelebrationStyle::ArmsOpen && c.time < c.arrived + 2.6f) {
        // the aeroplane: on he runs, arms out, before the arms go up
        Vector2 on = ahead(4.0f);
        goTo(commands[c.actor], s, on, kRun, false, on);
      } else {
        goTo(commands[c.actor], s, s.body.pos, kWalk, false, crowd);
      }
    }
  }
  // teammates go after him as it sinks in (a few metres off while he runs
  // where the player takes him), then gather round him as he celebrates
  const bool following = c.human && c.arrived < 0.0f;
  float ringR = following ? 3.8f : (c.style == CelebrationStyle::Group ? 0.95f : 1.35f);
  Vector2 centre = c.arrived >= 0.0f || following ? s.body.pos : c.spot;
  Vector2 fromPitch = following ? Vector2{-s.body.pos.x, -s.body.pos.y} : Vector2{-c.spot.x, -c.spot.y};  // the ring opens towards the pitch
  float base = angleOf(fromPitch);
  for (int k = 0; k < c.mateCount; ++k) {
    int j = c.mates[k];
    if (j < 0 || !players[j].active) continue;
    float a = base + (static_cast<float>(k) - 0.5f * static_cast<float>(c.mateCount - 1)) * (following ? 0.55f : 0.75f);
    Vector2 at{centre.x + std::cos(a) * ringR, centre.y + std::sin(a) * ringR};
    c.ring[k] = celebrationBounds(at);
    goTo(commands[j], players[j], c.ring[k], kRun, c.time > c.react, s.body.pos);
  }
  hugCommands();
  // the others of the team jog back towards halfway, the losers walk
  for (int t = 0; t < 2; ++t) {
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = first(t) + k;
      if (!players[j].active || j == c.actor || j == c.keeper) continue;
      bool mate = false;
      for (int q = 0; q < c.mateCount; ++q) mate = mate || c.mates[q] == j;
      if (mate) continue;
      const MatchPlayer& p = players[j];
      Vector2 home = slotSpot(t, p.slot);
      float dir = static_cast<float>(attackDir(t));
      Vector2 target{dir * (-kHalfLength + home.y * kHalfLength * 0.9f), dir * (home.x - 0.5f) * 2.0f * kHalfWidth * 0.8f};
      if (p.keeper) target = Vector2{dir * (-kHalfLength + 3.0f), 0.0f};
      Vector2 look = t == conceding ? ballGround() : s.body.pos;
      goTo(commands[j], p, target, t == scoring ? kJog * 0.7f : kWalk, false, look);
    }
  }
  // the keeper who conceded: his reaction, then the ball back to halfway
  if (c.keeper >= 0 && players[c.keeper].active) {
    MatchPlayer& k = players[c.keeper];
    Vector2 centreSpot{0.0f, 0.0f};
    Vector2 bp = ballGround();
    if (c.time < keeperReactionEnd(c)) {
      Vector2 look = c.keeperReaction == KeeperReaction::Complain && c.complainTo >= 0 ? players[c.complainTo].body.pos : bp;
      goTo(commands[c.keeper], k, k.body.pos, kWalk, false, look);
    } else if (!k.body.holdingBall && c.ballOut < 0.0f) {
      // into the goal for the ball (the net does not stop him walking in),
      // stopping with it in front of his feet
      const Vector2 to{bp.x - k.body.pos.x, bp.y - k.body.pos.y};
      const float l = len(to), off = hold::kPickAhead * hold::bodyScale(k.body.height);
      const Vector2 stand = l > 0.05f ? Vector2{bp.x - to.x / l * off, bp.y - to.y / l * off} : k.body.pos;
      goTo(commands[c.keeper], k, stand, std::min(kJog, k.lastSteps(dist(k.body.pos, stand)) / std::max(1.0f, MatchPlayer::kJog * k.maxSpeed())), false, bp, 0.01f);
    } else if (k.body.holdingBall) {
      // out of the goal with it, towards halfway
      Vector2 out{static_cast<float>(c.end) * (kHalfLength - 4.0f), clampf(k.body.pos.y, -6.0f, 6.0f)};
      goTo(commands[c.keeper], k, out, kJog * 0.75f, false, centreSpot);
    } else {
      goTo(commands[c.keeper], k, Vector2{static_cast<float>(c.end) * (kHalfLength - 3.0f), 0.0f}, kWalk, false, centreSpot);
    }
  }
}

void Match::updateCeremony() {
  // a missed chance watched; ceremonies run their course
  watchShot();
  Ceremony& c = ceremony_;
  if (c.kind == CeremonyKind::None) return;
  c.prev = c.time;
  c.time += kDt;
  if (c.kind == CeremonyKind::Card) {
    if (phase_ != Phase::Restart && phase_ != Phase::Kickoff) {
      skipCeremony();
      return;
    }
    Official& ref = officials[0];
    MatchPlayer& p = players[c.actor];
    if (updateClash()) return;  // (the two of them taken apart first)
    if (c.cardAt < 0.0f) {
      // the referee's spot goes with the player (a couple of metres from him,
      // on the referee's side)
      Vector2 toRef{ref.body.pos.x - p.body.pos.x, ref.body.pos.y - p.body.pos.y};
      float L = len(toRef);
      Vector2 dir = L > 0.1f ? Vector2{toRef.x / L, toRef.y / L} : Vector2{0.0f, -1.0f};
      c.refSpot = clampToRect(Vector2{p.body.pos.x + dir.x * 2.1f, p.body.pos.y + dir.y * 2.1f}, kHalfLength + 1.0f, kHalfWidth + 1.0f);
    }
    // there: next to him (a couple of metres off, face to face: official
    // Etapa 3, bug 4 of item 9), or as close as the others let him come
    // (stopped)
    const float gap = dist(ref.body.pos, p.body.pos);
    bool there = dist(ref.body.pos, c.refSpot) < 0.6f || gap < 2.4f || (gap < 3.2f && len(ref.body.vel) < 0.4f);
    if (c.clash.rival >= 0) {
      const float to = angleOf(Vector2{p.body.pos.x - ref.body.pos.x, p.body.pos.y - ref.body.pos.y});
      there = there && c.time > c.walkFrom + kSquaresUp && std::fabs(wrapAngle(to - ref.body.facing)) < 0.35f;
    }
    if (c.cardAt < 0.0f && (there || c.time > c.walkFrom + kCardWalkMax)) {
      giveHeldCard();
      // the card, held up facing him (a second yellow: the yellow, then the
      // red); he has turned to him on the way (officialsUpdate), and keeps
      // turning to him if he is not square yet: no snap
      c.cardAt = c.time;
      ref.body.act = Act::Card;
      ref.body.actTime = 0.0f;
      ref.body.actDur = c.cardKind == 3 ? 1.15f : 1.7f;
      ref.body.actParam = c.cardKind == 2 ? 2.0f : 1.0f;
      float react = c.cardKind == 3 ? 1.55f : 0.35f;
      // (a yellow: the card held up, his reaction, the walk back to his place)
      float rest = c.cardKind == 1 ? 3.4f : 2.4f;
      c.length = c.cardAt + react + rest + (c.cardKind == 1 ? 0.3f : 0.1f);
    }
    if (c.cardAt < 0.0f) return;
    float t = c.time - c.cardAt, t0 = c.prev - c.cardAt;
    if (c.cardKind == 3 && crossed(t0, t, 1.2f)) {
      ref.body.act = Act::Card;
      ref.body.actTime = 0.0f;
      ref.body.actDur = 1.6f;
      ref.body.actParam = 2.0f;
    }
    float react = c.cardKind == 3 ? 1.55f : 0.35f;
    if (crossed(t0, t, react)) {
      Vector2 toRef{ref.body.pos.x - p.body.pos.x, ref.body.pos.y - p.body.pos.y};
      Gesture g = Gesture::HeadDown;
      switch (c.card) {
        case CardScene::YellowAccept: g = Gesture::HeadDown; break;
        case CardScene::YellowProtest: g = Gesture::Protest; break;
        case CardScene::YellowHandsOnHips: g = Gesture::HandsOnHips; break;
        case CardScene::YellowDisbelief: g = Gesture::HandsOnHead; break;
        case CardScene::RedDisbelief: g = Gesture::HandsOnHead; break;
        case CardScene::RedProtest: g = Gesture::Protest; break;
        case CardScene::SecondYellowHeadDown: g = Gesture::HeadDown; break;
        case CardScene::SecondYellowArgue: g = Gesture::Protest; break;
        default: break;
      }
      gesture(c.actor, g, c.cardKind == 1 ? 2.5f : 2.2f, toRef);
      if (c.confrontation && c.other >= 0 && players[c.other].active) gesture(c.other, Gesture::Calm, 2.2f, toRef);
    }
    // sent off: he walks off once he has reacted
    if (p.leaving && p.leaveWait > 0.0f && t >= react + 2.2f) p.leaveWait = 0.0f;
    if (c.time >= c.length) {
      if (ref.body.act == Act::Card) ref.body.act = Act::None;
      ceremony_ = Ceremony{};
    }
    return;
  }
  if (c.kind == CeremonyKind::Protest) {
    if (phase_ != Phase::Restart || restart.kind != RestartKind::Penalty) {
      skipCeremony();
      return;
    }
    Official& ref = officials[0];
    const Vector2 rp = ref.body.pos;
    const Vector2 outOfArea{-static_cast<float>(attackDir(restart.team)), 0.0f};
    // each one's gestures, one after another from his own moment (the
    // first once he is nearly there: the arms go on as he slows down; or
    // once he has been on his way long enough)
    for (int k = 0; k < c.crowdCount; ++k) {
      const int i = c.crowd[k];
      if (i < 0 || !players[i].active) continue;
      int n = 0;
      const ProtestBeat* script = protestScript(k, &n);
      if (c.step[k] >= n || c.time < c.due[k] || !canStartAction(players[i])) continue;
      const Body& b = players[i].body;
      if (c.step[k] == 0) {
        Vector2 place{c.refSpot.x + c.around[k].x, c.refSpot.y + c.around[k].y};
        if (dist(b.pos, place) > 4.5f && c.time < c.due[k] + 1.6f) continue;
      }
      const ProtestBeat& beat = script[c.step[k]];
      const Gesture gs = static_cast<Gesture>(beat.gesture);
      Vector2 dir{rp.x - b.pos.x, rp.y - b.pos.y};
      if (gs == Gesture::Point) dir = outOfArea;  // it was outside the area
      const float L = beat.length * c.scale[k];
      gesture(i, gs, L, dir);
      c.due[k] = c.time + L + c.gap[k];
      c.step[k]++;
    }
    // the cooler head: easy, easy (hands out at the leader)
    if (c.calmer >= 0 && crossed(c.prev, c.time, c.heated ? 2.7f : 2.3f) && canStartAction(players[c.calmer])) {
      Vector2 a = c.crowd[0] >= 0 ? players[c.crowd[0]].body.pos : rp;
      gesture(c.calmer, Gesture::Calm, 2.0f, Vector2{a.x - players[c.calmer].body.pos.x, a.y - players[c.calmer].body.pos.y});
    }
    if (c.cheer >= 0 && crossed(c.prev, c.time, 0.45f) && canStartAction(players[c.cheer])) gesture(c.cheer, Gesture::Applaud, 1.4f);
    if (c.keeperProtests && crossed(c.prev, c.time, 0.7f)) {
      int gk = keeperOf(c.team);
      if (gk >= 0 && canStartAction(players[gk]))
        gesture(gk, Gesture::Protest, 1.8f, Vector2{rp.x - players[gk].body.pos.x, rp.y - players[gk].body.pos.y});
    }
    // the referee: his arm to the spot (from the award), then waving them
    // away; in a heated moment, hands down: calm down
    auto refGesture = [&](Gesture gs, float dur) {
      if (ref.body.act != Act::None && ref.body.act != Act::Signal && ref.body.act != Act::Whistle) return;
      Vector2 a = c.crowd[0] >= 0 ? players[c.crowd[0]].body.pos : restart.spot;
      ref.body.act = Act::React;
      ref.body.actParam = gestureParam(gs);
      ref.body.actTime = 0.0f;
      ref.body.actDur = dur;
      ref.body.actDir = norm(Vector2{a.x - rp.x, a.y - rp.y});
    };
    if (crossed(c.prev, c.time, 1.55f)) refGesture(Gesture::WaveOff, 1.5f);
    if (c.heated && crossed(c.prev, c.time, c.refLeaves - 1.2f)) refGesture(Gesture::Calm, 1.1f);
    if (c.time >= c.length) {
      if (ref.body.act == Act::React) ref.body.act = Act::None;
      ceremony_ = Ceremony{};
    }
    return;
  }
  if (c.kind == CeremonyKind::Miss) {
    MatchPlayer& p = players[c.actor];
    if (crossed(c.prev, c.time, 0.3f) && p.active) {
      Gesture g = Gesture::HandsOnHead;
      switch (c.miss) {
        case MissReaction::HandsOnHead: g = Gesture::HandsOnHead; break;
        case MissReaction::Crouch: g = Gesture::Crouch; break;
        case MissReaction::LookUp: g = Gesture::LookUp; break;
        case MissReaction::Disbelief: g = Gesture::Protest; break;
        case MissReaction::Kneel: g = Gesture::Despair; break;
        default: break;
      }
      bool playing = phase_ == Phase::Play && c.actor == controlled_;
      if (!playing) gesture(c.actor, g, c.decisive ? kDespairLength : 2.2f);
      // a teammate or two feel it too
      int shown = 0;
      for (int k = 0; k < kPlayersPerTeam && shown < 2; ++k) {
        int j = first(c.team) + k;
        if (j == c.actor || j == controlled_ || !players[j].active || players[j].keeper) continue;
        if (dist(players[j].body.pos, p.body.pos) > 22.0f || canStartAction(players[j]) == false) continue;
        gesture(j, Gesture::HandsOnHead, 1.8f);
        ++shown;
      }
    }
    if (c.time >= c.length) ceremony_ = Ceremony{};
    return;
  }
  // ---- goal ----
  if (phase_ != Phase::GoalPause) {
    ceremony_ = Ceremony{};
    return;
  }
  MatchPlayer& s = players[c.actor];
  // within the stadium wherever he is taken (inside the boards, out of the goals)
  if (s.active) {
    Vector2 in = celebrationBounds(s.body.pos);
    if (in.x != s.body.pos.x) s.body.vel.x = 0.0f;
    if (in.y != s.body.pos.y) s.body.vel.y = 0.0f;
    s.body.pos = in;
  }
  // the scorer's celebration, once there (arms open while he runs to his spot)
  if (!c.human && c.style == CelebrationStyle::ArmsOpen && crossed(c.prev, c.time, c.react + 0.35f))
    gesture(c.actor, Gesture::ArmsOpen, 3.2f);
  if (c.arrived >= 0.0f && !c.celebrated) {
    c.celebrated = true;
    // facing the stands he celebrates to (a point, a kiss of the crest, a hand to the ear)
    const Vector2 stands = towardStands(s.body.pos);
    const Vector2 toStands{stands.x - s.body.pos.x, stands.y - s.body.pos.y};
    switch (c.style) {
      case CelebrationStyle::KneeSlide: gesture(c.actor, Gesture::KneeSlide, 2.6f, s.body.vel); break;
      case CelebrationStyle::Point: {
        Vector2 at = c.assist >= 0 ? Vector2{players[c.assist].body.pos.x - s.body.pos.x, players[c.assist].body.pos.y - s.body.pos.y}
                                   : Vector2{0.0f, s.body.pos.y >= 0.0f ? 1.0f : -1.0f};
        gesture(c.actor, Gesture::Point, 2.4f, at);
        break;
      }
      case CelebrationStyle::Jump: gesture(c.actor, Gesture::Jump, 1.1f); break;
      case CelebrationStyle::ArmsOpen:
        // the player's aeroplane runs on first (ceremonyCommands); the computer's ran to the spot
        gesture(c.actor, c.human ? Gesture::ArmsOpen : Gesture::ArmsUp, c.human ? 2.6f : 2.2f);
        break;
      case CelebrationStyle::Group: gesture(c.actor, Gesture::ArmsOpen, 1.6f); break;  // (for the first of them: updateHug)
      case CelebrationStyle::ArmsUp: gesture(c.actor, Gesture::ArmsUp, 2.6f); break;
      case CelebrationStyle::BadgeKiss: gesture(c.actor, Gesture::BadgeKiss, 2.8f, toStands); break;
      case CelebrationStyle::CupEar: gesture(c.actor, Gesture::CupEar, 2.5f, toStands); break;
      case CelebrationStyle::Shush: gesture(c.actor, Gesture::Shush, 2.5f, toStands); break;
      case CelebrationStyle::SkyPoint: gesture(c.actor, Gesture::SkyPoint, 2.4f); break;
      default: break;
    }
  }
  // a jump, then arms up; the player's aeroplane, then arms up
  if (c.style == CelebrationStyle::Jump && c.celebrated && !c.followed && s.body.act == Act::None) {
    c.followed = true;
    gesture(c.actor, Gesture::ArmsUp, 1.8f);
  }
  if (c.human && c.style == CelebrationStyle::ArmsOpen && c.celebrated && !c.followed && s.body.act == Act::None) {
    c.followed = true;
    gesture(c.actor, Gesture::ArmsUp, 2.0f);
  }
  updateHug();
  // teammates who reach him join in (once his celebration started): arms up,
  // clapping, jumping
  for (int k = 0; k < c.mateCount; ++k) {
    int j = c.mates[k];
    if (j < 0 || j == c.hugger || !players[j].active || players[j].body.act != Act::None || c.arrived < 0.0f) continue;
    if (dist(players[j].body.pos, s.body.pos) < 2.2f && c.time < c.length - 1.5f)
      gesture(j, k % 3 == 0 ? Gesture::ArmsUp : k % 3 == 1 ? Gesture::Jump : Gesture::Applaud, k % 3 == 1 ? 1.1f : 2.4f,
              Vector2{s.body.pos.x - players[j].body.pos.x, s.body.pos.y - players[j].body.pos.y});
  }
  // the losers: hands on hips, on heads
  if (crossed(c.prev, c.time, 0.4f)) {
    int shown = 0;
    for (int k = 0; k < kPlayersPerTeam && shown < 3; ++k) {
      int j = first(other(c.team)) + k;
      if (j == c.keeper || !players[j].active || players[j].body.act != Act::None) continue;
      if (dist(players[j].body.pos, ballGround()) > 25.0f) continue;
      gesture(j, shown % 2 == 0 ? Gesture::HandsOnHips : Gesture::HandsOnHead, 2.6f);
      ++shown;
    }
  }
  // the goalkeeper
  if (c.keeper >= 0 && players[c.keeper].active) {
    MatchPlayer& k = players[c.keeper];
    Body& kb = k.body;
    if (crossed(c.prev, c.time, 0.6f) && kb.act != Act::GkDive) {
      Vector2 look{0.0f, 0.0f};
      switch (c.keeperReaction) {
        case KeeperReaction::LieDown:
          kb.act = Act::Fall;
          kb.actTime = 0.0f;
          kb.actDur = 2.2f;
          break;
        case KeeperReaction::Sit: gesture(c.keeper, Gesture::Sit, 2.4f); break;
        case KeeperReaction::Complain:
          if (c.complainTo >= 0) look = Vector2{players[c.complainTo].body.pos.x - kb.pos.x, players[c.complainTo].body.pos.y - kb.pos.y};
          gesture(c.keeper, Gesture::Protest, 2.2f, look);
          break;
        case KeeperReaction::LookAtBall: gesture(c.keeper, Gesture::HandsOnHips, 2.4f); break;
        default: break;
      }
    }
    // a dive that ended on the grass: he sits up from it
    if (c.keeperReaction == KeeperReaction::Sit && kb.act == Act::None && c.time > 0.6f && c.time < 1.8f) gesture(c.keeper, Gesture::Sit, 2.0f);
    // the ball: picked up in the goal, then thrown (or, in a rout, kicked away) towards halfway
    if (c.time > keeperReactionEnd(c) && !kb.holdingBall && c.ballOut < 0.0f && canStartAction(k)) {
      const float scale = hold::bodyScale(kb.height);
      c.keeperByBall = dist(kb.pos, ballGround()) < 1.2f ? c.keeperByBall + kDt : 0.0f;
      if (hold::overBall(kb, ball.pos, scale, c.keeperByBall)) {
        // bent down over it, both hands take it where it lies
        hold::pickUp(kb, ball.pos, scale);
        ball.vel = ball.spin = Vector3{0.0f, 0.0f, 0.0f};
        owner = c.keeper;
        ball.inGoal = 0;  // out of the net in his hands
        kb.act = Act::GkHold;
        kb.actTime = 0.0f;
        kb.actDur = 0.0f;
      }
    }
    // out of the goal with it (or the kick-off is near): away it goes
    bool outOfGoal = std::fabs(kb.pos.x) < kHalfLength - 2.5f;
    bool gathered = kb.holdTime >= hold::gatherTime(kb, true);
    if (kb.holdingBall && gathered && c.ballOut < 0.0f && (outOfGoal || c.time > c.length - 1.6f) &&
        kb.act != Act::GkThrow && kb.act != Act::GkVolley) {
      // the same throw and kick from the hands as in play (BallHold.cpp
      // carries the ball through them); not a pass: nothing is counted
      const Vector2 f{-kb.pos.x, -kb.pos.y};
      kb.actDir = len(f) > 0.1f ? norm(f) : fromAngle(kb.facing);
      kb.actHit = -1.0f;
      kb.actKick = c.rout ? KickType::Clear : KickType::ThrowLong;
      kb.actParam = 0.8f;
      k.kickPending = false;
      startFromHands(c.keeper, c.rout ? Act::GkVolley : Act::GkThrow);
    }
    if (kb.holdingBall && (kb.act == Act::GkThrow || kb.act == Act::GkVolley) && kb.actTime >= kb.actDur) {
      // let go at the end of the swing, towards the centre circle: thrown
      // overarm to land near halfway, or (a rout) kicked long and high
      Vector2 f = norm(Vector2{-kb.pos.x, -kb.pos.y});
      float speed = c.rout ? 24.0f : 18.0f, up = c.rout ? 0.62f : 0.5f;
      ball.pos = hold::carried(kb, true, ball.pos);
      ball.vel = Vector3{f.x * speed * std::cos(up), speed * std::sin(up), f.y * speed * std::cos(up)};
      ball.spin = Vector3{0.0f, 0.0f, 0.0f};
      kb.holdingBall = false;
      kb.actHit = kb.actTime;  // the follow-through, then the act ends (updateActions)
      owner = -1;
      c.ballOut = c.time;
      if (c.rout) emit(EventType::Kick, other(c.team), c.keeper, speed, -1, static_cast<int>(KickType::Clear));
    }
  }
}

}  // namespace rsf::match
