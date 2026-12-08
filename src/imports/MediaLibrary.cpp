#include "imports/MediaLibrary.hpp"

#include <algorithm>
#include <ctime>

#include "core/Log.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "storage/Migrations.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {
struct KindInfo {
  const char* key;
  const char* label;
  const char* folder;
  bool image;
};
const KindInfo kKinds[kMediaKindCount] = {
    {"crest", "Escudo", "crests", true},
    {"miniface", "Miniface", "minifaces", true},
    {"playerPhoto", "Foto de jogador", "photos", true},
    {"kitImage", "Imagem de uniforme", "kits", true},
    {"background", "Plano de fundo", "backgrounds", true},
    {"stadiumPhoto", "Foto de estádio", "stadiums", true},
    {"leagueLogo", "Logo de liga", "logos", true},
    {"music", "Música", "music", false},
    {"anthem", "Hino", "anthems", false},
    {"chant", "Canto da torcida", "chants", false},
    {"crowd", "Som de torcida", "crowd", false},
    {"effect", "Efeito sonoro", "effects", false},
};

std::string nowIso() {
  std::time_t t = std::time(nullptr);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", std::localtime(&t));
  return buf;
}

Json itemToJson(const MediaItem& m) {
  Json j{{"id", m.id},
         {"kind", mediaKindKey(m.kind)},
         {"file", m.file},
         {"originalName", m.originalName},
         {"label", m.label},
         {"format", m.format},
         {"sizeBytes", m.sizeBytes},
         {"importedAt", m.importedAt}};
  if (isImageKind(m.kind)) {
    j["width"] = m.width;
    j["height"] = m.height;
  } else {
    j["durationSeconds"] = m.durationSeconds;
  }
  return j;
}

bool itemFromJson(const Json& j, MediaItem& m) {
  m = MediaItem{};
  m.id = jstr(j, "id");
  m.file = jstr(j, "file");
  auto kind = mediaKindFromKey(jstr(j, "kind"));
  if (m.id.empty() || m.file.empty() || !kind) return false;
  m.kind = *kind;
  m.originalName = jstr(j, "originalName");
  m.label = jstr(j, "label", m.originalName);
  m.format = jstr(j, "format");
  m.width = jint(j, "width", 0);
  m.height = jint(j, "height", 0);
  m.durationSeconds = jnum(j, "durationSeconds", 0.0);
  m.sizeBytes = static_cast<long long>(jnum(j, "sizeBytes", 0.0));
  m.importedAt = jstr(j, "importedAt");
  return true;
}
}  // namespace

bool isImageKind(MediaKind k) { return kKinds[static_cast<int>(k)].image; }
const char* mediaKindKey(MediaKind k) { return kKinds[static_cast<int>(k)].key; }
const char* mediaKindLabel(MediaKind k) { return kKinds[static_cast<int>(k)].label; }
const char* mediaKindFolder(MediaKind k) { return kKinds[static_cast<int>(k)].folder; }

std::optional<MediaKind> mediaKindFromKey(std::string_view key) {
  for (int i = 0; i < kMediaKindCount; ++i)
    if (key == kKinds[i].key) return static_cast<MediaKind>(i);
  return std::nullopt;
}

bool isSupportedImageExtension(std::string_view ext) { return ext == ".png" || ext == ".jpg" || ext == ".jpeg"; }
bool isSupportedAudioExtension(std::string_view ext) {
  return ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac";
}
std::string supportedImageFormatsLabel() { return "PNG, JPG"; }
std::string supportedAudioFormatsLabel() { return "WAV, OGG, MP3, FLAC"; }

bool MediaLibrary::load(const AppPaths& paths, std::string* warning) {
  paths_ = paths;
  items_.clear();
  slots_ = Json::object();
  fs::path file = paths.media() / "library.json";
  std::error_code ec;
  if (!fs::exists(file, ec)) return true;
  Json j;
  std::string err;
  if (!loadJsonFile(file, j, &err)) {
    backupBrokenFile(file);
    if (warning) *warning = "Biblioteca de mídia ilegível; uma cópia foi preservada. " + err;
    return false;
  }
  MigrationResult mr = migrateMediaLibrary(j);
  if (mr == MigrationResult::Migrated) backupBeforeMigration(file, 0);
  if (const Json* arr = jarr(j, "items")) {
    for (const auto& ij : *arr) {
      MediaItem m;
      if (!itemFromJson(ij, m)) continue;
      if (!fs::exists(paths.resolveSavesRelative(m.file), ec)) {
        log::warn("Mídia ausente removida do catálogo: %s", m.file.c_str());
        continue;
      }
      items_.push_back(std::move(m));
    }
  }
  if (const Json* s = jobj(j, "slots")) slots_ = *s;
  if (mr == MigrationResult::Migrated) save(nullptr);
  return true;
}

bool MediaLibrary::save(std::string* err) const {
  Json arr = Json::array();
  for (const auto& m : items_) arr.push_back(itemToJson(m));
  Json j{{"schemaVersion", kMediaSchemaVersion}, {"items", arr}, {"slots", slots_}};
  return saveJsonFile(paths_.media() / "library.json", j, err, true);
}

std::optional<MediaItem> MediaLibrary::prepareImport(const AppPaths& paths, const fs::path& source, MediaKind kind,
                                                     const MediaProbe& probe, const std::string& id, std::string* err) {
  std::string ext = str::lowerAscii(pathToUtf8(source.extension()));
  bool ok = isImageKind(kind) ? isSupportedImageExtension(ext) : isSupportedAudioExtension(ext);
  if (!ok) {
    if (err) *err = "Formato não suportado. Use " + (isImageKind(kind) ? supportedImageFormatsLabel() : supportedAudioFormatsLabel()) + ".";
    return std::nullopt;
  }
  if (ext == ".jpeg") ext = ".jpg";
  MediaItem m;
  m.id = id;
  m.kind = kind;
  m.format = ext.substr(1);
  m.originalName = pathToUtf8(source.filename());
  m.label = pathToUtf8(source.stem());
  m.width = probe.width;
  m.height = probe.height;
  m.durationSeconds = probe.durationSeconds;
  fs::path rel = fs::path("media") / mediaKindFolder(kind) / (m.id + ext);
  fs::path dest = paths.saves / rel;
  std::error_code ec;
  fs::create_directories(dest.parent_path(), ec);
  std::vector<unsigned char> bytes;
  std::string ioErr;
  if (!readFileBytes(source, bytes, &ioErr) || !writeFileBytes(dest, bytes.data(), bytes.size(), &ioErr)) {
    if (err) *err = "Não foi possível copiar o arquivo: " + ioErr;
    fs::remove(dest, ec);
    return std::nullopt;
  }
  m.sizeBytes = static_cast<long long>(bytes.size());
  m.file = rel.generic_string();
  return m;
}

bool MediaLibrary::commitImport(MediaItem m, std::string* err) {
  m.importedAt = nowIso();
  items_.push_back(m);
  if (!save(err)) {
    items_.pop_back();
    discardPrepared(paths_, m);
    return false;
  }
  log::info("Mídia importada: %s -> %s", m.originalName.c_str(), m.file.c_str());
  return true;
}

void MediaLibrary::discardPrepared(const AppPaths& paths, const MediaItem& item) {
  if (item.file.empty()) return;
  std::error_code ec;
  fs::remove(paths.resolveSavesRelative(item.file), ec);
}

std::optional<MediaItem> MediaLibrary::addFile(const fs::path& source, MediaKind kind, const MediaProbe& probe,
                                               std::string* err) {
  auto m = prepareImport(paths_, source, kind, probe, makeUniqueId(mediaKindKey(kind)), err);
  if (!m) return std::nullopt;
  if (!commitImport(*m, err)) return std::nullopt;
  return items_.back();
}

bool MediaLibrary::remove(const std::string& id, std::string* err) {
  auto it = std::find_if(items_.begin(), items_.end(), [&](const MediaItem& m) { return m.id == id; });
  if (it == items_.end()) {
    if (err) *err = "Item não encontrado.";
    return false;
  }
  std::string file = it->file;
  std::error_code ec;
  fs::remove(paths_.resolveSavesRelative(file), ec);
  items_.erase(it);
  for (auto s = slots_.begin(); s != slots_.end();) {
    if (s->is_string() && s->get<std::string>() == file) s = slots_.erase(s);
    else ++s;
  }
  return save(err);
}

bool MediaLibrary::rename(const std::string& id, const std::string& label, std::string* err) {
  for (auto& m : items_) {
    if (m.id == id) {
      m.label = str::trim(label).empty() ? m.originalName : str::trim(label);
      return save(err);
    }
  }
  if (err) *err = "Item não encontrado.";
  return false;
}

const MediaItem* MediaLibrary::find(const std::string& id) const {
  for (const auto& m : items_)
    if (m.id == id) return &m;
  return nullptr;
}

const MediaItem* MediaLibrary::findByFile(const std::string& f) const {
  for (const auto& m : items_)
    if (m.file == f) return &m;
  return nullptr;
}

std::vector<const MediaItem*> MediaLibrary::items(std::optional<MediaKind> kind) const {
  std::vector<const MediaItem*> out;
  for (const auto& m : items_)
    if (!kind || m.kind == *kind) out.push_back(&m);
  std::sort(out.begin(), out.end(), [](const MediaItem* a, const MediaItem* b) { return a->importedAt > b->importedAt; });
  return out;
}

std::string MediaLibrary::slot(const std::string& name) const { return jstr(slots_, name.c_str()); }

bool MediaLibrary::assignSlot(const std::string& name, const std::string& file, std::string* err) {
  slots_[name] = file;
  return save(err);
}

bool MediaLibrary::clearSlot(const std::string& name, std::string* err) {
  slots_.erase(name);
  return save(err);
}

fs::path MediaLibrary::absolutePath(const MediaItem& item) const { return paths_.resolveSavesRelative(item.file); }

}  // namespace rsf
