// Hair and beards of the figure (see Figure.hpp): shells over the skull of
// each person, cut by the style. The hair lies on a net that starts at the
// whorl (or where it is tied) and runs down to the hairline, like the strands;
// the beard is the skin of the jaw itself, pushed out. Where they end they go
// under the skin, and there they have the colour the picture of the head has
// (FigurePaint.cpp), so no edge shows.
#include <algorithm>
#include <cmath>

#include "render/FigureParts.hpp"
#include "render/PlayerModel.hpp"

namespace rsf::render::figure {

namespace {

constexpr int kAround = 72, kSteps = 76;  // columns (5 degrees), steps down each (2 degrees)
constexpr float kStep = 2.0f * DEG2RAD;
constexpr Vector3 kInside{0.0f, 1.700f, 0.015f};  // inside the skull: the net is seen from here

// A place of the net on the base head: the triangle there and where in it.
struct Node {
  int tri = -1;  // first index of it (Asset::index); -1: no skin that way (the ears)
  float b = 0.0f, c = 0.0f;
  float scalp = -0.024f;  // metres inside the hairline
};
struct Net {
  float tilt = 0.0f;
  std::vector<Node> node;  // (kAround + 1) columns, from the back over his right, the face, his left
  const Node& at(int column, int step) const { return node[static_cast<size_t>(column) * static_cast<size_t>(kSteps) + static_cast<size_t>(step)]; }
};

float columnAngle(int column) { return -PI + 2.0f * PI * static_cast<float>(column) / static_cast<float>(kAround); }

Vector3 wayTo(float tilt, float around, float down) {
  const Vector3 pole{0.0f, std::cos(tilt), -std::sin(tilt)}, front{0.0f, std::sin(tilt), std::cos(tilt)};
  const float s = std::sin(down);
  return {s * std::sin(around), pole.y * std::cos(down) + front.y * s * std::cos(around), pole.z * std::cos(down) + front.z * s * std::cos(around)};
}

Net makeNet(const Asset& a, float tilt) {
  Net net;
  net.tilt = tilt;
  net.node.resize(static_cast<size_t>(kAround + 1) * static_cast<size_t>(kSteps));
  struct Tri {
    int first;
    Vector3 way;  // to its middle
    float cosine;  // of how wide it is seen
  };
  std::vector<Tri> tris;
  const Asset::Range r = a.piece(Part::Head).indices[0];
  for (int i = r.first; i < r.first + r.count; i += 3) {
    const uint16_t* t = &a.index[static_cast<size_t>(i)];
    if (a.color[t[0]][3] > 90 || a.color[t[1]][3] > 90 || a.color[t[2]][3] > 90) continue;  // the ears
    const Vector3 p[3] = {a.pos[t[0]], a.pos[t[1]], a.pos[t[2]]};
    if (p[0].y < 1.45f) continue;
    const Vector3 m = Vector3Normalize(Vector3Subtract(Vector3Scale(Vector3Add(p[0], Vector3Add(p[1], p[2])), 1.0f / 3.0f), kInside));
    float c = 1.0f;
    for (const Vector3& q : p) c = std::min(c, Vector3DotProduct(m, Vector3Normalize(Vector3Subtract(q, kInside))));
    tris.push_back({i, m, c - 1e-4f});
  }
  for (int col = 0; col <= kAround; ++col)
    for (int k = 0; k < kSteps; ++k) {
      Node& n = net.node[static_cast<size_t>(col) * static_cast<size_t>(kSteps) + static_cast<size_t>(k)];
      const Vector3 d = wayTo(tilt, columnAngle(col), static_cast<float>(k) * kStep);
      float far = 0.0f;
      for (const Tri& t : tris) {
        if (Vector3DotProduct(d, t.way) < t.cosine) continue;
        const uint16_t* v = &a.index[static_cast<size_t>(t.first)];
        const Vector3 p = a.pos[v[0]], e1 = Vector3Subtract(a.pos[v[1]], p), e2 = Vector3Subtract(a.pos[v[2]], p);
        const Vector3 h = Vector3CrossProduct(d, e2);
        const float det = Vector3DotProduct(e1, h);
        if (std::fabs(det) < 1e-12f) continue;
        const Vector3 s = Vector3Subtract(kInside, p);
        const float b = Vector3DotProduct(s, h) / det;
        const Vector3 q = Vector3CrossProduct(s, e1);
        const float c = Vector3DotProduct(d, q) / det, at = Vector3DotProduct(e2, q) / det;
        if (b < -1e-3f || c < -1e-3f || b + c > 1.002f || at < far) continue;
        far = at, n.tri = t.first, n.b = b, n.c = c;
      }
      if (n.tri < 0) continue;
      const uint16_t* v = &a.index[static_cast<size_t>(n.tri)];
      const float w[3] = {1.0f - n.b - n.c, n.b, n.c};
      Vector2 uv{};
      for (int i = 0; i < 3; ++i) uv.x += w[i] * a.uv[v[i]].x, uv.y += w[i] * a.uv[v[i]].y;
      n.scalp = (headField(a, 0, uv) - 0.5f) * 0.048f;
    }
  return net;
}

const Net& netFor(const Asset& a, float tilt) {
  static std::vector<std::unique_ptr<Net>> nets;
  for (const auto& n : nets)
    if (std::fabs(n->tilt - tilt) < 1e-4f) return *n;
  nets.push_back(std::make_unique<Net>(makeNet(a, tilt)));
  return *nets.back();
}

// The skin of one person at a place of the net.
struct Spot {
  Vector3 p{}, n{}, base{};
  Vector2 uv{};
  std::array<uint8_t, 4> bone{}, weight{};
};

Spot spotAt(const Shape& s, const Net& net, int col, float step) {
  Spot out;
  step = std::clamp(step, 0.0f, static_cast<float>(kSteps - 1));
  int k0 = static_cast<int>(step);
  int k1 = std::min(k0 + 1, kSteps - 1);
  while (k1 > 0 && net.at(col, k1).tri < 0) --k1;
  k0 = std::min(k0, k1);
  float f = k1 > k0 ? step - static_cast<float>(k0) : 0.0f;
  if (net.at(col, k0).tri < 0) f = 1.0f;  // (a gap of the net: over the ears)
  float most = -1.0f;
  const float half = col == 0 ? -1.0f : col == kAround ? 1.0f : 0.0f;
  for (int k = 0; k < 2; ++k) {
    const Node& n = net.at(col, k ? k1 : k0);
    const float share = k ? f : 1.0f - f;
    if (n.tri < 0 || share <= 0.0f) continue;
    const uint16_t* v = &s.asset.index[static_cast<size_t>(n.tri)];
    const float w[3] = {1.0f - n.b - n.c, n.b, n.c};
    float u0 = s.asset.uv[v[0]].x;
    for (int i = 0; i < 3; ++i) {
      const float q = w[i] * share;
      out.p = Vector3Add(out.p, Vector3Scale(s.pos[v[i]], q));
      out.n = Vector3Add(out.n, Vector3Scale(s.nrm[v[i]], q));
      out.base = Vector3Add(out.base, Vector3Scale(s.asset.pos[v[i]], q));
      float u = s.asset.uv[v[i]].x;
      if (u - u0 > 0.5f) u -= 1.0f;
      if (u - u0 < -0.5f) u += 1.0f;
      if (half < 0.0f && u > 0.5f) u -= 1.0f;  // (the map begins again at the back of the head)
      if (half > 0.0f && u < 0.5f) u += 1.0f;
      out.uv.x += q * u, out.uv.y += q * s.asset.uv[v[i]].y;
      if (q > most) most = q, out.bone = s.asset.bone[v[i]], out.weight = s.asset.weight[v[i]];
    }
  }
  out.n = Vector3Normalize(out.n);
  if (half < 0.0f) out.uv.x = 0.0f;
  if (half > 0.0f) out.uv.x = 1.0f;
  return out;
}

// How a person wears his hair: numbers of his own within the style.
struct Cut {
  HairStyle style = HairStyle::Short;
  uint32_t seed = 0;
  float a = 0.0f, b = 0.0f, c = 0.0f;  // -1..1, his own
  float part = 1.0f;                    // the side it falls to
};

// How thick the hair is over a point of the head (base place p), without the
// taper at its edge.
float thickness(const Cut& cut, Vector3 p, float around) {
  const float x = std::fabs(p.x);
  const float top = ease(1.700f, 1.758f, p.y), front = ease(0.035f, 0.095f, p.z), nape = 1.0f - ease(1.600f, 1.660f, p.y);
  auto clump = [&](float across, float down, float size) {  // tufts along the strands
    return noiseAt({around * across, (1.80f - p.y) * down + p.z * down * 0.5f, 0.0f}, 1.0f, cut.seed) * size;
  };
  switch (cut.style) {
    case HairStyle::Short:
      return mixf(0.0062f + 0.0014f * cut.b, 0.0142f + 0.0036f * cut.a, top) * (1.0f - 0.50f * nape) + (0.0036f + 0.0030f * cut.c) * front * top +
             clump(9.0f, 28.0f, 0.0022f) * (0.4f + 0.6f * top);
    case HairStyle::Medium: {
      const float over = ease(-0.06f, 0.06f, p.x * cut.part);  // heavier on the side it falls to
      return mixf(0.0125f, 0.0200f + 0.0040f * cut.a, top) * (1.0f - 0.35f * nape) + 0.0060f * front * over + clump(7.0f, 18.0f, 0.0040f);
    }
    case HairStyle::Long:
      return mixf(0.0170f, 0.0140f, top) + 0.0030f * cut.a * top + clump(7.0f, 12.0f, 0.0024f);
    case HairStyle::Afro: {
      // to a ball around the head
      const Vector3 c{0.0f, 1.712f, 0.004f};
      const float r = 0.131f + 0.010f * cut.a;
      const Vector3 d = Vector3Subtract(p, c);
      return std::max(0.010f, r - Vector3Length(d)) * (1.0f - 0.35f * nape) + noiseAt(p, 0.016f, cut.seed) * 0.0035f;
    }
    case HairStyle::Curly:
      return mixf(0.0110f, 0.0270f + 0.0060f * cut.a, top) * (1.0f - 0.35f * nape) + 0.0050f * front * top + noiseAt(p, 0.017f, cut.seed) * 0.0052f +
             noiseAt(p, 0.034f, cut.seed + 5) * 0.0030f;
    case HairStyle::Mohawk: {
      const float crest = std::exp(-(x * x) / (0.0165f * 0.0165f));
      return -0.0016f + (0.040f + 0.010f * cut.a) * crest * ease(1.585f, 1.690f, p.y) * (0.85f + 0.15f * front) + clump(0.4f, 60.0f, 0.004f) * crest;
    }
    case HairStyle::Ponytail:
    case HairStyle::Bun:
      return 0.0052f + 0.0016f * top + clump(11.0f, 5.0f, 0.0012f);
    default: return 0.0f;
  }
}

// How far past the hairline (m, down the skin) the hair of a style falls at a
// place of its edge.
float fall(const Cut& cut, float around, Vector3 edge) {
  const float front = std::max(0.0f, std::cos(around)), side = std::fabs(std::sin(around));
  if (cut.style == HairStyle::Medium) {
    const float over = 0.5f + 0.5f * std::clamp(edge.x * cut.part / 0.05f, -1.0f, 1.0f);
    const float lock = 0.5f + 0.5f * noiseAt({around * 5.0f, 0.0f, 0.0f}, 1.0f, cut.seed + 7);
    return (0.002f + 0.016f * over + 0.004f * cut.b) * (0.45f + 0.9f * lock) * ease(0.50f, 0.86f, front) + 0.008f * ease(0.7f, 0.95f, side);
  }
  if (cut.style == HairStyle::Long) return 0.004f * ease(0.6f, 0.9f, front);
  if (cut.style == HairStyle::Curly) return (0.004f + 0.007f * (0.5f + 0.5f * cut.b)) * ease(0.5f, 0.86f, front);
  if (cut.style == HairStyle::Short) return std::max(0.0f, 0.007f * cut.c) * ease(0.5f, 0.86f, front);
  return 0.0f;
}

// A sheet of vertices in rows and columns: normals from its own shape.
struct Sheet {
  int cols = 0, rows = 0;
  struct V {
    Vector3 p{}, n{};
    Vector2 uv{};
    float strand = 0.0f;                      // which strand (one per centimetre or so)
    float light = 1.0f, root = 0.0f;          // open to the light; 1 at the root .. 0 at the tip
    float thin = 0.0f;                        // 1 where its edge lies on the skin
    std::array<uint8_t, 4> bone{}, weight{};
  };
  std::vector<V> v;
  uint8_t curl = 0;  // 0 straight .. 255 as curly as hair gets
  int seam = -1;     // this column and the next one are the same line (the colours start again there)
  Sheet(int c, int r) : cols(c), rows(r), v(static_cast<size_t>(c) * static_cast<size_t>(r)) {}
  V& at(int c, int r) { return v[static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)]; }

  // Normals from its own shape. (closed: the last column is the first one
  // again; pole: the first row is one point)
  void shape(bool closed, bool pole) {
    for (int r = 0; r < rows; ++r)
      for (int c = 0; c < cols; ++c) {
        int c0 = c - 1, c1 = c + 1;
        if (closed) c0 = c0 < 0 ? cols - 2 : c0, c1 = c1 >= cols ? 1 : c1;
        else c0 = std::max(c0, 0), c1 = std::min(c1, cols - 1);
        if (seam >= 0 && (c == seam || c == seam + 1)) c0 = seam - 1, c1 = seam + 2;
        const int r0 = std::max(r - 1, 0), r1 = std::min(r + 1, rows - 1);
        const Vector3 across = Vector3Subtract(at(c1, r).p, at(c0, r).p), down = Vector3Subtract(at(c, r1).p, at(c, r0).p);
        at(c, r).n = Vector3Normalize(Vector3CrossProduct(down, across));
      }
    if (pole) {
      Vector3 n{};
      for (int c = 0; c < cols; ++c) n = Vector3Add(n, at(c, std::min(1, rows - 1)).n);
      n = Vector3Normalize(n);
      for (int c = 0; c < cols; ++c) at(c, 0).n = n;
    }
  }

  void add(Geometry& g, bool pole = false) {
    const int base = static_cast<int>(g.vertexCount());
    for (const V& q : v) {
      auto byte = [](float x) { return static_cast<uint8_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f)); };
      put(g, q.p, q.n, q.uv, q.strand, kSlotHair, {byte(q.light), byte(q.root), byte(q.thin), curl}, q.bone, q.weight);
    }
    for (int r = 0; r + 1 < rows; ++r)
      for (int c = 0; c + 1 < cols; ++c) {
        if (c == seam) continue;
        const int i = base + r * cols + c;
        const auto a = static_cast<uint16_t>(i), b = static_cast<uint16_t>(i + 1), d = static_cast<uint16_t>(i + cols),
                   e = static_cast<uint16_t>(i + cols + 1);
        if (!(pole && r == 0)) g.idx.insert(g.idx.end(), {a, d, b});
        g.idx.insert(g.idx.end(), {b, d, e});
      }
  }
};

constexpr std::array<uint8_t, 4> kOnHead{kHead, 0, 0, 0}, kAll{255, 0, 0, 0};

// A lock of hair along a curve: the tail and the bun.
void addLock(Geometry& g, const std::vector<Vector3>& path, const std::vector<float>& radius, int sides, Vector2 uv, float strands) {
  Sheet sheet(sides + 1, static_cast<int>(path.size()));
  for (int r = 0; r < sheet.rows; ++r) {
    const size_t k = static_cast<size_t>(r);
    const Vector3 along = Vector3Normalize(Vector3Subtract(path[std::min(k + 1, path.size() - 1)], path[k ? k - 1 : 0]));
    const Vector3 x{1.0f, 0.0f, 0.0f};
    const Vector3 y = Vector3Normalize(Vector3CrossProduct(x, along));  // (round it this way its outside is the front)
    for (int c = 0; c <= sides; ++c) {
      const float t = 2.0f * PI * static_cast<float>(c) / static_cast<float>(sides);
      Sheet::V& v = sheet.at(c, r);
      const Vector3 d = Vector3Add(Vector3Scale(x, std::cos(t)), Vector3Scale(y, std::sin(t)));
      v.p = Vector3Add(path[k], Vector3Scale(d, radius[k]));
      v.uv = uv;
      v.strand = strands * static_cast<float>(c) / static_cast<float>(sides);
      v.root = 1.0f - static_cast<float>(r) / static_cast<float>(sheet.rows - 1);
      v.light = 0.78f + 0.22f * std::max(0.0f, d.y);
      v.bone = kOnHead, v.weight = kAll;
    }
  }
  sheet.shape(true, false);
  sheet.add(g);
}

}  // namespace

// The hairline of a person against the usual one: how far inside it starts
// (m; high foreheads, temples that have thinned out) at a place of the head.
float hairlineShift(uint32_t seed, int age, Vector3 p) {
  const float front = ease(0.045f, 0.085f, p.z), x = std::fabs(p.x);
  const float years = ease(24.0f, 58.0f, static_cast<float>(age));
  const float high = 0.0030f * normalOf(seed, 301) + 0.006f * years;
  const float temples = std::max(0.0f, 0.0035f * normalOf(seed, 302) + 0.003f + 0.022f * years * evenOf(seed, 303));
  const float peak = 0.004f * std::max(0.0f, normalOf(seed, 304));
  return front * (high + temples * ease(0.022f, 0.050f, x) - peak * (1.0f - ease(0.0f, 0.016f, x)));
}

bool fadedSides(uint32_t seed, HairStyle s) {
  const float k = evenOf(seed, 311);
  if (s == HairStyle::Short || s == HairStyle::Buzz) return k < 0.55f;
  if (s == HairStyle::Curly || s == HairStyle::Afro) return k < 0.35f;
  return s == HairStyle::Mohawk;
}

void addHair(const Shape& s, const Appearance& look, uint32_t seed, int age, int level, Geometry& g) {
  if (look.hair == HairStyle::Bald || look.hair == HairStyle::Buzz) return;  // (painted on the skin)
  Cut cut;
  cut.style = look.hair, cut.seed = seed;
  cut.a = std::clamp(normalOf(seed, 321), -1.5f, 1.5f), cut.b = std::clamp(normalOf(seed, 322), -1.5f, 1.5f);
  cut.c = std::clamp(normalOf(seed, 323), -1.5f, 1.5f), cut.part = evenOf(seed, 324) < 0.5f ? -1.0f : 1.0f;
  const bool tied = look.hair == HairStyle::Ponytail || look.hair == HairStyle::Bun;
  const float tilt = (look.hair == HairStyle::Ponytail ? 68.0f : look.hair == HairStyle::Bun ? 42.0f : 24.0f) * DEG2RAD;
  const Net& net = netFor(s.asset, tilt);
  const int stride = level == 0 ? 1 : level == 1 ? 2 : 4, rows = level == 0 ? 17 : level == 1 ? 9 : 5;
  const bool faded = fadedSides(seed, look.hair), longHair = look.hair == HairStyle::Long;

  // where the hair ends, down each column: at the hairline of his own, and
  // past it where it falls over the forehead or the ears
  std::array<float, kAround + 1> line{}, end{};
  for (int c = 0; c <= kAround; ++c) {
    float at = 2.0f;
    for (int k = 2; k < kSteps; ++k) {
      const Node& n = net.at(c, k);
      if (n.tri < 0) break;
      const uint16_t* v = &s.asset.index[static_cast<size_t>(n.tri)];
      const float in = n.scalp - hairlineShift(seed, age, s.asset.pos[v[0]]);
      if (in <= 0.0f) {
        const Node& m = net.at(c, k - 1);
        const float before = std::max(1e-4f, m.scalp - hairlineShift(seed, age, s.asset.pos[s.asset.index[static_cast<size_t>(m.tri)]]));
        at = static_cast<float>(k - 1) + before / (before - in);
        break;
      }
      at = static_cast<float>(k);
    }
    line[static_cast<size_t>(c)] = at;
  }
  // (the corners at the ears, not from one column to the next)
  for (int pass = 0; pass < 2; ++pass) {
    const auto was = line;
    for (int c = 0; c <= kAround; ++c) {
      const float l = was[static_cast<size_t>(c == 0 ? kAround - 1 : c - 1)], r = was[static_cast<size_t>(c == kAround ? 1 : c + 1)];
      line[static_cast<size_t>(c)] = 0.5f * was[static_cast<size_t>(c)] + 0.25f * (l + r);
    }
  }
  for (int c = 0; c <= kAround; ++c) {
    const size_t k = static_cast<size_t>(c);
    const Spot e = spotAt(s, net, c, line[k]);
    const float step = kStep * std::max(0.05f, Vector3Distance(e.base, kInside)), falls = fall(cut, columnAngle(c), e.base);
    // (at the hairline itself there are only the hairs painted on the skin)
    if (falls < 0.001f && !longHair) line[k] = std::max(1.0f, line[k] - 0.0035f / step);
    end[k] = line[k] + falls / step;
  }

  const int cols = kAround / stride + 1;
  // how much of each column of long hair falls to the shoulders (behind the ears)
  auto falls = [&](int c) { return longHair ? ease(1.62f, 1.95f, std::fabs(columnAngle(c * stride))) : 0.0f; };
  Sheet cap(cols, rows + 1);
  cap.curl = look.hair == HairStyle::Afro ? 255 : look.hair == HairStyle::Curly ? 128 : 0;
  for (int c = 0; c < cols; ++c) {
    const int col = c * stride;
    const float around = columnAngle(col), stop = end[static_cast<size_t>(col)], at = line[static_cast<size_t>(col)];
    const Spot edge = spotAt(s, net, col, stop);
    const float over = stop - at;  // steps past the hairline
    for (int r = 0; r <= rows; ++r) {
      const float t = std::min(1.0f, static_cast<float>(r) / static_cast<float>(rows - 1));
      const float step = stop * (1.0f - std::pow(1.0f - t, 1.25f));
      const bool last = r == rows;
      const Spot q = spotAt(s, net, col, last ? stop - std::min(1.2f, 0.5f * over + 0.2f) : step);
      const Vector3 way = wayTo(tilt, around, step * kStep);
      const Vector3 out = Vector3Normalize(Vector3Add(Vector3Scale(q.n, 0.6f), Vector3Scale(way, 0.4f)));
      float thick = thickness(cut, q.base, around);
      const float left = Vector3Distance(q.base, edge.base);  // to the edge
      const float front = ease(0.4f, 0.9f, std::cos(around));
      if (faded && look.hair != HairStyle::Mohawk) thick *= mixf(ease(1.655f, 1.725f, q.base.y + 0.02f * front), 1.0f, 0.12f);
      // the taper at the edge: short over the forehead, long at the neck
      const float taper = longHair ? 0.030f : mixf(0.024f, 0.014f, front) + 0.9f * thick;
      const float in = std::clamp(left / taper, 0.0f, 1.0f);
      const bool hangs = over > 0.3f || longHair;  // hair that falls over the skin ends in the air
      const float lip = longHair ? mixf(mixf(0.12f, 0.04f, front), 0.55f, falls(c)) : hangs ? 0.10f : 0.0f;
      float height = thick > 0.0f ? thick * mixf(lip, 1.0f, 1.0f - std::pow(1.0f - in, 1.8f)) : thick;
      if (lip == 0.0f) height -= 0.0012f * (1.0f - ease(0.0f, 0.35f, in));
      if (last) height = -0.0015f;  // back under it, to the skin
      Sheet::V& v = cap.at(c, r);
      v.p = Vector3Add(q.p, Vector3Scale(out, height));
      if (look.hair == HairStyle::Short || look.hair == HairStyle::Medium) {
        // brushed: up and back over the forehead, or to a side
        const float lift = ease(0.040f, 0.090f, q.base.z) * ease(1.715f, 1.755f, q.base.y) * ease(0.0f, 0.4f, in);
        v.p.y += lift * (look.hair == HairStyle::Short ? 0.0035f * (1.0f + cut.c) : 0.0050f);
        v.p.x += lift * cut.part * (look.hair == HairStyle::Short ? 0.0020f : 0.0090f);
      }
      // the colour: of its place, or of the hair above when it hangs over skin
      const float inside = std::min(step, at - (over > 0.3f || longHair ? 2.5f : 0.0f));
      v.uv = last || inside < step ? spotAt(s, net, col, std::max(0.0f, inside)).uv : q.uv;
      v.strand = static_cast<float>(col) / static_cast<float>(kAround) * 44.0f;
      v.root = 1.0f - t;
      const float bulk = thick > 0.0f ? std::clamp(height / std::max(0.004f, thick), 0.0f, 1.0f) : 0.0f;
      v.light = 0.84f + 0.16f * bulk - 0.10f * (1.0f - ease(1.56f, 1.66f, q.base.y));
      if (last) v.light = longHair ? 0.45f : 0.70f;
      v.thin = last || hangs ? 0.0f : 1.0f - std::clamp(height / 0.0030f, 0.0f, 1.0f);
      // (the flanks of a crest end in the skin, whole: past the back of the
      // head one would see through them)
      if (look.hair == HairStyle::Mohawk) v.thin *= 1.0f - ease(0.5f, 1.0f, in);
      if (hangs && !longHair && r >= rows - 1) v.thin = 0.5f;
      if (longHair && !last) v.thin = (1.0f - falls(c)) * (1.0f - std::clamp(height / 0.0030f, 0.0f, 1.0f));  // (from the forehead it rises out of the skin)
      v.bone = q.bone, v.weight = q.weight;
    }
  }
  constexpr float kAxis = -0.005f;  // (z of the middle of the neck)
  if (longHair)  // straight down from where the head is widest, not along the skull into the nape
    for (int c = 0; c < cols; ++c) {
      float widest = 0.0f;
      for (int r = 1; r < rows; ++r) {
        Vector3& q = cap.at(c, r).p;
        const float wide = std::hypot(q.x, q.z - kAxis);
        widest = std::max(widest, wide);
        const float k = mixf(1.0f, widest / std::max(0.01f, wide), falls(c));
        q.x *= k, q.z = kAxis + (q.z - kAxis) * k;
      }
    }
  for (int r = 0; r <= rows; ++r) {  // (the seam at the back is one line)
    cap.at(cols - 1, r).p = cap.at(0, r).p;
    if (r == 0)
      for (int c = 1; c < cols; ++c) cap.at(c, 0).p = cap.at(0, 0).p;
  }

  const Vector2 dark = spotAt(s, net, kAround / 2, line[kAround / 2] * 0.3f).uv;  // (a place well inside the hair)
  if (tied) {
    const Spot tie = spotAt(s, net, 0, 0.0f);
    const Vector3 out = Vector3Normalize(Vector3Add(tie.n, wayTo(tilt, 0.0f, 0.0f)));
    const int sides = level == 0 ? 12 : level == 1 ? 8 : 5;
    std::vector<Vector3> path;
    std::vector<float> radius;
    if (look.hair == HairStyle::Bun) {
      const int n = level == 0 ? 8 : level == 1 ? 6 : 4;
      const float size = 0.0285f + 0.003f * cut.a;
      const Vector3 mid = Vector3Add(tie.p, Vector3Scale(out, size * 0.80f + 0.004f));
      for (int k = 0; k <= n; ++k) {
        const float t = PI * static_cast<float>(k) / static_cast<float>(n);
        path.push_back(Vector3Add(mid, Vector3Scale(out, -size * std::cos(t))));
        radius.push_back(std::max(0.0008f, size * 1.05f * std::sin(t)));
      }
    } else {
      const int n = level == 0 ? 10 : level == 1 ? 6 : 4;
      const float length = 0.175f + 0.03f * cut.a;
      for (int k = 0; k <= n; ++k) {
        const float t = static_cast<float>(k) / static_cast<float>(n);
        const Vector3 p = Vector3Add(tie.p, Vector3Scale(out, 0.002f + 0.042f * std::sin(std::min(1.0f, 2.0f * t) * PI * 0.5f)));
        path.push_back({p.x, p.y - length * t * t * (1.6f - 0.6f * t), p.z - 0.012f * t});
        radius.push_back(k == n ? 0.0015f : 0.0095f + 0.010f * std::sin(PI * std::min(1.0f, 0.15f + 0.8f * t)));
      }
    }
    addLock(g, path, radius, sides, dark, 14.0f);
  }
  cap.shape(true, true);
  if (longHair) {
    // from the ends of the cap down the neck to the shoulders, behind the
    // ears, and back up on the inside
    const int hang = level == 0 ? 10 : level == 1 ? 6 : 4;
    const float low = 1.500f + 0.018f * cut.b;
    // (from one ear round the back of the head to the other)
    std::vector<int> column;
    for (int c = cols / 2; c < cols; ++c)
      if (falls(c) > 0.0f) column.push_back(c);
    const int back = static_cast<int>(column.size()) - 1;
    for (int c = 0; c < cols / 2; ++c)
      if (falls(c) > 0.0f) column.push_back(c);
    Sheet sheet(static_cast<int>(column.size()), 2 * hang);
    sheet.seam = back;
    for (int i = 0; i < sheet.cols; ++i) {
      const int c = column[static_cast<size_t>(i)], col = c * stride;
      const float around = columnAngle(col), where = falls(c);
      const Sheet::V end = cap.at(c, rows - 1);
      const float plan = std::atan2(end.p.x, end.p.z - kAxis), wide = std::hypot(end.p.x, end.p.z - kAxis);
      const float aside = (plan < 0.0f ? -0.30f : 0.30f) * ease(PI, 1.6f, std::fabs(plan));  // it falls back over the shoulders
      const float reach = mixf(end.p.y, low + 0.010f * noiseAt({2.4f * std::sin(around), 2.4f * std::cos(around), 7.0f}, 1.0f, seed), 0.35f + 0.65f * where);
      for (int r = 1; r <= 2 * hang; ++r) {  // (its first row is the last one of the cap)
        const bool inner = r > hang;
        const float t = static_cast<float>(inner ? 2 * hang - r : r) / static_cast<float>(hang);
        Sheet::V& v = sheet.at(i, r - 1);
        v = end;
        const float y = mixf(end.p.y, reach, t);
        const float wave = 0.0045f * noiseAt({3.6f * std::sin(around), y * 22.0f, 3.6f * std::cos(around)}, 1.0f, seed) * ease(0.0f, 0.3f, t);
        // (wider at the neck, to lie on the shoulders and the back)
        const float r1 = std::max(wide, 0.096f) + 0.012f * ease(1.60f, 1.50f, y) + wave;
        const float w = mixf(wide, r1, ease(0.0f, 0.7f, t)) - (inner ? 0.010f : 0.0f);
        const float way = plan + aside * ease(0.0f, 1.0f, t);
        v.p = {std::sin(way) * w, y, std::cos(way) * w + kAxis};
        v.root = 1.0f - 0.8f * t;
        v.thin = ease(0.60f, 1.0f, t);  // (it ends in points)
        v.light = inner ? 0.42f : end.light - 0.20f * t;
        // the ends rest on the shoulders, whatever the head does
        const float still = 0.75f * ease(1.63f, 1.52f, y);
        const auto held = static_cast<uint8_t>(std::lround(still * 255.0f));
        v.bone = {kHead, kSpine, 0, 0}, v.weight = {static_cast<uint8_t>(255 - held), held, 0, 0};
      }
      cap.at(c, rows) = sheet.at(i, 0);
      if (c == 0 || c == cols - 1) cap.at(cols - 1 - c, rows).p = sheet.at(i, 0).p;
    }
    // (one surface: where the cap goes over into it, both have its normals)
    cap.shape(true, true);
    sheet.shape(false, false);
    for (int i = 0; i < sheet.cols; ++i) {
      Sheet::V &a = cap.at(column[static_cast<size_t>(i)], rows), &b = sheet.at(i, 0);
      a.n = b.n = Vector3Normalize(Vector3Add(a.n, b.n));
    }
    sheet.add(g);
  }
  cap.add(g, true);
}

std::vector<Rooted> addBeard(const Shape& s, const Appearance& look, int level, Geometry& g) {
  std::vector<Rooted> roots;
  if (look.beard == BeardStyle::None || look.beard == BeardStyle::Stubble) return roots;
  const Asset& a = s.asset;
  const Asset::Piece& head = a.piece(Part::Head);
  const size_t first = static_cast<size_t>(head.vertices.first), n = static_cast<size_t>(head.used[static_cast<size_t>(level)]);
  std::vector<float> in(n);
  for (size_t i = 0; i < n; ++i) {
    const size_t k = first + i;
    in[i] = a.color[k][3] > 90 ? -1.0f : beardStyleDepth(a, look.beard, a.pos[k], beardDepth(a, a.uv[k]));
  }
  std::vector<int> at(n, -1);
  auto vertex = [&](uint16_t v) {
    const size_t i = v - first;
    if (at[i] >= 0) return static_cast<uint16_t>(at[i]);
    const Vector3 b = a.pos[v];
    const float chin = ease(1.592f, 1.572f, b.y) * ease(0.040f, 0.110f, b.z);
    float thick = 0.0f;
    switch (look.beard) {
      case BeardStyle::Short: thick = 0.0042f + 0.0025f * chin; break;
      case BeardStyle::Full: thick = 0.0085f + 0.0130f * chin; break;
      case BeardStyle::Goatee: thick = 0.0042f + 0.0065f * chin; break;
      default: thick = 0.0042f; break;  // a moustache
    }
    const float rise = ease(0.0015f, look.beard == BeardStyle::Short || look.beard == BeardStyle::Moustache ? 0.0085f : 0.013f, in[i]);
    const float tuft = 1.0f + 0.22f * noiseAt(b, 0.008f, 77u);
    const float up = rise > 0.0f ? thick * rise * tuft - 0.0008f * (1.0f - rise) : -0.0012f;
    Vector3 off = Vector3Scale(s.nrm[v], up);
    off.y -= 0.35f * rise * thick * chin;  // (it hangs)
    Rooted r;
    r.at = {static_cast<uint16_t>(i), static_cast<uint16_t>(i), static_cast<uint16_t>(i)};
    r.w = {1.0f, 0.0f, 0.0f};
    r.off = off;
    auto byte = [](float x) { return static_cast<uint8_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f)); };
    at[i] = put(g, Vector3Add(s.pos[v], off), s.nrm[v], a.uv[v], (std::fabs(b.x) - b.z) * 80.0f, kSlotBeard,
                {byte(std::min(1.0f, static_cast<float>(a.color[v][0]) / 255.0f * 0.85f + 0.25f * rise)), byte(1.0f - rise), byte(1.0f - up / 0.0016f), 0}, a.bone[v], a.weight[v]);
    roots.push_back(r);
    return static_cast<uint16_t>(at[i]);
  };
  const Asset::Range r = head.indices[static_cast<size_t>(level)];
  for (int i = r.first; i < r.first + r.count; i += 3) {
    const uint16_t* t = &a.index[static_cast<size_t>(i)];
    float most = -1.0f;
    for (int c = 0; c < 3; ++c) most = std::max(most, in[t[c] - first]);
    if (most <= 0.0f) continue;
    const uint16_t v[3] = {vertex(t[0]), vertex(t[1]), vertex(t[2])};
    g.idx.insert(g.idx.end(), {v[0], v[1], v[2]});
  }
  return roots;
}

}  // namespace rsf::render::figure
