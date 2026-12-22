// The new set-piece moments of the official Etapa 3, in the match itself
// (what the presentation shows is tested in test_cinematics.cpp):
//
//  - 6.2: a penalty given, the defending team goes to the referee to contest
//    it: the one who gave it away leads, the others come round him, each to
//    his own place, each with his own gestures from his own moment (never two
//    of them in the same gesture at the same moment), the referee waves them
//    away and walks off to the spot; the kick waits for it;
//  - 6.3: a corner: the ball comes back by the flag, the taker picks it up,
//    puts it down in the arc (from beyond the touchline, clear of the flag),
//    takes a few steps back, raises an arm to the box, and only then can it
//    be taken, the cross struck at the end of his short run-up;
//  - 6.4: a penalty: the taker goes to the ball, picks it up, puts it on the
//    spot, squares up over it, walks back to his mark and waits there (the
//    keeper on his line) before it can be taken.
#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& sceneDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("setpiece-scenes-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig sceneConfig(uint64_t seed, int humanTeam) {
  Database& db = sceneDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = humanTeam;
  cfg.halfMinutes = 10.0f;
  cfg.seed = seed;
  return cfg;
}

// A match past its kick-off (the computer on both sides unless asked).
struct Lab {
  Match m;
  explicit Lab(uint64_t seed, int humanTeam = -1) : m(sceneConfig(seed, humanTeam)) {
    for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) {
      if (m.phase() == Phase::Kickoff && m.restart.ready && m.restart.taker >= 0 && m.restart.taker == m.controlled()) {
        PlayerCommand c;
        c.kick = true;
        c.order = KickOrder{KickType::Pass, Vector2{0.0f, -8.0f}, 0.3f, -1, -1.0f};
        m.setHumanCommand(c);
      }
      m.step();
    }
  }
  // A foul in the box of team 1 by one of its defenders on an attacker of
  // team 0: the penalty (no card), with the referee close by.
  void penaltyFoul(int* offender, int* victim, float severity = 0.3f) {
    const float end = static_cast<float>(m.attackDir(0));
    int off = -1, vic = -1;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int i = m.first(1) + k;
      if (off < 0 && m.players[i].active && !m.players[i].keeper && (m.players[i].role == Pos::CB)) off = i;
      int j = m.first(0) + k;
      if (vic < 0 && m.players[j].active && !m.players[j].keeper && (m.players[j].role == Pos::ST)) vic = j;
    }
    REQUIRE(off >= 0);
    REQUIRE(vic >= 0);
    m.players[vic].body.pos = Vector2{end * (kHalfLength - 9.0f), 3.0f};
    m.players[vic].body.vel = Vector2{0.0f, 0.0f};
    m.players[off].body.pos = Vector2{end * (kHalfLength - 8.2f), 2.4f};
    m.players[off].body.vel = Vector2{0.0f, 0.0f};
    m.officials[0].body.pos = Vector2{end * (kHalfLength - 19.0f), -6.0f};
    // two defenders between the foul and the goal: no clear chance denied
    // (that would be a card, shown instead of the protest)
    int cover = 0;
    for (int k = 0; k < kPlayersPerTeam && cover < 2; ++k) {
      int i = m.first(1) + k;
      if (i == off || !m.players[i].active || m.players[i].keeper) continue;
      m.players[i].body.pos = Vector2{end * (kHalfLength - 4.5f), cover == 0 ? -5.0f : 6.5f};
      m.players[i].body.vel = Vector2{0.0f, 0.0f};
      ++cover;
    }
    MatchAccess::foul(m, off, vic, severity);
    *offender = off;
    *victim = vic;
  }
};

bool inProtest(const Match& m) { return m.ceremony().kind == CeremonyKind::Protest; }

std::vector<PrepStage> distinctStages(const std::vector<PrepStage>& seen) {
  std::vector<PrepStage> out;
  for (PrepStage s : seen)
    if (out.empty() || out.back() != s) out.push_back(s);
  return out;
}

bool inOrder(const std::vector<PrepStage>& seen, std::initializer_list<PrepStage> want) {
  auto it = seen.begin();
  for (PrepStage w : want) {
    it = std::find(it, seen.end(), w);
    if (it == seen.end()) return false;
  }
  return true;
}

}  // namespace

TEST_CASE("pênalti marcado: os defensores vão ao árbitro contestar, cada um com os seus gestos (E3 6.2)") {
  int tried = 0, groups = 0;
  std::set<int> gesturesSeen;
  for (uint64_t seed = 301; seed < 309; ++seed) {
    Lab lab(seed);
    Match& m = lab.m;
    if (m.phase() != Phase::Play) continue;
    ++tried;
    int off = -1, vic = -1;
    lab.penaltyFoul(&off, &vic);
    REQUIRE(m.phase() == Phase::Restart);
    REQUIRE(m.restart.kind == RestartKind::Penalty);
    REQUIRE(inProtest(m));
    const Ceremony c0 = m.ceremony();
    CHECK(c0.team == 1);
    CHECK(c0.crowdCount >= 2);
    CHECK(c0.crowdCount <= Ceremony::kProtesters);
    CHECK(c0.crowd[0] == off);  // the one who gave it away leads them
    ++groups;
    float leaderClosest = 1e9f;
    bool sameMoment = false, refWaved = false, readyDuring = false, pickedDuring = false;
    std::set<int> perPlayer[Ceremony::kProtesters];
    int steps = 0;
    for (; steps < 60 * 14 && inProtest(m); ++steps) {
      m.step();
      if (!inProtest(m)) break;
      const Ceremony& c = m.ceremony();
      const Vector2 rp = m.officials[0].body.pos;
      leaderClosest = std::min(leaderClosest, dist(m.players[c.crowd[0]].body.pos, rp));
      readyDuring = readyDuring || m.restart.ready;
      pickedDuring = pickedDuring || m.restart.stage != PrepStage::Fetch;
      const Body& rb = m.officials[0].body;
      if (rb.act == Act::React && gestureOf(rb.actParam) == match::Gesture::WaveOff) refWaved = true;
      for (int k = 0; k < c.crowdCount; ++k) {
        const Body& b = m.players[c.crowd[k]].body;
        if (b.act != Act::React) continue;
        perPlayer[k].insert(static_cast<int>(gestureOf(b.actParam)));
        gesturesSeen.insert(static_cast<int>(gestureOf(b.actParam)));
        for (int j = k + 1; j < c.crowdCount; ++j) {
          const Body& o = m.players[c.crowd[j]].body;
          if (o.act == Act::React && gestureOf(o.actParam) == gestureOf(b.actParam) && std::fabs(o.actTime - b.actTime) < 0.15f)
            sameMoment = true;
        }
      }
    }
    std::string each;
    for (int k = 0; k < c0.crowdCount; ++k) each += " " + std::to_string(perPlayer[k].size());
    std::printf("  protesto (semente %llu): %d jogadores (gestos de cada um:%s), o líder a %.2f m do árbitro, %.1f s\n",
                static_cast<unsigned long long>(seed), c0.crowdCount, each.c_str(), leaderClosest, steps * kDt);
    CHECK(!inProtest(m));         // it ends by itself
    CHECK(steps * kDt > 4.0f);    // not a flash
    CHECK(steps * kDt < 7.5f);    // nor endless
    CHECK(leaderClosest < 2.0f);  // face to face with the referee
    CHECK(!sameMoment);           // never the same gesture at the same moment
    CHECK(refWaved);              // the referee waves them away
    CHECK(!readyDuring);          // the kick waits for it
    CHECK(!pickedDuring);         // the taker waits by the ball
    for (int k = 0; k < c0.crowdCount; ++k) CHECK(perPlayer[k].size() >= 2);  // each one more than one gesture
    CHECK(perPlayer[0] != perPlayer[1]);  // and not the same ones
  }
  CHECK(tried >= 4);
  CHECK(groups >= 4);
  // between them: arms out, pointing, pleading, the wave, hands on the head or the hips
  CHECK(gesturesSeen.size() >= 5);
}

TEST_CASE("pênalti marcado: o momento decide quantos reclamam; um cartão vem primeiro e substitui o protesto") {
  // late in a close match: the whole group (four) and for longer
  {
    Lab lab(311);
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    MatchAccess::setHalf(m, 2);
    MatchAccess::setClock(m, 41.0f * 60.0f, 3);
    MatchAccess::setScore(m, 1, 1);
    int off = -1, vic = -1;
    lab.penaltyFoul(&off, &vic);
    REQUIRE(inProtest(m));
    CHECK(m.ceremony().heated);
    CHECK(m.ceremony().crowdCount == 4);
    CHECK(m.ceremony().length > 5.5f);
  }
  // a team losing heavily hardly bothers: one of them
  {
    Lab lab(312);
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    MatchAccess::setScore(m, 4, 0);
    int off = -1, vic = -1;
    lab.penaltyFoul(&off, &vic);
    REQUIRE(inProtest(m));
    CHECK(!m.ceremony().heated);
    CHECK(m.ceremony().crowdCount == 1);
  }
  // a yellow with the penalty: the card is shown (its own reaction), no protest
  {
    Lab lab(313);
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    int off = -1, vic = -1;
    lab.penaltyFoul(&off, &vic, 0.9f);
    REQUIRE(m.restart.kind == RestartKind::Penalty);
    CHECK(m.ceremony().kind == CeremonyKind::Card);
  }
  // the ceremonies switched off: no protest, the penalty prepared all the same
  {
    MatchConfig cfg = sceneConfig(314, -1);
    cfg.ceremonies = false;
    Match m(cfg);
    for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) m.step();
    REQUIRE(m.phase() == Phase::Play);
    MatchAccess::startRestart(m, RestartKind::Penalty, 0, Vector2{static_cast<float>(m.attackDir(0)) * (kHalfLength - kPenaltySpot), 0.0f});
    CHECK(m.ceremony().kind == CeremonyKind::None);
    CHECK(m.restart.stage == PrepStage::Fetch);
  }
}

TEST_CASE("pênalti: o cobrador vai à bola, pega, coloca na marca, se ajusta, recua e aguarda antes de bater (E3 6.4)") {
  int done = 0;
  for (uint64_t seed = 321; seed < 325; ++seed) {
    Lab lab(seed);
    Match& m = lab.m;
    if (m.phase() != Phase::Play) continue;
    int off = -1, vic = -1;
    lab.penaltyFoul(&off, &vic);
    REQUIRE(m.restart.kind == RestartKind::Penalty);
    const int tk = m.restart.taker;
    REQUIRE(tk >= 0);
    const Vector2 spot = m.restart.spot;
    std::vector<PrepStage> seen;
    bool held = false, carried = false, readyEarly = false, keeperOff = false;
    float atMarkBeforeReady = -1.0f, adjustFacing = 1e9f;
    for (int k = 0; k < 60 * 40 && m.phase() == Phase::Restart && !m.restart.ready; ++k) {
      m.step();
      const RestartState& r = m.restart;
      seen.push_back(r.stage);
      const Body& b = m.players[tk].body;
      held = held || b.holdingBall;
      carried = carried || (r.stage == PrepStage::Carry && b.holdingBall);
      if (r.ready && r.stage != PrepStage::Set) readyEarly = true;
      if (r.stage == PrepStage::Adjust && r.stageTime > 0.9f) {
        // squared up to the goal over the ball
        Vector2 toGoal{m.oppGoal(0).x - b.pos.x, m.oppGoal(0).y - b.pos.y};
        adjustFacing = std::min(adjustFacing, std::fabs(wrapAngle(b.facing - angleOf(toGoal))));
      }
      if (r.stage == PrepStage::Set && atMarkBeforeReady < 0.0f) atMarkBeforeReady = r.stageTime;
    }
    const RestartState& r = m.restart;
    REQUIRE(r.ready);
    const auto order = distinctStages(seen);
    CHECK(inOrder(order, {PrepStage::Fetch, PrepStage::Carry, PrepStage::Place, PrepStage::Adjust, PrepStage::StepBack,
                          PrepStage::Set}));
    CHECK(held);
    CHECK(carried);
    CHECK(!readyEarly);
    CHECK(dist(m.ballGround(), spot) < 0.05f);                // on the mark
    CHECK(dist(m.players[tk].body.pos, r.mark) < 0.6f);      // at the start of his run-up
    CHECK(adjustFacing < 0.35f);                              // squared up to the goal
    CHECK(r.stageTime >= 0.85f);                              // his moment at the mark before the whistle
    const int gk = m.keeperOf(1);
    REQUIRE(gk >= 0);
    keeperOff = std::fabs(std::fabs(m.players[gk].body.pos.x) - (kHalfLength - 0.25f)) > 0.8f;
    CHECK(!keeperOff);  // the keeper on his line
    // then it is taken
    for (int k = 0; k < 60 * 10 && m.phase() == Phase::Restart; ++k) m.step();
    CHECK(m.phase() != Phase::Restart);
    ++done;
  }
  CHECK(done >= 3);
}

TEST_CASE("pênalti: pular leva o cobrador à marca e o goleiro à linha, mesmo durante o protesto") {
  Lab lab(331);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int off = -1, vic = -1;
  lab.penaltyFoul(&off, &vic);
  for (int k = 0; k < 30; ++k) m.step();
  REQUIRE(inProtest(m));
  CHECK(m.skipRestartPrep());
  CHECK(!inProtest(m));
  const RestartState& r = m.restart;
  CHECK(r.stage == PrepStage::Set);
  CHECK(r.placed);
  CHECK(dist(m.ballGround(), r.spot) < 0.05f);
  CHECK(dist(m.players[r.taker].body.pos, r.mark) < 0.01f);
  // nobody left in a gesture, the referee included
  bool frozen = false;
  for (const auto& p : m.players) frozen = frozen || p.body.act == Act::React;
  CHECK(!frozen);
  CHECK(m.officials[0].body.act != Act::React);
  for (int k = 0; k < 60 * 12 && m.phase() == Phase::Restart; ++k) m.step();
  CHECK(m.phase() != Phase::Restart);  // taken
}

TEST_CASE("escanteio: junto à bandeirinha, bola no arco, passos para trás, braço levantado, então a cobrança (E3 6.3)") {
  int done = 0;
  for (uint64_t seed = 341; seed < 345; ++seed) {
    Lab lab(seed);
    Match& m = lab.m;
    if (m.phase() != Phase::Play) continue;
    const float end = static_cast<float>(m.attackDir(0));
    const float side = seed % 2 ? 1.0f : -1.0f;
    const Vector2 spot{end * (kHalfLength - 0.35f), side * (kHalfWidth - 0.35f)};
    const Vector2 flag{end * kHalfLength, side * kHalfWidth};
    MatchAccess::startRestart(m, RestartKind::Corner, 0, spot);
    REQUIRE(m.restart.kind == RestartKind::Corner);
    const int tk = m.restart.taker;
    REQUIRE(tk >= 0);
    std::vector<PrepStage> seen;
    bool armUp = false, readyEarly = false, carried = false;
    float nearestFlag = 1e9f, signalArm = 0.0f;
    Vector2 mark{0.0f, 0.0f};
    for (int k = 0; k < 60 * 40 && m.phase() == Phase::Restart && !m.restart.ready; ++k) {
      m.step();
      const RestartState& r = m.restart;
      seen.push_back(r.stage);
      const Body& b = m.players[tk].body;
      nearestFlag = std::min(nearestFlag, dist(b.pos, flag));
      carried = carried || (r.stage == PrepStage::Carry && b.holdingBall);
      if (r.stage == PrepStage::Signal) {
        mark = r.mark;
        if (b.act == Act::React && gestureOf(b.actParam) == match::Gesture::RaiseArm) {
          armUp = true;
          signalArm = std::max(signalArm, b.actTime);
        }
      }
      if (r.ready && r.stage != PrepStage::Set) readyEarly = true;
    }
    const RestartState& r = m.restart;
    REQUIRE(r.ready);
    const auto order = distinctStages(seen);
    CHECK(inOrder(order, {PrepStage::Fetch, PrepStage::Carry, PrepStage::Place, PrepStage::StepBack, PrepStage::Signal,
                          PrepStage::Set}));
    CHECK(carried);
    CHECK(armUp);
    CHECK(signalArm > 0.7f);  // the arm up for its moment
    CHECK(!readyEarly);
    CHECK(dist(m.ballGround(), spot) < 0.05f);  // in the arc
    CHECK(nearestFlag > 0.25f);                 // never through the flag
    // a few steps back, beyond the lines, short of the boards
    const float back = dist(mark, spot);
    CHECK(back > 1.6f);
    CHECK(back < 3.4f);
    CHECK((std::fabs(mark.x) > kHalfLength || std::fabs(mark.y) > kHalfWidth));
    CHECK(std::fabs(mark.y) < kHalfWidth + kBoardsBehind - 0.5f);
    CHECK(std::fabs(mark.x) < kHalfLength + kBoardsBehind - 0.5f);
    // then taken, the cross struck at the end of his run-up
    bool ranUp = false;
    for (int k = 0; k < 60 * 12 && m.phase() == Phase::Restart; ++k) {
      m.step();
      ranUp = ranUp || m.restart.stage == PrepStage::RunUp;
    }
    CHECK(m.phase() != Phase::Restart);
    CHECK(ranUp);
    ++done;
  }
  CHECK(done >= 3);
}

TEST_CASE("escanteio: o jogador cobra quando a preparação termina, e pode pulá-la") {
  Lab lab(351, 0);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  const float end = static_cast<float>(m.attackDir(0));
  const Vector2 spot{end * (kHalfLength - 0.35f), kHalfWidth - 0.35f};
  MatchAccess::startRestart(m, RestartKind::Corner, 0, spot);
  const int tk = m.restart.taker;
  REQUIRE(tk >= 0);
  // the skip key: the ball in the arc, the taker at his mark at once
  for (int k = 0; k < 20; ++k) m.step();
  CHECK(m.skipRestartPrep());
  CHECK(m.restart.stage == PrepStage::Set);
  CHECK(dist(m.ballGround(), spot) < 0.05f);
  CHECK(dist(m.players[tk].body.pos, m.restart.mark) < 0.01f);
  // ready, then his cross: he runs up from the mark and strikes it
  for (int k = 0; k < 60 * 10 && !m.restart.ready; ++k) m.step();
  REQUIRE(m.restart.ready);
  CHECK(m.controlled() == tk);  // his to take
  PlayerCommand c;
  c.kick = true;
  c.order = KickOrder{KickType::Cross, Vector2{end * (kHalfLength - 8.0f), 0.0f}, 0.6f, -1, -1.0f};
  m.setHumanCommand(c);
  m.step();
  m.setHumanCommand(PlayerCommand{});
  bool ranUp = false;
  for (int k = 0; k < 60 * 6 && m.phase() == Phase::Restart; ++k) {
    m.step();
    ranUp = ranUp || m.restart.stage == PrepStage::RunUp;
  }
  CHECK(ranUp);
  CHECK(m.phase() == Phase::Play);
}
