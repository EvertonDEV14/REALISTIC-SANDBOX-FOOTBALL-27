// Ceremonies of the stoppages (Etapa 3): the referee walks up to the player
// he books and shows him the card; the player reacts; a player sent off stays
// on the pitch (drawn, out of the game) while the card is shown and then
// walks off by the nearest line, never vanishing or jumping; the restart
// waits for all of it. A goal is celebrated by the corner flag with the
// teammates round the scorer, the keeper who conceded reacts and sends the
// ball back towards halfway. Skipping ends everything at once and leaves
// nobody frozen in a gesture. What happens comes from the moment of the
// match, and the same seed plays the same.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Hug.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/Tactics.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& cerDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("ceremony-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig cerConfig(uint64_t seed) {
  Database& db = cerDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 10.0f;
  cfg.seed = seed;
  return cfg;
}

void stepFor(Match& m, float seconds) {
  for (int k = 0; k < static_cast<int>(seconds / kDt); ++k) m.step();
}

// Steps until the kick-off has been taken.
void toPlay(Match& m) {
  for (int k = 0; k < 60 * 20 && m.phase() != Phase::Play; ++k) m.step();
}

// An outfield player of `team` near the middle of the pitch (the card is
// shown where play is, not by a line).
int midfielder(const Match& m, int team) {
  int best = -1;
  float bd = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    const MatchPlayer& p = m.players[i];
    if (!p.active || p.keeper) continue;
    float d = std::fabs(p.body.pos.y) + 0.3f * std::fabs(p.body.pos.x);
    if (d < bd) bd = d, best = i;
  }
  return best;
}

bool anyGesture(const Match& m) {
  for (const MatchPlayer& p : m.players)
    if (p.body.act == Act::Celebrate || p.body.act == Act::React) return true;
  return false;
}

int onPitch(const Match& m, int team) {
  int n = 0;
  for (int k = 0; k < kPlayersPerTeam; ++k) n += m.players[m.first(team) + k].active ? 1 : 0;
  return n;
}

float d2(Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

}  // namespace

TEST_CASE("cerimônia: vermelho — o expulso fica visível até ver o cartão e sai andando pela linha mais próxima") {
  for (uint64_t seed : {11u, 12u, 13u}) {
    Match m(cerConfig(seed));
    toPlay(m);
    stepFor(m, 4.0f);
    const int i = midfielder(m, 1);
    REQUIRE(i >= 0);
    const Vector2 at = m.players[i].body.pos;
    const float running = len(m.players[i].body.vel);  // (as the whistle goes)
    MatchAccess::book(m, i, 2, 0, at);
    // out of the game at once, but still there (drawn: leaving), not moved
    CHECK(!m.players[i].active);
    CHECK(m.players[i].leaving);
    CHECK(d2(m.players[i].body.pos, at) < 0.01f);
    CHECK(m.ceremony().kind == CeremonyKind::Card);
    CHECK_EQ(m.ceremony().actor, i);
    CHECK_EQ(onPitch(m, 1), 10);
    CHECK(m.checkSubstitution(1, i, 0) == SubCheck::NotOnPitch);
    CHECK_EQ(m.stats.team[1].red, 1);
    // the referee comes and shows the red card; he stands there meanwhile
    float shownAt = -1.0f, refGap = -1.0f, maxStep = 0.0f, walkSpeed = 0.0f, standMove = 0.0f;
    bool readyEarly = false, redShown = false;
    Vector2 last = m.players[i].body.pos;
    float t = 0.0f;
    for (; t < 40.0f && m.players[i].leaving; t += kDt) {
      m.step();
      const Ceremony& c = m.ceremony();
      if (shownAt < 0.0f && c.kind == CeremonyKind::Card && c.cardAt >= 0.0f) {
        shownAt = t;
        refGap = d2(m.officials[0].body.pos, m.players[i].body.pos);
        redShown = m.officials[0].body.act == Act::Card && m.officials[0].body.actParam > 1.5f;
      }
      if (m.ceremony().kind == CeremonyKind::Card && m.restart.ready) readyEarly = true;
      Vector2 p = m.players[i].body.pos;
      if (!m.players[i].leaving) break;
      float step = d2(p, last);
      maxStep = std::max(maxStep, step);
      if (m.players[i].leaveWait > 0.0f) standMove = std::max(standMove, d2(p, at));
      else walkSpeed = std::max(walkSpeed, step / kDt);
      last = p;
    }
    std::printf("    semente %llu: cartão mostrado em %.2f s a %.1f m dele; parado enquanto vê (%.2f m); sai a até %.2f m/s, "
                "fora do campo em %.1f s, em (%.1f, %.1f)\n",
                static_cast<unsigned long long>(seed), shownAt, refGap, standMove, walkSpeed, t, last.x, last.y);
    CHECK(shownAt >= 0.0f);
    CHECK(shownAt < 4.2f);
    CHECK(redShown);
    CHECK(refGap < 4.5f);              // shown to his face
    CHECK(standMove < 1.5f);           // he stays while it is shown
    CHECK(!readyEarly);                // the restart waits for the ceremony
    CHECK(maxStep < std::max(running, kSentOffSpeed) * kDt + 0.01f);  // never a jump: at most the run he was on
    CHECK(walkSpeed < kSentOffSpeed + 0.2f);
    CHECK(!m.players[i].leaving);      // off in the end
    CHECK(std::fabs(last.x) > kHalfLength - 0.5f || std::fabs(last.y) > kHalfWidth - 0.5f);  // over a line
    CHECK(!m.players[i].active);       // still out of the game
    CHECK_EQ(onPitch(m, 1), 10);
    // the free kick is taken afterwards, and nobody is left in a gesture
    bool played = false;
    for (float u = 0.0f; u < 30.0f && !played; u += kDt) {
      m.step();
      played = m.phase() == Phase::Play;
    }
    CHECK(played);
    stepFor(m, 3.0f);
    CHECK(!anyGesture(m));
  }
}

TEST_CASE("cerimônia: amarelo — o árbitro vai até o jogador, mostra o cartão, ele reage e o jogo segue") {
  int reacted = 0, scenes[static_cast<int>(CardScene::Count)] = {};
  for (uint64_t seed = 21; seed < 29; ++seed) {
    Match m(cerConfig(seed));
    toPlay(m);
    stepFor(m, 3.0f + 0.5f * static_cast<float>(seed % 4));
    const int i = midfielder(m, 0);
    REQUIRE(i >= 0);
    float refStart = d2(m.officials[0].body.pos, m.players[i].body.pos);
    MatchAccess::book(m, i, 1, 1, m.players[i].body.pos);
    REQUIRE(m.ceremony().kind == CeremonyKind::Card);
    const CardScene scene = m.ceremony().card;
    scenes[static_cast<int>(scene)]++;
    CHECK(!cardSceneRed(m.ceremony().card));
    CHECK(m.players[i].active);  // a yellow: he plays on
    float shownGap = -1.0f;
    bool gesture = false;
    for (float t = 0.0f; t < 12.0f && m.ceremony().kind == CeremonyKind::Card; t += kDt) {
      m.step();
      if (shownGap < 0.0f && m.ceremony().cardAt >= 0.0f) shownGap = d2(m.officials[0].body.pos, m.players[i].body.pos);
      gesture = gesture || m.players[i].body.act == Act::React;
      CHECK(!m.restart.ready || m.ceremony().kind != CeremonyKind::Card);
    }
    reacted += gesture ? 1 : 0;
    std::printf("    semente %llu: %s; árbitro de %.1f m a %.1f m dele ao mostrar\n", static_cast<unsigned long long>(seed),
                cardSceneName(scene), refStart, shownGap);
    CHECK(m.ceremony().kind == CeremonyKind::None);  // over by then
    CHECK(shownGap >= 0.0f);
    CHECK(shownGap < std::max(4.5f, refStart));        // he came closer
    bool played = false;
    for (float u = 0.0f; u < 30.0f && !played; u += kDt) {
      m.step();
      played = m.phase() == Phase::Play;
    }
    CHECK(played);
  }
  CHECK_EQ(reacted, 8);
  int kinds = 0;
  for (int k = 0; k < static_cast<int>(CardScene::Count); ++k) kinds += scenes[k] > 0 ? 1 : 0;
  CHECK(kinds >= 2);  // not always the same scene
}

TEST_CASE("cerimônia: pular termina tudo na hora — ninguém congelado, expulso fora do campo, cobrança segue") {
  Match m(cerConfig(31));
  toPlay(m);
  stepFor(m, 4.0f);
  const int i = midfielder(m, 1);
  REQUIRE(i >= 0);
  MatchAccess::book(m, i, 2, 0, m.players[i].body.pos);
  stepFor(m, 2.6f);  // shown, reacting
  CHECK(m.skipCeremony());
  CHECK(m.ceremony().kind == CeremonyKind::None);
  CHECK(!anyGesture(m));
  CHECK(m.officials[0].body.act != Act::Card);
  CHECK(!m.players[i].leaving);  // already off
  CHECK(std::fabs(m.players[i].body.pos.x) > kHalfLength || std::fabs(m.players[i].body.pos.y) > kHalfWidth);
  CHECK(!m.skipCeremony());      // nothing left to skip
  bool played = false;
  for (float u = 0.0f; u < 25.0f && !played; u += kDt) {
    m.step();
    played = m.phase() == Phase::Play;
  }
  CHECK(played);
  // a goal skipped: straight to the kick-off, nobody celebrating
  Match g(cerConfig(32));
  toPlay(g);
  stepFor(g, 2.0f);
  MatchAccess::scoreGoal(g, midfielder(g, 0));
  stepFor(g, 1.5f);
  CHECK(g.skipCeremony());
  g.step();
  CHECK(g.phase() == Phase::Kickoff);
  CHECK(!anyGesture(g));
  CHECK(g.ceremony().kind == CeremonyKind::None);
}

TEST_CASE("cerimônia: gol — o autor corre para comemorar, os companheiros o cercam, o goleiro reage e repõe a bola") {
  for (uint64_t seed : {41u, 42u, 43u, 44u}) {
    Match m(cerConfig(seed));
    toPlay(m);
    stepFor(m, 3.0f);
    // the forward furthest up scores
    int scorer = -1;
    float far = -1e9f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      const MatchPlayer& p = m.players[k];
      if (!p.active || p.keeper) continue;
      float x = p.body.pos.x * static_cast<float>(m.attackDir(0));
      if (x > far) far = x, scorer = k;
    }
    REQUIRE(scorer >= 0);
    MatchAccess::scoreGoal(m, scorer);
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    const Ceremony c0 = m.ceremony();
    CHECK_EQ(c0.actor, scorer);
    CHECK(m.phase() == Phase::GoalPause);
    const float start = d2(m.players[scorer].body.pos, c0.spot);
    float nearest = start, ringAt = -1.0f, minGap = 1e9f, kickoffAt = -1.0f;
    float length = c0.length;
    bool held = false, sent = false, keeperReacted = false;
    int k = m.ceremony().keeper;
    for (float t = 0.0f; t < 14.0f; t += kDt) {
      m.step();
      if (m.phase() != Phase::GoalPause) {
        kickoffAt = t;
        break;
      }
      const Ceremony& c = m.ceremony();
      length = c.length;  // (a little longer once he has somebody in his arms)
      nearest = std::min(nearest, d2(m.players[scorer].body.pos, c.spot));
      // teammates round him: all of those joining within 3.2 m
      if (ringAt < 0.0f && c.mateCount > 0) {
        bool all = true;
        for (int q = 0; q < c.mateCount; ++q) all = all && d2(m.players[c.mates[q]].body.pos, m.players[scorer].body.pos) < 3.2f;
        if (all) ringAt = t;
      }
      for (int a = 0; a < kPlayersPerTeam; ++a)
        for (int b = a + 1; b < kPlayersPerTeam; ++b)
          if (m.players[a].active && m.players[b].active && !(std::min(a, b) == std::min(c.actor, c.hugger) && std::max(a, b) == std::max(c.actor, c.hugger)))
            minGap = std::min(minGap, d2(m.players[a].body.pos, m.players[b].body.pos));
      if (k >= 0) {
        keeperReacted = keeperReacted || m.players[k].body.act == Act::React || m.players[k].body.act == Act::Fall;
        held = held || m.players[k].body.holdingBall;
      }
      sent = sent || c.ballOut >= 0.0f;
    }
    std::printf("    semente %llu: %s, goleiro %s; autor a %.1f m do ponto (de %.1f m); companheiros (%d) em volta aos %.1f s; "
                "menor distância entre jogadores %.2f m; goleiro pegou a bola %s, repôs %s; saída de bola após %.1f s\n",
                static_cast<unsigned long long>(seed), celebrationName(c0.style), keeperReactionName(c0.keeperReaction), nearest, start,
                c0.mateCount, ringAt, minGap, held ? "sim" : "não", sent ? "sim" : "não", kickoffAt);
    CHECK(nearest < 5.5f);                    // he got there (a knee slide stops short of it)
    CHECK(c0.mateCount >= 1);
    CHECK(ringAt >= 0.0f);
    CHECK(minGap > 0.45f);                    // nobody runs through another
    CHECK(keeperReacted);
    CHECK(held);
    CHECK(sent);
    CHECK(kickoffAt >= length - 0.1f);        // the celebration runs its course...
    CHECK(kickoffAt < length + 0.5f);         // ...and no longer
    CHECK(length < c0.length + 2.0f);
    CHECK(m.phase() == Phase::Kickoff);
    CHECK(m.ceremony().kind == CeremonyKind::None);
    CHECK(!anyGesture(m));
    // the same seed, the same celebration
    Match again(cerConfig(seed));
    toPlay(again);
    stepFor(again, 3.0f);
    MatchAccess::scoreGoal(again, scorer);
    CHECK(again.ceremony().style == c0.style);
    CHECK(again.ceremony().keeperReaction == c0.keeperReaction);
  }
}

TEST_CASE("cerimônia: o momento decide — empate no fim é de joelhos, goleada é chutão do goleiro") {
  // the equaliser in the 85th minute of the second half
  {
    Match m(cerConfig(51));
    toPlay(m);
    stepFor(m, 2.0f);
    MatchAccess::setHalf(m, 2);
    MatchAccess::setClock(m, 40.0f * 60.0f, 0);
    MatchAccess::setScore(m, 0, 1);
    MatchAccess::scoreGoal(m, midfielder(m, 0));
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    CHECK(m.ceremony().style == CelebrationStyle::KneeSlide);
    CHECK(m.ceremony().keeperReaction == KeeperReaction::LieDown);
    CHECK(!m.ceremony().rout);
  }
  // the fourth goal of a rout: the keeper kicks the ball away
  {
    Match m(cerConfig(52));
    toPlay(m);
    stepFor(m, 2.0f);
    MatchAccess::setScore(m, 3, 0);
    MatchAccess::scoreGoal(m, midfielder(m, 0));
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    CHECK(m.ceremony().rout);
    CHECK(m.ceremony().style == CelebrationStyle::ArmsOpen);
    int k = m.ceremony().keeper;
    bool volley = false;
    float ballSpeed = 0.0f;
    for (float t = 0.0f; t < 10.0f && m.phase() == Phase::GoalPause; t += kDt) {
      m.step();
      volley = volley || (k >= 0 && m.players[k].body.act == Act::GkVolley);
      if (m.ceremony().ballOut >= 0.0f) ballSpeed = std::max(ballSpeed, std::hypot(m.ball.vel.x, m.ball.vel.z));
    }
    CHECK(volley);
    CHECK(ballSpeed > 12.0f);
  }
}

TEST_CASE("cerimônia: chance decisiva perdida segura a cobrança; a comum não para o jogo") {
  Match m(cerConfig(61));
  toPlay(m);
  stepFor(m, 3.0f);
  const int i = midfielder(m, 0);
  MatchAccess::startRestart(m, RestartKind::GoalKick, 1, Vector2{static_cast<float>(m.attackDir(0)) * (kHalfLength - 5.0f), 3.0f});
  MatchAccess::missCeremony(m, i, true);
  REQUIRE(m.ceremony().kind == CeremonyKind::Miss);
  CHECK(m.ceremony().decisive);
  CHECK(m.ceremonyHolds());
  bool kneel = false, readyDuring = false;
  for (float t = 0.0f; t < 8.0f && m.ceremony().kind == CeremonyKind::Miss; t += kDt) {
    m.step();
    kneel = kneel || (m.players[i].body.act == Act::React && gestureOf(m.players[i].body.actParam) == match::Gesture::Despair);
    readyDuring = readyDuring || m.restart.ready;
  }
  CHECK(kneel);
  CHECK(!readyDuring);
  CHECK(m.ceremony().kind == CeremonyKind::None);
  // an ordinary miss: a gesture, the game is not held for it
  Match n(cerConfig(62));
  toPlay(n);
  stepFor(n, 3.0f);
  MatchAccess::missCeremony(n, midfielder(n, 0), false);
  REQUIRE(n.ceremony().kind == CeremonyKind::Miss);
  CHECK(!n.ceremonyHolds());
}

// ---------------------------------------------------------------------------
// The goal celebrated (official Etapa 3: item 6.1 and bug 1 of item 9)
// ---------------------------------------------------------------------------

namespace {

// A human-team match (team 0) in play: the kick-off taken with a short pass.
Match humanMatch(uint64_t seed, bool controlled) {
  MatchConfig cfg = cerConfig(seed);
  cfg.humanTeam = 0;
  cfg.controlledCelebration = controlled;
  Match m(cfg);
  for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) {
    PlayerCommand c;
    if (m.phase() == Phase::Kickoff && m.restart.taker == m.controlled()) {
      c.kick = true;
      c.order = KickOrder{KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
    }
    m.setHumanCommand(c);
    m.step();
  }
  for (int k = 0; k < 60 * 2; ++k) {
    m.setHumanCommand(PlayerCommand{});
    m.step();
  }
  return m;
}

int furthestForward(const Match& m, int team) {
  int best = -1;
  float far = -1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    const MatchPlayer& p = m.players[i];
    if (!p.active || p.keeper) continue;
    float x = p.body.pos.x * static_cast<float>(m.attackDir(team));
    if (x > far) far = x, best = i;
  }
  return best;
}

}  // namespace

TEST_CASE("comemoração do gol: não começa na hora — o autor segue a corrida, desacelera e só então comemora") {
  for (uint64_t seed : {71u, 72u, 73u}) {
    Match m(cerConfig(seed));
    toPlay(m);
    stepFor(m, 3.0f);
    const int scorer = furthestForward(m, 0);
    REQUIRE(scorer >= 0);
    // he is running when the ball goes in
    Body& b = m.players[scorer].body;
    b.vel = Vector2{static_cast<float>(m.attackDir(0)) * 6.5f, 1.0f};
    MatchAccess::scoreGoal(m, scorer);
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    const float react = m.ceremony().react;
    float firstGesture = -1.0f, maxDecel = 0.0f, prevSpeed = std::hypot(b.vel.x, b.vel.y), speedAtReact = 0.0f;
    for (float t = 0.0f; t < 6.0f && m.phase() == Phase::GoalPause; t += kDt) {
      m.step();
      const Body& sb = m.players[scorer].body;
      const float sp = std::hypot(sb.vel.x, sb.vel.y);
      if (t < react) maxDecel = std::max(maxDecel, (prevSpeed - sp) / kDt);
      if (t < react) speedAtReact = sp;
      prevSpeed = sp;
      if (firstGesture < 0.0f && sb.act == Act::Celebrate) firstGesture = t;
    }
    std::printf("    semente %llu: %s; o gol cai a ficha em %.2f s; primeiro gesto aos %.2f s; maior desaceleração %.1f m/s²; "
                "ainda a %.1f m/s no fim da reação\n",
                static_cast<unsigned long long>(seed), celebrationName(m.ceremony().style), react, firstGesture, maxDecel,
                speedAtReact);
    CHECK(react >= 0.5f);
    // nobody celebrates the instant the ball goes in...
    CHECK(firstGesture >= react);
    // ...he runs on, slowing down as a runner does (no stop dead)
    CHECK(speedAtReact > 2.0f);
    CHECK(maxDecel < 14.0f);
  }
}

TEST_CASE("comemoração controlada: o jogador leva o autor do gol aonde quer, dentro do estádio, e comemora no botão") {
  Match m = humanMatch(81, true);
  REQUIRE(m.phase() == Phase::Play);
  const int scorer = furthestForward(m, 0);
  REQUIRE(scorer >= 0);
  MatchAccess::scoreGoal(m, scorer);
  REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
  CHECK(m.ceremony().human);
  CHECK_EQ(m.controlled(), scorer);  // the scorer is the player's to move
  CHECK(!m.celebrationControl());    // not yet: the moment it sinks in
  // the moment it sinks in
  while (m.ceremony().time < m.ceremony().react) {
    m.setHumanCommand(PlayerCommand{});
    m.step();
  }
  m.setHumanCommand(PlayerCommand{});
  m.step();
  CHECK(m.celebrationControl());
  // he runs where the player takes him: towards the near touchline...
  const Vector2 from = m.players[scorer].body.pos;
  PlayerCommand run;
  run.move = Vector2{0.0f, from.y >= 0.0f ? 1.0f : -1.0f};
  run.sprint = true;
  for (int k = 0; k < 60 * 2; ++k) {
    m.setHumanCommand(run);
    m.step();
  }
  const Vector2 mid = m.players[scorer].body.pos;
  CHECK(std::fabs(mid.y) > std::fabs(from.y) + 6.0f);
  CHECK(!anyGesture(m) || m.players[scorer].body.act != Act::Celebrate);  // nothing until the button
  // ...and on into the boards: he stays inside the stadium
  for (int k = 0; k < 60 * 4; ++k) {
    m.setHumanCommand(run);
    m.step();
  }
  const Vector2 edge = m.players[scorer].body.pos;
  std::printf("    autor do gol: de (%.1f, %.1f) a (%.1f, %.1f), parado na beira em (%.1f, %.1f) — placas a %.1f m da linha\n", from.x,
              from.y, mid.x, mid.y, edge.x, edge.y, kBoardsBehind);
  CHECK(std::fabs(edge.y) <= kHalfWidth + kBoardsBehind - 0.9f);
  CHECK(std::fabs(edge.y) > kHalfWidth + 1.0f);
  CHECK(m.celebrationControl());
  // teammates come after him but keep their distance while he runs
  const Ceremony& c0 = m.ceremony();
  float closestMate = 1e9f;
  for (int q = 0; q < c0.mateCount; ++q) closestMate = std::min(closestMate, d2(m.players[c0.mates[q]].body.pos, edge));
  CHECK(c0.mateCount >= 1);
  CHECK(closestMate > 2.5f);
  // the button: he celebrates there
  PlayerCommand press;
  press.celebrate = true;
  m.setHumanCommand(press);
  m.step();
  const Ceremony& c1 = m.ceremony();
  CHECK(c1.arrived >= 0.0f);
  CHECK(!m.celebrationControl());
  CHECK(d2(c1.spot, edge) < 0.5f);
  bool gestured = false, ring = false;
  float kickoffAt = -1.0f;
  const float length = c1.length;
  for (float t = 0.0f; t < 20.0f; t += kDt) {
    m.setHumanCommand(PlayerCommand{});
    m.step();
    if (m.phase() != Phase::GoalPause) {
      kickoffAt = m.ceremony().kind == CeremonyKind::None ? t : -1.0f;
      break;
    }
    gestured = gestured || m.players[scorer].body.act == Act::Celebrate;
    const Ceremony& c = m.ceremony();
    bool all = c.mateCount > 0;
    for (int q = 0; q < c.mateCount; ++q) all = all && d2(m.players[c.mates[q]].body.pos, m.players[scorer].body.pos) < 3.2f;
    ring = ring || all;
  }
  std::printf("    comemoração: %s; companheiros em volta: %s; saída de bola após %.1f s (pausa de %.1f s)\n", celebrationName(c1.style),
              ring ? "sim" : "não", kickoffAt, length);
  CHECK(gestured);
  CHECK(ring);
  CHECK(kickoffAt >= 0.0f);
  CHECK(m.phase() == Phase::Kickoff);
}

// A goal scored from inside the box with the teammates behind the play: far
// from the corner flag, near enough to the scorer. The player's scorer
// celebrates where he is, so they are the ones near him; the computer's runs
// to the flag, and the nearest ones go after him however far they are.
TEST_CASE("comemoração do gol: os companheiros vêm até o autor, esteja ele onde estiver — ninguém comemora sozinho") {
  for (const bool human : {true, false}) {
    Match m = humanMatch(84, human);
    REQUIRE(m.phase() == Phase::Play);
    const int scorer = furthestForward(m, 0);
    REQUIRE(scorer >= 0);
    const float end = static_cast<float>(m.attackDir(0));
    m.players[scorer].body.pos = Vector2{end * 38.0f, -5.0f};
    m.players[scorer].body.vel = Vector2{end * 3.0f, 0.0f};
    // the others 24 m and more behind him, on the other half of the pitch
    // (the flag he would run to is at y = +31)
    int placed = 0;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      MatchPlayer& p = m.players[m.first(0) + k];
      if (m.first(0) + k == scorer || p.keeper) continue;
      p.body.pos = Vector2{end * (14.0f - 3.0f * static_cast<float>(placed)), -8.0f - 2.0f * static_cast<float>(placed % 5)};
      p.body.vel = Vector2{0.0f, 0.0f};
      ++placed;
    }
    MatchAccess::scoreGoal(m, scorer);
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    CHECK_EQ(m.ceremony().human, human);
    const int mates = m.ceremony().mateCount;
    float nearestAtEnd = 1e9f;
    int close = 0;
    for (float t = 0.0f; t < 20.0f && m.phase() == Phase::GoalPause; t += kDt) {
      PlayerCommand c;
      c.celebrate = human && m.ceremony().time > 3.0f;  // where he scored, the key a moment later
      m.setHumanCommand(c);
      m.step();
      if (m.ceremony().kind != CeremonyKind::Goal) break;
      int now = 0;
      for (int q = 0; q < m.ceremony().mateCount; ++q) {
        const float d = d2(m.players[m.ceremony().mates[q]].body.pos, m.players[scorer].body.pos);
        nearestAtEnd = std::min(nearestAtEnd, d);
        now += d < 3.2f;
      }
      close = std::max(close, now);
    }
    std::printf("    %s: %d companheiros chamados, %d em volta dele; o mais perto chegou a %.1f m\n",
                human ? "gol do jogador (comemora onde está)" : "gol do computador (corre à bandeirinha)", mates, close, nearestAtEnd);
    CHECK(mates >= 2);
    CHECK(close >= 2);
  }
}

// The scorer has his moment, then turns to the first of his teammates to be
// with him and they fall into each other's arms: they walk up to each other
// (nobody jumps there), chest to chest, face to face, long enough to be
// seen; nobody else embraces the air, and everybody lets go at the end.
TEST_CASE("comemoração do gol: o autor e um companheiro se abraçam de verdade — chegam andando, peito com peito, e se soltam") {
  int hugs = 0, goals = 0;
  for (int g = 0; g < 16; ++g) {
    const bool human = g % 2 == 0;
    Match m = humanMatch(static_cast<uint64_t>(101 + g), human);
    REQUIRE(m.phase() == Phase::Play);
    stepFor(m, 2.0f + 1.5f * static_cast<float>(g % 5));
    if (m.phase() != Phase::Play) toPlay(m);
    const int scorer = g % 4 < 2 ? furthestForward(m, 0) : midfielder(m, 0);
    MatchAccess::scoreGoal(m, scorer);
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    ++goals;
    float apart = 1e9f, away = 0.0f, together = 0.0f, jump = 0.0f, others = 1e9f, own = 0.0f, closing = 0.0f;
    int air = 0, wrong = 0;
    CelebrationStyle style = m.ceremony().style;
    int with = -1;
    std::array<Vector2, 2 * kPlayersPerTeam> last;
    for (size_t i = 0; i < last.size(); ++i) last[i] = m.players[i].body.pos;
    for (float t = 0.0f; t < 24.0f && m.phase() == Phase::GoalPause; t += kDt) {
      PlayerCommand cmd;
      cmd.celebrate = human && m.ceremony().time > 2.5f;
      m.setHumanCommand(cmd);
      m.step();
      const Ceremony& c = m.ceremony();
      if (c.kind != CeremonyKind::Goal) break;
      style = c.style;
      const Body& s = m.players[scorer].body;
      for (size_t i = 0; i < last.size(); ++i) {
        const Body& b = m.players[i].body;
        const bool arms = b.act == Act::Celebrate && gestureOf(b.actParam) == match::Gesture::Hug;
        air += arms && b.mate < 0;
        wrong += b.mate >= 0 && (!arms || m.players[b.mate].body.mate != static_cast<int>(i));
      }
      if (c.hugger >= 0) {
        if (with < 0) own = c.time - c.arrived;
        with = c.hugger;
        const Body& h = m.players[with].body;
        for (int i : {scorer, with}) {
          // (moving by their own steps: nothing shoves them together or apart)
          const Body& b = m.players[i].body;
          const Vector2 from = last[static_cast<size_t>(i)];
          jump = std::max(jump, d2(b.pos, Vector2{from.x + b.vel.x * kDt, from.y + b.vel.y * kDt}));
        }
        const float d = d2(h.pos, s.pos), want = hug::gap(h, s);
        if (h.mate >= 0 && std::fabs(d - want) < 0.03f) {
          if (closing == 0.0f) closing = c.time - c.hugAt;
          together += kDt;
          apart = std::min(apart, d - want);
          // (face to face, each looking past the other's shoulder)
          if (together > 0.6f) away = std::max(away, std::fabs(wrapAngle(h.facing - s.facing + PI)));
          for (int j = 0; j < 2 * kPlayersPerTeam; ++j)
            if (j != scorer && j != with && m.players[j].active)
              others = std::min({others, d2(m.players[j].body.pos, h.pos), d2(m.players[j].body.pos, s.pos)});
        }
      }
      for (size_t i = 0; i < last.size(); ++i) last[i] = m.players[i].body.pos;
    }
    std::printf("    %s, %s: ", human ? "gol do jogador" : "gol do computador", celebrationName(style));
    if (with < 0) {
      std::printf("ninguém perto a tempo\n");
      continue;
    }
    ++hugs;
    std::printf("%.1f s só dele, abraço em mais %.2f s, por %.1f s; %.1f cm da distância certa, %.0f graus de frente um para o outro; "
                "ninguém mais a menos de %.2f m; empurrados no máximo %.1f cm num passo\n",
                own, closing, together, apart * 100.0f, away * RAD2DEG, others, jump * 100.0f);
    CHECK(together > 1.2f);
    CHECK(apart > -0.03f);
    CHECK(away < 0.12f);
    CHECK(others > 0.55f);
    CHECK(jump < 0.03f);
    CHECK_EQ(air, 0);
    CHECK_EQ(wrong, 0);
    for (const MatchPlayer& p : m.players) CHECK_EQ(p.body.mate, -1);
  }
  std::printf("    %d gols, %d abraços\n", goals, hugs);
  CHECK(hugs * 4 >= goals * 3);
}

TEST_CASE("comemoração controlada: sem o botão ela começa sozinha; sem a cena (computador) o autor comemora sozinho") {
  {
    Match m = humanMatch(82, true);
    const int scorer = furthestForward(m, 0);
    MatchAccess::scoreGoal(m, scorer);
    REQUIRE(m.ceremony().human);
    float began = -1.0f;
    for (float t = 0.0f; t < 12.0f && m.phase() == Phase::GoalPause; t += kDt) {
      m.setHumanCommand(PlayerCommand{});
      m.step();
      if (began < 0.0f && m.ceremony().arrived >= 0.0f) began = m.ceremony().time;
    }
    CHECK(began >= m.ceremony().freeUntil - 0.05f || began >= 7.0f);
    CHECK(began < 8.5f);
  }
  {
    // no scene following the scorer: the computer celebrates for the player's team
    Match m = humanMatch(83, false);
    const int scorer = furthestForward(m, 0);
    MatchAccess::scoreGoal(m, scorer);
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    CHECK(!m.ceremony().human);
    bool gestured = false;
    for (float t = 0.0f; t < 6.0f && m.phase() == Phase::GoalPause; t += kDt) {
      m.setHumanCommand(PlayerCommand{});
      m.step();
      gestured = gestured || m.players[scorer].body.act == Act::Celebrate;
    }
    CHECK(gestured);
  }
}

TEST_CASE("comemoração: várias, pelo momento do jogo, sem repetir as últimas três") {
  Match m(cerConfig(91));
  toPlay(m);
  std::vector<CelebrationStyle> seen;
  for (int g = 0; g < 8; ++g) {
    // a goal for one side or the other, scored by somebody different each time
    const int team = g % 2;
    int scorer = -1, n = 0;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int i = m.first(team) + k;
      if (!m.players[i].active || m.players[i].keeper) continue;
      if (n++ == 2 + g / 2) scorer = i;
    }
    REQUIRE(scorer >= 0);
    MatchAccess::scoreGoal(m, scorer);
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    seen.push_back(m.ceremony().style);
    m.skipCeremony();
    for (int k = 0; k < 60 * 20 && m.phase() != Phase::Play; ++k) m.step();
  }
  std::printf("    oito gols:");
  for (CelebrationStyle st : seen) std::printf(" %s,", celebrationName(st));
  std::printf("\n");
  int distinct = 0;
  for (size_t k = 0; k < static_cast<size_t>(CelebrationStyle::Count); ++k)
    distinct += std::count(seen.begin(), seen.end(), static_cast<CelebrationStyle>(k)) > 0 ? 1 : 0;
  CHECK(distinct >= 5);
  // the moment may ask for the same one again, never twice running; the
  // others never come back within three goals
  for (size_t k = 1; k < seen.size(); ++k) CHECK(seen[k] != seen[k - 1]);
}
