#include "render/StadiumModel.hpp"

#include <algorithm>
#include <cmath>

#include "core/Paths.hpp"
#include "render/ModelFile.hpp"
#include "render/SignArt.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

constexpr float kLineX = 52.5f, kLineZ = 34.0f;
constexpr float kBoardX = 57.0f, kBoardZ = kBoardLineZ, kBoardH = 0.9f;
constexpr float kRowDepth = 0.8f;
constexpr float kSeatPitch = 0.55f;

struct TierDef {
  int rows;
  float riser;
};
struct TierGeo {
  float r0, y0, riser;
  int rows;
  float rEnd() const { return r0 + rows * kRowDepth; }
  float yEnd() const { return y0 + rows * riser; }
};

std::vector<TierGeo> tiersFor(int size) {
  std::vector<TierDef> defs;
  if (size <= 0) defs = {{14, 0.36f}};
  else if (size == 1) defs = {{16, 0.38f}, {12, 0.48f}};
  else defs = {{18, 0.38f}, {14, 0.48f}, {12, 0.56f}};
  std::vector<TierGeo> out;
  float r = 0.0f, y = 1.2f;
  for (size_t i = 0; i < defs.size(); ++i) {
    if (i > 0) {
      r = out.back().rEnd() + 1.6f;
      y = out.back().yEnd() + 3.2f;  // room for banners above the heads of the last row
    }
    out.push_back({r, y, defs[i].riser, defs[i].rows});
  }
  return out;
}

Color rgb(Rgb c, unsigned char a = 255) { return Color{c.r, c.g, c.b, a}; }
Color shadeC(Rgb c, float k) { return rgb(shade(c, k)); }

// A run of the stand ring: straight (a -> b, outward normal n) or a corner arc.
struct Run {
  bool arc = false;
  Vector3 a{}, b{}, n{};
  Vector3 c{};
  float th0 = 0, th1 = 0;
  int section = 0;
  int segments = 1;
  Vector3 point(float r, float t) const {
    if (!arc) return Vector3Add(Vector3Lerp(a, b, t), Vector3Scale(n, r));
    float th = th0 + (th1 - th0) * t;
    return {c.x + r * std::cos(th), 0.0f, c.z + r * std::sin(th)};
  }
  Vector3 normal(float t) const {
    if (!arc) return n;
    float th = th0 + (th1 - th0) * t;
    return {std::cos(th), 0.0f, std::sin(th)};
  }
  float length(float r) const {
    if (!arc) return Vector3Distance(a, b);
    return std::fabs(th1 - th0) * std::max(r, 0.01f);
  }
};

// Quad with the winding chosen so its face points towards `want` (uv keeps
// its orientation: p0 uv0, p1 (uv1.x,uv0.y), p2 uv1, p3 (uv0.x,uv1.y)).
void quadToward(gfx::MeshBuilder& b, Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, Vector3 want, Color col, Vector2 uv0,
                Vector2 uv1, Vector2 uv2 = {0, 0}) {
  Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(p1, p0), Vector3Subtract(p3, p0)));
  bool flip = Vector3DotProduct(n, want) < 0.0f;
  if (flip) n = Vector3Negate(n);
  uint16_t i0 = b.vertex(p0, n, {uv0.x, uv0.y}, col, uv2);
  uint16_t i1 = b.vertex(p1, n, {uv1.x, uv0.y}, col, uv2);
  uint16_t i2 = b.vertex(p2, n, {uv1.x, uv1.y}, col, uv2);
  uint16_t i3 = b.vertex(p3, n, {uv0.x, uv1.y}, col, uv2);
  if (flip) b.quadIdx(i0, i3, i2, i1);
  else b.quadIdx(i0, i1, i2, i3);
}

// Heights above the last row (yTop) of the back wall, open or under a roof,
// and of the roof (back edge, front edge, top of the trusses on it).
constexpr float kWallAboveOpen = 2.2f, kWallAboveRoofed = 4.0f;
constexpr float kRoofBackAbove = 4.0f, kRoofFrontAbove = 6.2f, kRoofTopAbove = 7.0f;

bool roofOver(const StadiumSpec& spec, int section) {
  bool longStand = section == kFar || section == kNear;
  return spec.roof == 2 || (spec.roof == 1 && longStand);
}

// The ring of stands around the pitch: straight runs along the lines and,
// with closed corners, arcs between them (each in its own section).
std::vector<Run> standRuns(const StadiumSpec& spec, int arcSeg) {
  const float D = spec.distance;
  const float X0 = kLineX + D, Z0 = kLineZ + D;
  std::vector<Run> runs;
  if (spec.closedCorners) {
    runs.push_back({false, {-X0, 0, -Z0}, {X0, 0, -Z0}, {0, 0, -1}, {}, 0, 0, kFar, 1});
    runs.push_back({true, {}, {}, {}, {X0, 0, -Z0}, -PI / 2, 0.0f, kCornerFR, arcSeg});
    runs.push_back({false, {X0, 0, -Z0}, {X0, 0, Z0}, {1, 0, 0}, {}, 0, 0, kRight, 1});
    runs.push_back({true, {}, {}, {}, {X0, 0, Z0}, 0.0f, PI / 2, kCornerNR, arcSeg});
    runs.push_back({false, {X0, 0, Z0}, {-X0, 0, Z0}, {0, 0, 1}, {}, 0, 0, kNear, 1});
    runs.push_back({true, {}, {}, {}, {-X0, 0, Z0}, PI / 2, PI, kCornerNL, arcSeg});
    runs.push_back({false, {-X0, 0, Z0}, {-X0, 0, -Z0}, {-1, 0, 0}, {}, 0, 0, kLeft, 1});
    runs.push_back({true, {}, {}, {}, {-X0, 0, -Z0}, PI, 1.5f * PI, kCornerFL, arcSeg});
  } else {
    const float X1 = kLineX + 2.0f, Z1 = kLineZ - 3.0f;
    runs.push_back({false, {-X1, 0, -Z0}, {X1, 0, -Z0}, {0, 0, -1}, {}, 0, 0, kFar, 1});
    runs.push_back({false, {X0, 0, -Z1}, {X0, 0, Z1}, {1, 0, 0}, {}, 0, 0, kRight, 1});
    runs.push_back({false, {X1, 0, Z0}, {-X1, 0, Z0}, {0, 0, 1}, {}, 0, 0, kNear, 1});
    runs.push_back({false, {-X0, 0, Z1}, {-X0, 0, -Z1}, {-1, 0, 0}, {}, 0, 0, kLeft, 1});
  }
  return runs;
}

Image seatImage() {
  const int S = 64;
  Image img = GenImageColor(S, S, BLANK);
  Color* px = static_cast<Color*>(img.data);
  for (int y = 0; y < S; ++y)
    for (int x = 0; x < S; ++x) {
      float dx = std::max(std::fabs(x + 0.5f - 32.0f) - 20.0f, 0.0f);
      float dy = std::max(std::fabs(y + 0.5f - 32.0f) - 22.0f, 0.0f);
      float d = std::sqrt(dx * dx + dy * dy);
      float a = std::clamp(6.0f - d, 0.0f, 1.0f);
      float shadeV = 0.82f + 0.18f * (1.0f - std::fabs(y - 32.0f) / 32.0f);
      auto v = static_cast<unsigned char>(255 * shadeV);
      px[y * S + x] = Color{v, v, v, static_cast<unsigned char>(a * 255)};
    }
  return img;
}

}  // namespace

StadiumSpec resolveStadium(const StadiumLayout& l, int capacity, Rgb primary, Rgb secondary, const std::string& modelPath) {
  StadiumSpec s;
  if (l.size == "small") s.size = 0;
  else if (l.size == "medium") s.size = 1;
  else if (l.size == "large") s.size = 2;
  else s.size = capacity <= 0 ? 1 : capacity < 16000 ? 0 : capacity < 45000 ? 1 : 2;
  if (l.distance == "close") s.distance = 7.5f;
  else if (l.distance == "distant") s.distance = 15.0f;
  else if (l.distance == "standard") s.distance = 10.0f;
  else s.distance = s.size == 2 ? 9.0f : 10.0f;
  s.track = s.distance >= 14.0f;
  if (l.roof == "open") s.roof = 0;
  else if (l.roof == "partial") s.roof = 1;
  else if (l.roof == "covered") s.roof = 2;
  else s.roof = s.size == 2 ? 2 : 1;
  if (l.corners == "open") s.closedCorners = false;
  else if (l.corners == "closed") s.closedCorners = true;
  else s.closedCorners = s.size == 2 || capacity > 30000;
  if (l.lights == "masts") s.masts = true;
  else if (l.lights == "roof") s.masts = false;
  else s.masts = s.roof < 2;
  if (s.roof == 0) s.masts = true;  // no roof to hang lights from
  if (l.clubSeats) {
    s.seatA = primary;
    s.seatB = colorDistance(secondary, Rgb{255, 255, 255}) < 60 ? shade(primary, -0.22f) : secondary;
  } else {
    s.seatA = l.seatColor;
    s.seatB = shade(l.seatColor, -0.15f);
  }
  s.accent = primary;
  s.modelPath = modelPath;
  s.modelScale = l.modelScale;
  s.modelYaw = l.modelYaw;
  s.modelOffsetY = l.modelOffsetY;
  s.modelOnly = l.modelOnly && !modelPath.empty();
  return s;
}

StandVolumes standVolumes(const StadiumSpec& spec) {
  StandVolumes v;
  v.front = spec.distance;
  if (spec.modelOnly) return v;  // no stands of ours
  const std::vector<TierGeo> tiers = tiersFor(spec.size);
  const float rBack = tiers.back().rEnd() + 0.3f;
  const float yTop = tiers.back().yEnd();
  constexpr int kSamples = 24;
  constexpr float kMargin = 0.5f;  // banners just in front of the fascias, cylinders' radius
  for (const Run& run : standRuns(spec, kSamples)) {
    auto k = static_cast<size_t>(run.section);
    BoundingBox& b = v.box[k];
    if (!v.present[k]) {
      b.min = {1e9f, 0.0f, 1e9f};
      b.max = {-1e9f, 0.0f, -1e9f};
      v.present[k] = true;
    }
    // the footprint: the front and the back of the run (an arc is sampled
    // along its circle, which holds the chords the mesh is made of)
    for (int i = 0; i <= kSamples; ++i)
      for (float r : {0.0f, rBack}) {
        Vector3 p = run.point(r, static_cast<float>(i) / kSamples);
        b.min = Vector3Min(b.min, p);
        b.max = Vector3Max(b.max, p);
      }
    float top = yTop + (roofOver(spec, run.section) ? kRoofTopAbove : kWallAboveOpen);
    b.max.y = std::max(b.max.y, top);
  }
  for (size_t k = 0; k < v.box.size(); ++k) {
    if (!v.present[k]) continue;
    v.box[k].min = Vector3Subtract(v.box[k].min, {kMargin, kMargin, kMargin});
    v.box[k].max = Vector3Add(v.box[k].max, {kMargin, kMargin, kMargin});
  }
  return v;
}

bool StadiumModel::init(const StadiumSpec& spec, const BoardContent& boards, int detail, const SceneFont& font, std::string* warning) {
  shutdown();
  spec_ = spec;
  front_ = spec.distance;
  material_ = LoadMaterialDefault();
  Image si = seatImage();
  seatTex_ = gfx::textureFromImage(si, true, true, false);
  UnloadImage(si);
  if (!spec_.modelPath.empty()) {
    std::error_code ec;
    fs::path p = pathFromUtf8(spec_.modelPath);
    std::string loadErr;
    if (fs::exists(p, ec)) modelLoaded_ = loadModelFile(p, model_, &loadErr);
    if (!modelLoaded_) {
      spec_.modelOnly = false;
      if (warning) *warning = "O modelo 3D do estádio não pôde ser carregado; usando o estádio gerado.";
    } else {
      float s = spec_.modelScale;
      modelXf_ = MatrixMultiply(MatrixMultiply(MatrixScale(s, s, s), MatrixRotateY(spec_.modelYaw * DEG2RAD)),
                                MatrixTranslate(0.0f, spec_.modelOffsetY, 0.0f));
    }
  }
  if (!spec_.modelOnly) {
    buildStands(detail);
    buildLights(detail);
  }
  volumes_ = render::standVolumes(spec_);
  buildBoards(boards, font);
  buildProps(detail);
  return true;
}

BoundingBox StadiumModel::sectionMeshBounds(int section) const {
  BoundingBox b{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
  if (section < 0 || section >= kSectionCount) return b;
  auto k = static_cast<size_t>(section);
  for (const gfx::MeshBatch* batch : {&stands_[k], &seatMesh_[k], &roofLights_[k]})
    for (const Mesh& mesh : batch->meshes()) {
      if (!mesh.vertices || mesh.vertexCount <= 0) continue;
      BoundingBox m = GetMeshBoundingBox(mesh);
      b.min = Vector3Min(b.min, m.min);
      b.max = Vector3Max(b.max, m.max);
    }
  return b;
}

void StadiumModel::shutdown() {
  for (auto& b : stands_) b.unload();
  for (auto& b : seatMesh_) b.unload();
  for (auto& b : roofLights_) b.unload();
  structure_.unload();
  lightsMesh_.unload();
  for (Mesh* m : {&boards_, &gate_, &shells_, &flags_, &poles_}) gfx::unloadMesh(*m);
  if (boardTex_.id) UnloadTexture(boardTex_);
  if (seatTex_.id) UnloadTexture(seatTex_);
  boardTex_ = seatTex_ = Texture2D{};
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
  if (modelLoaded_) unloadModelFile(model_);
  model_ = Model{};
  modelLoaded_ = false;
  seats_.clear();
  banners_.clear();
  lamps_.clear();
  mastHeads_.clear();
  flagVerts_.clear();
}

// ---------------------------------------------------------------------------
// Stands
// ---------------------------------------------------------------------------
void StadiumModel::buildStands(int detail) {
  const float D = spec_.distance;
  const float X0 = kLineX + D, Z0 = kLineZ + D;
  const std::vector<TierGeo> tiers = tiersFor(spec_.size);
  const float rBack = tiers.back().rEnd() + 0.3f;
  const float yTop = tiers.back().yEnd();
  const int arcSeg = detail >= 2 ? 10 : detail == 1 ? 7 : 4;

  const std::vector<Run> runs = standRuns(spec_, arcSeg);

  Color tread{158, 158, 162, 255}, riserC{128, 129, 134, 255}, wall{92, 96, 106, 255};
  Color fascia = shadeC(spec_.accent, -0.35f);
  Color accentC = rgb(spec_.accent);
  Vector3 up{0, 1, 0};
  bool roofHere[kSectionCount];
  for (int s = 0; s < kSectionCount; ++s) roofHere[s] = roofOver(spec_, s);

  for (const Run& run : runs) {
    gfx::MeshBatch& con = stands_[static_cast<size_t>(run.section)];
    gfx::MeshBatch& seatB = seatMesh_[static_cast<size_t>(run.section)];
    int segs = run.segments;
    auto P = [&](float r, int i) { return run.point(r, static_cast<float>(i) / segs); };
    auto N = [&](int i) { return run.normal(static_cast<float>(i) / segs); };
    // ---- tiers ----
    for (size_t t = 0; t < tiers.size(); ++t) {
      const TierGeo& tg = tiers[t];
      // front wall of the tier (from the walkway below up to the first row)
      float wallBottom = t == 0 ? 0.0f : tiers[t - 1].yEnd();
      for (int i = 0; i < segs; ++i) {
        gfx::MeshBuilder& b = con.reserve(8);
        Vector3 a0 = P(tg.r0, i), a1 = P(tg.r0, i + 1);
        Vector3 inward = Vector3Negate(Vector3Normalize(Vector3Add(N(i), N(i + 1))));
        quadToward(b, {a0.x, wallBottom, a0.z}, {a1.x, wallBottom, a1.z}, {a1.x, tg.y0, a1.z}, {a0.x, tg.y0, a0.z}, inward,
                   t == 0 ? wall : fascia, {0, 0}, {1, 1});
        if (t > 0) {  // walkway floor between tiers
          float rw = tiers[t - 1].rEnd();
          Vector3 w0 = P(rw, i), w1 = P(rw, i + 1);
          quadToward(b, {w0.x, wallBottom, w0.z}, {w1.x, wallBottom, w1.z}, {a1.x, wallBottom, a1.z}, {a0.x, wallBottom, a0.z}, up,
                     riserC, {0, 0}, {1, 1});
        }
      }
      // LED ribbon on the upper tier fascias (emissive accent strip)
      if (t > 0 && detail >= 1) {
        for (int i = 0; i < segs; ++i) {
          gfx::MeshBuilder& b = con.reserve(4);
          Vector3 a0 = P(tg.r0 - 0.02f, i), a1 = P(tg.r0 - 0.02f, i + 1);
          Vector3 inward = Vector3Negate(Vector3Normalize(Vector3Add(N(i), N(i + 1))));
          float y1 = tg.y0 - 0.25f, y0 = y1 - 0.55f;
          quadToward(b, {a0.x, y0, a0.z}, {a1.x, y0, a1.z}, {a1.x, y1, a1.z}, {a0.x, y1, a0.z}, inward, accentC, {0, 0}, {1, 1},
                     {0.65f, 0});
        }
      }
      // rows
      for (int k = 0; k < tg.rows; ++k) {
        float r = tg.r0 + k * kRowDepth;
        float y = tg.y0 + k * tg.riser;
        bool lastRow = k == tg.rows - 1;
        Rgb seatColor = ((k / 3) % 2 == 0) ? spec_.seatA : spec_.seatB;
        for (int i = 0; i < segs; ++i) {
          Vector3 f0 = P(r, i), f1 = P(r, i + 1), b0 = P(r + kRowDepth, i), b1 = P(r + kRowDepth, i + 1);
          Vector3 inward = Vector3Negate(Vector3Normalize(Vector3Add(N(i), N(i + 1))));
          gfx::MeshBuilder& b = con.reserve(8);
          Color treadC = detail == 0 ? rgb(seatColor) : tread;
          quadToward(b, {f0.x, y, f0.z}, {f1.x, y, f1.z}, {b1.x, y, b1.z}, {b0.x, y, b0.z}, up, treadC, {0, 0}, {1, 1});
          float yNext = lastRow ? y + 1.0f : y + tg.riser;
          quadToward(b, {b0.x, y, b0.z}, {b1.x, y, b1.z}, {b1.x, yNext, b1.z}, {b0.x, yNext, b0.z}, inward, riserC, {0, 0}, {1, 1});
          if (detail >= 1) {
            float len = Vector3Distance(P(r + 0.5f, i), P(r + 0.5f, i + 1));
            float u = len / 0.5f;
            Vector3 s0 = P(r + 0.62f, i), s1 = P(r + 0.62f, i + 1);
            gfx::MeshBuilder& sb = seatB.reserve(8);
            quadToward(sb, {s0.x, y + 0.42f, s0.z}, {s1.x, y + 0.42f, s1.z}, {s1.x, y + 0.84f, s1.z}, {s0.x, y + 0.84f, s0.z},
                       inward, rgb(seatColor), {0, 0}, {u, 1});
            if (detail >= 2) {
              Vector3 p0 = P(r + 0.28f, i), p1 = P(r + 0.28f, i + 1);
              quadToward(sb, {p0.x, y + 0.42f, p0.z}, {p1.x, y + 0.42f, p1.z}, {s1.x, y + 0.42f, s1.z}, {s0.x, y + 0.42f, s0.z}, up,
                         rgb(shade(seatColor, -0.15f)), {0, 0}, {u, 0.4f});
            }
          }
        }
        // seats for the crowd
        float len = run.length(r + 0.45f);
        int count = std::max(1, static_cast<int>(len / kSeatPitch));
        for (int q = 0; q < count; ++q) {
          float tt = (q + 0.5f) / count;
          Vector3 p = run.point(r + 0.45f, tt);
          Vector3 n = run.normal(tt);
          if (run.section == kFar && t == 0 && k < 5 && std::fabs(p.x) < 2.6f) continue;  // tunnel canopy
          Seat seat;
          seat.pos = {p.x, y, p.z};
          seat.yaw = std::atan2(-n.x, -n.z);
          seat.section = static_cast<uint8_t>(run.section);
          seat.tier = static_cast<uint8_t>(t);
          seat.zone = 0;
          seat.standing = 0;
          if (run.section == kRight && t == 0 && p.z < 6.0f) seat.zone = 1;           // away block
          if (run.section == kCornerFR && t == 0) seat.zone = 1;
          if (run.section == kFar && t == 1 && std::fabs(p.x) < 18.0f) seat.zone = 2;  // VIP / neutral
          if (run.section == kLeft && t == 0) seat.standing = 1;                       // home ultras
          if (seat.zone == 1 && t == 0) seat.standing = 1;
          seats_.push_back(seat);
        }
      }
    }
    // ---- back wall (with a cap over the gap behind the last row) ----
    float wallTop = yTop + (roofHere[run.section] ? kWallAboveRoofed : kWallAboveOpen);
    float yCap = yTop - tiers.back().riser + 1.0f;
    float rLast = tiers.back().rEnd();
    for (int i = 0; i < segs; ++i) {
      gfx::MeshBuilder& b = con.reserve(12);
      Vector3 a0 = P(rBack, i), a1 = P(rBack, i + 1), l0 = P(rLast, i), l1 = P(rLast, i + 1);
      Vector3 inward = Vector3Negate(Vector3Normalize(Vector3Add(N(i), N(i + 1))));
      quadToward(b, {l0.x, yCap, l0.z}, {l1.x, yCap, l1.z}, {a1.x, yCap, a1.z}, {a0.x, yCap, a0.z}, up, riserC, {0, 0}, {1, 1});
      quadToward(b, {a0.x, yCap, a0.z}, {a1.x, yCap, a1.z}, {a1.x, wallTop, a1.z}, {a0.x, wallTop, a0.z}, inward, wall, {0, 0}, {1, 1});
      quadToward(b, {a0.x, 0, a0.z}, {a1.x, 0, a1.z}, {a1.x, wallTop, a1.z}, {a0.x, wallTop, a0.z}, Vector3Negate(inward),
                 shadeC(Rgb{92, 96, 106}, -0.2f), {0, 0}, {1, 1});
    }
    // ---- gable walls (open corners) ----
    if (!run.arc && !spec_.closedCorners) {
      Vector3 along = Vector3Normalize(Vector3Subtract(run.b, run.a));
      for (int endIdx = 0; endIdx < 2; ++endIdx) {
        float tEnd = endIdx == 0 ? 0.0f : 1.0f;
        Vector3 outDir = endIdx == 0 ? Vector3Negate(along) : along;
        gfx::MeshBuilder& b = con.reserve(static_cast<size_t>(4 * (tiers.size() * 20 + 4)));
        for (const TierGeo& tg : tiers)
          for (int k = 0; k < tg.rows; ++k) {
            float r = tg.r0 + k * kRowDepth;
            float y = tg.y0 + k * tg.riser + (k == tg.rows - 1 ? 1.0f : tg.riser);
            Vector3 p0 = run.point(r, tEnd), p1 = run.point(r + kRowDepth, tEnd);
            quadToward(b, {p0.x, 0, p0.z}, {p1.x, 0, p1.z}, {p1.x, y, p1.z}, {p0.x, y, p0.z}, outDir, wall, {0, 0}, {1, 1});
          }
        Vector3 p0 = run.point(tiers.back().rEnd(), tEnd), p1 = run.point(rBack, tEnd);
        quadToward(b, {p0.x, 0, p0.z}, {p1.x, 0, p1.z}, {p1.x, wallTop, p1.z}, {p0.x, wallTop, p0.z}, outDir, wall, {0, 0}, {1, 1});
      }
    }
    // ---- roof ----
    if (roofHere[run.section]) {
      float rFront = std::max(2.0f, rBack * 0.22f);
      float yBackRoof = yTop + kRoofBackAbove, yFrontRoof = yTop + kRoofFrontAbove;
      Color roofTop{132, 137, 146, 255}, roofUnder{70, 74, 82, 255};
      for (int i = 0; i < segs; ++i) {
        // the roof belongs to its stand so it is hidden with it (camera above or inside the stand)
        gfx::MeshBuilder& b = con.reserve(16);
        Vector3 a0 = P(rBack, i), a1 = P(rBack, i + 1), f0 = P(rFront, i), f1 = P(rFront, i + 1);
        Vector3 q0{a0.x, yBackRoof, a0.z}, q1{a1.x, yBackRoof, a1.z}, q2{f1.x, yFrontRoof, f1.z}, q3{f0.x, yFrontRoof, f0.z};
        quadToward(b, q0, q1, q2, q3, up, roofTop, {0, 0}, {1, 1});
        quadToward(b, q0, q1, q2, q3, Vector3Negate(up), roofUnder, {0, 0}, {1, 1});
        // fascia at the front edge
        Vector3 inward = Vector3Negate(Vector3Normalize(Vector3Add(N(i), N(i + 1))));
        quadToward(b, {f0.x, yFrontRoof - 1.1f, f0.z}, {f1.x, yFrontRoof - 1.1f, f1.z}, {f1.x, yFrontRoof + 0.2f, f1.z},
                   {f0.x, yFrontRoof + 0.2f, f0.z}, inward, accentC, {0, 0}, {1, 1});
        if (detail >= 2) {  // trusses on top of the roof
          Vector3 m0 = Vector3Lerp(q0, q3, 0.5f);
          b.cylinder(q0, Vector3Add(m0, {0, 1.6f, 0}), 0.12f, 0.12f, 5, Color{180, 182, 188, 255}, false);
          b.cylinder(Vector3Add(m0, {0, 1.6f, 0}), q3, 0.12f, 0.12f, 5, Color{180, 182, 188, 255}, false);
        }
        if (!spec_.masts) {  // lamps under the roof edge
          float len = Vector3Distance(f0, f1);
          int n = std::max(1, static_cast<int>(len / 7.0f));
          gfx::MeshBuilder& lb = roofLights_[static_cast<size_t>(run.section)].reserve(static_cast<size_t>(n) * 24);
          for (int q = 0; q < n; ++q) {
            Vector3 c = Vector3Lerp(f0, f1, (q + 0.5f) / n);
            Vector3 lp{c.x, yFrontRoof - 1.5f, c.z};
            lb.box(lp, {0.55f, 0.35f, 0.55f}, Color{255, 252, 240, 255}, {1.0f, 0});
            lamps_.push_back(Vector3Add(lp, Vector3Scale(inward, 0.6f)));
          }
        }
      }
    }
  }

  // ---- banner slots: on the upper tier fascias (or the lower front wall) ----
  for (const Run& run : runs) {
    if (run.arc) continue;
    // hung from the upper tier balcony (over its LED ribbon), above the
    // heads of the last row below, so they read from low cameras too
    bool hasUpper = tiers.size() > 1;
    float r = hasUpper ? tiers[1].r0 - 0.06f : -0.06f;
    float h = hasUpper ? 1.35f : 0.95f;
    float y = hasUpper ? tiers[1].y0 - 0.08f - h * 0.5f : 0.6f;
    float len = Vector3Distance(run.a, run.b);
    int n = std::max(1, static_cast<int>(len / 17.0f));
    Vector3 along = Vector3Normalize(Vector3Subtract(run.b, run.a));
    // every other place along the sides; the ends (where the organised
    // supporters stand) take one at each place
    bool end = run.section == kLeft || run.section == kRight;
    for (int q = 0; q < n; ++q) {
      if (q % 2 == 1 && !end) continue;
      float t = (q + 0.5f) / n;
      Vector3 p = run.point(r, t);
      BannerSlot s;
      s.center = {p.x, y, p.z};
      s.normal = Vector3Negate(run.n);
      s.along = along;  // each run goes from left to right as seen from the pitch
      s.width = std::min(9.0f, len / n * 0.85f);
      s.height = h;
      s.section = static_cast<uint8_t>(run.section);
      s.zone = run.section == kRight ? 1 : 0;
      banners_.push_back(s);
    }
  }

  // ---- surroundings: ground apron, running track, tunnel ----
  {
    gfx::MeshBuilder& b = structure_.reserve(64);
    float ex = X0 + rBack + 60.0f, ez = Z0 + rBack + 60.0f;
    b.quad({-ex, -0.03f, -ez}, {-ex, -0.03f, ez}, {ex, -0.03f, ez}, {ex, -0.03f, -ez}, Color{64, 70, 66, 255});
    if (spec_.track) {
      Color trackC{168, 78, 60, 255};
      float ix = kBoardX + 2.5f, iz = kBoardZ + 2.5f, ox = X0 - 0.4f, oz = Z0 - 0.4f;
      b.quad({-ox, 0.012f, -oz}, {-ox, 0.012f, -iz}, {ox, 0.012f, -iz}, {ox, 0.012f, -oz}, trackC);
      b.quad({-ox, 0.012f, iz}, {-ox, 0.012f, oz}, {ox, 0.012f, oz}, {ox, 0.012f, iz}, trackC);
      b.quad({-ox, 0.012f, -iz}, {-ox, 0.012f, iz}, {-ix, 0.012f, iz}, {-ix, 0.012f, -iz}, trackC);
      b.quad({ix, 0.012f, -iz}, {ix, 0.012f, iz}, {ox, 0.012f, iz}, {ox, 0.012f, -iz}, trackC);
    }
  }
  {  // tunnel mouth under the far stand and its canopy towards the pitch
    gfx::MeshBuilder& b = structure_.reserve(400);
    float zf = -Z0;
    float zEnd = canopy::kMouthZ;
    int arcs = 7;
    for (int i = 0; i < arcs; ++i) {  // dark opening filling the arch
      float a0 = PI * i / arcs, a1 = PI * (i + 1) / arcs;
      float x0 = (canopy::kHalf - 0.03f) * std::cos(a0), x1 = (canopy::kHalf - 0.03f) * std::cos(a1);
      float y0 = canopy::kWall + (canopy::kRise - 0.03f) * std::sin(a0), y1 = canopy::kWall + (canopy::kRise - 0.03f) * std::sin(a1);
      quadToward(b, {x0, 0.01f, zf + 0.03f}, {x1, 0.01f, zf + 0.03f}, {x1, y1, zf + 0.03f}, {x0, y0, zf + 0.03f}, {0, 0, 1},
                 Color{14, 15, 18, 255}, {0, 0}, {1, 1});
    }
    for (int i = 0; i < arcs; ++i) {
      float a0 = PI * i / arcs, a1 = PI * (i + 1) / arcs;
      Vector3 p0{canopy::kHalf * std::cos(a0), canopy::kWall + canopy::kRise * std::sin(a0), zf};
      Vector3 p1{canopy::kHalf * std::cos(a1), canopy::kWall + canopy::kRise * std::sin(a1), zf};
      Vector3 q0{p0.x, p0.y, zEnd}, q1{p1.x, p1.y, zEnd};
      Vector3 outN = Vector3Normalize({(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f - canopy::kWall, 0.0f});
      quadToward(b, p0, p1, q1, q0, outN, accentC, {0, 0}, {1, 1});
      quadToward(b, p0, p1, q1, q0, Vector3Negate(outN), Color{40, 42, 48, 255}, {0, 0}, {1, 1});
    }
    tunnel_ = {0.0f, 0.0f, zf + 0.6f};
  }
  for (auto& b : stands_) b.finish();
  for (auto& b : seatMesh_) b.finish();
  for (auto& b : roofLights_) b.finish();
}

// ---------------------------------------------------------------------------
// Floodlights
// ---------------------------------------------------------------------------
void StadiumModel::buildLights(int detail) {
  if (!spec_.masts) {
    lightsMesh_.finish();
    structure_.finish();
    return;
  }
  const std::vector<TierGeo> tiers = tiersFor(spec_.size);
  const float D = spec_.distance;
  const float X0 = kLineX + D, Z0 = kLineZ + D;
  float rBack = tiers.back().rEnd() + 0.3f;
  float height = spec_.size == 0 ? 34.0f : spec_.size == 1 ? 42.0f : 50.0f;
  Color steel{150, 154, 162, 255};
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sz = -1; sz <= 1; sz += 2) {
      Vector3 dir = Vector3Normalize({static_cast<float>(sx), 0.0f, static_cast<float>(sz)});
      Vector3 base;
      if (spec_.closedCorners) base = Vector3Add({sx * X0, 0, sz * Z0}, Vector3Scale(dir, rBack + 4.0f));
      else base = {sx * (X0 + 3.0f), 0.0f, sz * (Z0 + 3.0f)};
      gfx::MeshBuilder& b = structure_.reserve(400);
      b.cylinder(base, {base.x, height, base.z}, 0.9f, 0.45f, detail >= 1 ? 10 : 6, steel, false);
      if (detail >= 2)
        for (int k = 1; k < 6; ++k) {
          float y = height * k / 6.0f;
          b.cylinder({base.x - 0.9f, y, base.z}, {base.x + 0.9f, y + 1.2f, base.z}, 0.08f, 0.08f, 4, steel, false);
        }
      // lamp head facing the pitch centre
      Vector3 head{base.x, height + 2.0f, base.z};
      Vector3 toC = Vector3Normalize({-head.x, -height * 0.55f, -head.z});
      Vector3 right = Vector3Normalize(Vector3CrossProduct({0, 1, 0}, toC));
      Vector3 upv = Vector3CrossProduct(toC, right);
      float w = 7.0f, h = 4.2f;
      Vector3 c0 = Vector3Add(Vector3Add(head, Vector3Scale(right, -w / 2)), Vector3Scale(upv, -h / 2));
      Vector3 c1 = Vector3Add(Vector3Add(head, Vector3Scale(right, w / 2)), Vector3Scale(upv, -h / 2));
      Vector3 c2 = Vector3Add(Vector3Add(head, Vector3Scale(right, w / 2)), Vector3Scale(upv, h / 2));
      Vector3 c3 = Vector3Add(Vector3Add(head, Vector3Scale(right, -w / 2)), Vector3Scale(upv, h / 2));
      Vector3 back = Vector3Scale(toC, -0.4f);
      quadToward(b, Vector3Add(c0, back), Vector3Add(c1, back), Vector3Add(c2, back), Vector3Add(c3, back), Vector3Negate(toC), steel,
                 {0, 0}, {1, 1});
      gfx::MeshBuilder& lb = lightsMesh_.reserve(4 * 6 * 6 * 2);
      int cols = detail >= 1 ? 6 : 3, rows = detail >= 1 ? 4 : 2;
      for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
          float u0 = (c + 0.12f) / cols, u1 = (c + 0.88f) / cols, v0 = (r + 0.12f) / rows, v1 = (r + 0.88f) / rows;
          auto at = [&](float u, float v) {
            return Vector3Add(Vector3Add(c0, Vector3Scale(right, w * u)), Vector3Scale(upv, h * v));
          };
          quadToward(lb, at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1), toC, Color{255, 252, 240, 255}, {0, 0}, {1, 1}, {1.0f, 0});
        }
      mastHeads_.push_back(head);
      for (int k = 0; k < 3; ++k) lamps_.push_back(Vector3Add(head, Vector3Add(Vector3Scale(right, (k - 1) * 2.4f), Vector3Scale(toC, 0.6f))));
    }
  lightsMesh_.finish();
  structure_.finish();
}

std::vector<ShadowLight> StadiumModel::floodlightShadows(int maxLights) const {
  std::vector<ShadowLight> out;
  if (maxLights <= 0) return out;
  std::vector<Vector3> src = mastHeads_;
  if (src.empty()) {
    const std::vector<TierGeo> tiers = tiersFor(spec_.size);
    float y = tiers.back().yEnd() + 5.0f;
    float z = kLineZ + spec_.distance + 4.0f;
    src = {{-38, y, -z}, {38, y, -z}, {38, y, z}, {-38, y, z}};
  }
  // order: diagonal pairs first so 2 lights still look balanced
  std::vector<int> order{0, 3, 1, 2};
  for (int i : order) {
    if (static_cast<int>(out.size()) >= maxLights || i >= static_cast<int>(src.size())) continue;
    out.push_back({src[static_cast<size_t>(i)], false, 0.0f});
  }
  float w = out.size() >= 4 ? 0.2f : out.size() >= 2 ? 0.28f : 0.38f;
  for (auto& l : out) l.weight = w;
  return out;
}

// ---------------------------------------------------------------------------
// LED boards
// ---------------------------------------------------------------------------
Image paintBoardAtlas(const BoardContent& content, const SceneFont& font) {
  const int slideW = kBoardSlotPixels, slideH = kBoardSlotHeightPixels;
  Image img = GenImageColor(slideW * kBoardSlots, slideH, BLACK);
  // the slots: the ads of the match, else plain messages in the club colours
  std::vector<BoardAd> slots = content.ads;
  if (slots.empty()) {
    std::vector<std::string> msgs = content.messages;
    if (msgs.empty()) msgs = {"REALISTIC SANDBOX FOOTBALL 27", "FAIR PLAY"};
    for (int i = 0; i < kBoardSlots; ++i) {
      BoardAd a;
      a.text = msgs[static_cast<size_t>(i) % msgs.size()];
      switch (i % 4) {
        case 0: a.background = content.homeA; a.color = content.homeB; break;
        case 1: a.background = Rgb{18, 22, 30}; a.color = Rgb{240, 240, 240}; break;
        case 2: a.background = content.awayA; a.color = content.awayB; break;
        default: a.background = Rgb{240, 240, 240}; a.color = Rgb{20, 24, 34}; break;
      }
      if (colorDistance(a.background, a.color) < 120)
        a.color = (static_cast<int>(a.background.r) + a.background.g + a.background.b) > 380 ? Rgb{20, 20, 24} : Rgb{250, 250, 250};
      slots.push_back(a);
    }
  }
  std::vector<std::pair<std::string, Image>> pictures;  // each file decoded once
  auto pictureFor = [&](const std::string& file) -> const Image& {
    for (const auto& p : pictures)
      if (p.first == file) return p.second;
    pictures.emplace_back(file, loadPicture(file, 2048));
    return pictures.back().second;
  };
  for (int i = 0; i < kBoardSlots; ++i) {
    const BoardAd& a = slots[static_cast<size_t>(i) % slots.size()];
    Rectangle box{static_cast<float>(i * slideW), 0.0f, static_cast<float>(slideW), static_cast<float>(slideH)};
    static const Image kNone{};
    const Image& pic = a.image.empty() ? kNone : pictureFor(a.image);
    if (!pic.data) {
      // text slot: the background with the subtle LED stripes (kept inside
      // the slot: they used to spill 20 px over the slot before), then the text
      ImageDrawRectangleRec(&img, box, rgb(a.background));
      for (int k = 0; k < 6; ++k) {
        int x0 = std::max(i * slideW, i * slideW + k * 90 - 20), x1 = std::min((i + 1) * slideW, i * slideW + k * 90 + 14);
        if (x1 > x0) ImageDrawRectangle(&img, x0, 0, x1 - x0, slideH, rgb(shade(a.background, k % 2 ? 0.06f : -0.04f), 255));
      }
      if (font.ok() && !a.text.empty())
        font.drawFit(img, a.text, {box.x + 16.0f, 4.0f, slideW - 32.0f, slideH - 8.0f}, 54.0f, rgb(a.color), 1.0f);
      continue;
    }
    Sign s;
    s.text = a.text;
    s.background = a.background;
    s.color = a.color;
    s.cover = a.cover;
    paintSign(img, box, s, pic, font, 54.0f, kBoardTexelAspect);
  }
  for (auto& p : pictures)
    if (p.second.data) UnloadImage(p.second);
  return img;
}

void StadiumModel::buildBoards(const BoardContent& content, const SceneFont& font) {
  boardSlides_ = kBoardSlots;
  Image img = paintBoardAtlas(content, font);
  boardTex_ = gfx::textureFromImage(img, true, true, true);
  UnloadImage(img);

  // Board runs (front faces towards the pitch), 8 m of board per slide.
  gfx::MeshBuilder b, g;
  Color dark{30, 32, 38, 255};
  auto boardRun = [&](gfx::MeshBuilder& mb, Vector3 a, Vector3 c, Vector3 inward, float u0) {
    Vector3 top = {0, kBoardH, 0};
    Vector3 tilt = Vector3Scale(inward, -0.12f);
    Vector3 a1 = Vector3Add(Vector3Add(a, top), tilt), c1 = Vector3Add(Vector3Add(c, top), tilt);
    float len = Vector3Distance(a, c);
    float u1 = u0 + len / kBoardSlotMetres / boardSlides_;
    // front (emissive)
    Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(c, a), Vector3Subtract(a1, a)));
    if (Vector3DotProduct(n, inward) >= 0) mb.quad(a, c, c1, a1, WHITE, {u0, 1}, {u1, 0}, {1.0f, 0});
    else mb.quad(c, a, a1, c1, WHITE, {u1, 1}, {u0, 0}, {1.0f, 0});
    // back and top (dark)
    Vector3 bo = Vector3Scale(inward, -0.14f);
    Vector3 a2 = Vector3Add(a1, bo), c2 = Vector3Add(c1, bo), a3 = Vector3Add(a, bo), c3 = Vector3Add(c, bo);
    quadToward(mb, a1, c1, c2, a2, {0, 1, 0}, dark, {0, 0}, {0, 0});
    quadToward(mb, a3, c3, c2, a2, Vector3Negate(inward), dark, {0, 0}, {0, 0});
    return u1;
  };
  float u = 0.0f;
  // far side (with a gate in front of the tunnel)
  u = boardRun(b, {-kBoardX, 0, -kBoardZ}, {-2.4f, 0, -kBoardZ}, {0, 0, 1}, u);
  boardRun(g, {-2.4f, 0, -kBoardZ}, {2.4f, 0, -kBoardZ}, {0, 0, 1}, u);
  u = boardRun(b, {2.4f, 0, -kBoardZ}, {kBoardX, 0, -kBoardZ}, {0, 0, 1}, u + 0.6f / boardSlides_);
  u = boardRun(b, {kBoardX, 0, -kBoardZ}, {kBoardX, 0, kBoardZ}, {-1, 0, 0}, u);
  u = boardRun(b, {kBoardX, 0, kBoardZ}, {-kBoardX, 0, kBoardZ}, {0, 0, -1}, u);
  boardRun(b, {-kBoardX, 0, kBoardZ}, {-kBoardX, 0, -kBoardZ}, {1, 0, 0}, u);
  boards_ = b.build(false);
  gate_ = g.build(false);
}

// ---------------------------------------------------------------------------
// Dugouts, corner flags
// ---------------------------------------------------------------------------
void StadiumModel::buildProps(int detail) {
  (void)detail;
  Color wall = shadeC(spec_.accent, -0.3f), seat = rgb(spec_.seatA), floor{90, 92, 98, 255};
  gfx::MeshBuilder& s = structure_.reserve(600);
  gfx::MeshBuilder sh;
  float zFront = -kBoardZ - 0.6f, zBack = -kBoardZ - 2.9f;
  float depth = zFront - zBack + 0.15f;  // shell radius along z (starts just behind the back wall)
  const int segs = 7;
  auto shellPt = [&](float x, float a) { return Vector3{x, 2.1f * std::sin(a), zFront - depth * std::cos(a)}; };
  for (int side = -1; side <= 1; side += 2) {
    float cx = side * 11.0f, hw = 3.4f;
    s.box(Vector3{cx, 0.05f, (zFront + zBack) * 0.5f}, Vector3{hw, 0.05f, (zFront - zBack) * 0.5f}, floor);
    s.box(Vector3{cx, 0.45f, zBack + 0.06f}, Vector3{hw, 0.45f, 0.06f}, wall);
    s.box(Vector3{cx, 0.45f, zBack + 0.55f}, Vector3{hw - 0.15f, 0.05f, 0.28f}, seat);
    s.box(Vector3{cx, 0.75f, zBack + 0.25f}, Vector3{hw - 0.15f, 0.3f, 0.05f}, seat);
    for (int i = 0; i < segs; ++i) {
      float a0 = 0.5f * PI * i / segs, a1 = 0.5f * PI * (i + 1) / segs;
      Vector3 p0 = shellPt(cx - hw, a0), p1 = shellPt(cx - hw, a1), q0 = shellPt(cx + hw, a0), q1 = shellPt(cx + hw, a1);
      quadToward(sh, p0, q0, q1, p1, Vector3{0.0f, std::sin(a0 + 0.1f), -std::cos(a0 + 0.1f)}, Color{190, 215, 235, 90}, {0, 0},
                 {1, 1});
      for (float x : {cx - hw, cx + hw}) {  // side panels under the curve
        Vector3 s0 = shellPt(x, a0), s1 = shellPt(x, a1);
        quadToward(sh, {x, 0.0f, s0.z}, {x, 0.0f, s1.z}, s1, s0, {x < cx ? -1.0f : 1.0f, 0.0f, 0.0f}, Color{190, 215, 235, 70},
                   {0, 0}, {1, 1});
      }
    }
  }
  shells_ = sh.build(false);
  // Corner flags: poles (static) and cloth (dynamic)
  gfx::MeshBuilder p, f;
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sz = -1; sz <= 1; sz += 2) {
      Vector3 base{sx * kLineX, 0.0f, sz * kLineZ};
      p.cylinder(base, {base.x, 1.55f, base.z}, 0.022f, 0.018f, 6, Color{245, 245, 245, 255}, true);
      for (int j = 0; j <= 2; ++j)
        for (int i = 0; i <= 4; ++i) f.vertex({base.x, 1.55f, base.z}, {0, 0, 1}, {i / 4.0f, j / 2.0f}, rgb(spec_.accent));
      size_t first = f.vertexCount() - 15;
      for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 4; ++i) {
          auto a = static_cast<uint16_t>(first + static_cast<size_t>(j * 5 + i));
          f.quadIdx(a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 6), static_cast<uint16_t>(a + 5));
        }
    }
  poles_ = p.build(false);
  flags_ = f.build(true);
  flagVerts_.assign(static_cast<size_t>(flags_.vertexCount) * 3, 0.0f);
  structure_.finish();
}

void StadiumModel::update(float dt, float time, float wind) {
  // LED boards: a new slide every 7 s with a quick scroll.
  float cycle = 7.0f;
  float k = std::fmod(time, cycle);
  float step = std::floor(time / cycle);
  float t = std::clamp((k - (cycle - 0.45f)) / 0.45f, 0.0f, 1.0f);
  boardSlide_ = step + t * t * (3 - 2 * t);
  // Corner flags
  if (!flags_.vaoId) return;
  flagTime_ += dt;
  size_t v = 0;
  int idx = 0;
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sz = -1; sz <= 1; sz += 2) {
      Vector3 base{sx * kLineX, 0.0f, sz * kLineZ};
      float dirAng = 0.6f + 0.35f * std::sin(time * 0.21f + idx);
      Vector3 dir{std::cos(dirAng), 0.0f, std::sin(dirAng)};
      for (int j = 0; j <= 2; ++j)
        for (int i = 0; i <= 4; ++i) {
          float u = i / 4.0f;
          float wave = std::sin(flagTime_ * (5.0f + 3.0f * wind) - u * 4.0f + idx) * 0.06f * u * (0.4f + wind);
          Vector3 pnt{base.x + dir.x * 0.42f * u - dir.z * wave, 1.55f - 0.3f * (j / 2.0f) - 0.03f * u * u, base.z + dir.z * 0.42f * u + dir.x * wave};
          flagVerts_[v++] = pnt.x;
          flagVerts_[v++] = pnt.y;
          flagVerts_[v++] = pnt.z;
        }
      ++idx;
    }
  UpdateMeshBuffer(flags_, 0, flagVerts_.data(), static_cast<int>(flagVerts_.size() * sizeof(float)), 0);
}

void StadiumModel::drawOpaque(const ShaderLib& lib, const std::array<bool, kSectionCount>& visible, bool nightBoost,
                              bool tunnelGateOpen) const {
  Material m = material_;
  m.shader = lib.lit;
  Texture2D white{rlGetTextureIdDefault(), 1, 1, 1, 7};
  m.maps[MATERIAL_MAP_DIFFUSE].texture = white;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  gfx::setFloat(lib.lit, lib.litU.emitBoost, nightBoost ? 1.25f : 1.0f);
  for (int s = 0; s < kSectionCount; ++s) {
    if (!visible[static_cast<size_t>(s)]) continue;
    for (const Mesh& mesh : stands_[static_cast<size_t>(s)].meshes()) DrawMesh(mesh, m, MatrixIdentity());
  }
  for (const Mesh& mesh : structure_.meshes()) DrawMesh(mesh, m, MatrixIdentity());
  gfx::setFloat(lib.lit, lib.litU.emitBoost, nightBoost ? 1.6f : 1.15f);
  for (const Mesh& mesh : lightsMesh_.meshes()) DrawMesh(mesh, m, MatrixIdentity());
  for (int s = 0; s < kSectionCount; ++s) {
    if (!visible[static_cast<size_t>(s)]) continue;
    for (const Mesh& mesh : roofLights_[static_cast<size_t>(s)].meshes()) DrawMesh(mesh, m, MatrixIdentity());
  }
  gfx::setFloat(lib.lit, lib.litU.emitBoost, nightBoost ? 1.25f : 1.0f);
  if (poles_.vaoId) DrawMesh(poles_, m, MatrixIdentity());
  if (flags_.vaoId) {
    rlDisableBackfaceCulling();
    gfx::setFloat(lib.lit, lib.litU.twoSided, 1.0f);
    DrawMesh(flags_, m, MatrixIdentity());
    gfx::setFloat(lib.lit, lib.litU.twoSided, 0.0f);
    rlEnableBackfaceCulling();
  }
  // seats (alpha cut-out)
  m.maps[MATERIAL_MAP_DIFFUSE].texture = seatTex_;
  for (int s = 0; s < kSectionCount; ++s) {
    if (!visible[static_cast<size_t>(s)]) continue;
    for (const Mesh& mesh : seatMesh_[static_cast<size_t>(s)].meshes()) DrawMesh(mesh, m, MatrixIdentity());
  }
  // LED boards
  m.maps[MATERIAL_MAP_DIFFUSE].texture = boardTex_;
  gfx::setVec2(lib.lit, lib.litU.uvOffset, {boardSlide_ / boardSlides_, 0.0f});
  if (boards_.vaoId) DrawMesh(boards_, m, MatrixIdentity());
  if (!tunnelGateOpen && gate_.vaoId) DrawMesh(gate_, m, MatrixIdentity());
  gfx::setVec2(lib.lit, lib.litU.uvOffset, {0.0f, 0.0f});
  gfx::setFloat(lib.lit, lib.litU.emitBoost, 1.0f);
  // imported model
  if (modelLoaded_) {
    for (int i = 0; i < model_.meshCount; ++i) {
      Material mm = model_.materials[model_.meshMaterial[i]];
      mm.shader = lib.lit;
      DrawMesh(model_.meshes[i], mm, MatrixMultiply(model_.transform, modelXf_));
    }
  }
}

void StadiumModel::drawTransparent(const ShaderLib& lib) const {
  if (!shells_.vaoId) return;
  Material m = material_;
  m.shader = lib.lit;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{rlGetTextureIdDefault(), 1, 1, 1, 7};
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  gfx::setFloat(lib.lit, lib.litU.alphaCut, 0.0f);
  gfx::setFloat(lib.lit, lib.litU.twoSided, 1.0f);
  gfx::setFloat(lib.lit, lib.litU.spec, 0.6f);
  rlDisableBackfaceCulling();
  rlDisableDepthMask();
  DrawMesh(shells_, m, MatrixIdentity());
  rlEnableDepthMask();
  rlEnableBackfaceCulling();
  gfx::setFloat(lib.lit, lib.litU.spec, 0.0f);
  gfx::setFloat(lib.lit, lib.litU.twoSided, 0.0f);
  gfx::setFloat(lib.lit, lib.litU.alphaCut, 0.5f);
}

void StadiumModel::drawShadowCasters(const ShaderLib& lib, const Matrix& flatten) const {
  Material m = material_;
  m.shader = lib.flat;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  if (poles_.vaoId) DrawMesh(poles_, m, flatten);
  if (flags_.vaoId) DrawMesh(flags_, m, flatten);
}

size_t StadiumModel::triangles() const {
  size_t t = structure_.triangles() + lightsMesh_.triangles();
  for (const auto& b : stands_) t += b.triangles();
  for (const auto& b : seatMesh_) t += b.triangles();
  for (const auto& b : roofLights_) t += b.triangles();
  for (const Mesh* m : {&boards_, &gate_, &shells_, &flags_, &poles_}) t += static_cast<size_t>(m->triangleCount);
  if (modelLoaded_)
    for (int i = 0; i < model_.meshCount; ++i) t += static_cast<size_t>(model_.meshes[i].triangleCount);
  return t;
}

}  // namespace rsf::render
