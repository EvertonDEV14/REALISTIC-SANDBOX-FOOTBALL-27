#include "imports/ImportJob.hpp"

#include "core/Log.hpp"
#include "core/Random.hpp"
#include "imports/MediaValidator.hpp"
#include "imports/ModelValidator.hpp"  // probeModelGpu

namespace rsf {

namespace fs = std::filesystem;

ImportJob::~ImportJob() {
  join();
  // a job abandoned before it was registered leaves nothing behind
  std::lock_guard<std::mutex> lock(mutex_);
  if (prepared_) MediaLibrary::discardPrepared(paths_, *prepared_);
}

void ImportJob::join() {
  if (worker_.joinable()) worker_.join();
}

bool ImportJob::start(const AppPaths& paths, const fs::path& source, MediaKind kind) {
  if (active_) return false;
  join();
  paths_ = paths;
  kind_ = kind;
  sourceName_ = pathToUtf8(source.filename());
  {
    std::lock_guard<std::mutex> lock(mutex_);
    prepared_.reset();
    probe_ = MediaProbe{};
    error_.clear();
  }
  done_ = false;
  active_ = true;
  std::string id = makeUniqueId(mediaKindKey(kind));  // not thread-safe: made here
  worker_ = std::thread([this, source, kind, id, paths] {
    MediaValidation v = validateMediaFile(source, kind);
    std::optional<MediaItem> item;
    std::string err = v.error;
    if (v.ok) item = MediaLibrary::prepareImport(paths, source, kind, v.probe, id, &err);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      prepared_ = std::move(item);
      probe_ = v.probe;
      error_ = err.empty() && !prepared_ ? "Não foi possível importar o arquivo." : err;
    }
    done_ = true;
  });
  return true;
}

bool ImportJob::poll(MediaLibrary& lib, std::optional<MediaItem>& item, std::string& error) {
  if (!active_ || !done_) return false;
  join();
  active_ = false;
  std::optional<MediaItem> prepared;
  MediaProbe probe;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    prepared.swap(prepared_);
    probe = probe_;
    error = error_;
  }
  item.reset();
  if (!prepared) return true;
  error.clear();
  if (isModelKind(prepared->kind)) {
    std::string err;
    if (!probeModelGpu(paths_.resolveSavesRelative(prepared->file), prepared->kind, probe, &err)) {
      MediaLibrary::discardPrepared(paths_, *prepared);
      error = err;
      return true;
    }
    prepared->meshes = probe.meshes;
    prepared->vertices = probe.vertices;
    prepared->sizeX = probe.sizeX;
    prepared->sizeY = probe.sizeY;
    prepared->sizeZ = probe.sizeZ;
  }
  std::string err;
  if (!lib.commitImport(*prepared, &err)) {
    error = err.empty() ? "Não foi possível registrar o arquivo na biblioteca." : err;
    return true;
  }
  item = lib.find(prepared->id) ? std::optional<MediaItem>(*lib.find(prepared->id)) : prepared;
  return true;
}

}  // namespace rsf
