// End of a half (Laws 7 and 14): once the added time has been played the
// referee ends the half at the first moment the play allows. He does not blow
// in the middle of an attack in the final third, of a corner, or of a free
// kick or a throw-in in the attacking third, and never before a penalty has
// been taken and completed; with the ball in midfield, out for a goal kick,
// won back by the defence or in the keeper's hands, he ends it at once. He
// never waits for ever, blows once, and nothing happens after the whistle.
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& endDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("halfend-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

// Flamengo against Palmeiras, CPU x CPU, 5-minute halves, the ball in play
// (in the second half when asked).
Match makeMatch(uint64_t seed, bool secondHalf = false) {
  Database& db = endDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 5.0f;
  cfg.seed = seed;
  Match m(cfg);
  if (secondHalf) {
    MatchAccess::endHalf(m);
    m.continueAfterBreak();
  }
  for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) m.step();
  return m;
}

// 45 minutes and 3 added on the board.
constexpr float kHalfEnd = 45.0f * 60.0f + 3.0f * 60.0f;

// The added time runs out at the next step.
void timeRunsOut(Match& m) { MatchAccess::setClock(m, kHalfEnd, 3); }

bool ended(const Match& m) { return m.phase() == Phase::HalfTime || m.phase() == Phase::FullTime; }

// Outfield player of `team` closest to `p`.
int nearest(const Match& m, int team, Vector2 p) {
  int best = -1;
  float bestD = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    const MatchPlayer& q = m.players[static_cast<size_t>(i)];
    if (!q.active || q.keeper) continue;
    float d = dist(q.body.pos, p);
    if (d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

// Player i standing at `where` with the ball at his feet, facing the
// opponents' goal.
void giveBall(Match& m, int i, Vector2 where) {
  MatchPlayer& p = m.players[static_cast<size_t>(i)];
  float dir = static_cast<float>(m.attackDir(p.team));
  p.body.pos = where;
  p.body.vel = Vector2{0.0f, 0.0f};
  p.body.facing = dir > 0.0f ? 0.0f : PI;
  p.body.act = Act::None;
  p.body.holdingBall = false;
  p.kickPending = false;
  m.ball = BallState{};
  m.ball.pos = Vector3{where.x + 0.5f * dir, kBallRadius, where.y};
  m.owner = i;
  m.lastTouch = i;
  m.lastTeam = p.team;
  m.shotInFlight = false;
  m.passPending = false;
  m.advantage = false;
}

// The opponents of `team` kept `r` metres from `p`: an attack nobody stops,
// for as long as a test needs it.
void clearAround(Match& m, int team, Vector2 p, float r) {
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    MatchPlayer& q = m.players[static_cast<size_t>(m.first(other(team)) + k)];
    Vector2 d{q.body.pos.x - p.x, q.body.pos.y - p.y};
    float l = std::sqrt(d.x * d.x + d.y * d.y);
    if (l >= r) continue;
    Vector2 n = l > 0.01f ? Vector2{d.x / l, d.y / l} : Vector2{0.0f, 1.0f};
    q.body.pos = Vector2{p.x + n.x * r, p.y + n.y * r};
    q.body.vel = Vector2{0.0f, 0.0f};
  }
}

struct Timed {
  float t;
  MatchEvent e;
};

// The match played until the half ends or `limit` seconds pass (`each` runs
// before every step), with every event and when it happened.
struct Ending {
  bool ended = false;
  float after = 0.0f;  // seconds played
  std::vector<Timed> events;
  int find(EventType type, int from = 0) const {
    for (size_t k = static_cast<size_t>(from); k < events.size(); ++k)
      if (events[k].e.type == type) return static_cast<int>(k);
    return -1;
  }
  int count(EventType type) const {
    int n = 0;
    for (const auto& te : events) n += te.e.type == type ? 1 : 0;
    return n;
  }
};

Ending playOut(Match& m, float limit, const std::function<void(Match&)>& each = {}) {
  Ending r;
  for (int k = 0; k < static_cast<int>(limit * 60.0f) && !ended(m); ++k) {
    if (each) each(m);
    m.step();
    r.after += kDt;
    for (const auto& e : m.events) r.events.push_back({r.after, e});
  }
  r.ended = ended(m);
  return r;
}

// The whistle ended the half: one end event, after the time was up, and the
// whistle is the last thing that happened.
void checkWhistle(const Match& m, const Ending& r) {
  CHECK(r.ended);
  CHECK_EQ(r.count(EventType::HalfTime) + r.count(EventType::FullTime), 1);
  CHECK(m.clockSeconds() >= kHalfEnd);  // never before the time
  REQUIRE(!r.events.empty());
  const MatchEvent& last = r.events.back().e;
  CHECK(last.type == EventType::Whistle && last.extra >= 200);
}

// What the ball itself makes as it bounces and hits things (sounds, the net
// it shakes): all that may come after the whistle.
bool ballSound(EventType t) {
  return t == EventType::Bounce || t == EventType::Post || t == EventType::Crossbar || t == EventType::Net ||
         t == EventType::OuterNet || t == EventType::Boards;
}

int kicksOf(const Ending& r, int team, int from, int to) {
  int n = 0;
  for (int k = std::max(0, from); k < to && k < static_cast<int>(r.events.size()); ++k)
    if (r.events[static_cast<size_t>(k)].e.type == EventType::Kick && r.events[static_cast<size_t>(k)].e.team == team) ++n;
  return n;
}

}  // namespace

TEST_CASE("fim do tempo: bola no meio-campo sem ataque — o árbitro encerra na hora, nem antes nem depois") {
  for (bool second : {false, true}) {
    Match m = makeMatch(5, second);
    float dir = static_cast<float>(m.attackDir(0));
    int mid = nearest(m, 0, Vector2{0.0f, 0.0f});
    REQUIRE(mid >= 0);
    auto inMidfield = [&](Match& mm) { giveBall(mm, mid, Vector2{-4.0f * dir, 0.0f}); };
    // two seconds before the end of the added time nothing ends
    MatchAccess::setClock(m, kHalfEnd - 2.0f * m.clockRate(), 3);
    Ending early = playOut(m, 1.5f, inMidfield);
    CHECK(!early.ended);
    CHECK(m.clockSeconds() < kHalfEnd);
    // the time runs out with the ball in midfield: the half ends at once
    timeRunsOut(m);
    Ending r = playOut(m, 3.0f, inMidfield);
    checkWhistle(m, r);
    CHECK(r.after < 0.05f);
    CHECK(m.phase() == (second ? Phase::FullTime : Phase::HalfTime));
    std::printf("    %s tempo, bola no meio-campo: apito %.2f s depois do fim dos acréscimos\n", second ? "2º" : "1º", r.after);
  }
}

TEST_CASE("fim do tempo: ataque no campo de ataque continua enquanto a jogada dura; a bola sai e o árbitro encerra") {
  Match m = makeMatch(7, true);
  float dir = static_cast<float>(m.attackDir(0));
  Vector2 spot{dir * 30.0f, 6.0f};  // the final third
  int st = nearest(m, 0, spot);
  REQUIRE(st >= 0);
  timeRunsOut(m);
  // the attack goes on for 8 seconds: no whistle
  Ending attack = playOut(m, 8.0f, [&](Match& mm) {
    giveBall(mm, st, spot);
    clearAround(mm, 0, spot, 9.0f);
  });
  CHECK(!attack.ended);
  CHECK(m.overtime() > 7.5f);
  // then a cross goes out behind the goal line: goal kick, and the end
  m.owner = -1;
  m.ball.pos = Vector3{dir * (kHalfLength - 2.5f), kBallRadius, 14.0f};
  m.ball.vel = Vector3{dir * 9.0f, 0.0f, 0.0f};
  m.ball.onGround = true;
  m.lastTouch = st;
  m.lastTeam = 0;
  Ending out = playOut(m, 5.0f);
  checkWhistle(m, out);
  int goalKick = -1;
  for (size_t k = 0; k < out.events.size(); ++k)
    if (out.events[k].e.type == EventType::Out && out.events[k].e.extra == static_cast<int>(RestartKind::GoalKick)) goalKick = static_cast<int>(k);
  int end = out.find(EventType::FullTime);
  REQUIRE(goalKick >= 0);
  CHECK(end > goalKick);  // after the ball went out, not before
  float gap = out.events[static_cast<size_t>(end)].t - out.events[static_cast<size_t>(goalKick)].t;
  CHECK(gap >= halfend::kWhistleGap - 0.05f);
  CHECK(gap < halfend::kWhistleGap + 0.1f);
  std::printf("    ataque continuou %.1f s após o tempo; bola saiu (tiro de meta) e o apito veio %.2f s depois\n", attack.after, gap);
}

TEST_CASE("fim do tempo: a defesa recupera a bola ou o goleiro a segura — o árbitro encerra") {
  // a defender with the ball in his own third
  {
    Match m = makeMatch(11);
    float dir1 = static_cast<float>(m.attackDir(1));
    Vector2 spot{-dir1 * 38.0f, -10.0f};
    int d = nearest(m, 1, spot);
    timeRunsOut(m);
    Ending r = playOut(m, 2.0f, [&](Match& mm) { giveBall(mm, d, spot); });
    checkWhistle(m, r);
    CHECK(r.after < 0.05f);
  }
  // the keeper with the ball in his hands
  {
    Match m = makeMatch(12);
    int gk = m.keeperOf(1);
    REQUIRE(gk >= 0);
    timeRunsOut(m);
    Ending r = playOut(m, 2.0f, [&](Match& mm) {
      giveBall(mm, gk, mm.players[static_cast<size_t>(gk)].body.pos);
      mm.players[static_cast<size_t>(gk)].body.holdingBall = true;
      mm.players[static_cast<size_t>(gk)].body.act = Act::GkHold;
    });
    checkWhistle(m, r);
    CHECK(r.after < 0.05f);
  }
}

TEST_CASE("fim do tempo: o árbitro não espera para sempre — um ataque que não acaba é encerrado") {
  Match m = makeMatch(9);
  float dir = static_cast<float>(m.attackDir(0));
  Vector2 spot{dir * 34.0f, -4.0f};
  int st = nearest(m, 0, spot);
  timeRunsOut(m);
  Ending r = playOut(m, 90.0f, [&](Match& mm) {
    giveBall(mm, st, spot);
    clearAround(mm, 0, spot, 9.0f);
  });
  checkWhistle(m, r);
  CHECK(r.after >= halfend::kPlayOn - 0.05f);
  CHECK(r.after <= halfend::kPlayOn + 0.1f);
  std::printf("    ataque sem fim: encerrado %.1f s depois do fim dos acréscimos\n", r.after);
}

TEST_CASE("fim do tempo: pênalti é cobrado e concluído antes do apito, sem rebote (Regras 7.4 e 14)") {
  int goals = 0, others = 0;
  for (uint64_t seed : {3ull, 8ull, 13ull, 21ull, 34ull, 55ull, 89ull, 144ull}) {
    Match m = makeMatch(seed);
    float dir = static_cast<float>(m.attackDir(0));
    Vector2 spot{dir * 40.0f, 3.0f};
    int st = nearest(m, 0, spot);
    // the time runs out during an attack, and the attacker is brought down in the area
    timeRunsOut(m);
    Ending attack = playOut(m, 0.3f, [&](Match& mm) {
      giveBall(mm, st, spot);
      clearAround(mm, 0, spot, 9.0f);
    });
    REQUIRE(!attack.ended);
    MatchAccess::startRestart(m, RestartKind::Penalty, 0, Vector2{dir * (kHalfLength - kPenaltySpot), 0.0f});
    Ending r = playOut(m, 40.0f);
    checkWhistle(m, r);
    int kick = -1;
    for (size_t k = 0; k < r.events.size() && kick < 0; ++k)
      if (r.events[k].e.type == EventType::Kick && r.events[k].e.extra == static_cast<int>(KickType::Penalty)) kick = static_cast<int>(k);
    int end = r.find(EventType::HalfTime);
    REQUIRE(kick >= 0);  // taken, however long it took
    CHECK(end > kick);   // before the end
    // completed: nobody plays the ball again before the whistle (no follow-up)
    CHECK_EQ(kicksOf(r, 0, kick + 1, end) + kicksOf(r, 1, kick + 1, end), 0);
    if (r.find(EventType::Goal, kick) >= 0) {
      ++goals;
      CHECK(r.find(EventType::Kickoff, kick) < 0);  // the half ends after the goal, without a kick-off
    } else {
      ++others;
      CHECK(r.events[static_cast<size_t>(end)].t - r.events[static_cast<size_t>(kick)].t < 9.0f);
    }
  }
  std::printf("    pênaltis com o tempo esgotado: %d gols, %d defendidos ou para fora; todos cobrados e concluídos\n", goals, others);
  CHECK(goals > 0);
}

TEST_CASE("fim do tempo: cartão ou pênalti durante os acréscimos somam o tempo perdido (Regra 7.3)") {
  Match m = makeMatch(15);
  float dir = static_cast<float>(m.attackDir(0));
  MatchAccess::setClock(m, kHalfEnd - 60.0f, 3);
  CHECK(!m.timeUp());
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, Vector2{dir * (kHalfLength - kPenaltySpot), 0.0f});
  MatchAccess::setClock(m, kHalfEnd + 5.0f, 3);
  CHECK(!m.timeUp());  // the 30 s the penalty takes are played on top
  MatchAccess::setClock(m, kHalfEnd + 31.0f, 3);
  CHECK(m.timeUp());
}

TEST_CASE("fim do tempo: escanteio conquistado no fim é cobrado e a jogada concluída") {
  for (uint64_t seed : {4ull, 10ull, 16ull, 22ull}) {
    Match m = makeMatch(seed);
    float dir = static_cast<float>(m.attackDir(0));
    timeRunsOut(m);
    MatchAccess::startRestart(m, RestartKind::Corner, 0,
                              Vector2{dir * (kHalfLength - 0.35f), (seed % 2 ? 1.0f : -1.0f) * (kHalfWidth - 0.35f)});
    Ending r = playOut(m, 60.0f);
    checkWhistle(m, r);
    int kick = r.find(EventType::Kick);
    int end = r.find(EventType::HalfTime);
    REQUIRE(kick >= 0);
    CHECK_EQ(r.events[static_cast<size_t>(kick)].e.team, 0);  // the corner itself
    CHECK(end > kick);
    float play = r.events[static_cast<size_t>(end)].t - r.events[static_cast<size_t>(kick)].t;
    CHECK(play > 0.3f);  // not blown as it was struck: the ball is played
    // the play may win another set piece (a second corner) while it lasts, but
    // the referee does not wait for ever
    CHECK(r.after <= halfend::kOvertimeCap + halfend::kShotWait + 0.1f);
    int setPieces = 0;
    for (const auto& te : r.events)
      if (te.e.type == EventType::Whistle && (te.e.extra == static_cast<int>(RestartKind::Corner) ||
                                              te.e.extra == static_cast<int>(RestartKind::FreeKick) ||
                                              te.e.extra == static_cast<int>(RestartKind::ThrowIn)))
        ++setPieces;
    std::printf("    escanteio: cobrado %.1f s depois do fim do tempo, jogada de %.1f s até o apito (%d bola(s) parada(s) na sequência)\n",
                r.events[static_cast<size_t>(kick)].t, play, 1 + setPieces);
  }
}

TEST_CASE("fim do tempo: falta e lateral no terço de ataque são cobrados; no campo de defesa o jogo acaba") {
  struct Case {
    RestartKind kind;
    float depth, side;
    bool taken;
    const char* name;
  };
  const Case cases[] = {
      {RestartKind::FreeKick, 26.0f, 6.0f, true, "falta perto da área"},
      {RestartKind::FreeKick, -12.0f, 3.0f, false, "falta no próprio campo"},
      {RestartKind::ThrowIn, 32.0f, kHalfWidth, true, "lateral no ataque"},
      {RestartKind::ThrowIn, -20.0f, -kHalfWidth, false, "lateral na defesa"},
  };
  for (const Case& c : cases) {
    Match m = makeMatch(14);
    float dir = static_cast<float>(m.attackDir(0));
    timeRunsOut(m);
    MatchAccess::startRestart(m, c.kind, 0, Vector2{dir * c.depth, c.side});
    Ending r = playOut(m, 45.0f);
    checkWhistle(m, r);
    int end = r.find(EventType::HalfTime);
    int kicks = kicksOf(r, 0, 0, end);
    if (c.taken) {
      CHECK(kicks >= 1);
    } else {
      CHECK_EQ(kicks, 0);
      CHECK(r.after < halfend::kWhistleGap + 0.1f);  // the end right after the whistle for it
    }
    std::printf("    %s: %s, apito %.1f s depois do fim do tempo\n", c.name, kicks > 0 ? "cobrado" : "não cobrado", r.after);
  }
}

TEST_CASE("fim do tempo: gol depois do tempo esgotado encerra após a comemoração, sem nova saída") {
  Match m = makeMatch(2, true);
  float dir = static_cast<float>(m.attackDir(0));
  Vector2 spot{dir * 36.0f, 2.0f};
  int st = nearest(m, 0, spot);
  timeRunsOut(m);
  Ending attack = playOut(m, 0.5f, [&](Match& mm) { giveBall(mm, st, spot); });
  REQUIRE(!attack.ended);
  MatchAccess::scoreGoal(m, st);
  Ending r = playOut(m, 12.0f);  // (a run to the flag, the celebration and the hug: some 10 s)
  checkWhistle(m, r);
  CHECK(m.phase() == Phase::FullTime);
  CHECK(r.find(EventType::Kickoff) < 0);
  CHECK(r.after > 3.0f);  // the celebration first
}

TEST_CASE("fim do tempo: o apito soa uma vez e nada acontece depois dele") {
  Match m = makeMatch(6, true);
  timeRunsOut(m);
  Ending r = playOut(m, 120.0f);
  checkWhistle(m, r);
  // the match tools may ask for the end again: it is not blown twice
  MatchAccess::endHalf(m);
  int after = 0;
  for (int k = 0; k < 60 * 5; ++k) {
    m.step();
    for (const auto& e : m.events) after += ballSound(e.type) ? 0 : 1;
  }
  CHECK_EQ(after, 0);
  CHECK(m.phase() == Phase::FullTime);
}

// Etapa 3, bug 2: the ball stayed frozen in the air when the whistle went
// with it flying. It goes on as physics takes it, out of the game.
TEST_CASE("fim do tempo: bola no ar no apito segue o voo, cai, quica e rola — sem gerar lances (1º e 2º tempo)") {
  for (bool second : {false, true}) {
    Match m = makeMatch(31, second);
    // a long ball high over midfield
    m.owner = -1;
    m.ball = BallState{};
    m.ball.pos = Vector3{-5.0f, 7.0f, 4.0f};
    m.ball.vel = Vector3{14.0f, 3.0f, -2.0f};
    m.ball.onGround = false;
    const int goals = m.teams[0].score + m.teams[1].score;
    MatchAccess::endHalf(m);
    const Phase ph = m.phase();
    CHECK(ph == (second ? Phase::FullTime : Phase::HalfTime));
    const Vector3 start = m.ball.pos;
    float landed = -1.0f;
    int bounces = 0, others = 0;
    for (int k = 0; k < 60 * 8; ++k) {
      m.step();
      for (const auto& e : m.events) {
        if (e.type == EventType::Bounce) ++bounces;
        else if (!ballSound(e.type)) ++others;
      }
      if (landed < 0.0f && m.ball.pos.y <= kBallRadius + 0.05f) landed = static_cast<float>(k + 1) * kDt;
    }
    std::printf("    %s tempo: a bola caiu %.2f s depois do apito, %d quique(s), andou %.1f m; agora a %.2f m/s, outros eventos %d\n",
                second ? "2º" : "1º", landed, bounces, m.ball.pos.x - start.x, m.ball.groundSpeed(), others);
    CHECK(landed > 0.8f && landed < 2.5f);  // from 7 m going up at 3 m/s: about 1.5 s
    CHECK(bounces >= 1);
    CHECK(m.ball.pos.x - start.x > 12.0f);  // it flew on, it did not stop in the air
    CHECK(m.ball.groundSpeed() < 4.0f);     // and slowed down on the grass
    CHECK_EQ(others, 0);                    // no throw-in, no goal kick, nobody plays it
    CHECK(m.phase() == ph);
    CHECK_EQ(m.teams[0].score + m.teams[1].score, goals);
  }
}

TEST_CASE("fim do tempo: chute a caminho do gol no apito vai para a rede, mas não é gol; o 2º tempo sai do centro") {
  Match m = makeMatch(32, false);
  const float end = static_cast<float>(m.attackDir(0));
  int shooter = nearest(m, 0, Vector2{end * 30.0f, 0.0f});
  m.owner = -1;
  m.ball = BallState{};
  m.ball.pos = Vector3{end * (kHalfLength - 12.0f), 1.0f, 0.5f};
  m.ball.vel = Vector3{end * 24.0f, 1.5f, 0.0f};
  m.ball.onGround = false;
  m.lastTouch = shooter;
  m.lastKicker = shooter;
  m.lastTeam = 0;
  m.shotInFlight = true;
  m.shotTeam = 0;
  const int score = m.teams[0].score;
  MatchAccess::endHalf(m);
  bool net = false;
  int others = 0;
  for (int k = 0; k < 60 * 3; ++k) {
    m.step();
    for (const auto& e : m.events) {
      if (e.type == EventType::Net) net = true;
      else if (!ballSound(e.type)) ++others;
    }
  }
  CHECK(net);                                        // the net shakes as it goes in
  CHECK_EQ(m.ball.inGoal, static_cast<int>(end));   // it is in there
  CHECK_EQ(m.teams[0].score, score);                 // after the whistle: not a goal
  CHECK_EQ(others, 0);
  CHECK(m.phase() == Phase::HalfTime);
  m.continueAfterBreak();
  m.step();
  CHECK(m.phase() == Phase::Kickoff);
  CHECK(std::fabs(m.ball.pos.x) < 0.01f);
  CHECK(std::fabs(m.ball.pos.z) < 0.01f);
  CHECK(m.ball.speed() < 0.01f);
}
