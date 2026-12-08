#include "career/Career.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "career/Fixtures.hpp"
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
  std::vector<ClubStrength> out;
  const League* league = db.league(leagueId);
  if (!league) return out;
  for (const auto& cid : league->clubs) out.push_back({cid, clubStrength(db.squad(cid))});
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
  const League* league = db.league(club->leagueId);
  if (!league) {
    if (err) *err = "O modo carreira exige um clube de uma das ligas cadastradas.";
    return false;
  }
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
  c.clubId = club->id;
  c.leagueId = league->id;
  c.season = league->season;
  seasonDates(*league, db.universe().referenceDate, c.seasonStart, c.seasonEnd);
  c.currentDate = c.seasonStart.addDays(-7);
  c.createdAt = c.updatedAt = nowIso();
  c.boardStrictness = std::clamp(opt.boardStrictness, 0, 4);
  c.squad = squad;

  // Board objective from the strength ranking inside the league.
  auto strength = leagueStrengthTable(db, league->id);
  int rank = std::max(1, strengthRank(strength, club->id));
  c.objective = boardObjectiveFor(rank, static_cast<int>(strength.size()));
  TeamRatings tr = clubStrength(squad);
  c.finances = estimateFinances(club->country, tr.ovr);

  c.fixtures = generateDoubleRoundRobin(league->clubs, hashString(c.id), c.seasonStart, c.seasonEnd);
  for (const auto& cid : league->clubs) c.table.push_back(StandingRow{cid});
  // The career starts in the week of the club's debut (still in pre-season),
  // so the debut shows up in the hub's seven-day agenda.
  if (const Fixture* first = c.nextFixture()) c.currentDate = std::min(first->date.addDays(-6), c.seasonStart.addDays(-1));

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
  if (const Fixture* f = c.nextFixture()) {
    bool home = f->homeId == club->id;
    const Club* opp = db.club(home ? f->awayId : f->homeId);
    c.inbox.push_back(message("msg-calendar", d, "Calendário", "calendar", "Primeira rodada",
                              "A estreia está prevista para " + f->date.longPt() + ", " + (home ? "em casa" : "fora de casa") +
                                  ", contra o " + (opp ? opp->name : std::string("adversário")) +
                                  ".\n\nO calendário é gerado pelo jogo para esta carreira e não corresponde à tabela oficial."));
  }
  c.inbox.push_back(message("msg-system-stage", d, "RSF27", "system", "Fundação do modo carreira",
                            "Esta versão traz a base do modo carreira: elenco, calendário, classificação, finanças "
                            "estimadas e mensagens. As partidas da carreira ainda não podem ser disputadas nesta versão; "
                            "as partidas jogáveis estão na Partida Rápida."));
  return true;
}

int CareerSave::unreadCount() const {
  return static_cast<int>(std::count_if(inbox.begin(), inbox.end(), [](const InboxMessage& m) { return !m.read; }));
}

const Fixture* CareerSave::nextFixture() const {
  for (const auto& f : fixtures)
    if (!f.played && (f.homeId == clubId || f.awayId == clubId)) return &f;
  return nullptr;
}

std::vector<const Fixture*> CareerSave::clubFixtures() const {
  std::vector<const Fixture*> out;
  for (const auto& f : fixtures)
    if (f.homeId == clubId || f.awayId == clubId) out.push_back(&f);
  std::sort(out.begin(), out.end(), [](const Fixture* a, const Fixture* b) { return a->round < b->round; });
  return out;
}

std::vector<StandingRow> CareerSave::sortedTable(const Database& db) const {
  std::vector<StandingRow> t = table;
  auto name = [&](const std::string& id) {
    const Club* c = db.club(id);
    return utf8::fold(c ? c->name : id);
  };
  std::stable_sort(t.begin(), t.end(), [&](const StandingRow& a, const StandingRow& b) {
    if (a.points != b.points) return a.points > b.points;
    if (a.won != b.won) return a.won > b.won;
    if (a.goalDifference() != b.goalDifference()) return a.goalDifference() > b.goalDifference();
    if (a.goalsFor != b.goalsFor) return a.goalsFor > b.goalsFor;
    return name(a.clubId) < name(b.clubId);
  });
  return t;
}

int CareerSave::clubPosition(const Database& db) const {
  auto t = sortedTable(db);
  for (size_t i = 0; i < t.size(); ++i)
    if (t[i].clubId == clubId) return static_cast<int>(i) + 1;
  return 0;
}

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
  Json fx = Json::array();
  for (const auto& f : c.fixtures)
    fx.push_back(Json{{"round", f.round}, {"date", f.date.iso()}, {"home", f.homeId}, {"away", f.awayId},
                      {"played", f.played}, {"homeGoals", f.homeGoals}, {"awayGoals", f.awayGoals}});
  j["fixtures"] = fx;
  Json table = Json::array();
  for (const auto& r : c.table)
    table.push_back(Json{{"clubId", r.clubId}, {"played", r.played}, {"won", r.won}, {"drawn", r.drawn},
                         {"lost", r.lost}, {"goalsFor", r.goalsFor}, {"goalsAgainst", r.goalsAgainst}, {"points", r.points}});
  j["table"] = table;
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
                       {"note", "Valores estimados pelo RSF27 (não oficiais)"}};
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
  if (const Json* fx = jarr(j, "fixtures"))
    for (const auto& f : *fx)
      c.fixtures.push_back(Fixture{jint(f, "round", 1), Date::parse(jstr(f, "date")).value_or(c.seasonStart),
                                   jstr(f, "home"), jstr(f, "away"), jbool(f, "played", false), jint(f, "homeGoals", 0),
                                   jint(f, "awayGoals", 0)});
  if (const Json* t = jarr(j, "table"))
    for (const auto& r : *t)
      c.table.push_back(StandingRow{jstr(r, "clubId"), jint(r, "played"), jint(r, "won"), jint(r, "drawn"),
                                    jint(r, "lost"), jint(r, "goalsFor"), jint(r, "goalsAgainst"), jint(r, "points")});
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
  }
  return true;
}

}  // namespace rsf
