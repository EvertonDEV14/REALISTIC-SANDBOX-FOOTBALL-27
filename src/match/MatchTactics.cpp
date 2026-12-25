// Tactics changed during the match (shape, positions, roles) and
// substitutions (Law 3: at a stoppage, the player off by the nearest point
// of the boundary line, the substitute on at the halfway line).
#include <algorithm>
#include <utility>
#include <vector>

#include "match/Match.hpp"
#include "match/Traffic.hpp"

namespace rsf::match {

const char* subCheckMessage(SubCheck c) {
  switch (c) {
    case SubCheck::Ok: return "";
    case SubCheck::Finished: return "A partida terminou.";
    case SubCheck::NotOnPitch: return "Esse jogador não está em campo.";
    case SubCheck::BenchInvalid: return "Esse reserva não pode entrar.";
    case SubCheck::NoneLeft: return "As 5 substituições já foram feitas.";
    case SubCheck::NoStopsLeft: return "As 3 paradas para substituições já foram usadas.";
    case SubCheck::Pending: return "Já há uma substituição pedida com esse jogador.";
  }
  return "";
}

// ---------------------------------------------------------------------------
// Shape, positions and roles
// ---------------------------------------------------------------------------
void Match::initTactics(int t) {
  TeamState& ts = teams[t];
  for (int s = 0; s < 11; ++s) {
    const FormationSlot& fs = ts.formation->slots[static_cast<size_t>(s)];
    ts.shape[static_cast<size_t>(s)] = Vector2{fs.x, fs.y};
    ts.slotPos[static_cast<size_t>(s)] = fs.pos;
    ts.roles[static_cast<size_t>(s)] = naturalRole(fs.pos);
  }
  ts.shapeEdited = false;
}

void Match::syncRoles(int t) {
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    MatchPlayer& p = players[first(t) + k];
    p.role = p.keeper ? Pos::GK : teams[t].slotPos[static_cast<size_t>(p.slot)];
  }
}

RoleTuning Match::tuningOf(int i) const {
  const MatchPlayer& p = players[i];
  const TeamState& ts = teams[p.team];
  if (p.keeper) return roleTuning(Pos::GK, ts.slotPos[0] == Pos::GK ? ts.roles[0] : PlayerRole::Keeper);
  auto s = static_cast<size_t>(p.slot);
  return roleTuning(ts.slotPos[s], ts.roles[s]);
}

int Match::playerInSlot(int team, int slot) const {
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = first(team) + k;
    const MatchPlayer& p = players[i];
    if (p.slot != slot) continue;
    if (p.active || (p.leaving && p.subBench >= 0)) return i;
  }
  return -1;
}

std::array<bool, 11> Match::usedSlots(int team) const {
  std::array<bool, 11> used{};
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& p = players[first(team) + k];
    if (p.keeper && p.active) continue;  // whoever is in goal plays no outfield slot
    if (p.active || (p.leaving && p.subBench >= 0)) used[static_cast<size_t>(p.slot)] = true;
  }
  used[0] = false;
  return used;
}

bool Match::resolveSlotSpot(int team, int slot, Vector2 want, Vector2* out) const {
  return resolveSpot(teams[team & 1].shape, usedSlots(team & 1), slot, want, out);
}

bool Match::moveSlot(int team, int slot, Vector2 want) {
  team &= 1;
  Vector2 spot;
  if (!resolveSlotSpot(team, slot, want, &spot)) return false;
  TeamState& ts = teams[team];
  auto s = static_cast<size_t>(slot);
  Pos before = posForSpot(ts.shape[s]);
  Pos after = posForSpot(spot);
  ts.shape[s] = spot;
  if (after != before) {
    // taken to another zone of the pitch: it is played as that position now
    ts.slotPos[s] = after;
    if (!roleFits(after, ts.roles[s])) ts.roles[s] = naturalRole(after);
  }
  ts.shapeEdited = true;
  syncRoles(team);
  return true;
}

bool Match::setSlotRole(int team, int slot, PlayerRole role) {
  team &= 1;
  if (slot < 0 || slot >= 11) return false;
  TeamState& ts = teams[team];
  if (!roleFits(ts.slotPos[static_cast<size_t>(slot)], role)) return false;
  ts.roles[static_cast<size_t>(slot)] = role;
  return true;
}

void Match::setFormation(int team, const Formation& f) {
  team &= 1;
  TeamState& ts = teams[team];
  ts.formation = &formationById(f.id);
  initTactics(team);
  // The goalkeeper keeps the goal; the others get the outfield slots that
  // suit them best (a substitute walking on inherits the slot of the man he replaces).
  std::vector<int> outfield;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = first(team) + k;
    MatchPlayer& p = players[i];
    bool playing = p.active || (p.leaving && p.subBench >= 0);
    if (!playing) continue;
    if (p.keeper && p.active) p.slot = 0;
    else outfield.push_back(i);
  }
  const int rows = static_cast<int>(outfield.size());
  if (rows > 0 && rows <= 10) {
    std::vector<std::vector<int>> cost(static_cast<size_t>(rows), std::vector<int>(10));
    for (int r = 0; r < rows; ++r) {
      const Player& info = players[outfield[static_cast<size_t>(r)]].info;
      for (int c = 0; c < 10; ++c) {
        Pos pos = ts.slotPos[static_cast<size_t>(c + 1)];
        cost[static_cast<size_t>(r)][static_cast<size_t>(c)] = 400 - (ratingInSlot(info, pos) * 4 + (info.playsAt(pos) ? 2 : 0));
      }
    }
    std::vector<int> assign = minCostAssignment(cost, rows, 10);
    for (int r = 0; r < rows; ++r)
      if (assign[static_cast<size_t>(r)] >= 0) players[outfield[static_cast<size_t>(r)]].slot = assign[static_cast<size_t>(r)] + 1;
  }
  syncRoles(team);
}

bool Match::swapSlots(int team, int a, int b) {
  team &= 1;
  if (a == b || a < 1 || a >= 11 || b < 1 || b >= 11) return false;
  int pa = playerInSlot(team, a), pb = playerInSlot(team, b);
  if ((pa >= 0 && players[pa].keeper && players[pa].active) || (pb >= 0 && players[pb].keeper && players[pb].active)) return false;
  if (pa < 0 && pb < 0) return false;
  if (pa >= 0) players[pa].slot = b;
  if (pb >= 0) players[pb].slot = a;
  syncRoles(team);
  return true;
}

bool Match::swapKeeper(int team, int slot) {
  team &= 1;
  if (slot < 1 || slot >= 11) return false;
  int k = keeperOf(team), o = playerInSlot(team, slot);
  if (k < 0 || o < 0 || o == k) return false;
  MatchPlayer& kp = players[k];
  MatchPlayer& op = players[o];
  if (!op.active || op.leaving || op.keeper) return false;
  // the ball in his hands, or a restart one of them is taking: not now
  if (kp.body.holdingBall || op.body.holdingBall) return false;
  if ((phase_ == Phase::Restart || phase_ == Phase::Kickoff) && (restart.taker == k || restart.taker == o)) return false;
  kp.keeper = false;
  kp.slot = slot;
  op.keeper = true;
  op.slot = 0;
  if (kp.body.act == Act::GkHold) kp.body.act = Act::None;
  syncRoles(team);
  return true;
}

// ---------------------------------------------------------------------------
// Substitutions
// ---------------------------------------------------------------------------
int Match::subsLeft(int team) const {
  team &= 1;
  int pending = 0;
  for (const PendingSub& s : pendingSubs_) pending += s.team == team ? 1 : 0;
  return std::max(0, kMaxSubstitutions - teams[team].subsMade - pending);
}

int Match::subStopsLeft(int team) const { return std::max(0, kMaxSubstitutionStops - teams[team & 1].subStops); }

bool Match::substitutionUnderway() const {
  for (const MatchPlayer& p : players)
    if (p.leaving) return true;
  return false;
}

SubCheck Match::checkSubstitution(int team, int out, int bench) const {
  if (phase_ == Phase::FullTime) return SubCheck::Finished;
  if (team != 0 && team != 1) return SubCheck::NotOnPitch;
  if (out < first(team) || out >= first(team) + kPlayersPerTeam) return SubCheck::NotOnPitch;
  const MatchPlayer& p = players[out];
  if (!p.active || p.leaving) return SubCheck::NotOnPitch;
  const TeamState& ts = teams[team];
  if (bench < 0 || bench >= static_cast<int>(ts.bench.size()) || ts.benchUsed[static_cast<size_t>(bench)])
    return SubCheck::BenchInvalid;
  bool teamPending = false;
  for (const PendingSub& s : pendingSubs_) {
    if (s.out == out || (s.team == team && s.bench == bench)) return SubCheck::Pending;
    teamPending = teamPending || (s.team == team && !s.started);
  }
  if (subsLeft(team) <= 0) return SubCheck::NoneLeft;
  // a new stoppage is needed unless this one is already counted, or another
  // substitution waits for the next one (they are made together)
  bool sharesStop = phase_ == Phase::HalfTime || ts.stopOpen || teamPending;
  if (!sharesStop && ts.subStops >= kMaxSubstitutionStops) return SubCheck::NoStopsLeft;
  return SubCheck::Ok;
}

SubCheck Match::requestSubstitution(int team, int out, int bench) {
  SubCheck c = checkSubstitution(team, out, bench);
  if (c != SubCheck::Ok) return c;
  if (phase_ == Phase::HalfTime) {
    bringOn(out, bench);  // in the dressing room: he starts the second half
    return SubCheck::Ok;
  }
  pendingSubs_.push_back(PendingSub{team, out, bench, false});
  return SubCheck::Ok;
}

bool Match::cancelSubstitution(int team, int out) {
  for (size_t k = 0; k < pendingSubs_.size(); ++k) {
    const PendingSub& s = pendingSubs_[k];
    if (s.team == team && s.out == out && !s.started) {
      pendingSubs_.erase(pendingSubs_.begin() + static_cast<std::ptrdiff_t>(k));
      return true;
    }
  }
  return false;
}

bool Match::subsMayStart() const {
  if (phase_ != Phase::Restart && phase_ != Phase::Kickoff) return false;
  if (restart.stage == PrepStage::RunUp) return false;
  if (restart.kind == RestartKind::Penalty && restart.ready) return false;
  if (restart.taker >= 0 && players[restart.taker].kickPending) return false;
  return true;
}

void Match::updateSubstitutions() {
  if (phase_ == Phase::Play) teams[0].stopOpen = teams[1].stopOpen = false;
  if (cfg_.cpuSubstitutions) cpuSubstitutions();
  if (pendingSubs_.empty() || !subsMayStart()) return;
  for (PendingSub& s : pendingSubs_) {
    // the man about to take the restart is replaced at the next stoppage
    // (and nobody is taken off in the middle of a confrontation)
    if (s.started || s.out == restart.taker || clashing(s.out)) continue;
    startSubstitution(s);
  }
  // asked for a player who is no longer on the pitch (sent off meanwhile)
  pendingSubs_.erase(std::remove_if(pendingSubs_.begin(), pendingSubs_.end(),
                                    [&](const PendingSub& s) { return !s.started && !players[s.out].active; }),
                     pendingSubs_.end());
}

void Match::startSubstitution(PendingSub& s) {
  MatchPlayer& p = players[s.out];
  if (!p.active || p.leaving) return;
  TeamState& ts = teams[s.team];
  if (!ts.stopOpen) {
    ts.subStops++;
    ts.stopOpen = true;
  }
  s.started = true;
  p.active = false;
  p.leaving = true;
  p.subBench = s.bench;
  p.leaveTime = 0.0f;
  p.kickPending = false;
  p.body.holdingBall = false;
  p.body.act = Act::None;
  p.recover = 0.0f;
  p.exitTo = exitPoint(p.body.pos);
  if (owner == s.out) owner = -1;
  if (controlled_ == s.out) controlled_ = -1;  // autoSwitch picks another
  restart.ready = false;  // the restart waits until he is off and the substitute on
  loseTime(kSubstitutionStoppage, true);
}

// Off by the nearest point of the boundary line (never through a goal).
Vector2 Match::exitPoint(Vector2 pos) {
  float toTouch = kHalfWidth - std::fabs(pos.y);
  float toGoalLine = kHalfLength - std::fabs(pos.x);
  if (toTouch <= toGoalLine)
    return Vector2{clampf(pos.x, -kHalfLength + 2.0f, kHalfLength - 2.0f), (pos.y >= 0.0f ? 1.0f : -1.0f) * (kHalfWidth + 1.6f)};
  float z = pos.y;
  if (std::fabs(z) < kGoalHalfWidth + 2.5f) z = (z >= 0.0f ? 1.0f : -1.0f) * (kGoalHalfWidth + 2.5f);
  return Vector2{(pos.x >= 0.0f ? 1.0f : -1.0f) * (kHalfLength + 1.6f), z};
}

// A player sent off walks off the pitch (after `wait` seconds standing there,
// while the card is shown to him); nobody comes on for him.
void Match::sendOff(int i, float wait) {
  MatchPlayer& p = players[i];
  p.active = false;
  p.leaving = true;
  p.subBench = -1;
  p.leaveTime = 0.0f;
  p.leaveWait = wait;
  p.kickPending = false;
  p.body.holdingBall = false;
  p.recover = 0.0f;
  p.exitTo = exitPoint(p.body.pos);
  if (owner == i) owner = -1;
  if (controlled_ == i) controlled_ = -1;  // autoSwitch picks another
  // pending substitutions of his are void (updateSubstitutions drops them)
}

void Match::updateLeaving() {
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    MatchPlayer& p = players[i];
    if (!p.leaving) continue;
    Body& b = p.body;
    // a gesture he started (sent off: the reaction to the card) runs its course
    if (b.act == Act::Celebrate || b.act == Act::React || b.act == Act::Fall || b.act == Act::GetUp) {
      b.actTime += kDt;
      if (b.actTime >= b.actDur) {
        b.actDur = b.act == Act::Fall && fall::knockedDown(b) ? fall::kGetUp : 0.6f;
        b.act = b.act == Act::Fall ? Act::GetUp : Act::None;
        b.actTime = 0.0f;
      }
    } else if (b.act != Act::None) {
      b.act = Act::None;
    }
    // sent off: he stands there while the card is shown to him (never longer
    // than the ceremony that keeps him: without it he goes at once)
    if (p.leaveWait > 0.0f) {
      bool kept = ceremony_.kind == CeremonyKind::Card && ceremony_.actor == i;
      p.leaveWait = kept ? p.leaveWait - kDt : 0.0f;
      b.vel = Vector2{b.vel.x * (1.0f - 6.0f * kDt), b.vel.y * (1.0f - 6.0f * kDt)};
      b.pos = Vector2{b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
      float sp = len(b.vel);
      b.stride += sp * kDt / (1.05f + 0.10f * sp);
      b.turn = 0.0f;
      continue;
    }
    p.leaveTime += kDt;
    Vector2 d{p.exitTo.x - b.pos.x, p.exitTo.y - b.pos.y};
    float L = len(d);
    if (L < 0.35f || p.leaveTime > kLeaveTimeout) {
      if (p.subBench >= 0) bringOn(i, p.subBench);
      else p.leaving = false;  // off the pitch: no longer drawn
      continue;
    }
    // a jog, easing off over the last metres (sent off: a slow walk)
    Vector2 dir{d.x / L, d.y / L};
    float pace = p.subBench >= 0 ? std::min(kLeaveSpeed, 0.72f * p.maxSpeed()) : std::min(kSentOffSpeed, 0.5f * p.maxSpeed());
    float want = std::min(pace, std::max(1.3f, L * 1.5f));
    const Vector2 go = traffic::round(*this, i, b.pos, Vector2{dir.x * want, dir.y * want}, p.bend, -1, kDt);
    Vector2 dv{go.x - b.vel.x, go.y - b.vel.y};
    float maxDv = 4.5f * kDt, dvl = len(dv);
    if (dvl > maxDv) dv = Vector2{dv.x * maxDv / dvl, dv.y * maxDv / dvl};
    b.vel = Vector2{b.vel.x + dv.x, b.vel.y + dv.y};
    b.pos = Vector2{b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
    float sp = len(b.vel);
    if (sp > 0.3f) {
      float turn = clampf(wrapAngle(angleOf(b.vel) - b.facing), -6.0f * kDt, 6.0f * kDt);
      b.facing = wrapAngle(b.facing + turn);
      b.turn = turn / kDt;
    } else {
      b.turn = 0.0f;
    }
    b.stride += sp * kDt / (1.05f + 0.10f * sp);
    b.lookTurn *= 0.9f;
  }
}

void Match::bringOn(int i, int bench) {
  MatchPlayer& p = players[i];
  const int t = p.team;
  TeamState& ts = teams[t];
  const Player& in = ts.bench[static_cast<size_t>(bench)];
  SubRecord rec;
  rec.team = t;
  rec.player = i;
  rec.halfTime = phase_ == Phase::HalfTime;
  rec.minute = rec.halfTime ? (half_ == 1 ? 45 : 90) : displayMinute();
  rec.added = !rec.halfTime && clock_ > 45.0f * 60.0f ? static_cast<int>((clock_ - 45.0f * 60.0f) / 60.0f) + 1 : 0;
  rec.outName = p.info.shortName.empty() ? p.info.name : p.info.shortName;
  rec.outId = p.info.id;
  rec.inName = in.shortName.empty() ? in.name : in.shortName;
  rec.inId = in.id;
  rec.outNumber = p.info.number;
  rec.inNumber = in.number;
  rec.outPos = p.info.mainPos();
  rec.inPos = in.mainPos();

  const bool wasKeeper = p.keeper;
  Body old = p.body;
  p.info = in;
  p.sk = skillsFrom(p.info);
  p.topSpeed = 6.7f + 2.5f * p.sk.pace;
  p.setFresh(cfg_.teams[static_cast<size_t>(p.team & 1)].freshness(in.id));
  p.yellows = 0;
  p.recover = p.touchCooldown = p.kickBuffer = 0.0f;
  p.kickPending = p.kickReleased = false;
  p.aiTarget = Vector2{0.0f, 0.0f};
  p.aiThink = 0.0f;
  p.aiMark = -1;
  p.leaving = false;
  p.subBench = -1;
  p.leaveTime = 0.0f;
  p.onSince = rec.halfTime ? 45.0f : (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
  p.keeper = wasKeeper;
  if (!wasKeeper && in.isGoalkeeper()) {
    // a goalkeeper coming on while an outfield player stands in goal takes over from him
    int k = keeperOf(t);
    if (k >= 0 && !players[k].info.isGoalkeeper()) {
      players[k].keeper = false;
      p.keeper = true;
    }
  }
  if (p.keeper) p.topSpeed = std::min(p.topSpeed, 7.4f);
  p.active = true;
  Body b;
  setPhysique(b, in, p.sk);
  if (rec.halfTime) {
    b.pos = old.pos;
    b.facing = old.facing;
  } else {
    // on at the halfway line, from the benches' side (under the main camera)
    b.pos = Vector2{-static_cast<float>(attackDir(t)) * 1.2f, kHalfWidth + 0.6f};
    b.facing = -PI / 2.0f;
  }
  p.body = b;
  ts.benchUsed[static_cast<size_t>(bench)] = true;
  ts.subsMade++;
  stats.team[t].substitutions++;
  stats.subs.push_back(rec);
  pendingSubs_.erase(std::remove_if(pendingSubs_.begin(), pendingSubs_.end(), [&](const PendingSub& s) { return s.out == i; }),
                     pendingSubs_.end());
  syncRoles(t);
  emit(EventType::Substitution, t, i, 0.0f, -1, bench);
}

void Match::cpuSubstitutions() {
  // The computer's coach looks at his team once a stoppage, from the hour
  // on (not in the last minutes), as a coach does: who has run the longest
  // for his stamina, who is short of breath now, who is on a yellow card.
  // Those make way for the substitutes who suit their positions, at most
  // two at a time, with some minutes between one change and the next.
  if (phase_ != Phase::Restart && phase_ != Phase::Kickoff) return;
  if (phaseTime_ > kDt * 1.5f) return;  // once, as the stoppage begins
  const float minute = (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f;
  if (minute < 58.0f || minute > 85.0f || timeUp()) return;
  for (int t = 0; t < 2; ++t) {
    if (t == cfg_.humanTeam) continue;
    TeamState& ts = teams[t];
    if (ts.bench.empty() || minute - ts.lastCpuSub < 8.0f) continue;
    if (!ts.stopOpen && ts.subStops >= kMaxSubstitutionStops) continue;
    // who needs a rest, the most tired first
    std::vector<std::pair<float, int>> tired;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int i = first(t) + k;
      const MatchPlayer& p = players[i];
      if (!p.active || p.keeper || i == restart.taker) continue;
      bool pending = false;
      for (const PendingSub& s : pendingSubs_) pending = pending || s.out == i;
      if (pending) continue;
      // (what the match has taken from his legs, not the breath of the moment)
      float n = 1.0f - p.reserve + 0.1f * static_cast<float>(p.yellows);
      if (n >= kCpuSubNeed) tired.emplace_back(n, i);
    }
    std::sort(tired.begin(), tired.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    int made = 0;
    for (const auto& [need, out] : tired) {
      if (made >= 2 || subsLeft(t) <= 0) break;
      // the substitute who suits his position best; one much weaker there
      // only comes on for a man who can hardly run any more (otherwise the
      // next tired player is looked at: a striker without a striker on the
      // bench stays on, a tired centre-back makes way for the reserve one)
      Pos pos = ts.slotPos[static_cast<size_t>(players[out].slot)];
      int best = -1, bestR = -1;
      for (size_t b = 0; b < ts.bench.size(); ++b) {
        if (ts.benchUsed[b] || ts.bench[b].isGoalkeeper()) continue;
        bool pending = false;
        for (const PendingSub& s : pendingSubs_) pending = pending || (s.team == t && s.bench == static_cast<int>(b));
        if (pending) continue;
        int r = ratingInSlot(ts.bench[b], pos);
        if (r > bestR) {
          bestR = r;
          best = static_cast<int>(b);
        }
      }
      if (best < 0) break;
      if (bestR < ratingInSlot(players[out].info, pos) - 8 && need < kCpuSubNeed + kCpuSubSpent) continue;
      if (requestSubstitution(t, out, best) != SubCheck::Ok) break;
      ++made;
    }
    if (made > 0) ts.lastCpuSub = minute;
  }
}

}  // namespace rsf::match
