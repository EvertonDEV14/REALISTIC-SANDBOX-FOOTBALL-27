#pragma once
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace rsf {

// Native "open file" dialog that runs without blocking the game loop
// (Windows: common dialog on a worker thread; Linux: zenity or kdialog).
// When no native dialog exists (e.g. future WebAssembly build), callers fall
// back to drag-and-drop or typing a path.
class FileDialog {
 public:
  struct Filter {
    std::string label;                    // "Imagens (PNG, JPG)"
    std::vector<std::string> extensions;  // {"png", "jpg", "jpeg"}
  };

  ~FileDialog();
  static bool supported();
  // Starts the dialog. `owner` is the native window handle (HWND on Windows).
  bool open(const std::string& title, const Filter& filter, void* owner);
  bool busy() const { return running_; }
  // Returns true once when the dialog has closed. `result` is empty when the
  // user cancelled.
  bool poll(std::optional<std::filesystem::path>& result, std::string* error);

 private:
  void join();
  std::thread worker_;
  std::atomic<bool> running_{false};
  std::atomic<bool> finished_{false};
  std::mutex mutex_;
  std::optional<std::filesystem::path> result_;
  std::string error_;
};

}  // namespace rsf
