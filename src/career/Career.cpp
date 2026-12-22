#include "career/Career.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "career/Season.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "leagues/Database.hpp"
#include "teams/Formation.hpp"

namespace rsf {

namespace {
std::string nowIso() {
  std::time_t t = std::time(nullptr);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", std::localtime(&t));
  return buf;
}

// Season defaults when a league has no verified dates (e.g. edited data).
void seasonDates(const League& l, const Date& reference, Date& start, Date& end) {
  if (l.seasonStart && l.seasonEnd && *l.seasonStart < *l.seasonEnd) {
    start = *l.seasonStart;
    end = *l.seasonEnd;
    return;
  }
  start = Date{reference.year, 8, 15};
  end = Date{reference.year + 1, 5, 30};
}

InboxMessage message(const std::string& id, const Date& d, const std::string& from, const std::string& category,
                     const std::string& subject, const std::string& body) {
  return InboxMessage{id, d, from, category, subject, body, false};
}
}  // namespace

std::string boardObjectiveFor(int rank, int clubs) {
  if (clubs <= 0) return "Fazer uma boa temporada";
  double r = static_cast<double>(rank) / clubs;
  if (rank <= 3) return "Brigar pelo título";
  if (r <= 0.35) return "Classificar para competições continentais";
  if (r <= 0.70) return "Terminar na metade de cima da tabela";
  return "Evitar o rebaixamento";
}

CareerFinances estimateFinances(const std::string& country, int teamOvr) {
  CareerFinances f;
  f.currency = str::currencyForCountry(country);
  double factor = std::clamp((teamOvr - 64) / 18.0, 0.05, 1.25);
  double budget, wages;
  if (country == "ENG") {
    budget = 12e6 + 150e6 * factor * factor;
    wages = 0.7e6 + 3.6e6 * factor;
  } else if (country == "ESP") {
    budget = 3e6 + 120e6 * factor * factor;
    wages = 0.25e6 + 3.2e6 * factor;
  } else if (country == "BRA") {
    budget = 8e6 + 230e6 * factor * factor;
    wages = 0.6e6 + 5.5e6 * factor;
  } else {
    budget = 5e6 + 60e6 * factor * factor;
    wages = 0.2e6 + 1.5e6 * factor;
  }
  auto round1 = [](double v, double step) { return std::round(v / step) * step; };
  f.transferBudget = round1(budget, 0.5e6);
  f.wageBudgetWeekly = round1(wages, 10e3);
  f.wagesWeekly = round1(wages * 0.92, 10e3);
  f.balance = round1(budget * 1.6 + wages * 20, 1e6);
  return f;
}

std::vector<ClubStrength> leagueStrengthTable(const Database& db, const std::string& leagueId) {
  const League* league = db.league(leagueId);
  if (!league) return {};
  return leagueStrengthTable(db, league->clubs);
}

std::vector<ClubStrength> leagueStrengthTable(const Database& db, const std::vector<std::string>& clubs) {
  std::vector<ClubStrength> out;
  for (const auto& cid : clubs) out.push_back({cid, clubStrength(db.squad(cid))});
  std::stable_sort(out.begin(), out.end(), [](const ClubStrength& a, const ClubStrength& b) { return a.ratings.ovr > b.ratings.ovr; });
  return out;
}

int strengthRank(const std::vector<ClubStrength>& table, const std::string& clubId) {
  for (size_t i = 0; i < table.size(); ++i)
    if (table[i].clubId == clubId) return static_cast<int>(i) + 1;
  return 0;
}

const char* boardStrictnessLabel(int level) {
  static const char* kLabels[] = {"Muito paciente", "Paciente", "Equilibrada", "Exigente", "Muito exigente"};
  return kLabels[std::clamp(level, 0, 4)];
}

bool createCareer(const Database& db, const NewCareerOptions& opt, CareerSave& c, std::string* err) {
  const Club* club = db.club(opt.clubId);
  if (!club) {
    if (err) *err = "Clube não encontrado.";
    return false;
  }
  // the club's league: the scenario's (a career in a scenario) or the game's
  std::optional<League> leagueCopy;
  if (!opt.scenario.empty()) {
    const ScenarioLeague* sl = opt.scenario.league(opt.scenario.leagueOf(club->id));
    if (!sl) {
      if (err) *err = "O clube escolhido não está em nenhuma liga do cenário.";
      return false;
    }
    const std::vector<std::string> issues = scenario::problems(db, opt.scenario);
    if (!issues.empty()) {
      if (err) *err = "O cenário tem pendências: " + issues.front();
      return false;
    }
    leagueCopy = scenario::asLeague(*sl);
  } else if (const League* l = db.league(club->leagueId)) {
    leagueCopy = *l;
  }
  if (!leagueCopy) {
    if (err) *err = "O modo carreira exige um clube de uma das ligas cadastradas.";
    return false;
  }
  const League* league = &*leagueCopy;
  if (str::trim(opt.managerName).empty()) {
    if (err) *err = "Informe o nome do treinador.";
    return false;
  }
  const auto& squad = db.squad(club->id);
  if (squad.size() < 11) {
    if (err) *err = "O elenco precisa de pelo menos 11 jogadores.";
    return false;
  }
  c = CareerSave{};
  c.saveVersion = kCareerSaveVersion;
  c.gameVersion = kGameVersion;
  c.id = makeUniqueId("career");
  c.managerName = str::trim(opt.managerName);
  c.managerNationality = opt.managerNationality.empty() ? "BRA" : opt.managerNationality;
  c.name = str::trim(opt.saveName).empty() ? club->name + " — " + c.managerName : str::trim(opt.saveName);
  c.universeId = db.universe().id;
  c.scenario = opt.scenario;
  if (!c.scenario.empty() && c.scenario.id.empty()) c.scenario.id = "cenario";
  c.clubId = club->id;
  c.leagueId = league->id;
  c.season = league->season;
  seasonDates(*league, db.universe().referenceDate, c.seasonStart, c.seasonEnd);
  c.currentDate = c.seasonStart.addDays(-7);
  c.createdAt = c.updatedAt = nowIso();
  c.boardStrictness = std::clamp(opt.boardStrictness, 0, 4);
  c.squad = squad;

  // Board objective from the strength ranking inside the league.
  auto strength = leagueStrengthTable(db, league->clubs);
  int rank = std::max(1, strengthRank(strength, club->id));
  c.objective = boardObjectiveFor(rank, static_cast<int>(strength.size()));
  TeamRatings tr = clubStrength(squad);
  c.finances = estimateFinances(club->country, tr.ovr);

  // the season's competitions: the league, the national cup and, for the
  // best clubs, the international cup (their calendar without clashes)
  if (!career::setupSeason(db, c, err)) return false;
  // The career starts in the week of the club's debut (still in pre-season),
  // so the debut shows up in the hub's seven-day agenda.
  const auto first = career::nextMatch(c);
  if (first) c.currentDate = std::min(career::fixtureOf(c, *first)->date.addDays(-6), c.seasonStart.addDays(-1));

  // Welcome messages
  const Date d = c.currentDate;
  c.inbox.push_back(message("msg-board-welcome", d, "Diretoria", "board", "Bem-vindo ao " + club->name,
                            "Seja bem-vindo, " + c.managerName + ". A diretoria confia no seu trabalho para a temporada " +
                                c.season + " da " + league->name + ".\n\nObjetivo da temporada: " + c.objective +
                                ".\n\nOrçamento para transferências (estimativa do jogo): " +
                                str::money(c.finances.transferBudget, c.finances.currency) + "."));
  std::vector<const Player*> best;
  for (const auto& p : c.squad) best.push_back(&p);
  std::stable_sort(best.begin(), best.end(), [](const Player* a, const Player* b) { return a->overall() > b->overall(); });
  std::string highlights;
  for (size_t i = 0; i < best.size() && i < 3; ++i)
    highlights += "• " + best[i]->name + " (" + std::to_string(best[i]->overall()) + ")\n";
  const Player* prospect = nullptr;
  for (const auto& p : c.squad) {
    auto age = p.age(c.currentDate);
    if (!age || *age > 21) continue;
    if (!prospect || p.potential > prospect->potential) prospect = &p;
  }
  std::string staffBody = "Analisamos o elenco. Principais jogadores:\n" + highlights;
  if (prospect)
    staffBody += "\nMaior promessa: " + prospect->name + ", potencial estimado " + std::to_string(prospect->potential) + ".";
  c.inbox.push_back(message("msg-staff-squad", d, "Auxiliar técnico", "staff", "Relatório do elenco", staffBody));
  if (first) {
    const comp::Fixture* f = career::fixtureOf(c, *first);
    const comp::Competition* k = career::competitionOf(c, *first);
    bool home = f->home == club->id;
    const Club* opp = db.club(home ? f->away : f->home);
    c.inbox.push_back(message("msg-calendar", d, "Calendário", "calendar", "Primeira rodada",
                              "A estreia está prevista para " + f->date.longPt() + ", " + (home ? "em casa" : "fora de casa") +
                                  ", contra o " + (opp ? opp->name : std::string("adversário")) + " (" + k->name +
                                  ").\n\nO calendário é gerado pelo jogo para esta carreira e não corresponde à tabela oficial."));
  }
  std::string comps;
  for (const auto& k : c.competitions)
    if (comp::takesPart(k, c.clubId)) comps += "\n• " + k.name;
  const std::string about =
      c.scenario.empty()
          ? std::string("A Copa Nacional e a Copa Internacional de Clubes RSF27 são formatos do jogo (não são "
                        "competições oficiais): os dados do jogo não trazem as copas reais.")
          : "Esta carreira se passa no cenário \"" + c.scenario.name +
                "\", criado no Criador de Cenários: as ligas, as divisões e as competições são as do cenário, e os acessos e "
                "rebaixamentos mudam só esta carreira (o cenário salvo e os dados do jogo não mudam).";
  c.inbox.push_back(message("msg-system-stage", d, "RSF27", "system", "Competições da temporada",
                            "O " + club->name + " disputa nesta temporada:" + comps + "\n\n" + about +
                                " Use AVANÇAR na Central para seguir no calendário; nos dias de jogo, jogue a partida em 3D ou "
                                "simule o resultado."));
  career::prepareCareerWorld(db, c);
  return true;
}

int CareerSave::unreadCount() const {
  return static_cast<int>(std::count_if(inbox.begin(), inbox.end(), [](const InboxMessage& m) { return !m.read; }));
}

const comp::Competition* CareerSave::competition(const std::string& cid) const {
  for (const auto& k : competitions)
    if (k.id == cid) return &k;
  return nullptr;
}

comp::Competition* CareerSave::competition(const std::string& cid) {
  for (auto& k : competitions)
    if (k.id == cid) return &k;
  return nullptr;
}

const comp::Competition* CareerSave::league() const { return competition(leagueId); }

int CareerSave::clubPosition() const {
  const comp::Competition* lg = league();
  if (!lg || lg->stages.empty()) return 0;
  const auto t = comp::standings(*lg, 0, 0);
  for (size_t i = 0; i < t.size(); ++i)
    if (t[i].club == clubId) return static_cast<int>(i) + 1;
  return 0;
}

namespace {

Json squadStatusToJson(const SquadStatus& s) {
  Json j{{"player", s.playerId}, {"fitness", s.fitness}, {"apps", s.apps}, {"goals", s.goals},
         {"yellowCards", s.yellowCards}, {"redCards", s.redCards}, {"morale", s.morale}};
  if (s.injuryDays > 0) {
    j["injuryDays"] = s.injuryDays;
    j["injury"] = s.injury;
  }
  if (!s.bans.empty()) j["bans"] = s.bans;
  if (!s.yellows.empty()) j["yellows"] = s.yellows;
  j["training"] = playerTrainingToJson(s.training);
  return j;
}

SquadStatus squadStatusFromJson(const Json& j) {
  SquadStatus s;
  s.playerId = jstr(j, "player");
  s.fitness = std::clamp(jint(j, "fitness", 100), 0, 100);
  s.injuryDays = std::max(0, jint(j, "injuryDays", 0));
  s.injury = jstr(j, "injury");
  s.apps = jint(j, "apps");
  s.goals = jint(j, "goals");
  s.yellowCards = jint(j, "yellowCards");
  s.redCards = jint(j, "redCards");
  s.morale = std::clamp(jint(j, "morale", 70), 0, 100);
  for (const char* key : {"bans", "yellows"})
    if (const Json* m = jobj(j, key))
      for (auto it = m->begin(); it != m->end(); ++it)
        if (it.value().is_number_integer()) (std::string(key) == "bans" ? s.bans : s.yellows)[it.key()] = it.value().get<int>();
  if (const Json* t = jobj(j, "training")) s.training = playerTrainingFromJson(*t);
  return s;
}

Json entryToJson(const SeasonRecord::Entry& e) {
  return Json{{"competition", e.competitionId}, {"name", e.name}, {"reached", e.reached}, {"champion", e.champion},
              {"position", e.position}};
}

SeasonRecord::Entry entryFromJson(const Json& j) {
  return SeasonRecord::Entry{jstr(j, "competition"), jstr(j, "name"), jstr(j, "reached"), jstr(j, "champion"), jint(j, "position")};
}

Json recordToJson(const SeasonRecord& r) {
  Json comps = Json::array(), others = Json::array();
  for (const auto& e : r.competitions) comps.push_back(entryToJson(e));
  for (const auto& e : r.otherLeagues) others.push_back(entryToJson(e));
  return Json{{"season", r.season},
              {"clubId", r.clubId},
              {"leagueId", r.leagueId},
              {"objective", r.objective},
              {"objectiveMet", r.objectiveMet},
              {"competitions", comps},
              {"otherLeagues", others},
              {"played", r.played},
              {"won", r.won},
              {"drawn", r.drawn},
              {"lost", r.lost},
              {"goalsFor", r.goalsFor},
              {"goalsAgainst", r.goalsAgainst},
              {"topScorerId", r.topScorerId},
              {"topScorerName", r.topScorerName},
              {"topScorerGoals", r.topScorerGoals}};
}

SeasonRecord recordFromJson(const Json& j) {
  SeasonRecord r;
  r.season = jstr(j, "season");
  r.clubId = jstr(j, "clubId");
  r.leagueId = jstr(j, "leagueId");
  r.objective = jstr(j, "objective");
  r.objectiveMet = jbool(j, "objectiveMet", false);
  if (const Json* a = jarr(j, "competitions"))
    for (const auto& e : *a) r.competitions.push_back(entryFromJson(e));
  if (const Json* a = jarr(j, "otherLeagues"))
    for (const auto& e : *a) r.otherLeagues.push_back(entryFromJson(e));
  r.played = jint(j, "played");
  r.won = jint(j, "won");
  r.drawn = jint(j, "drawn");
  r.lost = jint(j, "lost");
  r.goalsFor = jint(j, "goalsFor");
  r.goalsAgainst = jint(j, "goalsAgainst");
  r.topScorerId = jstr(j, "topScorerId");
  r.topScorerName = jstr(j, "topScorerName");
  r.topScorerGoals = jint(j, "topScorerGoals");
  return r;
}

// A save of version 1 had the league's fixtures only (none played: the
// version had no matches). They become the league competition, with the
// same dates and the same pairings; its name, rules and the cups are filled
// when the career is opened with the database (career::completeLoad).
void leagueFromV1(CareerSave& c, const Json& fixtures) {
  comp::Competition L;
  L.id = c.leagueId;
  L.name = L.shortName = c.leagueId;
  L.kind = "league";
  L.seed = hashString(c.id + "|" + c.leagueId);
  comp::Stage st;
  st.kind = comp::StageKind::League;
  st.name = "Fase única";
  st.legs = 2;
  st.drawn = true;
  std::vector<std::string> clubs;
  std::map<int, Date> roundDates;
  for (const auto& f : fixtures) {
    comp::Fixture fx;
    fx.id = L.nextId++;
    fx.stage = 0;
    fx.group = 0;
    fx.round = std::max(1, jint(f, "round", 1));
    fx.date = Date::parse(jstr(f, "date")).value_or(c.seasonStart);
    fx.home = jstr(f, "home");
    fx.away = jstr(f, "away");
    if (fx.home.empty() || fx.away.empty()) continue;
    if (jbool(f, "played", false)) {
      fx.played = true;
      fx.hg = std::max(0, jint(f, "homeGoals", 0));
      fx.ag = std::max(0, jint(f, "awayGoals", 0));
    }
    for (const std::string* id : {&fx.home, &fx.away})
      if (std::find(clubs.begin(), clubs.end(), *id) == clubs.end()) clubs.push_back(*id);
    roundDates.emplace(fx.round, fx.date);
    L.fixtures.push_back(fx);
  }
  if (clubs.size() < 2) return;
  for (const auto& [round, date] : roundDates) st.dates.push_back(date);
  st.groups.push_back(clubs);
  L.clubs = clubs;
  L.stages.push_back(st);
  c.competitions.push_back(std::move(L));
}

}  // namespace

Json careerToJson(const CareerSave& c) {
  Json j = Json::object();
  j["saveVersion"] = kCareerSaveVersion;
  j["gameVersion"] = kGameVersion;
  j["id"] = c.id;
  j["name"] = c.name;
  j["manager"] = Json{{"name", c.managerName}, {"nationality", c.managerNationality}};
  j["universeId"] = c.universeId;
  j["clubId"] = c.clubId;
  j["leagueId"] = c.leagueId;
  j["season"] = c.season;
  j["seasonStart"] = c.seasonStart.iso();
  j["seasonEnd"] = c.seasonEnd.iso();
  j["currentDate"] = c.currentDate.iso();
  j["createdAt"] = c.createdAt;
  j["updatedAt"] = c.updatedAt;
  j["boardStrictness"] = c.boardStrictness;
  j["objective"] = c.objective;
  j["formationId"] = c.formationId;
  Json squad = Json::array();
  for (const auto& p : c.squad) squad.push_back(playerToJson(p));
  j["squad"] = squad;
  j["seasonNumber"] = c.seasonNumber;
  Json comps = Json::array();
  for (const auto& k : c.competitions) comps.push_back(comp::toJson(k));
  j["competitions"] = comps;
  Json status = Json::array();
  for (const auto& s : c.status) status.push_back(squadStatusToJson(s));
  j["squadStatus"] = status;
  Json history = Json::array();
  for (const auto& r : c.history) history.push_back(recordToJson(r));
  j["history"] = history;
  j["lastOrder"] = c.lastOrder;
  j["lastCupWinners"] = c.lastCupWinners;
  j["boardConfidence"] = c.boardConfidence;
  if (c.needsSetup) j["needsSetup"] = true;
  Json inbox = Json::array();
  for (const auto& m : c.inbox)
    inbox.push_back(Json{{"id", m.id}, {"date", m.date.iso()}, {"from", m.from}, {"category", m.category},
                         {"subject", m.subject}, {"body", m.body}, {"read", m.read}});
  j["inbox"] = inbox;
  j["finances"] = Json{{"currency", c.finances.currency},
                       {"transferBudget", c.finances.transferBudget},
                       {"wageBudgetWeekly", c.finances.wageBudgetWeekly},
                       {"wagesWeekly", c.finances.wagesWeekly},
                       {"balance", c.finances.balance},
                       {"incomeWeekly", c.finances.incomeWeekly},
                       {"note", "Valores estimados pelo RSF27 (não oficiais)"}};
  j["world"] = worldToJson(c.world);
  j["training"] = trainingToJson(c.training);
  Json sponsors = Json::array();
  for (const auto& d : c.sponsors) sponsors.push_back(sponsorToJson(d));
  j["sponsors"] = sponsors;
  Json news = Json::array();
  for (const auto& n : c.news) news.push_back(newsToJson(n));
  j["news"] = news;
  j["press"] = pressToJson(c.press);
  if (!c.scenario.empty()) j["scenario"] = scenarioToJson(c.scenario);
  return j;
}

bool careerFromJson(const Json& j, CareerSave& c, std::string* err) {
  c = CareerSave{};
  c.saveVersion = jint(j, "saveVersion", 0);
  c.gameVersion = jstr(j, "gameVersion");
  c.id = jstr(j, "id");
  c.clubId = jstr(j, "clubId");
  if (c.id.empty() || c.clubId.empty()) {
    if (err) *err = "Arquivo de carreira incompleto.";
    return false;
  }
  c.name = jstr(j, "name", c.id);
  if (const Json* m = jobj(j, "manager")) {
    c.managerName = jstr(*m, "name");
    c.managerNationality = jstr(*m, "nationality", "BRA");
  }
  c.universeId = jstr(j, "universeId");
  c.leagueId = jstr(j, "leagueId");
  c.season = jstr(j, "season");
  auto date = [&](const char* key, Date def) { return Date::parse(jstr(j, key)).value_or(def); };
  c.seasonStart = date("seasonStart", Date{2026, 8, 1});
  c.seasonEnd = date("seasonEnd", Date{2027, 5, 30});
  c.currentDate = date("currentDate", c.seasonStart);
  c.createdAt = jstr(j, "createdAt");
  c.updatedAt = jstr(j, "updatedAt");
  c.boardStrictness = jint(j, "boardStrictness", 2);
  c.objective = jstr(j, "objective");
  c.formationId = jstr(j, "formationId", "4-3-3");
  if (const Json* sq = jarr(j, "squad"))
    for (const auto& pj : *sq) {
      Player p;
      if (playerFromJson(pj, p, nullptr)) {
        p.clubId = c.clubId;
        c.squad.push_back(std::move(p));
      }
    }
  c.seasonNumber = std::max(1, jint(j, "seasonNumber", 1));
  if (const Json* comps = jarr(j, "competitions"))
    for (const auto& kj : *comps) {
      comp::Competition k;
      std::string kerr;
      if (comp::fromJson(kj, k, &kerr)) c.competitions.push_back(std::move(k));
    }
  if (c.competitions.empty())
    if (const Json* fx = jarr(j, "v1Fixtures")) leagueFromV1(c, *fx);
  if (const Json* st = jarr(j, "squadStatus"))
    for (const auto& sj : *st) {
      SquadStatus s = squadStatusFromJson(sj);
      if (!s.playerId.empty()) c.status.push_back(std::move(s));
    }
  if (const Json* h = jarr(j, "history"))
    for (const auto& r : *h) c.history.push_back(recordFromJson(r));
  if (const Json* lo = jobj(j, "lastOrder"))
    for (auto it = lo->begin(); it != lo->end(); ++it)
      if (it.value().is_array())
        for (const auto& id : it.value())
          if (id.is_string()) c.lastOrder[it.key()].push_back(id.get<std::string>());
  if (const Json* cw = jobj(j, "lastCupWinners"))
    for (auto it = cw->begin(); it != cw->end(); ++it)
      if (it.value().is_string()) c.lastCupWinners[it.key()] = it.value().get<std::string>();
  c.boardConfidence = std::clamp(jint(j, "boardConfidence", 60), 0, 100);
  c.needsSetup = jbool(j, "needsSetup", false) || c.competitions.size() < 2;
  if (const Json* in = jarr(j, "inbox"))
    for (const auto& m : *in)
      c.inbox.push_back(InboxMessage{jstr(m, "id"), Date::parse(jstr(m, "date")).value_or(c.currentDate),
                                     jstr(m, "from"), jstr(m, "category"), jstr(m, "subject"), jstr(m, "body"),
                                     jbool(m, "read", false)});
  if (const Json* f = jobj(j, "finances")) {
    c.finances.currency = jstr(*f, "currency", "€");
    c.finances.transferBudget = jnum(*f, "transferBudget");
    c.finances.wageBudgetWeekly = jnum(*f, "wageBudgetWeekly");
    c.finances.wagesWeekly = jnum(*f, "wagesWeekly");
    c.finances.balance = jnum(*f, "balance");
    c.finances.incomeWeekly = jnum(*f, "incomeWeekly");
  }
  // Etapa 3, items 2.2 to 2.6: absent in older saves (completed by career::completeLoad)
  if (const Json* w = jobj(j, "world")) worldFromJson(*w, c.world);
  if (const Json* t = jobj(j, "training")) c.training = trainingFromJson(*t);
  if (const Json* a = jarr(j, "sponsors"))
    for (const auto& sj : *a) {
      SponsorDeal d = sponsorFromJson(sj);
      if (!d.id.empty()) c.sponsors.push_back(std::move(d));
    }
  if (const Json* a = jarr(j, "news"))
    for (const auto& nj : *a) {
      NewsItem n = newsFromJson(nj);
      if (!n.id.empty()) c.news.push_back(std::move(n));
    }
  if (const Json* p = jobj(j, "press")) c.press = pressFromJson(*p);
  if (const Json* sc = jobj(j, "scenario")) {
    std::string serr;
    if (!scenarioFromJson(*sc, c.scenario, &serr)) {
      if (err) *err = "O cenário desta carreira não pôde ser lido: " + serr;
      return false;
    }
    if (c.scenario.id.empty()) c.scenario.id = "cenario";
  }
  return true;
}

}  // namespace rsf
