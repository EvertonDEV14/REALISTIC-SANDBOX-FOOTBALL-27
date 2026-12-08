#pragma once
#include <atomic>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "imports/MediaLibrary.hpp"

namespace rsf {

// One file being imported into the media library without freezing the game:
// validation and the copy into saves/media/ run on a worker thread; 3D
// models are then loaded once on the main thread (raylib needs the graphics
// context) from where they were copied, which also proves their materials
// and buffers came along. Only then the item is registered.
class ImportJob {
 public:
  ImportJob() = default;
  ImportJob(const ImportJob&) = delete;
  ImportJob& operator=(const ImportJob&) = delete;
  ~ImportJob();

  // Main thread. False when a job is already running.
  bool start(const AppPaths& paths, const std::filesystem::path& source, MediaKind kind);
  bool running() const { return active_; }
  MediaKind kind() const { return kind_; }
  const std::string& sourceName() const { return sourceName_; }

  // Main thread, once per frame. Returns true once when the job ends: then
  // `item` holds the registered entry, or `error` says why it failed.
  bool poll(MediaLibrary& lib, std::optional<MediaItem>& item, std::string& error);

 private:
  void join();

  std::thread worker_;
  std::atomic<bool> done_{false};
  std::mutex mutex_;
  bool active_ = false;
  AppPaths paths_;
  MediaKind kind_ = MediaKind::Crest;
  std::string sourceName_;
  std::optional<MediaItem> prepared_;  // guarded by mutex_
  MediaProbe probe_;                   // guarded by mutex_
  std::string error_;                  // guarded by mutex_
};

}  // namespace rsf
