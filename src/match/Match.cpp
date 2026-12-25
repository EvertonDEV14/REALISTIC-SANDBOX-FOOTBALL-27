#include "match/Match.hpp"

#include <algorithm>

#include "match/BallHold.hpp"
#include "match/Traffic.hpp"

namespace rsf::match {

const char* clockModeName(ClockMode m) {
  switch (m) {
    case ClockMode::Stopped: return "stopped";
    case ClockMode::Gameplay: return "gameplay";
    case ClockMode::Cutscene: return "cutscene";
    case ClockMode::Replay: return "replay";
  }
  return "?";
}

const char* phaseName(Phase p) {
  switch (p) {
    case Phase::Kickoff: return "kickoff";
    case Phase::Play: return "play";
    case Phase::Restart: return "restart";
    case Phase::GoalPause: return "goal";
    case Phase::HalfTime: return "half-time";
    case Phase::FullTime: return "full-time";
  }
  return "?";
}

namespace {

// Seconds of wind-up before the foot meets the ball.
float windup(KickType t, float power) {
  switch (t) {
    case KickType::Pass:
    case KickType::Through: return 0.13f + 0.05f * power;
    case KickType::Lofted:
    case KickType::Cross:
    case KickType::Clear:
    case KickType::GoalKick: return 0.20f + 0.06f * power;
    case KickType::Header: return 0.16f;
    case KickType::Penalty: return 0.32f;
    default: return 0.17f + 0.10f * power;  // shots
  }
}

bool locksMovement(Act a) {
  return a == Act::Slide || a == Act::Fall || a == Act::GetUp || a == Act::GkDive || a == Act::ThrowIn ||
         a == Act::GkThrow || a == Act::GkVolley;
}
// a gesture on the grass (knees, sitting) holds the body where it is
bool locksBody(const Body& b) {
  return locksMovement(b.act) || ((b.act == Act::Celebrate || b.act == Act::React) && groundGesture(gestureOf(b.actParam)));
}

// Highest a ball can be brought under control (on the chest).
float controlHeight(const MatchPlayer& p) { return std::max(1.6f, 0.95f * p.body.height); }

bool canStartAction(const MatchPlayer& p) {
  return p.active && p.recover <= 0.0f &&
         (p.body.act == Act::None || p.body.act == Act::GkHold || p.body.act == Act::GkCatch);
}

}  // namespace

Match::Match(const MatchConfig& cfg) : cfg_(cfg), rng_(cfg.seed ? cfg.seed : 1) {
  physics.env.setNetTension(cfg_.netTension);
  if (cfg_.wetPitch) {
    physics.env.rollingDecel = 0.47f;
    physics.env.restitution = 0.52f;
    physics.env.groundFriction = 0.30f;
    physics.env.skidFriction = 0.28f;  // a wet surface: the ball skids on further
  }
  assistFrom.fill(-1);
  setupTeams();
  for (int r = 0; r < 3; ++r) {
    Official& o = officials[r];
    o.role = r;
    o.body.height = 1.80f;
    o.topSpeed = r == 0 ? 7.2f : 6.8f;
  }
  officials[0].body.pos = {-6.0f, -10.0f};
  officials[1].body.pos = {-20.0f, -kHalfWidth - 1.2f};
  officials[2].body.pos = {20.0f, kHalfWidth + 1.2f};
  for (auto& o : officials) o.target = o.body.pos;
  kickoffTeam_ = rng_.range(0, 1);
  firstHalfKickoff_ = kickoffTeam_;
  setupKickoff(kickoffTeam_, true);
}

void Match::setupTeams() {
  players.clear();
  players.resize(2 * kPlayersPerTeam);
  for (int t = 0; t < 2; ++t) {
    const TeamSheet& sheet = cfg_.teams[t];
    teams[t].formation = &formationById(sheet.formationId);
    teams[t].attackDir = t == 0 ? 1 : -1;
    bool human = cfg_.humanTeam == t;
    // CPU strength by difficulty (0 = Amador .. 4 = Lenda); the human
    // team's computer-controlled teammates play at the middle level.
    int d = human ? 2 : std::clamp(cfg_.difficulty, 0, 4);
    TeamBrain& b = teams[t].brain;
    b.reaction = 0.42f - 0.07f * static_cast<float>(d);
    b.decisionNoise = 0.30f - 0.06f * static_cast<float>(d);
    b.accuracy = 0.78f + 0.09f * static_cast<float>(d);
    b.pressing = 0.55f + 0.14f * static_cast<float>(d);
    b.riskTaking = 0.35f + 0.08f * static_cast<float>(d);
    for (int s = 0; s < kPlayersPerTeam; ++s) {
      MatchPlayer& p = players[t * kPlayersPerTeam + s];
      p.team = t;
      p.slot = s;
      if (s < static_cast<int>(sheet.starters.size())) p.info = sheet.starters[s];
      else {
        p.info = Player{};
        p.info.id = "reserve-" + std::to_string(t) + "-" + std::to_string(s);
        p.info.name = p.info.shortName = "Jogador " + std::to_string(s + 1);
        p.info.positions = {teams[t].formation->slots[s].pos};
        p.info.number = s + 1;
      }
      p.role = teams[t].formation->slots[s].pos;
      p.keeper = s == 0 || p.role == Pos::GK;
      p.sk = skillsFrom(p.info);
      p.topSpeed = 6.7f + 2.5f * p.sk.pace;
      if (p.keeper) p.topSpeed = std::min(p.topSpeed, 7.4f);
      setPhysique(p.body, p.info, p.sk);
      p.setFresh(sheet.freshness(p.info.id));
    }
    teams[t].bench = sheet.bench;
    teams[t].benchUsed.assign(sheet.bench.size(), false);
    initTactics(t);
    if (sheet.shape.size() == 11) {
      // the shape dragged before the match (item 3.2): kept inside the area
      // outfield slots may use; the goalkeeper's slot stays the formation's
      TeamState& ts = teams[t];
      for (size_t s = 1; s < 11; ++s) {
        const FormationSlot& fs = sheet.shape[s];
        Vector2 spot = clampSpot(Vector2{fs.x, fs.y});
        Vector2 was = ts.shape[s];
        ts.shape[s] = spot;
        ts.slotPos[s] = fs.pos == Pos::GK ? posForSpot(spot) : fs.pos;
        ts.roles[s] = naturalRole(ts.slotPos[s]);
        if (std::fabs(spot.x - was.x) > 1e-4f || std::fabs(spot.y - was.y) > 1e-4f || ts.slotPos[s] != ts.formation->slots[s].pos)
          ts.shapeEdited = true;
      }
    }
    syncRoles(t);
  }
}

int Match::keeperOf(int team) const {
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = first(team) + k;
    if (players[i].keeper && players[i].active) return i;
  }
  return -1;
}

int Match::possessionTeam() const {
  if (owner >= 0) return teamOf(owner);
  // a dead ball belongs to the team that restarts the game (not to the team
  // that put it out): the shapes of both teams are set from it
  if ((phase_ == Phase::Restart || phase_ == Phase::Kickoff) && restart.team >= 0) return restart.team;
  return lastTeam;
}

int Match::displayMinute() const {
  int m = static_cast<int>(clock_ / 60.0);
  if (m > 45) m = 45;
  return (half_ == 1 ? 0 : 45) + m;
}

Vector2 Match::footPoint(int i) const {
  const Body& b = players[i].body;
  Vector2 f = fromAngle(b.facing);
  return Vector2{b.pos.x + f.x * 0.42f, b.pos.y + f.y * 0.42f};
}

float Match::timeToReach(int i, Vector2 point) const {
  const MatchPlayer& p = players[i];
  Vector2 d{point.x - p.body.pos.x, point.y - p.body.pos.y};
  float dist0 = len(d);
  if (dist0 < 0.3f) return 0.0f;
  float speed = p.maxSpeed() * 0.92f;
  float turn = std::fabs(wrapAngle(angleOf(d) - p.body.facing));
  float cur = len(p.body.vel);
  // time lost turning and accelerating from the current velocity
  float along = dot(p.body.vel, norm(d));
  float accelTime = std::max(0.0f, speed - along) / std::max(1.0f, p.accel()) * 0.5f;
  float t = dist0 / speed + accelTime + turn * (0.05f + 0.03f * cur / 8.0f);
  if (p.recover > 0.0f) t += p.recover;
  if (locksMovement(p.body.act)) t += std::max(0.0f, p.body.actDur - p.body.actTime) + 0.3f;
  return t;
}

int Match::pathLeavesAt() const {
  for (int k = 0; k < kPathCount; ++k) {
    const Vector3& p = ballPath[k];
    if (std::fabs(p.x) > kHalfLength + kBallRadius || std::fabs(p.z) > kHalfWidth + kBallRadius) return k;
  }
  return kPathCount;
}

Vector2 Match::interceptPoint(int i, float* time, bool* inPlay) const {
  if (owner >= 0) {
    Vector2 b = ballGround();
    if (time) *time = timeToReach(i, b);
    if (inPlay) *inPlay = true;
    return b;
  }
  // only while the ball is in play: once it is over a line there is nothing
  // to meet (a keeper does not chase a ball going over the bar into the net)
  int out = pathLeavesAt();
  for (int k = 0; k < out; ++k) {
    float t = kPathDt * static_cast<float>(k + 1);
    const Vector3& p = ballPath[k];
    if (p.y > 2.2f) continue;  // too high to play
    Vector2 g = ground(p);
    if (timeToReach(i, g) <= t) {
      if (time) *time = t;
      if (inPlay) *inPlay = true;
      return g;
    }
  }
  if (inPlay) *inPlay = false;
  // never met in play: where it goes out (or the end of the prediction)
  Vector2 last = out == 0 ? ballGround() : ground(ballPath[static_cast<size_t>(out - 1)]);
  if (out < kPathCount) {
    last.x = clampf(last.x, -kHalfLength, kHalfLength);
    last.y = clampf(last.y, -kHalfWidth, kHalfWidth);
  }
  if (time) *time = std::max(kPathDt * static_cast<float>(std::max(out, 1)), timeToReach(i, last));
  return last;
}

float Match::offsideLine(int defendingTeam) const {
  // Second-to-last defender towards the goal that `defendingTeam` defends.
  int dir = -attackDir(defendingTeam);  // sign of their own goal
  float a = -1e9f, b = -1e9f;           // two largest values of x*dir
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& p = players[first(defendingTeam) + k];
    if (!p.active) continue;
    float v = p.body.pos.x * static_cast<float>(dir);
    if (v > a) {
      b = a;
      a = v;
    } else if (v > b) {
      b = v;
    }
  }
  return b * static_cast<float>(dir);
}

void Match::emit(EventType t, int team, int player, float value, int other, int extra) {
  MatchEvent e;
  e.type = t;
  e.extra = extra;
  e.team = team;
  e.player = player;
  e.other = other;
  e.value = value;
  e.pos = ball.pos;
  events.push_back(e);
}

void Match::switchTo(int player) {
  if (cfg_.humanTeam < 0 || player < 0) return;
  if (teamOf(player) != cfg_.humanTeam || !players[player].active) return;
  controlled_ = player;
}

void Match::requestSwitch() {
  if (cfg_.humanTeam < 0) return;
  int t = cfg_.humanTeam;
  if (owner >= 0 && teamOf(owner) == t) return;  // the ball carrier stays selected
  int best = -1;
  float bestScore = 1e9f;
  Vector2 goal = ownGoal(t);
  Vector2 bp = ballGround();
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = first(t) + k;
    const MatchPlayer& p = players[i];
    if (!p.active || p.keeper || i == controlled_) continue;
    float tt;
    interceptPoint(i, &tt);
    // prefer players goal-side of the ball
    float goalSide = dist(p.body.pos, goal) < dist(bp, goal) ? -0.4f : 0.3f;
    float score = tt + goalSide;
    if (score < bestScore) {
      bestScore = score;
      best = i;
    }
  }
  if (best >= 0) controlled_ = best;
}

bool Match::humanTakesRestart() const {
  return cfg_.humanTeam >= 0 && (phase_ == Phase::Restart || phase_ == Phase::Kickoff) && restart.team == cfg_.humanTeam &&
         restart.taker == controlled_ && restart.taker >= 0;
}

void Match::setPenaltyDive(int dir, float height) {
  penaltyDiveDir_ = std::clamp(dir, -1, 1);
  penaltyDiveHeight_ = clampf(height, 0.0f, 1.0f);
  penaltyDiveSet_ = true;
  penaltyDiveAt_ = simTime_;
}

void Match::setPenaltyAim(Vector2 target, float aimHeight) {
  if (phase_ != Phase::Restart || restart.kind != RestartKind::Penalty) return;
  restart.liveAim = true;
  restart.liveTarget = target;
  restart.liveHeight = clampf(aimHeight, 0.0f, 1.0f);
}

// ---------------------------------------------------------------------------

void Match::step() {
  events.clear();
  simTime_ += kDt;
  phaseTime_ += kDt;
  restartJustTaken = false;
  if (presentationHold_) presentationHeld_ += kDt;

  if (phase_ == Phase::HalfTime || phase_ == Phase::FullTime) {
    // Players walk freely. The ball goes on as physics takes it (a ball in
    // the air when the whistle went comes down, bounces and rolls, into the
    // net or against the boards as it would) but it is out of the game:
    // nobody plays it and nothing it does counts (no goal, no out of play, no
    // shot); only its sounds and the net it hits are left.
    for (auto& c : commands) c = PlayerCommand{};
    for (int i = 0; i < static_cast<int>(players.size()); ++i) movePlayer(i, commands[i]);
    prevBallPos = ball.pos;
    stepBallPhysics();
    officialsUpdate(*this);
    return;
  }

  updateClock();
  // substitutions asked for start at a stoppage (MatchTactics.cpp)
  updateSubstitutions();

  // Ball path used by everybody this step.
  physics.predict(ball, kPathDt, kPathCount, ballPath.data());

  // ---- Commands ----
  for (auto& c : commands) c = PlayerCommand{};
  if (phase_ == Phase::GoalPause && ceremony_.kind == CeremonyKind::Goal) {
    // the goal celebrated (MatchCeremony.cpp)
    ceremonyCommands();
  } else if (phase_ == Phase::GoalPause) {
    // simple pause: everybody slows down and looks at the ball
    for (int i = 0; i < static_cast<int>(players.size()); ++i) {
      commands[i].hasFace = true;
      commands[i].lookOnly = true;
      commands[i].face = ballGround();
    }
  } else {
    teamCommands(*this, 0);
    teamCommands(*this, 1);
    if (phase_ == Phase::Restart || phase_ == Phase::Kickoff) setPieceCommands(*this);
    // round each other (not the player's own man, nor the people of a scene)
    traffic::steer(*this);
    if (controlled_ >= 0 && players[controlled_].active) {
      bool restartHuman = phase_ == Phase::Restart || phase_ == Phase::Kickoff;
      // During a restart the human moves freely (outside the restart zones,
      // see zones::steer) unless his team must stay in a set position (wall,
      // kick-off half); the taker is always his.
      bool inWall = false;
      for (int w = 0; w < restart.wallCount; ++w) inWall = inWall || restart.wall[w] == controlled_;
      // the taker walks up to the ball by himself; the player takes over once it is ready
      bool takerWalksUp = restartHuman && controlled_ == restart.taker && !restart.ready;
      if (!takerWalksUp && (!restartHuman || controlled_ == restart.taker ||
                            (!inWall && phase_ == Phase::Restart && restart.kind != RestartKind::Penalty))) {
        commands[controlled_] = humanCmd_;
      } else if (takerWalksUp && humanCmd_.kick && phase_ == Phase::Restart &&
                 (restart.stage == PrepStage::Adjust || restart.stage == PrepStage::StepBack ||
                  restart.stage == PrepStage::Signal || restart.stage == PrepStage::Set)) {
        // a kick ordered on his way back to the mark, or before the restart
        // can be taken: kept for the run-up (prepTakerCommand)
        commands[controlled_].kick = true;
        commands[controlled_].order = humanCmd_.order;
      }
    }
    // a card being shown, a chance missed: the people of it (MatchCeremony.cpp)
    ceremonyCommands();
  }
  // The taker preparing a restart (fetching the ball, putting it down, the
  // run-up) goes through it by himself; a kick ordered at the start of the
  // run-up is struck at the end of it.
  if (phase_ == Phase::Restart && restart.stage != PrepStage::None && !watchesClash(restart.taker)) prepTakerCommand();
  // Restart distances and the room of a keeper holding the ball apply to
  // every command, the human's included.
  zones::steer(*this);
  catchBreath();

  // ---- Players ----
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    MatchPlayer& p = players[i];
    if (!p.active) continue;
    if (p.touchCooldown > 0.0f) p.touchCooldown -= kDt;
    if (p.recover > 0.0f) p.recover -= kDt;
    applyCommand(i, commands[i]);
    movePlayer(i, commands[i]);
    updateActions(i);
  }
  updateLeaving();  // players walking off (a substitution)

  prevBallPos = ball.pos;
  updateBall();
  if (phase_ == Phase::Play || phase_ == Phase::Kickoff || phase_ == Phase::Restart) ballInteractions();
  shoulderDuels();
  playerCollisions();
  zones::settle(*this);
  if (phase_ == Phase::Play) checkGoalAndOut();
  updateRestart();
  updateAdvantage();
  updateCeremony();
  officialsUpdate(*this);

  if (phase_ == Phase::GoalPause && phaseTime_ > goalPauseLength() && !presentationHold()) {
    // a goal scored once the time was up is the last thing in the half
    if (timeUp()) endHalf();
    else setupKickoff(pendingGoalEnd_ != 0 ? (attackDir(0) == pendingGoalEnd_ ? 1 : 0) : kickoffTeam_, true);
  }
  // decided once everything of this step has happened: nothing comes after the whistle
  updateHalfEnd();

  int pt = possessionTeam();
  if (pt >= 0 && phase_ == Phase::Play) {
    stats.team[pt].possessionTime += kDt;
    teams[pt].possessionSeconds += kDt;
  }
  autoSwitch();
}

// ---------------------------------------------------------------------------
// The clock of the half
//
// Played: the configured rate (a half of `halfMinutes` real minutes shows 45
// game minutes). A stoppage shown in full runs it at one game second a real
// second, so the time on the board moves as the people on screen do: a goal
// celebrated (its pause), a card shown (its ceremony), a decisive miss held,
// a penalty, a free kick or a corner from its award until its kick has been
// played on (setPieceInFlight), and any scene of the presentation on screen.
// A replay stops it (the match is not stepped while one is shown, and it
// would not move if it were); so do a kick-off waiting to be taken and the
// end of a half. Once the time is up it runs in real seconds anyway: it shows
// how long the referee lets the last play go on (the end: updateHalfEnd).
// ---------------------------------------------------------------------------

bool Match::setPieceInFlight() const {
  return setPieceKicker_ >= 0 && phase_ == Phase::Play && simTime_ - setPieceKickAt_ < kSetPieceFlightMax;
}

ClockMode Match::clockMode() const {
  if (presentation_ == Presentation::Replay) return ClockMode::Replay;
  if (!clockRunning_) return ClockMode::Stopped;
  if (phase_ == Phase::GoalPause) return ClockMode::Cutscene;  // the goal celebrated
  if (phase_ != Phase::Play && phase_ != Phase::Restart) return ClockMode::Stopped;
  if (ceremonyHolds()) return ClockMode::Cutscene;  // a card shown, a decisive miss held
  if (phase_ == Phase::Restart) {
    switch (restart.kind) {
      case RestartKind::Penalty:
      case RestartKind::FreeKick:
      case RestartKind::IndirectFreeKick:
      case RestartKind::Corner: return ClockMode::Cutscene;  // prepared and taken
      default: break;
    }
  }
  if (setPieceInFlight()) return ClockMode::Cutscene;
  if (presentation_ == Presentation::Scene) return ClockMode::Cutscene;
  return ClockMode::Gameplay;
}

float Match::clockSpeed() const {
  switch (clockMode()) {
    case ClockMode::Gameplay: return timeUp() ? 1.0f : clockRate();
    case ClockMode::Cutscene: return 1.0f;
    case ClockMode::Stopped:
    case ClockMode::Replay: break;
  }
  return 0.0f;
}

void Match::updateClock() {
  clock_ += static_cast<double>(kDt) * static_cast<double>(clockSpeed());
  const float halfLen = 45.0f * 60.0f;
  if (addedShown_ == 0 && clock_ >= halfLen - 30.0f) {
    int maxAdded = half_ == 1 ? 4 : 6;
    addedShown_ = std::clamp(static_cast<int>(std::lround(stoppage_ / 60.0f)) + 1, 1, maxAdded);
    MatchEvent e;
    e.type = EventType::Whistle;
    e.extra = 100 + addedShown_;  // added time board
    events.push_back(e);
  }
}

void Match::applyCommand(int i, const PlayerCommand& c) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  bool live = phase_ == Phase::Play || ((phase_ == Phase::Restart || phase_ == Phase::Kickoff) && restart.taker == i &&
                                         restart.ready);
  if (c.kick && live && canStartAction(p) && !p.kickPending) {
    KickOrder o = c.order;
    float reachH = ball.pos.y;
    float d = dist(b.pos, ballGround());
    // Ball at head height: the foot order becomes a header.
    if (!b.holdingBall && reachH > 1.25f && d < 2.6f && o.type != KickType::ThrowShort && o.type != KickType::ThrowLong) {
      if (o.type == KickType::Shot || o.type == KickType::Finesse || o.type == KickType::LowShot)
        o.aimHeight = o.type == KickType::LowShot ? 0.05f : 0.45f;
      o.type = KickType::Header;
    }
    p.kickPending = true;
    p.pendingKick = o;
    p.kickBuffer = 0.45f;
    p.kickReleased = false;
    b.actDir = norm(Vector2{o.target.x - b.pos.x, o.target.y - b.pos.y});
    b.actParam = o.power;
    b.actTime = 0.0f;
    b.actKick = o.type;
    b.actShaped = o.shaped && (o.type == KickType::Shot || o.type == KickType::Finesse || o.type == KickType::LowShot);
    b.actContact = b.actShaped ? kickContact(o) : Vector2{0.0f, 0.0f};
    b.actHit = -1.0f;
    b.actMeets = false;
    if (b.holdingBall && p.keeper) {
      // a throw, or a kick from the hands (the ball is dropped and kicked as it falls)
      startFromHands(i, o.type == KickType::ThrowShort || o.type == KickType::ThrowLong ? Act::GkThrow : Act::GkVolley);
    } else if (o.type == KickType::ThrowShort || o.type == KickType::ThrowLong) {
      startFromHands(i, Act::ThrowIn);
    } else if (o.type == KickType::Header) {
      b.act = Act::Header;
      b.actDur = windup(o.type, o.power);
      b.actParam = clampf((ball.pos.y - 1.7f) / 0.9f, 0.0f, 1.0f);  // jump height
    } else {
      b.act = Act::Kick;
      b.actDur = windup(o.type, o.power);
    }
    return;
  }
  if (phase_ != Phase::Play) return;
  if (c.slide && canStartAction(p) && !p.keeper && owner != i) {
    b.act = Act::Slide;
    b.actTime = 0.0f;
    b.actDur = slide::kDuration;
    p.kickReleased = false;
    Vector2 dir = len(c.move) > 0.1f ? norm(c.move) : fromAngle(b.facing);
    b.actDir = dir;
    b.actSpeed = std::max(len(b.vel), 5.0f) + 1.5f;  // (reached, and the way of it, as he throws himself into it: movePlayer)
    emit(EventType::Tackle, p.team, i, 1.0f);
    stats.team[p.team].tackles++;
    return;
  }
  if (c.tackle && canStartAction(p) && owner != i && !b.holdingBall) {
    b.act = Act::Tackle;
    b.actTime = 0.0f;
    b.actDur = tackle::kDuration;
    p.kickReleased = false;
    b.actDir = fromAngle(b.facing);
    if (c.hasFace) {
      Vector2 f{c.face.x - b.pos.x, c.face.y - b.pos.y};
      if (len(f) > 0.1f) b.actDir = norm(f);  // (he turns to it on the way: movePlayer)
    }
    emit(EventType::Tackle, p.team, i, 0.0f);
    stats.team[p.team].tackles++;
  }
}

// The ball leaves his hands: thrown, or dropped and kicked (`act`), towards
// actDir. He turns to it as he winds up, so it takes him longer the further
// round that is (a ball dropped for the kick falls where he drops it: he is
// round by then).
void Match::startFromHands(int i, Act act) {
  Body& b = players[i].body;
  b.act = act;
  b.actTime = 0.0f;
  const float scale = hold::bodyScale(b.height);
  const float dur = act == Act::GkVolley ? hold::kVolleyTime : hold::kThrowTime;
  const float turns = act == Act::GkVolley ? dur - hold::volleyFall(scale) : 0.5f * dur;
  b.actDur = dur + std::max(0.0f, turnTime(i, angleOf(b.actDir)) - turns);
}

// How long he takes to turn to `to` (rad) from how he stands (or turns) now.
float Match::turnTime(int i, float to) const {
  const Body& b = players[i].body;
  const float most = turnRate(i, len(b.vel));
  float facing = b.facing, turn = b.turn, t = 0.0f;
  while (t < 1.0f && std::fabs(wrapAngle(to - facing)) > 0.1f) {
    turn = motion::turning(turn, wrapAngle(to - facing), most, kDt);
    facing = wrapAngle(facing + turn * kDt);
    t += kDt;
  }
  return t;
}

// How fast and which way a player on his feet goes for at a command: at the
// pace asked for, less with the ball at his feet or in the middle of a kick
// or a tackle.
Vector2 Match::wantedVel(int i, const PlayerCommand& c) const {
  const MatchPlayer& p = players[i];
  const Body& b = p.body;
  if (hold::liftsBall(b)) return Vector2{0.0f, 0.0f};  // (up from the grass first)
  const float maxV = p.maxSpeed();
  Vector2 mv = c.move;
  const float m = len(mv);
  if (m > 1.0f) mv = Vector2{mv.x / m, mv.y / m};
  float speedCap = c.sprint ? maxV : maxV * MatchPlayer::kJog;
  if (owner == i) speedCap *= c.sprint ? (0.86f + 0.10f * p.sk.dribbling) : 0.92f;
  if (c.jockey) speedCap = std::min(speedCap, maxV * 0.48f);
  if (c.shield) speedCap = std::min(speedCap, maxV * 0.34f);
  if (b.act == Act::Kick || b.act == Act::Header) speedCap *= 0.55f;
  if (b.act == Act::Tackle) speedCap *= 0.6f;
  // a throw-in taker stands still with the ball; a free-kick taker may still
  // take a step with it to the spot
  bool carrying = phase_ == Phase::Restart && restart.taker == i && restart.stage == PrepStage::Carry;
  if (b.holdingBall && !p.keeper && !carrying) speedCap = 0.0f;
  return Vector2{mv.x * speedCap, mv.y * speedCap};
}

// How quickly he turns at `speed` (rad/s).
float Match::turnRate(int i, float speed) const {
  const MatchPlayer& p = players[i];
  float rate = 7.0f + 6.0f * p.sk.agility;
  if (owner == i) rate *= 0.75f + 0.25f * p.sk.dribbling;
  if (speed > 6.0f) rate *= 0.7f;
  if (p.body.holdingBall && p.body.act == Act::None && phase_ != Phase::Play) rate *= 0.6f;
  return rate;
}

void Match::movePlayer(int i, const PlayerCommand& c) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  if (!p.active) return;
  b.hitAge = std::min(b.hitAge + kDt, 1.0e3f);
  Vector2 desired{0.0f, 0.0f};
  bool locked = locksBody(b);
  // the length of his steps: a penalty run up in short steps (its style),
  // eased in and out so that the stride never jumps
  float wantSteps = 1.0f;
  if (phase_ == Phase::Restart && restart.kind == RestartKind::Penalty && restart.taker == i &&
      restart.stage == PrepStage::RunUp)
    wantSteps = penaltyRun(restart.runOrder.penStyle).stepScale;
  b.stepScale += (wantSteps - b.stepScale) * std::min(1.0f, 5.0f * kDt);

  if (b.act == Act::Celebrate && gestureOf(b.actParam) == Gesture::KneeSlide) {
    // on the knees over the grass: the run carries him a few metres
    float k = std::max(0.0f, 1.0f - 1.7f * kDt);
    b.vel = Vector2{b.vel.x * k, b.vel.y * k};
  } else if (b.act == Act::Slide) {
    float k = std::max(0.0f, 1.0f - slide::kDrag * kDt);
    if (b.actTime < slide::kPushOff) {
      // thrown into it off his feet: evenly from how he ran to how he slides
      b.actSpeed *= k;
      const float steps = std::max(1.0f, std::ceil((slide::kPushOff - b.actTime) / kDt - 1e-3f));
      b.vel = Vector2{b.vel.x + (b.actDir.x * b.actSpeed - b.vel.x) / steps, b.vel.y + (b.actDir.y * b.actSpeed - b.vel.y) / steps};
    } else {
      b.vel = Vector2{b.vel.x * k, b.vel.y * k};
    }
  } else if (b.act == Act::GkDive) {
    if (b.actTime < dive::kPushOff) {
      // push-off: the keeper drives off his feet, the speed builds up (a
      // keeper caught moving the other way first has to stop)
      Vector2 target{b.actDir.x * b.actSpeed, b.actDir.y * b.actSpeed};
      Vector2 dv{target.x - b.vel.x, target.y - b.vel.y};
      float maxDv = std::max(20.0f, b.actSpeed / dive::kPushOff) * kDt;
      float dvl = len(dv);
      if (dvl > maxDv) dv = Vector2{dv.x * maxDv / dvl, dv.y * maxDv / dvl};
      b.vel = Vector2{b.vel.x + dv.x, b.vel.y + dv.y};
    } else {
      // airborne: lateral speed decays, then the keeper lands
      float k = b.actTime < dive::kPushOff + dive::kFlight ? std::max(0.0f, 1.0f - 1.2f * kDt)
                                                           : std::max(0.0f, 1.0f - 6.0f * kDt);
      b.vel = Vector2{b.vel.x * k, b.vel.y * k};
    }
  } else if (fall::knockedDown(b)) {
    // knocked off his feet: on the way he went down, as far as the fall takes
    // him by the end of this step (fall::distance; the renderer draws the
    // body from where the fall began by the same measure)
    const float s0 = len(b.fallVel);
    const float v = (fall::distance(s0, b.actTime + kDt) - fall::distance(s0, b.actTime)) / kDt;
    b.vel = s0 > 1e-4f ? Vector2{b.fallVel.x / s0 * v, b.fallVel.y / s0 * v} : Vector2{0.0f, 0.0f};
  } else if (b.act == Act::GkVolley) {
    // the ball dropped for the kick: on into it as he was walking that way
    const float on = clampf(dot(b.vel, b.actDir), 0.0f, 0.55f * MatchPlayer::kJog * p.maxSpeed());
    const Vector2 dv = motion::change(b.vel, Vector2{b.actDir.x * on, b.actDir.y * on}, p.limits(len(b.vel), grip()), kDt);
    b.vel = Vector2{b.vel.x + dv.x, b.vel.y + dv.y};
  } else if (locked) {
    float k = std::max(0.0f, 1.0f - kLockedDrag * kDt);
    b.vel = Vector2{b.vel.x * k, b.vel.y * k};
  } else {
    desired = wantedVel(i, c);
    motion::Limits lim = p.limits(len(b.vel), grip());
    if (b.holdingBall && phase_ != Phase::Play) lim.drive *= 0.45f;  // (in no hurry with the ball in his hands)
    const Vector2 dv = motion::change(b.vel, desired, lim, kDt);
    b.vel = Vector2{b.vel.x + dv.x, b.vel.y + dv.y};
  }

  // ---- facing ----
  float oldFacing = b.facing;
  bool looking = false;
  float lookYaw = b.facing;
  // (what he plays the ball with goes towards actDir, and he turns to it)
  const bool aims = b.act == Act::Tackle || b.act == Act::Slide || b.act == Act::ThrowIn || b.act == Act::GkThrow || b.act == Act::GkVolley;
  if (!locked || aims) {
    float target = b.facing;
    if (aims) {
      target = angleOf(b.actDir);
    } else if (hold::liftsBall(b)) {
      target = b.facing;  // bent down over the ball
    } else if (c.hasFace) {
      Vector2 f{c.face.x - b.pos.x, c.face.y - b.pos.y};
      if (len(f) > 0.05f) {
        lookYaw = angleOf(f);
        looking = true;
        target = lookYaw;
        if (c.lookOnly) {
          // watching it while going somewhere else: the body faces it only
          // as far as the speed allows (by the speed it is heading for too,
          // so that it turns before it runs off rather than running off
          // backwards); the head turns the rest of the way
          target = headingFor(b.facing, facingWay(b.vel, desired), lookYaw, p.keeper || c.jockey || c.shield);
        }
      }
    } else if (len(b.vel) > 0.4f) {
      target = angleOf(b.vel);
    }
    if (b.act == Act::Kick) target = angleOf(b.actDir);
    b.facing = wrapAngle(b.facing + kDt * motion::turning(b.turn, wrapAngle(target - b.facing), turnRate(i, len(b.vel)), kDt));
  }
  b.turn = wrapAngle(b.facing - oldFacing) / kDt;
  // head and shoulders: towards what it watches (straight ahead otherwise)
  float wantLook = looking && !locked ? clampf(wrapAngle(lookYaw - b.facing), -kMaxLookTurn, kMaxLookTurn) : 0.0f;
  b.lookTurn += clampf(wantLook - b.lookTurn, -8.0f * kDt, 8.0f * kDt);

  b.pos = Vector2{b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
  b.pos.x = clampf(b.pos.x, -kHalfLength - 4.0f, kHalfLength + 4.0f);
  b.pos.y = clampf(b.pos.y, -kHalfWidth - 3.2f, kHalfWidth + 3.2f);
  float sp = len(b.vel);
  b.stride += sp * kDt / (1.05f + 0.10f * sp);

  // ---- breath ---- (a celebration, the interval: nothing of the match in it)
  const bool playing = phase_ == Phase::Play || phase_ == Phase::Restart || phase_ == Phase::Kickoff;
  p.breathe(sp, kDt, playing ? 5.0f / std::max(1.0f, cfg_.halfMinutes) : 0.0f);
}

void Match::updateActions(int i) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  if (b.holdingBall) b.holdTime += kDt;
  if (b.act == Act::None) {
    // a buffered first-time kick still waiting for the ball
    if (p.kickPending) {
      if (tryKickContact(i)) p.kickPending = false;
      else {
        p.kickBuffer -= kDt;
        if (p.kickBuffer <= 0.0f) p.kickPending = false;
      }
    }
    return;
  }
  b.actTime += kDt;
  switch (b.act) {
    case Act::Kick:
    case Act::Header:
    case Act::ThrowIn:
    case Act::GkThrow:
    case Act::GkVolley:
      if (p.kickPending && b.actTime >= b.actDur) {
        const bool hands = b.holdingBall;
        const Vector3 at = ball.pos;
        if (tryKickContact(i)) {
          p.kickPending = false;
          p.kickReleased = true;
          b.actHit = b.actTime;
          // (he and the ball as they were when this step began: it is there
          // that they are seen to meet)
          Body was = b;
          was.pos = Vector2{b.pos.x - b.vel.x * kDt, b.pos.y - b.vel.y * kDt};
          was.facing = b.facing - b.turn * kDt;
          const Strike s = strikeFrom(was, at, 0.0f);
          b.actMeets = !hands || b.act == Act::GkVolley, b.actBall = s.ball, b.actOff = s.off;
        } else {
          p.kickBuffer -= kDt;
          if (p.kickBuffer <= 0.0f) {
            p.kickPending = false;
            b.actHit = b.actTime;  // the swing goes through without the ball
            b.actMeets = false;
          }
        }
      }
      b.actEta = -1.0f;
      if (p.kickPending || b.holdingBall) {
        const Strike s = strikeAhead(i);
        b.actEta = s.in, b.actMeets = s.meets;
        if (s.meets) b.actBall = s.ball, b.actOff = s.off;
      }
      // the follow-through: as long after the ball was struck however long
      // it took to come
      if (!p.kickPending && b.actTime >= (b.actHit >= 0.0f ? b.actHit : b.actDur) + hold::kFollow) {
        // still holding (the throw did not go): back to the hold at the chest
        b.act = b.holdingBall && p.keeper ? Act::GkHold : Act::None;
        b.actTime = 0.0f;
      }
      break;
    case Act::Tackle:
      if (b.actTime < tackle::kFootIn * b.actDur) b.actOff = offWay(i, tackle::kFootIn * b.actDur - b.actTime);
      tackleContacts(i);
      if (b.actTime >= b.actDur) b.act = Act::None;
      break;
    case Act::Slide:
      tackleContacts(i);
      if (b.actTime >= b.actDur) {
        b.act = Act::GetUp;
        b.actTime = 0.0f;
        b.actDur = slide::kGetUp;
      }
      break;
    case Act::Fall:
      if (b.actTime >= b.actDur) {
        // (up from where the contact put him, on his front or his back)
        b.actDur = fall::knockedDown(b) ? fall::kGetUp : 0.6f;
        b.act = Act::GetUp;
        b.actTime = 0.0f;
      }
      break;
    case Act::GkDive:
      keeperHands(i);
      if (b.actTime >= b.actDur) {
        b.act = Act::GetUp;
        b.actTime = 0.0f;
        b.actDur = dive::getUp(b);
      }
      break;
    case Act::GkCatch:
      keeperHands(i);
      if (b.actTime >= b.actDur) b.act = b.holdingBall ? Act::GkHold : Act::None;
      break;
    case Act::GkHold:
      if (!b.holdingBall) b.act = Act::None;
      break;
    case Act::GetUp:
    case Act::Signal:
    case Act::Card:
    case Act::Whistle:
    case Act::Celebrate:
    case Act::React:
      if (b.actTime >= b.actDur) b.act = Act::None, b.mate = -1;
      break;
    case Act::PlaceBall:
      // the ball is on the grass where the hands put it: the spot of the restart
      if (b.holdingBall && b.actTime >= hold::kPlaceRelease * b.actDur) {
        Vector3 down = hold::ballPoint(b, p.keeper);
        b.holdingBall = false;
        if (phase_ == Phase::Restart && restart.taker == i && restart.stage == PrepStage::Place) putPrepBallDown(down);
      }
      if (b.actTime >= b.actDur) b.act = Act::None;
      break;
    case Act::None: break;
  }
}

bool Match::tryKickContact(int i) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  if (owner >= 0 && owner != i) return false;
  bool restartPhase = phase_ == Phase::Restart || phase_ == Phase::Kickoff;
  if (restartPhase && (restart.taker != i || !restart.ready)) return false;
  if (p.touchCooldown > 0.0f && owner != i) return false;
  Vector2 bp = ballGround();
  float d = dist(b.pos, bp);
  const KickOrder& o = p.pendingKick;
  bool ok = false;
  if (b.holdingBall) ok = true;
  else if (o.type == KickType::Header) ok = d < 0.85f && ball.pos.y > 1.0f && ball.pos.y < b.height + 0.25f + 0.7f * p.sk.jumping;
  else ok = d < 1.05f && ball.pos.y < 1.15f;
  if (!ok) return false;
  executeKick(i, o);
  return true;
}

// When a kick or a header waiting for the ball is expected to strike it,
// counted in steps the way updateActions counts them (the act clock, the
// touch cooldown and the buffer go on exactly as they will): the first step
// with the wind-up over at which the ball (on its own path, players left
// out; the body going on as it goes) is within the reach tryKickContact asks
// for, at the latest the step the buffer runs out (the swing then goes
// through without the ball). A ball in the hands goes as soon as the
// wind-up is over, one dropped for the kick from where it has fallen to by
// then. One at his feet comes to them as he dribbles it into the
// kick, slowing down (sprinting he has it a long stride ahead of him): his
// steps and its touches as movePlayer and dribble will have them. One
// someone else has is not struck. Worked out again every step, so a ball
// that changes its path changes it too.
Match::Strike Match::strikeAhead(int i) const {
  const MatchPlayer& p = players[i];
  const Body& b = p.body;
  bool restartPhase = phase_ == Phase::Restart || phase_ == Phase::Kickoff;
  bool blocked = (owner >= 0 && owner != i) || (restartPhase && (restart.taker != i || !restart.ready));
  const bool sure = !blocked && b.holdingBall;
  const bool own = !blocked && !sure && owner == i;
  bool header = p.pendingKick.type == KickType::Header;
  float top = b.height + 0.25f + 0.7f * p.sk.jumping;
  constexpr int kMax = 64;  // (a wind-up and the buffer fit in a second)
  Vector3 path[kMax];
  bool free = !blocked && !sure && !own;
  if (free) physics.predict(ball, kDt, kMax, path);
  Body run = b, was = b;
  BallState at0;
  Vector2 want{0.0f, 0.0f};
  if (own) at0 = ball, want = wantedVel(i, commands[i]);
  float at = b.actTime, cooldown = p.touchCooldown, buffer = p.kickBuffer;
  for (int m = 1; m <= kMax; ++m) {
    if (cooldown > 0.0f) cooldown -= kDt;
    at += kDt;
    was = run;
    if (own) {
      // (this step's touch, then he goes on)
      dribble(i, run, at0);
      physics.step(at0, kDt, nullptr);
      const Vector2 dv = motion::change(run.vel, want, p.limits(len(run.vel), grip()), kDt);
      run.vel = Vector2{run.vel.x + dv.x, run.vel.y + dv.y};
    }
    if (sure) was.actTime = std::max(b.actTime, at - kDt);
    if (!header) {
      run.turn = motion::turning(run.turn, wrapAngle(angleOf(run.actDir) - run.facing), turnRate(i, len(run.vel)), kDt);
      run.facing = wrapAngle(run.facing + run.turn * kDt);
    }
    run.pos = Vector2{run.pos.x + run.vel.x * kDt, run.pos.y + run.vel.y * kDt};
    if (at < b.actDur) continue;
    float t = static_cast<float>(m) * kDt;
    bool reach = sure;
    if (own || (free && cooldown <= 0.0f)) {
      // (by the check of that step both have moved m times more)
      const Vector3& q = own ? at0.pos : path[m - 1];
      float d = dist(run.pos, ground(q));
      reach = header ? (d < 0.85f && q.y > 1.0f && q.y < top) : (d < 1.05f && q.y < 1.15f);
      if (reach) return strikeFrom(was, q, t);
    }
    if (reach) return b.act == Act::GkVolley ? strikeFrom(was, hold::ballPoint(was, p.keeper), t) : Strike{t};
    buffer -= kDt;
    if (buffer <= 0.0f) return {t};
  }
  return {static_cast<float>(kMax) * kDt};
}

float Match::offWay(int i, float in) const {
  const Body& b = players[i].body;
  const float to = angleOf(b.actDir), most = turnRate(i, len(b.vel));
  float facing = b.facing, turn = b.turn;
  for (float t = 0.5f * kDt; t < in; t += kDt) {
    turn = motion::turning(turn, wrapAngle(to - facing), most, kDt);
    facing = wrapAngle(facing + turn * kDt);
  }
  return wrapAngle(to - facing);
}

Match::Strike Match::strikeFrom(const Body& b, Vector3 ball, float in) {
  return {in, true, hold::toLocal(b, ball, hold::bodyScale(b.height)), wrapAngle(angleOf(b.actDir) - b.facing)};
}

std::vector<Vector3> Match::previewKick(int i, const KickOrder& o) const {
  const MatchPlayer& p = players[i];
  KickInput in;
  in.order = o;
  in.ballPos = ball.pos;
  in.ballVel = Vector3{0.0f, 0.0f, 0.0f};
  in.playerPos = p.body.pos;
  in.playerFacing = p.body.facing;
  in.attackDir = attackDir(p.team);
  in.sk = &p.sk;
  in.keeper = p.keeper;
  in.rightFooted = p.info.rightFooted();
  return kickPath(in, physics, 1.0f / 30.0f, 3.2f);
}

void Match::executeKick(int i, const KickOrder& order) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  KickOrder o = order;
  int t = p.team;
  bool wasRestart = phase_ == Phase::Restart || phase_ == Phase::Kickoff;
  RestartKind rk = wasRestart ? restart.kind : RestartKind::None;

  // Where the ball leaves from: the hands at the release of the throw, or
  // the ball falling from the keeper's hands where the foot meets it. From
  // here on the ball is free and the physics moves it again.
  if (b.holdingBall) {
    ball.pos = hold::releasePoint(b, p.keeper);
    b.holdingBall = false;
  }

  float pressure = 0.0f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& q = players[first(other(t)) + k];
    if (!q.active) continue;
    float dq = dist(q.body.pos, b.pos);
    pressure = std::max(pressure, clampf(1.0f - (dq - 0.8f) / 3.2f, 0.0f, 1.0f));
  }
  KickInput in;
  in.order = o;
  in.ballPos = ball.pos;
  in.ballVel = ball.vel;
  in.playerPos = b.pos;
  in.playerFacing = b.facing;
  in.attackDir = attackDir(t);
  in.pressure = wasRestart ? 0.0f : pressure;
  in.exact = o.exact;
  in.sk = &p.sk;
  in.keeper = p.keeper;
  in.rightFooted = p.info.rightFooted();
  bool human = cfg_.humanTeam == t && controlled_ == i;
  in.skillScale = human ? 1.0f : teams[t].brain.accuracy;
  if (ball.pos.y > 0.4f && o.type != KickType::Header && o.type != KickType::ThrowShort &&
      o.type != KickType::ThrowLong && !p.keeper)
    in.skillScale *= 0.8f;  // volley
  KickResult r = solveKick(in, physics, rng_);
  ball.vel = r.vel;
  ball.spin = r.spin;
  ball.onGround = ball.pos.y <= kBallRadius + 0.01f && r.vel.y <= 0.05f;
  if (!ball.onGround && ball.pos.y <= kBallRadius + 0.01f) ball.pos.y = kBallRadius + 0.012f;
  owner = -1;
  p.touchCooldown = 0.3f;

  // Offside is judged when a teammate plays the ball (not from throw-ins,
  // corners or goal kicks).
  bool offsideExempt = rk == RestartKind::ThrowIn || rk == RestartKind::Corner || rk == RestartKind::GoalKick;
  checkOffsideOnTouch(i);
  touch(i, TouchKind::Strike);
  if (!offsideExempt && cfg_.offside) armOffside(i);
  else offsideArmed = false;

  lastKicker = i;
  lastKickType = o.type;
  bool passLike = o.type == KickType::Pass || o.type == KickType::Through || o.type == KickType::Lofted ||
                  o.type == KickType::Cross || o.type == KickType::ThrowShort || o.type == KickType::ThrowLong ||
                  o.type == KickType::GoalKick || (o.type == KickType::Header && !isShot(o.type) && o.receiver >= 0);
  if (passLike) {
    passReceiver = (o.receiver >= 0 && teamOf(o.receiver) == t) ? o.receiver : -1;
    lastPasser = i;
    lastPassTime = simTime_;
    passPending = true;
    passTeam = t;
    stats.team[t].passes++;
    shotInFlight = false;
  } else {
    passReceiver = -1;
    passPending = false;
  }
  bool shot = isShot(o.type) || (o.type == KickType::Header && o.aimHeight >= 0.0f && o.receiver < 0);
  shotHiddenUntil = -1.0f;
  if (shot && rk == RestartKind::FreeKick && restart.wallCount > 0) {
    // the wall hides the strike from the keeper until the ball is past it
    BallState s = ball;
    Vector2 from{ball.pos.x, ball.pos.z};
    for (int k = 1; k <= 60; ++k) {
      physics.step(s, kDt, nullptr);
      if (dist(Vector2{s.pos.x, s.pos.z}, from) > kWallDistance + 0.4f) {
        shotHiddenUntil = simTime_ + static_cast<float>(k) * kDt;
        break;
      }
    }
  }
  if (shot) {
    lastShotTime_ = simTime_;
    shotInFlight = true;
    shotTeam = t;
    stats.team[t].shots++;
    Vector3 hit;
    float goalX = goalLineX(attackDir(t));
    if (physics.timeToPlaneX(ball, goalX, 3.5f, &hit) >= 0.0f && std::fabs(hit.z) < kGoalHalfWidth &&
        hit.y < kGoalHeight)
      stats.team[t].shotsOnTarget++;
  }
  if (rk == RestartKind::Penalty) {
    penaltyInProgress = true;
    penaltyKicker = i;
    penaltyStyle = o.penStyle;
    penaltyKickLive_ = true;  // until another player plays the ball (Law 14)
  }

  if (wasRestart) {
    // a penalty, a free kick or a corner is still the set piece (for the
    // clock) until its kick has been played on
    const bool setPiece = rk == RestartKind::Penalty || rk == RestartKind::FreeKick ||
                          rk == RestartKind::IndirectFreeKick || rk == RestartKind::Corner;
    setPieceKicker_ = setPiece ? i : -1;
    setPieceKickAt_ = simTime_;
    playOnAfterRestart(rk, t, restart.spot);
    phase_ = Phase::Play;
    phaseTime_ = 0.0f;
    clockRunning_ = true;
    restartJustTaken = true;
    restart.kind = RestartKind::None;
    restart.wallCount = 0;
    restart.stage = PrepStage::None;
    for (auto& q : players) {
      if (q.body.holdingBall && !q.keeper) q.body.holdingBall = false;
    }
    // cards held back by the advantage are shown now (already recorded)
  }
  emit(EventType::Kick, t, i, Vector3Length(ball.vel), passReceiver, static_cast<int>(o.type));

  // The human follows his pass: control moves to the receiver.
  if (human && passReceiver >= 0 && o.type != KickType::Cross) controlled_ = passReceiver;
}

void Match::updateBall() {
  // Dead ball handling.
  if (phase_ == Phase::Kickoff) {
    ball.pos = Vector3{0.0f, kBallRadius, 0.0f};
    ball.vel = ball.spin = Vector3{0, 0, 0};
    ball.inGoal = 0;
    return;
  }
  // carried in the taker's hands before it is put on the spot (MatchPrep.cpp)
  if (phase_ == Phase::Restart && !restart.placed && restart.taker >= 0 && players[restart.taker].body.holdingBall) {
    MatchPlayer& tk = players[restart.taker];
    ball.pos = hold::carried(tk.body, tk.keeper, ball.pos);
    ball.vel = ball.spin = Vector3{0, 0, 0};
    ball.inGoal = 0;
    ball.onGround = false;
    return;
  }
  if (phase_ == Phase::Restart && restart.placed) {
    int tk = restart.taker;
    if (tk >= 0 && players[tk].body.holdingBall) {
      // in the taker's hands (picked up, held, thrown): see match/BallHold
      ball.pos = hold::carried(players[tk].body, players[tk].keeper, ball.pos);
    } else {
      ball.pos = at(restart.spot, kBallRadius);
    }
    ball.vel = ball.spin = Vector3{0, 0, 0};
    ball.inGoal = 0;
    ball.onGround = true;
    return;
  }

  // Goalkeeper holding the ball: no free physics, the ball goes with the
  // hands (from where it was caught to the chest, carried, thrown or dropped
  // for a kick: match/BallHold).
  if (owner >= 0 && players[owner].body.holdingBall) {
    Body& b = players[owner].body;
    ball.pos = hold::carried(b, players[owner].keeper, ball.pos);
    ball.vel = Vector3{b.vel.x, 0.0f, b.vel.y};
    ball.spin = Vector3{0, 0, 0};
    ball.onGround = false;
    return;
  }

  if (owner >= 0) dribble(owner, players[owner].body, ball);

  stepBallPhysics();
}

// Dribbling: `b`, the ball at his feet, pushes it towards a point ahead of
// him, the further the faster he goes.
void Match::dribble(int i, const Body& b, BallState& s) const {
  const MatchPlayer& p = players[i];
  const PlayerCommand& c = commands[i];
  Vector2 f = fromAngle(b.facing);
  float sp = len(b.vel);
  float ratio = clampf(sp / std::max(1.0f, p.topSpeed), 0.0f, 1.2f);
  float ahead = 0.38f + 0.75f * ratio * ratio * (c.sprint ? 1.35f : 1.0f) * (1.15f - 0.35f * p.sk.dribbling);
  if (c.shield) {
    // ball on the far side from the nearest opponent
    ahead = 0.42f;
  }
  Vector2 target{b.pos.x + f.x * ahead, b.pos.y + f.y * ahead};
  Vector2 bp = ground(s.pos);
  float k = 7.5f + 5.0f * p.sk.dribbling - (c.sprint ? 2.5f : 0.0f);
  Vector2 v{b.vel.x + (target.x - bp.x) * k, b.vel.y + (target.y - bp.y) * k};
  float vmax = sp + 4.0f;
  float vl = len(v);
  if (vl > vmax) v = Vector2{v.x * vmax / vl, v.y * vmax / vl};
  s.vel.x = v.x;
  s.vel.z = v.y;
  if (s.pos.y > kBallRadius + 0.02f) s.vel.y = std::min(s.vel.y, 0.0f);
  else {
    // the carrier's touches roll it along (it does not skid)
    s.spin.x = v.y / kBallRadius;
    s.spin.z = -v.x / kBallRadius;
  }
}

void Match::stepBallPhysics() {
  std::vector<BallContact> contacts;
  physics.step(ball, kDt, &contacts);
  for (const auto& c : contacts) {
    EventType et = EventType::Bounce;
    switch (c.kind) {
      case ContactKind::Bounce: et = EventType::Bounce; break;
      case ContactKind::Post: et = EventType::Post; break;
      case ContactKind::Crossbar: et = EventType::Crossbar; break;
      case ContactKind::Net: et = EventType::Net; break;
      case ContactKind::OuterNet: et = EventType::OuterNet; break;
      case ContactKind::Boards: et = EventType::Boards; break;
    }
    MatchEvent e;
    e.type = et;
    e.value = c.speed;
    e.pos = c.point;
    e.extra = c.end;
    events.push_back(e);
    if (c.kind == ContactKind::Post || c.kind == ContactKind::Crossbar) {
      if (shotInFlight) emit(EventType::NearMiss, shotTeam, lastKicker, c.speed);
    }
  }
}

void Match::ballInteractions() {
  // Restarts: only the taker's kick (handled in tryKickContact).
  if (phase_ != Phase::Play) return;
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    MatchPlayer& p = players[i];
    if (!p.active) continue;
    if (p.keeper && (p.body.act == Act::None || p.body.act == Act::GkCatch) && !p.body.holdingBall) keeperHands(i);
  }
  int touchesBefore = touchCount_;
  collectOrDeflect();
  if (owner < 0 && touchCount_ == touchesBefore && phase_ == Phase::Play) bodyBlocks();
}

void Match::giveBall(int i, bool cleanControl) {
  MatchPlayer& p = players[i];
  int prevTeam = lastTeam;
  checkOffsideOnTouch(i);
  if (phase_ != Phase::Play) return;  // offside stopped play
  owner = i;
  touch(i, TouchKind::Control);
  if (passPending) {
    if (passTeam == p.team) stats.team[p.team].passesCompleted++;
    passPending = false;
  }
  passReceiver = -1;
  shotInFlight = false;
  if (!cleanControl) {
    // heavy touch: the ball runs a little ahead
    Vector2 f = fromAngle(p.body.facing);
    ball.vel = Vector3{p.body.vel.x + f.x * 2.2f, 0.0f, p.body.vel.y + f.y * 2.2f};
    owner = -1;
    p.touchCooldown = 0.18f;
  } else {
    ball.vel = Vector3{p.body.vel.x, std::min(0.0f, ball.vel.y), p.body.vel.y};
  }
  // The foot, the thigh or the chest takes the pace and most of the spin off
  // the ball, a heavy touch as well: a ball taken high and knocked on comes
  // down without the spin of the pass, and on the grass it rolls with its
  // new speed (the spin it came with would otherwise drive it on).
  ball.spin = Vector3Scale(ball.spin, 0.2f);
  if (ball.pos.y < kBallRadius + 0.05f) {
    ball.spin.x = ball.vel.z / kBallRadius;
    ball.spin.z = -ball.vel.x / kBallRadius;
  }
  if (prevTeam >= 0 && prevTeam != p.team) emit(EventType::Possession, p.team, i);
}

void Match::touch(int i, TouchKind how) {
  int t = teamOf(i);
  if (lastTouch >= 0 && lastTouch != i) {
    if (teamOf(lastTouch) == t && lastKicker == lastTouch) assistFrom[i] = lastTouch;
    else if (teamOf(lastTouch) != t) assistFrom.fill(-1);
  }
  if (offsideArmed && t != offsideTeam) offsideArmed = false;
  lastTouch = i;
  lastTeam = t;
  lastBallTouchTime = simTime_;
  if (setPieceKicker_ >= 0 && i != setPieceKicker_) setPieceKicker_ = -1;  // the set piece played on
  ++touchCount_;
  // a penalty kick is completed once a player other than the defending
  // keeper plays the ball (the kicker included)
  if (penaltyKickLive_ && penaltyKicker >= 0 && i != keeperOf(other(teamOf(penaltyKicker)))) penaltyKickLive_ = false;
  // One Touch event a player and a step: the first touch says how (a
  // tackle that keeps the ball also brings it under control).
  for (const MatchEvent& e : events)
    if (e.type == EventType::Touch && e.player == i) return;
  emit(EventType::Touch, t, i, ball.speed(), -1, static_cast<int>(how));
}

void Match::collectOrDeflect() {
  if (owner >= 0) {
    MatchPlayer& p = players[owner];
    // a ball in the hands stays there until it is thrown, kicked or dropped
    // (the limits below are for a ball at the feet)
    if (p.body.holdingBall) return;
    float d = dist(p.body.pos, ballGround());
    // (a ball taken on the chest or the thigh stays his while it comes down
    // to his feet: as high as it can be taken below; the dribble does not
    // let it go up)
    if (d > 1.9f || p.body.act == Act::Fall || p.body.act == Act::Slide || ball.pos.y > controlHeight(p)) owner = -1;
    return;
  }
  // Loose ball: who can play it?
  int best = -1;
  float bestRatio = 1.0f;
  int rival = -1;
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    MatchPlayer& p = players[i];
    if (!p.active || p.touchCooldown > 0.0f || p.recover > 0.0f) continue;
    Act a = p.body.act;
    if (a == Act::Fall || a == Act::GetUp || a == Act::GkDive || a == Act::Slide || a == Act::Tackle) continue;
    if (p.keeper && inPenaltyArea(p.body.pos, -attackDir(p.team)) && ball.pos.y > 0.5f) continue;  // hands
    Vector3 pv3{p.body.vel.x, 0.0f, p.body.vel.y};
    float relSpeed = Vector3Length(Vector3Subtract(ball.vel, pv3));
    // a ball already going away from the player cannot be controlled
    Vector2 rv{ball.vel.x - p.body.vel.x, ball.vel.z - p.body.vel.y};
    Vector2 off{ball.pos.x - p.body.pos.x, ball.pos.z - p.body.pos.y};
    if (len(rv) > 5.0f && dot(rv, off) > 0.0f && len(off) > 0.25f) continue;
    float maxH = 0.95f;
    if (relSpeed < 19.0f) maxH = controlHeight(p);  // chest / thigh control
    if (std::min(ball.pos.y, prevBallPos.y) > maxH) continue;
    float reach = 0.55f + 0.22f * p.sk.agility + 0.12f * p.sk.control;
    Vector2 fp = footPoint(i);
    float d = segmentDistance(fp, ground(prevBallPos), ballGround());
    float d2 = segmentDistance(p.body.pos, ground(prevBallPos), ballGround());
    d = std::min(d, d2 + 0.12f);
    float ratio = d / reach;
    if (ratio < 1.0f) {
      if (best < 0 || ratio < bestRatio) {
        if (best >= 0 && teamOf(best) != p.team) rival = best;
        best = i;
        bestRatio = ratio;
      } else if (teamOf(best) != p.team) {
        rival = i;
      }
    }
  }
  if (best < 0) return;
  MatchPlayer& p = players[best];
  // 50/50 challenges.
  if (rival >= 0) {
    MatchPlayer& q = players[rival];
    float sp = 0.45f + 0.25f * (p.sk.strength - q.sk.strength) + 0.2f * (p.sk.control - q.sk.control) +
               0.15f * (bestRatio < 0.5f ? 1.0f : 0.0f);
    if (!chance(rng_, clampf(sp, 0.15f, 0.85f))) {
      std::swap(best, rival);
    }
    players[rival].touchCooldown = 0.3f;
  }
  MatchPlayer& w = players[best];
  Vector3 pv{w.body.vel.x, 0.0f, w.body.vel.y};
  float rel = Vector3Length(Vector3Subtract(ball.vel, pv));
  // The player a pass was meant for reads it and sets his body: he cushions a
  // firm pass that an unexpected ball (an interception, a deflection) would
  // bounce off.
  bool expected = passPending && passTeam == w.team && passReceiver == best;
  float ratio = rel / (16.0f + 16.0f * w.sk.control + (expected ? 4.0f : 0.0f));
  float diff = ratio * std::sqrt(ratio) + (std::min(ball.pos.y, prevBallPos.y) > 0.7f ? 0.1f : 0.0f);
  if (cfg_.humanTeam == w.team && controlled_ == best) diff *= 0.85f;
  float success = clampf(1.12f - diff, 0.12f, 0.985f);
  float roll = static_cast<float>(rng_.uniform());
  (void)p;
  if (roll < success) {
    giveBall(best, true);
  } else if (roll < success + 0.5f * (1.0f - success)) {
    giveBall(best, false);  // controlled but heavy
  } else {
    // deflection off the shin / body
    checkOffsideOnTouch(best);
    if (phase_ != Phase::Play) return;
    touch(best, TouchKind::Deflect);
    Vector2 away = norm(Vector2{ball.pos.x - w.body.pos.x, ball.pos.z - w.body.pos.y});
    if (len(away) < 0.1f) away = fromAngle(w.body.facing);
    float s = rel * (0.25f + 0.25f * static_cast<float>(rng_.uniform()));
    Vector2 side = perp(away);
    float sd = frand(rng_, -0.6f, 0.6f);
    ball.vel = Vector3{away.x * s + side.x * s * sd, std::fabs(ball.vel.y) * 0.3f + frand(rng_, 0.0f, 1.5f),
                       away.y * s + side.y * s * sd};
    ball.spin = Vector3Scale(ball.spin, 0.25f);  // the shin takes most of the spin off it
    ball.onGround = false;
    w.touchCooldown = 0.35f;
    shotInFlight = false;
    passPending = false;
  }
}

void Match::bodyBlocks() {
  float bs = ball.speed();
  if (bs < 3.5f) return;
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    MatchPlayer& p = players[i];
    if (!p.active || i == owner || p.touchCooldown > 0.0f) continue;
    if (i == lastKicker && simTime_ - lastBallTouchTime < 0.35f) continue;
    const Body& b = p.body;
    float h = b.height;
    if (b.act == Act::Slide || b.act == Act::Fall) h = 0.45f;
    if (ball.pos.y > h + 0.05f) continue;
    float tPath = 1.0f;
    Vector3 axisLo{b.pos.x, 0.0f, b.pos.y}, axisHi{b.pos.x, h, b.pos.y};
    float r = 0.27f + kBallRadius;
    if (b.act == Act::Slide) r = 0.5f;
    if (segmentSegmentDistance(prevBallPos, ball.pos, axisLo, axisHi, &tPath, nullptr) > r) continue;
    Vector3 hitPos = Vector3Lerp(prevBallPos, ball.pos, tPath);
    ball.pos = hitPos;
    Vector2 d{ball.pos.x - b.pos.x, ball.pos.z - b.pos.y};
    float dl = len(d);
    Vector2 n = dl > 1e-4f ? Vector2{d.x / dl, d.y / dl} : fromAngle(b.facing);
    Vector2 v{ball.vel.x - b.vel.x, ball.vel.z - b.vel.y};
    float vn = dot(v, n);
    if (vn >= 0.0f) continue;
    v = Vector2{v.x - 1.35f * vn * n.x, v.y - 1.35f * vn * n.y};
    float damp = 0.55f;
    ball.vel = Vector3{v.x * damp + b.vel.x, ball.vel.y * 0.5f, v.y * damp + b.vel.y};
    ball.pos.x = b.pos.x + n.x * (r + 0.01f);
    ball.pos.z = b.pos.y + n.y * (r + 0.01f);
    // (some spin off the body, never more than the speed it leaves with can
    // carry: a ball dropping dead off a shin does not kick on when it lands)
    const float spun = std::min(1.0f, Vector3Length(ball.vel) / 4.0f);
    ball.spin = Vector3{frand(rng_, -8, 8) * spun, frand(rng_, -6, 6) * spun, frand(rng_, -8, 8) * spun};
    bool block = shotInFlight && shotTeam != p.team;
    checkOffsideOnTouch(i);
    if (phase_ != Phase::Play) return;
    touch(i, block ? TouchKind::Block : TouchKind::Deflect);
    p.touchCooldown = 0.25f;
    if (block) {
      emit(EventType::Block, p.team, i, bs);
      shotInFlight = false;
    }
    passPending = false;
    return;
  }
}

void Match::keeperHands(int i) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  if (b.holdingBall || owner == i) return;
  if (!inPenaltyArea(ground(ball.pos), -attackDir(p.team))) return;
  if (p.touchCooldown > 0.0f) return;
  // back-pass rule: no hands after a deliberate kick by a teammate
  if (lastTeam == p.team && lastKicker == lastTouch && lastKickType != KickType::Header &&
      lastKickType != KickType::ThrowShort && lastKickType != KickType::ThrowLong)
    return;
  // Hands envelope.
  Vector3 hands;
  float reach;
  if (b.act == Act::GkDive) {
    hands = dive::hands(b);
    reach = dive::handReach(p.sk);
  } else {
    float jump = b.act == Act::GkCatch ? 0.35f + 0.4f * p.sk.jumping : 0.0f;
    float y = clampf(ball.pos.y, 0.2f, 1.9f + jump);
    hands = Vector3{b.pos.x, y, b.pos.y};
    reach = 0.62f + 0.12f * p.sk.gkHandling;
    if (ball.pos.y > 2.0f + jump + 0.4f) return;
  }
  // swept test: the ball path during this step against the arms
  Vector3 shoulder{b.pos.x, b.act == Act::GkDive ? hands.y : 0.15f, b.pos.y};
  Vector3 top = b.act == Act::GkDive ? hands : Vector3{b.pos.x, hands.y + 0.25f, b.pos.y};
  if (b.act != Act::GkDive) shoulder.y = std::min(0.15f, top.y);
  float d = segmentSegmentDistance(prevBallPos, ball.pos, shoulder, top);
  if (d > reach) return;
  float sp = ball.speed();
  bool shot = shotInFlight && shotTeam != p.team;
  // Catch or parry.
  float catchChance = 1.02f - sp / (34.0f + 12.0f * p.sk.gkHandling) + 0.18f * p.sk.gkHandling;
  if (b.act == Act::GkDive) catchChance -= 0.28f;
  if (sp < 6.0f) catchChance = 0.98f;
  catchChance = clampf(catchChance, 0.08f, 0.98f);
  checkOffsideOnTouch(i);
  if (phase_ != Phase::Play) return;
  if (chance(rng_, catchChance)) {
    owner = i;
    touch(i, shot ? TouchKind::Save : TouchKind::Catch);
    b.holdingBall = true;
    // the hands take the ball where it is and bring it to the chest
    b.pickedUp = false;
    b.holdTime = 0.0f;
    b.holdFrom = hold::toLocal(b, ball.pos, hold::bodyScale(b.height));
    if (b.act != Act::GkDive) {
      b.act = Act::GkHold;
      b.actTime = 0.0f;
    }
    p.aiThink = 0.0f;
    ball.vel = Vector3{0, 0, 0};
    ball.spin = Vector3{0, 0, 0};
    if (passPending) passPending = false;
    passReceiver = -1;
    if (shot) {
      stats.team[p.team].saves++;
      emit(EventType::Save, p.team, i, sp, -1, 0);  // caught
    }
    shotInFlight = false;
  } else {
    touch(i, shot ? TouchKind::Save : TouchKind::Parry);
    p.touchCooldown = 0.4f;
    int ownEnd = -attackDir(p.team);
    float end = static_cast<float>(ownEnd);
    // A shot close to the goal that is high or near a post is often only
    // fingertipped: it keeps going and leaves over the bar or round the post
    // (corner kick). Otherwise the parry goes away from the goal, to the side.
    float toLine = std::fabs(end * kHalfLength - ball.pos.x);
    bool high = ball.pos.y > 1.3f;
    bool wide = std::fabs(ball.pos.z) > kGoalHalfWidth - 1.6f;
    float tipChance = 0.0f;
    if (shot && ball.vel.x * end > 3.0f && toLine < 7.0f && (high || wide)) tipChance = high && wide ? 0.6f : 0.45f;
    if (chance(rng_, tipChance)) {
      float vx = end * std::max(5.0f, sp * frand(rng_, 0.3f, 0.45f));
      float t = std::max(0.1f, (toLine + 0.4f) / std::fabs(vx));
      Vector3 v{vx, 0.0f, ball.vel.z * 0.3f};
      if (high) {  // over the bar: clear it at the goal line
        v.y = clampf((kGoalHeight + 0.45f - ball.pos.y + 0.5f * kGravity * t * t) / t, 2.0f, 14.0f);
      } else {  // round the nearer post
        float side = ball.pos.z >= 0.0f ? 1.0f : -1.0f;
        v.z = side * clampf((kGoalHalfWidth + 0.6f - std::fabs(ball.pos.z)) / t + 1.0f, 2.0f, 14.0f);
        v.y = frand(rng_, 0.5f, 2.0f);
      }
      ball.vel = v;
    } else {
      Vector2 out{-end, ball.pos.z >= b.pos.y ? 0.8f : -0.8f};
      out = norm(out);
      float s = sp * frand(rng_, 0.25f, 0.45f);
      ball.vel = Vector3{out.x * s, std::max(1.0f, std::fabs(ball.vel.y) * 0.4f + frand(rng_, 0.5f, 3.0f)), out.y * s};
    }
    ball.spin = Vector3{frand(rng_, -10, 10), frand(rng_, -10, 10), frand(rng_, -10, 10)};
    ball.onGround = false;
    passPending = false;
    if (shot) {
      stats.team[p.team].saves++;
      emit(EventType::Save, p.team, i, sp, -1, 1);  // parried
    }
    shotInFlight = false;
  }
}

void Match::tackleContacts(int i) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  if (p.kickReleased) return;  // this tackle already resolved
  bool slide = b.act == Act::Slide;
  float t = b.actTime;
  if (slide ? (t < 0.05f || t > 0.65f) : (t < 0.10f || t > 0.34f)) return;
  Vector2 foot{b.pos.x + b.actDir.x * (slide ? 0.9f : 0.62f), b.pos.y + b.actDir.y * (slide ? 0.9f : 0.62f)};
  float reach = slide ? 0.75f : 0.55f + 0.15f * p.sk.tackling;
  Vector2 bp = ballGround();
  // a ball held in the keeper's hands cannot be tackled away
  bool held = owner >= 0 && players[owner].body.holdingBall;
  bool ballHit = !held && dist(foot, bp) < reach && ball.pos.y < 0.6f;
  int victim = -1;
  float victimDist = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = first(other(p.team)) + k;
    const MatchPlayer& q = players[j];
    if (!q.active) continue;
    float d = std::min(dist(foot, q.body.pos), dist(b.pos, q.body.pos));
    if (d < victimDist) {
      victimDist = d;
      victim = j;
    }
  }
  bool hitsPlayer = victim >= 0 && victimDist < (slide ? 0.75f : 0.62f);
  if (!ballHit && !hitsPlayer) return;
  p.kickReleased = true;  // resolved (reused flag)
  MatchPlayer* v = victim >= 0 ? &players[victim] : nullptr;
  bool fromBehind = false;
  if (v) {
    Vector2 toTackler{b.pos.x - v->body.pos.x, b.pos.y - v->body.pos.y};
    fromBehind = dot(norm(toTackler), fromAngle(v->body.facing)) < -0.45f;
  }
  bool carrierVictim = v && (owner == victim || dist(v->body.pos, bp) < 1.6f);
  if (ballHit) {
    // Won the ball. Clean standing tackles may keep it.
    bool keep = !slide && chance(rng_, 0.25f + 0.5f * p.sk.tackling - 0.25f * (v ? v->sk.strength : 0.5f));
    float success = 0.55f + 0.4f * p.sk.tackling - (v && owner == victim ? 0.35f * v->sk.dribbling : 0.0f);
    if (owner >= 0 && owner != i && !chance(rng_, clampf(success, 0.2f, 0.92f))) {
      // the carrier rides the challenge (touched by it: a step off his stride)
      if (v) {
        v->recover = std::max(v->recover, 0.15f);
        if (hitsPlayer) {
          knock(victim, i, slide ? 0.10f : 0.25f, 0.1f);
          takeContact(victim, 2.0f);
        }
      }
      return;
    }
    if (owner >= 0 && owner != i) owner = -1;
    touch(i, TouchKind::Tackle);
    stats.team[p.team].tacklesWon++;
    if (keep) {
      giveBall(i, true);
    } else {
      Vector2 dir = b.actDir;
      float s = slide ? frand(rng_, 5.0f, 9.0f) : frand(rng_, 3.0f, 6.0f);
      float sideJ = frand(rng_, -0.5f, 0.5f);
      Vector2 sd = perp(dir);
      ball.vel = Vector3{dir.x * s + sd.x * s * sideJ, frand(rng_, 0.0f, 1.2f), dir.y * s + sd.y * s * sideJ};
      ball.spin = Vector3Scale(ball.spin, 0.2f);  // poked away: not the carrier's roll any more
      ball.onGround = ball.vel.y < 0.05f;
      p.touchCooldown = 0.2f;
    }
    // Late contact with the player after winning the ball (rarely called).
    // (a slide takes the legs, low; a standing tackle the shins)
    const float low = slide ? 0.10f : 0.25f;
    if (hitsPlayer && slide && fromBehind && carrierVictim && chance(rng_, 0.25f)) {
      const float severity = 0.55f + 0.4f * static_cast<float>(rng_.uniform());
      knock(victim, i, low, 1.0f);
      takeContact(victim, stagger::kFoulFooting, false, 0.9f + 0.6f * severity);
      callFoul(i, victim, severity, false, b.pos);
    } else if (hitsPlayer && carrierVictim && v) {
      // the ball won and the man with it: the legs taken by a slide he goes
      // down nearly always, caught by a standing tackle he stumbles on
      knock(victim, i, low, slide ? 0.7f : 0.3f);
      takeContact(victim, slide ? 1.0f : 1.2f);
      v->recover = std::max(v->recover, 0.35f);
    }
    return;
  }
  // Player hit without the ball.
  if (!carrierVictim || !v) return;
  float pFoul = slide ? 0.82f : 0.55f;
  if (fromBehind) pFoul = std::min(0.97f, pFoul * 1.4f);
  pFoul *= 0.75f + 0.5f * p.sk.aggression;
  if (!chance(rng_, clampf(pFoul, 0.05f, 0.97f))) {
    // contact not penalised: the carrier stumbles and plays on
    knock(victim, i, slide ? 0.10f : 0.25f, 0.2f);
    takeContact(victim, 1.4f);
    v->recover = std::max(v->recover, 0.25f);
    return;
  }
  float severity = static_cast<float>(rng_.uniform()) * (slide ? 1.0f : 0.6f) + (fromBehind ? 0.35f : 0.0f) +
                   0.15f * p.sk.aggression;
  knock(victim, i, slide ? 0.10f : 0.25f, 0.3f + 0.7f * severity);
  takeContact(victim, stagger::kFoulFooting, false, 0.9f + 0.6f * severity);
  callFoul(i, victim, severity, false, v->body.pos);
}

void Match::knock(int victim, int by, float height, float force, float closing) {
  Body& v = players[victim].body;
  const Body& o = players[by].body;
  // the way he is pushed: away from the other, and the way the other was going
  Vector2 d{v.pos.x - o.pos.x, v.pos.y - o.pos.y};
  float dl = len(d);
  Vector2 n = dl > 1e-3f ? Vector2{d.x / dl, d.y / dl} : fromAngle(o.facing);
  float os = len(o.vel);
  if (os > 0.5f) n = norm(Vector2{n.x + 0.6f * o.vel.x / os, n.y + 0.6f * o.vel.y / os});
  if (closing < 0.0f) closing = std::max(0.0f, dot(Vector2{o.vel.x - v.vel.x, o.vel.y - v.vel.y}, n));
  // the heavier gives the lighter more; a firm body gives way less
  float share = o.mass / std::max(1.0f, o.mass + v.mass);
  float dv = (1.2f * share * closing + force) * (1.0f - 0.35f * clampf(v.firm, 0.0f, 1.0f));
  dv = clampf(dv, 0.3f, 4.5f);
  v.hitPush = Vector2{n.x * dv, n.y * dv};
  v.hitHeight = clampf(height, 0.0f, 1.0f);
  v.hitAge = 0.0f;
  v.stumble = 0.0f;
}

bool Match::takeContact(int i, float ease, bool moved, float duration) {
  MatchPlayer& p = players[i];
  Body& b = p.body;
  // (down already, or diving: the ground has him)
  if (b.act == Act::Fall || b.act == Act::GetUp || b.act == Act::Slide || b.act == Act::GkDive) return b.act == Act::Fall;
  const float load = stagger::load(b), hold = ease * stagger::footing(p.sk, p.energy);
  if (load >= hold && !b.holdingBall) {
    fall::start(b, duration, moved);
    p.kickPending = false;
    return true;
  }
  // a brush takes nothing from him; near what he can stand, nearly all of it
  const float share = clampf((load / hold - 0.2f) / 0.75f, 0.0f, 1.0f);
  stagger::start(b, share, moved);
  if (share > 0.25f) p.recover = std::max(p.recover, 0.42f * share);
  return false;
}

// At a stoppage whoever is short of breath and has nowhere to go gets it
// back: bent over with the hands on the knees, or standing with them on the
// hips. Up again as soon as there is something to do.
void Match::catchBreath() {
  // (until the taker is at the ball, and nothing else is going on)
  const bool pause = (phase_ == Phase::Restart || phase_ == Phase::Kickoff) && ceremony_.kind == CeremonyKind::None && !restart.ready &&
                     (restart.stage == PrepStage::None || restart.stage < PrepStage::Signal);
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    MatchPlayer& p = players[i];
    Body& b = p.body;
    const bool wanted = len(commands[i].move) > 0.15f || commands[i].kick;
    if (p.resting) {
      const bool done = b.act != Act::React || b.actTime >= b.actDur;
      // (the last of it is him straightening up)
      if (!done && (!pause || wanted)) b.actDur = std::min(b.actDur, b.actTime + (wanted ? 0.2f : 0.45f));
      if (done) {
        p.resting = false;
        p.still = -4.0f;  // (not again at once)
      }
      continue;
    }
    if (!pause || wanted || p.keeper || i == controlled_ || i == restart.taker || b.act != Act::None || !canStartAction(p) ||
        b.holdingBall || b.tired < MatchPlayer::kRestTired)
      continue;
    bool wall = false;
    for (int w = 0; w < restart.wallCount; ++w) wall = wall || restart.wall[w] == i;
    // (each in his own time)
    if (wall || p.still < 0.7f + 0.23f * static_cast<float>((i * 7) % 11)) continue;
    // (some bend over sooner than others)
    const bool bent = b.tired > MatchPlayer::kBentTired * ((i * 5) % 3 == 0 ? 0.6f : 1.0f);
    gesture(i, bent ? Gesture::Winded : Gesture::HandsOnHips, 3.0f + 0.2f * static_cast<float>((i * 3) % 7), Vector2{0.0f, 0.0f});
    p.resting = true;
  }
}

// Two opponents running side by side for the ball lean on each other,
// shoulder to shoulder, and the one with more weight behind it pushes the
// other off his line.
void Match::shoulderDuels() {
  constexpr float kBeside = 1.0f, kAbreast = 0.45f;  // m apart; m one is ahead of the other
  constexpr float kShoulder = 0.245f, kShoulderUp = 1.35f;  // m, of the 1.80 m figure: from the middle to the side, off the grass
  constexpr float kPush = 1.5f;                      // m/s^2 at most
  std::array<float, 2 * kPlayersPerTeam> lean{};
  auto running = [&](const MatchPlayer& p) {
    const Act a = p.body.act;
    return p.active && !p.body.holdingBall && len(p.body.vel) > 2.2f && a != Act::Fall && a != Act::GetUp && a != Act::Slide &&
           a != Act::GkDive;
  };
  if (phase_ == Phase::Play) {
    const Vector2 bp = ballGround();
    for (int i = 0; i < kPlayersPerTeam; ++i) {
      MatchPlayer& a = players[i];
      if (!running(a) || dist(a.body.pos, bp) > 4.5f) continue;
      for (int j = kPlayersPerTeam; j < 2 * kPlayersPerTeam; ++j) {
        MatchPlayer& b = players[j];
        if (!running(b)) continue;
        const Vector2 d{b.body.pos.x - a.body.pos.x, b.body.pos.y - a.body.pos.y};
        const float gap = len(d);
        if (gap > kBeside || gap < 0.3f) continue;
        const Vector2 va = norm(a.body.vel), vb = norm(b.body.vel);
        if (dot(va, vb) < 0.8f) continue;
        if (std::fabs(dot(d, norm(Vector2{va.x + vb.x, va.y + vb.y}))) > kAbreast) continue;
        const float u = clampf((kBeside - gap) / (kBeside - 2.0f * kPlayerRadius), 0.0f, 1.0f), close = u * u * (3.0f - 2.0f * u);
        // the shoulders meet half way between them
        const float hs = 0.5f * (hold::bodyScale(a.body.height) + hold::bodyScale(b.body.height));
        const float touch = std::asin(clampf(0.5f * (gap - 2.0f * kShoulder * hs) / (kShoulderUp * hs), 0.0f, 0.16f));
        const float aLeft = d.x * std::sin(a.body.facing) - d.y * std::cos(a.body.facing);
        const float bLeft = -(d.x * std::sin(b.body.facing) - d.y * std::cos(b.body.facing));
        if (close * touch > std::fabs(lean[i])) lean[i] = (aLeft > 0.0f ? 1.0f : -1.0f) * close * touch;
        if (close * touch > std::fabs(lean[j])) lean[j] = (bLeft > 0.0f ? 1.0f : -1.0f) * close * touch;
        // who gives way
        const float wa = a.body.mass * (0.6f + 0.8f * a.body.firm), wb = b.body.mass * (0.6f + 0.8f * b.body.firm);
        const float push = clampf(4.0f * (wa - wb) / (wa + wb), -1.0f, 1.0f) * kPush * close * kDt;
        a.body.vel = Vector2{a.body.vel.x + d.x / gap * push, a.body.vel.y + d.y / gap * push};
        b.body.vel = Vector2{b.body.vel.x + d.x / gap * push, b.body.vel.y + d.y / gap * push};
      }
    }
  }
  for (size_t i = 0; i < lean.size(); ++i) {
    float& j = players[i].body.jostle;
    j += clampf(lean[i] - j, -0.6f * kDt, 0.6f * kDt);
  }
}

void Match::playerCollisions() {
  int n = static_cast<int>(players.size());
  for (int i = 0; i < n; ++i) {
    MatchPlayer& a = players[i];
    if (!a.active && !a.leaving) continue;
    for (int j = i + 1; j < n; ++j) {
      MatchPlayer& b = players[j];
      // (one who is walking off is out of the match, not out of the way)
      if (!(a.active && b.active) && !(a.active && b.leaving) && !(a.leaving && b.active)) continue;
      Vector2 d{b.body.pos.x - a.body.pos.x, b.body.pos.y - a.body.pos.y};
      float dl = len(d);
      float minD = 2.0f * kPlayerRadius;
      bool groundA = a.body.act == Act::Fall || a.body.act == Act::Slide;
      bool groundB = b.body.act == Act::Fall || b.body.act == Act::Slide;
      if (groundA || groundB) minD = 0.5f;
      if (const float near = sceneGap(i, j); near > 0.0f) minD = near;  // (in each other's arms, or by the shirt)
      if (dl >= minD || dl < 1e-5f) continue;
      Vector2 nrm{d.x / dl, d.y / dl};
      float pen = minD - dl;
      float ma = 0.6f + 0.8f * a.sk.strength, mb = 0.6f + 0.8f * b.sk.strength;
      if (a.keeper && a.body.holdingBall) ma *= 3.0f;
      if (b.keeper && b.body.holdingBall) mb *= 3.0f;
      float wa = mb / (ma + mb), wb = ma / (ma + mb);
      // a player lying on the grass is not shoved along it by one on his
      // feet: that one goes round him
      const bool downA = a.body.act == Act::Fall, downB = b.body.act == Act::Fall;
      if (downA != downB) {
        wa = downA ? 0.0f : 1.0f;
        wb = 1.0f - wa;
      }
      if (a.active != b.active) {  // (nobody shoves him: he goes round them, updateLeaving)
        wa = a.active ? 1.0f : 0.0f;
        wb = 1.0f - wa;
      }
      // during a restart nobody is pushed into the area he must keep out of:
      // the other player takes the whole correction
      if (zoneRestart) {
        bool lockA = zones::wouldEnter(*this, i, Vector2{a.body.pos.x - nrm.x * pen * wa, a.body.pos.y - nrm.y * pen * wa});
        bool lockB = zones::wouldEnter(*this, j, Vector2{b.body.pos.x + nrm.x * pen * wb, b.body.pos.y + nrm.y * pen * wb});
        if (lockA != lockB) {
          wa = lockA ? 0.0f : 1.0f;
          wb = 1.0f - wa;
        }
      }
      a.body.pos = Vector2{a.body.pos.x - nrm.x * pen * wa, a.body.pos.y - nrm.y * pen * wa};
      b.body.pos = Vector2{b.body.pos.x + nrm.x * pen * wb, b.body.pos.y + nrm.y * pen * wb};
      Vector2 rv{b.body.vel.x - a.body.vel.x, b.body.vel.y - a.body.vel.y};
      float vn = dot(rv, nrm);
      // opponents running into each other in play: both shaken by it (how
      // hard and from where; not again while the last knock is still fresh)
      bool shakenA = false, shakenB = false;
      if (!groundA && !groundB && -vn > 1.8f && a.team != b.team && phase_ == Phase::Play && a.active && b.active) {
        if (a.body.hitAge > 0.4f) knock(i, j, 0.65f, 0.0f, -vn), shakenA = true;
        if (b.body.hitAge > 0.4f) knock(j, i, 0.65f, 0.0f, -vn), shakenB = true;
      }
      if (vn < 0.0f) {
        a.body.vel = Vector2{a.body.vel.x + nrm.x * vn * wa, a.body.vel.y + nrm.y * vn * wa};
        b.body.vel = Vector2{b.body.vel.x - nrm.x * vn * wb, b.body.vel.y - nrm.y * vn * wb};
      }
      // Shoulder challenge on the ball carrier.
      if (phase_ == Phase::Play && a.team != b.team && -vn > 2.5f && (owner == i || owner == j) &&
          !players[owner].body.holdingBall) {
        int carrier = owner;
        int other = carrier == i ? j : i;
        MatchPlayer& c = players[carrier];
        MatchPlayer& o = players[other];
        float lose = 0.25f + 0.35f * (o.sk.strength - c.sk.balance) + 0.04f * (-vn - 2.5f);
        if (chance(rng_, clampf(lose, 0.05f, 0.6f) * kDt * 20.0f)) {
          owner = -1;
          c.recover = 0.35f;
          c.touchCooldown = 0.3f;
          Vector2 push = carrier == i ? Vector2{-nrm.x, -nrm.y} : nrm;
          ball.vel = Vector3{ball.vel.x * 0.5f + push.x * 1.5f, 0.0f, ball.vel.z * 0.5f + push.y * 1.5f};
          // knocked off his feet: it rolls with its new speed, not with the
          // roll of the dribble (that spin would drive it on again)
          ball.spin = Vector3{ball.vel.z / kBallRadius, 0.0f, -ball.vel.x / kBallRadius};
          Vector2 toO{o.body.pos.x - c.body.pos.x, o.body.pos.y - c.body.pos.y};
          bool behind = dot(norm(toO), fromAngle(c.body.facing)) < -0.5f;
          // shoulder to shoulder (from behind: in the back)
          knock(carrier, other, behind ? 0.70f : 0.80f, 0.4f, -vn);
          if (behind && chance(rng_, 0.45f)) {
            (carrier == i ? shakenA : shakenB) = false;
            takeContact(carrier, stagger::kFoulFooting, true);
            callFoul(other, carrier, 0.3f * static_cast<float>(rng_.uniform()), false, c.body.pos);
          } else {
            (carrier == i ? shakenA : shakenB) = true;
          }
        }
      }
      // (their momentum exchanged by now: off their stride, or down)
      if (shakenA) takeContact(i, 1.0f, true);
      if (shakenB) takeContact(j, 1.0f, true);
    }
  }
}

void Match::autoSwitch() {
  if (cfg_.humanTeam < 0) return;
  int t = cfg_.humanTeam;
  if (controlled_ < 0 || !players[controlled_].active) {
    controlled_ = -1;
    requestSwitch();
  }
  if ((phase_ == Phase::Restart || phase_ == Phase::Kickoff) && restart.team == t && restart.taker >= 0) {
    controlled_ = restart.taker;
    return;
  }
  if (owner >= 0 && teamOf(owner) == t && owner != controlled_) {
    if (!players[owner].keeper || players[owner].body.holdingBall) controlled_ = owner;
  }
  // after a keeper distributes, the human goes back to an outfield player
  if (controlled_ >= 0 && players[controlled_].keeper && owner != controlled_) requestSwitch();
}

}  // namespace rsf::match
