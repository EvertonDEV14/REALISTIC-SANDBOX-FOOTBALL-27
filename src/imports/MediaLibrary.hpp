#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Json.hpp"
#include "core/Paths.hpp"

namespace rsf {

enum class MediaKind : uint8_t {
  // Images
  Crest, Miniface, PlayerPhoto, KitImage, Background, StadiumPhoto, LeagueLogo,
  // Audio
  Music, Anthem, Chant, Crowd, Effect,
  // Added in Etapa 2 (appended, so saved keys and values stay valid)
  Texture,                             // image wrapped around 3D kits and balls
  StadiumModel, BallModel, BootModel,  // 3D models (GLB, GLTF, OBJ)
  // Added in Etapa 3 (appended)
  AdBoard,      // advertising on the LED boards around the pitch
  BannerImage,  // picture printed on a supporters' banner
};
inline constexpr int kMediaKindCount = 18;

enum class MediaGroup : uint8_t { Image, Audio, Model };
MediaGroup mediaGroup(MediaKind k);
bool isImageKind(MediaKind k);
bool isModelKind(MediaKind k);
const char* mediaKindKey(MediaKind k);
std::optional<MediaKind> mediaKindFromKey(std::string_view key);
const char* mediaKindLabel(MediaKind k);   // "Escudo", "Hino"...
const char* mediaKindFolder(MediaKind k);  // "crests", "anthems"...

// Accepted extensions (lowercase, with dot).
bool isSupportedImageExtension(std::string_view ext);
bool isSupportedAudioExtension(std::string_view ext);
bool isSupportedModelExtension(std::string_view ext);
bool isSupportedExtension(MediaKind kind, std::string_view ext);
std::string supportedImageFormatsLabel();  // "PNG, JPG, BMP, TGA, GIF, QOI, PSD"
std::string supportedAudioFormatsLabel();  // "WAV, OGG, MP3, FLAC"
std::string supportedModelFormatsLabel();  // "GLB, GLTF, OBJ"
std::string supportedFormatsLabel(MediaKind kind);

struct MediaItem {
  std::string id;
  MediaKind kind = MediaKind::Crest;
  std::string file;          // relative to saves/ ("media/crests/<id>.png")
  std::string originalName;  // file name only (never the full source path)
  std::string label;         // display name (editable)
  std::string format;        // "png", "jpg", "wav", "ogg", "mp3", "flac" (other image formats are stored as png)
  int width = 0, height = 0;  // images
  double durationSeconds = 0; // audio
  int meshes = 0;             // 3D models
  long long vertices = 0;
  float sizeX = 0, sizeY = 0, sizeZ = 0;  // bounding box of the model (file units)
  long long sizeBytes = 0;
  std::string importedAt;    // ISO 8601 (local time)
};

// Technical information gathered while validating a file.
struct MediaProbe {
  int width = 0, height = 0;
  double durationSeconds = 0;
  int meshes = 0;
  long long vertices = 0;
  float sizeX = 0, sizeY = 0, sizeZ = 0;
  // 3D models: files the model refers to (materials, textures, buffers),
  // relative to the model's folder. They are copied next to it.
  std::vector<std::string> extraFiles;
};

// Global audio/image slots that are not tied to a club or player.
namespace slots {
inline constexpr const char* kMenuMusic = "menu.music";
inline constexpr const char* kMenuBackground = "menu.background";
inline constexpr const char* kCrowdAmbience = "crowd.ambience";
inline constexpr const char* kSfxNavigate = "sfx.navigate";
inline constexpr const char* kSfxConfirm = "sfx.confirm";
inline constexpr const char* kSfxBack = "sfx.back";
inline constexpr const char* kSfxError = "sfx.error";
inline constexpr const char* kSfxWhistle = "sfx.whistle";
inline constexpr const char* kSfxGoal = "sfx.goal";
}  // namespace slots

// Catalogue of every file the player imported (saves/media/library.json).
// Files are copied into saves/media/<folder>/ so the game never depends on
// the original location.
class MediaLibrary {
 public:
  bool load(const AppPaths& paths, std::string* warning);
  bool save(std::string* err) const;

  // Copies a validated file into the library. `probe` comes from MediaValidator.
  std::optional<MediaItem> addFile(const std::filesystem::path& source, MediaKind kind, const MediaProbe& probe,
                                   std::string* err);

  // Two-step import for background import jobs:
  // 1) prepareImport touches no library state and may run on any thread: it
  //    checks the extension and copies the file to saves/media/<folder>/<id>.<ext>.
  // 2) commitImport (main thread) registers the item and saves the catalogue.
  // discardPrepared deletes a prepared copy that was never committed.
  static std::optional<MediaItem> prepareImport(const AppPaths& paths, const std::filesystem::path& source, MediaKind kind,
                                                const MediaProbe& probe, const std::string& id, std::string* err);
  bool commitImport(MediaItem item, std::string* err);
  static void discardPrepared(const AppPaths& paths, const MediaItem& item);
  // Deletes the file and its entry, and clears global slots using it.
  bool remove(const std::string& id, std::string* err);
  bool rename(const std::string& id, const std::string& label, std::string* err);

  const MediaItem* find(const std::string& id) const;
  const MediaItem* findByFile(const std::string& relativeFile) const;
  std::vector<const MediaItem*> items(std::optional<MediaKind> kind = std::nullopt) const;
  size_t size() const { return items_.size(); }

  // Global slots store the media file path (relative to saves/).
  std::string slot(const std::string& name) const;
  bool assignSlot(const std::string& name, const std::string& relativeFile, std::string* err);
  bool clearSlot(const std::string& name, std::string* err);

  std::filesystem::path absolutePath(const MediaItem& item) const;
  const AppPaths& paths() const { return paths_; }

 private:
  AppPaths paths_;
  std::vector<MediaItem> items_;
  Json slots_ = Json::object();
  bool readOnly_ = false;  // written by a newer game version
};

}  // namespace rsf
