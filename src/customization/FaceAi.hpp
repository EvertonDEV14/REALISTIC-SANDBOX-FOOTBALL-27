#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "core/Paths.hpp"
#include "core/Process.hpp"

namespace rsf {

class MediaLibrary;

// ---------------------------------------------------------------------------
// Faces made with the help of an AI, independent of any provider.
//
// The game ships no AI model and contacts no online service by itself. Faces
// are generated only through a provider the player configures in
// saves/face_ai.json (docs/FACE_AI.md); without one the editor says so and
// the AI face mode cannot generate anything. A generated picture is then an
// ordinary face image (framing, opacity...), like an imported photo.
// ---------------------------------------------------------------------------

struct FaceAiRequest {
  std::string prompt;               // what the face should look like
  std::filesystem::path reference;  // optional photo to start from (absolute)
  int size = 512;                   // square picture, pixels
};

class FaceAiProvider {
 public:
  virtual ~FaceAiProvider() = default;
  virtual std::string id() const = 0;
  virtual std::string name() const = 0;
  // Ready to generate? `why` says what is missing when not.
  virtual bool available(std::string* why) const = 0;
  // Starts a generation that writes the picture (PNG) to `output`.
  virtual bool start(const FaceAiRequest& request, const std::filesystem::path& workDir, const std::filesystem::path& output,
                     std::string* err) = 0;
  // False while it runs; true when it is over (`err` empty on success).
  virtual bool poll(std::string* err) = 0;
  virtual void cancel() = 0;
};

// Program chosen by the player. The request goes to <work>/request.json
// (schemaVersion, prompt, reference, size, output); the program receives
// that file's path as its only argument, writes the PNG named in "output"
// and exits with code 0. No shell is involved.
class CommandFaceAi : public FaceAiProvider {
 public:
  CommandFaceAi(std::string name, std::filesystem::path program, int timeoutSeconds);
  std::string id() const override { return "command"; }
  std::string name() const override { return name_; }
  bool available(std::string* why) const override;
  bool start(const FaceAiRequest& request, const std::filesystem::path& workDir, const std::filesystem::path& output,
             std::string* err) override;
  bool poll(std::string* err) override;
  void cancel() override;

 private:
  std::string name_;
  std::filesystem::path program_;
  int timeout_;
  std::unique_ptr<Subprocess> proc_;
  std::filesystem::path output_;
  double startedAt_ = 0.0;
};

struct FaceAiConfig {
  std::string provider;  // "command" (the only kind for now)
  std::string name;      // shown in the editor
  std::string command;   // program, absolute path
  int timeoutSeconds = 180;
};

inline constexpr const char* kFaceAiConfigFile = "face_ai.json";

// Reads saves/face_ai.json: nullopt when there is no such file; `err`
// explains a file that exists but cannot be used.
std::optional<FaceAiConfig> loadFaceAiConfig(const AppPaths& paths, std::string* err);
std::unique_ptr<FaceAiProvider> makeFaceAiProvider(const FaceAiConfig& cfg, std::string* err);

enum class FaceAiStatus : uint8_t { NotConfigured, Invalid, Unavailable, Ready, Running, Finished, Failed };

// The editor's side: configuration, one generation at a time and its result.
class FaceAiService {
 public:
  void load(const AppPaths& paths);  // (re)reads the configuration
  FaceAiStatus status() const { return status_; }
  std::string statusText() const;  // one honest line for the editor
  std::string providerName() const { return provider_ ? provider_->name() : std::string(); }
  bool canGenerate() const { return status_ == FaceAiStatus::Ready || status_ == FaceAiStatus::Finished || status_ == FaceAiStatus::Failed; }
  bool start(const FaceAiRequest& request, std::string* err);
  void update();  // every frame while running
  void cancel();
  double elapsedSeconds() const;
  // Finished: the PNG the provider wrote (absolute).
  const std::filesystem::path& result() const { return result_; }
  const std::string& error() const { return error_; }
  void acknowledge();  // the result was used (or dismissed)

 private:
  AppPaths paths_;
  std::unique_ptr<FaceAiProvider> provider_;
  FaceAiStatus status_ = FaceAiStatus::NotConfigured;
  std::string detail_, error_;
  std::filesystem::path result_;
  double startedAt_ = 0.0;
};

// Imports a generated picture into the media library as a player photo and
// returns its path relative to saves/.
std::optional<std::string> importFaceImage(MediaLibrary& library, const std::filesystem::path& png, std::string* err);

}  // namespace rsf
