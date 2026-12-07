#include "career/CareerStore.hpp"

#include <algorithm>
#include <ctime>

#include "core/Log.hpp"
#include "core/Version.hpp"
#include "storage/Migrations.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {
std::string nowIso() {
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
}  // namespace

fs::path CareerStore::fileFor(const std::string& id) const { return paths_.careers() / (id + ".json"); }

std::vector<CareerSummary> CareerStore::list() const {
  std::vector<CareerSummary> out;
  std::error_code ec;
  if (!fs::is_directory(paths_.careers(), ec)) return out;
  for (const auto& e : fs::directory_iterator(paths_.careers(), ec)) {
    if (!e.is_regular_file() || e.path().extension() != ".json") continue;
    Json j;
    std::string err;
    CareerSummary s;
    s.id = pathToUtf8(e.path().stem());
    if (!loadJsonFile(e.path(), j, &err)) {
      s.compatible = false;
      s.name = s.id;
      s.problem = "Arquivo danificado";
      out.push_back(s);
      continue;
    }
    // The file name is the id used by load(); the stored id is informative only.
    s.name = jstr(j, "name", s.id);
    if (const Json* m = jobj(j, "manager")) s.managerName = jstr(*m, "name");
    s.clubId = jstr(j, "clubId");
    s.season = jstr(j, "season");
    s.currentDate = Date::parse(jstr(j, "currentDate")).value_or(Date{});
    s.updatedAt = jstr(j, "updatedAt");
    if (jint(j, "saveVersion", 0) > kCareerSaveVersion) {
      s.compatible = false;
      s.problem = "Criada por uma versão mais nova do jogo (" + jstr(j, "gameVersion", "?") + ")";
    }
    out.push_back(s);
  }
  std::sort(out.begin(), out.end(), [](const CareerSummary& a, const CareerSummary& b) { return a.updatedAt > b.updatedAt; });
  return out;
}

std::optional<CareerSummary> CareerStore::latest() const {
  for (const auto& s : list())
    if (s.compatible) return s;
  return std::nullopt;
}

bool CareerStore::load(const std::string& id, CareerSave& out, std::string* err) const {
  if (!safeId(id)) {
    if (err) *err = "Identificador de carreira inválido.";
    return false;
  }
  fs::path file = fileFor(id);
  Json j;
  if (!loadJsonFile(file, j, err)) return false;
  int fromVersion = jint(j, "saveVersion", 0);
  switch (migrateCareer(j)) {
    case MigrationResult::TooNew:
      if (err) *err = "Esta carreira foi salva por uma versão mais nova do jogo e não pode ser aberta aqui.";
      return false;
    case MigrationResult::Invalid:
      if (err) *err = "Arquivo de carreira inválido.";
      return false;
    case MigrationResult::Migrated:
      backupBeforeMigration(file, fromVersion);
      log::info("Carreira %s migrada da versão %d para %d", id.c_str(), fromVersion, kCareerSaveVersion);
      break;
    case MigrationResult::UpToDate: break;
  }
  return careerFromJson(j, out, err);
}

bool CareerStore::save(CareerSave& c, std::string* err) const {
  if (!safeId(c.id)) {
    if (err) *err = "Identificador de carreira inválido.";
    return false;
  }
  c.updatedAt = nowIso();
  c.gameVersion = kGameVersion;
  c.saveVersion = kCareerSaveVersion;
  return saveJsonFile(fileFor(c.id), careerToJson(c), err, true);
}

bool CareerStore::remove(const std::string& id, std::string* err) const {
  if (!safeId(id)) {
    if (err) *err = "Identificador de carreira inválido.";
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

}  // namespace rsf
