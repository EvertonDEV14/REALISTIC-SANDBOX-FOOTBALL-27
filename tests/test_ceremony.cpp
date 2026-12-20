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
#include <cmath>
#include <cstdio>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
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
    CHECK(maxStep < 0.1f);             // never a jump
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
    bool held = false, sent = false, keeperReacted = false;
    int k = m.ceremony().keeper;
    for (float t = 0.0f; t < 12.0f; t += kDt) {
      m.step();
      if (m.phase() != Phase::GoalPause) {
        kickoffAt = t;
        break;
      }
      const Ceremony& c = m.ceremony();
      nearest = std::min(nearest, d2(m.players[scorer].body.pos, c.spot));
      // teammates round him: all of those joining within 3.2 m
      if (ringAt < 0.0f && c.mateCount > 0) {
        bool all = true;
        for (int q = 0; q < c.mateCount; ++q) all = all && d2(m.players[c.mates[q]].body.pos, m.players[scorer].body.pos) < 3.2f;
        if (all) ringAt = t;
      }
      for (int a = 0; a < kPlayersPerTeam; ++a)
        for (int b = a + 1; b < kPlayersPerTeam; ++b)
          if (m.players[a].active && m.players[b].active) minGap = std::min(minGap, d2(m.players[a].body.pos, m.players[b].body.pos));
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
    CHECK(kickoffAt >= c0.length - 0.1f);     // the celebration runs its course...
    CHECK(kickoffAt < c0.length + 0.5f);      // ...and no longer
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
  for (float t = 0.0f; t < 6.0f && m.ceremony().kind == CeremonyKind::Miss; t += kDt) {
    m.step();
    kneel = kneel || (m.players[i].body.act == Act::React && gestureOf(m.players[i].body.actParam) == match::Gesture::KneelHead);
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
