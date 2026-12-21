// Etapa 2.5: goal card under the scoreboard and the end of the generic
// notices in the middle of the screen (logic only: no window needed).
#include <cstdio>
#include <set>
#include <string>

#include "TestFramework.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchHud.hpp"
#include "matchday/ViewOptions.hpp"
#include "players/RatingModel.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& hudDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("hud-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig hudConfig(uint64_t seed) {
  Database& db = hudDb();
  MatchConfig cfg;
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("esp-racing-santander");
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 5.0f;
  cfg.seed = seed;
  return cfg;
}

matchday::MatchBundle hudBundle(const MatchConfig& cfg) {
  matchday::MatchBundle b;
  b.config = cfg;
  b.clubIds = {"bra-flamengo", "esp-racing-santander"};
  b.names = {"Flamengo", "Racing Santander"};
  b.shortNames = {"FLA", "RAC"};
  b.competition = "Amistoso";
  return b;
}

// Records a goal the way Match::onGoal does and returns its event.
MatchEvent addGoal(Match& m, int team, int scorer, int minute, int added = 0, bool ownGoal = false, bool penalty = false) {
  GoalRecord g;
  g.team = team;
  g.scorer = scorer;
  g.ownGoal = ownGoal;
  g.penalty = penalty;
  g.minute = minute;
  g.added = added;
  const Player& p = m.players[static_cast<size_t>(scorer)].info;
  g.scorerName = p.shortName.empty() ? p.name : p.shortName;
  m.teams[team].score++;
  m.stats.goals.push_back(g);
  MatchEvent e;
  e.type = EventType::Goal;
  e.team = team;
  e.player = scorer;
  e.value = ownGoal ? 1.0f : 0.0f;
  return e;
}

void advance(matchday::MatchHud& hud, const Match& m, float seconds) {
  for (float t = 0.0f; t < seconds; t += kDt) hud.update(m, kDt);
}

}  // namespace

TEST_CASE("HUD: painel do gol com clube, jogador, minuto e gols do jogador na partida") {
  MatchConfig cfg = hudConfig(7);
  Match m(cfg);
  matchday::MatchHud hud;
  hud.init(hudBundle(cfg), hudDb());
  CHECK(!hud.goalCardActive());

  // first goal of the number 9 of the home side
  const int striker = 9, other = 7;
  hud.onEvent(addGoal(m, 0, striker, 23), m);
  REQUIRE(hud.goalCardActive());
  matchday::GoalCardInfo c = hud.goalCard();
  CHECK_EQ(c.goal, 0);
  CHECK_EQ(c.team, 0);
  CHECK_EQ(c.scorer, striker);
  CHECK_EQ(c.scorerTeam, 0);
  CHECK_EQ(c.scorerName, m.stats.goals[0].scorerName);
  CHECK(!c.scorerName.empty());
  CHECK_EQ(c.minute, std::string("23'"));
  CHECK_EQ(c.goalsInMatch, 1);
  CHECK_EQ(c.line, std::string("23' — 1 GOL NA PARTIDA"));
  CHECK_EQ(m.teams[0].score, 1);

  // the card stays for a while, then closes by itself
  advance(hud, m, 3.0f);
  CHECK(hud.goalCardActive());
  advance(hud, m, matchday::MatchHud::kGoalCardLength);
  CHECK(!hud.goalCardActive());

  // the same goal is never presented twice
  MatchEvent again;
  again.type = EventType::Goal;
  again.team = 0;
  again.player = striker;
  hud.onEvent(again, m);
  CHECK(!hud.goalCardActive());
  CHECK_EQ(hud.goalCardsShown(), 1);

  // second goal of the same player, in added time
  hud.onEvent(addGoal(m, 0, striker, 45, 2), m);
  c = hud.goalCard();
  CHECK_EQ(c.goal, 1);
  CHECK_EQ(c.goalsInMatch, 2);
  CHECK_EQ(c.line, std::string("45+2' — 2 GOLS NA PARTIDA"));
  CHECK_EQ(hud.goalCardsShown(), 2);

  // another player of the same club: his own count
  hud.onEvent(addGoal(m, 0, other, 60, 0, false, true), m);
  c = hud.goalCard();
  CHECK_EQ(c.goalsInMatch, 1);
  CHECK_EQ(c.line, std::string("60' (PÊNALTI) — 1 GOL NA PARTIDA"));

  // own goal by an away defender: the home club is credited, the scorer's club is the away side
  const int awayDefender = kPlayersPerTeam + 3;
  hud.onEvent(addGoal(m, 0, awayDefender, 71, 0, true), m);
  c = hud.goalCard();
  CHECK_EQ(c.team, 0);
  CHECK_EQ(c.scorerTeam, 1);
  CHECK(c.ownGoal);
  CHECK_EQ(c.goalsInMatch, 0);
  CHECK_EQ(c.line, std::string("71' — GOL CONTRA"));

  // the striker's goals are still two (the own goal does not count for anyone)
  matchday::GoalCardInfo first = matchday::goalCardInfo(m, 1);
  CHECK_EQ(first.goalsInMatch, 2);
  // a substitute who took over the striker's index starts from zero
  m.players[static_cast<size_t>(striker)].info.shortName = "Reserva";
  m.players[static_cast<size_t>(striker)].info.name = "Reserva";
  hud.onEvent(addGoal(m, 0, striker, 80), m);
  CHECK_EQ(hud.goalCard().goalsInMatch, 1);
  // out of range: nothing to show
  CHECK_EQ(matchday::goalCardInfo(m, 99).goal, -1);
  // a goal in the records is presented even when its event was not seen
  addGoal(m, 1, kPlayersPerTeam + 9, 85);
  hud.update(m, kDt);
  CHECK(hud.goalCardActive());
  CHECK_EQ(hud.goalCard().goal, 5);
  CHECK_EQ(hud.goalCard().team, 1);
  hud.update(m, kDt);
  CHECK_EQ(hud.goalCardsShown(), 6);
  // every goal stays in the match records
  CHECK_EQ(m.stats.goals.size(), static_cast<size_t>(6));
  CHECK_EQ(hud.goalCardsShown(), 6);
}

TEST_CASE("HUD: sem avisos genéricos de defesa, trave, gol, reinícios e acréscimos; avisos do árbitro ficam") {
  MatchConfig cfg = hudConfig(8);
  Match m(cfg);
  matchday::MatchHud hud;
  hud.init(hudBundle(cfg), hudDb());
  auto event = [](EventType t, int team = 0, int player = 4, float value = 0.0f) {
    MatchEvent e;
    e.type = t;
    e.team = team;
    e.player = player;
    e.value = value;
    return e;
  };
  for (EventType t : {EventType::Save, EventType::Post, EventType::Crossbar, EventType::HalfTime, EventType::FullTime, EventType::Net,
                      EventType::Block, EventType::NearMiss, EventType::Kickoff, EventType::Out, EventType::Whistle}) {
    hud.onEvent(event(t, 1, kPlayersPerTeam, 30.0f), m);
    CHECK_EQ(hud.messageCount(), static_cast<size_t>(0));
  }
  // a whole match of restarts and added time: no notice except the referee's
  // decisions; the substitutions get a card of their own
  int decisions = 0, subs = 0;
  std::set<std::string> seen;
  for (int k = 0; k < 60 * 60 * 14 && m.phase() != Phase::FullTime; ++k) {
    m.step();
    if (m.phase() == Phase::HalfTime && m.phaseTime() > 2.0f) m.continueAfterBreak();
    for (const MatchEvent& e : m.events) {
      size_t before = hud.messageCount();
      hud.onEvent(e, m);
      bool decision = e.type == EventType::Foul || e.type == EventType::Card || e.type == EventType::Offside ||
                      e.type == EventType::Advantage;
      if (decision) ++decisions;
      if (e.type == EventType::Substitution) {
        // the card: who comes on and who goes off, from the match records
        ++subs;
        const SubRecord& r = m.stats.subs.back();
        CHECK(hud.subCardActive());
        CHECK_EQ(hud.subCardsShown(), static_cast<int>(m.stats.subs.size()));
        const matchday::SubCardInfo& c = hud.lastSubCard();
        CHECK_EQ(c.on.name, r.inName);
        CHECK_EQ(c.off.name, r.outName);
        CHECK_EQ(c.on.number, r.inNumber);
        CHECK_EQ(c.off.number, r.outNumber);
      }
      if (!decision && e.type != EventType::Goal) CHECK(hud.messageCount() <= before);
    }
    hud.update(m, kDt);
    if (hud.messageCount() > 0) seen.insert(hud.lastMessage());
  }
  CHECK(m.phase() == Phase::FullTime);
  for (const char* generic : {"DEFESA!", "NA TRAVE!", "NO TRAVESSÃO!", "GOL!", "LATERAL", "ESCANTEIO", "TIRO DE META", "TIRO LIVRE",
                              "ACRÉSCIMOS", "FIM DE JOGO", "FIM DO PRIMEIRO TEMPO", "SEGUNDO TEMPO", "BOLA AO CHÃO"})
    CHECK(seen.count(generic) == 0);
  for (const std::string& t : seen)
    CHECK(t == "FALTA" || t == "CARTÃO AMARELO" || t == "CARTÃO VERMELHO" || t == "SEGUNDO AMARELO — EXPULSO" || t == "IMPEDIMENTO" ||
          t == "VANTAGEM" || t == "PÊNALTI");
  std::printf("    %d substituições na partida, %d cartões de substituição\n", subs, hud.subCardsShown());
  CHECK_EQ(hud.subCardsShown(), static_cast<int>(m.stats.subs.size()));
  CHECK_EQ(hud.goalCardsShown(), static_cast<int>(m.stats.goals.size()));
  // decisions of the referee are still noted (under the scoreboard)
  hud.onEvent(event(EventType::Offside, 1, kPlayersPerTeam + 9), m);
  CHECK_EQ(hud.lastMessage(), std::string("IMPEDIMENTO"));
  MatchEvent card = event(EventType::Card, 0, 5, 1.0f);
  hud.onEvent(card, m);
  CHECK_EQ(hud.lastMessage(), std::string("CARTÃO AMARELO"));
  (void)decisions;
}

namespace {

// Steps the match, handing its events to the HUD the way the match screen does.
void playFor(Match& m, matchday::MatchHud& hud, float seconds) {
  for (float t = 0.0f; t < seconds; t += kDt) {
    m.step();
    for (const MatchEvent& e : m.events) hud.onEvent(e, m);
    hud.update(m, kDt);
  }
}

std::string shownName(const Player& p) { return p.shortName.empty() ? p.name : p.shortName; }

}  // namespace

TEST_CASE("HUD: cartão de substituição — quem entra em cima, quem sai embaixo, com número, nome e posição reais") {
  MatchConfig cfg = hudConfig(21);
  cfg.cpuSubstitutions = false;  // only the changes made here
  Match m(cfg);
  matchday::MatchHud hud;
  hud.init(hudBundle(cfg), hudDb());
  CHECK(!hud.subCardActive());
  playFor(m, hud, 3.0f);

  // a change asked for in play: made at the next stoppage
  const int out = 7, bench = 2;
  const Player offInfo = m.players[out].info, onInfo = m.teams[0].bench[bench];
  REQUIRE(m.requestSubstitution(0, out, bench) == SubCheck::Ok);
  MatchAccess::startRestart(m, RestartKind::ThrowIn, 1, Vector2{-12.0f, kHalfWidth});
  for (int k = 0; k < 60 * 40 && m.stats.subs.empty(); ++k) playFor(m, hud, kDt);
  REQUIRE(m.stats.subs.size() == 1u);
  REQUIRE(hud.subCardActive());
  CHECK_EQ(hud.subCardsShown(), 1);
  matchday::SubCardInfo c = hud.subCard();
  const SubRecord& r = m.stats.subs[0];
  CHECK_EQ(c.sub, 0);
  CHECK_EQ(c.team, 0);
  CHECK(!c.halfTime);
  CHECK_EQ(c.minute, r.added > 0 ? str::fmt("%d+%d'", r.minute, r.added) : str::fmt("%d'", r.minute));
  // on top: the player coming on (the one now playing with that match index)
  CHECK_EQ(c.on.name, shownName(onInfo));
  CHECK_EQ(c.on.number, onInfo.number);
  CHECK(c.on.number > 0);
  CHECK_EQ(c.on.pos, ratingModel().position(onInfo.mainPos()).shortLabel);
  CHECK_EQ(m.players[out].info.id, onInfo.id);
  // below: the player going off
  CHECK_EQ(c.off.name, shownName(offInfo));
  CHECK_EQ(c.off.number, offInfo.number);
  CHECK(c.off.number > 0);
  CHECK_EQ(c.off.pos, ratingModel().position(offInfo.mainPos()).shortLabel);
  // no referee note for it: the card says it all
  CHECK(hud.lastMessage() != "SUBSTITUIÇÃO");

  // a note given while the card is up waits for it: nothing is lost
  MatchEvent foul;
  foul.type = EventType::Foul;
  foul.team = 1;
  foul.player = kPlayersPerTeam + 4;
  hud.onEvent(foul, m);
  CHECK_EQ(hud.lastMessage(), std::string("FALTA"));
  float waited = 0.0f;
  while (hud.subCardActive() && waited < 10.0f) {
    hud.update(m, kDt);
    waited += kDt;
  }
  CHECK(!hud.subCardActive());
  CHECK(waited <= matchday::MatchHud::kSubCardLength);
  CHECK_EQ(hud.lastMessage(), std::string("FALTA"));  // shown now, after the card
  advance(hud, m, 4.0f);
  CHECK_EQ(hud.messageCount(), static_cast<size_t>(0));
  // never shown twice
  advance(hud, m, 5.0f);
  CHECK(!hud.subCardActive());
  CHECK_EQ(hud.subCardsShown(), 1);
}

TEST_CASE("HUD: cartões de substituição do intervalo — esperam o 2º tempo e passam em fila, na ordem") {
  MatchConfig cfg = hudConfig(22);
  cfg.cpuSubstitutions = false;
  Match m(cfg);
  matchday::MatchHud hud;
  hud.init(hudBundle(cfg), hudDb());
  playFor(m, hud, 2.0f);
  MatchAccess::endHalf(m);
  REQUIRE(m.phase() == Phase::HalfTime);
  // three changes of the away side in the dressing room
  const int first = m.first(1);
  const int outs[3] = {first + 6, first + 8, first + 9};
  for (int k = 0; k < 3; ++k) REQUIRE(m.requestSubstitution(1, outs[k], k) == SubCheck::Ok);
  REQUIRE(m.stats.subs.size() == 3u);
  hud.update(m, kDt);
  CHECK_EQ(hud.subCardsShown(), 3);
  CHECK_EQ(hud.subCardsWaiting(), static_cast<size_t>(3));
  // the summary is on screen through the break: the cards wait
  advance(hud, m, 30.0f);
  CHECK_EQ(hud.subCardsWaiting(), static_cast<size_t>(3));
  CHECK(hud.subCardAge() == 0.0f);
  m.continueAfterBreak();
  REQUIRE(m.phase() != Phase::HalfTime);
  // one after the other, in the order made; the ones with more behind them are quicker
  for (int k = 0; k < 3; ++k) {
    REQUIRE(hud.subCardActive());
    const matchday::SubCardInfo c = hud.subCard();
    CHECK_EQ(c.sub, k);
    CHECK_EQ(c.team, 1);
    CHECK(c.halfTime);
    CHECK_EQ(c.minute, std::string("INTERVALO"));
    CHECK_EQ(c.on.name, m.stats.subs[static_cast<size_t>(k)].inName);
    CHECK_EQ(c.off.name, m.stats.subs[static_cast<size_t>(k)].outName);
    float length = k < 2 ? matchday::MatchHud::kSubCardQuick : matchday::MatchHud::kSubCardLength;
    advance(hud, m, length - 0.1f - hud.subCardAge());
    REQUIRE(hud.subCardActive());
    CHECK_EQ(hud.subCard().sub, k);  // still this one
    advance(hud, m, 0.15f);
    if (k < 2) {
      REQUIRE(hud.subCardActive());
      CHECK_EQ(hud.subCard().sub, k + 1);  // the next one right after
    }
  }
  CHECK(!hud.subCardActive());
  CHECK_EQ(hud.subCardsShown(), 3);
}

TEST_CASE("HUD: o cartão de substituição espera o painel do gol e encurta quando outra troca chega") {
  MatchConfig cfg = hudConfig(23);
  cfg.cpuSubstitutions = false;
  Match m(cfg);
  matchday::MatchHud hud;
  hud.init(hudBundle(cfg), hudDb());
  MatchAccess::endHalf(m);
  REQUIRE(m.requestSubstitution(0, 8, 0) == SubCheck::Ok);
  m.continueAfterBreak();
  hud.update(m, kDt);
  REQUIRE(hud.subCardActive());
  // a goal: its card takes the place under the scoreboard and the change waits
  advance(hud, m, 1.0f);
  float before = hud.subCardAge();
  hud.onEvent(addGoal(m, 1, kPlayersPerTeam + 9, 46), m);
  REQUIRE(hud.goalCardActive());
  advance(hud, m, 3.0f);
  CHECK(hud.subCardAge() == before);
  advance(hud, m, matchday::MatchHud::kGoalCardLength);
  CHECK(!hud.goalCardActive());
  CHECK(hud.subCardActive());
  CHECK(hud.subCardAge() > before);
  // late in its time another change comes: the first still ends with its
  // animation (never cut off), then the new one has its full time
  advance(hud, m, matchday::MatchHud::kSubCardLength - 0.3f - hud.subCardAge());
  float age = hud.subCardAge();
  REQUIRE(m.requestSubstitution(0, 9, 1) == SubCheck::Ok);  // made at this stoppage (the kick-off)
  for (int k = 0; k < 60 * 40 && m.stats.subs.size() < 2; ++k) {
    m.step();
    hud.update(m, 0.0f);  // the HUD sees the record without time passing
  }
  REQUIRE(m.stats.subs.size() == 2u);
  CHECK_EQ(hud.subCardsWaiting(), static_cast<size_t>(2));
  CHECK(hud.subCardAge() == age);
  advance(hud, m, 0.25f);
  CHECK_EQ(hud.subCard().sub, 0);  // still leaving
  advance(hud, m, 0.35f);
  REQUIRE(hud.subCardActive());
  CHECK_EQ(hud.subCard().sub, 1);
  advance(hud, m, matchday::MatchHud::kSubCardLength - 0.1f - hud.subCardAge());
  CHECK(hud.subCardActive());
  advance(hud, m, 0.2f);
  CHECK(!hud.subCardActive());
}

TEST_CASE("HUD: durante o replay (placar oculto) o painel do gol, a substituição e os avisos esperam e seguem depois") {
  MatchConfig cfg = hudConfig(29);
  cfg.cpuSubstitutions = false;
  Match m(cfg);
  matchday::MatchHud hud;
  hud.init(hudBundle(cfg), hudDb());
  const float goalCard = matchday::MatchHud::kGoalCardLength, subCard = matchday::MatchHud::kSubCardLength;

  // the goal card, 2 s in, then a replay longer than all of it: it waits
  hud.onEvent(addGoal(m, 0, 9, 12), m);
  hud.update(m, kDt);
  REQUIRE(hud.goalCardActive());
  advance(hud, m, 2.0f);
  m.setPresentation(Presentation::Replay);
  advance(hud, m, goalCard + 4.0f);
  CHECK(hud.goalCardActive());
  // back on screen it has the rest of its time, no more
  m.setPresentation(Presentation::Live);
  advance(hud, m, goalCard - 2.0f - 0.3f);
  CHECK(hud.goalCardActive());
  advance(hud, m, 0.5f);
  CHECK(!hud.goalCardActive());

  // a note of the referee
  MatchEvent off;
  off.type = EventType::Offside;
  off.team = 1;
  off.player = kPlayersPerTeam + 9;
  hud.onEvent(off, m);
  REQUIRE(hud.messageCount() == 1u);
  advance(hud, m, 1.0f);
  m.setPresentation(Presentation::Replay);
  advance(hud, m, 10.0f);
  CHECK_EQ(hud.messageCount(), static_cast<size_t>(1));
  m.setPresentation(Presentation::Live);
  advance(hud, m, 1.4f);
  CHECK_EQ(hud.messageCount(), static_cast<size_t>(1));  // 2.6 s on screen in all
  advance(hud, m, 0.4f);
  CHECK_EQ(hud.messageCount(), static_cast<size_t>(0));

  // a substitution card
  MatchAccess::endHalf(m);
  REQUIRE(m.requestSubstitution(0, 8, 0) == SubCheck::Ok);
  m.continueAfterBreak();
  hud.update(m, kDt);
  REQUIRE(hud.subCardActive());
  advance(hud, m, 1.0f);
  const float age = hud.subCardAge();
  m.setPresentation(Presentation::Replay);
  advance(hud, m, subCard + 4.0f);
  CHECK(hud.subCardActive());
  CHECK(hud.subCardAge() == age);
  m.setPresentation(Presentation::Live);
  advance(hud, m, subCard - age - 0.2f);
  CHECK(hud.subCardActive());
  advance(hud, m, 0.4f);
  CHECK(!hud.subCardActive());

  // a scene (not a replay) shows the scoreboard: nothing waits for it
  hud.onEvent(off, m);
  REQUIRE(hud.messageCount() == 1u);
  m.setPresentation(Presentation::Scene);
  advance(hud, m, 3.0f);
  CHECK_EQ(hud.messageCount(), static_cast<size_t>(0));
}

TEST_CASE("HUD: painel do gol e avisos ficam sob o placar, fora do centro da tela") {
  HudPrefs h;
  for (float scale : {0.75f, 1.0f, 1.3f})
    for (int pos = 0; pos < 3; ++pos) {
      h.scale = scale;
      h.scorePos = pos;
      Rectangle sb = matchday::hudScoreboardBox(h), area = matchday::hudEventArea(h);
      CHECK(area.y >= sb.y + sb.height);           // below the scoreboard
      CHECK(area.x == sb.x);                        // aligned with it
      CHECK(area.y + area.height <= 1080.0f * 0.3f);  // top of the screen, away from the play
      matchday::HudLayout l = matchday::hudLayout(h);
      CHECK(l.message.y == area.y);
      // the bottom panels lost the miniface and are narrower
      CHECK(l.player.width < 400.0f * scale);
      CHECK(l.player.width == matchday::hudPlayerPanelWidth(h));
    }
}
