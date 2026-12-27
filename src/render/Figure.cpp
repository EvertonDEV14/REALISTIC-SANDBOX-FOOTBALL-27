#include "render/Figure.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "render/FigureParts.hpp"
#include "render/Gfx.hpp"
#include "render/PlayerModel.hpp"

namespace rsf::render::figure {

namespace {

const char* const kBoneNames[kMeshBones] = {
    "pelvis",  "spine",   "head",    "upL",     "foreL",   "upR",     "foreR",     "thighL",    "shinL",   "footL",   "thighR",
    "shinR",   "footR",   "handL",   "handR",   "shHalfL", "shHalfR", "elHalfL",   "elHalfR",   "knHalfL", "knHalfR", "thumb1L",
    "thumb2L", "index1L", "index2L", "fingers1L", "fingers2L", "thumb1R", "thumb2R", "index1R", "index2R", "fingers1R", "fingers2R",
    "lapL",    "lapR",    "seatL",   "seatR"};
const char* const kPartNames[kParts] = {"head", "eyes", "mouth", "arms", "hands", "legs", "socks", "shirt", "shorts", "top", "trousers", "boots"};
const char* const kMorphNames[kMorphs] = {
    "european",     "african",       "asian",        "strong",       "slight",        "heavy",        "lean",         "older",
    "vshape",       "chest",         "armMuscle",    "legMuscle",    "headWidth",     "headHeight",   "headDepth",    "nape",
    "faceFat",      "foreheadHeight", "temples",     "foreheadRound", "eyeSize",      "eyeOpen",      "eyeBags",      "noseWidth",
    "noseLength",   "noseDepth",     "noseHump",     "nostrils",     "noseBridge",    "noseVolume",   "noseTipWidth", "mouthWidth",
    "upperLip",     "lowerLip",      "upperLipHeight", "lowerLipHeight", "cupidsBow", "philtrum",     "jawBones",     "chinWidth",
    "chinHeight",   "chinForward",   "jawDrop",      "chinCleft",    "underbite",     "cheekBones",   "cheekVolume",  "cheekInner",
    "earSize",      "earWing",       "earLobe",      "neckWidth",    "neckDepth",     "doubleChin",   "foreheadSlope", "browRidge",
    "browHeight",   "browAngle",     "eyeTilt",      "eyeInner",     "epicanthus",    "eyeFold",      "eyeSpacing",   "eyeDepth",
    "noseTip",      "noseCurve",     "noseHeight",   "mouthHeight",  "mouthCorners",  "laughLines",   "oval",         "round",
    "square",       "rectangular",   "triangular",   "invertedtriangular", "diamond", "mouthOpen",    "smile",        "teeth",
    "sad",          "blink",         "browsUp",      "browsDown",    "glove"};

// Reads the unpacked file; `bad` once anything does not fit.
class Reader {
 public:
  Reader(const unsigned char* p, size_t n) : p_(p), n_(n) {}
  bool bad = false;
  bool done() const { return !bad && at_ == n_; }

  template <class T>
  T one() {
    T v{};
    if (take(sizeof(T))) std::memcpy(&v, p_ + at_ - sizeof(T), sizeof(T));
    return v;
  }
  template <class T>
  std::vector<T> many(size_t count) {
    std::vector<T> v;
    if (count > n_ || !take(count * sizeof(T))) {
      bad = true;
      return v;
    }
    v.resize(count);
    if (count) std::memcpy(v.data(), p_ + at_ - count * sizeof(T), count * sizeof(T));
    return v;
  }
  std::string text(size_t size) {
    std::vector<char> c = many<char>(size);
    return std::string(c.begin(), std::find(c.begin(), c.end(), '\0'));
  }
  Vector3 vec() {
    const float x = one<float>(), y = one<float>(), z = one<float>();
    return {x, y, z};
  }

 private:
  bool take(size_t size) {
    if (bad || size > n_ - at_) {
      bad = true;
      return false;
    }
    at_ += size;
    return true;
  }
  const unsigned char* p_;
  size_t n_, at_ = 0;
};

Vector3 geometric(const std::vector<Vector3>& P, uint16_t a, uint16_t b, uint16_t c) {
  return Vector3CrossProduct(Vector3Subtract(P[b], P[a]), Vector3Subtract(P[c], P[a]));
}

// The normals of the pieces of `worn` with the vertices at P: of the closest
// level, one per point of the surface (a point drawn twice, where the map of
// the head begins again, has one normal).
std::vector<Vector3> normalsOf(const Asset& a, const std::vector<Vector3>& P, const std::array<bool, kParts>& worn) {
  std::vector<Vector3> N(P.size(), Vector3{});
  for (int k = 0; k < kParts; ++k) {
    if (!worn[static_cast<size_t>(k)]) continue;
    const Asset::Range r = a.pieces[static_cast<size_t>(k)].indices[0];
    for (int i = r.first; i < r.first + r.count; i += 3) {
      const uint16_t* t = &a.index[static_cast<size_t>(i)];
      const Vector3 n = geometric(P, t[0], t[1], t[2]);
      for (int c = 0; c < 3; ++c) {
        Vector3& s = N[a.weld[t[c]]];
        s = Vector3Add(s, n);
      }
    }
    const Asset::Range v = a.pieces[static_cast<size_t>(k)].vertices;
    for (int i = v.first; i < v.first + v.count; ++i)
      if (a.weld[static_cast<size_t>(i)] == i) N[static_cast<size_t>(i)] = Vector3Normalize(N[static_cast<size_t>(i)]);
    for (int i = v.first; i < v.first + v.count; ++i) N[static_cast<size_t>(i)] = N[a.weld[static_cast<size_t>(i)]];
  }
  return N;
}

bool unpack(Reader& r, Asset& a) {
  if (r.one<uint32_t>() != kMeshBones) return false;
  for (int i = 0; i < kMeshBones; ++i) {
    if (r.text(12) != kBoneNames[i]) return false;
    Asset::Bone& b = a.bones[static_cast<size_t>(i)];
    b.pivot = r.vec();
    const std::vector<float> m = r.many<float>(9);
    if (r.bad) return false;
    b.frame = MatrixIdentity();
    b.frame.m0 = m[0], b.frame.m4 = m[1], b.frame.m8 = m[2];
    b.frame.m1 = m[3], b.frame.m5 = m[4], b.frame.m9 = m[5];
    b.frame.m2 = m[6], b.frame.m6 = m[7], b.frame.m10 = m[8];
    b.curl = r.vec();
  }
  a.eye = r.vec();
  a.eyeRadius = r.one<float>();
  r.many<float>(4);  // (how the map of the head was laid out: only the tool needs it)
  const uint32_t knots = r.one<uint32_t>();
  r.many<float>(size_t{2} * knots);
  if (r.one<uint32_t>() != kParts) return false;
  for (int k = 0; k < kParts; ++k) {
    if (r.text(12) != kPartNames[k]) return false;
    Asset::Piece& p = a.pieces[static_cast<size_t>(k)];
    p.vertices.first = static_cast<int>(r.one<uint32_t>()), p.vertices.count = static_cast<int>(r.one<uint32_t>());
    for (Asset::Range& l : p.indices) l.first = static_cast<int>(r.one<uint32_t>()), l.count = static_cast<int>(r.one<uint32_t>());
  }
  const size_t n = r.one<uint32_t>();
  const Vector3 lo = r.vec(), hi = r.vec();
  if (r.bad || n == 0 || n >= 65536) return false;
  const auto P = r.many<uint16_t>(3 * n);
  const auto N = r.many<int16_t>(3 * n);
  const auto uv = r.many<int16_t>(2 * n);
  const auto aux = r.many<int16_t>(n);
  a.slot = r.many<uint8_t>(n);
  const auto color = r.many<uint8_t>(4 * n), bone = r.many<uint8_t>(4 * n), weight = r.many<uint8_t>(4 * n);
  a.weld = r.many<uint16_t>(n);
  a.index = r.many<uint16_t>(r.one<uint32_t>());
  a.touch = r.many<uint16_t>(r.one<uint32_t>());
  if (r.bad) return false;
  for (uint16_t v : a.touch)
    if (v >= n) return false;
  a.pos.resize(n), a.nrm.resize(n), a.uv.resize(n), a.aux.resize(n), a.color.resize(n), a.bone.resize(n), a.weight.resize(n);
  for (size_t i = 0; i < n; ++i) {
    a.pos[i] = {lo.x + P[i] / 65535.0f * (hi.x - lo.x), lo.y + P[n + i] / 65535.0f * (hi.y - lo.y),
                lo.z + P[2 * n + i] / 65535.0f * (hi.z - lo.z)};
    a.nrm[i] = Vector3Normalize({static_cast<float>(N[i]), static_cast<float>(N[n + i]), static_cast<float>(N[2 * n + i])});
    a.uv[i] = {uv[i] / 32767.0f * 2.5f, uv[n + i] / 32767.0f * 2.5f};
    a.aux[i] = aux[i] / 32767.0f / 2.0f;
    for (size_t c = 0; c < 4; ++c) {
      a.color[i][c] = color[c * n + i];
      a.bone[i][c] = bone[c * n + i];
      a.weight[i][c] = weight[c * n + i];
      if (a.bone[i][c] >= kMeshBones) return false;
    }
    if (a.weld[i] > i || a.slot[i] >= kSlotCount) return false;
  }
  for (Asset::Piece& p : a.pieces) {
    if (p.vertices.first < 0 || p.vertices.count < 0 || static_cast<size_t>(p.vertices.first + p.vertices.count) > n) return false;
    for (size_t l = 0; l < kLevels; ++l) {
      const Asset::Range& q = p.indices[l];
      if (q.first < 0 || q.count < 0 || q.count % 3 || static_cast<size_t>(q.first) + static_cast<size_t>(q.count) > a.index.size()) return false;
      for (int i = q.first; i < q.first + q.count; ++i) {
        const int v = a.index[static_cast<size_t>(i)] - p.vertices.first;
        if (v < 0 || v >= p.vertices.count) return false;
        p.used[l] = std::max(p.used[l], v + 1);
      }
    }
  }
  if (r.one<uint32_t>() != kMorphs) return false;
  for (int m = 0; m < kMorphs; ++m) {
    if (r.text(20) != kMorphNames[m]) return false;
    const uint32_t parts = r.one<uint32_t>();
    for (uint32_t k = 0; k < parts && !r.bad; ++k) {
      Asset::Shift s;
      s.piece = static_cast<int>(r.one<uint32_t>());
      s.scale = r.one<float>();
      const uint32_t count = r.one<uint32_t>();
      s.at = r.many<uint16_t>(count);
      s.d = r.many<int8_t>(size_t{3} * count);
      if (r.bad || s.piece < 0 || s.piece >= kParts) return false;
      uint32_t at = 0;
      for (uint16_t& v : s.at) {  // (kept as steps from one to the next)
        at += v;
        if (at >= static_cast<uint32_t>(a.pieces[static_cast<size_t>(s.piece)].vertices.count)) return false;
        v = static_cast<uint16_t>(at);
      }
      a.morphs[static_cast<size_t>(m)].push_back(std::move(s));
    }
  }
  return r.done();
}

// Works out Asset::hold: over the triangles of the closest level, how each
// bone's hold changes round every vertex. A place of a vertex no bone has
// taken goes to one that begins next to it.
void feelHold(Asset& a) {
  constexpr size_t kBones = kMeshBones;
  const size_t n = a.pos.size();
  std::vector<Vector3> grows(n * kBones, Vector3{});
  std::vector<float> area(n, 0.0f);
  auto addTo = [](Vector3& s, Vector3 v, float k) { s.x += v.x * k, s.y += v.y * k, s.z += v.z * k; };
  for (const Asset::Piece& piece : a.pieces) {
    for (int i = piece.indices[0].first; i < piece.indices[0].first + piece.indices[0].count; i += 3) {
      const uint16_t* t = &a.index[static_cast<size_t>(i)];
      const Vector3 c = geometric(a.pos, t[0], t[1], t[2]);
      const float twice = Vector3Length(c);  // (its area)
      if (twice < 1e-10f) continue;
      const Vector3 up = Vector3Scale(c, 1.0f / twice);
      for (size_t k = 0; k < 3; ++k) {
        // from nothing on the side opposite to all of it at this corner
        const Vector3 side = Vector3Subtract(a.pos[t[(k + 2) % 3]], a.pos[t[(k + 1) % 3]]);
        const Vector3 g = Vector3CrossProduct(up, side);  // (x area / area)
        for (size_t b = 0; b < 4; ++b) {
          const float w = static_cast<float>(a.weight[t[k]][b]) / 255.0f;
          if (w <= 0.0f) continue;
          for (size_t to = 0; to < 3; ++to) addTo(grows[a.weld[t[to]] * kBones + a.bone[t[k]][b]], g, w);
        }
        area[a.weld[t[k]]] += twice;
      }
    }
  }
  a.hold.assign(n, {});
  for (size_t v = 0; v < n; ++v) {
    const size_t w = a.weld[v];
    if (area[w] <= 0.0f) continue;
    std::array<uint8_t, 4>& bone = a.bone[v];
    for (size_t k = 1; k < 4; ++k) {
      if (a.weight[v][k] == 0) {
        float most = 1e-6f;
        int next = -1;
        for (size_t b = 0; b < kBones; ++b) {
          bool has = false;
          for (size_t j = 0; j < 4; ++j) has = has || ((j < k || a.weight[v][j] > 0) && bone[j] == b);
          if (const float g = Vector3LengthSqr(grows[w * kBones + b]); !has && g > most) most = g, next = static_cast<int>(b);
        }
        bone[k] = next >= 0 ? static_cast<uint8_t>(next) : bone[0];
        if (next < 0) continue;
      }
      a.hold[v][k - 1] = Vector3Scale(grows[w * kBones + bone[k]], 1.0f / area[w]);
    }
  }
}

// Where each texel of the maps lies on the base head.
void locate(Asset& a) {
  const Asset::Piece& head = a.piece(Part::Head);
  const int side = a.mapSide;
  std::vector<uint16_t> tris;
  for (int i = head.indices[0].first; i < head.indices[0].first + head.indices[0].count; i += 3) {
    const uint16_t* t = &a.index[static_cast<size_t>(i)];
    if (a.color[t[0]][3] < 90 && a.color[t[1]][3] < 90 && a.color[t[2]][3] < 90) tris.insert(tris.end(), t, t + 3);  // (not the ears)
  }
  std::vector<float> height(a.pos.size());
  for (size_t i = 0; i < a.pos.size(); ++i) height[i] = Vector3Distance(a.pos[i], {0.0f, a.eye.y, 0.055f});
  for (int window = 0; window < 2; ++window) {
    std::vector<Vector2> at(a.pos.size());
    for (size_t i = 0; i < at.size(); ++i) {
      const Vector2 w = window ? windowOf(a.uv[i]) : Vector2{a.uv[i].x, 1.0f - a.uv[i].y};
      at[i] = {w.x * static_cast<float>(side), w.y * static_cast<float>(side)};
    }
    const std::vector<Texel> tex = rasterise(at, tris, height, side, side);
    std::vector<Vector3>& out = window ? a.facePos : a.headPos;
    out.assign(static_cast<size_t>(side) * static_cast<size_t>(side), Vector3{});
    std::vector<char> seen(out.size(), 0);
    for (size_t i = 0; i < tex.size(); ++i) {
      if (tex[i].tri < 0) continue;
      const uint16_t* t = &tris[static_cast<size_t>(tex[i].tri) * 3];
      const float b = tex[i].b, c = tex[i].c;
      out[i] = Vector3Add(Vector3Scale(a.pos[t[0]], 1.0f - b - c), Vector3Add(Vector3Scale(a.pos[t[1]], b), Vector3Scale(a.pos[t[2]], c)));
      seen[i] = 1;
    }
    // (what no triangle covers — the eyes, behind the ears — goes on from the
    // texel beside it)
    for (int pass = 0; pass < 2; ++pass)
      for (int y = 0; y < side; ++y) {
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(side);
        for (int k = 1; k < side; ++k) {
          const size_t x = static_cast<size_t>(pass ? side - 1 - k : k), from = pass ? x + 1 : x - 1;
          if (!seen[row + x] && seen[row + from]) out[row + x] = out[row + from], seen[row + x] = 1;
        }
      }
    for (int y = 1; y < side; ++y)
      for (int x = 0; x < side; ++x) {
        const size_t i = static_cast<size_t>(y) * static_cast<size_t>(side) + static_cast<size_t>(x);
        if (!seen[i]) out[i] = out[i - static_cast<size_t>(side)], seen[i] = seen[i - static_cast<size_t>(side)];
      }
  }
}

std::string& assetFolder() {
  static std::string folder = "assets/models";
  return folder;
}

std::unique_ptr<Asset> loadAsset(std::string& err) {
  const fs::path dir = pathFromUtf8(assetFolder());
  std::vector<unsigned char> file, png;
  if (!readFileBytes(dir / "figure.bin", file, &err) || !readFileBytes(dir / "face_maps.png", png, &err)) return nullptr;
  uint32_t version = 0, size = 0;
  if (file.size() > 16) std::memcpy(&version, &file[8], 4), std::memcpy(&size, &file[12], 4);
  if (file.size() <= 16 || std::memcmp(file.data(), "RSF27FIG", 8) != 0 || version != 1) {
    err = "figure.bin: formato desconhecido";
    return nullptr;
  }
  int got = 0;
  unsigned char* raw = DecompressData(file.data() + 16, static_cast<int>(file.size() - 16), &got);
  auto a = std::make_unique<Asset>();
  bool ok = raw && static_cast<uint32_t>(got) == size;
  if (ok) {
    Reader r(raw, size);
    ok = unpack(r, *a);
  }
  if (raw) MemFree(raw);
  if (!ok) {
    err = "figure.bin: arquivo danificado";
    return nullptr;
  }
  Image img = LoadImageFromMemory(".png", png.data(), static_cast<int>(png.size()));
  if (!img.data || img.width != 2 * img.height || img.height < 32) {
    if (img.data) UnloadImage(img);
    err = "face_maps.png: imagem inválida";
    return nullptr;
  }
  ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  const size_t side = static_cast<size_t>(img.height);
  a->mapSide = img.height;
  a->faceMap.resize(side * side * 4), a->headMap.resize(side * side * 4);
  const auto* px = static_cast<const uint8_t*>(img.data);
  for (size_t y = 0; y < side; ++y) {
    std::memcpy(&a->faceMap[y * side * 4], px + y * side * 8, side * 4);
    std::memcpy(&a->headMap[y * side * 4], px + y * side * 8 + side * 4, side * 4);
  }
  UnloadImage(img);
  std::array<bool, kParts> all;
  all.fill(true);
  a->own = normalsOf(*a, a->pos, all);
  feelHold(*a);
  locate(*a);
  return a;
}

float sample(const std::vector<uint8_t>& map, int side, int c, float x, float y, bool wrap) {
  // x, y: 0..1 (texel centres at .5); 0..1
  const float fx = x * static_cast<float>(side) - 0.5f, fy = std::clamp(y * static_cast<float>(side) - 0.5f, 0.0f, static_cast<float>(side - 1));
  const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(fy);
  const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
  auto at = [&](int i, int j) {
    i = wrap ? (i % side + side) % side : std::clamp(i, 0, side - 1);
    j = std::min(j, side - 1);
    return map[(static_cast<size_t>(j) * static_cast<size_t>(side) + static_cast<size_t>(i)) * 4 + static_cast<size_t>(c)] / 255.0f;
  };
  return mixf(mixf(at(x0, y0), at(x0 + 1, y0), tx), mixf(at(x0, y0 + 1), at(x0 + 1, y0 + 1), tx), ty);
}

}  // namespace

void setAssetFolder(const std::string& folder) { assetFolder() = folder; }

const Asset* asset() {
  static std::unique_ptr<Asset> loaded;
  static bool tried = false;
  if (!tried) {
    tried = true;
    std::string err;
    loaded = loadAsset(err);
    if (!loaded) log::error("Modelo dos jogadores não carregado de %s (%s)", assetFolder().c_str(), err.c_str());
  }
  return loaded.get();
}

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------
float evenOf(uint32_t seed, int what) { return gfx::hash01(gfx::hash32(seed ^ (static_cast<uint32_t>(what) * 2654435761u + 0x51ed27u))); }

float normalOf(uint32_t seed, int what) {
  // (the sum of four even numbers is close to a normal one)
  float s = 0.0f;
  for (int k = 0; k < 4; ++k) s += evenOf(seed + static_cast<uint32_t>(k) * 7919u, what);
  return std::clamp((s - 2.0f) * 1.732f, -2.6f, 2.6f);
}

float noiseAt(Vector3 p, float cell, uint32_t seed) {
  const float x = p.x / cell, y = p.y / cell, z = p.z / cell;
  const float fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
  const float tx = ease(0, 1, x - fx), ty = ease(0, 1, y - fy), tz = ease(0, 1, z - fz);
  auto at = [&](int i, int j, int k) {
    const uint32_t h = static_cast<uint32_t>(static_cast<int>(fx) + i) * 73856093u ^ static_cast<uint32_t>(static_cast<int>(fy) + j) * 19349663u ^
                       static_cast<uint32_t>(static_cast<int>(fz) + k) * 83492791u ^ seed;
    return gfx::hash01(gfx::hash32(h)) * 2.0f - 1.0f;
  };
  auto line = [&](int j, int k) { return mixf(at(0, j, k), at(1, j, k), tx); };
  return mixf(mixf(line(0, 0), line(1, 0), ty), mixf(line(0, 1), line(1, 1), ty), tz);
}

std::vector<Texel> rasterise(const std::vector<Vector2>& at, const std::vector<uint16_t>& tris, const std::vector<float>& height,
                             int w, int h) {
  std::vector<Texel> out(static_cast<size_t>(w) * static_cast<size_t>(h));
  std::vector<float> top(out.size(), -1e9f);
  for (size_t i = 0; i + 2 < tris.size(); i += 3) {
    const Vector2 a = at[tris[i]], b = at[tris[i + 1]], c = at[tris[i + 2]];
    const float x0 = std::min({a.x, b.x, c.x}), x1 = std::max({a.x, b.x, c.x}), y0 = std::min({a.y, b.y, c.y}), y1 = std::max({a.y, b.y, c.y});
    if (x1 - x0 > static_cast<float>(w) * 0.5f) continue;  // (across the back of the head, where the map begins again)
    const float d = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (std::fabs(d) < 1e-9f) continue;
    const int ix0 = std::max(0, static_cast<int>(std::floor(x0 - 0.5f))), ix1 = std::min(w - 1, static_cast<int>(std::ceil(x1 - 0.5f)));
    const int iy0 = std::max(0, static_cast<int>(std::floor(y0 - 0.5f))), iy1 = std::min(h - 1, static_cast<int>(std::ceil(y1 - 0.5f)));
    for (int y = iy0; y <= iy1; ++y)
      for (int x = ix0; x <= ix1; ++x) {
        const float px = static_cast<float>(x) + 0.5f - a.x, py = static_cast<float>(y) + 0.5f - a.y;
        const float v = (px * (c.y - a.y) - (c.x - a.x) * py) / d, u = ((b.x - a.x) * py - px * (b.y - a.y)) / d;
        if (v < -1e-3f || u < -1e-3f || v + u > 1.001f) continue;
        const float r = height[tris[i]] * (1.0f - v - u) + height[tris[i + 1]] * v + height[tris[i + 2]] * u;
        const size_t k = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
        if (r > top[k]) top[k] = r, out[k] = {static_cast<int>(i / 3), v, u};
      }
  }
  return out;
}

Vector2 windowOf(Vector2 uv) { return {(uv.x - 0.5f) / 0.36f + 0.5f, 1.0f - (uv.y - 0.12f) / 0.66f}; }
float faceField(const Asset& a, int c, Vector2 w) { return sample(a.faceMap, a.mapSide, c, w.x, w.y, false); }
float headField(const Asset& a, int c, Vector2 uv) { return sample(a.headMap, a.mapSide, c, uv.x, 1.0f - uv.y, true); }

float beardDepth(const Asset& a, Vector2 uv) {
  const Vector2 w = windowOf(uv);
  const bool inside = w.x > 0.02f && w.x < 0.98f && w.y > 0.02f && w.y < 0.98f;
  return ((inside ? faceField(a, 3, w) : headField(a, 2, uv)) - 0.5f) * 0.024f;
}

float beardStyleDepth(const Asset& a, BeardStyle s, Vector3 p, float full) {
  const float x = std::fabs(p.x), y = p.y - a.eye.y + 0.0732f;  // (over the line of the mouth)
  if (s == BeardStyle::Moustache) return std::min({full, y + 0.0015f, 0.031f - x - 0.25f * std::max(0.0f, y)});
  if (s == BeardStyle::Goatee) return std::min(full, 0.0315f - x - (y < -0.03f ? 0.12f * (-0.03f - y) : 0.0f));
  return full;
}

Along along(Vector3 n, float way) {
  if (way == 0.0f) way = n.z >= 0.0f ? 1.0f : -1.0f;
  const float k = -1.0f / (way + n.z), m = n.x * n.y * k;
  return {{1.0f + way * n.x * n.x * k, way * m, -way * n.x}, {m, way + n.y * n.y * k, -n.y}, way};
}

uint16_t put(Geometry& g, Vector3 p, Vector3 n, Vector2 uv, float aux, int slot, const std::array<uint8_t, 4>& color,
             const std::array<uint8_t, 4>& bone, const std::array<uint8_t, 4>& weight, const std::array<Vector3, 3>& hold) {
  const auto at = static_cast<uint16_t>(g.vertexCount());
  g.pos.insert(g.pos.end(), {p.x, p.y, p.z});
  g.nrm.insert(g.nrm.end(), {n.x, n.y, n.z});
  g.uv.insert(g.uv.end(), {uv.x, uv.y});
  g.uv2.insert(g.uv2.end(), {aux, static_cast<float>(slot)});
  for (size_t k = 0; k < 4; ++k) g.skin.push_back(static_cast<float>(bone[k]) + static_cast<float>(weight[k]) / 255.0f * 0.998f);
  g.color.insert(g.color.end(), color.begin(), color.end());
  const Along s = along(n);
  auto fixed = [](float x) { return static_cast<int16_t>(std::lround(std::clamp(x * 256.0f, -32767.0f, 32767.0f))); };
  for (size_t k = 0; k < 3; ++k) g.fold.push_back(fixed(Vector3DotProduct(hold[k], s.first)));
  g.fold.push_back(s.way < 0.0f ? int16_t{-1} : int16_t{1});
  for (size_t k = 0; k < 3; ++k) g.fold.push_back(fixed(Vector3DotProduct(hold[k], s.second)));
  g.fold.push_back(0);
  return at;
}

int Geometry::bonesOf(size_t v, std::array<int, 4>& bone, std::array<float, 4>& weight) const {
  int n = 0;
  for (size_t k = 0; k < 4; ++k) {
    const float s = skin[v * 4 + k], b = std::floor(s), w = (s - b) / 0.998f;
    if (w < 1e-4f) continue;
    bone[static_cast<size_t>(n)] = static_cast<int>(b);
    weight[static_cast<size_t>(n++)] = w;
  }
  return n;
}

// ---------------------------------------------------------------------------
// One person's shape
// ---------------------------------------------------------------------------
namespace {

// The traits of a face and how much each varies from one person to the next
// (1: as far as the human goes).
struct Trait {
  Morph m;
  float spread;
  float least = -0.85f;  // (some, the other way, make no head of a human)
};
constexpr float kLidsUp = 0.20f;  // how far the lids are up at rest, as a part of a blink
constexpr Trait kTraits[] = {
    {mHeadWidth, 0.22f},     {mHeadHeight, 0.18f},    {mHeadDepth, 0.22f},      {mNape, 0.30f},           {mFaceFat, 0.20f},
    {mForeheadHeight, 0.22f, -0.08f}, {mTemples, 0.30f}, {mForeheadRound, 0.20f, 0.0f}, {mEyeSize, 0.20f},        {mEyeOpen, 0.24f},
    {mNoseWidth, 0.26f},     {mNoseLength, 0.26f},    {mNoseDepth, 0.28f},      {mNoseHump, 0.34f},       {mNostrils, 0.26f},
    {mNoseBridge, 0.30f},    {mNoseVolume, 0.24f},    {mNoseTipWidth, 0.28f},   {mMouthWidth, 0.28f},     {mUpperLip, 0.24f},
    {mLowerLip, 0.24f},      {mUpperLipHeight, 0.22f}, {mLowerLipHeight, 0.22f}, {mCupidsBow, 0.30f},     {mPhiltrum, 0.30f},
    {mJawBones, 0.34f},      {mChinWidth, 0.30f},     {mChinHeight, 0.28f},     {mChinForward, 0.28f},    {mJawDrop, 0.22f},
    {mChinCleft, 0.30f},     {mUnderbite, 0.14f},     {mCheekBones, 0.34f},     {mCheekVolume, 0.26f},    {mCheekInner, 0.26f},
    {mEarSize, 0.30f},       {mEarWing, 0.30f},       {mEarLobe, 0.30f},        {mNeckWidth, 0.18f},      {mNeckDepth, 0.18f},
    {mForeheadSlope, 0.24f, -0.15f}, {mBrowRidge, 0.30f},     {mBrowHeight, 0.24f},     {mBrowAngle, 0.28f},      {mEyeTilt, 0.26f},
    {mEyeInner, 0.24f},      {mEyeFold, 0.28f},       {mEyeSpacing, 0.24f},     {mEyeDepth, 0.26f},       {mNoseTip, 0.30f},
    {mNoseCurve, 0.30f},     {mNoseHeight, 0.20f},    {mMouthHeight, 0.20f},    {mMouthCorners, 0.24f},   {mLaughLines, 0.24f},
};

}  // namespace

Physique physiqueOf(const Appearance& look, const Person& who, uint32_t seed) {
  Physique b;
  auto& m = b.morph;
  auto n = [seed](int what) { return normalOf(seed, 1000 + what); };
  auto even = [seed](int what) { return evenOf(seed, 2000 + what); };
  auto add = [&m](Morph k, float x) { m[static_cast<size_t>(k)] += x; };

  // --- the face: traits of his own, three of them stronger than the rest
  for (size_t i = 0; i < std::size(kTraits); ++i) add(kTraits[i].m, 0.78f * kTraits[i].spread * normalOf(seed, static_cast<int>(i)));
  for (int k = 0; k < 3; ++k) {
    const Trait& t = kTraits[std::min(std::size(kTraits) - 1, static_cast<size_t>(even(k) * static_cast<float>(std::size(kTraits))))];
    add(t.m, (even(10 + k) < 0.5f ? -1.0f : 1.0f) * 1.3f * t.spread);
  }
  for (int k = 0; k < 7; ++k)  // (its outline: a little of two or three of them)
    add(static_cast<Morph>(mOval + k), std::max(0.0f, 0.5f * even(20 + k) - 0.22f));
  add(mEyeOpen, 0.36f), add(mMouthCorners, 0.28f), add(mForeheadRound, 0.10f);  // (awake, not sad, a round skull)
  // where his people come from: the skin tone tells most of it
  const float dark = static_cast<float>(look.skin) / static_cast<float>(kSkinToneCount - 1);
  float african = ease(0.38f, 0.86f, dark + 0.07f * n(0)), asian = 0.08f + 0.10f * even(30);
  if (look.skin >= 1 && look.skin <= 5 && even(31) < 0.17f) asian = 0.6f + 0.35f * even(32);
  asian *= 1.0f - african;
  african = std::max(african, 0.06f * even(33));
  add(mAfrican, african), add(mAsian, asian), add(mEuropean, std::max(0.0f, 1.0f - african - asian));
  add(mEpicanthus, 0.7f * std::max(0.0f, asian - 0.3f));
  // what the editor asks for
  switch (std::clamp(look.faceShape, 0, 3)) {
    case 0: add(mOval, 0.45f); break;
    case 1: add(mRound, 0.55f), add(mFaceFat, 0.16f), add(mHeadWidth, 0.14f); break;
    case 2: add(mSquare, 0.45f), add(mJawBones, 0.30f), add(mChinWidth, 0.30f), add(mForeheadRound, 0.12f); break;
    default: add(mRectangular, 0.45f), add(mHeadHeight, 0.28f), add(mHeadWidth, -0.18f), add(mChinHeight, 0.2f); break;
  }
  switch (std::clamp(look.eyes, 0, 3)) {
    case 1: add(mEyeOpen, -0.50f), add(mEyeSize, -0.12f), add(mEyeFold, 0.25f); break;   // narrow
    case 2: add(mEyeSize, 0.38f), add(mEyeOpen, 0.36f); break;                            // large
    case 3: add(mEyeTilt, -0.45f), add(mEyeFold, 0.40f), add(mEyeInner, 0.12f); break;    // drooping
    default: break;
  }
  switch (std::clamp(look.brows, 0, 3)) {
    case 1: add(mBrowHeight, 0.10f); break;                               // long
    case 2: add(mBrowAngle, 0.40f), add(mBrowHeight, 0.30f); break;       // arched
    case 3: add(mBrowRidge, 0.35f), add(mBrowHeight, -0.15f); break;      // thick
    default: add(mBrowAngle, -0.20f); break;
  }
  const float nose = static_cast<float>(std::clamp(look.nose, 0, 2) - 1);
  add(mNoseWidth, 0.28f * nose), add(mNoseLength, 0.24f * nose), add(mNoseDepth, 0.30f * nose), add(mNoseVolume, 0.18f * nose);
  switch (std::clamp(look.mouth, 0, 3)) {
    case 1: add(mMouthWidth, 0.50f); break;                               // wide
    case 2: add(mMouthWidth, -0.50f); break;                              // small
    case 3: add(mUpperLip, 0.45f), add(mLowerLip, 0.45f), add(mUpperLipHeight, 0.25f), add(mLowerLipHeight, 0.25f); break;  // full lips
    default: break;
  }

  // --- the body
  const float build = std::clamp(look.build, 0.85f, 1.18f) - 1.0f;
  const float strength = std::clamp(who.strength, 0.0f, 1.0f) - 0.5f, pace = std::clamp(who.pace, 0.0f, 1.0f) - 0.5f;
  b.age = std::clamp(who.age, 15, 80);
  const float years = static_cast<float>(b.age);
  const float muscle = 3.2f * build + 0.9f * strength + 0.22f * n(1) - 0.012f * std::max(0.0f, years - 34.0f);
  const float fat = 1.7f * build - 0.45f * pace + 0.20f * n(2) + 0.012f * std::max(0.0f, years - 33.0f);
  add(mStrong, std::clamp(muscle, 0.0f, 1.0f)), add(mSlight, std::clamp(-0.9f * muscle, 0.0f, 0.9f));
  add(mHeavy, std::clamp(0.8f * fat, 0.0f, 0.5f)), add(mLean, std::clamp(-1.1f * fat, 0.0f, 0.95f));
  add(mVShape, 0.30f * n(3) + 0.35f * muscle), add(mChest, 0.28f * n(4) + 0.3f * muscle);
  add(mArmMuscle, 0.30f * n(5) + 0.45f * muscle), add(mLegMuscle, 0.34f * n(6) + 0.25f * muscle + 0.2f * strength);
  add(mNeckWidth, 0.35f * std::clamp(muscle, -0.6f, 0.9f)), add(mFaceFat, 0.45f * std::clamp(fat, -0.6f, 0.8f));
  add(mDoubleChin, 0.6f * std::max(0.0f, fat - 0.25f)), add(mCheekInner, 0.25f * std::min(0.0f, fat));
  add(mOlder, ease(27.0f, 78.0f, years));
  add(mEyeBags, 0.28f * n(7) + 0.4f * ease(30.0f, 60.0f, years)), add(mLaughLines, 0.35f * ease(28.0f, 55.0f, years));

  // --- lengths
  const float tall = static_cast<float>(std::clamp(who.heightCm > 0 ? who.heightCm : 178, 155, 208)) / 180.0f;
  b.trunk = std::clamp(1.0f + 0.014f * n(8), 0.97f, 1.03f);
  b.arms = std::clamp(1.0f + 0.020f * n(9) + (who.keeper ? 0.012f : 0.0f), 0.95f, 1.06f);
  b.shoulders = std::clamp(1.0f + 0.62f * build + 0.022f * n(10) + 0.03f * strength, 0.90f, 1.12f);
  // (the heads of tall and short men differ much less than their bodies)
  b.head = std::clamp(std::pow(tall, -0.5f) * (1.0f + 0.010f * n(11)), 0.93f, 1.08f);

  for (const Trait& t : kTraits) m[static_cast<size_t>(t.m)] = std::max(m[static_cast<size_t>(t.m)], t.least);
  for (int k = 0; k < mMouthOpen; ++k) {
    const bool oneWay = k <= mOlder || k >= mOval;
    m[static_cast<size_t>(k)] = std::clamp(m[static_cast<size_t>(k)], oneWay ? 0.0f : -0.85f, k <= mAsian || !oneWay ? (oneWay ? 1.0f : 0.85f) : 0.95f);
  }
  // his face at rest: the human of the file has his eyes half closed
  m[mBlink] = -kLidsUp, m[mSmile] = 0.12f + 0.03f * n(12);
  return b;
}

// ---------------------------------------------------------------------------
// The clothes
// ---------------------------------------------------------------------------
namespace {

constexpr Part kPlayerParts[] = {Part::Arms, Part::Hands, Part::Legs, Part::Socks, Part::Boots, Part::Shirt, Part::Shorts};
constexpr Part kKeeperParts[] = {Part::Hands, Part::Legs, Part::Socks, Part::Boots, Part::Top, Part::Shorts};
constexpr Part kSuitParts[] = {Part::Hands, Part::Boots, Part::Top, Part::Trousers};

std::vector<Part> partsOf(Outfit outfit) {
  std::vector<Part> parts{Part::Head, Part::Eyes, Part::Mouth};
  switch (outfit) {
    case Outfit::Keeper: parts.insert(parts.end(), std::begin(kKeeperParts), std::end(kKeeperParts)); break;
    case Outfit::Suit: parts.insert(parts.end(), std::begin(kSuitParts), std::end(kSuitParts)); break;
    default: parts.insert(parts.end(), std::begin(kPlayerParts), std::end(kPlayerParts)); break;
  }
  return parts;
}

// The box round some points (`at`: where each is).
BoundingBox boxRound(const std::vector<uint16_t>& points, const std::vector<Vector3>& at) {
  BoundingBox b{at[points.front()], at[points.front()]};
  for (uint16_t k : points) b.min = Vector3Min(b.min, at[k]), b.max = Vector3Max(b.max, at[k]);
  return b;
}

// Points that one bone holds more than any other, halved until each patch of
// them is small.
void addPatches(Touch& t, const std::vector<uint16_t>& points) {
  constexpr float kAcross = 0.09f;  // m
  const BoundingBox box = boxRound(points, t.at);
  const Vector3 size = Vector3Subtract(box.max, box.min), middle = Vector3Scale(Vector3Add(box.min, box.max), 0.5f);
  if (std::max({size.x, size.y, size.z}) <= kAcross) {
    std::set<uint8_t> bones;
    for (uint16_t k : points) {
      t.patch[k] = static_cast<uint16_t>(t.patches.size());
      for (size_t c = 0; c < 4; ++c)
        if (t.weight[k][c] > 0.0f) bones.insert(t.bone[k][c]);
    }
    t.patches.push_back({{bones.begin(), bones.end()}, points});
    return;
  }
  std::array<std::vector<uint16_t>, 2> half;
  for (uint16_t k : points) {
    const Vector3 p = t.at[k];
    const bool past = size.x >= size.y && size.x >= size.z ? p.x > middle.x : size.y >= size.z ? p.y > middle.y : p.z > middle.z;
    half[past ? 1 : 0].push_back(k);
  }
  for (const std::vector<uint16_t>& h : half) addPatches(t, h);
}

// `at`: where the points of `t` are on somebody.
std::vector<Ball> ballsRound(const Touch& t, const std::vector<Vector3>& at) {
  std::vector<Ball> balls;
  for (const Touch::Patch& p : t.patches) {
    const BoundingBox box = boxRound(p.points, at);
    Ball b{Vector3Scale(Vector3Add(box.min, box.max), 0.5f), 0.0f};
    for (uint16_t k : p.points) b.radius = std::max(b.radius, Vector3Distance(at[k], b.middle));
    balls.push_back(b);
  }
  return balls;
}

Touch gather(Outfit outfit) {
  Touch t;
  const Asset* a = asset();
  if (!a) return t;
  for (Part p : partsOf(outfit)) {
    const Asset::Range v = a->piece(p).vertices;
    for (uint16_t k : a->touch) {
      if (k < v.first || k >= v.first + v.count) continue;
      std::array<float, 4> w{};
      for (size_t c = 0; c < 4; ++c) w[c] = static_cast<float>(a->weight[k][c]) / 255.0f;
      t.vertex.push_back(k), t.at.push_back(a->pos[k]), t.bone.push_back(a->bone[k]), t.weight.push_back(w);
      t.gives.push_back(givesWay(p == Part::Shirt || p == Part::Top, a->pos[k]));
    }
  }
  std::map<uint8_t, std::vector<uint16_t>> held;
  for (size_t k = 0; k < t.at.size(); ++k) {
    size_t most = 0;
    for (size_t c = 1; c < 4; ++c)
      if (t.weight[k][c] > t.weight[k][most]) most = c;
    held[t.bone[k][most]].push_back(static_cast<uint16_t>(k));
  }
  t.patch.resize(t.at.size());
  for (const auto& [bone, points] : held) addPatches(t, points);
  t.balls = ballsRound(t, t.at);
  return t;
}

}  // namespace

const Touch& touchOf(Outfit outfit) {
  static const std::array<Touch, kOutfits> all{gather(Outfit::Player), gather(Outfit::Keeper), gather(Outfit::Suit)};
  return all[static_cast<size_t>(outfit)];
}

// ---------------------------------------------------------------------------
// The mold
// ---------------------------------------------------------------------------
namespace {

void shift(const Asset& a, Morph m, float w, const std::array<bool, kParts>& worn, std::vector<Vector3>& P) {
  for (const Asset::Shift& s : a.morphs[static_cast<size_t>(m)]) {
    if (!worn[static_cast<size_t>(s.piece)]) continue;
    const float k = w * s.scale;
    const size_t n = s.at.size();
    Vector3* p = &P[static_cast<size_t>(a.pieces[static_cast<size_t>(s.piece)].vertices.first)];
    for (size_t i = 0; i < n; ++i) {
      Vector3& v = p[s.at[i]];
      v.x += k * s.d[i], v.y += k * s.d[n + i], v.z += k * s.d[2 * n + i];
    }
  }
}

}  // namespace

// Where a palm pressed on him, `towards` there from the `middle` of that part
// of him, comes to rest: on the material `on`; what covers it (the hair of
// his head) gives way to half its depth.
Rest underPalm(const Geometry& g, Vector3 middle, Vector3 towards, int on = kSlotFace, int cover = kSlotHair) {
  Rest r;
  r.out = Vector3Normalize(towards), r.at = Vector3Add(middle, Vector3Scale(r.out, on == kSlotFace ? 0.09f : 0.12f));
  for (int it = 0; it < 4; ++it) {
    // (the skin round there, and the way out of it)
    Vector3 out{};
    float skin = -1.0f, hair = -1.0f;
    for (size_t v = 0; v < g.vertexCount(); ++v) {
      const int slot = g.slotOf(v);
      if (slot != on && slot != cover) continue;
      const Vector3 d = Vector3Subtract(g.at(v), r.at);
      const float up = Vector3DotProduct(d, r.out), aside = Vector3Length(Vector3Subtract(d, Vector3Scale(r.out, up)));
      if (up < -0.06f || aside > 0.045f) continue;
      if (slot == on) out = Vector3Add(out, {g.nrm[v * 3], g.nrm[v * 3 + 1], g.nrm[v * 3 + 2]});
      if (aside < 0.025f) (slot == on ? skin : hair) = std::max(slot == on ? skin : hair, up);
    }
    if (skin <= -1.0f) break;
    r.at = Vector3Add(r.at, Vector3Scale(r.out, skin + 0.5f * std::max(0.0f, hair - skin)));
    if (it < 3) r.at = Vector3Subtract(r.at, Vector3Scale(r.out, 0.5f * std::max(0.0f, hair - skin))), r.out = Vector3Normalize(out);
  }
  return r;
}

bool buildMold(const Physique& body, const Appearance& look, Outfit outfit, uint32_t seed, Mold& out, int levels) {
  out = Mold{};
  const Asset* file = asset();
  if (!file) return false;
  const Asset& a = *file;
  const std::vector<Part> parts = partsOf(outfit);
  std::array<bool, kParts> worn{};
  for (Part p : parts) worn[static_cast<size_t>(p)] = true;

  Shape s{a, a.pos, {}};
  for (int m = 0; m < mGlove; ++m)
    if (std::fabs(body.morph[static_cast<size_t>(m)]) > 1e-3f) shift(a, static_cast<Morph>(m), body.morph[static_cast<size_t>(m)], worn, s.pos);
  if (outfit == Outfit::Keeper) shift(a, mGlove, 1.0f, worn, s.pos);
  if (outfit == Outfit::Suit) {
    // shoes: no studs, the sole on the ground
    const Asset::Range v = a.piece(Part::Boots).vertices;
    float sole = 1.0f;
    for (int i = v.first; i < v.first + v.count; ++i)
      if (a.color[static_cast<size_t>(i)][1] < 10) sole = std::min(sole, s.pos[static_cast<size_t>(i)].y);
    for (int i = v.first; i < v.first + v.count; ++i) {
      Vector3& p = s.pos[static_cast<size_t>(i)];
      p.y -= sole * (1.0f - ease(sole + 0.010f, 0.060f, p.y));
    }
  }
  // the normals: those of the file (made from finer clothes than these)
  // turned as much as the surface turned
  const std::vector<Vector3> now = normalsOf(a, s.pos, worn);
  s.nrm = a.nrm;
  for (Part p : parts) {
    const Asset::Range v = a.piece(p).vertices;
    for (int i = v.first; i < v.first + v.count; ++i) {
      const size_t k = static_cast<size_t>(i);
      s.nrm[k] = Vector3Normalize(Vector3Add(a.nrm[k], Vector3Subtract(now[k], a.own[k])));
    }
  }

  for (int l = 0; l < std::clamp(levels, 1, kLevels); ++l) {
    Geometry& g = out.level[static_cast<size_t>(l)];
    for (Part part : parts) {
      const Asset::Piece& p = a.piece(part);
      const int base = static_cast<int>(g.vertexCount()), used = p.used[static_cast<size_t>(l)];
      for (int i = 0; i < used; ++i) {
        const size_t k = static_cast<size_t>(p.vertices.first + i);
        const int slot = part == Part::Hands && outfit == Outfit::Keeper ? static_cast<int>(kSlotGloves) : a.slot[k];
        put(g, s.pos[k], s.nrm[k], a.uv[k], a.aux[k], slot, a.color[k], a.bone[k], a.weight[k], a.hold[k]);
      }
      const Asset::Range r = p.indices[static_cast<size_t>(l)];
      for (int i = r.first; i < r.first + r.count; i += 3) {
        const uint16_t* t = &a.index[static_cast<size_t>(i)];
        if (part == Part::Boots && outfit == Outfit::Suit && a.color[t[0]][1] > 127 && a.color[t[1]][1] > 127 && a.color[t[2]][1] > 127) continue;
        for (int c = 0; c < 3; ++c) g.idx.push_back(static_cast<uint16_t>(base + t[c] - p.vertices.first));
      }
      if (part == Part::Mouth) {
        if (l == 0) out.faceVertices = out.beardFirst = static_cast<int>(g.vertexCount());
        std::vector<Rooted> roots = addBeard(s, look, l, g);
        if (l == 0) out.beard = std::move(roots);
        addHair(s, look, seed, body.age, l, g);
      }
    }
  }
  // the balls of his eyes (through the points of them the head shows)
  const Asset::Range e = a.piece(Part::Eyes).vertices;
  for (int side = 0; side < 2; ++side) {
    double m[4][5] = {};  // x² + y² + z² = ax + by + cz + d, by least squares
    for (int i = e.first; i < e.first + e.count; ++i) {
      if ((a.pos[static_cast<size_t>(i)].x > 0.0f) != (side == 0)) continue;
      const Vector3 p = Vector3Subtract(s.pos[static_cast<size_t>(i)], a.eye);  // (small numbers)
      const double row[5] = {p.x, p.y, p.z, 1.0, static_cast<double>(p.x) * p.x + static_cast<double>(p.y) * p.y + static_cast<double>(p.z) * p.z};
      for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 5; ++c) m[r][c] += row[r] * row[c];
    }
    for (int k = 0; k < 4; ++k) {
      int best = k;
      for (int r = k + 1; r < 4; ++r)
        if (std::fabs(m[r][k]) > std::fabs(m[best][k])) best = r;
      std::swap(m[k], m[best]);
      if (std::fabs(m[k][k]) < 1e-18) return false;
      for (int r = 0; r < 4; ++r) {
        if (r == k) continue;
        const double f = m[r][k] / m[k][k];
        for (int c = k; c < 5; ++c) m[r][c] -= f * m[k][c];
      }
    }
    double q[4];
    for (int k = 0; k < 4; ++k) q[k] = m[k][4] / m[k][k];
    const Vector3 c{static_cast<float>(0.5 * q[0]), static_cast<float>(0.5 * q[1]), static_cast<float>(0.5 * q[2])};
    out.eye[static_cast<size_t>(side)] = Vector3Add(c, a.eye);
    out.eyeRadius[static_cast<size_t>(side)] = std::sqrt(std::max(0.0f, static_cast<float>(q[3]) + Vector3DotProduct(c, c)));
  }
  // places of his head
  const Asset::Range v = a.piece(Part::Head).vertices;
  out.crown = {0.0f, -1.0f, 0.0f}, out.chin = {0.0f, 9.0f, 0.0f};
  float best = 1e9f;
  const Vector3 mouth{0.0f, a.eye.y - 0.0732f, 0.142f};
  for (int i = v.first; i < v.first + v.count; ++i) {
    const Vector3 p = s.pos[static_cast<size_t>(i)], b = a.pos[static_cast<size_t>(i)];
    if (p.y > out.crown.y) out.crown = p;
    if (b.z > 0.115f && std::fabs(b.x) < 0.01f && p.y < out.chin.y) out.chin = p;
    const float d = Vector3Distance(b, mouth);
    if (d < best) best = d, out.lips = p;
  }
  constexpr Vector3 kSkull{0.0f, 1.690f, 0.025f};
  out.headTop = underPalm(out.level[0], kSkull, {0.85f, 0.52f, 0.0f}), out.headBack = underPalm(out.level[0], kSkull, {0.35f, 0.20f, -0.90f});
  out.backHigh = underPalm(out.level[0], {0.132f, 1.393f, 0.0f}, {0.0f, 0.0f, -1.0f}, kSlotShirt, -1);
  out.backLow = underPalm(out.level[0], {0.041f, 1.129f, 0.0f}, {0.0f, 0.0f, -1.0f}, kSlotShirt, -1);
  constexpr Vector3 kFront[kFronts]{{0.030f, 1.355f, 0.0f}, {0.088f, 1.335f, 0.0f}, {0.100f, 1.215f, 0.0f}, {0.105f, 1.060f, 0.0f}, {0.075f, 1.405f, 0.0f}};
  for (size_t k = 0; k < out.front.size(); ++k) out.front[k] = underPalm(out.level[0], kFront[k], {0.0f, 0.0f, 1.0f}, kSlotShirt, -1);
  // ... and of his body
  for (uint16_t k : touchOf(outfit).vertex) out.touch.push_back(s.pos[k]);
  out.balls = ballsRound(touchOf(outfit), out.touch);
  const Asset::Range c = a.piece(outfit == Outfit::Player ? Part::Shirt : Part::Top).vertices;
  for (int i = c.first; i < c.first + c.count; ++i) {
    const size_t k = static_cast<size_t>(i);
    const Vector3 p = s.pos[k];
    if (a.color[k][2] > 110) continue;  // (the sleeves)
    if (p.y > 0.98f && p.y < 1.10f) out.waist = std::max(out.waist, std::fabs(p.x));
    if (p.y > 1.24f && p.y < 1.30f && std::fabs(p.x) < 0.035f) out.chest = std::max(out.chest, p.z);
    if (p.y < 0.98f && std::fabs(p.x) > 0.04f && std::fabs(p.x) < 0.13f) out.lap = std::max(out.lap, p.z), out.seat = std::max(out.seat, -p.z);
  }
  return true;
}

void applyExpression(const Mold& mold, const Expression& e, std::vector<float>& pos, std::vector<float>& nrm) {
  const Geometry& g = mold.level[0];
  const size_t face = static_cast<size_t>(mold.faceVertices), all = face + mold.beard.size();
  pos.assign(g.pos.begin(), g.pos.begin() + static_cast<std::ptrdiff_t>(all * 3));
  nrm.assign(g.nrm.begin(), g.nrm.begin() + static_cast<std::ptrdiff_t>(all * 3));
  const Asset* file = asset();
  if (!file || face == 0) return;
  const Asset& a = *file;
  // (the head, the eyes and the mouth: the first pieces of the level)
  constexpr Part kFace[] = {Part::Head, Part::Eyes, Part::Mouth};
  std::array<size_t, 3> first{};
  for (size_t k = 1; k < 3; ++k) first[k] = first[k - 1] + static_cast<size_t>(a.piece(kFace[k - 1]).used[0]);
  bool any = false;
  for (int m = 0; m < kExpressions; ++m) {
    const float w = std::clamp(e.w[static_cast<size_t>(m)], 0.0f, 1.0f) * (mMouthOpen + m == mBlink ? 1.0f + kLidsUp : 1.0f);
    if (w < 1e-3f) continue;
    for (const Asset::Shift& s : a.morphs[static_cast<size_t>(mMouthOpen + m)]) {
      if (s.piece > static_cast<int>(Part::Mouth)) continue;
      const size_t n = s.at.size(), base = first[static_cast<size_t>(s.piece)];
      const size_t used = static_cast<size_t>(a.pieces[static_cast<size_t>(s.piece)].used[0]);
      for (size_t i = 0; i < n; ++i) {
        if (s.at[i] >= used) continue;
        float* p = &pos[(base + s.at[i]) * 3];
        for (size_t c = 0; c < 3; ++c) p[c] += w * s.scale * s.d[c * n + i];
      }
      any = true;
    }
  }
  if (!any) return;
  // the lids close over the eyeballs, not through them
  if (e[mBlink] > 0.02f)
    for (const Asset::Shift& s : a.morphs[mBlink]) {
      if (s.piece != static_cast<int>(Part::Head)) continue;
      const size_t used = static_cast<size_t>(a.piece(Part::Head).used[0]);
      for (uint16_t i : s.at) {
        if (i >= used) continue;
        float* p = &pos[size_t{i} * 3];
        const size_t side = p[0] > 0.0f ? 0 : 1;
        const Vector3 c = mold.eye[side], d = Vector3Subtract({p[0], p[1], p[2]}, c);
        const float far = Vector3Length(d), least = mold.eyeRadius[side] + 0.0008f;
        if (far >= least || far < 0.5f * least || d.z < 0.2f * least) continue;
        p[0] = c.x + d.x * least / far, p[1] = c.y + d.y * least / far, p[2] = c.z + d.z * least / far;
      }
    }
  // the normals turn as much as the surface does
  const Asset::Range v = a.piece(Part::Head).vertices, r = a.piece(Part::Head).indices[0];
  const size_t head = static_cast<size_t>(a.piece(Part::Head).used[0]);
  auto surface = [&](const std::vector<float>& P) {
    std::vector<Vector3> N(head, Vector3{});
    auto at = [&P](size_t i) { return Vector3{P[i * 3], P[i * 3 + 1], P[i * 3 + 2]}; };
    for (int i = r.first; i < r.first + r.count; i += 3) {
      size_t t[3];
      for (int c = 0; c < 3; ++c) t[c] = static_cast<size_t>(a.index[static_cast<size_t>(i + c)] - v.first);
      const Vector3 n = Vector3CrossProduct(Vector3Subtract(at(t[1]), at(t[0])), Vector3Subtract(at(t[2]), at(t[0])));
      for (size_t c : t) {
        Vector3& s = N[static_cast<size_t>(a.weld[static_cast<size_t>(v.first) + c] - v.first)];
        s = Vector3Add(s, n);
      }
    }
    for (size_t i = 0; i < head; ++i) {
      const size_t w = static_cast<size_t>(a.weld[static_cast<size_t>(v.first) + i] - v.first);
      N[i] = w == i ? Vector3Normalize(N[i]) : N[w];
    }
    return N;
  };
  const std::vector<Vector3> before = surface(g.pos), after = surface(pos);
  for (size_t i = 0; i < head; ++i) {
    Vector3 n{nrm[i * 3], nrm[i * 3 + 1], nrm[i * 3 + 2]};
    n = Vector3Normalize(Vector3Add(n, Vector3Subtract(after[i], before[i])));
    nrm[i * 3] = n.x, nrm[i * 3 + 1] = n.y, nrm[i * 3 + 2] = n.z;
  }
  // a closing lid is a sheet over the eyeball, folded back at its edge: it
  // faces the way the eyeball does there, not half way round the fold
  if (e[mBlink] > 0.02f)
    for (const Asset::Shift& s : a.morphs[mBlink]) {
      if (s.piece != static_cast<int>(Part::Head)) continue;
      const size_t count = s.at.size();
      for (size_t i = 0; i < count; ++i) {
        const size_t v3 = size_t{s.at[i]} * 3;
        if (s.at[i] >= head) continue;
        const Vector3 went = Vector3Scale({static_cast<float>(s.d[i]), static_cast<float>(s.d[count + i]), static_cast<float>(s.d[2 * count + i])}, s.scale * e[mBlink]);
        const float lid = ease(0.0012f, 0.0060f, Vector3Length(went));
        if (lid <= 0.0f) continue;
        const Vector3 p{pos[v3], pos[v3 + 1], pos[v3 + 2]}, out = Vector3Normalize(Vector3Subtract(p, mold.eye[p.x > 0.0f ? 0 : 1]));
        const Vector3 n = Vector3Normalize(Vector3Lerp({nrm[v3], nrm[v3 + 1], nrm[v3 + 2]}, out, lid));
        nrm[v3] = n.x, nrm[v3 + 1] = n.y, nrm[v3 + 2] = n.z;
      }
    }
  for (size_t k = 0; k < mold.beard.size(); ++k) {
    const Rooted& b = mold.beard[k];
    Vector3 p = b.off, n{};
    for (size_t c = 0; c < 3; ++c) {
      const float* q = &pos[size_t{b.at[c]} * 3];
      const float* m = &nrm[size_t{b.at[c]} * 3];
      p.x += b.w[c] * q[0], p.y += b.w[c] * q[1], p.z += b.w[c] * q[2];
      n.x += b.w[c] * m[0], n.y += b.w[c] * m[1], n.z += b.w[c] * m[2];
    }
    n = Vector3Normalize(n);
    float* q = &pos[(face + k) * 3];
    float* m = &nrm[(face + k) * 3];
    q[0] = p.x, q[1] = p.y, q[2] = p.z;
    m[0] = n.x, m[1] = n.y, m[2] = n.z;
  }
}

}  // namespace rsf::render::figure
