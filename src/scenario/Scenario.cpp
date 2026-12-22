#include "scenario/Scenario.hpp"

#include <algorithm>
#include <ctime>
#include <map>
#include <set>

#include "career/Season.hpp"
#include "core/Paths.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "leagues/Database.hpp"
#include "tournament/Tournament.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {

std::vector<std::string> stringList(const Json& j, const char* key) {
  std::vector<std::string> out;
  if (const Json* a = jarr(j, key))
    for (const Json& v : *a)
      if (v.is_string()) out.push_back(v.get<std::string>());
  return out;
}

Json colors(Rgb a, Rgb b) { return Json::array({a.toHex(), b.toHex()}); }

void readColors(const Json& j, Rgb& a, Rgb& b) {
  const std::vector<std::string> c = stringList(j, "colors");
  if (c.size() > 0) a = Rgb::hex(c[0], a);
  if (c.size() > 1) b = Rgb::hex(c[1], b);
}

// the criteria in their order, the draw of lots always last
std::vector<comp::TieBreak> tidyTieBreaks(std::vector<comp::TieBreak> list) {
  std::vector<comp::TieBreak> out;
  for (comp::TieBreak t : list)
    if (t != comp::TieBreak::Lots && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
  out.push_back(comp::TieBreak::Lots);
  return out;
}

Json leagueToJsonS(const ScenarioLeague& l) {
  Json j = Json::object();
  j["id"] = l.id;
  j["origin"] = l.origin;
  j["name"] = l.name;
  j["shortName"] = l.shortName;
  j["country"] = l.country;
  j["season"] = l.season;
  if (l.seasonStart) j["seasonStart"] = l.seasonStart->iso();
  if (l.seasonEnd) j["seasonEnd"] = l.seasonEnd->iso();
  j["colors"] = colors(l.primary, l.secondary);
  j["trophy"] = l.trophy;
  j["clubs"] = l.clubs;
  j["legs"] = l.legs;
  j["pointsWin"] = l.pointsWin;
  Json tb = Json::array();
  for (comp::TieBreak t : l.tieBreaks) tb.push_back(comp::tieBreakKey(t));
  j["tieBreaks"] = tb;
  j["below"] = l.below;
  j["relegated"] = l.relegated;
  return j;
}

bool leagueFromJsonS(const Json& j, ScenarioLeague& l) {
  if (!j.is_object()) return false;
  l = ScenarioLeague{};
  l.id = jstr(j, "id");
  l.name = jstr(j, "name");
  if (l.id.empty() || l.name.empty()) return false;
  l.origin = jstr(j, "origin");
  l.shortName = jstr(j, "shortName");
  l.country = jstr(j, "country");
  l.season = jstr(j, "season");
  l.seasonStart = Date::parse(jstr(j, "seasonStart"));
  l.seasonEnd = Date::parse(jstr(j, "seasonEnd"));
  readColors(j, l.primary, l.secondary);
  l.trophy = std::clamp(jint(j, "trophy", 0), 0, 2);
  l.clubs = stringList(j, "clubs");
  l.legs = jint(j, "legs", 2) >= 2 ? 2 : 1;
  l.pointsWin = std::clamp(jint(j, "pointsWin", 3), 2, 3);
  if (const Json* tb = jarr(j, "tieBreaks")) {
    std::vector<comp::TieBreak> list;
    for (const Json& t : *tb)
      if (t.is_string())
        if (auto k = comp::tieBreakFromKey(t.get<std::string>())) list.push_back(*k);
    l.tieBreaks = tidyTieBreaks(list);
  }
  l.below = jstr(j, "below");
  l.relegated = std::max(0, jint(j, "relegated", 0));
  return true;
}

Json cupToJsonS(const ScenarioCup& c) {
  Json j = Json::object();
  j["id"] = c.id;
  j["origin"] = c.origin;
  j["name"] = c.name;
  j["shortName"] = c.shortName;
  j["colors"] = colors(c.primary, c.secondary);
  j["trophy"] = c.trophy;
  j["rules"] = comp::rulesToJson(c.rules);
  j["finalVenue"] = c.finalVenue;
  Json src = Json::array();
  for (const CupSource& s : c.sources) src.push_back(Json{{"league", s.league}, {"top", s.top}});
  j["sources"] = src;
  j["clubs"] = c.clubs;
  return j;
}

bool cupFromJsonS(const Json& j, ScenarioCup& c) {
  if (!j.is_object()) return false;
  c = ScenarioCup{};
  c.id = jstr(j, "id");
  c.name = jstr(j, "name");
  if (c.id.empty() || c.name.empty()) return false;
  c.origin = jstr(j, "origin");
  c.shortName = jstr(j, "shortName");
  readColors(j, c.primary, c.secondary);
  c.trophy = std::clamp(jint(j, "trophy", 1), 0, 2);
  if (const Json* r = jobj(j, "rules")) c.rules = comp::rulesFromJson(*r);
  c.rules.tieBreaks = tidyTieBreaks(c.rules.tieBreaks);
  c.finalVenue = jstr(j, "finalVenue");
  if (const Json* src = jarr(j, "sources"))
    for (const Json& s : *src) {
      CupSource cs;
      cs.league = jstr(s, "league");
      cs.top = std::max(0, jint(s, "top", 0));
      if (!cs.league.empty()) c.sources.push_back(cs);
    }
  c.clubs = stringList(j, "clubs");
  return true;
}

std::string nowStamp() {
  std::time_t t = std::time(nullptr);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", std::localtime(&t));
  return buf;
}

bool safeId(const std::string& id) {
  if (id.empty() || id.size() > 80) return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
}

// pleasant colour pairs for the new leagues and competitions
constexpr Rgb kPalette[][2] = {{{22, 92, 60}, {236, 206, 92}},  {{120, 22, 40}, {245, 245, 245}}, {{18, 50, 120}, {250, 196, 40}},
                               {{70, 30, 110}, {230, 230, 240}}, {{12, 110, 130}, {245, 245, 245}}, {{160, 60, 20}, {20, 24, 32}},
                               {{30, 30, 36}, {220, 180, 60}},   {{0, 120, 70}, {255, 255, 255}}};

std::string countryLabel(const Database& db, const std::string& code) {
  const std::string n = db.countryName(code);
  return n.empty() ? code : n;
}

}  // namespace

// ---------------------------------------------------------------------------
// Scenario
// ---------------------------------------------------------------------------
const ScenarioLeague* Scenario::league(const std::string& leagueId) const {
  for (const ScenarioLeague& l : leagues)
    if (l.id == leagueId) return &l;
  return nullptr;
}

ScenarioLeague* Scenario::league(const std::string& leagueId) {
  for (ScenarioLeague& l : leagues)
    if (l.id == leagueId) return &l;
  return nullptr;
}

const ScenarioCup* Scenario::cup(const std::string& cupId) const {
  for (const ScenarioCup& c : cups)
    if (c.id == cupId) return &c;
  return nullptr;
}

ScenarioCup* Scenario::cup(const std::string& cupId) {
  for (ScenarioCup& c : cups)
    if (c.id == cupId) return &c;
  return nullptr;
}

std::string Scenario::leagueOf(const std::string& clubId) const {
  for (const ScenarioLeague& l : leagues)
    if (std::find(l.clubs.begin(), l.clubs.end(), clubId) != l.clubs.end()) return l.id;
  return "";
}

int Scenario::clubCount() const {
  int n = 0;
  for (const ScenarioLeague& l : leagues) n += static_cast<int>(l.clubs.size());
  return n;
}

Json scenarioToJson(const Scenario& s) {
  Json j = Json::object();
  j["saveVersion"] = kScenarioSaveVersion;
  j["gameVersion"] = s.gameVersion.empty() ? std::string(kGameVersion) : s.gameVersion;
  j["id"] = s.id;
  j["name"] = s.name;
  j["description"] = s.description;
  j["createdAt"] = s.createdAt;
  j["updatedAt"] = s.updatedAt;
  Json leagues = Json::array();
  for (const ScenarioLeague& l : s.leagues) leagues.push_back(leagueToJsonS(l));
  j["leagues"] = leagues;
  Json cups = Json::array();
  for (const ScenarioCup& c : s.cups) cups.push_back(cupToJsonS(c));
  j["cups"] = cups;
  return j;
}

bool scenarioFromJson(const Json& j, Scenario& out, std::string* err) {
  if (!j.is_object()) {
    if (err) *err = "Arquivo de cenário inválido.";
    return false;
  }
  if (jint(j, "saveVersion", 0) > kScenarioSaveVersion) {
    if (err) *err = "Este cenário foi salvo por uma versão mais nova do jogo (" + jstr(j, "gameVersion", "?") + ").";
    return false;
  }
  Scenario s;
  s.id = jstr(j, "id");
  s.name = jstr(j, "name");
  s.description = jstr(j, "description");
  s.createdAt = jstr(j, "createdAt");
  s.updatedAt = jstr(j, "updatedAt");
  s.gameVersion = jstr(j, "gameVersion");
  std::set<std::string> ids;
  if (const Json* a = jarr(j, "leagues"))
    for (const Json& lj : *a) {
      ScenarioLeague l;
      if (leagueFromJsonS(lj, l) && ids.insert(l.id).second) s.leagues.push_back(std::move(l));
    }
  if (const Json* a = jarr(j, "cups"))
    for (const Json& cj : *a) {
      ScenarioCup c;
      if (cupFromJsonS(cj, c) && ids.insert(c.id).second) s.cups.push_back(std::move(c));
    }
  scenario::computeTiers(s);
  out = std::move(s);
  return true;
}

namespace scenario {

// ---------------------------------------------------------------------------
// Making
// ---------------------------------------------------------------------------
Scenario blank(const std::string& name) {
  Scenario s;
  s.name = str::trim(name).empty() ? std::string("Meu cenário") : str::trim(name);
  return s;
}

Scenario fromGame(const Database& db, const std::string& name) {
  Scenario s = blank(name);
  s.description = "Começou como uma cópia do universo do jogo: as suas ligas e copas, com os formatos do jogo.";
  for (const League& l : db.leagues()) {
    ScenarioLeague L = importLeague(db, s, l.id);
    if (!L.id.empty()) s.leagues.push_back(std::move(L));
  }
  computeTiers(s);
  for (const auto& [origin, title] : gameCups(db, s)) {
    ScenarioCup c = importCup(db, s, origin);
    if (!c.id.empty()) s.cups.push_back(std::move(c));
  }
  return s;
}

std::string freeId(const Scenario& s, const std::string& base) {
  std::string slug = str::slugify(base);
  if (slug.rfind("cen-", 0) != 0) slug = "cen-" + slug;
  if (slug.size() > 60) slug.resize(60);
  while (!slug.empty() && slug.back() == '-') slug.pop_back();
  if (slug == "cen") slug = "cen-item";
  auto taken = [&](const std::string& id) { return s.league(id) != nullptr || s.cup(id) != nullptr; };
  std::string id = slug;
  for (int n = 2; taken(id); ++n) id = slug + "-" + std::to_string(n);
  return id;
}

ScenarioLeague importLeague(const Database& db, const Scenario& s, const std::string& gameLeagueId, std::vector<std::string>* kept) {
  ScenarioLeague L;
  const League* g = db.league(gameLeagueId);
  if (!g) return L;
  L.id = freeId(s, "cen-" + g->id);
  L.origin = g->id;
  L.name = g->name;
  L.shortName = g->shortName;
  L.country = g->country;
  L.season = g->season;
  L.seasonStart = g->seasonStart;
  L.seasonEnd = g->seasonEnd;
  L.primary = g->primary;
  L.secondary = g->secondary;
  L.trophy = 0;
  for (const std::string& id : g->clubs) {
    if (s.leagueOf(id).empty()) L.clubs.push_back(id);
    else if (kept) kept->push_back(id);
  }
  L.legs = 2;
  L.pointsWin = 3;
  L.tieBreaks = tidyTieBreaks(career::leagueTieBreaks(g->country));
  return L;
}

std::vector<Calendar> calendars(const Database& db) {
  std::vector<Calendar> out;
  for (const League& l : db.leagues()) {
    if (!l.seasonStart || !l.seasonEnd || !(*l.seasonStart < *l.seasonEnd)) continue;
    bool seen = false;
    for (const Calendar& c : out) seen = seen || (c.start == *l.seasonStart && c.end == *l.seasonEnd);
    if (seen) continue;
    out.push_back({l.season, *l.seasonStart, *l.seasonEnd, l.season + " (" + l.seasonStart->br() + " a " + l.seasonEnd->br() + ")"});
  }
  if (out.empty()) {
    const Date ref = db.universe().referenceDate;
    Calendar c{str::fmt("%d/%02d", ref.year, (ref.year + 1) % 100), Date{ref.year, 8, 15}, Date{ref.year + 1, 5, 30}, ""};
    c.label = c.season + " (" + c.start.br() + " a " + c.end.br() + ")";
    out.push_back(c);
  }
  return out;
}

ScenarioLeague newLeague(const Database& db, const Scenario& s, const std::string& name, const std::string& country) {
  ScenarioLeague L;
  L.name = str::trim(name).empty() ? std::string("Nova liga") : str::trim(name);
  L.id = freeId(s, "cen-" + L.name);
  L.country = country.empty() ? std::string("BRA") : country;
  // the calendar of the game's league of the country (else the first one)
  const std::vector<Calendar> cals = calendars(db);
  Calendar cal = cals.front();
  for (const League& l : db.leagues())
    if (l.country == L.country && l.seasonStart && l.seasonEnd) {
      cal = Calendar{l.season, *l.seasonStart, *l.seasonEnd, ""};
      break;
    }
  L.season = cal.season;
  L.seasonStart = cal.start;
  L.seasonEnd = cal.end;
  const size_t pick = static_cast<size_t>(hashString(L.id) % std::size(kPalette));
  L.primary = kPalette[pick][0];
  L.secondary = kPalette[pick][1];
  L.tieBreaks = tidyTieBreaks(career::leagueTieBreaks(L.country));
  return L;
}

std::vector<std::pair<std::string, std::string>> gameCups(const Database& db, const Scenario& s) {
  std::vector<std::pair<std::string, std::string>> out;
  std::vector<std::string> countries;
  for (const ScenarioLeague& l : s.leagues)
    if (!l.country.empty() && std::find(countries.begin(), countries.end(), l.country) == countries.end()) countries.push_back(l.country);
  for (const std::string& c : countries)
    out.push_back({"copa-nacional:" + c, std::string(career::kNationalCupName) + " (" + countryLabel(db, c) + ")"});
  out.push_back({career::kInternationalCupId, career::kInternationalCupName});
  return out;
}

ScenarioCup importCup(const Database& db, const Scenario& s, const std::string& origin) {
  ScenarioCup C;
  comp::Competition model;
  const std::string nationalKey = std::string(career::kNationalCupId) + ":";
  if (origin.rfind(nationalKey, 0) == 0) {
    const std::string country = origin.substr(nationalKey.size());
    career::nationalCupModel(db, country, model);
    C.name = std::string(career::kNationalCupName) + " (" + countryLabel(db, country) + ")";
    C.shortName = career::kNationalCupName;
    for (const ScenarioLeague& l : s.leagues)
      if (l.country == country) C.sources.push_back({l.id, 0});
    C.id = freeId(s, "cen-copa-nacional-" + utf8::fold(country));
  } else if (origin == career::kInternationalCupId) {
    // the best of each top division, by the game's quotas (or the best four
    // of each when the scenario's top divisions are too few for them)
    std::vector<League> tops;
    for (const ScenarioLeague& l : s.leagues)
      if (l.tier == 1) tops.push_back(asLeague(l));
    const std::map<std::string, int> quotas = career::internationalQuotas(db, tops);
    int n = 0;
    for (const League& l : tops) {
      int q = 0;
      if (!quotas.empty()) {
        auto it = quotas.find(l.id);
        q = it == quotas.end() ? 0 : it->second;
      } else if (l.clubs.size() >= 4) {
        q = std::min<int>(4, static_cast<int>(l.clubs.size()) / 2);
      }
      if (q > 0) {
        C.sources.push_back({l.id, q});
        n += q;
      }
    }
    career::internationalCupModel(db, n, 0, model);
    C.name = career::kInternationalCupName;
    C.shortName = model.shortName;
    C.id = freeId(s, "cen-copa-internacional");
  } else {
    return C;
  }
  C.origin = origin;
  C.primary = model.primary;
  C.secondary = model.secondary;
  C.trophy = model.trophy;
  C.rules = model.rules;
  C.rules.tieBreaks = tidyTieBreaks(C.rules.tieBreaks);
  C.finalVenue = model.finalVenue;
  // a format that does not suit the clubs found: a knockout
  int n = static_cast<int>(cupClubs(s, C, [](const ScenarioLeague& l) { return l.clubs; }).size());
  if (n >= 2 && !comp::validate(C.rules, n).empty()) {
    C.rules.format = comp::Format::Knockout;
    C.rules.promoted = 0;
  }
  return C;
}

ScenarioCup newCup(const Scenario& s, const std::string& name) {
  ScenarioCup C;
  C.name = str::trim(name).empty() ? std::string("Nova copa") : str::trim(name);
  C.id = freeId(s, "cen-" + C.name);
  C.rules = comp::Rules{};
  C.rules.format = comp::Format::Knockout;
  C.rules.knockoutLegs = 1;
  C.rules.finalLegs = 1;
  C.rules.extraTime = true;
  C.rules.tieBreaks = tidyTieBreaks(C.rules.tieBreaks);
  const size_t pick = static_cast<size_t>((hashString(C.id) >> 7) % std::size(kPalette));
  C.primary = kPalette[pick][0];
  C.secondary = kPalette[pick][1];
  C.trophy = 1;
  return C;
}

// ---------------------------------------------------------------------------
// Clubs
// ---------------------------------------------------------------------------
std::string addClub(Scenario& s, const std::string& leagueId, const std::string& clubId) {
  ScenarioLeague* to = s.league(leagueId);
  if (!to || clubId.empty()) return "";
  const std::string from = s.leagueOf(clubId);
  if (from == leagueId) return "";
  if (!from.empty()) removeClub(s, from, clubId);
  to->clubs.push_back(clubId);
  return from;
}

bool removeClub(Scenario& s, const std::string& leagueId, const std::string& clubId) {
  ScenarioLeague* l = s.league(leagueId);
  if (!l) return false;
  auto it = std::find(l->clubs.begin(), l->clubs.end(), clubId);
  if (it == l->clubs.end()) return false;
  l->clubs.erase(it);
  return true;
}

bool replaceClub(Scenario& s, const std::string& leagueId, const std::string& oldId, const std::string& newId, std::string* left) {
  if (left) left->clear();
  ScenarioLeague* l = s.league(leagueId);
  if (!l || oldId == newId || newId.empty()) return false;
  if (std::find(l->clubs.begin(), l->clubs.end(), oldId) == l->clubs.end()) return false;
  const std::string from = s.leagueOf(newId);
  if (from == leagueId) return false;  // already in it: nothing to replace
  if (!from.empty()) removeClub(s, from, newId);
  l = s.league(leagueId);
  auto it = std::find(l->clubs.begin(), l->clubs.end(), oldId);
  *it = newId;
  if (left) *left = from;
  return true;
}

std::optional<std::string> copyClub(Database& db, const std::string& clubId, const std::string& name, std::string* err) {
  const Club* src = db.club(clubId);
  if (!src) {
    if (err) *err = "Clube não encontrado.";
    return std::nullopt;
  }
  Club c = *src;
  const std::vector<Player> squad = db.squad(clubId);
  const std::string original = src->name;
  c.name = str::trim(name).empty() ? original + " (cópia)" : str::trim(name);
  c.fullName = c.name;
  c.source = "Cópia de " + original + " (Criador de Cenários do RSF27)";
  const auto id = db.createClub(c, err);
  if (!id) return std::nullopt;
  std::vector<Player> players;
  std::set<std::string> used;
  for (const Player& p : squad) {
    Player q = p;
    do {
      q.id = db.makePlayerId(p.name);
    } while (!used.insert(q.id).second);
    // the same player: his look, foot and penalty style no longer come from the id
    q.look = p.appearance();
    q.look.custom = true;
    q.foot = p.preferredFoot();
    q.penStyle = p.penaltyStyle();
    q.clubId = *id;
    players.push_back(std::move(q));
  }
  if (!db.saveSquad(*id, players, err)) {
    db.deleteCustomClub(*id, nullptr);
    return std::nullopt;
  }
  return id;
}

void removeLeague(Scenario& s, const std::string& leagueId) {
  s.leagues.erase(std::remove_if(s.leagues.begin(), s.leagues.end(), [&](const ScenarioLeague& l) { return l.id == leagueId; }),
                  s.leagues.end());
  for (ScenarioLeague& l : s.leagues)
    if (l.below == leagueId) {
      l.below.clear();
      l.relegated = 0;
    }
  for (ScenarioCup& c : s.cups)
    c.sources.erase(std::remove_if(c.sources.begin(), c.sources.end(), [&](const CupSource& x) { return x.league == leagueId; }),
                    c.sources.end());
  computeTiers(s);
}

// ---------------------------------------------------------------------------
// Divisions
// ---------------------------------------------------------------------------
const ScenarioLeague* above(const Scenario& s, const std::string& leagueId) {
  for (const ScenarioLeague& l : s.leagues)
    if (l.below == leagueId && l.id != leagueId) return &l;
  return nullptr;
}

void computeTiers(Scenario& s) {
  for (ScenarioLeague& l : s.leagues) {
    int tier = 1;
    std::string at = l.id;
    for (size_t guard = 0; guard < s.leagues.size(); ++guard) {
      const ScenarioLeague* up = above(s, at);
      if (!up || up->id == l.id) break;  // the top, or a cycle
      ++tier;
      at = up->id;
    }
    l.tier = tier;
  }
}

int zoneUp(const Scenario& s, const ScenarioLeague& l) {
  int up = 0;
  if (const ScenarioLeague* a = above(s, l.id)) up = a->relegated;
  for (const ScenarioCup& c : s.cups)
    for (const CupSource& src : c.sources)
      if (src.league == l.id && src.top > 0) up = std::max(up, src.top);
  return std::min(up, static_cast<int>(l.clubs.size()));
}

// ---------------------------------------------------------------------------
// In competition terms
// ---------------------------------------------------------------------------
League asLeague(const ScenarioLeague& l) {
  League out;
  out.id = l.id;
  out.name = l.name;
  out.shortName = l.shortName.empty() ? l.name : l.shortName;
  out.country = l.country;
  out.season = l.season;
  out.seasonStart = l.seasonStart;
  out.seasonEnd = l.seasonEnd;
  out.tier = l.tier;
  out.format = l.legs >= 2 ? "Pontos corridos, turno e returno" : "Pontos corridos, turno único";
  out.clubs = l.clubs;
  out.primary = l.primary;
  out.secondary = l.secondary;
  out.source = "Criador de Cenários do RSF27";
  return out;
}

comp::Rules leagueRules(const Scenario& s, const ScenarioLeague& l) {
  comp::Rules r;
  r.format = comp::Format::League;
  r.legs = l.legs >= 2 ? 2 : 1;
  r.pointsWin = l.pointsWin;
  r.pointsDraw = 1;
  r.tieBreaks = tidyTieBreaks(l.tieBreaks);
  r.promoted = zoneUp(s, l);
  r.relegated = l.below.empty() || !s.league(l.below) ? 0 : l.relegated;
  return r;
}

std::vector<std::string> cupClubs(const Scenario& s, const ScenarioCup& cup, const Ranking& rank) {
  std::vector<std::string> out;
  auto add = [&](const std::string& id) {
    if (!id.empty() && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
  };
  for (const CupSource& src : cup.sources) {
    const ScenarioLeague* l = s.league(src.league);
    if (!l) continue;
    const std::vector<std::string> order = rank(*l);
    const size_t n = src.top > 0 ? std::min(order.size(), static_cast<size_t>(src.top)) : order.size();
    for (size_t i = 0; i < n; ++i) add(order[i]);
  }
  for (const std::string& id : cup.clubs) add(id);
  return out;
}

Ranking strengthRanking(const Database& db) {
  const Database* d = &db;
  return [d](const ScenarioLeague& l) { return tournament::bySeed(*d, l.clubs); };
}

std::string cupKind(const Database& db, const Scenario& s, const ScenarioCup& cup, std::string* country) {
  std::set<std::string> countries;
  for (const CupSource& src : cup.sources)
    if (const ScenarioLeague* l = s.league(src.league)) countries.insert(l->country);
  for (const std::string& id : cup.clubs)
    if (const Club* c = db.club(id)) countries.insert(c->country);
  if (countries.size() == 1) {
    if (country) *country = *countries.begin();
    return "cup";
  }
  if (country) country->clear();
  return countries.empty() ? "cup" : "international";
}

comp::Competition cupModel(const Database& db, const Scenario& s, const ScenarioCup& cup) {
  comp::Competition k;
  k.id = cup.id;
  k.name = cup.name;
  k.shortName = cup.shortName.empty() ? cup.name : cup.shortName;
  std::string country;
  k.kind = cupKind(db, s, cup, &country);
  k.country = country;
  k.tier = 1;
  k.rules = cup.rules;
  k.rules.tieBreaks = tidyTieBreaks(k.rules.tieBreaks);
  k.primary = cup.primary;
  k.secondary = cup.secondary;
  k.trophy = cup.trophy;
  k.finalVenue = !cup.finalVenue.empty() && db.stadium(cup.finalVenue) ? cup.finalVenue : std::string();
  return k;
}

// ---------------------------------------------------------------------------
// Checking
// ---------------------------------------------------------------------------
std::vector<std::string> problems(const Database& db, const Scenario& s) {
  std::vector<std::string> out;
  if (str::trim(s.name).empty()) out.push_back("Dê um nome ao cenário.");
  if (s.leagues.empty()) out.push_back("O cenário precisa de pelo menos uma liga.");
  auto clubName = [&](const std::string& id) {
    const Club* c = db.club(id);
    return c ? c->name : id;
  };
  // a club in one league only
  std::map<std::string, std::string> home;
  for (const ScenarioLeague& l : s.leagues)
    for (const std::string& id : l.clubs) {
      auto [it, fresh] = home.emplace(id, l.name);
      if (!fresh) out.push_back(clubName(id) + " está em duas ligas (" + it->second + " e " + l.name + ").");
    }
  std::map<std::string, std::string> aboveOf;  // league id -> the league that has it below
  for (const ScenarioLeague& l : s.leagues) {
    const std::string name = str::trim(l.name).empty() ? std::string("Uma liga sem nome") : l.name;
    if (str::trim(l.name).empty()) out.push_back("Uma das ligas está sem nome.");
    const int n = static_cast<int>(l.clubs.size());
    if (n < 2) out.push_back(name + ": precisa de pelo menos 2 clubes (tem " + std::to_string(n) + ").");
    for (const std::string& id : l.clubs) {
      if (!db.club(id)) out.push_back(name + ": o clube " + id + " não existe mais (foi apagado).");
      else if (db.squad(id).size() < 11)
        out.push_back(name + ": o " + clubName(id) + str::fmt(" tem %zu jogadores (mínimo 11).", db.squad(id).size()));
    }
    if (!l.below.empty()) {
      const ScenarioLeague* b = s.league(l.below);
      if (l.below == l.id) out.push_back(name + ": não pode ser a divisão abaixo de si mesma.");
      else if (!b) out.push_back(name + ": a divisão abaixo não existe mais.");
      else {
        auto [it, fresh] = aboveOf.emplace(l.below, l.name);
        if (!fresh)
          out.push_back(b->name + " é a divisão abaixo de duas ligas (" + it->second + " e " + l.name +
                        "); cada liga só pode ter uma divisão acima.");
        const int nb = static_cast<int>(b->clubs.size());
        if (l.relegated > n / 2 || l.relegated > nb / 2)
          out.push_back(name + str::fmt(": rebaixa %d clubes, mais que a metade de uma das divisões.", l.relegated));
      }
    } else if (l.relegated > 0) {
      out.push_back(name + ": rebaixa clubes sem ter uma divisão abaixo.");
    }
    // the clubs going up and down are different ones
    if (const ScenarioLeague* a = above(s, l.id))
      if (!l.below.empty() && a->relegated + l.relegated > n)
        out.push_back(name + ": sobem e descem mais clubes do que a liga tem.");
    // a cycle of divisions
    std::string at = l.below;
    for (size_t guard = 0; !at.empty() && guard <= s.leagues.size(); ++guard) {
      if (at == l.id) {
        out.push_back("As divisões de " + name + " formam um ciclo (uma liga abaixo dela volta a ela).");
        break;
      }
      const ScenarioLeague* b = s.league(at);
      at = b ? b->below : std::string();
    }
    if (n >= 2) {
      const std::string bad = comp::validate(leagueRules(s, l), n);
      if (!bad.empty()) out.push_back(name + ": " + bad);
    }
  }
  for (const ScenarioCup& c : s.cups) {
    const std::string name = str::trim(c.name).empty() ? std::string("Uma competição sem nome") : c.name;
    if (str::trim(c.name).empty()) out.push_back("Uma das competições está sem nome.");
    for (const CupSource& src : c.sources) {
      const ScenarioLeague* l = s.league(src.league);
      if (!l) out.push_back(name + ": usa uma liga que não existe mais no cenário.");
      else if (src.top > static_cast<int>(l->clubs.size()))
        out.push_back(name + str::fmt(": pede os %d melhores da liga ", src.top) + l->name + str::fmt(", que tem %zu clubes.", l->clubs.size()));
    }
    for (const std::string& id : c.clubs) {
      if (!db.club(id)) out.push_back(name + ": o clube " + id + " não existe mais (foi apagado).");
      else if (db.squad(id).size() < 11)
        out.push_back(name + ": o " + clubName(id) + str::fmt(" tem %zu jogadores (mínimo 11).", db.squad(id).size()));
    }
    const int n = static_cast<int>(cupClubs(s, c, [](const ScenarioLeague& l) { return l.clubs; }).size());
    if (n < 2) out.push_back(name + ": precisa de pelo menos 2 clubes (tem " + std::to_string(n) + ").");
    else {
      const std::string bad = comp::validate(c.rules, n);
      if (!bad.empty()) out.push_back(name + ": " + bad);
    }
  }
  return out;
}

std::string summary(const Scenario& s) {
  const int leagues = static_cast<int>(s.leagues.size()), cups = static_cast<int>(s.cups.size()), clubs = s.clubCount();
  return str::fmt("%d liga%s  •  %d clube%s  •  %d competiç%s", leagues, leagues == 1 ? "" : "s", clubs, clubs == 1 ? "" : "s", cups,
                  cups == 1 ? "ão" : "ões");
}

}  // namespace scenario

// ---------------------------------------------------------------------------
// The store
// ---------------------------------------------------------------------------
std::vector<ScenarioSummary> ScenarioStore::list() const {
  std::vector<ScenarioSummary> out;
  std::error_code ec;
  if (!fs::is_directory(dir_, ec)) return out;
  for (const auto& e : fs::directory_iterator(dir_, ec)) {
    if (!e.is_regular_file() || e.path().extension() != ".json") continue;
    ScenarioSummary sum;
    sum.id = pathToUtf8(e.path().stem());
    Json j;
    std::string err;
    Scenario s;
    if (!loadJsonFile(e.path(), j, &err) || !scenarioFromJson(j, s, &err)) {
      sum.compatible = false;
      sum.name = jstr(j, "name", sum.id);
      sum.problem = err.empty() ? std::string("Arquivo danificado") : err;
      out.push_back(sum);
      continue;
    }
    sum.name = s.name;
    sum.description = s.description;
    sum.updatedAt = s.updatedAt;
    sum.leagues = static_cast<int>(s.leagues.size());
    sum.cups = static_cast<int>(s.cups.size());
    sum.clubs = s.clubCount();
    out.push_back(sum);
  }
  std::sort(out.begin(), out.end(), [](const ScenarioSummary& a, const ScenarioSummary& b) { return a.updatedAt > b.updatedAt; });
  return out;
}

bool ScenarioStore::load(const std::string& id, Scenario& out, std::string* err) const {
  if (!safeId(id)) {
    if (err) *err = "Identificador de cenário inválido.";
    return false;
  }
  Json j;
  if (!loadJsonFile(fileFor(id), j, err)) return false;
  if (!scenarioFromJson(j, out, err)) return false;
  out.id = id;  // the file name is the id
  return true;
}

bool ScenarioStore::save(Scenario& s, std::string* err) const {
  if (s.id.empty()) {
    std::string slug = str::slugify(s.name);
    if (slug.size() > 40) slug.resize(40);
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    s.id = makeUniqueId("cenario" + (slug.empty() ? std::string() : "-" + slug));
  }
  if (!safeId(s.id)) {
    if (err) *err = "Identificador de cenário inválido.";
    return false;
  }
  s.updatedAt = nowStamp();
  if (s.createdAt.empty()) s.createdAt = s.updatedAt;
  s.gameVersion = kGameVersion;
  return saveJsonFile(fileFor(s.id), scenarioToJson(s), err, true);
}

bool ScenarioStore::remove(const std::string& id, std::string* err) const {
  if (!safeId(id)) {
    if (err) *err = "Identificador de cenário inválido.";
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

bool ScenarioStore::exists(const std::string& id) const {
  std::error_code ec;
  return safeId(id) && fs::exists(fileFor(id), ec);
}

}  // namespace rsf
