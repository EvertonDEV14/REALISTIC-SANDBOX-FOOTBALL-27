#include "leagues/Database.hpp"

#include <algorithm>
#include <chrono>

#include "core/Json.hpp"
#include "core/Log.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "players/RatingModel.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {
const std::vector<Player> kEmptySquad;

std::vector<fs::path> jsonFilesIn(const fs::path& dir) {
  std::vector<fs::path> out;
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) return out;
  for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator();
       it.increment(ec)) {
    if (it->is_regular_file(ec) && it->path().extension() == ".json") out.push_back(it->path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

bool byName(const Club* a, const Club* b) { return utf8::fold(a->name) < utf8::fold(b->name); }
}  // namespace

void Database::warn(const std::string& w) {
  warnings_.push_back(w);
  log::warn("%s", w.c_str());
}

fs::path Database::overrideDir(const char* sub) const { return paths_.universeOverrides(universe_.id) / sub; }

bool Database::begin(const AppPaths& paths, std::string* err) {
  *this = Database{};
  paths_ = paths;
  stage_ = "Lendo universo";
  Json uj;
  if (!loadJsonFile(paths.data() / "universes" / "default" / "universe.json", uj, err)) return false;
  if (!universeFromJson(uj, universe_, err)) return false;

  Json cj;
  std::string cerr;
  if (loadJsonFile(paths.data() / "countries.json", cj, &cerr)) {
    if (const Json* arr = jarr(cj, "countries")) {
      for (const auto& x : *arr) {
        Country c;
        if (countryFromJson(x, c)) {
          countryIndex_[c.code] = countries_.size();
          countries_.push_back(std::move(c));
        }
      }
    }
  } else {
    warn("Países: " + cerr);
  }

  Json rj;
  std::string rerr;
  if (loadJsonFile(paths.data() / "rules" / "rating_model.json", rj, &rerr)) {
    RatingModel model;
    if (model.loadJson(rj, &rerr)) {
      std::string diff;
      if (!model.sameAs(RatingModel{}, &diff))
        log::info("Modelo de avaliação personalizado carregado (difere do padrão em: %s)", diff.c_str());
      setRatingModel(model);
    } else {
      warn("Modelo de avaliação inválido, usando o padrão: " + rerr);
    }
  } else {
    warn("Modelo de avaliação não encontrado, usando o padrão: " + rerr);
  }

  for (const auto& id : universe_.leagues) tasks_.push_back({TaskKind::League, paths.data() / "leagues" / (id + ".json")});
  queueDir(TaskKind::Stadium, paths.data() / "stadiums");
  queueDir(TaskKind::Club, paths.data() / "clubs");
  queueDir(TaskKind::Squad, paths.data() / "players");
  queueDir(TaskKind::OverrideLeague, overrideDir("leagues"));
  queueDir(TaskKind::OverrideStadium, overrideDir("stadiums"));
  queueDir(TaskKind::OverrideClub, overrideDir("clubs"));
  queueDir(TaskKind::OverrideSquad, overrideDir("players"));

  std::string aerr;
  if (!ads_.load(adsFile(), &aerr)) warn("Placas de publicidade (ads.json ignorado até ser salvo de novo): " + aerr);
  return true;
}

fs::path Database::adsFile() const { return paths_.universeOverrides(universe_.id) / "ads.json"; }

bool Database::saveAds(const AdCatalog& ads, std::string* err) {
  if (!ads.save(adsFile(), err)) return false;
  ads_ = ads;
  return true;
}

void Database::queueDir(TaskKind kind, const fs::path& dir) {
  for (auto& p : jsonFilesIn(dir)) tasks_.push_back({kind, p});
}

float Database::progress() const {
  if (ready_) return 1.0f;
  if (tasks_.empty()) return 0.0f;
  return static_cast<float>(nextTask_) / static_cast<float>(tasks_.size() + 1);
}

bool Database::step(double budget) {
  if (ready_) return true;
  auto start = std::chrono::steady_clock::now();
  while (nextTask_ < tasks_.size()) {
    runTask(tasks_[nextTask_++]);
    double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (elapsed >= budget) return false;
  }
  finish();
  return true;
}

bool Database::loadAll(const AppPaths& paths, std::string* err) {
  if (!begin(paths, err)) return false;
  while (!step(1.0)) {
  }
  return true;
}

bool Database::loadSquadFile(const fs::path& p, std::string* clubId, std::vector<Player>& out, std::string* season,
                             std::string* err) const {
  Json j;
  if (!loadJsonFile(p, j, err)) return false;
  *clubId = jstr(j, "clubId");
  if (clubId->empty()) {
    if (err) *err = pathToUtf8(p.filename()) + ": clubId ausente";
    return false;
  }
  if (season) *season = jstr(j, "season");
  out.clear();
  if (const Json* arr = jarr(j, "players")) {
    for (const auto& pj : *arr) {
      Player pl;
      std::string perr;
      if (playerFromJson(pj, pl, &perr)) {
        pl.clubId = *clubId;
        out.push_back(std::move(pl));
      }
    }
  }
  return true;
}

void Database::runTask(const Task& t) {
  std::string err;
  Json j;
  switch (t.kind) {
    case TaskKind::League:
    case TaskKind::OverrideLeague: {
      stage_ = "Carregando ligas";
      League l;
      if (!loadJsonFile(t.path, j, &err) || !leagueFromJson(j, l, &err)) {
        warn("Liga: " + err);
        return;
      }
      auto it = std::find_if(leagues_.begin(), leagues_.end(), [&](const League& x) { return x.id == l.id; });
      if (it != leagues_.end()) *it = std::move(l);
      else if (t.kind == TaskKind::League) leagues_.push_back(std::move(l));
      else warn("Liga desconhecida ignorada: " + l.id);
      return;
    }
    case TaskKind::Stadium:
    case TaskKind::OverrideStadium: {
      stage_ = "Carregando estádios";
      Stadium s;
      if (!loadJsonFile(t.path, j, &err) || !stadiumFromJson(j, s, &err)) {
        warn("Estádio: " + err);
        return;
      }
      if (t.kind == TaskKind::Stadium) {
        baseStadiumFiles_[s.id] = t.path;
        s.custom = false;
      } else if (baseStadiumFiles_.count(s.id)) {
        s.custom = false;
        modifiedStadiums_.insert(s.id);
      } else {
        s.custom = true;  // a stadium that only exists in the player's saves
      }
      stadiums_[s.id] = std::move(s);
      return;
    }
    case TaskKind::Club:
    case TaskKind::OverrideClub: {
      stage_ = "Carregando clubes";
      Club c;
      if (!loadJsonFile(t.path, j, &err) || !clubFromJson(j, c, &err)) {
        warn("Clube: " + err);
        return;
      }
      if (t.kind == TaskKind::Club) {
        baseClubFiles_[c.id] = t.path;
        c.custom = false;
      } else if (!clubs_.count(c.id)) {
        c.custom = true;  // a club that only exists in the player's saves
      } else {
        c.custom = false;
        modifiedClubs_.insert(c.id);
      }
      clubs_[c.id] = std::move(c);
      return;
    }
    case TaskKind::Squad:
    case TaskKind::OverrideSquad: {
      stage_ = "Carregando jogadores";
      std::string clubId, season;
      std::vector<Player> players;
      if (!loadSquadFile(t.path, &clubId, players, &season, &err)) {
        warn("Elenco: " + err);
        return;
      }
      if (t.kind == TaskKind::Squad) baseSquadFiles_[clubId] = t.path;
      else modifiedSquads_.insert(clubId);
      squads_[clubId] = std::move(players);
      squadSeasons_[clubId] = season;
      return;
    }
  }
}

void Database::finish() {
  stage_ = "Validando dados";
  // Keep only the leagues listed by the universe, in its order.
  std::vector<League> ordered;
  for (const auto& id : universe_.leagues) {
    auto it = std::find_if(leagues_.begin(), leagues_.end(), [&](const League& l) { return l.id == id; });
    if (it != leagues_.end()) ordered.push_back(*it);
    else warn("Liga ausente: " + id);
  }
  leagues_ = std::move(ordered);
  for (auto& l : leagues_) {
    std::vector<std::string> valid;
    for (const auto& cid : l.clubs) {
      if (clubs_.count(cid)) valid.push_back(cid);
      else warn("Clube listado na liga " + l.id + " não encontrado: " + cid);
    }
    l.clubs = std::move(valid);
  }
  for (auto& [id, c] : clubs_) {
    if (!squads_.count(id)) squads_[id] = {};
    if (!c.stadiumId.empty() && !stadiums_.count(c.stadiumId)) warn("Estádio não encontrado para " + c.name);
  }
  for (auto it = squads_.begin(); it != squads_.end();) {
    if (!clubs_.count(it->first)) {
      warn("Elenco de clube desconhecido ignorado: " + it->first);
      it = squads_.erase(it);
    } else {
      ++it;
    }
  }
  playerIndex_.clear();
  for (auto& [cid, players] : squads_) {
    for (size_t i = 0; i < players.size(); ++i) {
      players[i].clubId = cid;
      auto [pos, inserted] = playerIndex_.emplace(players[i].id, std::make_pair(cid, i));
      if (!inserted) warn("ID de jogador duplicado: " + players[i].id);
    }
  }
  ready_ = true;
  stage_ = "Pronto";
  log::info("Banco de dados: %zu ligas, %zu clubes, %zu jogadores, %zu estádios, %zu avisos", leagues_.size(),
            clubs_.size(), playerIndex_.size(), stadiums_.size(), warnings_.size());
}

const Country* Database::country(const std::string& code) const {
  auto it = countryIndex_.find(code);
  return it == countryIndex_.end() ? nullptr : &countries_[it->second];
}

std::string Database::countryName(const std::string& code) const {
  const Country* c = country(code);
  return c ? c->name : (code.empty() ? std::string("Indefinido") : code);
}

const League* Database::league(const std::string& id) const {
  for (const auto& l : leagues_)
    if (l.id == id) return &l;
  return nullptr;
}

const Club* Database::club(const std::string& id) const {
  auto it = clubs_.find(id);
  return it == clubs_.end() ? nullptr : &it->second;
}

std::vector<const Club*> Database::clubsInLeague(const std::string& leagueId) const {
  std::vector<const Club*> out;
  if (const League* l = league(leagueId))
    for (const auto& cid : l->clubs)
      if (const Club* c = club(cid)) out.push_back(c);
  std::sort(out.begin(), out.end(), byName);
  return out;
}

std::vector<const Club*> Database::customClubs() const {
  std::vector<const Club*> out;
  for (const auto& [id, c] : clubs_)
    if (c.custom) out.push_back(&c);
  std::sort(out.begin(), out.end(), byName);
  return out;
}

std::vector<const Club*> Database::allClubs() const {
  std::vector<const Club*> out;
  for (const auto& [id, c] : clubs_) out.push_back(&c);
  std::sort(out.begin(), out.end(), byName);
  return out;
}

bool Database::isModified(const std::string& id) const { return modifiedClubs_.count(id) || modifiedSquads_.count(id); }

bool Database::isCustom(const std::string& id) const {
  const Club* c = club(id);
  return c && c->custom;
}

const std::vector<Player>& Database::squad(const std::string& clubId) const {
  auto it = squads_.find(clubId);
  return it == squads_.end() ? kEmptySquad : it->second;
}

const Player* Database::player(const std::string& playerId) const {
  auto it = playerIndex_.find(playerId);
  if (it == playerIndex_.end()) return nullptr;
  const auto& sq = squad(it->second.first);
  return it->second.second < sq.size() ? &sq[it->second.second] : nullptr;
}

size_t Database::playerCount() const { return playerIndex_.size(); }

const Stadium* Database::stadium(const std::string& id) const {
  auto it = stadiums_.find(id);
  return it == stadiums_.end() ? nullptr : &it->second;
}

std::vector<const Stadium*> Database::stadiums() const {
  std::vector<const Stadium*> out;
  for (const auto& [id, s] : stadiums_) out.push_back(&s);
  std::sort(out.begin(), out.end(), [](const Stadium* a, const Stadium* b) { return utf8::fold(a->name) < utf8::fold(b->name); });
  return out;
}

std::vector<const Club*> Database::clubsAtStadium(const std::string& stadiumId) const {
  std::vector<const Club*> out;
  if (stadiumId.empty()) return out;
  for (const auto& [id, c] : clubs_)
    if (c.stadiumId == stadiumId) out.push_back(&c);
  std::sort(out.begin(), out.end(), byName);
  return out;
}

bool Database::isStadiumModified(const std::string& stadiumId) const { return modifiedStadiums_.count(stadiumId) > 0; }

std::string Database::seasonOf(const std::string& clubId) const {
  auto it = squadSeasons_.find(clubId);
  if (it != squadSeasons_.end() && !it->second.empty()) return it->second;
  if (const Club* c = club(clubId))
    if (const League* l = league(c->leagueId)) return l->season;
  return universe_.seasonLabel;
}

bool Database::saveClub(const Club& c, std::string* err) {
  if (c.id.empty() || c.name.empty()) {
    if (err) *err = "O clube precisa de um nome.";
    return false;
  }
  Club copy = c;
  ensureDefaultKits(copy);
  if (!saveJsonFile(overrideDir("clubs") / (c.id + ".json"), clubToJson(copy), err, true)) return false;
  bool existedInBase = baseClubFiles_.count(c.id) > 0;
  copy.custom = !existedInBase;
  if (existedInBase) modifiedClubs_.insert(c.id);
  clubs_[c.id] = std::move(copy);
  if (!squads_.count(c.id)) squads_[c.id] = {};
  return true;
}

bool Database::saveSquad(const std::string& clubId, const std::vector<Player>& players, std::string* err) {
  if (!clubs_.count(clubId)) {
    if (err) *err = "Clube inexistente.";
    return false;
  }
  Json j = Json::object();
  j["schemaVersion"] = kDataSchemaVersion;
  j["clubId"] = clubId;
  j["season"] = seasonOf(clubId);
  Json arr = Json::array();
  for (const auto& p : players) arr.push_back(playerToJson(p));
  j["players"] = arr;
  if (!saveJsonFile(overrideDir("players") / (clubId + ".json"), j, err, true)) return false;
  if (baseSquadFiles_.count(clubId)) modifiedSquads_.insert(clubId);
  // Update in-memory squad and the player index.
  for (const auto& old : squads_[clubId]) playerIndex_.erase(old.id);
  squads_[clubId] = players;
  auto& sq = squads_[clubId];
  for (size_t i = 0; i < sq.size(); ++i) {
    sq[i].clubId = clubId;
    playerIndex_[sq[i].id] = {clubId, i};
  }
  return true;
}

bool Database::saveStadium(const Stadium& s, std::string* err) {
  if (s.id.empty() || s.name.empty()) {
    if (err) *err = "O estádio precisa de um nome.";
    return false;
  }
  Stadium copy = s;
  copy.custom = !baseStadiumFiles_.count(s.id);
  if (copy.custom && copy.source.empty()) copy.source = "Criado no editor do RSF27";
  if (!saveJsonFile(overrideDir("stadiums") / (s.id + ".json"), stadiumToJson(copy), err, true)) return false;
  if (!copy.custom) modifiedStadiums_.insert(s.id);
  stadiums_[s.id] = std::move(copy);
  return true;
}

bool Database::restoreStadium(const std::string& stadiumId, std::string* err) {
  auto base = baseStadiumFiles_.find(stadiumId);
  if (base == baseStadiumFiles_.end()) {
    if (err) *err = "Este estádio não possui dados originais.";
    return false;
  }
  Json j;
  Stadium s;
  if (!loadJsonFile(base->second, j, err) || !stadiumFromJson(j, s, err)) return false;
  std::error_code ec;
  fs::remove(overrideDir("stadiums") / (stadiumId + ".json"), ec);
  s.custom = false;
  modifiedStadiums_.erase(stadiumId);
  stadiums_[stadiumId] = std::move(s);
  return true;
}

bool Database::deleteCustomStadium(const std::string& stadiumId, std::string* err) {
  const Stadium* s = stadium(stadiumId);
  if (!s || !s->custom) {
    if (err) *err = "Somente estádios criados no editor podem ser excluídos.";
    return false;
  }
  if (auto users = clubsAtStadium(stadiumId); !users.empty()) {
    if (err)
      *err = users.size() == 1 ? "O estádio é a casa de " + users.front()->name + ": escolha outro estádio para o clube antes."
                               : "O estádio é a casa de " + std::to_string(users.size()) + " clubes: escolha outro estádio para eles antes.";
    return false;
  }
  std::error_code ec;
  fs::remove(overrideDir("stadiums") / (stadiumId + ".json"), ec);
  if (ec) {
    if (err) *err = "Não foi possível apagar o arquivo do estádio.";
    return false;
  }
  stadiums_.erase(stadiumId);
  return true;
}

std::string Database::makeClubId(const std::string& name) const {
  std::string base = "custom-" + (str::slugify(name).empty() ? std::string("clube") : str::slugify(name));
  std::string id = base;
  for (int n = 2; clubs_.count(id); ++n) id = base + "-" + std::to_string(n);
  return id;
}

std::string Database::makePlayerId(const std::string& name) const {
  std::string base = str::slugify(name);
  if (base.empty()) base = "jogador";
  for (;;) {
    std::string id = makeUniqueId(base);
    if (!playerIndex_.count(id)) return id;
  }
}

std::string Database::makeStadiumId(const std::string& name) const {
  std::string base = "custom-" + (str::slugify(name).empty() ? std::string("estadio") : str::slugify(name));
  std::string id = base;
  for (int n = 2; stadiums_.count(id); ++n) id = base + "-" + std::to_string(n);
  return id;
}

std::optional<std::string> Database::createClub(Club c, std::string* err) {
  if (str::trim(c.name).empty()) {
    if (err) *err = "O clube precisa de um nome.";
    return std::nullopt;
  }
  c.id = makeClubId(c.name);
  c.custom = true;
  c.leagueId.clear();
  if (c.source.empty()) c.source = "Criado no editor do RSF27";
  if (!saveClub(c, err)) return std::nullopt;
  if (!saveSquad(c.id, {}, err)) return std::nullopt;
  return c.id;
}

bool Database::deleteCustomClub(const std::string& clubId, std::string* err) {
  const Club* c = club(clubId);
  if (!c || !c->custom) {
    if (err) *err = "Somente clubes criados no editor podem ser excluídos.";
    return false;
  }
  std::error_code ec;
  fs::remove(overrideDir("clubs") / (clubId + ".json"), ec);
  fs::remove(overrideDir("players") / (clubId + ".json"), ec);
  std::string stadiumId = c->stadiumId;
  for (const auto& p : squad(clubId)) playerIndex_.erase(p.id);
  squads_.erase(clubId);
  clubs_.erase(clubId);
  // Remove the stadium only if it was custom and nobody else uses it.
  if (const Stadium* s = stadium(stadiumId); s && s->custom) {
    bool used = std::any_of(clubs_.begin(), clubs_.end(), [&](const auto& kv) { return kv.second.stadiumId == stadiumId; });
    if (!used) {
      fs::remove(overrideDir("stadiums") / (stadiumId + ".json"), ec);
      stadiums_.erase(stadiumId);
    }
  }
  return true;
}

bool Database::restoreClub(const std::string& clubId, std::string* err) {
  auto baseClub = baseClubFiles_.find(clubId);
  if (baseClub == baseClubFiles_.end()) {
    if (err) *err = "Este clube não possui dados originais.";
    return false;
  }
  Json j;
  Club c;
  if (!loadJsonFile(baseClub->second, j, err) || !clubFromJson(j, c, err)) return false;
  std::vector<Player> players;
  std::string season;
  if (auto bs = baseSquadFiles_.find(clubId); bs != baseSquadFiles_.end()) {
    std::string cid;
    if (!loadSquadFile(bs->second, &cid, players, &season, err)) return false;
  }
  std::error_code ec;
  fs::remove(overrideDir("clubs") / (clubId + ".json"), ec);
  fs::remove(overrideDir("players") / (clubId + ".json"), ec);
  modifiedClubs_.erase(clubId);
  modifiedSquads_.erase(clubId);
  clubs_[clubId] = std::move(c);
  for (const auto& p : squad(clubId)) playerIndex_.erase(p.id);
  squads_[clubId] = std::move(players);
  auto& sq = squads_[clubId];
  for (size_t i = 0; i < sq.size(); ++i) {
    sq[i].clubId = clubId;
    playerIndex_[sq[i].id] = {clubId, i};
  }
  return true;
}

}  // namespace rsf
