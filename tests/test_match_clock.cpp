// The clock of the half: one place decides how it runs (Match::clockMode)
// and one place moves it (Match::updateClock, once a step). In play it runs
// at the configured rate; through a stoppage shown in full (a goal
// celebrated, a card, a penalty, a free kick or a corner prepared and taken,
// a scene of the presentation) at exactly one game second a real second; in
// a replay, before a kick-off and once a half is over it does not move. It
// goes back to the configured rate by itself when the stoppage is over, also
// when what was being shown is cut short.
#include <cmath>
#include <cstdio>
#include <functional>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& clockDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("clock-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

// A CPU match of 5-minute halves (the clock at 9 game seconds a real second
// in play), stopped before its kick-off.
Match makeMatch(uint64_t seed, float halfMinutes = 5.0f) {
  Database& db = clockDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = halfMinutes;
  cfg.seed = seed;
  return Match(cfg);
}

constexpr int kModes = 4;

// Steps a match and keeps, for each clock mode, the real seconds spent in it
// and the clock seconds that passed in it; and every step whose clock moved
// other than its mode said (never expected).
struct ClockWatch {
  double real[kModes] = {};
  double game[kModes] = {};
  int wrong = 0;
  int steps = 0;
  void step(Match& m) {
    const ClockMode mode = m.clockMode();
    const double speed = m.clockSpeed();
    const double before = m.clockSeconds();
    m.step();
    const double moved = static_cast<double>(m.clockSeconds()) - before;
    real[static_cast<int>(mode)] += kDt;
    game[static_cast<int>(mode)] += moved;
    if (std::fabs(moved - kDt * speed) > 1e-3) {
      if (wrong < 5)
        std::printf("    passo %d (%s): o relógio andou %.4f s, devia %.4f s\n", steps, clockModeName(mode), moved, kDt * speed);
      ++wrong;
    }
    ++steps;
  }
  // until `done` or `seconds`; true when done
  bool run(Match& m, float seconds, const std::function<bool(const Match&)>& done = {}) {
    for (int k = 0; k < static_cast<int>(seconds * 60.0f); ++k) {
      if (done && done(m)) return true;
      step(m);
    }
    return done && done(m);
  }
  double realIn(ClockMode md) const { return real[static_cast<int>(md)]; }
  double gameIn(ClockMode md) const { return game[static_cast<int>(md)]; }
  void print(const char* what) const {
    std::printf("  %s:", what);
    for (int k = 0; k < kModes; ++k)
      if (real[k] > 0.0)
        std::printf(" %s %.2f s reais -> %.2f s de jogo;", clockModeName(static_cast<ClockMode>(k)), real[k], game[k]);
    std::printf("\n");
  }
};

bool inPlay(const Match& m) { return m.phase() == Phase::Play; }

// An outfield player of `team` nearest the middle of the pitch.
int midfielder(const Match& m, int team) {
  int best = -1;
  float bd = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    const MatchPlayer& p = m.players[static_cast<size_t>(i)];
    if (!p.active || p.keeper) continue;
    float d = len(p.body.pos);
    if (d < bd) bd = d, best = i;
  }
  return best;
}

}  // namespace

TEST_CASE("relógio: parado antes do pontapé inicial; em jogo, a velocidade configurada (sem cenas, igual a antes)") {
  Match m = makeMatch(3);
  REQUIRE(m.phase() == Phase::Kickoff);
  CHECK(m.clockMode() == ClockMode::Stopped);
  CHECK(m.clockSpeed() == 0.0f);
  ClockWatch w;
  REQUIRE(w.run(m, 15.0f, inPlay));
  CHECK(w.gameIn(ClockMode::Stopped) == 0.0);  // the kick-off waited for: no time passed
  CHECK(m.clockSeconds() < 0.2f);
  // in play: 45 game minutes in the 5 real minutes of the half
  CHECK(m.clockMode() == ClockMode::Gameplay);
  CHECK(std::fabs(m.clockSpeed() - 9.0f) < 1e-5f);
  ClockWatch play;
  for (int k = 0; k < 60 * 4; ++k) {
    if (m.phase() == Phase::Play) play.step(m);
    else m.step();
  }
  play.print("em jogo");
  REQUIRE(play.realIn(ClockMode::Gameplay) > 1.0);
  CHECK(std::fabs(play.gameIn(ClockMode::Gameplay) / play.realIn(ClockMode::Gameplay) - 9.0) < 1e-3);
  CHECK_EQ(play.wrong, 0);
  // the rate is the configured one: 45-minute halves are played in real time
  Match real = makeMatch(3, 45.0f);
  ClockWatch rw;
  REQUIRE(rw.run(real, 15.0f, inPlay));
  CHECK(std::fabs(real.clockSpeed() - 1.0f) < 1e-5f);
}

TEST_CASE("relógio: comemoração do gol a 1 s por s (não parado, não acelerado); o pontapé inicial parado; depois a velocidade normal") {
  for (uint64_t seed : {4u, 5u}) {
    Match m = makeMatch(seed);
    ClockWatch w;
    REQUIRE(w.run(m, 15.0f, inPlay));
    w.run(m, 3.0f);
    REQUIRE(m.phase() == Phase::Play);
    const float atGoal = m.clockSeconds();
    MatchAccess::scoreGoal(m, midfielder(m, 0));
    REQUIRE(m.phase() == Phase::GoalPause);
    CHECK(m.clockMode() == ClockMode::Cutscene);
    CHECK(m.clockSpeed() == 1.0f);
    // the whole celebration: one game second a real second
    ClockWatch party;
    party.run(m, 30.0f, [](const Match& mm) { return mm.phase() != Phase::GoalPause; });
    REQUIRE(m.phase() == Phase::Kickoff);
    party.print("comemoração");
    CHECK(party.realIn(ClockMode::Cutscene) > 3.0);
    CHECK(std::fabs(party.gameIn(ClockMode::Cutscene) - party.realIn(ClockMode::Cutscene)) < 1e-3);
    CHECK(std::fabs((m.clockSeconds() - atGoal) - static_cast<float>(party.realIn(ClockMode::Cutscene))) < 0.02f);
    CHECK_EQ(party.wrong, 0);
    // waiting for the kick-off: stopped; then play at the configured rate
    ClockWatch ko;
    REQUIRE(ko.run(m, 15.0f, inPlay));
    CHECK(ko.gameIn(ClockMode::Stopped) == 0.0);
    CHECK(ko.realIn(ClockMode::Cutscene) == 0.0);
    CHECK(m.clockMode() == ClockMode::Gameplay);
    CHECK(std::fabs(m.clockSpeed() - m.clockRate()) < 1e-5f);
    CHECK_EQ(ko.wrong, 0);
  }
}

TEST_CASE("relógio: cartão e falta a 1 s por s da marcação até a cobrança ser jogada; depois a velocidade normal") {
  int checked = 0;
  for (uint64_t seed : {6u, 7u, 8u}) {
    Match m = makeMatch(seed);
    ClockWatch w;
    REQUIRE(w.run(m, 15.0f, inPlay));
    w.run(m, 3.0f);
    if (m.phase() != Phase::Play) continue;
    const int off = midfielder(m, 0), vic = midfielder(m, 1);
    MatchAccess::foul(m, off, vic, 0.9f);  // a yellow card and a free kick
    REQUIRE(m.phase() == Phase::Restart);
    REQUIRE(m.restart.kind == RestartKind::FreeKick);
    REQUIRE(m.ceremony().kind == CeremonyKind::Card);
    CHECK(m.clockMode() == ClockMode::Cutscene);
    // the card shown
    ClockWatch card;
    card.run(m, 30.0f, [](const Match& mm) { return mm.ceremony().kind != CeremonyKind::Card; });
    REQUIRE(m.ceremony().kind != CeremonyKind::Card);
    // the free kick prepared and taken
    ClockWatch kick;
    REQUIRE(kick.run(m, 40.0f, inPlay));
    const bool flying = m.setPieceInFlight();
    CHECK(flying);  // just struck: still the set piece
    // its kick played on: back to the configured rate by itself
    ClockWatch after;
    after.run(m, Match::kSetPieceFlightMax + 0.5f, [](const Match& mm) { return !mm.setPieceInFlight(); });
    CHECK(!m.setPieceInFlight());
    ClockWatch play;
    play.run(m, 1.0f);
    card.print("cartão");
    kick.print("falta até a cobrança");
    after.print("bola da cobrança a caminho");
    CHECK(card.realIn(ClockMode::Cutscene) > 2.0);
    CHECK(card.realIn(ClockMode::Gameplay) == 0.0);
    CHECK(std::fabs(card.gameIn(ClockMode::Cutscene) - card.realIn(ClockMode::Cutscene)) < 1e-3);
    CHECK(kick.realIn(ClockMode::Gameplay) == 0.0);  // never raced while the free kick was set up
    CHECK(std::fabs(kick.gameIn(ClockMode::Cutscene) - kick.realIn(ClockMode::Cutscene)) < 1e-3);
    CHECK(after.realIn(ClockMode::Gameplay) == 0.0);
    CHECK(after.realIn(ClockMode::Cutscene) <= Match::kSetPieceFlightMax + 0.05);
    if (m.phase() == Phase::Play) CHECK(play.realIn(ClockMode::Gameplay) > 0.0);
    CHECK_EQ(card.wrong + kick.wrong + after.wrong + play.wrong, 0);
    ++checked;
  }
  CHECK(checked >= 2);
}

TEST_CASE("relógio: pênalti — preparação, cobrança e a bola até o desfecho a 1 s por s") {
  int checked = 0;
  for (uint64_t seed : {9u, 10u, 11u}) {
    Match m = makeMatch(seed);
    ClockWatch w;
    REQUIRE(w.run(m, 15.0f, inPlay));
    w.run(m, 2.0f);
    if (m.phase() != Phase::Play) continue;
    // a foul in the defending team's box: a penalty (no card)
    const int off = midfielder(m, 0), vic = midfielder(m, 1);
    const float own = static_cast<float>(-m.attackDir(0));
    m.players[static_cast<size_t>(vic)].body.pos = Vector2{own * (kHalfLength - 9.0f), 4.0f};
    m.players[static_cast<size_t>(off)].body.pos = Vector2{own * (kHalfLength - 9.6f), 4.5f};
    MatchAccess::foul(m, off, vic, 0.5f);
    REQUIRE(m.phase() == Phase::Restart);
    REQUIRE(m.restart.kind == RestartKind::Penalty);
    CHECK(m.clockMode() == ClockMode::Cutscene);
    ClockWatch prep;
    REQUIRE(prep.run(m, 60.0f, inPlay));  // the taker fetches it, puts it on the spot, runs up and strikes it
    ClockWatch flight;
    flight.run(m, 6.0f, [](const Match& mm) { return mm.phase() != Phase::Play || !mm.setPieceInFlight(); });
    prep.print("pênalti até o chute");
    flight.print("o chute até o desfecho");
    CHECK(prep.realIn(ClockMode::Cutscene) > 3.0);
    CHECK(prep.realIn(ClockMode::Gameplay) == 0.0);
    CHECK(std::fabs(prep.gameIn(ClockMode::Cutscene) - prep.realIn(ClockMode::Cutscene)) < 1e-3);
    CHECK(flight.realIn(ClockMode::Gameplay) == 0.0);  // saved, scored or wide: never raced on the way
    CHECK_EQ(prep.wrong + flight.wrong, 0);
    ++checked;
  }
  CHECK(checked >= 2);
}

TEST_CASE("relógio: escanteio a 1 s por s até alguém tocar na bola; lateral e tiro de meta na velocidade normal") {
  Match m = makeMatch(12);
  ClockWatch w;
  REQUIRE(w.run(m, 15.0f, inPlay));
  w.run(m, 2.0f);
  REQUIRE(m.phase() == Phase::Play);
  // a corner: prepared and taken at 1:1, its cross too, until somebody plays it
  const float att = static_cast<float>(m.attackDir(0));
  MatchAccess::startRestart(m, RestartKind::Corner, 0, Vector2{att * (kHalfLength - 0.35f), kHalfWidth - 0.35f});
  CHECK(m.clockMode() == ClockMode::Cutscene);
  ClockWatch corner;
  REQUIRE(corner.run(m, 40.0f, inPlay));
  ClockWatch cross;
  cross.run(m, 6.0f, [](const Match& mm) { return !mm.setPieceInFlight(); });
  corner.print("escanteio até a cobrança");
  cross.print("o cruzamento até o primeiro toque");
  CHECK(corner.realIn(ClockMode::Gameplay) == 0.0);
  CHECK(std::fabs(corner.gameIn(ClockMode::Cutscene) - corner.realIn(ClockMode::Cutscene)) < 1e-3);
  CHECK(cross.realIn(ClockMode::Gameplay) == 0.0);
  CHECK_EQ(corner.wrong + cross.wrong, 0);

  // a throw-in and a goal kick (quick restarts): the configured rate
  for (RestartKind k : {RestartKind::ThrowIn, RestartKind::GoalKick}) {
    ClockWatch back;
    back.run(m, 20.0f, inPlay);
    Vector2 spot = k == RestartKind::ThrowIn ? Vector2{0.0f, kHalfWidth} : Vector2{-att * (kHalfLength - 5.5f), 0.0f};
    MatchAccess::startRestart(m, k, k == RestartKind::ThrowIn ? 0 : 1, spot);
    CHECK(m.clockMode() == ClockMode::Gameplay);
    CHECK(std::fabs(m.clockSpeed() - m.clockRate()) < 1e-5f);
    ClockWatch r;
    r.run(m, 2.0f);
    CHECK(r.realIn(ClockMode::Cutscene) == 0.0);
    CHECK_EQ(r.wrong, 0);
  }
}

TEST_CASE("relógio: a apresentação — cena a 1 s por s, replay congelado (mesmo se a partida andasse), ao vivo de volta ao normal") {
  Match m = makeMatch(13);
  ClockWatch w;
  REQUIRE(w.run(m, 15.0f, inPlay));
  // a throw-in shown as a scene: 1:1 while it is on screen
  MatchAccess::startRestart(m, RestartKind::ThrowIn, 0, Vector2{5.0f, kHalfWidth});
  m.setPresentation(Presentation::Scene);
  CHECK(m.clockMode() == ClockMode::Cutscene);
  ClockWatch scene;
  scene.run(m, 1.5f);
  CHECK(std::fabs(scene.gameIn(ClockMode::Cutscene) - 1.5) < 0.02);
  // a replay: nothing moves the clock, whatever the phase
  m.setPresentation(Presentation::Replay);
  CHECK(m.clockMode() == ClockMode::Replay);
  CHECK(m.clockSpeed() == 0.0f);
  const float frozen = m.clockSeconds();
  ClockWatch replay;
  replay.run(m, 2.0f);
  CHECK(m.clockSeconds() == frozen);
  // back to the match: the scene over, the throw-in at the configured rate
  m.setPresentation(Presentation::Live);
  if (m.phase() == Phase::Restart && m.restart.kind == RestartKind::ThrowIn) CHECK(m.clockMode() == ClockMode::Gameplay);
  CHECK_EQ(scene.wrong + replay.wrong, 0);
}

TEST_CASE("relógio: cena interrompida — pular o cartão mantém a falta a 1 s por s; o fim do tempo para tudo; nunca duas contagens") {
  Match m = makeMatch(14);
  ClockWatch w;
  REQUIRE(w.run(m, 15.0f, inPlay));
  w.run(m, 2.0f);
  REQUIRE(m.phase() == Phase::Play);
  MatchAccess::foul(m, midfielder(m, 0), midfielder(m, 1), 0.9f);
  REQUIRE(m.ceremony().kind == CeremonyKind::Card);
  w.run(m, 1.0f);
  REQUIRE(m.skipCeremony());  // cut short: the free kick is still to be taken
  CHECK(m.ceremony().kind == CeremonyKind::None);
  CHECK(m.clockMode() == ClockMode::Cutscene);
  ClockWatch rest;
  REQUIRE(rest.run(m, 40.0f, inPlay));
  CHECK(rest.realIn(ClockMode::Gameplay) == 0.0);
  CHECK_EQ(rest.wrong, 0);
  // a goal celebrated when the half is ended: stopped, nothing more counted
  w.run(m, 1.0f);
  if (m.phase() == Phase::Play) {
    MatchAccess::scoreGoal(m, midfielder(m, 0));
    w.run(m, 1.0f);
    REQUIRE(m.clockMode() == ClockMode::Cutscene);
    MatchAccess::endHalf(m);
    CHECK(m.clockMode() == ClockMode::Stopped);
    const float at = m.clockSeconds();
    ClockWatch over;
    over.run(m, 3.0f);
    CHECK(m.clockSeconds() == at);
  }
  // one step moves the clock once: as many seconds as its mode says, never two counts
  CHECK_EQ(w.wrong, 0);
}
