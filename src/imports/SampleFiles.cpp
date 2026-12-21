#include "imports/SampleFiles.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "audio/MatchSynth.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "raylib.h"

namespace rsf::samples {

namespace fs = std::filesystem;

namespace {

struct V3 {
  float x, y, z;
};
V3 normalize(V3 v) {
  float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  return l > 0 ? V3{v.x / l, v.y / l, v.z / l} : v;
}
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

bool writeText(const fs::path& file, const std::string& text, std::string* err) {
  return writeFileBytes(file, text.data(), text.size(), err);
}

}  // namespace

bool writeBallObj(const fs::path& folder, const std::string& base, std::string* err) {
  // icosphere (2 subdivisions): 162 vertices, 320 faces
  const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
  std::vector<V3> v = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t},
                       {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
  for (V3& p : v) p = normalize(p);
  const std::vector<V3> corners = v;
  std::vector<std::array<int, 3>> f = {{0, 11, 5}, {0, 5, 1},  {0, 1, 7},   {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
                                       {11, 10, 2}, {10, 7, 6}, {7, 1, 8},   {3, 9, 4},  {3, 4, 2},   {3, 2, 6}, {3, 6, 8},
                                       {3, 8, 9},  {4, 9, 5},  {2, 4, 11},  {6, 2, 10}, {8, 6, 7},   {9, 8, 1}};
  for (int level = 0; level < 2; ++level) {
    std::map<std::pair<int, int>, int> mid;
    auto midpoint = [&](int a, int b) {
      auto key = std::minmax(a, b);
      auto it = mid.find(key);
      if (it != mid.end()) return it->second;
      V3 p = normalize({(v[a].x + v[b].x) * 0.5f, (v[a].y + v[b].y) * 0.5f, (v[a].z + v[b].z) * 0.5f});
      v.push_back(p);
      int id = static_cast<int>(v.size()) - 1;
      mid[key] = id;
      return id;
    };
    std::vector<std::array<int, 3>> next;
    for (const auto& tri : f) {
      int a = midpoint(tri[0], tri[1]), b = midpoint(tri[1], tri[2]), c = midpoint(tri[2], tri[0]);
      next.push_back({tri[0], a, c});
      next.push_back({tri[1], b, a});
      next.push_back({tri[2], c, b});
      next.push_back({a, b, c});
    }
    f.swap(next);
  }
  const float r = 0.11f;  // metres
  std::string obj = "# Bola de exemplo gerada pelo REALISTIC SANDBOX FOOTBALL 27\nmtllib " + base + ".mtl\no bola\n";
  for (const V3& p : v) obj += str::fmt("v %.5f %.5f %.5f\n", p.x * r, p.y * r, p.z * r);
  for (const V3& p : v) obj += str::fmt("vn %.5f %.5f %.5f\n", p.x, p.y, p.z);
  // faces whose centre is close to one of the 12 corners form dark pentagons
  const float panel = std::cos(14.0f * 3.14159265f / 180.0f);
  for (int pass = 0; pass < 2; ++pass) {
    obj += pass == 0 ? "usemtl couro\n" : "usemtl painel\n";
    for (const auto& tri : f) {
      V3 c = normalize({v[tri[0]].x + v[tri[1]].x + v[tri[2]].x, v[tri[0]].y + v[tri[1]].y + v[tri[2]].y,
                        v[tri[0]].z + v[tri[1]].z + v[tri[2]].z});
      bool dark = false;
      for (const V3& k : corners) dark = dark || dot(c, k) > panel;
      if (dark != (pass == 1)) continue;
      obj += str::fmt("f %d//%d %d//%d %d//%d\n", tri[0] + 1, tri[0] + 1, tri[1] + 1, tri[1] + 1, tri[2] + 1, tri[2] + 1);
    }
  }
  std::string mtl =
      "newmtl couro\nKd 0.95 0.95 0.93\nKa 0 0 0\nKs 0.2 0.2 0.2\n\n"
      "newmtl painel\nKd 0.08 0.09 0.12\nKa 0 0 0\nKs 0.2 0.2 0.2\n";
  return writeText(folder / pathFromUtf8(base + ".obj"), obj, err) && writeText(folder / pathFromUtf8(base + ".mtl"), mtl, err);
}

bool writeBootObj(const fs::path& folder, const std::string& base, std::string* err) {
  struct Box {
    V3 lo, hi;
    const char* mat;
  };
  // right boot, toe towards +Z, outer side towards -X, studs below the sole
  std::vector<Box> boxes = {
      {{-0.048f, 0.000f, -0.140f}, {0.048f, 0.022f, 0.140f}, "sola"},
      {{-0.044f, 0.022f, -0.140f}, {0.044f, 0.095f, 0.020f}, "cabedal"},
      {{-0.046f, 0.022f, 0.020f}, {0.046f, 0.060f, 0.135f}, "cabedal"},
      {{-0.040f, 0.095f, -0.140f}, {0.040f, 0.110f, -0.060f}, "detalhe"},
      {{-0.0475f, 0.038f, -0.100f}, {-0.0440f, 0.058f, 0.090f}, "detalhe"},
  };
  for (float z : {-0.11f, -0.07f, 0.03f, 0.08f, 0.12f})
    for (float x : {-0.028f, 0.028f}) boxes.push_back({{x - 0.007f, -0.009f, z - 0.007f}, {x + 0.007f, 0.0f, z + 0.007f}, "sola"});

  std::string obj = "# Chuteira de exemplo gerada pelo REALISTIC SANDBOX FOOTBALL 27\nmtllib " + base + ".mtl\no chuteira\n";
  obj += "vn 1 0 0\nvn -1 0 0\nvn 0 1 0\nvn 0 -1 0\nvn 0 0 1\nvn 0 0 -1\n";
  int vbase = 0;
  for (const Box& b : boxes) {
    for (int k = 0; k < 8; ++k)
      obj += str::fmt("v %.4f %.4f %.4f\n", (k & 1) ? b.hi.x : b.lo.x, (k & 2) ? b.hi.y : b.lo.y, (k & 4) ? b.hi.z : b.lo.z);
    obj += std::string("usemtl ") + b.mat + "\n";
    // corner index = x | y<<1 | z<<2 ; quads counter-clockwise seen from outside
    const int quads[6][4] = {{1, 3, 7, 5}, {0, 4, 6, 2}, {2, 6, 7, 3}, {0, 1, 5, 4}, {4, 5, 7, 6}, {0, 2, 3, 1}};
    for (int q = 0; q < 6; ++q) {
      int n = q + 1;
      int a = vbase + quads[q][0] + 1, b2 = vbase + quads[q][1] + 1, c = vbase + quads[q][2] + 1, d = vbase + quads[q][3] + 1;
      obj += str::fmt("f %d//%d %d//%d %d//%d\n", a, n, b2, n, c, n);
      obj += str::fmt("f %d//%d %d//%d %d//%d\n", a, n, c, n, d, n);
    }
    vbase += 8;
  }
  std::string mtl =
      "newmtl sola\nKd 0.10 0.10 0.12\nKa 0 0 0\n\n"
      "newmtl cabedal\nKd 0.95 0.42 0.08\nKa 0 0 0\n\n"
      "newmtl detalhe\nKd 0.96 0.96 0.96\nKa 0 0 0\n";
  return writeText(folder / pathFromUtf8(base + ".obj"), obj, err) && writeText(folder / pathFromUtf8(base + ".mtl"), mtl, err);
}

bool writeStripesPng(const fs::path& file, std::string* err) {
  Image img = GenImageColor(512, 512, Color{245, 245, 245, 255});
  for (int i = 0; i < 8; i += 2) ImageDrawRectangle(&img, 0, i * 64, 512, 64, Color{24, 88, 196, 255});
  for (int i = 1; i < 8; ++i) ImageDrawRectangle(&img, 0, i * 64 - 2, 512, 4, Color{214, 48, 56, 255});
  int size = 0;
  unsigned char* png = ExportImageToMemory(img, ".png", &size);
  UnloadImage(img);
  if (!png || size <= 0) {
    if (err) *err = "Não foi possível gerar a imagem de exemplo.";
    return false;
  }
  bool ok = writeFileBytes(file, png, static_cast<size_t>(size), err);
  MemFree(png);
  return ok;
}

namespace {
// Uncompressed 32-bit TGA (top-left origin) of an RGBA image.
bool writeTga(const fs::path& file, const Image& img, std::string* err) {
  std::vector<unsigned char> out(18, 0);
  out[2] = 2;  // true colour
  out[12] = static_cast<unsigned char>(img.width & 0xFF);
  out[13] = static_cast<unsigned char>(img.width >> 8);
  out[14] = static_cast<unsigned char>(img.height & 0xFF);
  out[15] = static_cast<unsigned char>(img.height >> 8);
  out[16] = 32;
  out[17] = 0x28;  // 8 alpha bits, rows from the top
  for (int y = 0; y < img.height; ++y)
    for (int x = 0; x < img.width; ++x) {
      Color c = GetImageColor(img, x, y);
      out.insert(out.end(), {c.b, c.g, c.r, c.a});
    }
  return writeFileBytes(file, out.data(), out.size(), err);
}

// 24-bit BMP (rows from the bottom, padded to 4 bytes) of an image.
bool writeBmp(const fs::path& file, const Image& img, std::string* err) {
  int row = (img.width * 3 + 3) & ~3;
  uint32_t dataSize = static_cast<uint32_t>(row * img.height), fileSize = 54 + dataSize;
  std::vector<unsigned char> out(54, 0);
  auto put32 = [&](size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[o + static_cast<size_t>(i)] = static_cast<unsigned char>(v >> (8 * i));
  };
  out[0] = 'B';
  out[1] = 'M';
  put32(2, fileSize);
  put32(10, 54);
  put32(14, 40);
  put32(18, static_cast<uint32_t>(img.width));
  put32(22, static_cast<uint32_t>(img.height));
  out[26] = 1;
  out[28] = 24;
  put32(34, dataSize);
  put32(38, 2835);
  put32(42, 2835);
  for (int y = img.height - 1; y >= 0; --y) {
    size_t start = out.size();
    for (int x = 0; x < img.width; ++x) {
      Color c = GetImageColor(img, x, y);
      out.insert(out.end(), {c.b, c.g, c.r});
    }
    out.resize(start + static_cast<size_t>(row), 0);
  }
  return writeFileBytes(file, out.data(), out.size(), err);
}
}  // namespace

bool writeAdStripTga(const fs::path& file, std::string* err) {
  // navy strip with lime chevrons and a white band: reads as an ad from afar
  Image img = GenImageColor(1024, 128, Color{14, 28, 74, 255});
  for (int k = 0; k < 6; ++k) {
    int x0 = 40 + k * 54;
    for (int y = 0; y < 128; ++y) {
      int off = y < 64 ? y : 127 - y;
      ImageDrawRectangle(&img, x0 + off / 2, y, 22, 1, k % 2 ? Color{225, 242, 92, 255} : Color{72, 215, 234, 255});
    }
  }
  ImageDrawRectangle(&img, 420, 52, 560, 24, Color{245, 245, 245, 255});
  ImageDrawRectangle(&img, 420, 86, 380, 10, Color{225, 242, 92, 255});
  ImageDrawCircle(&img, 990, 64, 22, Color{225, 242, 92, 255});
  bool ok = writeTga(file, img, err);
  UnloadImage(img);
  return ok;
}

bool writeAdEmblemBmp(const fs::path& file, std::string* err) {
  // round emblem: red disc, white ring, blue diamond, white centre
  Image img = GenImageColor(256, 256, Color{250, 250, 250, 255});
  ImageDrawCircle(&img, 128, 128, 118, Color{206, 32, 46, 255});
  ImageDrawCircle(&img, 128, 128, 96, Color{250, 250, 250, 255});
  ImageDrawCircle(&img, 128, 128, 88, Color{206, 32, 46, 255});
  for (int y = -64; y <= 64; ++y) {
    int half = 64 - (y < 0 ? -y : y);
    ImageDrawRectangle(&img, 128 - half, 128 + y, 2 * half + 1, 1, Color{24, 56, 150, 255});
  }
  ImageDrawCircle(&img, 128, 128, 18, Color{250, 250, 250, 255});
  bool ok = writeBmp(file, img, err);
  UnloadImage(img);
  return ok;
}

bool writeWhistleWav(const fs::path& file, std::string* err) {
  std::vector<unsigned char> wav = sfx::encodeWav(sfx::synthesizeShot(sfx::MatchShot::WhistleShort, 2027));
  return writeFileBytes(file, wav.data(), wav.size(), err);
}

}  // namespace rsf::samples
