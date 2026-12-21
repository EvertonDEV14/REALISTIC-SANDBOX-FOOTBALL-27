#include "imports/MediaValidator.hpp"

#include <cstring>
#include <vector>

#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "imports/ModelValidator.hpp"
#include "raylib.h"

namespace rsf {

namespace fs = std::filesystem;

namespace {
bool readLimited(const fs::path& file, long long limit, std::vector<unsigned char>& bytes, MediaValidation& v) {
  std::error_code ec;
  if (!fs::is_regular_file(file, ec)) {
    v.error = "Arquivo não encontrado.";
    return false;
  }
  auto size = fs::file_size(file, ec);
  if (ec) {
    v.error = "Não foi possível ler o arquivo.";
    return false;
  }
  if (size == 0) {
    v.error = "O arquivo está vazio.";
    return false;
  }
  if (static_cast<long long>(size) > limit) {
    v.error = "Arquivo muito grande (limite de " + std::to_string(limit / (1024 * 1024)) + " MB).";
    return false;
  }
  std::string err;
  if (!readFileBytes(file, bytes, &err)) {
    v.error = "Não foi possível ler o arquivo: " + err;
    return false;
  }
  return true;
}

bool startsWith(const std::vector<unsigned char>& b, const char* sig, size_t off = 0) {
  size_t n = std::strlen(sig);
  return b.size() >= off + n && std::memcmp(b.data() + off, sig, n) == 0;
}

// Duration of a PCM WAV file from its header (works without an audio device).
double wavDuration(const std::vector<unsigned char>& b) {
  auto u32 = [&](size_t o) { return o + 4 <= b.size() ? static_cast<uint32_t>(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) : 0u; };
  size_t pos = 12;
  uint32_t byteRate = 0, dataSize = 0;
  while (pos + 8 <= b.size()) {
    uint32_t len = u32(pos + 4);
    if (std::memcmp(b.data() + pos, "fmt ", 4) == 0) byteRate = u32(pos + 16);
    if (std::memcmp(b.data() + pos, "data", 4) == 0) {
      dataSize = len;
      break;
    }
    pos += 8 + len + (len & 1);
  }
  return byteRate ? static_cast<double>(dataSize) / byteRate : 0.0;
}
}  // namespace

bool normalizeImageBytes(std::vector<unsigned char>& bytes, std::string& ext, std::string* err) {
  const char* type = imageFileType(bytes.data(), bytes.size(), ext);
  if (!type) {
    if (err) *err = "O conteúdo do arquivo não é uma imagem válida (" + supportedImageFormatsLabel() + ").";
    return false;
  }
  if (std::strcmp(type, ".png") == 0 || std::strcmp(type, ".jpg") == 0) {
    ext = type;  // a PNG saved with a .jpg name is kept as .png
    return true;
  }
  Image img = LoadImageFromMemory(type, bytes.data(), static_cast<int>(bytes.size()));
  if (img.data == nullptr || img.width <= 0 || img.height <= 0) {
    if (img.data) UnloadImage(img);
    if (err) *err = "Não foi possível decodificar a imagem (arquivo danificado ou variante não suportada).";
    return false;
  }
  int size = 0;
  unsigned char* png = ExportImageToMemory(img, ".png", &size);
  UnloadImage(img);
  if (png == nullptr || size <= 0) {
    if (png) MemFree(png);
    if (err) *err = "Não foi possível converter a imagem para PNG.";
    return false;
  }
  bytes.assign(png, png + size);
  MemFree(png);
  ext = ".png";
  return true;
}

MediaValidation validateImageFile(const fs::path& file) {
  MediaValidation v;
  std::string ext = str::lowerAscii(pathToUtf8(file.extension()));
  if (!isSupportedImageExtension(ext)) {
    v.error = "Formato de imagem não suportado. Use " + supportedImageFormatsLabel() + ".";
    return v;
  }
  std::vector<unsigned char> bytes;
  if (!readLimited(file, kMaxImageBytes, bytes, v)) return v;
  const char* type = imageFileType(bytes.data(), bytes.size(), ext);
  if (!type) {
    v.error = "O conteúdo do arquivo não é uma imagem válida (" + supportedImageFormatsLabel() + ").";
    return v;
  }
  Image img = LoadImageFromMemory(type, bytes.data(), static_cast<int>(bytes.size()));
  if (img.data == nullptr || img.width <= 0 || img.height <= 0) {
    v.error = "Não foi possível decodificar a imagem (arquivo danificado ou variante não suportada).";
    if (img.data) UnloadImage(img);
    return v;
  }
  v.probe.width = img.width;
  v.probe.height = img.height;
  UnloadImage(img);
  if (v.probe.width > kMaxImageSide || v.probe.height > kMaxImageSide) {
    v.error = "Imagem muito grande (máximo " + std::to_string(kMaxImageSide) + " px por lado).";
    return v;
  }
  if (v.probe.width < 8 || v.probe.height < 8) {
    v.error = "Imagem muito pequena (mínimo 8 × 8 px).";
    return v;
  }
  v.ok = true;
  return v;
}

MediaValidation validateAudioFile(const fs::path& file) {
  MediaValidation v;
  std::string ext = str::lowerAscii(pathToUtf8(file.extension()));
  if (!isSupportedAudioExtension(ext)) {
    v.error = "Formato de áudio não suportado. Use " + supportedAudioFormatsLabel() + ".";
    return v;
  }
  std::vector<unsigned char> bytes;
  if (!readLimited(file, kMaxAudioBytes, bytes, v)) return v;
  bool wav = startsWith(bytes, "RIFF") && startsWith(bytes, "WAVE", 8);
  bool ogg = startsWith(bytes, "OggS");
  bool flac = startsWith(bytes, "fLaC");
  bool mp3 = startsWith(bytes, "ID3") || (bytes.size() > 2 && bytes[0] == 0xFF && (bytes[1] & 0xE0) == 0xE0);
  const char* type = wav ? ".wav" : ogg ? ".ogg" : flac ? ".flac" : mp3 ? ".mp3" : nullptr;
  if (!type) {
    v.error = "O conteúdo do arquivo não é um áudio WAV, OGG, MP3 ou FLAC válido.";
    return v;
  }
  if (IsAudioDeviceReady()) {
    Music m = LoadMusicStreamFromMemory(type, bytes.data(), static_cast<int>(bytes.size()));
    bool valid = m.stream.buffer != nullptr && m.frameCount > 0 && m.stream.sampleRate > 0;
    if (valid) v.probe.durationSeconds = static_cast<double>(m.frameCount) / m.stream.sampleRate;
    if (m.stream.buffer) UnloadMusicStream(m);
    if (!valid) {
      v.error = ogg ? "Não foi possível decodificar o OGG (apenas OGG Vorbis é suportado)."
                    : "Não foi possível decodificar o áudio (arquivo danificado ou variante não suportada).";
      return v;
    }
  } else if (wav) {
    Wave w = LoadWaveFromMemory(".wav", bytes.data(), static_cast<int>(bytes.size()));
    bool valid = w.data != nullptr && w.frameCount > 0;
    if (valid) v.probe.durationSeconds = static_cast<double>(w.frameCount) / w.sampleRate;
    if (w.data) UnloadWave(w);
    if (!valid) {
      v.probe.durationSeconds = wavDuration(bytes);
      if (v.probe.durationSeconds <= 0) {
        v.error = "Não foi possível decodificar o arquivo WAV.";
        return v;
      }
    }
  }
  v.ok = true;
  return v;
}

MediaValidation validateMediaFile(const fs::path& file, MediaKind kind) {
  switch (mediaGroup(kind)) {
    case MediaGroup::Image: return validateImageFile(file);
    case MediaGroup::Audio: return validateAudioFile(file);
    case MediaGroup::Model: return validateModelFile(file, kind);
  }
  return validateAudioFile(file);
}

}  // namespace rsf
