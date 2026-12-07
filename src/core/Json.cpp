#include "core/Json.hpp"

#include "core/Paths.hpp"

namespace rsf {

bool loadJsonFile(const std::filesystem::path& path, Json& out, std::string* err) {
  std::string text, ioErr;
  if (!readFileText(path, text, &ioErr)) {
    if (err) *err = pathToUtf8(path.filename()) + ": " + ioErr;
    return false;
  }
  Json parsed = Json::parse(text, nullptr, false);
  if (parsed.is_discarded()) {
    // Re-parse with exceptions only to obtain a precise message.
    try {
      Json strict = Json::parse(text);
      (void)strict;
    } catch (const std::exception& e) {
      if (err) *err = pathToUtf8(path.filename()) + ": JSON inválido (" + e.what() + ")";
      return false;
    }
    if (err) *err = pathToUtf8(path.filename()) + ": JSON inválido";
    return false;
  }
  out = std::move(parsed);
  return true;
}

bool saveJsonFile(const std::filesystem::path& path, const Json& value, std::string* err, bool keepBackup) {
  namespace fs = std::filesystem;
  std::string text;
  try {
    text = value.dump(2, ' ', false, Json::error_handler_t::replace);
  } catch (const std::exception& e) {
    if (err) *err = std::string("falha ao serializar: ") + e.what();
    return false;
  }
  text.push_back('\n');
  fs::path tmp = path;
  tmp += ".tmp";
  if (!writeFileBytes(tmp, text.data(), text.size(), err)) return false;
  std::error_code ec;
  if (keepBackup && fs::exists(path, ec)) {
    fs::path bak = path;
    bak += ".bak";
    fs::copy_file(path, bak, fs::copy_options::overwrite_existing, ec);
  }
  fs::rename(tmp, path, ec);
  if (ec) {
    // Some platforms refuse to rename over an existing file.
    std::error_code ec2;
    fs::remove(path, ec2);
    fs::rename(tmp, path, ec2);
    if (ec2) {
      fs::remove(tmp, ec2);
      if (err) *err = "não foi possível substituir o arquivo: " + ec.message();
      return false;
    }
  }
  return true;
}

std::string jstr(const Json& j, const char* key, const std::string& def) {
  if (!j.is_object()) return def;
  auto it = j.find(key);
  return (it != j.end() && it->is_string()) ? it->get<std::string>() : def;
}

int jint(const Json& j, const char* key, int def) {
  if (!j.is_object()) return def;
  auto it = j.find(key);
  if (it == j.end() || !it->is_number()) return def;
  if (it->is_number_float()) return static_cast<int>(it->get<double>());
  return it->get<int>();
}

double jnum(const Json& j, const char* key, double def) {
  if (!j.is_object()) return def;
  auto it = j.find(key);
  return (it != j.end() && it->is_number()) ? it->get<double>() : def;
}

bool jbool(const Json& j, const char* key, bool def) {
  if (!j.is_object()) return def;
  auto it = j.find(key);
  return (it != j.end() && it->is_boolean()) ? it->get<bool>() : def;
}

const Json* jobj(const Json& j, const char* key) {
  if (!j.is_object()) return nullptr;
  auto it = j.find(key);
  return (it != j.end() && it->is_object()) ? &*it : nullptr;
}

const Json* jarr(const Json& j, const char* key) {
  if (!j.is_object()) return nullptr;
  auto it = j.find(key);
  return (it != j.end() && it->is_array()) ? &*it : nullptr;
}

Json nullableString(const std::string& s) { return s.empty() ? Json(nullptr) : Json(s); }

}  // namespace rsf
