#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace rsf {

// A program started by the game (an external tool the player configured),
// watched without blocking the frame. No shell is involved: arguments reach
// the program exactly as given. Not available in the web build.
class Subprocess {
 public:
  Subprocess() = default;
  Subprocess(const Subprocess&) = delete;
  Subprocess& operator=(const Subprocess&) = delete;
  ~Subprocess();  // stops a program still running

  static bool supported();
  bool start(const std::filesystem::path& program, const std::vector<std::string>& args, std::string* err);
  // True while the program runs (polls, never waits).
  bool running();
  bool started() const { return started_; }
  int exitCode() const { return exit_; }  // after running() returned false
  void kill();

 private:
  bool started_ = false;
  bool finished_ = false;
  int exit_ = -1;
#if defined(_WIN32)
  void* process_ = nullptr;
#else
  long pid_ = -1;
#endif
};

}  // namespace rsf
