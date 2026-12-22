#include "tournament/Tournament.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <map>
#include <set>

#include "career/Season.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "leagues/Database.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "teams/Formation.hpp"

namespace rsf {

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Saving
// ---------------------------------------------------------------------------
Json tournamentToJson(const TournamentSave& t) {
  Json j = Json::object();
  j["saveVersion"] = kTournamentSaveVersion;
  j["gameVersion"] = t.gameVersion.empty() ? std::string(kGameVersion) : t.gameVersion;
  j["id"] = t.id;
  j["preset"] = t.preset;
  Json human = Json::array();
  for (const std::string& h : t.humanClubs) human.push_back(h);
  j["humanClubs"] = human;
  j["championSeen"] = t.championSeen;
  j["createdAt"] = t.createdAt;
  j["updatedAt"] = t.updatedAt;
  j["competition"] = comp::toJson(t.comp);
  return j;
}

bool tournamentFromJson(const Json& j, TournamentSave& out, std::string* err) {
  if (!j.is_object()) {
    if (err) *err = "Arquivo de torneio inválido.";
    return false;
  }
  if (jint(j, "saveVersion", 0) > kTournamentSaveVersion) {
    if (err) *err = "Este torneio foi salvo por uma versão mais nova do jogo (" + jstr(j, "gameVersion", "?") + ").";
    return false;
  }
  TournamentSave t;
  t.id = jstr(j, "id");
  t.preset = jstr(j, "preset");
  if (const Json* h = jarr(j, "humanClubs"))
    for (const Json& v : *h)
      if (v.is_string()) t.humanClubs.push_back(v.get<std::string>());
  t.championSeen = jbool(j, "championSeen", false);
  t.createdAt = jstr(j, "createdAt");
  t.updatedAt = jstr(j, "updatedAt");
  t.gameVersion = jstr(j, "gameVersion");
  const Json* c = jobj(j, "competition");
  if (!c) {
    if (err) *err = "O arquivo do torneio não tem a competição.";
    return false;
  }
  if (!comp::fromJson(*c, t.comp, err)) return false;
  out = std::move(t);
  return true;
}

namespace tournament {

namespace {

uint64_t mixSeed(uint64_t a, uint64_t b) {
  uint64_t z = a ^ (b + 0x9E3779B97F4A7C15ull + (a << 6) + (a >> 2));
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

std::string clubName(const Database& db, const std::string& id) {
  const Club* c = db.club(id);
  return c ? c->name : id;
}

std::string countryName(const Database& db, const std::string& code) {
  const Country* c = db.country(code);
  return c ? c->name : code;
}

std::string nowIso() {
  std::time_t t = std::time(nullptr);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", std::localtime(&t));
  return buf;
}

// "Copa dos Campeões 2027!" -> "copa-dos-campeoes-2027"
std::string slug(const std::string& name) {
  std::string out;
  for (char ch : utf8::fold(name)) {
    const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
    if (ok) out += ch;
    else if (!out.empty() && out.back() != '-') out += '-';
    if (out.size() >= 32) break;
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out.empty() ? std::string("torneio") : out;
}

std::string newId(const std::string& name) {
  const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
  const uint64_t h = hashString(name + "|" + std::to_string(ticks) + "|" + std::to_string(std::time(nullptr)));
  return slug(name) + str::fmt("-%06llx", static_cast<unsigned long long>(h & 0xFFFFFFull));
}

// The strengths of the clubs met while simulating (a squad does not change
// during a tournament: the game's data).
class Strengths {
 public:
  explicit Strengths(const Database& db) : db_(db) {}
  const comp::SideStrength& get(const std::string& club) {
    auto it = cache_.find(club);
    if (it != cache_.end()) return it->second;
    return cache_.emplace(club, strength(db_, club)).first->second;
  }

 private:
  const Database& db_;
  std::map<std::string, comp::SideStrength> cache_;
};

bool simulateWith(TournamentSave& t, int fixtureId, Strengths& st, std::string* err) {
  comp::Fixture* f = t.comp.fixture(fixtureId);
  if (!f || f->played) {
    if (err) *err = "A partida não existe ou já foi disputada.";
    return false;
  }
  const comp::SideStrength& hs = st.get(f->home);
  const comp::SideStrength& as = st.get(f->away);
  Rng rng(mixSeed(t.comp.seed, static_cast<uint64_t>(fixtureId) * 2654435761u + 17u));
  const comp::Result r = comp::simulate(t.comp, *f, hs, as, rng);
  return comp::record(t.comp, fixtureId, r, err);
}

std::string legsText(int legs) { return legs >= 2 ? "ida e volta" : "jogo único"; }

}  // namespace

// ---------------------------------------------------------------------------
// The models
// ---------------------------------------------------------------------------
std::vector<Preset> presets(const Database& db) {
  std::vector<Preset> out;
  const std::map<std::string, int> quotas = career::internationalQuotas(db);
  // the leagues of the data (pontos corridos, as they are played)
  for (const League& l : db.leagues()) {
    if (l.clubs.size() < 2) continue;
    Preset p;
    p.key = "liga:" + l.id;
    comp::Competition& c = p.comp;
    c.id = l.id;
    c.name = l.name;
    c.shortName = l.shortName.empty() ? l.name : l.shortName;
    c.kind = "league";
    c.country = l.country;
    c.tier = l.tier;
    c.rules.format = comp::Format::League;
    c.rules.legs = 2;
    c.rules.tieBreaks = career::leagueTieBreaks(l.country);
    auto q = quotas.find(l.id);
    c.rules.promoted = q == quotas.end() ? 0 : q->second;
    c.rules.relegated = career::relegationZone(l.country, static_cast<int>(l.clubs.size()));
    c.primary = l.primary;
    c.secondary = l.secondary;
    c.trophy = 0;
    c.clubs = bySeed(db, l.clubs);
    p.title = l.name + (l.season.empty() ? "" : " " + l.season);
    p.description = str::fmt("Pontos corridos, %zu clubes, turno e returno (%s)", l.clubs.size(), countryName(db, l.country).c_str());
    out.push_back(std::move(p));
  }
  // the national cup of each country (the career's format)
  for (const League& l : db.leagues()) {
    if (l.tier != 1 || l.clubs.size() < 4) continue;
    Preset p;
    p.key = "copa-nacional:" + l.country;
    comp::Competition& c = p.comp;
    career::nationalCupModel(db, l.country, c);
    c.name = std::string(career::kNationalCupName) + " (" + countryName(db, l.country) + ")";
    c.clubs = bySeed(db, l.clubs);
    p.title = c.name;
    const Stadium* venue = c.finalVenue.empty() ? nullptr : db.stadium(c.finalVenue);
    p.description = str::fmt("Mata-mata em %s com os %zu clubes da liga; final ", legsText(c.rules.knockoutLegs).c_str(), l.clubs.size()) +
                    (c.rules.finalLegs >= 2 ? std::string("em ida e volta") : venue ? "no " + venue->name : std::string("em jogo único"));
    out.push_back(std::move(p));
  }
  // the international cup: the best clubs of each league
  if (!quotas.empty()) {
    std::vector<std::string> clubs;
    for (const auto& [lid, q] : career::internationalQualifiers(db, {}, {}))
      for (const std::string& id : q) clubs.push_back(id);
    clubs = bySeed(db, clubs);
    Preset p;
    p.key = "copa-internacional";
    comp::Competition& c = p.comp;
    career::internationalCupModel(db, static_cast<int>(clubs.size()), 0, c);
    c.clubs = clubs;
    for (const std::string& id : clubs) {
      const Club* cl = db.club(id);
      c.countries.push_back(cl ? cl->country : "");
    }
    p.title = c.name;
    p.description = str::fmt("Grupos + mata-mata, %zu clubes das ligas do jogo; %d grupos, os %d primeiros avançam", clubs.size(),
                             c.rules.groups, c.rules.qualifiers);
    out.push_back(std::move(p));
  }
  return out;
}

comp::Competition blank() {
  comp::Competition c;
  c.id = "torneio";
  c.name = "Meu Torneio";
  c.shortName = "Meu Torneio";
  c.kind = "tournament";
  c.rules.format = comp::Format::Knockout;
  c.rules.knockoutLegs = 1;
  c.rules.finalLegs = 1;
  c.rules.extraTime = true;
  c.primary = Rgb{26, 82, 196};
  c.secondary = Rgb{246, 196, 52};
  c.trophy = 0;
  return c;
}

// ---------------------------------------------------------------------------
// The clubs
// ---------------------------------------------------------------------------
int clubOverall(const Database& db, const std::string& clubId) {
  const std::vector<Player>& sq = db.squad(clubId);
  return sq.empty() ? 0 : clubStrength(sq).ovr;
}

std::vector<std::string> bySeed(const Database& db, std::vector<std::string> clubs) {
  std::map<std::string, int> ovr;
  for (const std::string& id : clubs) ovr[id] = clubOverall(db, id);
  std::stable_sort(clubs.begin(), clubs.end(), [&](const std::string& a, const std::string& b) {
    if (ovr[a] != ovr[b]) return ovr[a] > ovr[b];
    return clubName(db, a) < clubName(db, b);
  });
  return clubs;
}

bool playable(const Database& db, const std::string& clubId) { return db.club(clubId) && db.squad(clubId).size() >= 11; }

// ---------------------------------------------------------------------------
// The format
// ---------------------------------------------------------------------------
namespace {
std::vector<int> groupSizesOf(int clubs, int groups) {
  std::vector<int> out;
  if (groups <= 0) return out;
  for (int g = 0; g < groups; ++g) out.push_back(clubs / groups + (g < clubs % groups ? 1 : 0));
  return out;
}
int knockoutMatches(int entrants, const comp::Rules& r) {
  if (entrants < 2) return 0;
  return (entrants - 2) * r.knockoutLegs + r.finalLegs;
}
}  // namespace

int matchCount(const comp::Rules& r, int clubs) {
  if (clubs < 2) return 0;
  switch (r.format) {
    case comp::Format::League: return clubs * (clubs - 1) / 2 * r.legs;
    case comp::Format::Knockout: return knockoutMatches(clubs, r);
    case comp::Format::GroupsKnockout: {
      int n = 0;
      for (int s : groupSizesOf(clubs, r.groups)) n += s * (s - 1) / 2 * r.legs;
      return n + knockoutMatches(r.groups * r.qualifiers, r);
    }
  }
  return 0;
}

std::string formatSummary(const comp::Rules& r, int clubs) {
  const int matches = matchCount(r, clubs);
  auto legs = [](int l) { return std::string(l >= 2 ? "ida e volta" : "jogo único"); };
  switch (r.format) {
    case comp::Format::League: {
      const int rounds = (clubs % 2 == 0 ? clubs - 1 : clubs) * r.legs;
      return str::fmt("%d clubes em %s: %d rodadas e %d jogos", clubs, r.legs >= 2 ? "turno e returno" : "turno único", rounds, matches);
    }
    case comp::Format::Knockout: {
      bool power = clubs >= 2 && (clubs & (clubs - 1)) == 0;
      return str::fmt("Mata-mata com %d clubes em %s, final em %s: %d jogos", clubs, legs(r.knockoutLegs).c_str(),
                      legs(r.finalLegs).c_str(), matches) +
             (power ? "" : " (com folgas na primeira fase)");
    }
    case comp::Format::GroupsKnockout: {
      const std::vector<int> sizes = groupSizesOf(clubs, r.groups);
      const int lo = sizes.empty() ? 0 : *std::min_element(sizes.begin(), sizes.end());
      const int hi = sizes.empty() ? 0 : *std::max_element(sizes.begin(), sizes.end());
      const std::string size = lo == hi ? std::to_string(lo) : str::fmt("%d a %d", lo, hi);
      const int entrants = r.groups * r.qualifiers;
      return str::fmt("%d grupo%s de %s clubes; %s %d primeiro%s de cada um (%d clubes) ao mata-mata: %d jogos", r.groups,
                      r.groups == 1 ? "" : "s", size.c_str(), r.qualifiers == 1 ? "o" : "os", r.qualifiers, r.qualifiers == 1 ? "" : "s",
                      entrants, matches);
    }
  }
  return "";
}

// ---------------------------------------------------------------------------
// Creating
// ---------------------------------------------------------------------------
std::string problem(const Database& db, const comp::Competition& c, const std::vector<std::string>& humanClubs) {
  bool named = false;
  for (char ch : c.name) named = named || (ch != ' ' && ch != '\t');
  if (!named) return "Dê um nome ao torneio.";
  const int n = static_cast<int>(c.clubs.size());
  if (n < 2) return "Escolha pelo menos 2 clubes.";
  std::set<std::string> seen;
  for (const std::string& id : c.clubs) {
    const Club* cl = db.club(id);
    if (!cl) return "Um dos clubes não está mais nos dados do jogo (" + id + "): retire-o do torneio.";
    if (!seen.insert(id).second) return "O " + cl->name + " aparece duas vezes entre os participantes.";
    if (db.squad(id).size() < 11)
      return "O " + cl->name + " tem menos de 11 jogadores: complete o elenco na Personalização ou retire-o do torneio.";
  }
  for (const std::string& h : humanClubs)
    if (!seen.count(h)) return "Um clube controlado por você não está entre os participantes.";
  const std::string rules = comp::validate(c.rules, n);
  if (!rules.empty()) return rules;
  if (!c.finalVenue.empty() && !db.stadium(c.finalVenue)) return "O estádio da final não está mais nos dados do jogo.";
  return "";
}

Date startDate(const Database& db) {
  std::optional<Date> first;
  for (const League& l : db.leagues())
    if (l.seasonStart && (!first || *l.seasonStart < *first)) first = l.seasonStart;
  return first.value_or(db.universe().referenceDate);
}

bool create(const Database& db, TournamentSave& t, std::string* err) {
  const std::string why = problem(db, t.comp, t.humanClubs);
  if (!why.empty()) {
    if (err) *err = why;
    return false;
  }
  comp::Competition& c = t.comp;
  // a fresh start (a model edited in the creator carries no state)
  c.stages.clear();
  c.fixtures.clear();
  c.knockoutSeeds.clear();
  c.nextId = 1;
  c.champion.clear();
  c.runnerUp.clear();
  c.finished = false;
  if (c.id.empty()) c.id = "torneio";
  if (c.shortName.empty()) c.shortName = c.name;
  c.trophy = std::clamp(c.trophy, 0, 2);
  // the group draw keeps clubs of the same country apart
  c.countries.clear();
  for (const std::string& id : c.clubs) {
    const Club* cl = db.club(id);
    c.countries.push_back(cl ? cl->country : "");
  }
  if (t.id.empty()) t.id = newId(c.name);
  c.seed = mixSeed(hashString(t.id), hashString(c.name)) | 1u;
  t.championSeen = false;
  if (t.createdAt.empty()) t.createdAt = nowIso();
  return comp::start(c, {startDate(db)}, err);
}

// ---------------------------------------------------------------------------
// Playing
// ---------------------------------------------------------------------------
std::optional<Date> roundDate(const TournamentSave& t) {
  std::optional<Date> d;
  for (const comp::Fixture& f : t.comp.fixtures)
    if (!f.played && (!d || f.date < *d)) d = f.date;
  return d;
}

std::vector<int> roundFixtures(const TournamentSave& t) {
  std::vector<int> out;
  const auto d = roundDate(t);
  if (!d) return out;
  for (const comp::Fixture& f : t.comp.fixtures)
    if (!f.played && f.date == *d) out.push_back(f.id);
  std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
    const bool ha = humanPlays(t, *t.comp.fixture(a)), hb = humanPlays(t, *t.comp.fixture(b));
    if (ha != hb) return ha;
    return a < b;
  });
  return out;
}

std::vector<int> roundAllFixtures(const TournamentSave& t) {
  std::vector<int> out;
  const auto d = roundDate(t);
  if (!d) return out;
  for (const comp::Fixture& f : t.comp.fixtures)
    if (f.date == *d) out.push_back(f.id);
  return out;
}

int humanSide(const TournamentSave& t, const comp::Fixture& f) {
  auto human = [&](const std::string& id) { return std::find(t.humanClubs.begin(), t.humanClubs.end(), id) != t.humanClubs.end(); };
  if (human(f.home)) return 0;
  if (human(f.away)) return 1;
  return -1;
}

bool humanPlays(const TournamentSave& t, const comp::Fixture& f) { return humanSide(t, f) >= 0; }

std::string fixtureLabel(const TournamentSave& t, const comp::Fixture& f) { return career::matchLabel(t.comp, f); }

comp::SideStrength strength(const Database& db, const std::string& clubId) { return career::sideStrength(db.squad(clubId)); }

bool simulate(const Database& db, TournamentSave& t, int fixtureId, std::string* err) {
  Strengths st(db);
  return simulateWith(t, fixtureId, st, err);
}

int simulateRound(const Database& db, TournamentSave& t, bool withHuman) {
  Strengths st(db);
  int n = 0;
  for (int id : roundFixtures(t)) {
    const comp::Fixture* f = t.comp.fixture(id);
    if (!f || f->played) continue;
    if (!withHuman && humanPlays(t, *f)) continue;
    std::string err;
    if (simulateWith(t, id, st, &err)) ++n;
    else log::error("Torneio %s: partida %d: %s", t.id.c_str(), id, err.c_str());
  }
  return n;
}

int simulateAll(const Database& db, TournamentSave& t) {
  Strengths st(db);
  int n = 0;
  for (int guard = 0; guard < 2000 && !t.comp.finished; ++guard) {
    const std::vector<int> ids = roundFixtures(t);
    if (ids.empty()) break;
    for (int id : ids) {
      std::string err;
      if (simulateWith(t, id, st, &err)) ++n;
      else log::error("Torneio %s: partida %d: %s", t.id.c_str(), id, err.c_str());
    }
  }
  return n;
}

std::shared_ptr<MatchSetup> matchSetup(const Database& db, const TournamentSave& t, int fixtureId, const Settings& prefs, bool watch,
                                      std::string* err) {
  auto fail = [&](const std::string& e) -> std::shared_ptr<MatchSetup> {
    if (err) *err = e;
    return nullptr;
  };
  const comp::Fixture* f = t.comp.fixture(fixtureId);
  if (!f || f->played) return fail("A partida não existe ou já foi disputada.");
  if (!playable(db, f->home) || !playable(db, f->away)) return fail("Um dos clubes desta partida não tem 11 jogadores nos dados do jogo.");
  auto m = std::make_shared<MatchSetup>();
  m->collection = t.comp.id;
  m->home.clubId = f->home;
  m->away.clubId = f->away;
  const int side = watch ? -1 : humanSide(t, *f);
  const bool both = !watch && humanSide(t, *f) == 0 &&
                    std::find(t.humanClubs.begin(), t.humanClubs.end(), f->away) != t.humanClubs.end();
  prepareMatchDefaults(db, *m, prefs);
  m->humanSide = side;
  if (!f->venue.empty() && db.stadium(f->venue)) m->stadiumId = f->venue;
  // the light and the weather of the day (the same each time it is opened)
  Rng rng(mixSeed(t.comp.seed, static_cast<uint64_t>(fixtureId) * 31u + 7u));
  const bool final = comp::isFinal(t.comp, *f);
  m->timeOfDay = final ? "night" : (rng.uniform() < 0.45 ? "night" : rng.uniform() < 0.5 ? "evening" : "afternoon");
  const double w = rng.uniform();
  m->weather = w < 0.15 ? "rain" : w < 0.4 ? "cloudy" : "clear";
  m->context.competitionId = t.comp.id;
  m->context.competitionName = t.comp.name;
  m->context.stageLabel = fixtureLabel(t, *f);
  // the computer's side keeps the lineup it chose (none when the player has both)
  m->context.lockedSide = side < 0 || both ? -1 : 1 - side;
  m->context.hubScreen = "tournament-hub";
  // a final: its walk-out and, in the match that decides it, the trophy
  FinalShow& fs = m->context.finalShow;
  fs.on = final;
  fs.trophyOnShow = comp::decidesFinal(t.comp, *f);
  fs.titleAtStake = comp::mayDecideTitle(t.comp, *f);
  fs.trophy = t.comp.trophy;
  fs.primary = t.comp.primary;
  fs.secondary = t.comp.secondary;
  return m;
}

bool recordPlayed(const Database& db, TournamentSave& t, int fixtureId, const MatchOutcome& o, std::vector<std::string>* notes,
                  std::string* err) {
  comp::Fixture* f = t.comp.fixture(fixtureId);
  if (!f || f->played) {
    if (err) *err = "A partida não existe ou já foi disputada.";
    return false;
  }
  comp::Result r;
  r.hg = o.homeGoals;
  r.ag = o.awayGoals;
  for (const MatchOutcome::Goal& g : o.goals) {
    comp::GoalRecord gr;
    gr.minute = std::clamp(g.minute, 1, 120);
    gr.home = g.home;
    gr.player = g.playerId;
    gr.ownGoal = g.ownGoal;
    gr.penalty = g.penalty;
    r.goals.push_back(gr);
  }
  const comp::SideStrength hs = strength(db, f->home), as = strength(db, f->away);
  Rng rng(mixSeed(t.comp.seed, static_cast<uint64_t>(fixtureId) * 7727u + 3u));
  const comp::Decider d = comp::decider(t.comp, *f);
  const bool neutral = !f->venue.empty();
  if (o.abandoned) {
    r = comp::simulateFrom(r, o.minute, hs, as, neutral, d, t.comp.rules, rng);
    if (notes) notes->push_back(str::fmt("A partida foi encerrada aos %d minutos; o restante foi simulado.", o.minute));
  } else if (d.needed && comp::tieWinner(t.comp, *f, r).empty()) {
    r = comp::settle(r, hs, as, neutral, d, t.comp.rules, rng);
    if (notes) notes->push_back("A prorrogação e a disputa de pênaltis foram simuladas: a partida 3D ainda não tem prorrogação e pênaltis.");
  }
  return comp::record(t.comp, fixtureId, r, err);
}

std::optional<TitleDecision> titleDecidedBy(const Database& db, const TournamentSave& t, int fixtureId, const MatchOutcome& o) {
  if (o.abandoned || t.comp.finished) return std::nullopt;
  TournamentSave copy = t;
  if (!recordPlayed(db, copy, fixtureId, o, nullptr, nullptr)) return std::nullopt;
  if (!copy.comp.finished) completeTitleRound(db, copy);
  return titleDecidedIn(db, copy.comp, fixtureId, true, [&db](const std::string& id) { return playerName(db, id); });
}

int completeTitleRound(const Database& db, TournamentSave& t) {
  // (each simulated result comes from the fixture's own seed: the same in
  // the copy above and here)
  return t.comp.finished ? 0 : simulateRound(db, t, false);
}

std::pair<int, int> progress(const comp::Competition& c) {
  int played = 0;
  for (const comp::Fixture& f : c.fixtures) played += f.played ? 1 : 0;
  return {played, static_cast<int>(c.fixtures.size())};
}

std::string playerName(const Database& db, const std::string& playerId) {
  const Player* p = db.player(playerId);
  return p ? p->name : std::string();
}

}  // namespace tournament

// ---------------------------------------------------------------------------
// The store
// ---------------------------------------------------------------------------
namespace {
bool safeId(const std::string& id) {
  if (id.empty() || id.size() > 80) return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
}

std::string storeNow() {
  std::time_t t = std::time(nullptr);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", std::localtime(&t));
  return buf;
}
}  // namespace

std::vector<TournamentSummary> TournamentStore::list() const {
  std::vector<TournamentSummary> out;
  std::error_code ec;
  if (!fs::is_directory(dir_, ec)) return out;
  for (const auto& e : fs::directory_iterator(dir_, ec)) {
    if (!e.is_regular_file() || e.path().extension() != ".json") continue;
    TournamentSummary s;
    s.id = pathToUtf8(e.path().stem());
    Json j;
    std::string err;
    TournamentSave t;
    if (!loadJsonFile(e.path(), j, &err) || !tournamentFromJson(j, t, &err)) {
      s.compatible = false;
      s.name = s.id;
      s.problem = err.empty() ? std::string("Arquivo danificado") : err;
      out.push_back(s);
      continue;
    }
    s.name = t.comp.name;
    s.format = comp::formatName(t.comp.rules.format);
    s.champion = t.comp.champion;
    s.finished = t.comp.finished;
    s.updatedAt = t.updatedAt;
    std::tie(s.played, s.total) = tournament::progress(t.comp);
    out.push_back(s);
  }
  std::sort(out.begin(), out.end(), [](const TournamentSummary& a, const TournamentSummary& b) { return a.updatedAt > b.updatedAt; });
  return out;
}

bool TournamentStore::load(const std::string& id, TournamentSave& out, std::string* err) const {
  if (!safeId(id)) {
    if (err) *err = "Identificador de torneio inválido.";
    return false;
  }
  Json j;
  if (!loadJsonFile(fileFor(id), j, err)) return false;
  if (!tournamentFromJson(j, out, err)) return false;
  out.id = id;  // the file name is the id
  return true;
}

bool TournamentStore::save(TournamentSave& t, std::string* err) const {
  if (!safeId(t.id)) {
    if (err) *err = "Identificador de torneio inválido.";
    return false;
  }
  t.updatedAt = storeNow();
  t.gameVersion = kGameVersion;
  return saveJsonFile(fileFor(t.id), tournamentToJson(t), err, true);
}

bool TournamentStore::remove(const std::string& id, std::string* err) const {
  if (!safeId(id)) {
    if (err) *err = "Identificador de torneio inválido.";
    return false;
  }
  std::error_code ec;
  fs::remove(fileFor(id), ec);
  fs::path bak = fileFor(id);
  bak += ".bak";
  fs::remove(bak, ec);
  if (ec) {
    if (err) *err = ec.message();
    return false;
  }
  return true;
}

bool TournamentStore::exists(const std::string& id) const {
  std::error_code ec;
  return safeId(id) && fs::exists(fileFor(id), ec);
}

}  // namespace rsf
