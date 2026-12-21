#include "imports/MediaLibrary.hpp"

#include <algorithm>
#include <ctime>

#include "core/Log.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "imports/MediaValidator.hpp"
#include "raylib.h"
#include "storage/Migrations.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {
struct KindInfo {
  const char* key;
  const char* label;
  const char* folder;
  MediaGroup group;
};
const KindInfo kKinds[kMediaKindCount] = {
    {"crest", "Escudo", "crests", MediaGroup::Image},
    {"miniface", "Miniface", "minifaces", MediaGroup::Image},
    {"playerPhoto", "Foto de jogador", "photos", MediaGroup::Image},
    {"kitImage", "Imagem de uniforme", "kits", MediaGroup::Image},
    {"background", "Plano de fundo", "backgrounds", MediaGroup::Image},
    {"stadiumPhoto", "Foto de estádio", "stadiums", MediaGroup::Image},
    {"leagueLogo", "Logo de liga", "logos", MediaGroup::Image},
    {"music", "Música", "music", MediaGroup::Audio},
    {"anthem", "Hino", "anthems", MediaGroup::Audio},
    {"chant", "Canto da torcida", "chants", MediaGroup::Audio},
    {"crowd", "Som de torcida", "crowd", MediaGroup::Audio},
    {"effect", "Efeito sonoro", "effects", MediaGroup::Audio},
    {"texture", "Textura 3D", "textures", MediaGroup::Image},
    {"stadiumModel", "Modelo de estádio", "models/stadiums", MediaGroup::Model},
    {"ballModel", "Modelo de bola", "models/balls", MediaGroup::Model},
    {"bootModel", "Modelo de chuteira", "models/boots", MediaGroup::Model},
    {"adBoard", "Placa de publicidade", "ads", MediaGroup::Image},
    {"bannerImage", "Imagem de faixa", "banners", MediaGroup::Image},
};

constexpr long long kMaxModelExtraBytes = 200ll * 1024 * 1024;

// A file referenced by a model must stay inside the model's folder.
bool safeRelative(const std::string& rel) {
  if (rel.empty() || rel.size() > 240) return false;
  fs::path p = pathFromUtf8(rel);
  if (p.is_absolute() || p.has_root_name() || p.has_root_directory()) return false;
  for (const auto& part : p)
    if (part == ".." || part == ".") return false;
  return rel.find(':') == std::string::npos;
}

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
  switch (mediaGroup(m.kind)) {
    case MediaGroup::Image:
      j["width"] = m.width;
      j["height"] = m.height;
      break;
    case MediaGroup::Audio: j["durationSeconds"] = m.durationSeconds; break;
    case MediaGroup::Model:
      j["meshes"] = m.meshes;
      j["vertices"] = m.vertices;
      j["size"] = Json::array({m.sizeX, m.sizeY, m.sizeZ});
      break;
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
  m.meshes = jint(j, "meshes", 0);
  m.vertices = static_cast<long long>(jnum(j, "vertices", 0.0));
  if (const Json* sz = jarr(j, "size");
      sz && sz->size() == 3 && (*sz)[0].is_number() && (*sz)[1].is_number() && (*sz)[2].is_number()) {
    m.sizeX = (*sz)[0].get<float>();
    m.sizeY = (*sz)[1].get<float>();
    m.sizeZ = (*sz)[2].get<float>();
  }
  m.sizeBytes = static_cast<long long>(jnum(j, "sizeBytes", 0.0));
  m.importedAt = jstr(j, "importedAt");
  return true;
}
}  // namespace

MediaGroup mediaGroup(MediaKind k) { return kKinds[static_cast<int>(k)].group; }
bool isImageKind(MediaKind k) { return mediaGroup(k) == MediaGroup::Image; }
bool isModelKind(MediaKind k) { return mediaGroup(k) == MediaGroup::Model; }
const char* mediaKindKey(MediaKind k) { return kKinds[static_cast<int>(k)].key; }
const char* mediaKindLabel(MediaKind k) { return kKinds[static_cast<int>(k)].label; }
const char* mediaKindFolder(MediaKind k) { return kKinds[static_cast<int>(k)].folder; }

std::optional<MediaKind> mediaKindFromKey(std::string_view key) {
  for (int i = 0; i < kMediaKindCount; ++i)
    if (key == kKinds[i].key) return static_cast<MediaKind>(i);
  return std::nullopt;
}

bool isSupportedImageExtension(std::string_view ext) {
  return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".gif" || ext == ".qoi" ||
         ext == ".psd";
}
bool isSupportedAudioExtension(std::string_view ext) {
  return ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac";
}
bool isSupportedModelExtension(std::string_view ext) { return ext == ".glb" || ext == ".gltf" || ext == ".obj"; }
bool isSupportedExtension(MediaKind kind, std::string_view ext) {
  switch (mediaGroup(kind)) {
    case MediaGroup::Image: return isSupportedImageExtension(ext);
    case MediaGroup::Audio: return isSupportedAudioExtension(ext);
    case MediaGroup::Model: return isSupportedModelExtension(ext);
  }
  return false;
}
std::string supportedImageFormatsLabel() { return "PNG, JPG, BMP, TGA, GIF, QOI, PSD"; }
std::string supportedAudioFormatsLabel() { return "WAV, OGG, MP3, FLAC"; }
std::string supportedModelFormatsLabel() { return "GLB, GLTF, OBJ"; }
std::string supportedFormatsLabel(MediaKind kind) {
  switch (mediaGroup(kind)) {
    case MediaGroup::Image: return supportedImageFormatsLabel();
    case MediaGroup::Audio: return supportedAudioFormatsLabel();
    case MediaGroup::Model: return supportedModelFormatsLabel();
  }
  return "";
}

bool MediaLibrary::load(const AppPaths& paths, std::string* warning) {
  paths_ = paths;
  items_.clear();
  slots_ = Json::object();
  readOnly_ = false;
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
  int fromVersion = jint(j, "schemaVersion", 0);
  MigrationResult mr = migrateMediaLibrary(j);
  if (mr == MigrationResult::Migrated) backupBeforeMigration(file, fromVersion);
  readOnly_ = mr == MigrationResult::TooNew;
  if (readOnly_ && warning)
    *warning = "A biblioteca de mídia foi gravada por uma versão mais nova do jogo; ela será lida, mas não alterada.";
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
  if (readOnly_) {
    if (err) *err = "A biblioteca foi gravada por uma versão mais nova do jogo e não pode ser alterada por esta.";
    return false;
  }
  Json arr = Json::array();
  for (const auto& m : items_) arr.push_back(itemToJson(m));
  Json j{{"schemaVersion", kMediaSchemaVersion}, {"items", arr}, {"slots", slots_}};
  return saveJsonFile(paths_.media() / "library.json", j, err, true);
}

std::optional<MediaItem> MediaLibrary::prepareImport(const AppPaths& paths, const fs::path& source, MediaKind kind,
                                                     const MediaProbe& probe, const std::string& id, std::string* err) {
  std::string ext = str::lowerAscii(pathToUtf8(source.extension()));
  if (!isSupportedExtension(kind, ext)) {
    if (err) *err = "Formato não suportado. Use " + supportedFormatsLabel(kind) + ".";
    return std::nullopt;
  }
  if (ext == ".jpeg") ext = ".jpg";
  std::vector<unsigned char> bytes;
  std::string ioErr;
  if (!readFileBytes(source, bytes, &ioErr)) {
    if (err) *err = "Não foi possível copiar o arquivo: " + ioErr;
    return std::nullopt;
  }
  // Images are kept as PNG or JPG, the formats every part of the game reads:
  // BMP, TGA, GIF (first frame), QOI and PSD are converted to PNG here.
  if (isImageKind(kind)) {
    std::string convErr;
    if (!normalizeImageBytes(bytes, ext, &convErr)) {
      if (err) *err = convErr;
      return std::nullopt;
    }
  }
  MediaItem m;
  m.id = id;
  m.kind = kind;
  m.format = ext.substr(1);
  m.originalName = pathToUtf8(source.filename());
  m.label = pathToUtf8(source.stem());
  m.width = probe.width;
  m.height = probe.height;
  m.durationSeconds = probe.durationSeconds;
  m.meshes = probe.meshes;
  m.vertices = probe.vertices;
  m.sizeX = probe.sizeX;
  m.sizeY = probe.sizeY;
  m.sizeZ = probe.sizeZ;
  // 3D models get their own folder: materials, textures and buffers they
  // refer to are copied next to them with the same relative names.
  bool model = isModelKind(kind);
  fs::path rel = model ? fs::path("media") / pathFromUtf8(mediaKindFolder(kind)) / m.id / ("model" + ext)
                       : fs::path("media") / pathFromUtf8(mediaKindFolder(kind)) / (m.id + ext);
  fs::path dest = paths.saves / rel;
  std::error_code ec;
  fs::create_directories(dest.parent_path(), ec);
  auto fail = [&](const std::string& why) {
    if (err) *err = why;
    if (model) fs::remove_all(dest.parent_path(), ec);
    else fs::remove(dest, ec);
    return std::nullopt;
  };
  if (!writeFileBytes(dest, bytes.data(), bytes.size(), &ioErr)) return fail("Não foi possível copiar o arquivo: " + ioErr);
  m.sizeBytes = static_cast<long long>(bytes.size());
  if (model) {
    long long extra = 0;
    for (const std::string& f : probe.extraFiles) {
      if (!safeRelative(f)) return fail("O modelo aponta para um arquivo fora da pasta dele (" + f + ").");
      fs::path from = source.parent_path() / pathFromUtf8(f), to = dest.parent_path() / pathFromUtf8(f);
      if (!fs::is_regular_file(from, ec)) continue;  // missing optional files were reported by the validator
      std::vector<unsigned char> eb;
      if (!readFileBytes(from, eb, &ioErr)) return fail("Não foi possível ler " + f + ": " + ioErr);
      extra += static_cast<long long>(eb.size());
      if (extra > kMaxModelExtraBytes) return fail("Os arquivos do modelo passam de 200 MB.");
      fs::create_directories(to.parent_path(), ec);
      if (!writeFileBytes(to, eb.data(), eb.size(), &ioErr)) return fail("Não foi possível copiar " + f + ": " + ioErr);
    }
    m.sizeBytes += extra;
  }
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
  fs::path f = paths.resolveSavesRelative(item.file);
  // a model lives alone in media/models/<kind>/<id>/
  if (isModelKind(item.kind) && pathToUtf8(f.parent_path().filename()) == item.id) fs::remove_all(f.parent_path(), ec);
  else fs::remove(f, ec);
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
  discardPrepared(paths_, *it);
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
