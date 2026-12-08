#include "imports/ModelValidator.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <vector>

#include "core/Json.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "render/ModelFile.hpp"
#include "render/ObjLoader.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {

uint32_t u32(const std::vector<unsigned char>& b, size_t o) {
  return o + 4 <= b.size() ? static_cast<uint32_t>(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (static_cast<uint32_t>(b[o + 3]) << 24))
                           : 0u;
}

bool unsafeRelative(const std::string& rel) {
  if (rel.empty()) return true;
  fs::path p = pathFromUtf8(rel);
  if (p.is_absolute() || p.has_root_name() || p.has_root_directory()) return true;
  for (const auto& part : p)
    if (part == "..") return true;
  return rel.find(':') != std::string::npos;
}

struct Refs {
  std::set<std::string> files;  // relative to the model folder (generic form)
  std::string error;
};

// Registers a file the model refers to. Required files must exist.
void addRef(Refs& r, const fs::path& dir, std::string rel, bool required, const char* what) {
  rel = str::trim(rel);
  std::replace(rel.begin(), rel.end(), '\\', '/');
  while (str::startsWith(rel, "./")) rel = rel.substr(2);
  if (rel.empty() || !r.error.empty()) return;
  if (unsafeRelative(rel)) {
    r.error = str::fmt("O modelo aponta para um arquivo fora da pasta dele (%s). Coloque %s ao lado do modelo.", rel.c_str(), what);
    return;
  }
  std::error_code ec;
  if (!fs::is_regular_file(dir / pathFromUtf8(rel), ec)) {
    if (required) r.error = str::fmt("Arquivo do modelo ausente: %s (%s). Ele precisa estar na mesma pasta.", rel.c_str(), what);
    return;
  }
  r.files.insert(rel);
}

void gltfRefs(const Json& doc, const fs::path& dir, Refs& r) {
  auto scan = [&](const char* key, bool required, const char* what) {
    const Json* arr = jarr(doc, key);
    if (!arr) return;
    for (const Json& e : *arr) {
      std::string uri = jstr(e, "uri");
      if (uri.empty() || str::startsWith(uri, "data:")) continue;
      if (uri.find("://") != std::string::npos) {
        if (r.error.empty()) r.error = "O modelo baixa arquivos da internet (" + uri + "); use um modelo com os arquivos locais.";
        return;
      }
      addRef(r, dir, percentDecode(uri), required, what);
    }
  };
  scan("buffers", true, "dados da malha");
  scan("images", false, "textura");
}

// "map_Kd -s 1 1 1 textures/kit.png" -> "textures/kit.png"
std::string mtlMapFile(const std::string& line) {
  std::vector<std::string> parts;
  for (const std::string& p : str::split(line, ' '))
    if (!str::trim(p).empty()) parts.push_back(str::trim(p));
  return parts.size() >= 2 ? parts.back() : std::string();
}

void objRefs(const std::string& text, const fs::path& dir, Refs& r, long long& vertices, long long& faces) {
  std::vector<std::string> mtls;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    std::string_view line(text.data() + pos, end - pos);
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
    if (line.size() > 2 && line[0] == 'v' && (line[1] == ' ' || line[1] == '\t')) ++vertices;
    else if (line.size() > 2 && line[0] == 'f' && (line[1] == ' ' || line[1] == '\t')) ++faces;
    else if (str::startsWith(line, "mtllib")) {
      std::string rest = str::trim(line.substr(6));
      std::error_code ec;
      // names with spaces are kept whole when such a file exists
      if (fs::is_regular_file(dir / pathFromUtf8(rest), ec)) mtls.push_back(rest);
      else
        for (const std::string& p : str::split(rest, ' '))
          if (!str::trim(p).empty()) mtls.push_back(str::trim(p));
    }
    pos = end + 1;
  }
  static const char* kMaps[] = {"map_Ka", "map_Kd", "map_Ks", "map_Ns", "map_d", "map_bump", "map_Bump", "bump",
                                "disp",   "decal",  "refl",   "norm",   "map_Pr", "map_Pm", "map_Ke"};
  for (const std::string& m : mtls) {
    addRef(r, dir, m, false, "materiais");
    std::string mtl;
    if (!r.error.empty() || !readFileText(dir / pathFromUtf8(m), mtl, nullptr)) continue;
    for (const std::string& raw : str::split(mtl, '\n')) {
      std::string l = str::trim(raw);
      for (const char* k : kMaps) {
        size_t n = std::strlen(k);
        if (l.size() > n && l.compare(0, n, k) == 0 && (l[n] == ' ' || l[n] == '\t')) {
          addRef(r, dir, mtlMapFile(l), false, "textura");
          break;
        }
      }
    }
  }
}

}  // namespace

std::string percentDecode(std::string_view uri) {
  std::string out;
  out.reserve(uri.size());
  for (size_t i = 0; i < uri.size(); ++i) {
    if (uri[i] == '%' && i + 2 < uri.size() && std::isxdigit(static_cast<unsigned char>(uri[i + 1])) &&
        std::isxdigit(static_cast<unsigned char>(uri[i + 2]))) {
      out.push_back(static_cast<char>(std::stoi(std::string(uri.substr(i + 1, 2)), nullptr, 16)));
      i += 2;
    } else {
      out.push_back(uri[i]);
    }
  }
  return out;
}

long long modelVertexLimit(MediaKind kind) {
  switch (kind) {
    case MediaKind::StadiumModel: return 3000000;
    case MediaKind::BallModel: return 200000;
    case MediaKind::BootModel: return 40000;  // drawn twice for each of the 22 players
    default: return 0;
  }
}

int modelMeshLimit(MediaKind kind) {
  switch (kind) {
    case MediaKind::StadiumModel: return 8192;
    case MediaKind::BallModel: return 64;
    case MediaKind::BootModel: return 32;
    default: return 0;
  }
}

MediaValidation validateModelFile(const fs::path& file, MediaKind kind) {
  MediaValidation v;
  std::string ext = str::lowerAscii(pathToUtf8(file.extension()));
  if (!isModelKind(kind)) {
    v.error = "Tipo de mídia inválido para um modelo 3D.";
    return v;
  }
  if (!isSupportedModelExtension(ext)) {
    v.error = "Formato de modelo não suportado. Use " + supportedModelFormatsLabel() + ".";
    return v;
  }
  std::error_code ec;
  if (!fs::is_regular_file(file, ec)) {
    v.error = "Arquivo não encontrado.";
    return v;
  }
  auto size = fs::file_size(file, ec);
  if (ec || size == 0) {
    v.error = ec ? "Não foi possível ler o arquivo." : "O arquivo está vazio.";
    return v;
  }
  if (static_cast<long long>(size) > kMaxModelBytes) {
    v.error = "Arquivo muito grande (limite de 200 MB).";
    return v;
  }
  std::vector<unsigned char> bytes;
  std::string ioErr;
  if (!readFileBytes(file, bytes, &ioErr)) {
    v.error = "Não foi possível ler o arquivo: " + ioErr;
    return v;
  }
  fs::path dir = file.parent_path();
  Refs refs;
  if (ext == ".glb") {
    if (bytes.size() < 20 || std::memcmp(bytes.data(), "glTF", 4) != 0) {
      v.error = "O conteúdo do arquivo não é um GLB válido.";
      return v;
    }
    if (u32(bytes, 4) != 2) {
      v.error = "Versão de glTF não suportada (apenas glTF 2.0).";
      return v;
    }
    uint32_t total = u32(bytes, 8), jsonLen = u32(bytes, 12);
    if (total > bytes.size() || std::memcmp(bytes.data() + 16, "JSON", 4) != 0 || 20ull + jsonLen > bytes.size()) {
      v.error = "O arquivo GLB está truncado ou danificado.";
      return v;
    }
    Json doc = Json::parse(bytes.begin() + 20, bytes.begin() + 20 + jsonLen, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
      v.error = "O cabeçalho do GLB está danificado.";
      return v;
    }
    if (!jarr(doc, "meshes") || jarr(doc, "meshes")->empty()) {
      v.error = "O arquivo não contém malhas 3D.";
      return v;
    }
    gltfRefs(doc, dir, refs);
  } else if (ext == ".gltf") {
    Json doc = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
      v.error = "O conteúdo do arquivo não é um GLTF (JSON) válido.";
      return v;
    }
    const Json* asset = jobj(doc, "asset");
    std::string ver = asset ? jstr(*asset, "version") : std::string();
    if (!str::startsWith(ver, "2")) {
      v.error = "Versão de glTF não suportada (apenas glTF 2.0).";
      return v;
    }
    if (!jarr(doc, "meshes") || jarr(doc, "meshes")->empty()) {
      v.error = "O arquivo não contém malhas 3D.";
      return v;
    }
    gltfRefs(doc, dir, refs);
  } else {
    std::string text(bytes.begin(), bytes.end());
    if (text.find('\0') != std::string::npos) {
      v.error = "O conteúdo do arquivo não é um OBJ (texto) válido.";
      return v;
    }
    long long verts = 0, faces = 0;
    objRefs(text, dir, refs, verts, faces);
    if (refs.error.empty() && (verts < 3 || faces < 1)) {
      v.error = "O arquivo OBJ não contém geometria (vértices e faces).";
      return v;
    }
    if (refs.error.empty()) {
      // full read of the geometry (indices checked) with the game's own loader
      render::ObjGeometry geo;
      std::string geoErr;
      if (!render::parseObj(file, geo, &geoErr)) {
        v.error = "OBJ inválido: " + geoErr;
        return v;
      }
      long long corners = 0;
      for (const auto& part : geo.parts) corners += static_cast<long long>(part.vertices.size());
      if (corners > modelVertexLimit(kind)) {
        v.error = str::fmt("Modelo muito detalhado para %s: %lld vértices (limite %lld). Simplifique a malha antes de importar.",
                           str::lowerAscii(mediaKindLabel(kind)).c_str(), corners, modelVertexLimit(kind));
        return v;
      }
    }
  }
  if (!refs.error.empty()) {
    v.error = refs.error;
    return v;
  }
  v.probe.extraFiles.assign(refs.files.begin(), refs.files.end());
  v.ok = true;
  return v;
}

bool probeModelGpu(const fs::path& file, MediaKind kind, MediaProbe& probe, std::string* err) {
  Model m{};
  std::string loadErr;
  if (!render::loadModelFile(file, m, &loadErr)) {
    if (err) *err = loadErr;
    return false;
  }
  render::ModelStats s = render::modelStats(m);
  render::unloadModelFile(m);
  probe.meshes = s.meshes;
  probe.vertices = s.vertices;
  probe.sizeX = s.size.x;
  probe.sizeY = s.size.y;
  probe.sizeZ = s.size.z;
  if (s.vertices > modelVertexLimit(kind)) {
    if (err)
      *err = str::fmt("Modelo muito detalhado: %lld vértices (limite %lld para %s). Simplifique a malha antes de importar.", s.vertices,
                      modelVertexLimit(kind), mediaKindLabel(kind));
    return false;
  }
  if (s.meshes > modelMeshLimit(kind)) {
    if (err) *err = str::fmt("O modelo tem %d malhas (limite %d para %s).", s.meshes, modelMeshLimit(kind), mediaKindLabel(kind));
    return false;
  }
  float maxDim = std::max({s.size.x, s.size.y, s.size.z});
  if (!std::isfinite(maxDim) || maxDim < 1e-4f || maxDim > 1e6f) {
    if (err) *err = "As dimensões do modelo são inválidas (tamanho zero ou gigantesco).";
    return false;
  }
  return true;
}

}  // namespace rsf
