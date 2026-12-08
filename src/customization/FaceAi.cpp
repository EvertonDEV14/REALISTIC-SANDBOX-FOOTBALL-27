#include "customization/FaceAi.hpp"

#include <algorithm>
#include <chrono>

#include "core/Json.hpp"
#include "imports/MediaLibrary.hpp"
#include "imports/MediaValidator.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {
double nowSeconds() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}
}  // namespace

// ---------------------------------------------------------------------------
// CommandFaceAi
// ---------------------------------------------------------------------------
CommandFaceAi::CommandFaceAi(std::string name, fs::path program, int timeoutSeconds)
    : name_(std::move(name)), program_(std::move(program)), timeout_(timeoutSeconds) {}

bool CommandFaceAi::available(std::string* why) const {
  if (!Subprocess::supported()) {
    if (why) *why = "Programas externos não estão disponíveis nesta plataforma.";
    return false;
  }
  std::error_code ec;
  if (program_.empty() || !fs::is_regular_file(program_, ec)) {
    if (why) *why = "O programa configurado não foi encontrado: " + pathToUtf8(program_);
    return false;
  }
  return true;
}

bool CommandFaceAi::start(const FaceAiRequest& r, const fs::path& workDir, const fs::path& output, std::string* err) {
  if (!available(err)) return false;
  std::error_code ec;
  fs::create_directories(workDir, ec);
  fs::remove(output, ec);
  Json req = {{"schemaVersion", 1},
              {"prompt", r.prompt},
              {"reference", r.reference.empty() ? std::string() : pathToUtf8(r.reference)},
              {"size", r.size},
              {"output", pathToUtf8(output)}};
  fs::path reqFile = workDir / "request.json";
  if (!saveJsonFile(reqFile, req, err)) return false;
  proc_ = std::make_unique<Subprocess>();
  if (!proc_->start(program_, {pathToUtf8(reqFile)}, err)) {
    proc_.reset();
    return false;
  }
  output_ = output;
  startedAt_ = nowSeconds();
  return true;
}

bool CommandFaceAi::poll(std::string* err) {
  if (!proc_) {
    if (err) *err = "Nenhuma geração em andamento.";
    return true;
  }
  if (proc_->running()) {
    if (timeout_ > 0 && nowSeconds() - startedAt_ > timeout_) {
      proc_->kill();
      proc_.reset();
      if (err) *err = "O provedor não terminou em " + std::to_string(timeout_) + " s e foi interrompido.";
      return true;
    }
    return false;
  }
  int code = proc_->exitCode();
  proc_.reset();
  std::error_code ec;
  if (code != 0) {
    if (err) *err = "O provedor terminou com erro (código " + std::to_string(code) + ").";
    return true;
  }
  if (!fs::is_regular_file(output_, ec)) {
    if (err) *err = "O provedor terminou sem gravar a imagem pedida.";
    return true;
  }
  MediaValidation v = validateImageFile(output_);
  if (!v.ok) {
    if (err) *err = "A imagem gerada não pode ser usada: " + v.error;
    return true;
  }
  if (err) err->clear();
  return true;
}

void CommandFaceAi::cancel() {
  if (proc_) proc_->kill();
  proc_.reset();
}

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
std::optional<FaceAiConfig> loadFaceAiConfig(const AppPaths& paths, std::string* err) {
  fs::path file = paths.saves / kFaceAiConfigFile;
  std::error_code ec;
  if (!fs::exists(file, ec)) return std::nullopt;
  Json j;
  std::string e;
  if (!loadJsonFile(file, j, &e) || !j.is_object()) {
    if (err) *err = "saves/" + std::string(kFaceAiConfigFile) + " é inválido" + (e.empty() ? std::string(".") : ": " + e);
    return FaceAiConfig{};
  }
  FaceAiConfig c;
  c.provider = jstr(j, "provider");
  c.name = jstr(j, "name");
  c.command = jstr(j, "command");
  c.timeoutSeconds = std::clamp(jint(j, "timeoutSeconds", 180), 5, 3600);
  return c;
}

std::unique_ptr<FaceAiProvider> makeFaceAiProvider(const FaceAiConfig& c, std::string* err) {
  if (c.provider == "command") {
    if (c.command.empty()) {
      if (err) *err = "Falta o campo \"command\" (programa que gera o rosto).";
      return nullptr;
    }
    return std::make_unique<CommandFaceAi>(c.name.empty() ? std::string("Programa externo") : c.name, pathFromUtf8(c.command),
                                           c.timeoutSeconds);
  }
  if (err) *err = c.provider.empty() ? "Falta o campo \"provider\"." : "Provedor desconhecido: \"" + c.provider + "\".";
  return nullptr;
}

// ---------------------------------------------------------------------------
// FaceAiService
// ---------------------------------------------------------------------------
void FaceAiService::load(const AppPaths& paths) {
  if (status_ == FaceAiStatus::Running) cancel();
  paths_ = paths;
  provider_.reset();
  detail_.clear();
  error_.clear();
  result_.clear();
  std::string err;
  std::optional<FaceAiConfig> cfg = loadFaceAiConfig(paths, &err);
  if (!cfg) {
    status_ = FaceAiStatus::NotConfigured;
    return;
  }
  if (!err.empty()) {
    status_ = FaceAiStatus::Invalid;
    detail_ = err;
    return;
  }
  provider_ = makeFaceAiProvider(*cfg, &err);
  if (!provider_) {
    status_ = FaceAiStatus::Invalid;
    detail_ = "saves/" + std::string(kFaceAiConfigFile) + ": " + err;
    return;
  }
  std::string why;
  status_ = provider_->available(&why) ? FaceAiStatus::Ready : FaceAiStatus::Unavailable;
  detail_ = why;
}

std::string FaceAiService::statusText() const {
  switch (status_) {
    case FaceAiStatus::NotConfigured:
      return "Nenhum provedor de IA configurado. O jogo não inclui um modelo de IA: configure um em saves/" +
             std::string(kFaceAiConfigFile) + " (veja docs/FACE_AI.md).";
    case FaceAiStatus::Invalid: return "Configuração de IA inválida. " + detail_;
    case FaceAiStatus::Unavailable: return "Provedor \"" + providerName() + "\" indisponível. " + detail_;
    case FaceAiStatus::Ready: return "Provedor configurado: " + providerName() + ".";
    case FaceAiStatus::Running: return "Gerando com " + providerName() + "...";
    case FaceAiStatus::Finished: return "Rosto gerado por " + providerName() + ".";
    case FaceAiStatus::Failed: return "A geração falhou: " + error_;
  }
  return {};
}

bool FaceAiService::start(const FaceAiRequest& r, std::string* err) {
  if (!provider_ || !canGenerate()) {
    if (err) *err = statusText();
    return false;
  }
  fs::path work = paths_.saves / "tmp" / "face_ai";
  result_ = work / "rosto.png";
  error_.clear();
  if (!provider_->start(r, work, result_, err)) {
    status_ = FaceAiStatus::Failed;
    error_ = err ? *err : std::string("não foi possível iniciar.");
    return false;
  }
  status_ = FaceAiStatus::Running;
  startedAt_ = nowSeconds();
  return true;
}

void FaceAiService::update() {
  if (status_ != FaceAiStatus::Running || !provider_) return;
  std::string err;
  if (!provider_->poll(&err)) return;
  if (err.empty()) {
    status_ = FaceAiStatus::Finished;
  } else {
    status_ = FaceAiStatus::Failed;
    error_ = err;
  }
}

void FaceAiService::cancel() {
  if (provider_) provider_->cancel();
  if (status_ == FaceAiStatus::Running) {
    status_ = FaceAiStatus::Failed;
    error_ = "cancelada.";
  }
}

double FaceAiService::elapsedSeconds() const { return status_ == FaceAiStatus::Running ? nowSeconds() - startedAt_ : 0.0; }

void FaceAiService::acknowledge() {
  if (status_ == FaceAiStatus::Finished || status_ == FaceAiStatus::Failed) {
    status_ = provider_ ? FaceAiStatus::Ready : FaceAiStatus::NotConfigured;
    std::error_code ec;
    fs::remove(result_, ec);
    result_.clear();
  }
}

std::optional<std::string> importFaceImage(MediaLibrary& library, const fs::path& png, std::string* err) {
  MediaValidation v = validateImageFile(png);
  if (!v.ok) {
    if (err) *err = v.error;
    return std::nullopt;
  }
  std::optional<MediaItem> item = library.addFile(png, MediaKind::PlayerPhoto, v.probe, err);
  if (!item) return std::nullopt;
  return item->file;
}

}  // namespace rsf
