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

constexpr float kWalk = 0.3f, kJog = 0.7f, kRun = 1.0f;
constexpr float kCardWalkMax = 4.0f;  // the referee shows the card by then wherever he is
// the decisive miss: down on the knees, face down on the grass, back on the knees (Gesture::Despair)
constexpr float kDespairLength = 5.4f;

// Command towards a point at a pace (0..1, `sprint` for full speed), easing
// off over the last metres; facing `face` once there.
void goTo(PlayerCommand& c, const MatchPlayer& p, Vector2 target, float pace, bool sprint, Vector2 face) {
  c = PlayerCommand{};
  Vector2 d{target.x - p.body.pos.x, target.y - p.body.pos.y};
  float L = len(d);
  if (L > 0.25f) {
    float m = std::min(pace, std::max(0.15f, L * 0.45f));
    c.move = Vector2{d.x / L * m, d.y / L * m};
    c.sprint = sprint && L > 4.0f;
  }
  c.hasFace = true;
  c.face = L > 1.2f ? target : face;
  c.lookOnly = L > 1.2f;
}

// The keeper's reaction to the goal lasts until then (seconds into the
// ceremony); then he fetches the ball. Lying on the grass he gets up first.
float keeperReactionEnd(const Ceremony& c) { return c.keeperReaction == KeeperReaction::LieDown ? 3.5f : 2.7f; }

// Free to start a gesture (as Match.cpp's canStartAction asks of an action).
bool canStartAction(const MatchPlayer& p) {
  return p.active && p.recover <= 0.0f &&
         (p.body.act == Act::None || p.body.act == Act::GkHold || p.body.act == Act::GkCatch);
}

// True on the one step at which a clock going from `prev` to `now` reaches
// `at`: a moment of the ceremony happens once.
bool crossed(float prev, float now, float at) { return prev < at && now >= at; }

}  // namespace

// ---------------------------------------------------------------------------
// Common
// ---------------------------------------------------------------------------

void Match::gesture(int i, Gesture g, float dur, Vector2 dir) {
  Body& b = players[i].body;
  if (b.holdingBall) return;
  b.act = g == Gesture::KneeSlide || g == Gesture::Point || g == Gesture::Jump || g == Gesture::ArmsOpen ||
                  g == Gesture::Hug || g == Gesture::ArmsUp || g == Gesture::Applaud
              ? Act::Celebrate
              : Act::React;
  b.actParam = gestureParam(g);
  b.actTime = 0.0f;
  b.actDur = dur;
  b.actDir = len(dir) > 0.01f ? norm(dir) : Vector2{1.0f, 0.0f};
  players[i].kickPending = false;
}

bool Match::ceremonyHolds() const {
  if (ceremony_.kind == CeremonyKind::Card) return true;
  if (ceremony_.kind == CeremonyKind::Miss) return ceremony_.decisive;
  return false;
}

float Match::goalPauseLength() const {
  if (ceremony_.kind == CeremonyKind::Goal) return ceremony_.length;
  return 3.2f;
}

bool Match::skipCeremony() {
  if (ceremony_.kind == CeremonyKind::None) return false;
  auto calm = [&](int i) {
    if (i < 0) return;
    Body& b = players[i].body;
    if (b.act == Act::Celebrate || b.act == Act::React || b.act == Act::Fall || b.act == Act::GetUp) {
      b.act = Act::None;
      b.actTime = 0.0f;
    }
    players[i].recover = 0.0f;
  };
  // everybody's gestures stop: nobody is left frozen in one
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    Act a = players[i].body.act;
    if (a == Act::Celebrate || a == Act::React) calm(i);
  }
  Official& ref = officials[0];
  if (ref.body.act == Act::Card) ref.body.act = Act::None;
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
  // the celebration from the moment of the match: a late equaliser or
  // winner is the knee slide; a goal set up by a teammate is celebrated
  // pointing at him; a comfortable lead with arms open; a defender's goal
  // (from a set piece, usually) with the whole group; otherwise his own
  // celebration (each player has his: jump, arms up, knee slide)
  const float minute = (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
  const int diff = teams[scoring].score - teams[other(scoring)].score;  // the goal already counted
  const bool defender = s.role == Pos::CB || s.role == Pos::LB || s.role == Pos::RB || s.role == Pos::LWB || s.role == Pos::RWB;
  uint32_t h = 2166136261u;
  for (char ch : s.info.id) h = (h ^ static_cast<uint8_t>(ch)) * 16777619u;
  static constexpr CelebrationStyle kOwn[3] = {CelebrationStyle::ArmsUp, CelebrationStyle::Jump, CelebrationStyle::KneeSlide};
  if (minute >= 80.0f && (diff == 0 || diff == 1)) c.style = CelebrationStyle::KneeSlide;
  else if (c.assist >= 0 && dist(players[c.assist].body.pos, s.body.pos) < 30.0f) c.style = CelebrationStyle::Point;
  else if (diff >= 3) c.style = CelebrationStyle::ArmsOpen;
  else if (defender) c.style = CelebrationStyle::Group;
  else c.style = kOwn[h % 3];
  // up to five teammates join him (the one who set it up first), in the
  // order they come round him so that nobody runs across another
  std::vector<int> cand;
  if (c.assist >= 0) cand.push_back(c.assist);
  std::vector<std::pair<float, int>> near;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = first(scoring) + k;
    if (j == who || j == c.assist || !players[j].active || players[j].keeper) continue;
    near.emplace_back(dist(players[j].body.pos, c.spot), j);
  }
  std::sort(near.begin(), near.end());
  for (const auto& [d, j] : near)
    if (cand.size() < 5 && d < 45.0f) cand.push_back(j);
  std::sort(cand.begin(), cand.end(), [&](int a, int b) {
    Vector2 da{players[a].body.pos.x - c.spot.x, players[a].body.pos.y - c.spot.y};
    Vector2 db{players[b].body.pos.x - c.spot.x, players[b].body.pos.y - c.spot.y};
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
  c.length = c.style == CelebrationStyle::KneeSlide ? 8.6f : 8.0f;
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
      // the teammate comes between him and the referee
      Vector2 a = p.body.pos;
      Vector2 toRef{ref.x - a.x, ref.y - a.y};
      float L = std::max(0.1f, len(toRef));
      Vector2 at{a.x + toRef.x / L * 0.75f - toRef.y / L * 0.45f, a.y + toRef.y / L * 0.75f + toRef.x / L * 0.45f};
      goTo(commands[c.other], players[c.other], at, kRun, true, a);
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
  // the scorer runs to his spot (a knee slide starts a few metres before it)
  {
    Vector2 d{c.spot.x - s.body.pos.x, c.spot.y - s.body.pos.y};
    float L = len(d);
    Vector2 crowd{c.spot.x + (c.spot.x - 0.0f) * 0.1f, c.spot.y + (c.spot.y >= 0.0f ? 8.0f : -8.0f)};
    if (c.arrived < 0.0f && (L < 1.2f || (c.style == CelebrationStyle::KneeSlide && L < 5.0f && len(s.body.vel) > 4.0f) || c.time > 4.5f))
      c.arrived = c.time;
    if (c.arrived < 0.0f) goTo(commands[c.actor], s, c.spot, kRun, true, crowd);
    else goTo(commands[c.actor], s, s.body.pos, kWalk, false, crowd);
  }
  // teammates gather round him
  float ringR = c.style == CelebrationStyle::Group ? 0.95f : 1.35f;
  Vector2 centre = c.arrived >= 0.0f ? s.body.pos : c.spot;
  Vector2 fromPitch{-c.spot.x, -c.spot.y};  // the ring opens towards the pitch
  float base = angleOf(fromPitch);
  for (int k = 0; k < c.mateCount; ++k) {
    int j = c.mates[k];
    if (j < 0 || !players[j].active) continue;
    float a = base + (static_cast<float>(k) - 0.5f * static_cast<float>(c.mateCount - 1)) * 0.75f;
    Vector2 at{centre.x + std::cos(a) * ringR, centre.y + std::sin(a) * ringR};
    goTo(commands[j], players[j], at, kRun, c.time > 0.6f, s.body.pos);
  }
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
      // into the goal for the ball (the net does not stop him walking in)
      goTo(commands[c.keeper], k, bp, kJog, false, bp);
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
    if (c.cardAt < 0.0f) {
      // the referee's spot goes with the player (a couple of metres from him,
      // on the referee's side)
      Vector2 toRef{ref.body.pos.x - p.body.pos.x, ref.body.pos.y - p.body.pos.y};
      float L = len(toRef);
      Vector2 dir = L > 0.1f ? Vector2{toRef.x / L, toRef.y / L} : Vector2{0.0f, -1.0f};
      c.refSpot = clampToRect(Vector2{p.body.pos.x + dir.x * 2.1f, p.body.pos.y + dir.y * 2.1f}, kHalfLength + 1.0f, kHalfWidth + 1.0f);
    }
    // there: next to him, or as close as the others let him come (stopped)
    const float gap = dist(ref.body.pos, p.body.pos);
    const bool there = dist(ref.body.pos, c.refSpot) < 0.8f || gap < 2.6f || (gap < 4.2f && len(ref.body.vel) < 0.4f);
    if (c.cardAt < 0.0f && (there || c.time > kCardWalkMax)) {
      // the card, held up facing him (a second yellow: the yellow, then the red)
      c.cardAt = c.time;
      Vector2 f{p.body.pos.x - ref.body.pos.x, p.body.pos.y - ref.body.pos.y};
      if (len(f) > 0.1f) ref.body.facing = angleOf(f);
      ref.body.act = Act::Card;
      ref.body.actTime = 0.0f;
      ref.body.actDur = c.cardKind == 3 ? 1.15f : 1.7f;
      ref.body.actParam = c.cardKind == 2 ? 2.0f : 1.0f;
      float react = c.cardKind == 3 ? 1.55f : 0.35f;
      float rest = c.cardKind == 1 ? 2.7f : 2.4f;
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
  // the scorer's celebration, once there (arms open while he runs)
  if (c.style == CelebrationStyle::ArmsOpen && crossed(c.prev, c.time, 0.5f)) gesture(c.actor, Gesture::ArmsOpen, 3.2f);
  if (c.arrived >= 0.0f && !c.celebrated) {
    c.celebrated = true;
    switch (c.style) {
      case CelebrationStyle::KneeSlide: gesture(c.actor, Gesture::KneeSlide, 2.6f, s.body.vel); break;
      case CelebrationStyle::Point: {
        Vector2 at = c.assist >= 0 ? Vector2{players[c.assist].body.pos.x - s.body.pos.x, players[c.assist].body.pos.y - s.body.pos.y}
                                   : Vector2{0.0f, s.body.pos.y >= 0.0f ? 1.0f : -1.0f};
        gesture(c.actor, Gesture::Point, 2.4f, at);
        break;
      }
      case CelebrationStyle::Jump: gesture(c.actor, Gesture::Jump, 1.1f); break;
      case CelebrationStyle::ArmsOpen: gesture(c.actor, Gesture::ArmsUp, 2.2f); break;
      case CelebrationStyle::Group: gesture(c.actor, Gesture::Hug, 3.0f); break;
      case CelebrationStyle::ArmsUp: gesture(c.actor, Gesture::ArmsUp, 2.6f); break;
      default: break;
    }
  }
  // a jump, then arms up
  if (c.style == CelebrationStyle::Jump && c.celebrated && !c.followed && s.body.act == Act::None) {
    c.followed = true;
    gesture(c.actor, Gesture::ArmsUp, 1.8f);
  }
  // teammates who reach him join in
  for (int k = 0; k < c.mateCount; ++k) {
    int j = c.mates[k];
    if (j < 0 || !players[j].active || players[j].body.act != Act::None) continue;
    if (dist(players[j].body.pos, s.body.pos) < 2.2f && c.time < c.length - 1.5f)
      gesture(j, (c.style == CelebrationStyle::Group || k % 2 == 0) ? Gesture::Hug : Gesture::ArmsUp, 2.4f,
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
      Vector2 bp = ballGround();
      if (dist(kb.pos, bp) < 0.9f && ball.pos.y < 0.6f) {
        // the hands take the ball where it lies and bring it to the chest
        // (the same gather as a catch: the ball never jumps into them)
        kb.holdingBall = true;
        kb.holdTime = 0.0f;
        kb.holdFrom = hold::toLocal(kb, ball.pos, hold::bodyScale(kb.height));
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
      kb.act = c.rout ? Act::GkVolley : Act::GkThrow;
      kb.actTime = 0.0f;
      kb.actDur = c.rout ? 0.55f : 0.45f;
      kb.actHit = -1.0f;
      kb.actKick = c.rout ? KickType::Clear : KickType::ThrowLong;
      k.kickPending = false;
      Vector2 f{-kb.pos.x, -kb.pos.y};
      if (len(f) > 0.1f) {
        kb.facing = angleOf(f);
        kb.actDir = norm(f);
      }
    }
    if (kb.holdingBall && (kb.act == Act::GkThrow || kb.act == Act::GkVolley) && kb.actTime >= kb.actDur) {
      // let go at the end of the swing, towards the centre circle: thrown
      // overarm to land near halfway, or (a rout) kicked long and high
      Vector2 f = norm(Vector2{-kb.pos.x, -kb.pos.y});
      float speed = c.rout ? 24.0f : 18.0f, up = c.rout ? 0.62f : 0.5f;
      ball.pos = hold::ballPoint(kb, true);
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
