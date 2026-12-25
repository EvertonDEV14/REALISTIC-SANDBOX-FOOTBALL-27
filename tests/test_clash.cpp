// The confrontation before a straight red card (Etapa 3, item 2.2;
// match/Clash.hpp, MatchClash.cpp): now and then, after a violent or needless
// foul, a teammate of the one who was fouled runs at the offender; they
// square up, he shoves him in the chest, they have each other by the shirt;
// the referee and a teammate of each take them apart, and then the offender
// is shown the red card. Everybody moves as in the match (no jumps, nobody
// through anybody), the card is recorded once, when it is shown, and skipping
// at any moment leaves the match as if it had all been seen.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Clash.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& clashDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("clash-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

// Flamengo against Palmeiras, CPU x CPU, `secs` after the kick-off.
Match inPlay(uint64_t seed, float secs = 4.0f, bool ceremonies = true) {
  Database& db = clashDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 10.0f;
  cfg.seed = seed;
  cfg.ceremonies = ceremonies;
  Match m(cfg);
  float played = 0.0f;
  for (int k = 0; k < 60 * 120 && (m.phase() != Phase::Play || played < secs); ++k) {
    m.step();
    if (m.phase() == Phase::Play) played += kDt;
  }
  return m;
}

// The outfield player of `team` nearest to `p`.
int nearest(const Match& m, int team, Vector2 p) {
  int best = -1;
  float bd = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const int i = m.first(team) + k;
    const MatchPlayer& q = m.players[static_cast<size_t>(i)];
    if (!q.active || q.keeper) continue;
    if (const float d = dist(q.body.pos, p); d < bd) bd = d, best = i;
  }
  return best;
}

struct Foul {
  int offender = -1, victim = -1;
};

// Where the ball is, the player nearest to it is brought down by the nearest
// opponent, who comes from any side.
Foul bringDown(Match& m, uint64_t seed, float severity, int clash, bool tackled = false) {
  const int team = static_cast<int>(seed % 2);
  Foul f;
  f.victim = nearest(m, team, m.ballGround());
  f.offender = nearest(m, 1 - team, m.ballGround());
  const Vector2 v = m.players[static_cast<size_t>(f.victim)].body.pos;
  const float a = static_cast<float>(seed);
  m.players[static_cast<size_t>(f.offender)].body.pos = Vector2{v.x + 0.9f * std::cos(a), v.y + 0.9f * std::sin(a)};
  if (tackled) MatchAccess::tackleFoul(m, f.offender, f.victim, severity, clash);
  else MatchAccess::foul(m, f.offender, f.victim, severity, true, clash);
  return f;
}

bool showsCard(const Match& m) { return m.ceremony().kind == CeremonyKind::Card; }

int reds(const Match& m) { return m.stats.team[0].red + m.stats.team[1].red; }

int onPitch(const Match& m, int team) {
  int n = 0;
  for (int k = 0; k < kPlayersPerTeam; ++k) n += m.players[static_cast<size_t>(m.first(team) + k)].active ? 1 : 0;
  return n;
}

bool anyGesture(const Match& m) {
  for (const MatchPlayer& p : m.players)
    if (p.body.act == Act::Celebrate || p.body.act == Act::React || p.body.mate >= 0) return true;
  return false;
}

// Somebody is still in one of the gestures of a confrontation.
bool stillAtIt(const Match& m) {
  auto in = [](const Body& b) { return b.act == Act::React && gestureOf(b.actParam) >= match::Gesture::FaceOff && gestureOf(b.actParam) <= match::Gesture::Part; };
  for (const MatchPlayer& p : m.players)
    if (in(p.body)) return true;
  return in(m.officials[0].body);
}

// The free kick is taken and they play on.
bool playsOn(Match& m, float within = 40.0f) {
  for (float t = 0.0f; t < within; t += kDt) {
    m.step();
    if (m.phase() == Phase::Play) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("confronto: do dedo no peito ao vermelho — as etapas na ordem, ninguém salta nem atravessa ninguém, um cartão só, no fim") {
  float cardFrom = 1e9f, cardTo = 0.0f, endTo = 0.0f, nearAll = 9.0f, refAll = 9.0f, stepAll = 0.0f, turnAll = 0.0f, betweenAll = 0.0f, mateAll = 9.0f, refMoved = 0.0f;
  int twice = 0, scenes = 0;
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    Match m = inPlay(seed, 3.0f + 3.1f * static_cast<float>(seed % 7));
    REQUIRE(m.phase() == Phase::Play);
    const size_t cards = m.stats.cards.size();
    const Foul f = bringDown(m, seed, 1.35f, 1, seed % 3 == 0);
    REQUIRE(m.phase() == Phase::Restart);
    REQUIRE(showsCard(m));
    const Clash cast = m.ceremony().clash;
    if (cast.rival < 0) continue;  // nobody near enough
    ++scenes;
    const size_t who = static_cast<size_t>(f.offender), rival = static_cast<size_t>(cast.rival);
    // nothing recorded yet, he is still in the match
    CHECK_EQ(m.stats.cards.size(), cards);
    CHECK(m.players[who].active);
    CHECK_EQ(m.ceremony().actor, f.offender);
    CHECK_EQ(m.teamOf(cast.rival), m.teamOf(f.victim));
    std::vector<ClashStage> stages;
    float t = 0.0f, shown = -1.0f;
    std::array<Vector2, 22> last{};
    std::array<float, 22> facing{};
    for (size_t i = 0; i < 22; ++i) last[i] = m.players[i].body.pos, facing[i] = m.players[i].body.facing;
    Vector2 refAt{};
    int recorded = 0;
    for (; t < 40.0f && showsCard(m); t += kDt) {
      const size_t before = m.stats.cards.size();
      m.step();
      if (!showsCard(m)) break;
      const Ceremony& c = m.ceremony();
      if (stages.empty() || stages.back() != c.clash.stage) stages.push_back(c.clash.stage);
      if (m.stats.cards.size() != before) ++recorded;
      if (shown < 0.0f && c.cardAt >= 0.0f) {
        shown = t;
        refAt = m.officials[0].body.pos;
        CHECK_EQ(recorded, 1);
        CHECK(c.clash.stage == ClashStage::Over);
        CHECK(!m.players[who].active);
        CHECK(m.players[who].leaving);
        const CardRecord& card = m.stats.cards.back();
        CHECK_EQ(card.player, f.offender);
        CHECK_EQ(card.kind, 2);
      } else if (shown < 0.0f) {
        CHECK(recorded == 0);
        CHECK(m.players[who].active);
        CHECK(!m.restart.ready);  // the free kick waits
      }
      // the referee stays by him while the card is out; his teammate clear of
      // his arms
      if (shown >= 0.0f && m.officials[0].body.act == Act::Card) {
        refMoved = std::max(refMoved, dist(m.officials[0].body.pos, refAt));
        if (c.other >= 0 && m.players[who].body.act == Act::React) mateAll = std::min(mateAll, dist(m.players[static_cast<size_t>(c.other)].body.pos, m.players[who].body.pos));
      }
      // taken apart, the referee is in between
      const Body &a = m.players[who].body, &b = m.players[rival].body;
      if (c.clash.stage == ClashStage::Parted && c.time - c.clash.at > 1.6f) {
        float at = 0.0f;
        betweenAll = std::max(betweenAll, segmentDistance(m.officials[0].body.pos, a.pos, b.pos, &at));
        CHECK(at > 0.15f);
        CHECK(at < 0.85f);
      }
      for (size_t i = 0; i < 22; ++i) {
        const MatchPlayer& p = m.players[i];
        if (!p.active && !p.leaving) continue;
        stepAll = std::max(stepAll, dist(p.body.pos, last[i]));
        turnAll = std::max(turnAll, std::fabs(wrapAngle(p.body.facing - facing[i])));
        last[i] = p.body.pos, facing[i] = p.body.facing;
        // only the one who was fouled is on the grass
        if (t > 1.0f && static_cast<int>(i) != f.victim && c.clash.stage != ClashStage::Over)
          CHECK(p.body.act != Act::Fall);
        if (t < 0.5f) continue;  // (the foul itself)
        for (const size_t j : {who, rival})
          if (i != j) nearAll = std::min(nearAll, dist(p.body.pos, m.players[j].body.pos));
        refAll = std::min(refAll, dist(p.body.pos, m.officials[0].body.pos));
      }
    }
    CHECK_EQ(recorded, 1);
    CHECK_EQ(m.stats.cards.size(), cards + 1);
    CHECK_EQ(reds(m), 1);
    // the stages in their order (shoved, he may shove back once)
    std::string told;
    for (const ClashStage s : stages) told += (told.empty() ? "" : ", ") + std::string(clashStageName(s));
    std::vector<ClashStage> want = {ClashStage::Comes, ClashStage::FaceOff, ClashStage::Shove, ClashStage::Back};
    if (cast.returns) want.push_back(ClashStage::Shove), want.push_back(ClashStage::Back), ++twice;
    want.push_back(ClashStage::Grab), want.push_back(ClashStage::Parted), want.push_back(ClashStage::Over);
    if (stages != want) std::printf("    semente %llu: %s\n", static_cast<unsigned long long>(seed), told.c_str());
    CHECK(stages == want);
    cardFrom = std::min(cardFrom, shown), cardTo = std::max(cardTo, shown), endTo = std::max(endTo, t);
    // he walks off, the free kick is taken, nobody is still at it
    CHECK(playsOn(m));
    for (float u = 0.0f; u < 14.0f && m.players[who].leaving; u += kDt) m.step();
    CHECK(!m.players[who].leaving);
    CHECK_EQ(onPitch(m, m.teamOf(f.offender)), 10);
    CHECK(!stillAtIt(m));
  }
  std::printf("    %d confrontos (%d com o empurrão devolvido): cartão entre %.1f e %.1f s, fim até %.1f s; ninguém a menos de %.2f m dos dois, árbitro a "
              "%.2f m de quem estava mais perto e a até %.2f m da linha entre eles; passo até %.3f m, giro até %.3f rad; com o cartão na mão ele anda %.2f m, o companheiro fica a %.2f m\n",
              scenes, twice, cardFrom, cardTo, endTo, nearAll, refAll, betweenAll, stepAll, turnAll, refMoved, mateAll);
  CHECK(scenes >= 18);
  CHECK(twice >= 2);
  CHECK(twice <= scenes - 2);
  CHECK(cardFrom > 6.0f);
  CHECK(cardTo < 15.5f);
  CHECK(endTo < 18.5f);
  CHECK(nearAll > 0.45f);
  CHECK(refAll > 0.40f);
  CHECK(betweenAll < 0.8f);
  CHECK(stepAll < 0.20f);
  CHECK(turnAll < 0.22f);
  CHECK(refMoved < 0.6f);
  CHECK(mateAll > 0.9f);
}

TEST_CASE("confronto: raro — só por falta digna de vermelho, mais provável quanto mais violenta e longe da bola") {
  // how likely it is
  CHECK(clash::likely(0.9f, 5.0f) == 0.0f);
  CHECK(clash::likely(Match::kRedFoul, 5.0f) == 0.0f);
  for (float away : {0.0f, 2.0f, 5.0f}) {
    float before = 0.0f;
    for (float severity = 1.20f; severity < 1.6f; severity += 0.05f) {
      const float p = clash::likely(severity, away);
      CHECK(p >= before);
      CHECK(p > 0.0f);
      CHECK(p <= 0.9f);
      before = p;
    }
  }
  CHECK(clash::likely(1.3f, 4.0f) > clash::likely(1.3f, 0.5f));
  // what comes of it in play: a part of the straight reds, none of the rest,
  // the same again with the same seed
  int came = 0, yellow = 0, straight = 0;
  constexpr int kDraws = 40;
  for (uint64_t seed = 1; seed <= kDraws; ++seed) {
    bool first = false;
    for (int again = 0; again < (seed <= 6 ? 2 : 1); ++again) {
      Match m = inPlay(seed, 1.0f);
      bringDown(m, seed, 1.32f, 0);
      REQUIRE(showsCard(m));
      const bool comes = m.ceremony().clash.pending;
      if (again == 0) {
        first = comes;
        came += comes ? 1 : 0;
        straight += comes ? 0 : reds(m);
      }
      CHECK_EQ(comes, first);
    }
    if (seed > 12) continue;
    Match m = inPlay(seed, 1.0f);
    bringDown(m, seed, 1.1f, 0);
    REQUIRE(showsCard(m));
    yellow += m.ceremony().clash.pending ? 1 : 0;
  }
  std::printf("    vermelhos diretos: %d de %d com confronto, %d com o cartão na hora; amarelos: %d de 12\n", came, kDraws, straight, yellow);
  CHECK(came >= kDraws / 6);
  CHECK(came <= kDraws * 3 / 4);
  CHECK_EQ(came + straight, kDraws);
  CHECK_EQ(yellow, 0);
}

TEST_CASE("confronto: nunca num amarelo, num segundo amarelo, do último homem, do goleiro ou com as cerimônias desligadas") {
  auto none = [](const Match& m, const char* what, int cards) {
    const bool ok = !m.ceremony().clash.pending && !m.clashOn() && static_cast<int>(m.stats.cards.size()) == cards;
    if (!ok) std::printf("    %s: confronto %d, cartões %zu\n", what, m.ceremony().clash.pending ? 1 : 0, m.stats.cards.size());
    CHECK(ok);
  };
  {
    Match m = inPlay(3);
    bringDown(m, 3, 0.9f, 1);
    none(m, "amarelo", 1);
    CHECK_EQ(reds(m), 0);
  }
  {
    Match m = inPlay(4);
    const int off = nearest(m, 1, m.ballGround());
    MatchAccess::book(m, off, 1, 0, m.players[static_cast<size_t>(off)].body.pos);
    m.skipCeremony();
    REQUIRE(playsOn(m));
    MatchAccess::foul(m, off, nearest(m, 0, m.players[static_cast<size_t>(off)].body.pos), 0.9f, true, 1);
    none(m, "segundo amarelo", 2);
    CHECK_EQ(reds(m), 1);
  }
  {
    // through on goal, nobody between him and the keeper
    Match m = inPlay(5);
    const int vic = nearest(m, 0, m.ballGround()), dir = m.attackDir(0);
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      MatchPlayer& p = m.players[static_cast<size_t>(m.first(1) + k)];
      if (!p.keeper) p.body.pos.x = static_cast<float>(dir) * std::min(10.0f, p.body.pos.x * static_cast<float>(dir));
    }
    m.players[static_cast<size_t>(vic)].body.pos = Vector2{static_cast<float>(dir) * 27.0f, 3.0f};
    const int off = nearest(m, 1, m.players[static_cast<size_t>(vic)].body.pos);
    m.players[static_cast<size_t>(off)].body.pos = Vector2{static_cast<float>(dir) * 26.2f, 3.2f};
    MatchAccess::foul(m, off, vic, 1.35f, true, 1);
    none(m, "último homem", 1);
    CHECK_EQ(reds(m), 1);
  }
  {
    Match m = inPlay(6);
    int keeper = -1;
    for (int k = 0; k < kPlayersPerTeam; ++k)
      if (m.players[static_cast<size_t>(m.first(1) + k)].keeper) keeper = m.first(1) + k;
    REQUIRE(keeper >= 0);
    const int vic = nearest(m, 0, m.players[static_cast<size_t>(keeper)].body.pos);
    MatchAccess::foul(m, keeper, vic, 1.35f, true, 1);
    CHECK(!m.ceremony().clash.pending);
    CHECK_EQ(reds(m), 1);
  }
  {
    Match m = inPlay(7, 4.0f, false);
    bringDown(m, 7, 1.35f, 1);
    none(m, "sem cerimônias", 1);
    CHECK_EQ(reds(m), 1);
  }
}

TEST_CASE("confronto: pular em qualquer momento — o cartão dado uma vez, o expulso fora do campo, ninguém preso num gesto, o jogo segue") {
  for (const float at : {0.02f, 0.8f, 2.6f, 4.4f, 5.2f, 6.2f, 7.6f, 9.0f, 10.4f, 12.0f}) {
    const uint64_t seed = 2 + static_cast<uint64_t>(at * 10.0f) % 5;
    Match m = inPlay(seed);
    const size_t cards = m.stats.cards.size();
    const Foul f = bringDown(m, seed, 1.35f, 1);
    REQUIRE(m.ceremony().clash.rival >= 0);
    for (float t = 0.0f; t < at; t += kDt) m.step();
    const ClashStage stage = m.ceremony().clash.stage;
    CHECK(m.skipCeremony());
    const MatchPlayer& off = m.players[static_cast<size_t>(f.offender)];
    const bool ok = m.stats.cards.size() == cards + 1 && m.stats.cards.back().player == f.offender && m.stats.cards.back().kind == 2 && !off.active &&
                    !off.leaving && !anyGesture(m) && m.officials[0].body.act != Act::Card && m.officials[0].body.act != Act::React;
    if (!ok) std::printf("    pulado aos %.1f s (%s): %zu cartões, ativo %d, saindo %d, gestos %d, árbitro %d\n", at, clashStageName(stage), m.stats.cards.size() - cards,
                         off.active ? 1 : 0, off.leaving ? 1 : 0, anyGesture(m) ? 1 : 0, static_cast<int>(m.officials[0].body.act));
    CHECK(ok);
    CHECK(std::fabs(off.body.pos.x) > kHalfLength - 0.5f || std::fabs(off.body.pos.y) > kHalfWidth - 0.5f);
    CHECK_EQ(onPitch(m, m.teamOf(f.offender)), 10);
    CHECK(playsOn(m));
    CHECK_EQ(m.stats.cards.size(), cards + 1);
  }
}

TEST_CASE("confronto: o tempo não acaba no meio dele — primeiro o cartão, depois o apito final do tempo") {
  for (const uint64_t seed : {1u, 2u, 3u}) {
    Match m = inPlay(seed);
    const Foul f = bringDown(m, seed, 1.35f, 1);
    REQUIRE(m.ceremony().clash.rival >= 0);
    // the added time runs out at the next step
    MatchAccess::setClock(m, 45.0f * 60.0f + 3.0f * 60.0f, 3);
    float t = 0.0f, shown = -1.0f, ended = -1.0f;
    for (; t < 60.0f && ended < 0.0f; t += kDt) {
      m.step();
      if (shown < 0.0f && reds(m) == 1) shown = t;
      if (m.phase() == Phase::HalfTime) ended = t;
    }
    std::printf("    semente %llu: cartão aos %.1f s, intervalo aos %.1f s\n", static_cast<unsigned long long>(seed), shown, ended);
    CHECK(shown > 5.0f);
    CHECK(ended > shown);
    CHECK(!m.players[static_cast<size_t>(f.offender)].active);
    CHECK_EQ(reds(m), 1);
    CHECK(!stillAtIt(m));
  }
}

TEST_CASE("confronto: nenhum companheiro da vítima por perto — o vermelho na hora, sem esperar por ninguém") {
  for (const uint64_t seed : {1u, 2u, 3u, 4u}) {
    Match m = inPlay(seed);
    const size_t cards = m.stats.cards.size();
    // the fouled one alone on his side of the pitch
    const int team = static_cast<int>(seed % 2), victim = nearest(m, team, m.ballGround());
    const Vector2 at = m.players[static_cast<size_t>(victim)].body.pos;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      const int i = m.first(team) + k;
      if (i != victim) m.players[static_cast<size_t>(i)].body.pos = Vector2{at.x > 0.0f ? at.x - 40.0f : at.x + 40.0f, -25.0f + 5.0f * static_cast<float>(k)};
    }
    const Foul f = bringDown(m, seed, 1.35f, 1);
    CHECK_EQ(f.victim, victim);
    CHECK_EQ(m.stats.cards.size(), cards + 1);
    CHECK_EQ(m.stats.cards.back().player, f.offender);
    CHECK_EQ(m.stats.cards.back().kind, 2);
    CHECK(showsCard(m));
    CHECK(!m.clashOn());
    CHECK(m.ceremony().clash.rival < 0);
    // the referee walks up to him and shows it: an ordinary red
    float shown = -1.0f;
    for (float t = 0.0f; t < 12.0f && shown < 0.0f; t += kDt) {
      m.step();
      if (m.ceremony().kind == CeremonyKind::Card && m.ceremony().cardAt >= 0.0f) shown = t;
    }
    CHECK(shown >= 0.0f && shown < 7.0f);
    CHECK(playsOn(m));
    CHECK_EQ(m.stats.cards.size(), cards + 1);
  }
}
