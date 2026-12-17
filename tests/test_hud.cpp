// Etapa 2.5: goal card under the scoreboard and the end of the generic
// notices in the middle of the screen (logic only: no window needed).
#include <set>
#include <string>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchHud.hpp"
#include "matchday/ViewOptions.hpp"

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
  // decisions (and the substitutions the fourth official announces)
  int decisions = 0;
  std::set<std::string> seen;
  for (int k = 0; k < 60 * 60 * 14 && m.phase() != Phase::FullTime; ++k) {
    m.step();
    if (m.phase() == Phase::HalfTime && m.phaseTime() > 2.0f) m.continueAfterBreak();
    for (const MatchEvent& e : m.events) {
      size_t before = hud.messageCount();
      hud.onEvent(e, m);
      bool decision = e.type == EventType::Foul || e.type == EventType::Card || e.type == EventType::Offside ||
                      e.type == EventType::Advantage || e.type == EventType::Substitution;
      if (decision) ++decisions;
      if (e.type == EventType::Substitution) {
        // who goes off and who comes on, from the match records
        const SubRecord& r = m.stats.subs.back();
        CHECK_EQ(hud.lastMessage(), std::string("SUBSTITUIÇÃO"));
        CHECK(hud.lastDetail().find(r.outName) != std::string::npos);
        CHECK(hud.lastDetail().find(r.inName) != std::string::npos);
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
          t == "VANTAGEM" || t == "PÊNALTI" || t == "SUBSTITUIÇÃO");
  CHECK_EQ(hud.goalCardsShown(), static_cast<int>(m.stats.goals.size()));
  // decisions of the referee are still noted (under the scoreboard)
  hud.onEvent(event(EventType::Offside, 1, kPlayersPerTeam + 9), m);
  CHECK_EQ(hud.lastMessage(), std::string("IMPEDIMENTO"));
  MatchEvent card = event(EventType::Card, 0, 5, 1.0f);
  hud.onEvent(card, m);
  CHECK_EQ(hud.lastMessage(), std::string("CARTÃO AMARELO"));
  (void)decisions;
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
