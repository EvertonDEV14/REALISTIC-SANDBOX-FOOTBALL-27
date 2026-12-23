#include "render/PlayerModel.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <type_traits>

#include "core/Paths.hpp"
#include "match/BallHold.hpp"
#include "match/MatchTypes.hpp"
#include "render/Gfx.hpp"

namespace rsf::render {

using match::Act;
using match::Body;

namespace {

// ---------------------------------------------------------------------------
// Rest skeleton (metres, 1.80 m tall, facing +Z, left side = +X)
// ---------------------------------------------------------------------------
const Vector3 kJ[kBoneCount] = {
    {0.0f, 0.97f, 0.0f},      // pelvis
    {0.0f, 1.02f, 0.0f},      // spine
    {0.0f, 1.49f, 0.0f},      // head (neck base)
    {0.19f, 1.43f, 0.0f},     // upper arm L (shoulder)
    {0.205f, 1.155f, 0.0f},   // forearm L (elbow)
    {-0.19f, 1.43f, 0.0f},    // upper arm R
    {-0.205f, 1.155f, 0.0f},  // forearm R
    {0.095f, 0.94f, 0.0f},    // thigh L (hip)
    {0.10f, 0.52f, 0.0f},     // shin L (knee)
    {0.10f, 0.085f, 0.0f},    // foot L (ankle)
    {-0.095f, 0.94f, 0.0f},   // thigh R
    {-0.10f, 0.52f, 0.0f},    // shin R
    {-0.10f, 0.085f, 0.0f},   // foot R
};
const Vector3 kWristL{0.21f, 0.885f, 0.0f}, kWristR{-0.21f, 0.885f, 0.0f};
// The head: an ellipsoid sculpted into a skull and a face (headSurface).
const Vector3 kHeadC{0.0f, 1.66f, 0.012f};
const Vector3 kHeadR{0.086f, 0.118f, 0.103f};

Color tag(int group = 0, int style = 0) { return Color{static_cast<unsigned char>(group), static_cast<unsigned char>(style), 0, 255}; }
// A vertex at a joint follows two bones: its own (uv2.x) and `bone2`, which
// pulls it by `w2` (0..1), so the limbs bend smoothly instead of turning as
// rigid pieces. Kept in the vertex colour: b = bone2, a = 255 - 255 * w2
// (a = 255, the default, is one bone); see the player shader and skinOf.
Color tag2(int bone2, float w2, int group = 0, int style = 0) {
  Color c = tag(group, style);
  c.b = static_cast<unsigned char>(bone2);
  c.a = static_cast<unsigned char>(255 - std::lround(std::clamp(w2, 0.0f, 1.0f) * 255.0f));
  return c;
}
Vector2 bs(int bone, int slot) { return {static_cast<float>(bone), static_cast<float>(slot)}; }
uint16_t u16(size_t v) { return static_cast<uint16_t>(v); }

Vector3 lerp3(Vector3 a, Vector3 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }
float sstep(float e0, float e1, float x) {
  float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}
float bump(float x, float c, float w) {
  float d = (x - c) / w;
  return std::exp(-d * d);
}

// Column-vector product a*b (b applied first).
Matrix mul(const Matrix& a, const Matrix& b) { return MatrixMultiply(b, a); }
Matrix T(Vector3 v) { return MatrixTranslate(v.x, v.y, v.z); }
Matrix R(float x, float y, float z) { return mul(mul(MatrixRotateY(y), MatrixRotateX(x)), MatrixRotateZ(z)); }
Vector3 origin(const Matrix& m) { return {m.m12, m.m13, m.m14}; }
// Direction from a bone's frame to figure space, and back.
Vector3 dirOut(const Matrix& m, Vector3 v) {
  return {m.m0 * v.x + m.m4 * v.y + m.m8 * v.z, m.m1 * v.x + m.m5 * v.y + m.m9 * v.z, m.m2 * v.x + m.m6 * v.y + m.m10 * v.z};
}
Vector3 dirIn(const Matrix& m, Vector3 v) {
  return {m.m0 * v.x + m.m1 * v.y + m.m2 * v.z, m.m4 * v.x + m.m5 * v.y + m.m6 * v.z, m.m8 * v.x + m.m9 * v.y + m.m10 * v.z};
}

// Detail of one mesh level. The light level (distant figures and ground
// shadows) keeps every piece and variant, so a figure looks the same at any
// distance, with fewer rings and segments and without the nose and ears.
struct Detail {
  bool light = false;
  int ls = 10;  // limb segments
  int rings(int n) const { return light ? std::max(2, (n + 1) / 2) : n; }
  int extra(int n) const { return light ? n / 3 : n; }  // extra segments of the big pieces
  int fixed(int n) const { return light ? std::max(4, (n * 2 + 2) / 3) : n; }
};

// ---------------------------------------------------------------------------
// Lofted pieces: the body is built from closed cross-sections ("rings")
// joined into smooth surfaces, the way a modeller lofts a limb, with the
// normals taken from the surface itself.
// ---------------------------------------------------------------------------
struct Ring {
  Vector3 c{};                  // centre (bind space)
  float side = 0.05f;           // half width towards the piece's side direction
  float sideIn = -1.0f;         // half width the other way (< 0: the same as side)
  float front = 0.05f;          // half depth of the front half
  float back = 0.05f;           // half depth of the back half
  float n = 2.0f, nBack = 2.0f; // roundness of the front / back half: 2 an ellipse, more squarer
  float nIn = 0.0f;             // roundness of the half on the sideIn side (0: as n / nBack)
  int bone = 0, bone2 = 0;      // skinning (see tag2)
  float w2 = 0.0f;
  float w2Back = -1.0f;         // bone2's pull at the back if >= 0 (w2 then at the front, blended round)
  float v = 0.0f;               // texture v
  bool light = true;            // kept in the light level
};

// Ring of a limb between bones a and b: `w` = how much b moves it (0..1);
// the bone that moves it most is its own.
Ring limbRing(Vector3 c, float side, float front, float back, int a, int b, float w, bool light = true) {
  Ring r;
  r.c = c;
  r.side = side;
  r.front = front;
  r.back = back;
  if (w > 0.5f) r.bone = b, r.bone2 = a, r.w2 = 1.0f - w;
  else r.bone = a, r.bone2 = b, r.w2 = w;
  r.light = light;
  return r;
}

float signedPow(float x, float e) { return x < 0.0f ? -std::pow(-x, e) : std::pow(x, e); }

// Surface through `rings` (in order along the piece), each a closed
// cross-section of `segs` points spanned by `sideDir` and `frontDir`: u = 0
// at the front, growing towards the side. A ring of zero size closes an
// end. Faces point outwards whatever the order of the rings.
void loft(gfx::MeshBuilder& b, const Detail& d, std::vector<Ring> rings, Vector3 sideDir, Vector3 frontDir, int segs, int slot,
          int group = 0, int style = 0) {
  if (d.light && rings.size() > 2) {
    std::vector<Ring> kept;
    for (size_t j = 0; j < rings.size(); ++j)
      if (rings[j].light || j == 0 || j + 1 == rings.size()) kept.push_back(rings[j]);
    rings.swap(kept);
  }
  const int nr = static_cast<int>(rings.size());
  const int stride = segs + 1;
  std::vector<Vector3> P(static_cast<size_t>(nr * stride));
  auto at = [&](int j, int i) -> Vector3& { return P[static_cast<size_t>(j * stride + i)]; };
  for (int j = 0; j < nr; ++j) {
    const Ring& r = rings[static_cast<size_t>(j)];
    for (int i = 0; i <= segs; ++i) {
      float th = 2.0f * PI * static_cast<float>(i % segs) / segs;
      float cs = std::cos(th), sn = std::sin(th);
      bool fr = cs >= 0.0f, in = sn < 0.0f;
      float e = 2.0f / (in && r.nIn > 0.0f ? r.nIn : fr ? r.n : r.nBack);
      float f = (fr ? r.front : r.back) * signedPow(cs, e);
      float s = (in && r.sideIn >= 0.0f ? r.sideIn : r.side) * signedPow(sn, e);
      at(j, i) = Vector3Add(r.c, Vector3Add(Vector3Scale(sideDir, s), Vector3Scale(frontDir, f)));
    }
  }
  // which way round is outwards (from a ring in the middle)
  float turn = 0.0f;
  {
    int j = nr / 2;
    for (int i = 0; i < segs; ++i) {
      Vector3 pu = Vector3Subtract(at(j, (i + 1) % segs), at(j, (i + segs - 1) % segs));
      Vector3 pv = Vector3Subtract(at(std::min(j + 1, nr - 1), i), at(std::max(j - 1, 0), i));
      turn += Vector3DotProduct(Vector3CrossProduct(pu, pv), Vector3Subtract(at(j, i), rings[static_cast<size_t>(j)].c));
    }
  }
  const float sgn = turn < 0.0f ? -1.0f : 1.0f;
  size_t base = b.vertexCount();
  for (int j = 0; j < nr; ++j) {
    const Ring& r = rings[static_cast<size_t>(j)];
    for (int i = 0; i <= segs; ++i) {
      int ii = i % segs;
      Vector3 pu = Vector3Subtract(at(j, (ii + 1) % segs), at(j, (ii + segs - 1) % segs));
      Vector3 pv = Vector3Subtract(at(std::min(j + 1, nr - 1), ii), at(std::max(j - 1, 0), ii));
      Vector3 n = Vector3Scale(Vector3CrossProduct(pu, pv), sgn);
      if (Vector3Length(pu) < 1e-5f) {  // a closed end: along the piece, outwards
        const Ring& o = rings[static_cast<size_t>(j == 0 ? 1 : j - 1)];
        n = Vector3Subtract(r.c, o.c);
      }
      n = Vector3Normalize(n);
      int b1 = r.bone, b2 = r.bone2;
      float w = r.w2;
      if (r.w2Back >= 0.0f) {
        w += (r.w2Back - r.w2) * (0.5f - 0.5f * std::cos(2.0f * PI * static_cast<float>(ii) / segs));
        if (w > 0.5f) std::swap(b1, b2), w = 1.0f - w;  // its own bone: the one that moves it most
      }
      b.vertex(at(j, i), n, {static_cast<float>(i) / segs, r.v}, tag2(b2, w, group, style), bs(b1, slot));
    }
  }
  for (int j = 0; j + 1 < nr; ++j)
    for (int i = 0; i < segs; ++i) {
      size_t a = base + static_cast<size_t>(j * stride + i);
      if (sgn > 0.0f) b.quadIdx(u16(a), u16(a + 1), u16(a + stride + 1), u16(a + stride));
      else b.quadIdx(u16(a), u16(a + stride), u16(a + stride + 1), u16(a + 1));
    }
}

// Ellipsoid on one bone (filling a joint, a bun...), uv v fixed at `v`.
void blob(gfx::MeshBuilder& b, Vector3 c, Vector3 r, int rings, int segs, Color col, Vector2 uv2, float v) {
  size_t first = b.vertexCount();
  b.ellipsoid(c, r, rings, segs, col, uv2);
  b.setUv(first, {0.0f, v});
}

// ---------------------------------------------------------------------------
// The head
// ---------------------------------------------------------------------------
// A point of the head (bind space) by latitude and longitude (lon 0 = the
// face, growing towards +X; lat -pi/2..pi/2): an ellipsoid sculpted into a
// skull and a face, with the features where the painted face has them
// (buildHeadImage: eyes on the equator, brows at lat 0.17, the mouth at lat
// -0.49): a jaw narrowing to the chin, the chin, cheekbones, the brow over
// the hollows of the eyes, the back of the skull, the neck under it.
Vector3 headSurface(float lat, float lon) {
  float cl = std::cos(lat), sl = std::sin(lat);
  float front = std::max(0.0f, std::cos(lon)), back = std::max(0.0f, -std::cos(lon));
  // (eased where they reach 0, at the sides, so that nothing creases there)
  float frontS = front * front * (3.0f - 2.0f * front), backS = back * back * (3.0f - 2.0f * back);
  float x = kHeadR.x * std::sin(lon) * cl, y = kHeadR.y * sl, z = kHeadR.z * std::cos(lon) * cl;
  // a broad, flat face rather than an egg's point: wider between the front
  // and the sides, at the height of the face
  float face = sstep(-1.25f, -0.45f, lat) * (1.0f - sstep(0.45f, 1.1f, lat));
  float diag = 2.0f * std::sin(lon) * front;  // sin(2 lon) on the face side, 0 behind
  x *= 1.0f + 0.11f * face * diag * diag;
  z *= 1.0f - 0.05f * face * std::pow(front, 6.0f);
  // the jaw: the lower face narrows to the chin
  float jaw = sstep(-0.3f, -1.25f, lat);
  x *= 1.0f - 0.20f * jaw * (0.4f + 0.6f * frontS);
  // the chin, forward and a little square
  z += 0.011f * std::pow(front, 4.0f) * bump(lat, -1.08f, 0.22f);
  y -= 0.005f * std::pow(front, 4.0f) * bump(lat, -1.2f, 0.2f);
  // brow ridge over the eyes, the hollows of the eyes, cheekbones
  z += 0.006f * std::pow(front, 3.0f) * bump(lat, 0.2f, 0.11f);
  float eyes = bump(lat, 0.02f, 0.11f) * (bump(lon, 0.4f, 0.17f) + bump(lon, -0.4f, 0.17f));
  float cheeks = bump(lat, -0.2f, 0.17f) * (bump(lon, 0.95f, 0.3f) + bump(lon, -0.95f, 0.3f));
  Vector3 radial = Vector3Normalize({x, y, z});
  float out = 0.004f * cheeks - 0.007f * eyes;
  x += radial.x * out, y += radial.y * out, z += radial.z * out;
  // the back of the skull, and the back of the lower head going into the neck
  z -= 0.008f * back * back * bump(lat, 0.18f, 0.45f);
  // (cos(lat) is a hair below 0 at the poles in float: no square root of it
  // there, the crown and the point under the chin would not be numbers)
  z += 0.03f * backS * sstep(-0.35f, -1.3f, lat) * std::sqrt(std::max(cl, 0.0f));
  // a slightly flatter crown
  y -= 0.007f * std::pow(std::max(0.0f, sl), 6.0f);
  return {kHeadC.x + x, kHeadC.y + y, kHeadC.z + z};
}

// Outward normal of the head at (lat, lon).
Vector3 headNormal(float lat, float lon) {
  const float e = 0.006f;
  Vector3 du = Vector3Subtract(headSurface(lat, lon + e), headSurface(lat, lon - e));
  Vector3 dv = Vector3Subtract(headSurface(lat + e, lon), headSurface(lat - e, lon));
  Vector3 n = Vector3CrossProduct(du, dv);
  if (Vector3Length(n) < 1e-9f) n = Vector3Subtract(headSurface(lat, lon), kHeadC);  // the poles
  return Vector3Normalize(n);
}

// Patch of a surface `grow(lat, lon)` out from the head (the head itself,
// hair, beards): lat from latLow(lon) to latHigh(lon), lon from lon0 to lon1
// (the edges follow the rows and columns, so they are clean lines), normals
// from the grown surface. uv as on an ellipsoid (u = (lon + pi) / 2pi, v =
// (lat + pi/2) / pi), so the painted face and hair keep their place.
template <typename LatLow, typename LatHigh, typename Grow>
void headPatch(gfx::MeshBuilder& b, LatLow latLow, LatHigh latHigh, float lon0, float lon1, int rings, int segs, Grow grow, Color col,
               Vector2 uv2) {
  auto F = [&](float lat, float lon) { return Vector3Add(headSurface(lat, lon), Vector3Scale(headNormal(lat, lon), grow(lat, lon))); };
  size_t base = b.vertexCount();
  const float e = 0.004f;
  for (int j = 0; j <= rings; ++j)
    for (int i = 0; i <= segs; ++i) {
      float lon = lon0 + (lon1 - lon0) * i / segs;
      float l0 = latLow(lon), l1 = latHigh(lon);
      float lat = l0 + (l1 - l0) * j / rings;
      Vector3 p = F(lat, lon);
      Vector3 n = Vector3CrossProduct(Vector3Subtract(F(lat, lon + e), F(lat, lon - e)), Vector3Subtract(F(lat + e, lon), F(lat - e, lon)));
      if (Vector3Length(n) < 1e-9f || lat > PI / 2 - 0.01f) n = headNormal(lat, lon);
      b.vertex(p, Vector3Normalize(n), {(lon + PI) / (2 * PI), (lat + PI / 2) / PI}, col, uv2);
    }
  int stride = segs + 1;
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < segs; ++i) {
      size_t a = base + static_cast<size_t>(j * stride + i);
      b.quadIdx(u16(a), u16(a + 1), u16(a + stride + 1), u16(a + stride));
    }
}

// Hair cap over the head from a hairline higher on the forehead (latFront)
// than on the nape (latBack): `grow` thick, thinning out over `band` (rad)
// to `edgeMin` of that at the hairline (no helmet edge), `topBoost` more on
// the crown; `wave` (0..1) curls.
void scalp(gfx::MeshBuilder& b, int style, float grow, float latFront, float latBack, float topBoost, int segs, int rings,
           float wave = 0.0f, float band = 0.32f, float edgeMin = 0.4f) {
  auto low = [latFront, latBack](float lon) {
    float f = 0.5f + 0.5f * std::cos(lon);  // 1 at the front, 0 at the back
    return latBack + (latFront - latBack) * f;
  };
  auto g = [&](float lat, float lon) {
    float edge = sstep(low(lon) - 0.02f, low(lon) + band, lat);
    float curls = wave > 0.0f ? wave * edge * (0.5f + 0.5f * std::sin(lat * 15.0f + 1.7f * std::sin(lon * 4.0f)) * std::sin(lon * 12.0f + lat * 4.0f))
                              : 0.0f;
    return std::max(0.0022f, (grow + curls * 0.012f) * (edgeMin + (1.0f - edgeMin) * edge)) +
           topBoost * std::pow(std::max(0.0f, std::sin(lat)), 2.0f);
  };
  headPatch(b, low, [](float) { return PI / 2; }, -PI, PI, rings, segs, g, tag(1, style), bs(kHead, kSlotHair));
}

// The line under which a beard grows on the cheeks: from the sideburns
// (by the middle of the ears) down to the corners of the mouth; `a` = |lon|.
float cheekLine(float a) { return -0.40f + 0.30f * sstep(0.42f, 1.42f, a); }

// A piece of beard over the head between lat lo(lon)..hi(lon) and lon -w..w
// (its edges follow the rows and columns: clean lines along the skin),
// `grow` thick and thinning to 1.5 mm at the edges, `chinDrop` more under
// the chin.
template <typename Lo, typename Hi>
void beardPatch(gfx::MeshBuilder& b, const Detail& d, int style, float grow, float chinDrop, float w, Lo lo, Hi hi, int rings, int segs) {
  auto g = [&](float lat, float lon) {
    float edge = sstep(hi(lon), hi(lon) - 0.1f, lat) * sstep(lo(lon), lo(lon) + 0.1f, lat) * sstep(w, w - 0.12f, std::fabs(lon));
    return 0.0015f + (grow - 0.0015f) * edge + chinDrop * edge * sstep(-0.95f, -1.35f, lat);
  };
  headPatch(b, lo, hi, -w, w, d.rings(rings), d.fixed(segs), g, tag(2, style), bs(kHead, kSlotBeard));
}

// A beard style: the jaw and cheeks up to the cheek line (or the chin only),
// leaving the lips clear, and the moustache over the upper lip.
void beard(gfx::MeshBuilder& b, const Detail& d, int style, float grow, float chinDrop, bool cheeks, bool chin, bool moustache) {
  if (cheeks || chin) {
    auto lo = [](float) { return -1.45f; };
    auto hi = [cheeks](float lon) {
      float a = std::fabs(lon);
      return cheeks ? -0.59f + (cheekLine(a) + 0.59f) * sstep(0.40f, 0.58f, a) : -0.59f;
    };
    beardPatch(b, d, style, grow, chinDrop, cheeks ? 1.5f : 0.36f, lo, hi, 10, cheeks ? 28 : 10);
  }
  if (moustache)
    beardPatch(b, d, style, grow * 0.9f, 0.0f, 0.46f, [](float) { return -0.47f; }, [](float) { return -0.335f; }, 3, 10);
}

void buildMesh(gfx::MeshBuilder& b, int seg, bool light) {
  Detail d;
  d.light = light;
  d.ls = light ? 6 : std::max(6, seg);
  const int ls = d.ls;
  const Vector3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};

  // ---- Torso (shirt), tucked into the shorts: a chest, shoulder blades and
  // the slope of the shoulders up to a ribbed neckline. v: 0 at the waist,
  // 1 at the neckline (the top 6% is the collar, see the player shader).
  {
    struct S {
      float y, rx, f, bk, cz, n;
      bool light;
    };
    const S t[] = {
        {0.93f, 0.146f, 0.097f, 0.098f, 0.000f, 2.2f, true},   {1.00f, 0.150f, 0.099f, 0.100f, 0.000f, 2.25f, false},
        {1.09f, 0.158f, 0.106f, 0.106f, 0.003f, 2.3f, true},   {1.19f, 0.166f, 0.113f, 0.109f, 0.005f, 2.35f, false},
        {1.28f, 0.172f, 0.120f, 0.112f, 0.006f, 2.45f, true},  {1.35f, 0.176f, 0.118f, 0.117f, 0.003f, 2.6f, false},
        {1.41f, 0.182f, 0.106f, 0.118f, -0.004f, 2.8f, true},  {1.445f, 0.184f, 0.094f, 0.104f, -0.008f, 2.7f, false},
        {1.472f, 0.158f, 0.080f, 0.088f, -0.009f, 2.4f, true}, {1.492f, 0.112f, 0.068f, 0.072f, -0.007f, 2.1f, false},
        {1.501f, 0.074f, 0.062f, 0.064f, -0.005f, 2.0f, true},
    };
    std::vector<Ring> rings;
    for (const S& s : t) {
      Ring r;
      r.c = {0.0f, s.y, s.cz};
      r.side = s.rx;
      r.front = s.f;
      r.back = s.bk;
      r.n = r.nBack = s.n;
      r.bone = kSpine;
      r.bone2 = kPelvis;
      r.w2 = 0.45f * sstep(1.06f, 0.93f, s.y);  // the waist follows the hips a little
      r.v = s.y <= 1.445f ? (s.y - 0.93f) / 0.575f * 1.04f : 0.92f + 0.02f * (s.y - 1.445f) / 0.047f;
      r.light = s.light;
      rings.push_back(r);
    }
    // the collar: a rib round the neck and its inside going down into the shirt
    Ring c1 = rings.back();
    c1.c.y = 1.509f, c1.side = 0.066f, c1.front = 0.057f, c1.back = 0.059f, c1.v = 0.99f;
    Ring c2 = c1;
    c2.c.y = 1.497f, c2.side = 0.059f, c2.front = 0.051f, c2.back = 0.053f;
    rings.back().v = 0.95f;
    rings.push_back(c1);
    rings.push_back(c2);
    loft(b, d, rings, X, Z, ls + d.extra(8), kSlotShirt);
  }
  // ---- Shorts: the crotch between their two halves (see the legs), seen
  // only where the legs part ----
  {
    const float t[][4] = {{0.95f, 0.10f, 0.09f, 0.10f}, {0.90f, 0.085f, 0.075f, 0.085f}, {0.87f, 0.06f, 0.05f, 0.06f},
                          {0.845f, 0.035f, 0.03f, 0.035f}, {0.835f, 0.0f, 0.0f, 0.0f}};
    std::vector<Ring> rings;
    for (const auto& s : t) {
      Ring r;
      r.c = {0.0f, s[0], 0.0f};
      r.side = s[1], r.front = s[2], r.back = s[3];
      r.bone = kPelvis;
      rings.push_back(r);
    }
    loft(b, d, rings, X, Z, ls, kSlotShorts);
  }
  // ---- Neck: from inside the collar up under the jaw, turning with the
  // head above and with the shoulders below ----
  {
    std::vector<Ring> rings;
    const float t[][4] = {{1.44f, 0.060f, 0.052f, 0.060f}, {1.49f, 0.055f, 0.050f, 0.055f}, {1.54f, 0.051f, 0.051f, 0.050f},
                          {1.59f, 0.050f, 0.052f, 0.050f}, {1.625f, 0.046f, 0.046f, 0.046f}};
    for (const auto& s : t) {
      Ring r = limbRing({0.0f, s[0], s[0] > 1.6f ? 0.004f : 0.0f}, s[1], s[2], s[3], kSpine, kHead, sstep(1.45f, 1.6f, s[0]));
      rings.push_back(r);
    }
    loft(b, d, rings, X, Z, ls, kSlotSkin);
  }
  // ---- Head, nose and ears ----
  headPatch(b, [](float) { return -PI / 2; }, [](float) { return PI / 2; }, -PI, PI, d.rings(16), ls + d.extra(12),
            [](float, float) { return 0.0f; }, tag(), bs(kHead, kSlotFace));
  if (!light) {  // a pixel or two at a distance
    // nose: from the bridge between the eyes down to the tip and the wings
    std::vector<Ring> rings;
    const float t[][5] = {{1.674f, 0.0068f, 0.0030f, 0.006f, -0.006f}, {1.657f, 0.0078f, 0.0075f, 0.006f, -0.003f},
                          {1.641f, 0.0090f, 0.0122f, 0.006f, 0.000f},  {1.629f, 0.0117f, 0.0148f, 0.006f, 0.001f},
                          {1.620f, 0.0130f, 0.0118f, 0.006f, -0.001f}, {1.615f, 0.0076f, 0.0056f, 0.006f, -0.004f},
                          {1.613f, 0.0010f, 0.0010f, 0.001f, -0.005f}};
    for (const auto& s : t) {
      float lat = std::asin(std::clamp((s[0] - kHeadC.y) / kHeadR.y, -1.0f, 1.0f));
      Vector3 face = headSurface(lat, 0.0f);
      Ring r;
      r.c = {0.0f, s[0], face.z + s[4]};
      r.side = s[1], r.front = s[2], r.back = s[3];
      r.bone = kHead;
      rings.push_back(r);
    }
    loft(b, d, rings, X, Z, 8, kSlotSkin);
    // ears: a shell leaning back, its rim out from the head
    for (int s = -1; s <= 1; s += 2) {
      size_t first = b.vertexCount();
      b.ellipsoid({0, 0, 0}, {0.010f, 0.030f, 0.0175f}, 5, 8, tag(), bs(kHead, kSlotSkin));
      Vector3 at = headSurface(-0.08f, s * PI / 2);
      b.transform(first, mul(T({at.x + s * 0.004f, at.y, at.z - 0.006f}), mul(MatrixRotateX(-0.22f), MatrixRotateY(-s * 0.25f))));
    }
  }
  // ---- Hair styles (group 1, style = HairStyle) ----
  const int hs = ls + d.extra(10), hr = d.rings(9);
  scalp(b, 1, 0.004f, 0.62f, -0.32f, 0.0f, hs, hr);    // buzz
  scalp(b, 2, 0.011f, 0.55f, -0.38f, 0.007f, hs, hr);  // short
  scalp(b, 3, 0.019f, 0.45f, -0.62f, 0.010f, hs, hr);  // medium
  scalp(b, 4, 0.019f, 0.47f, -0.74f, 0.008f, hs, hr);  // long: cap + hair down the back
  {
    // hair falling from round the back of the head, from where it is widest,
    // onto the upper back: an outside and an inside face, thinner and shorter
    // towards its edges behind the ears; the lower part follows the back
    const int cs = d.fixed(16), cr = d.rings(7);
    const float lonA = 1.3f, latTop = 0.15f;
    auto curtain = [&](float t, float a, float in) {
      float lon = PI + lonA * a, edge = 1.0f - a * a;
      Vector3 top = Vector3Add(headSurface(latTop, lon), Vector3Scale(headNormal(latTop, lon), 0.021f));  // on the cap
      Vector3 out{std::sin(lon), 0.0f, std::cos(lon)};
      float len = 0.13f + 0.12f * edge;
      float o = 0.032f * t * t * (0.4f + 0.6f * edge) - in * 0.011f * (1.0f - 0.5f * t) * (0.3f + 0.7f * edge);
      return Vector3Add(Vector3Add(top, Vector3Scale(out, o)), Vector3{0.0f, -len * t, 0.0f});
    };
    for (int face = 0; face < 2; ++face) {
      size_t base = b.vertexCount();
      float in = static_cast<float>(face);
      for (int j = 0; j <= cr; ++j)
        for (int i = 0; i <= cs; ++i) {
          float t = static_cast<float>(j) / cr, a = -1.0f + 2.0f * i / cs, lon = PI + lonA * a;
          const float e = 0.01f;
          Vector3 n = Vector3CrossProduct(Vector3Subtract(curtain(t, a + e, in), curtain(t, a - e, in)),
                                          Vector3Subtract(curtain(t + e, a, in), curtain(t - e, a, in)));
          if (Vector3DotProduct(n, Vector3{std::sin(lon), 0.0f, std::cos(lon)}) < 0.0f) n = Vector3Negate(n);  // away from the head
          if (face == 1) n = Vector3Negate(n);
          b.vertex(curtain(t, a, in), Vector3Normalize(n), {(lon + PI) / (2 * PI), 0.3f * (1.0f - t)},
                   tag2(kSpine, 0.6f * sstep(0.3f, 1.0f, t), 1, 4), bs(kHead, kSlotHair));
        }
      int stride = cs + 1;
      for (int j = 0; j < cr; ++j)
        for (int i = 0; i < cs; ++i) {
          size_t a = base + static_cast<size_t>(j * stride + i);
          if (face == 0) b.quadIdx(u16(a), u16(a + stride), u16(a + stride + 1), u16(a + 1));
          else b.quadIdx(u16(a), u16(a + 1), u16(a + stride + 1), u16(a + stride));
        }
    }
  }
  scalp(b, 5, 0.05f, 0.40f, -0.66f, 0.014f, ls + d.extra(14), d.rings(11), 0.0f, 0.9f, 0.12f);  // afro: a round volume
  scalp(b, 6, 0.022f, 0.48f, -0.50f, 0.008f, light ? hs : ls + 24, light ? hr : 14, light ? 0.0f : 1.0f);  // curly
  {  // mohawk: shaved sides and a crest from the forehead to the nape
    scalp(b, 7, 0.0035f, 0.62f, -0.32f, 0.0f, hs, hr);
    const int cn = d.fixed(16), cw = d.fixed(6);
    size_t base = b.vertexCount();
    auto crest = [&](float t, float s) {
      // along the middle of the head from the forehead (t 0) to the nape (t 1)
      float lat = 0.75f + (PI - 0.75f + 0.35f) * t;  // over the top and down the back
      float lt = lat > PI / 2 ? PI - lat : lat;
      float lon = lat > PI / 2 ? PI : 0.0f;
      Vector3 p = headSurface(lt, lon), n = headNormal(lt, lon);
      float h = 0.038f * std::sin(PI * std::clamp(t * 1.1f, 0.0f, 1.0f)) + 0.006f;
      float w = 0.017f;
      float a = s * PI;  // -pi..pi round the crest
      return Vector3Add(Vector3Add(p, Vector3Scale(n, h * std::max(0.0f, std::cos(a * 0.5f)))), Vector3{w * std::sin(a * 0.5f), 0.0f, 0.0f});
    };
    for (int j = 0; j <= cn; ++j)
      for (int i = 0; i <= cw; ++i) {
        float t = static_cast<float>(j) / cn, s = -1.0f + 2.0f * i / cw;
        Vector3 p = crest(t, s);
        Vector3 n = Vector3CrossProduct(Vector3Subtract(crest(t, s + 0.02f), crest(t, s - 0.02f)),
                                        Vector3Subtract(crest(t + 0.01f, s), crest(t - 0.01f, s)));
        b.vertex(p, Vector3Normalize(n), {0.5f, 0.9f}, tag(1, 7), bs(kHead, kSlotHair));
      }
    int stride = cw + 1;
    for (int j = 0; j < cn; ++j)
      for (int i = 0; i < cw; ++i) {
        size_t a = base + static_cast<size_t>(j * stride + i);
        b.quadIdx(u16(a), u16(a + 1), u16(a + stride + 1), u16(a + stride));
      }
  }
  {  // ponytail: a tapering tail from the crown down the back, and its band
    scalp(b, 8, 0.014f, 0.50f, -0.42f, 0.004f, hs, hr);
    std::vector<Ring> rings;
    const float t[][4] = {{1.725f, -0.098f, 0.022f, 0.0f}, {1.70f, -0.118f, 0.026f, 0.0f}, {1.64f, -0.138f, 0.024f, 0.0f},
                          {1.58f, -0.150f, 0.020f, 0.0f},  {1.52f, -0.158f, 0.014f, 0.0f}, {1.49f, -0.160f, 0.002f, 0.0f}};
    for (const auto& s : t) {
      Ring r;
      r.c = {0.0f, s[0], s[1]};
      r.side = s[2], r.front = s[2] * 0.85f, r.back = s[2] * 0.85f;
      r.bone = kHead;
      r.v = 0.3f;
      rings.push_back(r);
    }
    loft(b, d, rings, X, Z, d.fixed(8), kSlotHair, 1, 8);
  }
  {  // bun
    scalp(b, 9, 0.012f, 0.50f, -0.42f, 0.004f, hs, hr);
    blob(b, {0.0f, 1.772f, -0.07f}, {0.048f, 0.042f, 0.048f}, d.rings(6), d.fixed(10), tag(1, 9), bs(kHead, kSlotHair), 0.9f);
  }
  // ---- Beards (group 2, style = BeardStyle) ----
  beard(b, d, 1, 0.0022f, 0.0f, true, true, true);    // stubble
  beard(b, d, 2, 0.008f, 0.006f, false, true, true);  // goatee
  beard(b, d, 3, 0.007f, 0.004f, true, true, true);   // short
  beard(b, d, 4, 0.015f, 0.02f, true, true, true);    // full
  beard(b, d, 5, 0.008f, 0.0f, false, false, true);   // moustache

  // ---- Arms: a sleeve over the shoulder, the arm bending smoothly at the
  // elbow, hands with a thumb and the fingers together ----
  for (int side = 0; side < 2; ++side) {
    float sx = side == 0 ? 1.0f : -1.0f;
    int upper = side == 0 ? kUpperArmL : kUpperArmR;
    int fore = side == 0 ? kForearmL : kForearmR;
    Vector3 sh = kJ[upper], el = kJ[fore];
    Vector3 wr = side == 0 ? kWristL : kWristR;
    Vector3 out{sx, 0.0f, 0.0f};
    auto along = [&](float t) { return t <= 1.0f ? lerp3(sh, el, t) : lerp3(el, wr, t - 1.0f); };  // 0 shoulder, 1 elbow, 2 wrist
    // sleeve: a rounded cap over the shoulder, held by the shoulders at the
    // top and turning with the arm below, down to the hem
    {
      std::vector<Ring> rings;
      // (y, centre, out, in towards the neck, front and back, shoulders' hold):
      // the top inside the shoulder, the deltoid rounding out of its side
      const float cap[][6] = {{1.448f, 0.174f, 0.010f, 0.010f, 0.010f, 0.75f}, {1.440f, 0.180f, 0.028f, 0.036f, 0.026f, 0.6f},
                              {1.426f, 0.185f, 0.044f, 0.056f, 0.040f, 0.42f}, {1.408f, 0.189f, 0.053f, 0.066f, 0.050f, 0.25f}};
      for (const auto& c : cap) {
        Ring r = limbRing({sx * c[1], c[0], -0.002f}, c[2], c[4], c[4] * 0.98f, upper, kSpine, c[5]);
        r.sideIn = c[3];
        r.v = 0.1f * (1.448f - c[0]) / 0.06f;
        rings.push_back(r);
      }
      const float t[][4] = {{0.15f, 0.057f, 0.056f, 0.056f}, {0.32f, 0.055f, 0.054f, 0.053f}, {0.48f, 0.053f, 0.052f, 0.051f},
                            {0.56f, 0.0525f, 0.0515f, 0.0505f}, {0.55f, 0.047f, 0.047f, 0.046f}};
      for (const auto& c : t) {
        Ring r = limbRing(along(c[0]), c[1], c[2], c[3], upper, kSpine, 0.0f);
        r.v = std::min(1.0f, 0.1f + 0.9f * c[0] / 0.56f);
        rings.push_back(r);
      }
      loft(b, d, rings, out, Z, ls, kSlotSleeve);
    }
    // the arm: biceps, the elbow, the forearm flattening to the wrist
    // (skin, or the keeper's long sleeve)
    {
      std::vector<Ring> rings;
      const float t[][5] = {{0.42f, 0.050f, 0.050f, 0.050f, 1},  {0.62f, 0.047f, 0.052f, 0.048f, 0}, {0.80f, 0.044f, 0.047f, 0.045f, 1},
                            {0.92f, 0.041f, 0.042f, 0.043f, 0},  {1.0f, 0.040f, 0.040f, 0.044f, 1},  {1.1f, 0.042f, 0.041f, 0.042f, 0},
                            {1.3f, 0.039f, 0.043f, 0.040f, 1},   {1.55f, 0.033f, 0.037f, 0.034f, 0}, {1.8f, 0.026f, 0.032f, 0.029f, 1},
                            {2.0f, 0.022f, 0.028f, 0.026f, 1}};
      for (const auto& s : t) rings.push_back(limbRing(along(s[0]), s[1], s[2], s[3], upper, fore, sstep(0.88f, 1.12f, s[0]), s[4] > 0.5f));
      loft(b, d, rings, out, Z, ls, kSlotForearm);
      if (!light) blob(b, el, {0.036f, 0.036f, 0.036f}, 4, 8, tag(), bs(fore, kSlotForearm), 0.5f);  // keeps the elbow round when bent
    }
    // hand: the palm towards the thigh, the thumb in front, the fingers
    // together and a little bent (skin, or the keeper's gloves)
    {
      std::vector<Ring> rings;
      const float t[][6] = {{0.893f, 0.019f, 0.025f, 0.023f, 0.000f, 0.001f}, {0.868f, 0.0185f, 0.034f, 0.030f, 0.000f, 0.004f},
                            {0.840f, 0.0175f, 0.039f, 0.035f, -0.001f, 0.006f}, {0.810f, 0.0160f, 0.040f, 0.036f, -0.002f, 0.006f},
                            {0.787f, 0.0135f, 0.037f, 0.034f, -0.005f, 0.006f}, {0.764f, 0.0120f, 0.033f, 0.031f, -0.010f, 0.007f},
                            {0.745f, 0.0105f, 0.028f, 0.027f, -0.016f, 0.008f}, {0.734f, 0.0075f, 0.019f, 0.018f, -0.020f, 0.008f},
                            {0.729f, 0.0010f, 0.003f, 0.003f, -0.022f, 0.008f}};
      for (const auto& s : t) {
        Ring r;
        r.c = {wr.x + sx * s[4], s[0], wr.z + s[5]};
        r.side = s[1], r.front = s[2], r.back = s[3], r.n = r.nBack = 2.6f;
        r.bone = fore;
        r.light = rings.size() % 2 == 0;
        rings.push_back(r);
      }
      loft(b, d, rings, out, Z, light ? 6 : std::max(8, ls - 2), kSlotGloves);
      if (!light) {  // (a pixel at a distance)
        std::vector<Ring> thumb;
        const float th[][4] = {{0.868f, 0.012f, 0.000f, 0.020f}, {0.846f, 0.0115f, -0.004f, 0.031f}, {0.824f, 0.0105f, -0.007f, 0.040f},
                               {0.806f, 0.0095f, -0.009f, 0.046f}, {0.797f, 0.0060f, -0.010f, 0.049f}, {0.793f, 0.0010f, -0.010f, 0.050f}};
        for (const auto& s : th) {
          Ring r;
          r.c = {wr.x + sx * s[2], s[0], wr.z + s[3]};
          r.side = s[1], r.front = s[1], r.back = s[1];
          r.bone = fore;
          thumb.push_back(r);
        }
        loft(b, d, thumb, out, Z, 6, kSlotGloves);
      }
    }
  }
  // ---- Legs: thighs under the shorts, the knee bending smoothly, socks over
  // the shins and calves, boots with a heel, an instep and a toe ----
  for (int side = 0; side < 2; ++side) {
    float sx = side == 0 ? 1.0f : -1.0f;
    int thigh = side == 0 ? kThighL : kThighR;
    int shin = side == 0 ? kShinL : kShinR;
    int foot = side == 0 ? kFootL : kFootR;
    Vector3 hip = kJ[thigh], knee = kJ[shin], ankle = kJ[foot];
    Vector3 out{sx, 0.0f, 0.0f};
    auto legAt = [&](float y, float dz) {  // on the line hip - knee - ankle at height y
      Vector3 p = y >= knee.y ? lerp3(knee, hip, (y - knee.y) / (hip.y - knee.y)) : lerp3(ankle, knee, (y - ankle.y) / (knee.y - ankle.y));
      p.z += dz;
      return p;
    };
    // the leg: thigh, knee, the top of the calf into the sock
    {
      std::vector<Ring> rings;
      const float t[][6] = {{0.84f, 0.086f, 0.087f, 0.088f, 0.000f, 1},  {0.80f, 0.085f, 0.087f, 0.085f, 0.002f, 0},
                            {0.76f, 0.084f, 0.086f, 0.082f, 0.004f, 1},
                            {0.68f, 0.077f, 0.080f, 0.075f, 0.005f, 0},  {0.61f, 0.068f, 0.071f, 0.065f, 0.004f, 1},
                            {0.565f, 0.060f, 0.063f, 0.058f, 0.003f, 0}, {0.52f, 0.056f, 0.059f, 0.054f, 0.002f, 1},
                            {0.485f, 0.053f, 0.055f, 0.056f, 0.000f, 0}, {0.45f, 0.052f, 0.053f, 0.058f, -0.003f, 1}};
      for (const auto& s : t) {
        Ring r = limbRing(legAt(s[0], s[4]), s[1], s[2], s[3], thigh, shin, sstep(0.57f, 0.47f, s[0]), s[5] > 0.5f);
        if (s[0] > 0.78f) {
          // under the shorts the hips hold it as much as they hold the shorts
          // there, so that it stays inside them as the thigh moves
          float k = sstep(0.80f, 0.84f, s[0]);
          r.bone = kPelvis, r.bone2 = thigh, r.w2 = 1.0f - 0.19f * k, r.w2Back = 0.7f - 0.43f * k;
        }
        rings.push_back(r);
      }
      loft(b, d, rings, out, Z, ls, kSlotLeg);
      if (!light) blob(b, {knee.x, knee.y, knee.z + 0.004f}, {0.048f, 0.049f, 0.05f}, 4, 8, tag(), bs(shin, kSlotLeg), 0.5f);
    }
    // shorts: a half from the elastic waistband over the shirt (round the
    // side from the middle of the front to the middle of the back, a little
    // into the other half so that the two meet without a seam) down to a hem
    // with some room round the thigh; the halves part at the crotch into the
    // legs, which turn them more and more towards the hem
    {
      // (w, wb: the thigh's pull at the front and at the back: the groin
      // goes with the thigh, the seat with the hips down to under the buttock)
      struct S {
        float y, cx, side, sideIn, f, bk, n, nIn, w, wb;
        bool light;
      };
      const S t[] = {{1.017f, 0.0765f, 0.0765f, 0.0965f, 0.103f, 0.106f, 2.3f, 8.0f, 0.0f, 0.0f, true},  // inside the waistband
                     {1.022f, 0.0805f, 0.0805f, 0.1005f, 0.110f, 0.114f, 2.3f, 8.0f, 0.0f, 0.0f, true},
                     {0.99f, 0.083f, 0.083f, 0.103f, 0.112f, 0.114f, 2.3f, 8.0f, 0.0f, 0.0f, false},
                     {0.93f, 0.088f, 0.088f, 0.108f, 0.114f, 0.119f, 2.4f, 8.0f, 0.15f, 0.05f, true},
                     {0.89f, 0.089f, 0.089f, 0.105f, 0.110f, 0.118f, 2.4f, 6.0f, 0.4f, 0.1f, false},
                     {0.86f, 0.090f, 0.089f, 0.097f, 0.100f, 0.116f, 2.3f, 3.0f, 0.65f, 0.15f, true},
                     {0.835f, 0.095f, 0.095f, 0.093f, 0.098f, 0.114f, 2.2f, 2.2f, 0.85f, 0.3f, false},
                     {0.80f, 0.102f, 0.097f, 0.093f, 0.098f, 0.104f, 2.1f, 2.0f, 1.0f, 0.7f, true},
                     {0.765f, 0.103f, 0.098f, 0.096f, 0.098f, 0.100f, 2.0f, 2.0f, 1.0f, 1.0f, true},
                     {0.772f, 0.103f, 0.090f, 0.089f, 0.090f, 0.091f, 2.0f, 2.0f, 1.0f, 1.0f, true}};  // inside the hem
      std::vector<Ring> rings;
      for (const S& s : t) {
        Ring r;
        r.c = {sx * s.cx, s.y, 0.0f};
        r.side = s.side, r.front = s.f, r.back = s.bk;
        r.light = s.light;
        r.bone = kPelvis, r.bone2 = thigh, r.w2 = s.w, r.w2Back = s.wb;
        if (s.y > 0.95f) r.bone2 = kSpine, r.w2 = 0.3f * sstep(0.96f, 1.02f, s.y), r.w2Back = -1.0f;
        r.sideIn = s.sideIn;
        r.n = r.nBack = s.n;
        r.nIn = s.nIn;
        rings.push_back(r);
      }
      loft(b, d, rings, out, Z, std::max(8, ls + d.extra(4)), kSlotShorts);
    }
    // sock: a folded top below the knee, over the shin guard and the calf
    // down into the boot
    {
      std::vector<Ring> rings;
      const float t[][6] = {{0.483f, 0.052f, 0.054f, 0.055f, 0.000f, 0}, {0.478f, 0.057f, 0.060f, 0.061f, 0.000f, 1},
                            {0.465f, 0.058f, 0.061f, 0.063f, -0.001f, 0}, {0.42f, 0.058f, 0.063f, 0.067f, -0.004f, 1},
                            {0.37f, 0.056f, 0.061f, 0.066f, -0.006f, 0},  {0.31f, 0.051f, 0.056f, 0.058f, -0.005f, 1},
                            {0.24f, 0.040f, 0.046f, 0.044f, -0.003f, 0},  {0.17f, 0.033f, 0.040f, 0.036f, -0.002f, 1},
                            {0.12f, 0.031f, 0.037f, 0.034f, 0.000f, 0},   {0.088f, 0.032f, 0.040f, 0.036f, 0.000f, 1}};
      for (const auto& s : t) rings.push_back(limbRing(legAt(s[0], s[4]), s[1], s[2], s[3], shin, foot, 0.45f * sstep(0.16f, 0.09f, s[0]), s[5] > 0.5f));
      loft(b, d, rings, out, Z, ls, kSlotSocks);
    }
    // boot: a flat sole, the heel counter up round the ankle, the instep
    // sloping down to a rounded toe that points a little inwards (the big toe)
    {
      std::vector<Ring> rings;
      const float t[][5] = {{-0.064f, 0.012f, 0.070f, 0.012f, 0.000f}, {-0.058f, 0.030f, 0.092f, 0.002f, 0.000f},
                            {-0.045f, 0.038f, 0.104f, 0.000f, 0.000f}, {-0.020f, 0.041f, 0.108f, 0.000f, 0.000f},
                            {0.010f, 0.042f, 0.100f, 0.000f, 0.000f},  {0.045f, 0.044f, 0.086f, 0.000f, 0.001f},
                            {0.085f, 0.046f, 0.070f, 0.000f, 0.002f},  {0.125f, 0.047f, 0.056f, 0.000f, 0.003f},
                            {0.160f, 0.044f, 0.048f, 0.000f, 0.005f},  {0.190f, 0.037f, 0.041f, 0.000f, 0.007f},
                            {0.208f, 0.026f, 0.034f, 0.002f, 0.009f},  {0.218f, 0.010f, 0.026f, 0.006f, 0.010f},
                            {0.2205f, 0.001f, 0.020f, 0.012f, 0.010f}};
      for (const auto& s : t) {
        Ring r;
        float top = s[2], bot = s[3];
        r.c = {ankle.x - sx * s[4], (top + bot) * 0.5f, s[0]};
        r.side = s[1];
        r.front = r.back = (top - bot) * 0.5f;
        r.n = 2.4f, r.nBack = 7.0f;  // rounded upper, flat sole
        r.bone = foot;
        r.light = rings.size() % 2 == 0;
        rings.push_back(r);
      }
      loft(b, d, rings, out, Y, ls, kSlotBoots);
    }
  }
  // ---- Props (group 3): assistant flag (1), card (2) ----
  {
    Vector3 a{-0.212f, 0.86f, 0.0f}, c{-0.212f, 0.36f, 0.16f};
    b.cylinder(a, c, 0.011f, 0.011f, 6, tag(3, 1), true, bs(kForearmR, kSlotProp));
    Vector3 m = lerp3(a, c, 0.58f);
    Vector3 out{-0.34f, 0.0f, 0.0f};
    // two-sided cloth with a second colour on one half
    b.quad(m, c, Vector3Add(c, out), Vector3Add(m, out), tag(3, 1), {0, 0}, {1, 1}, bs(kForearmR, kSlotPropCloth));
    b.quad(Vector3Add(m, out), Vector3Add(c, out), c, m, tag(3, 1), {0, 0}, {1, 1}, bs(kForearmR, kSlotPropCloth));
    Vector3 m2 = lerp3(m, c, 0.5f), half{-0.17f, 0.0f, 0.0f}, off{0.0f, 0.0f, 0.003f};
    b.quad(Vector3Add(m2, off), Vector3Add(c, off), Vector3Add(Vector3Add(c, half), off), Vector3Add(Vector3Add(m2, half), off),
           tag(3, 1), {0, 0}, {1, 1}, bs(kForearmR, kSlotSpare));
  }
  // the card (kCardCentre): its face to the front of the hand, so that with
  // the arm up (Act::Card) it faces the player it is shown to (and whoever
  // is behind him), not the referee's sides; past the fingertips
  b.box(kCardCentre, kCardHalf, tag(3, 2), bs(kForearmR, kSlotPropCloth));
}

// ---------------------------------------------------------------------------
// Pose model
// ---------------------------------------------------------------------------
struct Angles {
  Vector3 body{0, 0, 0};    // x pitch forward, y yaw, z roll towards the left (+X)
  Vector3 offset{0, 0, 0};  // pelvis translation
  Vector3 pelvis{0, 0, 0};
  Vector3 spine{0, 0, 0};
  Vector3 head{0, 0, 0};
  Vector3 shL{0, 0, 0.1f}, shR{0, 0, 0.1f};  // x flexion (forward/up), y twist, z abduction (outwards)
  float elL = 0.2f, elR = 0.2f;
  Vector3 hipL{0, 0, 0}, hipR{0, 0, 0};  // x flexion (forward), y twist, z abduction
  float knL = 0.05f, knR = 0.05f;
  float anL = 0.0f, anR = 0.0f;
  float arL = 0.0f, arR = 0.0f;  // ankle roll (sole kept flat on the ground), + outer edge up
  float clamp = 1.0f;  // feet kept on the ground
  // Where the legs put the feet when they are solved to them (walking,
  // kicks): ankle (world), heading (world), pitch (+ toes down), how firmly
  // pitch and heading are held and how high a swinging sole stays (< 0 for a
  // planted foot), see solveLeg. `ik` 1: the legs are solved to these
  // (blending two such poses blends the feet, not the angles, so a foot on
  // the grass in both stays where it is); 0: the angles above are the legs.
  struct Foot {
    Vector3 ankle{0, 0, 0};
    float yaw = 0.0f, pitch = 0.0f, hold = 1.0f, clear = -1.0f;
  };
  Foot footL, footR;
  float ik = 0.0f;
};
static_assert(sizeof(Angles) <= sizeof(float) * 64, "AnimState buffers too small");
static_assert(std::is_trivially_copyable_v<Angles>, "Angles is copied as raw floats");

Angles blend(const Angles& a, const Angles& b, float t) {
  auto l = [t](float x, float y) { return x + (y - x) * t; };
  auto v = [t](Vector3 x, Vector3 y) { return lerp3(x, y, t); };
  Angles r;
  r.body = v(a.body, b.body);
  r.offset = v(a.offset, b.offset);
  r.pelvis = v(a.pelvis, b.pelvis);
  r.spine = v(a.spine, b.spine);
  r.head = v(a.head, b.head);
  r.shL = v(a.shL, b.shL);
  r.shR = v(a.shR, b.shR);
  r.elL = l(a.elL, b.elL);
  r.elR = l(a.elR, b.elR);
  r.hipL = v(a.hipL, b.hipL);
  r.hipR = v(a.hipR, b.hipR);
  r.knL = l(a.knL, b.knL);
  r.knR = l(a.knR, b.knR);
  r.anL = l(a.anL, b.anL);
  r.anR = l(a.anR, b.anR);
  r.arL = l(a.arL, b.arL);
  r.arR = l(a.arR, b.arR);
  r.clamp = l(a.clamp, b.clamp);
  // the feet of the poses whose legs are solved to them
  auto foot = [&](const Angles::Foot& x, const Angles::Foot& y) {
    if (a.ik <= 0.0f) return y;
    if (b.ik <= 0.0f) return x;
    Angles::Foot f;
    f.ankle = v(x.ankle, y.ankle);
    f.yaw = x.yaw + std::remainder(y.yaw - x.yaw, 2.0f * PI) * t;
    f.pitch = l(x.pitch, y.pitch);
    f.hold = l(x.hold, y.hold);
    f.clear = t < 0.5f ? x.clear : y.clear;
    return f;
  };
  r.footL = foot(a.footL, b.footL);
  r.footR = foot(a.footR, b.footR);
  r.ik = l(a.ik, b.ik);
  return r;
}

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
// Piecewise keyframes over t (0..1) with eased segments.
float keys(float t, std::initializer_list<std::pair<float, float>> k) {
  auto it = k.begin();
  if (t <= it->first) return it->second;
  auto prev = *it;
  for (++it; it != k.end(); ++it) {
    if (t <= it->first) {
      float u = (t - prev.first) / std::max(1e-4f, it->first - prev.first);
      return prev.second + (it->second - prev.second) * smooth01(u);
    }
    prev = *it;
  }
  return prev.second;
}

// How far down a falling or getting-up body is (0 upright .. 1 on the ground),
// t = 0..1 through the action.
float downWeight(Act act, float t) {
  return act == Act::Fall ? keys(t, {{0.0f, 0.0f}, {0.35f, 1.0f}, {1.0f, 1.0f}})
                          : keys(t, {{0.0f, 1.0f}, {0.5f, 0.6f}, {1.0f, 0.0f}});
}

float approach(float k, float dt) { return 1.0f - std::exp(-k * dt); }

// Pelvis frame of a pose (figure space, before the ground shift).
Matrix pelvisMatrix(const Angles& a) {
  Matrix body = mul(mul(MatrixRotateY(a.body.y), MatrixRotateX(a.body.x)), MatrixRotateZ(-a.body.z));
  return mul(mul(T(Vector3Add(kJ[kPelvis], a.offset)), body), R(a.pelvis.x, a.pelvis.y, a.pelvis.z));
}

float wrapPi(float x) { return std::remainder(x, 2.0f * PI); }

// Leg of the pose that puts the ankle on `ankle` (figure space, before the
// ground shift), the foot turned by `yaw` (figure space, + towards the
// left side) and pitched by `pitch` (+ toes down), for the pelvis of `a`.
// `hold` (0..1) is how firmly the pitch and heading are kept: 1 for a foot
// on or near the ground, 0 for one in the middle of its swing, which hangs
// from the shin. A foot in the air keeps its sole `clear` above the ground
// (figure metres; < 0 for none) by turning at the ankle, toes up or heel up.
// The knee points the way the foot does; a point out of reach is
// approached with the leg stretched towards it. The right leg is solved as
// the mirror image of the left one.
constexpr float kBootEdge = 0.045f;  // centre of the sole to its edge (boot mesh 0.047 wide each side)

struct LegSolution {
  float hx = 0.0f, ty = 0.0f, hz = 0.0f, kn = 0.0f, an = 0.0f, ar = 0.0f;
  float wantAn = 0.0f;  // ankle angle of the pitch asked for (an is it within the ankle's range)
  Matrix shin{};        // the shin (figure space; mirrored for the right leg)
};

LegSolution solveLegOnce(const Angles& a, bool left, Vector3 ankle, float yaw, float pitch, float hold, float clear) {
  Matrix P = pelvisMatrix(a);
  int thigh = left ? kThighL : kThighR;
  Vector3 hip = Vector3Transform(Vector3Subtract(kJ[thigh], kJ[kPelvis]), P);
  Vector3 d0 = dirIn(P, Vector3Subtract(ankle, hip));
  Vector3 ahead = dirOut(P, {0.0f, 0.0f, 1.0f});
  float rel = wrapPi(yaw - std::atan2(ahead.x, ahead.z));
  // the right leg is worked out as the mirror image of a left one
  Matrix mp = P;
  float want = yaw;
  if (!left) {
    d0.x = -d0.x;
    rel = -rel;
    want = -yaw;
    mp.m4 = -mp.m4, mp.m8 = -mp.m8, mp.m1 = -mp.m1, mp.m2 = -mp.m2;
  }
  // knee from the hip-ankle distance (thigh 0.005,-0.42,0 and shin 0,-0.435,0)
  float d2 = Vector3LengthSqr(d0);
  float kn = std::acos(std::clamp((d2 - 0.36565f) / 0.3654f, std::cos(2.5f), std::cos(0.02f)));
  float ax = 0.005f, ay = -0.42f - 0.435f * std::cos(kn), az = -0.435f * std::sin(kn);
  float len = std::sqrt(ax * ax + ay * ay + az * az), dl = std::sqrt(d2);
  float r = std::hypot(ax, ay);
  // The twist about the pelvis' vertical is the last rotation of the hip;
  // the abduction (first) and a leaning pelvis turn the foot a little as the
  // leg swings, so for a foot near the ground the twist is corrected until
  // the foot points the way asked (seen from above). With the knee bent the
  // abduction can only carry the ankle r to the side, which limits the
  // twist: past it there is no hip angle that puts the ankle there.
  float rho = std::hypot(d0.x, d0.z), phi = std::atan2(d0.z, d0.x);
  auto possible = [&](float t) {
    float q = 0.97f * r * (dl > 1e-4f ? dl / len : 1.0f);  // r at the scale of d0
    if (rho <= q) return t;
    float lim = std::acos(q / rho);  // t + phi must stay within [lim, pi - lim] (mod pi)
    float u = t + phi;
    float uu = u - PI * std::floor(u / PI);
    return t + (std::clamp(uu, lim, PI - lim) - uu);
  };
  float ty = possible(std::clamp(rel, -0.6f, 0.6f));
  float hx = 0.0f, hz = 0.0f, an = 0.0f, ar = 0.0f;
  LegSolution out, best;
  float bestErr = 1e9f, lastTy = 0.0f, lastHead = 0.0f;
  for (int it = 0;; ++it) {
    float c = std::cos(-ty), sn = std::sin(-ty);
    Vector3 d{d0.x * c + d0.z * sn, d0.y, -d0.x * sn + d0.z * c};
    if (dl > 1e-4f) d = Vector3Scale(d, len / dl);
    // abduction (about the forward axis, first) and flexion (about the side axis)
    hz = wrapPi(-std::acos(std::clamp(d.x / r, -1.0f, 1.0f)) - std::atan2(ay, ax));
    float by = ax * std::sin(hz) + ay * std::cos(hz);
    hx = wrapPi(std::atan2(az, by) - std::atan2(d.z, d.y));
    // ankle: the foot pitched as asked, whatever the angle of the shin
    Matrix legRot = mul(mul(MatrixRotateY(ty), MatrixRotateX(-hx)), MatrixRotateZ(hz));
    Matrix shin = mul(mul(mp, legRot), MatrixRotateX(kn));
    Vector3 u = dirOut(shin, {0.0f, 1.0f, 0.0f}), w = dirOut(shin, {0.0f, 0.0f, 1.0f});
    float rr = std::max(1e-3f, std::hypot(u.y, w.y));
    out.wantAn = std::atan2(w.y, u.y) + std::asin(std::clamp(std::sin(pitch) / rr, -1.0f, 1.0f));
    out.shin = shin;
    float held = std::clamp(out.wantAn, -0.7f, 1.2f);
    // (a foot in the air hangs a little pointed from the shin)
    an = 0.2f + (held - 0.2f) * hold;
    if (clear >= 0.0f) {
      // height of the tip of the boot and of the heel for an ankle angle
      auto sole = [&](float ang, float z) {
        float py = -0.081f, c = std::cos(ang), sn2 = std::sin(ang);
        return ankle.y + u.y * (py * c - z * sn2) + w.y * (py * sn2 + z * c);
      };
      for (int k = 0; k < 16 && sole(an, 0.205f) < clear && an > -0.7f; ++k) an = std::max(-0.7f, an - 0.06f);
      for (int k = 0; k < 16 && sole(an, -0.055f) < clear && an < 1.2f; ++k) an = std::min(1.2f, an + 0.06f);
    }
    // roll of the foot about its length: the sole level from side to side
    Matrix pitched = mul(shin, MatrixRotateX(an));
    Vector3 fx = dirOut(pitched, {1.0f, 0.0f, 0.0f}), fy = dirOut(pitched, {0.0f, 1.0f, 0.0f});
    ar = hold * std::clamp(std::atan2(-fx.y, fy.y), -0.5f, 0.5f);
    out.hx = hx, out.ty = ty, out.hz = hz, out.kn = kn, out.an = an, out.ar = ar;
    // heading of the foot seen from above (only for a foot that is held and
    // lies flat enough for its heading to mean something)
    Vector3 foot = dirOut(pitched, {0.0f, 0.0f, 1.0f});
    if (hold < 0.5f || std::hypot(foot.x, foot.z) < 0.7f) return out;
    float head = std::atan2(foot.x, foot.z), err = wrapPi(want - head);
    // (each pass has the angles of its own twist: the one that turns the
    // foot closest to the heading asked for is kept)
    if (std::fabs(err) <= bestErr) best = out, bestErr = std::fabs(err);
    if (it == 3 || std::fabs(err) < 0.002f) break;
    // A leg below the hip turns the foot about as much as the twist; one
    // folded up in front of the body (the hip flexed past a right angle,
    // getting up from the ground) turns it less, or the other way. After
    // the first pass the step goes by how much the last one turned it,
    // damped where that was little (a large twist, the knee thrown out, for
    // a small turn of the foot).
    float slope = it == 0 ? 1.0f : wrapPi(head - lastHead) / (ty - lastTy);
    float next = possible(std::clamp(ty + 1.25f * err * slope / (slope * slope + 0.25f), -0.6f, 0.6f));
    if (next == ty) break;
    lastTy = ty, lastHead = head;
    ty = next;
  }
  return best;
}

// Points of the sole from the ankle (bind space of the left foot): the
// corners of the heel and of the toe box and the tip of the toes.
constexpr Vector3 kSole[] = {{kBootEdge, -0.081f, -0.055f}, {-kBootEdge, -0.081f, -0.055f}, {kBootEdge, -0.081f, 0.17f},
                             {-kBootEdge, -0.081f, 0.17f}, {0.0f, -0.081f, 0.205f}};

// The foot pitched by the ankle angle `an` from the shin and rolled level.
Matrix levelFoot(const Matrix& shin, float an) {
  Matrix pitched = mul(shin, MatrixRotateX(an));
  Vector3 fx = dirOut(pitched, {1.0f, 0.0f, 0.0f}), fy = dirOut(pitched, {0.0f, 1.0f, 0.0f});
  return mul(pitched, MatrixRotateZ(std::atan2(-fx.y, fy.y)));
}

void solveLeg(Angles& a, bool left, Vector3 ankle, float yaw, float pitch, float hold = 1.0f, float clear = -1.0f) {
  LegSolution leg = solveLegOnce(a, left, ankle, yaw, pitch, hold, clear);
  // A planted foot the ankle cannot turn as far as asked (a leg spread far
  // to the side, whose ankle turns the sole out only so far; a heel put down
  // with the shin already well forward; a deep lunge) stands on what touches
  // the grass, as a real one does: on its edge, on its heel, on its toes. It
  // turns about that point, which stays where the plan has it on the grass,
  // not about the ankle, which would push the point into the ground or lift
  // it, and slide the sole: the ankle goes over by as much.
  if (hold >= 0.999f && clear < 0.0f) {
    Vector3 shift{};
    for (int k = 0; k < 3; ++k) {
      Matrix plan = levelFoot(leg.shin, leg.wantAn);
      Matrix now = mul(mul(leg.shin, MatrixRotateX(leg.an)), MatrixRotateZ(leg.ar));
      float ground = 1e9f;
      for (Vector3 c : kSole) ground = std::min(ground, dirOut(plan, c).y);
      // the point lowest as the foot is: on the grass, where the plan has it
      Vector3 move{};
      float lowest = 1e9f;
      for (Vector3 c : kSole) {
        Vector3 q = dirOut(now, c);
        if (q.y >= lowest) continue;
        lowest = q.y;
        Vector3 p = dirOut(plan, c);
        move = {p.x - q.x, ground - q.y, p.z - q.z};
      }
      if (!left) move.x = -move.x;
      if (Vector3Distance(move, shift) < 1e-4f) break;
      shift = move;
      leg = solveLegOnce(a, left, Vector3Add(ankle, shift), yaw, pitch, hold, clear);
    }
  }
  (left ? a.hipL : a.hipR) = {leg.hx, leg.ty, leg.hz};
  (left ? a.knL : a.knR) = leg.kn;
  (left ? a.anL : a.anR) = leg.an;
  (left ? a.arL : a.arR) = leg.ar;
}

// World point -> figure space of the body (x left, y up, z forward, metres
// of the 1.80 m figure).
Vector3 toFigure(const Body& b, float hs, Vector3 w) {
  float dx = w.x - b.pos.x, dz = w.z - b.pos.y;
  float c = std::cos(b.facing), sn = std::sin(b.facing);
  return {(dx * sn - dz * c) / hs, w.y / hs, (dx * c + dz * sn) / hs};
}

// Both legs solved to the feet of the pose (Angles::footL / footR).
void solveLegs(const Body& b, float hs, Angles& a) {
  auto figYaw = [&](float worldYaw) { return wrapPi(b.facing - worldYaw); };
  const Angles::Foot& l = a.footL;
  const Angles::Foot& r = a.footR;
  solveLeg(a, true, toFigure(b, hs, l.ankle), figYaw(l.yaw), l.pitch, l.hold, l.clear);
  solveLeg(a, false, toFigure(b, hs, r.ankle), figYaw(r.yaw), r.pitch, r.hold, r.clear);
}

// The legs `a.ik` of the way from the angles of the pose to the feet of
// the pose, solved from its pelvis.
void mixSolvedLegs(const Body& b, float hs, Angles& a) {
  Angles solved = a;
  solveLegs(b, hs, solved);
  float k = std::clamp(a.ik, 0.0f, 1.0f);
  a.hipL = lerp3(a.hipL, solved.hipL, k), a.hipR = lerp3(a.hipR, solved.hipR, k);
  a.knL += (solved.knL - a.knL) * k, a.knR += (solved.knR - a.knR) * k;
  a.anL += (solved.anL - a.anL) * k, a.anR += (solved.anR - a.anR) * k;
  a.arL += (solved.arL - a.arL) * k, a.arR += (solved.arR - a.arR) * k;
  a.clamp *= 1.0f - k;
}

// How the body speeds up, brakes and turns (AnimState::accel), from one pose
// to the next. A jump of the velocity is not the work of his legs: a contact
// (he gives way to it: stagger), or a body put somewhere else.
void feelAccel(const Body& b, float dt, AnimState& s) {
  if (dt > 1e-4f) {
    Vector2 now{(b.vel.x - s.lastVel.x) / dt, (b.vel.y - s.lastVel.y) / dt};
    const float size = std::hypot(now.x, now.y);
    if (!s.velKnown || size > 40.0f || b.hitAge < dt + 1.5f * match::kDt) now = s.velKnown ? s.accel : Vector2{0.0f, 0.0f};
    else if (size > 11.0f) now = {now.x * 11.0f / size, now.y * 11.0f / size};
    const float k = approach(9.0f, dt);
    s.accel = {s.accel.x + (now.x - s.accel.x) * k, s.accel.y + (now.y - s.accel.y) * k};
  }
  s.turning += (std::min(12.0f, std::fabs(b.turn)) - s.turning) * approach(14.0f, dt);
  s.lastVel = b.vel;
  s.velKnown = true;
}

// A contact taken on his feet (stagger): the trunk swings over the legs. A
// push up on his body carries the chest the way it went; low on the legs it
// holds them back and the chest goes on the way he was running. The trunk
// swings back like a spring with little damping (once past upright, slightly):
// the exact motion of one, whatever the frame rate.
constexpr float kSwayRate = 6.5f;      // rad/s
constexpr float kSwayDamping = 0.5f;   // of the critical
constexpr float kSwayMax = 0.62f;      // rad
void feelContact(const Body& b, float dt, AnimState& s) {
  const bool fresh = s.init && b.hitAge < s.contactAge && b.hitAge < 0.12f;
  s.contactAge = b.hitAge;
  const bool upright = b.act != Act::Fall && b.act != Act::GetUp && b.act != Act::Slide && b.act != Act::GkDive;
  if (!upright) {
    s.sway = s.swayVel = Vector2{0.0f, 0.0f};
    return;
  }
  if (fresh) {
    const float speed = std::hypot(b.vel.x, b.vel.y);
    const float high = std::clamp((b.hitHeight - 0.2f) / 0.45f, 0.0f, 1.0f);
    const float low = std::clamp((0.45f - b.hitHeight) / 0.35f, 0.0f, 1.0f);
    const float along = speed > 0.1f ? 5.2f * low * b.stumble * std::min(1.0f, speed / 5.5f) / speed : 0.0f;
    s.swayVel = {s.swayVel.x + 1.35f * high * b.hitPush.x + along * b.vel.x, s.swayVel.y + 1.35f * high * b.hitPush.y + along * b.vel.y};
  }
  if (dt <= 0.0f) return;
  const float wd = kSwayRate * std::sqrt(1.0f - kSwayDamping * kSwayDamping);
  const float e = std::exp(-kSwayDamping * kSwayRate * dt), c = std::cos(wd * dt), sn = std::sin(wd * dt);
  auto swing = [&](float& x, float& v) {
    const float k = (v + kSwayDamping * kSwayRate * x) / wd;
    const float nx = e * (x * c + k * sn);
    v = e * (v * c - (kSwayDamping * v + kSwayRate * x) * kSwayRate / wd * sn);
    x = nx;
  };
  swing(s.sway.x, s.swayVel.x);
  swing(s.sway.y, s.swayVel.y);
  const float far = std::hypot(s.sway.x, s.sway.y);
  if (far > kSwayMax) s.sway = {s.sway.x * kSwayMax / far, s.sway.y * kSwayMax / far};
}

// His own way of moving, from the figure's seed: nobody runs quite like
// another. Small differences in how hard the arms swing, how bent they are
// and how far out the elbows go, how much the trunk leans and turns, how
// wide apart the feet come down.
struct Manner {
  float swing, elbow, out, lean, twist, width, chin;
};
Manner mannerOf(uint32_t seed) {
  auto r = [&](uint32_t k) { return 2.0f * gfx::hash01(seed * 2654435761u + 97u * k) - 1.0f; };
  return {1.0f + 0.2f * r(1), 0.24f * r(2), 0.055f * r(3), 0.035f * r(4), 1.0f + 0.28f * r(5), 0.011f * r(6), 0.03f * r(7)};
}

// Walking, running, turning and standing. The feet come from the gait
// (planted in the world while on the ground); the legs are solved to them
// and the trunk and arms move with the stride.
void locomotion(const Body& b, const FigureStyle& st, float time, float dt, AnimState& s, Angles& a) {
  Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  float speed = std::hypot(b.vel.x, b.vel.y);
  float cf = speed > 0.05f ? (b.vel.x * fwd.x + b.vel.y * fwd.y) / speed : 1.0f;
  float hs = st.heightScale;
  // keeper ready stance when standing still or shuffling sideways (running
  // forwards or backwards he straightens up)
  float keeper = 0.0f;
  if (st.role == FigureRole::Keeper && st.readyStance && !b.holdingBall)
    keeper = 0.85f * (1.0f - std::clamp(speed * std::fabs(cf) / 2.5f, 0.0f, 1.0f)) * (1.0f - std::clamp((speed - 3.0f) / 1.5f, 0.0f, 1.0f));
  // The lean of the whole body against the way it speeds up, brakes or
  // turns (+ ahead, + to his left), as the force of the legs asks for: upright
  // he would fall over backwards driving off, forwards braking, outwards in a
  // turn.
  const float aAhead = s.accel.x * fwd.x + s.accel.y * fwd.y, aLeft = s.accel.x * fwd.y - s.accel.y * fwd.x;
  const float leanAhead = std::atan(aAhead / 9.81f), leanLeft = std::atan(aLeft / 9.81f);
  const float drive = std::max(0.0f, leanAhead), brake = std::max(0.0f, -leanAhead);
  // Off his stride after a contact (feelContact): how far the chest is ahead
  // of the legs and to his left, and how much of his balance it takes.
  const float swayAhead = s.sway.x * fwd.x + s.sway.y * fwd.y, swayLeft = s.sway.x * fwd.y - s.sway.y * fwd.x;
  const float shaken = std::clamp(std::hypot(s.sway.x, s.sway.y) / 0.35f, 0.0f, 1.0f);
  // Shoulder to shoulder with an opponent (Body::jostle), out of breath.
  const float leaning = std::clamp(std::fabs(b.jostle) / 0.085f, 0.0f, 1.0f);
  const float spent = std::clamp(b.tired, 0.0f, 1.0f);
  const Manner own = mannerOf(st.seed);
  gait::Options opt;
  // (the feet go after the chest, to get under it again)
  opt.accel = {s.accel.x - 5.5f * s.sway.x, s.accel.y - 5.5f * s.sway.y};
  opt.width = 0.07f * keeper + 0.04f * shaken + 0.03f * leaning + own.width;
  // (a hard brake or cut is made with the hips low, and so is a quick turn:
  // the knees bent, the legs free to go round)
  opt.crouch = 0.13f * keeper + (b.hasBall ? 0.02f : 0.0f) + 0.07f * brake + 0.05f * std::fabs(leanLeft) +
               0.035f * std::clamp((s.turning - 1.5f) / 5.0f, 0.0f, 1.0f) + 0.06f * shaken + 0.03f * leaning;
  opt.sink = 0.03f * std::clamp(0.4f + 0.6f * b.mass / 75.0f, 0.8f, 1.25f);
  opt.stepScale = (b.hasBall ? 0.88f : 1.0f) * std::clamp(b.stepScale, 0.4f, 1.0f) * (1.0f - 0.22f * shaken);
  gait::Plan g = gait::update(s.gait, b, hs, dt, opt);
  s.plan = g;
  float run = g.run;
  Vector3 fl = toFigure(b, hs, g.ankle[0]), fr = toFigure(b, hs, g.ankle[1]);
  float moving = g.stepping ? std::clamp(g.speed / 0.6f, 0.0f, 1.0f) : 0.0f;
  // + the left leg ahead of the right one: from the phase of the stride when
  // stepping (the left foot lands at whole strides, the right one half a
  // stride later; a running leg folds up behind, so the feet alone would
  // not say it), from where the feet stand otherwise
  float feet = std::clamp((fl.z - fr.z) / (1.1f * std::max(0.25f, gait::stepLength(g.speed))), -1.0f, 1.0f);
  // (as much as the body goes forwards or backwards: stepping sideways the
  // hips and arms hardly turn)
  float swing = moving * cf * std::cos(2.0f * PI * s.gait.phase) + (1.0f - moving) * feet;
  // + the left foot carries the body alone, - the right one
  float carry = 0.0f;
  if (g.planted[0] && !g.planted[1]) carry = std::sin(PI * g.stance[0]);
  if (g.planted[1] && !g.planted[0]) carry = -std::sin(PI * g.stance[1]);

  // Pelvis: height from the gait, over the supporting foot when walking,
  // turning with the legs (less when running).
  a.offset.y = g.pelvis;
  a.offset.x = 0.022f * carry * (1.0f - run);
  a.pelvis.y = -0.14f * swing * (1.0f - 0.4f * run);
  a.pelvis.z = -0.035f * carry * (1.0f - run);
  // Trunk: a little forward with the speed, the whole body into the lean
  // (driving off the chest goes ahead too; braking he sits back, the trunk
  // curled over the hips), the shoulders turning against the hips, the head
  // held up, looking ahead and level.
  a.body.x = 0.55f * drive - 0.34f * brake;
  a.spine.x = 0.03f + 0.016f * speed * std::max(cf, 0.0f) + 0.22f * drive + 0.16f * brake + (own.lean + 0.07f * spent) * moving;
  a.spine.y = 0.26f * swing * (0.6f + 0.4f * run) * own.twist;
  a.body.z = 0.66f * leanLeft;
  a.spine.z = 0.22f * a.body.z;  // (+ to his right: the chest a little less into the turn)
  a.head.x = -0.45f * a.spine.x - 0.7f * a.body.x + own.chin + 0.07f * spent;
  a.head.y = -0.6f * (a.spine.y + a.pelvis.y);
  a.head.z = 0.5f * a.body.z;
  // Arms swing against the legs, bent more and swung harder when running,
  // held a little away from the body for balance.
  // (short of breath they hang lower and swing less)
  float armAmp = std::min(1.0f, 0.3f + 0.42f * run + 0.05f * speed) * moving * own.swing * (1.0f - 0.18f * spent);
  a.shL.x = 0.05f + 0.08f * run - armAmp * swing;
  a.shR.x = 0.05f + 0.08f * run + armAmp * swing;
  a.shL.z = a.shR.z = 0.10f + 0.05f * run + 0.06f * std::clamp(speed / 8.0f, 0.0f, 1.0f) + own.out * run;
  const float bent = 0.22f + (1.15f + own.elbow - 0.3f * spent) * run;
  a.elL = bent + 0.35f * run * std::max(0.0f, -swing);
  a.elR = bent + 0.35f * run * std::max(0.0f, swing);
  // braking and cutting the arms go out for the balance, the one outside the
  // turn the most
  const float poise = std::clamp((std::hypot(aAhead < 0.0f ? aAhead : 0.0f, aLeft) - 1.5f) / 6.0f, 0.0f, 1.0f);
  const float outer = std::clamp(aLeft / 6.0f, -1.0f, 1.0f);  // + the right arm
  a.shL.z += poise * (0.24f + 0.24f * std::max(0.0f, -outer));
  a.shR.z += poise * (0.24f + 0.24f * std::max(0.0f, outer));
  // Off his stride: the chest over the legs the way the contact sent it, the
  // head held back up, the arms thrown out for the balance (more on the side
  // he goes to, and ahead of him pitching forward).
  if (shaken > 0.0f) {
    a.body.x += 0.42f * swayAhead;
    a.spine.x += 0.62f * swayAhead;
    a.head.x -= 0.62f * swayAhead;
    a.body.z += 0.42f * swayLeft;
    a.spine.z -= 0.5f * swayLeft;
    a.head.z += 0.6f * swayLeft;
    const float ahead = std::clamp(swayAhead / 0.35f, 0.0f, 1.0f), toLeft = std::clamp(swayLeft / 0.35f, -1.0f, 1.0f);
    a.shL.z += shaken * (0.5f + 0.4f * std::max(0.0f, toLeft));
    a.shR.z += shaken * (0.5f + 0.4f * std::max(0.0f, -toLeft));
    a.shL.x += 0.45f * ahead;
    a.shR.x += 0.45f * ahead;
    a.elL += (0.45f - a.elL) * 0.6f * shaken;
    a.elR += (0.45f - a.elR) * 0.6f * shaken;
  }
  // Shoulder to shoulder: the trunk against the other's, the near arm bent
  // between the two of them, the far one out for the balance.
  if (leaning > 0.0f) {
    const bool left = b.jostle > 0.0f;
    a.body.z += b.jostle;
    a.head.z += 0.6f * b.jostle;
    Vector3 &nearArm = left ? a.shL : a.shR, &farArm = left ? a.shR : a.shL;
    float& nearElbow = left ? a.elL : a.elR;
    nearArm.x += (0.35f - nearArm.x) * 0.75f * leaning;
    nearArm.z += (0.16f - nearArm.z) * 0.75f * leaning;
    nearElbow += (1.75f - nearElbow) * 0.75f * leaning;
    farArm.z += 0.38f * leaning;
  }
  // Standing: breathing (harder and quicker short of breath) and the weight
  // going from one foot to the other.
  float idle = 1.0f - moving;
  s.breath += dt * 3.1f * spent;
  const float br = std::sin(time * 1.7f + s.idlePhase + s.breath);
  if (idle > 0.0f || spent > 0.0f) {
    a.spine.x += (0.02f * idle + 0.045f * spent * (0.35f + 0.65f * idle)) * br;
    a.shL.z += (0.03f + 0.035f * spent) * br * idle;
    a.shR.z += (0.03f + 0.035f * spent) * br * idle;
  }
  if (idle > 0.0f) {
    a.spine.x += 0.06f * spent * idle;
    float shift = std::sin(time * 0.6f + s.idlePhase * 1.7f) * idle;
    a.pelvis.z += 0.03f * shift;
    a.offset.x += 0.012f * shift;
  }
  // Keeper ready stance: hips flexed, leaning in, hands out (the gait lowers
  // the pelvis and widens the feet).
  if (keeper > 0.0f) {
    a.pelvis.x += 0.25f * keeper;
    a.spine.x += 0.12f * keeper;
    a.head.x -= 0.3f * keeper;
    a.shL.z += 0.42f * keeper;
    a.shR.z += 0.42f * keeper;
    a.shL.x += 0.3f * keeper;
    a.shR.x += 0.3f * keeper;
    a.elL += 0.5f * keeper;
    a.elR += 0.5f * keeper;
  }
  if (b.hasBall) {
    // arms out to keep the balance on the ball
    a.shL.z += 0.12f + 0.16f * moving;
    a.shR.z += 0.12f + 0.16f * moving;
  }
  // Legs on the feet of the gait.
  a.footL = {g.ankle[0], g.yaw[0], g.pitch[0], g.hold[0], g.clear[0]};
  a.footR = {g.ankle[1], g.yaw[1], g.pitch[1], g.hold[1], g.clear[1]};
  a.ik = 1.0f;
  solveLegs(b, hs, a);
  a.clamp = 0.0f;
}

// ---------------------------------------------------------------------------
// Kicks and standing tackles: one foot carries the body, put down where the
// ball will be and kept there on the grass; the other leg swings along a
// path of the body, solved like the legs of the gait. Once the ball is
// struck (or the tackle is in) the gait goes on from those two feet.
// ---------------------------------------------------------------------------
// World point of a point of figure space of the body (the inverse of toFigure).
Vector3 fromFigure(const Body& b, float hs, Vector3 f) {
  float c = std::cos(b.facing), sn = std::sin(b.facing);
  return {b.pos.x + (f.x * sn + f.z * c) * hs, f.y * hs, b.pos.y + (-f.x * c + f.z * sn) * hs};
}

// The match strikes the ball at a step and moves it on in that same step, so
// between the step before and that one, where the renderer draws, the ball
// is already going: the boot (the head) meets it at the step before, and
// that is where the strike is drawn (the ball goes off the boot as it
// moves, with no hold on the ball and no jump of the leg).
constexpr float kStep = match::kDt;

// Kick / header: actTime at which the boot (the head) meets the ball, < 0
// before. (A body not from the match, with neither the strike nor an
// estimate of it: the ball was there at the end of the wind-up.)
float struckAt(const Body& b) {
  if (b.actHit >= 0.0f) return b.actHit - kStep;
  if (b.actEta < 0.0f && b.actTime >= b.actDur) return b.actDur;
  return -1.0f;
}

// Kick / header before the ball is met: seconds until then, from when the
// match expects to strike it while the ball is still coming, else the rest
// of the wind-up.
float strikeIn(const Body& b) {
  return b.actEta >= 0.0f ? std::max(0.0f, b.actEta - kStep) : std::max(0.0f, b.actDur - b.actTime);
}

// Through a kick or a header: 0..1 the wind-up, timed to end the moment the
// ball is met however long it takes to come (below 0: the ball is still too
// far off for it to have begun), 1..2 the follow-through after it, to the
// end of the act (hold::kFollow after the strike). Through a standing
// tackle: 0..2 over its time, the foot in at 1.
float swingPhase(const Body& b) {
  if (b.act == Act::Tackle) return b.actDur > 0.0f ? std::clamp(2.0f * b.actTime / b.actDur, 0.0f, 2.0f) : 2.0f;
  float hit = struckAt(b);
  if (hit >= 0.0f) {
    float follow = match::hold::kFollow + (b.actHit >= 0.0f ? kStep : 0.0f);
    return std::clamp(1.0f + (b.actTime - hit) / follow, 1.0f, 2.0f);
  }
  if (b.actDur <= 0.0f) return 1.0f;
  return std::min(1.0f, 1.0f - strikeIn(b) / b.actDur);
}

// The ball struck (the tackle in): the gait has the feet from then on.
bool woundUp(const Body& b) {
  if (b.act == Act::Tackle) return swingPhase(b) >= 1.0f;
  return struckAt(b) >= 0.0f;
}

// How a kick swings the leg, by the kind of kick: a pass is put with the
// inside of the foot (turned out, short back-swing), a shot driven with the
// laces (toes down, the knee over the ball), a lofted ball or a cross struck
// under the ball leaning back, the swing high (a cross carried across).
struct KickStyle {
  float backZ, backY;  // ankle at the top of the back-swing (figure space: behind, up)
  float through;       // height of the ankle at the end of the swing
  float turnOut;       // foot turned out (inside of the foot to the ball)
  float pitch;         // foot pitch at the ball (+ toes down)
  float lean;          // trunk over the ball (+) or leaning back (-)
  float across;        // swing carried across the body
  float whip = 1.0f;   // how much faster than an even swing the foot goes through the ball
};

KickStyle kickStyle(match::KickType k, float power) {
  using match::KickType;
  KickStyle s{};
  switch (k) {
    case KickType::Pass:
    case KickType::Through: s = {-0.26f, 0.26f, 0.26f, 0.6f, -0.05f, 0.14f, 0.0f}; break;
    case KickType::Finesse: s = {-0.36f, 0.36f, 0.48f, 0.45f, 0.15f, 0.10f, 0.12f}; break;
    case KickType::Cross: s = {-0.44f, 0.46f, 0.85f, 0.2f, 0.55f, -0.10f, 0.30f}; break;
    case KickType::Lofted:
    case KickType::Clear:
    case KickType::GoalKick:
    case KickType::Lob: s = {-0.44f, 0.46f, 0.90f, 0.15f, 0.55f, -0.10f, 0.08f}; break;
    case KickType::LowShot: s = {-0.42f, 0.48f, 0.55f, 0.05f, 0.85f, 0.26f, 0.0f}; break;
    default: s = {-0.44f, 0.50f, 0.72f, 0.05f, 0.85f, 0.18f, 0.0f}; break;  // shots, penalties
  }
  float pw = std::clamp(power, 0.0f, 1.0f);
  float p = 0.75f + 0.35f * pw;
  s.backZ *= p, s.backY *= p, s.through *= p;
  // A pass is swung at an even pace (the short wind-up the match gives it
  // has the foot going as fast as such a ball needs); a shot, a cross or a
  // long ball is whipped through it, the harder the faster, so that the
  // boot goes about as fast as the ball it sends off asks.
  switch (k) {
    case KickType::Pass:
    case KickType::Through: s.whip = 1.0f; break;
    case KickType::Finesse: s.whip = 1.0f + 1.0f * pw; break;
    case KickType::Cross:
    case KickType::Lofted:
    case KickType::Clear:
    case KickType::GoalKick:
    case KickType::Lob: s.whip = 1.0f + 0.9f * pw; break;
    default: s.whip = 1.0f + 1.7f * pw; break;
  }
  return s;
}

// A free kick struck where the kicker chose (Body::actShaped, actContact):
// the swing follows the point of contact. The inside of the foot wrapped
// round the side of the ball: the foot turned out, flatter, the swing
// carried across the body; the outside of it on the other side: the foot
// turned in, the toes down, the swing out away from the body. Under the
// ball: the trunk back, the toes up under it, a high follow-through; over
// it: the trunk over the ball, the laces through it and a low follow-
// through. (`rightLeg`: the leg that kicks.)
KickStyle kickStyleOf(const Body& b, bool rightLeg) {
  KickStyle k = kickStyle(b.actKick, b.actParam);
  if (!b.actShaped) return k;
  float side = rightLeg ? b.actContact.x : -b.actContact.x;  // + the inside of the foot
  float in = std::clamp(side, 0.0f, 1.0f), out = std::clamp(-side, 0.0f, 1.0f);
  float under = std::clamp(-b.actContact.y, 0.0f, 1.0f), over = std::clamp(b.actContact.y, 0.0f, 1.0f);
  k.turnOut += (0.55f - k.turnOut) * in + (-0.35f - k.turnOut) * out;
  k.pitch += (0.40f - k.pitch) * 0.9f * in;
  k.pitch = std::clamp(k.pitch - 0.35f * under + 0.08f * over, 0.05f, 0.95f);
  k.across += 0.30f * in - 0.40f * out;
  k.lean += -0.30f * under + 0.15f * over;
  k.through += 0.22f * under - 0.18f * over;
  return k;
}

// The phase along the swing of a kick, from the even one (swingPhase): the
// leg is drawn back, then whipped through the ball (`whip` times as fast as
// an even swing, the trunk with it), and after the ball it goes on about as
// fast as it came (a little slower: the ball takes some of it), slowing to a
// stop at the top of the follow-through.
float whipPhase(const Body& b, float ph) {
  if (b.act != Act::Kick || ph <= 0.0f) return ph;
  float r = kickStyleOf(b, true).whip;  // (the same for either leg)
  if (ph <= 1.0f) return ph - (r - 1.0f) * ph * ph * ph * (1.0f - ph);
  float follow = match::hold::kFollow + (b.actHit >= 0.0f ? kStep : 0.0f);  // (as swingPhase has it)
  float c = std::clamp(0.85f * r * follow / std::max(0.05f, b.actDur), 0.0f, 3.0f);
  float u = std::min(ph - 1.0f, 1.0f), u2 = u * u, u3 = u2 * u;
  return 1.0f + c * (u3 - 2.0f * u2 + u) + (3.0f * u2 - 2.0f * u3);
}

// The swinging leg at phase `ph`: ankle (figure space), heading (figure,
// + left) and pitch (+ toes down).
struct SwingPoint {
  Vector3 at;
  float yaw, pitch;
  bool grounded = false;  // still on the grass (rolling onto its toes)
};

// Cubic through keys at increasing phases, the speed carried through them.
Vector3 throughKeys(const float* knot, const Vector3* key, int n, float ph) {
  int i = 0;
  while (i < n - 2 && ph > knot[i + 1]) ++i;
  float t0 = knot[i], t1 = knot[i + 1], dtk = std::max(1e-4f, t1 - t0);
  float u = std::clamp((ph - t0) / dtk, 0.0f, 1.0f);
  auto slope = [&](int j) {
    int a = std::max(0, j - 1), c = std::min(n - 1, j + 1);
    return Vector3Scale(Vector3Subtract(key[c], key[a]), 1.0f / std::max(1e-4f, knot[c] - knot[a]));
  };
  Vector3 m0 = Vector3Scale(slope(i), dtk), m1 = Vector3Scale(slope(i + 1), dtk);
  float u2 = u * u, u3 = u2 * u;
  float h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
  return Vector3Add(Vector3Add(Vector3Scale(key[i], h00), Vector3Scale(m0, h10)),
                    Vector3Add(Vector3Scale(key[i + 1], h01), Vector3Scale(m1, h11)));
}

SwingPoint pathPoint(const Body& b, const AnimState& s, float ph) {
  float side = s.plantFoot == 0 ? -1.0f : 1.0f;  // figure x of the swinging leg (+ left)
  SwingPoint out{};
  if (b.act == Act::Tackle) {
    // stretched out low to the ball, side of the boot to it, held, then back
    const float knot[4] = {0.0f, 0.7f, 1.3f, 2.0f};
    const Vector3 key[4] = {s.swingFrom, {side * 0.30f, 0.10f, 0.62f}, {side * 0.30f, 0.11f, 0.60f}, {side * 0.14f, 0.16f, 0.25f}};
    out.at = throughKeys(knot, key, 4, ph);
    out.yaw = side * 0.45f * keys(ph, {{0.0f, 0.0f}, {0.7f, 1.0f}, {1.3f, 1.0f}, {2.0f, 0.2f}});
    out.pitch = keys(ph, {{0.0f, 0.0f}, {0.7f, -0.2f}, {1.3f, -0.2f}, {2.0f, 0.1f}});
    return out;
  }
  KickStyle k = kickStyleOf(b, s.plantFoot == 0);
  ph = whipPhase(b, ph);
  // at the ball the ankle is just high enough for the toes to clear the
  // grass with the foot pitched as the kick wants
  float yHit = 0.012f + 0.081f * std::cos(k.pitch) + 0.205f * std::max(0.0f, std::sin(k.pitch));
  const float knot[6] = {0.0f, 0.6f, 0.88f, 1.0f, 1.35f, 2.0f};
  const Vector3 key[6] = {s.swingFrom,
                          {side * 0.11f, k.backY, k.backZ},
                          {side * 0.07f, yHit + 0.05f, -0.03f},
                          {side * 0.04f, yHit, 0.22f},
                          {side * (0.04f - 0.3f * k.across), k.through, 0.68f},
                          {side * 0.10f, 0.16f, 0.45f}};
  out.at = throughKeys(knot, key, 6, ph);
  out.yaw = side * k.turnOut * keys(ph, {{0.0f, 0.0f}, {0.6f, 0.3f}, {1.0f, 1.0f}, {1.35f, 0.8f}, {2.0f, 0.0f}});
  out.pitch = keys(ph, {{0.0f, 0.0f}, {0.6f, 1.0f}, {0.88f, 0.4f + 0.6f * k.pitch}, {1.0f, k.pitch}, {1.35f, 0.2f + 0.55f * k.pitch},
                        {2.0f, 0.1f}});
  return out;
}

// Pitch of a foot leaving the grass when it is about to lift off its toes.
constexpr float kToeOff = 0.5f;

// The swinging leg at phase `ph`. A foot that was on the grass when the
// action began does not slide off along its path: it rolls onto the tip of
// the boot where it stands, lifts off from there and only then joins the
// path.
SwingPoint swingPoint(const Body& b, const AnimState& s, float hs, float ph) {
  SwingPoint path = pathPoint(b, s, ph);
  if (!s.swingGrounded || ph >= 1.0f) return path;
  auto standing = [&](float pitch) { return toFigure(b, hs, gait::rollAnkle(s.swingAt, s.swingYaw, pitch, hs)); };
  float yaw = wrapPi(b.facing - s.swingYaw);
  if (ph < s.liftPh) {
    float u = smooth01((ph - s.swingPh0) / std::max(1e-3f, s.liftPh - s.swingPh0));
    float pitch = s.swingPitch + (std::max(s.swingPitch, kToeOff) - s.swingPitch) * u;
    return {standing(pitch), yaw, pitch, true};
  }
  // (up off the toes while it goes over to the path)
  float join = b.act == Act::Tackle ? 0.7f : 0.6f;  // the path's first key
  float w = smooth01((ph - s.liftPh) / std::max(1e-3f, join - s.liftPh));
  float pitch0 = std::max(s.swingPitch, kToeOff);
  Vector3 from = standing(pitch0);
  from.y += 0.05f * std::sin(PI * w);
  SwingPoint out;
  out.at = lerp3(from, path.at, w);
  out.yaw = yaw + wrapPi(path.yaw - yaw) * w;
  out.pitch = pitch0 + (path.pitch - pitch0) * w;
  return out;
}

// The supporting foot at phase `ph` (world ankle) and its pitch: a step to
// where it goes down (heel first), then still on the grass.
Vector3 plantAnkle(const AnimState& s, float hs, float ph, float& pitch) {
  float u = std::clamp(ph / std::max(0.05f, s.plantPhase), 0.0f, 1.0f);
  pitch = -0.12f * smooth01(u) * (1.0f - smooth01((ph - s.plantPhase) / 0.25f));
  Vector3 down = gait::rollAnkle(s.plantAt, s.plantYaw, pitch, hs);
  if (u >= 1.0f) return down;
  // up off the grass first, across, then down onto the spot
  Vector3 a = lerp3(s.plantFrom, down, smooth01((u - 0.12f) / 0.76f));
  a.y = s.plantFrom.y + (down.y - s.plantFrom.y) * smooth01(u);
  float dist = std::hypot(down.x - s.plantFrom.x, down.z - s.plantFrom.z);
  a.y += (0.02f * hs + 0.12f * dist) * std::sin(PI * u);
  return a;
}

// Where the supporting foot goes down: beside where the ball will be when
// it is struck (the body there by then; a tackle does not stop the body, the
// foot goes down where the body will be halfway through it). Aimed again
// every frame until the foot is down, as the body slows or turns.
void aimPlant(const Body& b, const FigureStyle& st, AnimState& s) {
  float hs = st.heightScale;
  bool kick = b.act == Act::Kick;
  Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  if (kick && std::hypot(b.actDir.x, b.actDir.y) > 0.1f) {
    float l = std::hypot(b.actDir.x, b.actDir.y);
    fwd = {b.actDir.x / l, b.actDir.y / l};
  }
  Vector2 left{fwd.y, -fwd.x};
  float side = s.plantFoot == 0 ? 1.0f : -1.0f;
  float v = std::hypot(b.vel.x, b.vel.y);
  Vector2 vel = v > 4.5f ? Vector2{b.vel.x * 4.5f / v, b.vel.y * 4.5f / v} : b.vel;
  float lead = kick ? strikeIn(b) : 0.5f * b.actDur;
  Vector2 body{b.pos.x + vel.x * lead, b.pos.y + vel.y * lead};
  float out = (kick ? 0.21f : 0.17f) * hs, behind = 0.04f * hs;
  s.plantAt = {body.x + left.x * side * out - fwd.x * behind, body.y + left.y * side * out - fwd.y * behind};
  s.plantYaw = std::atan2(fwd.y, fwd.x) - side * 0.12f;
}

// The feet when a kick or a standing tackle begins: which foot carries the
// body and where it goes down, and where the other foot starts from.
void startPlant(const Body& b, const FigureStyle& st, AnimState& s) {
  float hs = st.heightScale;
  bool kick = b.act == Act::Kick;
  if (kick) {
    s.plantFoot = s.kickLeg > 0.0f ? 0 : 1;
  } else {
    Vector2 bl{std::sin(b.facing), -std::cos(b.facing)};
    float lat = b.actDir.x * bl.x + b.actDir.y * bl.y;
    bool rightIn = std::fabs(lat) > 0.3f ? lat < 0.0f : st.rightFooted;  // the leg that goes in
    s.plantFoot = rightIn ? 0 : 1;
  }
  float side = s.plantFoot == 0 ? 1.0f : -1.0f;
  aimPlant(b, st, s);
  float v = std::hypot(b.vel.x, b.vel.y);
  float lead = kick ? strikeIn(b) : 0.5f * b.actDur;
  int other = 1 - s.plantFoot;
  s.swingGrounded = false;
  if (s.gait.init) {
    const gait::Foot& sf = s.gait.feet[static_cast<size_t>(other)];
    s.plantFrom = s.gait.feet[static_cast<size_t>(s.plantFoot)].ankleNow;
    s.swingFrom = toFigure(b, hs, sf.ankleNow);
    if (sf.planted) {
      s.swingGrounded = true;
      s.swingAt = sf.at;
      s.swingYaw = sf.yaw;
      s.swingPitch = sf.pitchNow;
      // (on the toes for 0.05 s; 0.1 s going into a tackle)
      s.swingPh0 = std::max(0.0f, swingPhase(b));
      s.liftPh = std::min(s.swingPh0 + 0.05f * (kick ? 1.0f : 2.0f) / std::max(0.05f, b.actDur), 0.45f);
    }
  } else {
    s.plantFrom = gait::rollAnkle(s.plantAt, s.plantYaw, 0.0f, hs);
    s.swingFrom = {-side * 0.10f, 0.081f, 0.0f};
  }
  // down once the body is near enough for the leg to reach it
  float travel = std::min(v, 4.5f) * lead / hs;
  s.plantPhase = kick ? std::clamp(1.0f - 0.3f / std::max(0.01f, travel), 0.45f, 0.8f) : 0.35f;
  s.handedOver = false;
}

// Once the ball is struck (the tackle in) the gait carries on from the
// feet: the supporting one where it is, the other in the air.
void handOver(const Body& b, const FigureStyle& st, AnimState& s, float ph) {
  float hs = st.heightScale;
  SwingPoint sw = swingPoint(b, s, hs, ph);
  gait::resume(s.gait, b, hs, s.plantFoot, s.plantAt, s.plantYaw, fromFigure(b, hs, sw.at), b.facing - sw.yaw);
  s.handedOver = true;
}

// The legs of a kick or a standing tackle (figure angles of `a`).
void plantAndSwing(const Body& b, const FigureStyle& st, const AnimState& s, float ph, Angles& a) {
  float hs = st.heightScale;
  auto figYaw = [&](float worldYaw) { return wrapPi(b.facing - worldYaw); };
  int pf = s.plantFoot, of = 1 - pf;
  SwingPoint sw = swingPoint(b, s, hs, ph);
  float hold = 1.0f, clear = sw.grounded ? -1.0f : 0.004f;
  Vector3 plantW;
  float plantPitch = 0.0f, plantYaw = s.plantYaw, plantHold = 1.0f, plantClear = -1.0f;
  if (s.handedOver) {
    // the gait has the feet: the supporting one stays where it went down
    // (until the body has gone on from it), the other comes down onto its
    // next step, out of the follow-through and onto the gait's own swing
    // by the time that comes near the ground (else it would come down off
    // the spot the gait puts it on, and be pulled over the grass to it)
    const gait::Plan& g = s.plan;
    plantW = g.ankle[static_cast<size_t>(pf)];
    plantPitch = g.pitch[static_cast<size_t>(pf)];
    plantYaw = g.yaw[static_cast<size_t>(pf)];
    plantHold = g.hold[static_cast<size_t>(pf)];
    plantClear = g.clear[static_cast<size_t>(pf)];
    float m = std::max(smooth01((ph - 1.15f) / 0.85f), smooth01((g.swing[static_cast<size_t>(of)] - 0.3f) / 0.5f));
    sw.at = lerp3(sw.at, toFigure(b, hs, g.ankle[static_cast<size_t>(of)]), m);
    sw.yaw += wrapPi(figYaw(g.yaw[static_cast<size_t>(of)]) - sw.yaw) * m;
    sw.pitch += (g.pitch[static_cast<size_t>(of)] - sw.pitch) * m;
    hold += (g.hold[static_cast<size_t>(of)] - hold) * m;
    if (m > 0.5f) clear = g.clear[static_cast<size_t>(of)];
  } else {
    plantW = plantAnkle(s, hs, ph, plantPitch);
  }
  // the body comes down onto the foot it puts down: the pelvis low enough
  // for that leg to reach it
  Vector3 pfig = toFigure(b, hs, plantW);
  float dxz = std::hypot(pfig.x - (pf == 0 ? 0.095f : -0.095f), pfig.z);
  const float reach = 0.82f;
  float top = dxz < reach ? pfig.y + std::sqrt(reach * reach - dxz * dxz) - 0.94f : -0.25f;
  a.offset.y = std::max(-0.25f, std::min(a.offset.y, top));
  Angles::Foot plant{plantW, plantYaw, plantPitch, plantHold, plantClear};
  Angles::Foot swing{fromFigure(b, hs, sw.at), b.facing - sw.yaw, sw.pitch, hold, clear};
  a.footL = pf == 0 ? plant : swing;
  a.footR = pf == 0 ? swing : plant;
  a.ik = 1.0f;
  solveLegs(b, hs, a);
  a.clamp = 0.0f;
}

// A kick: back-swing, through the ball the moment it is struck, follow-
// through; the arm on the other side out for balance, the trunk over the
// ball (or back for a lofted ball). Returns its weight.
float kickPose(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  const float even = swingPhase(b);
  const float ph = whipPhase(b, even);  // (the trunk and the arms go with the leg)
  bool rightKicks = s.plantFoot == 0;
  KickStyle k = kickStyleOf(b, rightKicks);
  float kickSide = rightKicks ? -1.0f : 1.0f;  // figure x of the kicking leg
  a.offset = {0.0f, keys(ph, {{0.0f, -0.02f}, {0.6f, -0.03f}, {1.0f, -0.07f}, {1.5f, -0.05f}, {2.0f, -0.035f}}), 0.0f};
  a.body.z = -kickSide * 0.08f * keys(ph, {{0.0f, 0.0f}, {0.6f, 1.0f}, {1.0f, 1.0f}, {2.0f, 0.3f}});
  a.spine.x = keys(ph, {{0.0f, 0.06f}, {0.6f, -0.02f + 0.5f * k.lean}, {1.0f, k.lean}, {1.4f, k.lean + 0.06f}, {2.0f, 0.08f}});
  a.spine.y = (rightKicks ? 1.0f : -1.0f) * keys(ph, {{0.0f, 0.0f}, {0.6f, 0.25f}, {1.0f, 0.0f}, {1.4f, -0.2f}, {2.0f, -0.05f}});
  a.head.x = -0.5f * a.spine.x + 0.15f;  // eyes on the ball
  Vector3 far{keys(ph, {{0.0f, 0.2f}, {0.6f, 0.45f}, {1.0f, 0.25f}, {1.5f, -0.1f}, {2.0f, 0.1f}}), 0.0f,
              keys(ph, {{0.0f, 0.3f}, {0.6f, 1.15f}, {1.0f, 1.25f}, {1.5f, 0.95f}, {2.0f, 0.45f}})};
  Vector3 near{keys(ph, {{0.0f, 0.0f}, {0.6f, -0.45f}, {1.0f, -0.1f}, {1.5f, 0.35f}, {2.0f, 0.1f}}), 0.0f,
               keys(ph, {{0.0f, 0.2f}, {0.6f, 0.45f}, {1.0f, 0.4f}, {2.0f, 0.25f}})};
  (rightKicks ? a.shL : a.shR) = far;
  (rightKicks ? a.shR : a.shL) = near;
  a.elL = a.elR = 0.5f;
  plantAndSwing(b, st, s, even, a);  // (the swing path takes the whip itself)
  return smooth01(even / 0.15f);
}

// A standing tackle: a lunge on the supporting leg, the other foot stretched
// out low to the ball, side of the boot to it, and back.
float tacklePose(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  float ph = swingPhase(b);
  float in = keys(ph, {{0.0f, 0.0f}, {0.7f, 1.0f}, {1.3f, 1.0f}, {2.0f, 0.2f}});
  a.offset = {0.0f, -0.03f - 0.11f * in, 0.0f};
  a.spine.x = 0.1f + 0.3f * in;
  a.head.x = -0.2f * in;
  a.shL = {0.3f, 0.0f, 0.35f + 0.4f * in};
  a.shR = a.shL;
  a.elL = a.elR = 0.5f;
  plantAndSwing(b, st, s, ph, a);
  return smooth01(ph / 0.2f);
}

// Ankle of a leg of the pose (figure space, before the ground shift) and the
// pitch of its foot (+ toes down).
Vector3 ankleOf(const Angles& a, bool left, float& pitch) {
  int thigh = left ? kThighL : kThighR, shin = left ? kShinL : kShinR, foot = left ? kFootL : kFootR;
  Vector3 h = left ? a.hipL : Vector3{-a.hipR.x, -a.hipR.y, -a.hipR.z};
  Matrix W = mul(mul(pelvisMatrix(a), T(Vector3Subtract(kJ[thigh], kJ[kPelvis]))),
                 mul(mul(MatrixRotateY(h.y), MatrixRotateX(left ? -h.x : h.x)), MatrixRotateZ(h.z)));
  W = mul(mul(W, T(Vector3Subtract(kJ[shin], kJ[thigh]))), MatrixRotateX(left ? a.knL : a.knR));
  W = mul(W, T(Vector3Subtract(kJ[foot], kJ[shin])));
  Vector3 toes = dirOut(mul(W, MatrixRotateX(left ? a.anL : a.anR)), {0.0f, 0.0f, 1.0f});
  pitch = std::asin(std::clamp(-toes.y, -1.0f, 1.0f));
  return Vector3Transform({0.0f, 0.0f, 0.0f}, W);
}

// How far the soles of feet put on the ground go into it (the sole points
// forward() puts at y = 0 are this far above the bottom of the boot).
constexpr float kSoleSink = 0.004f;

// Points of the drawn body that can touch the ground. The vertices held by
// one bone move with it as one piece: posed, the lowest of them is one of
// those furthest out in some direction. Those pulled by two bones move with
// the two by their weight, and the same way for the same weight: grouped by
// their bones and their weight (to 1/16), the lowest of a group is again one
// of the furthest out of the group in some direction. So the points are, for
// each group, the vertices furthest out in 1000 directions spread evenly
// over the sphere (bind space); posed, the lowest of them is the lowest
// point of the figure to within a few tenths of a millimetre. (98 directions
// of a lattice, for the vertices grouped only by their first bone, missed
// the front of the flat sole of a boot pointed a little down and the
// vertices a bent joint pulls down by 2 to 3 mm.)
struct BodyHull {
  std::vector<Vector3> pts;
  std::vector<VertexSkin> skin;
};

const BodyHull& bodyHull() {
  static const BodyHull hull = [] {
    BodyHull h;
    PlayerMeshBuilders mb;
    buildPlayerMeshes(mb, 12, false);
    const std::vector<float>& p = mb.base.positions();
    constexpr int kDirs = 1000;
    std::vector<Vector3> dirs;
    dirs.reserve(kDirs);
    const float golden = PI * (3.0f - std::sqrt(5.0f));  // (Fibonacci sphere)
    for (int i = 0; i < kDirs; ++i) {
      float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / kDirs, r = std::sqrt(std::max(0.0f, 1.0f - y * y));
      dirs.push_back({r * std::cos(golden * static_cast<float>(i)), y, r * std::sin(golden * static_cast<float>(i))});
    }
    // group: the bone holding the vertex most, the other one, the weight of
    // that one in 16ths (0: held by one bone)
    std::map<int, std::vector<size_t>> groups;
    for (size_t v = 0; v < mb.base.vertexCount(); ++v) {
      int slot = static_cast<int>(std::lround(mb.base.vertexUv2(v).y));
      if (slot == kSlotProp || slot == kSlotPropCloth || slot == kSlotSpare) continue;
      VertexSkin s = vertexSkin(mb.base, v);
      int b1 = s.bone, b2 = s.bone2;
      float w = s.w2;
      if (w > 0.5f) std::swap(b1, b2), w = 1.0f - w;
      int q = static_cast<int>(std::lround(w * 16.0f));
      if (q == 0) b2 = 0;
      if (b1 < 0 || b1 >= kBoneCount || b2 < 0 || b2 >= kBoneCount) continue;
      groups[(b1 * kBoneCount + b2) * 16 + q].push_back(v);
    }
    std::vector<char> taken(mb.base.vertexCount(), 0);  // (one vertex can be the furthest in several directions)
    for (const auto& group : groups) {
      for (const Vector3& d : dirs) {
        float best = -1e9f;
        size_t pick = group.second.front();
        for (size_t v : group.second) {
          float s = p[v * 3] * d.x + p[v * 3 + 1] * d.y + p[v * 3 + 2] * d.z;
          if (s > best) best = s, pick = v;
        }
        if (taken[pick]) continue;
        taken[pick] = 1;
        h.pts.push_back(Vector3{p[pick * 3], p[pick * 3 + 1], p[pick * 3 + 2]});
        h.skin.push_back(vertexSkin(mb.base, pick));
      }
    }
    return h;
  }();
  return hull;
}

// The points of the hull of the left foot, from its ankle (bind space; the
// right foot is its mirror image).
const std::vector<Vector3>& footHull() {
  static const std::vector<Vector3> pts = [] {
    std::vector<Vector3> v;
    const BodyHull& h = bodyHull();
    for (size_t k = 0; k < h.pts.size(); ++k)
      if (h.skin[k].bone == kFootL && h.skin[k].w2 <= 0.0f) v.push_back(Vector3Subtract(h.pts[k], kJ[kFootL]));
    return v;
  }();
  return pts;
}

// Legs between two poses when one of them has its legs by their angles
// (lying, sliding, diving, getting up). Blending the angles of a leg standing
// on the grass with those of one under a pelvis going down to the ground
// puts the foot deep into the grass halfway (and solving the leg part of the
// way to a foot left on the grass, deeper still). Instead each ankle goes
// straight from where the one pose has it to where the other has it, and the
// leg reaches it from the pelvis in between, the hip turned and the foot
// angled in between the two poses: at either end that is the pose itself.
struct LegEnds {
  std::array<Vector3, 2> ankle{};  // figure space, before the ground shift
  std::array<float, 2> twist{};    // of the hip
  std::array<float, 2> flat{};     // 0..1: the foot put flat on the grass (one that stands on it)
};

LegEnds legEnds(const Angles& a) {
  LegEnds e;
  for (int i = 0; i < 2; ++i) {
    float pitch = 0.0f;
    e.ankle[static_cast<size_t>(i)] = ankleOf(a, i == 0, pitch);
    e.twist[static_cast<size_t>(i)] = i == 0 ? a.hipL.y : a.hipR.y;
  }
  return e;
}

LegEnds lerpEnds(const LegEnds& x, const LegEnds& y, float t) {
  LegEnds e;
  for (size_t i = 0; i < 2; ++i) {
    e.ankle[i] = lerp3(x.ankle[i], y.ankle[i], t);
    e.twist[i] = x.twist[i] + (y.twist[i] - x.twist[i]) * t;
    e.flat[i] = x.flat[i] + (y.flat[i] - x.flat[i]) * t;
  }
  return e;
}

// Hip and knee of each leg of `a`, from its pelvis, put on the ankles of `e`.
// The ankle angles stay those of `a` (or go to the ones that put the sole
// flat on the grass, as much as `e` asks), unless the sole would go into the
// grass: then the foot turns at the ankle, toes or heel up, as far as the
// ankle goes; and what still goes in (the edge of a foot rolled over further
// than the ankle turns, the toes of one pointed down as far as it goes) puts
// the ankle that much higher: the foot stands on that edge, on those toes.
void reachLegs(Angles& a, const LegEnds& e) {
  Vector3 ahead = dirOut(pelvisMatrix(a), {0.0f, 0.0f, 1.0f});
  float heading = std::atan2(ahead.x, ahead.z);
  for (size_t i = 0; i < 2; ++i) {
    bool left = i == 0;
    // (a foot not held: the twist is the one given, not one that turns the
    // foot some way)
    float yaw = heading + (left ? e.twist[i] : -e.twist[i]);
    Vector3 ankle = e.ankle[i];
    LegSolution leg = solveLegOnce(a, left, ankle, yaw, 0.0f, 0.0f, -1.0f);
    float an = left ? a.anL : a.anR, ar = left ? a.arL : a.arR;
    if (e.flat[i] > 0.0f) {
      float flatAn = std::clamp(leg.wantAn, -0.7f, 1.2f);
      Matrix pitched = mul(leg.shin, MatrixRotateX(flatAn));
      Vector3 fx = dirOut(pitched, {1.0f, 0.0f, 0.0f}), fy = dirOut(pitched, {0.0f, 1.0f, 0.0f});
      an += (flatAn - an) * e.flat[i];
      ar += (std::clamp(std::atan2(-fx.y, fy.y), -0.5f, 0.5f) - ar) * e.flat[i];
    }
    // height over the grass of a point of the sole (kSole) for an ankle angle
    auto sole = [&](float ang, Vector3 c) {
      return ankle.y + dirOut(mul(mul(leg.shin, MatrixRotateX(ang)), MatrixRotateZ(ar)), c).y;
    };
    const Vector3 tip = kSole[4], heel{0.0f, -0.081f, -0.055f};
    for (int k = 0; k < 16 && sole(an, tip) < -kSoleSink && an > -0.7f; ++k) an = std::max(-0.7f, an - 0.06f);
    for (int k = 0; k < 16 && sole(an, heel) < -kSoleSink && an < 1.2f; ++k) an = std::min(1.2f, an + 0.06f);
    // (all of the boot: on its side, or under a kneeling leg, it is not the
    // sole that touches)
    for (int k = 0; k < 3; ++k) {
      Matrix foot = mul(mul(leg.shin, MatrixRotateX(an)), MatrixRotateZ(ar));
      float lowest = 1e9f;
      for (Vector3 c : footHull()) lowest = std::min(lowest, ankle.y + dirOut(foot, c).y);
      if (lowest >= -kSoleSink - 1e-4f) break;
      ankle.y += -kSoleSink - lowest;
      leg = solveLegOnce(a, left, ankle, yaw, 0.0f, 0.0f, -1.0f);
    }
    (left ? a.hipL : a.hipR) = {leg.hx, leg.ty, leg.hz};
    (left ? a.knL : a.knR) = leg.kn;
    (left ? a.anL : a.anR) = an;
    (left ? a.arL : a.arR) = ar;
  }
}

// Slide tackle on the grass: sitting back on the hip of the leg tucked
// under (its knee up, the foot flat on the grass), the leading leg
// stretched out along the ground to the ball, the arm on its side back on
// the grass, the other one forward. `right`: the right leg leads.
void slidePose(Angles& a, bool right, float z) {
  // (the whole body: nothing of the running it came from goes on in it)
  a.body = {-1.0f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.785f, z};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  (right ? a.hipR : a.hipL) = {0.5f, 0.0f, 0.1f};
  (right ? a.knR : a.knL) = 0.05f;
  (right ? a.anR : a.anL) = 0.3f;
  (right ? a.hipL : a.hipR) = {1.1f, 0.0f, 0.15f};
  (right ? a.knL : a.knR) = 1.3f;
  (right ? a.anL : a.anR) = -0.6f;
  a.arL = a.arR = 0.0f;
  (right ? a.shR : a.shL) = {-1.5f, 0.0f, 0.5f};
  (right ? a.shL : a.shR) = {0.9f, 0.0f, 0.5f};
  (right ? a.elR : a.elL) = 0.3f;
  (right ? a.elL : a.elR) = 0.6f;
  a.spine = {0.35f, 0.0f, 0.0f};
  a.head = {0.5f, 0.0f, 0.0f};
}

// Where the pelvis is along the body (figure metres, + ahead of the body
// centre of the match) through a slide tackle and getting up from it. It
// slides on with the body, falling behind it as the slide runs out, so as to
// come to rest sitting behind the feet, which come down where the body comes
// to rest; it never goes back (the body has gone on more than it falls
// behind).
float slidePelvisZ(const Body& b, const AnimState& s) {
  float rest = std::hypot(s.slideRest.x - b.pos.x, s.slideRest.y - b.pos.y);
  float x = std::clamp(1.0f - rest / std::max(1.0f, s.slideRun), 0.0f, 1.0f);
  return 0.1f - 0.5f * x * x * x * x;
}

// The feet on the grass where a player getting up from a slide stands up
// (the legs are solved to them), and how far ahead of the body that is
// (figure metres).
float feetAfterSlide(const Body& b, float hs, const AnimState& s, Angles& a) {
  gait::Stance f = gait::stance(s.slideRest, b.facing, hs);
  Angles::Foot* feet[2] = {&a.footL, &a.footR};
  for (size_t i = 0; i < 2; ++i) {
    Angles::Foot& o = *feet[i];
    o.ankle = gait::rollAnkle(f.at[i], f.yaw[i], 0.0f, hs);
    o.yaw = f.yaw[i];
    o.pitch = 0.0f;
    o.hold = 1.0f;
    o.clear = -1.0f;
  }
  return toFigure(b, hs, {s.slideRest.x, 0.0f, s.slideRest.y}).z;
}

// Sitting at the end of a slide, ready to get up: the knees up, the feet
// flat on the grass where he will stand up, the hands on the grass beside
// the hips and a little behind them.
void sitAfterSlide(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  feetAfterSlide(b, st.heightScale, s, a);
  a.body = {-0.55f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.76f, slidePelvisZ(b, s)};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.spine = {0.3f, 0.0f, 0.0f};
  a.head = {0.3f, 0.0f, 0.0f};
  a.shL = a.shR = {-0.2f, 0.0f, 0.3f};
  a.elL = a.elR = 0.05f;
}

// Crouching over the feet halfway up from a slide (the trunk forward over
// them, the arms forward for the balance).
void crouchAfterSlide(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  float ahead = feetAfterSlide(b, st.heightScale, s, a);
  a.body = {0.55f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.52f, ahead - 0.12f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.spine = {0.15f, 0.0f, 0.0f};
  a.head = {-0.35f, 0.0f, 0.0f};
  a.shL = a.shR = {0.7f, 0.0f, 0.3f};
  a.elL = a.elR = 0.5f;
}

// ---------------------------------------------------------------------------
// Skeleton
// ---------------------------------------------------------------------------
// World matrices of the bones for a set of angles, and the vertical shift
// that puts the soles on the ground.
struct Skeleton {
  std::array<Matrix, kBoneCount> W{};
  float lift = 0.0f;
};

Vector3 boneOffset(int bone, int parent, float build) {
  Vector3 off = Vector3Subtract(kJ[bone], kJ[parent]);
  if (bone == kUpperArmL || bone == kUpperArmR) off.x *= build;  // broader shoulders
  return off;
}

Matrix upperArmRot(const Angles& a, bool left) {
  return left ? mul(mul(MatrixRotateY(a.shL.y), MatrixRotateX(-a.shL.x)), MatrixRotateZ(a.shL.z))
              : mul(mul(MatrixRotateY(-a.shR.y), MatrixRotateX(-a.shR.x)), MatrixRotateZ(-a.shR.z));
}

void forward(const Angles& a, float build, Skeleton& sk) {
  auto& W = sk.W;
  W[kPelvis] = pelvisMatrix(a);
  auto child = [&](int bone, int parent, const Matrix& rot) { W[bone] = mul(mul(W[parent], T(boneOffset(bone, parent, build))), rot); };
  child(kSpine, kPelvis, R(a.spine.x, a.spine.y, a.spine.z));
  child(kHead, kSpine, R(a.head.x, a.head.y, a.head.z));
  child(kUpperArmL, kSpine, upperArmRot(a, true));
  child(kForearmL, kUpperArmL, MatrixRotateX(-a.elL));
  child(kUpperArmR, kSpine, upperArmRot(a, false));
  child(kForearmR, kUpperArmR, MatrixRotateX(-a.elR));
  child(kThighL, kPelvis, mul(mul(MatrixRotateY(a.hipL.y), MatrixRotateX(-a.hipL.x)), MatrixRotateZ(a.hipL.z)));
  child(kShinL, kThighL, MatrixRotateX(a.knL));
  child(kFootL, kShinL, mul(MatrixRotateX(a.anL), MatrixRotateZ(a.arL)));
  child(kThighR, kPelvis, mul(mul(MatrixRotateY(-a.hipR.y), MatrixRotateX(-a.hipR.x)), MatrixRotateZ(-a.hipR.z)));
  child(kShinR, kThighR, MatrixRotateX(a.knR));
  child(kFootR, kShinR, mul(MatrixRotateX(a.anR), MatrixRotateZ(-a.arR)));
  // Feet on the ground: the lowest sole point touches y = 0.
  sk.lift = 0.0f;
  if (a.clamp > 0.0f) {
    float minY = 1e9f;
    for (int f : {kFootL, kFootR}) {
      float x = kJ[f].x;
      Matrix skin = mul(W[f], T(Vector3Negate(kJ[f])));
      for (Vector3 p : {Vector3{x, 0.004f, -0.055f}, Vector3{x, 0.004f, 0.205f}}) minY = std::min(minY, Vector3Transform(p, skin).y);
    }
    sk.lift = -minY * a.clamp;
  }
}

// Arm geometry (rest skeleton): elbow below the shoulder, centre of the hand
// below the elbow (the point the hands are put on: wrist + 6 cm).
Vector3 elbowOffset(bool left) { return {left ? 0.015f : -0.015f, -0.275f, 0.0f}; }
Vector3 handOffset(bool left) { return {left ? 0.005f : -0.005f, -0.33f, 0.0f}; }

// Side of a dive: +1 / -1 (towards the left / right of the body), 0 for the
// forward smother.
float diveSide(const Body& b) {
  Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
  Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  float lat = b.actDir.x * left.x + b.actDir.y * left.y;
  float ahead = b.actDir.x * fwd.x + b.actDir.y * fwd.y;
  if (std::fabs(lat) < 0.25f && ahead > 0.0f) return 0.0f;
  return lat >= 0.0f ? 1.0f : -1.0f;
}

// ---------------------------------------------------------------------------
// Goalkeeper dive to the side
// ---------------------------------------------------------------------------
// The match reaches the ball with the hands at match::dive::hands: towards
// the dive from the body centre, as high as the dive goes. The keeper pushes
// off the foot on the side of the dive, which stays planted while the body
// goes over it, the other leg swinging across; in the air the body is
// stretched out along a line to the hands, rolled over onto its side by as
// much as the ball is low (nearly flat for one on the grass, still fairly
// upright for one under the bar), the arms over the head and the hands
// together where the match has them. Then it comes down onto its side on the
// grass (later from higher) and lies there, the arms stretched out beyond
// the head, until the keeper gets up from it.

// Direction of the dive (figure space, horizontal, unit).
Vector3 diveDirection(const Body& b) {
  float c = std::cos(b.facing), sn = std::sin(b.facing);
  Vector3 d{b.actDir.x * sn - b.actDir.y * c, 0.0f, b.actDir.x * c + b.actDir.y * sn};
  float l = std::hypot(d.x, d.z);
  return l > 1e-4f ? Vector3Scale(d, 1.0f / l) : Vector3{1.0f, 0.0f, 0.0f};
}

// When the body starts to come down, and when it is on the grass (s into
// the dive): later and slower from higher up.
float diveLandStart(float up) { return 0.42f + 0.12f * up; }
float diveLanded(float up) { return diveLandStart(up) + 0.2f + 0.22f * up; }

// How much the hands are where the match has them: from the push-off until
// the body comes down.
float diveHandsWeight(float t, float up) {
  return smooth01(t / 0.16f) * (1.0f - smooth01((t - diveLandStart(up)) / 0.16f));
}

// Middle of the two hands of a pose (figure space, before the ground shift).
Vector3 handsMid(const Angles& a, float build) {
  Skeleton sk;
  forward(a, build, sk);
  return Vector3Scale(Vector3Add(Vector3Transform(handOffset(true), sk.W[kForearmL]),
                                 Vector3Transform(handOffset(false), sk.W[kForearmR])),
                      0.5f);
}

// The body from the pelvis to the hands over the head, rolled over by `roll`
// (0: upright) towards the dive `d` (towards the side `side`), and put where
// the middle of the hands is on `hands`. A pelvis that would be less than
// `floor` over the grass is rolled further over instead. (Hands lower than
// 0.3 over the grass are put there: on its side the body is that high at the
// shoulders, the one below resting on the grass; the arms reach the rest of
// the way down.)
void stretchOut(Angles& a, Vector3 d, float side, float roll, Vector3 hands, float floor, float build) {
  hands.y = std::max(hands.y, 0.3f);
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.08f * side};  // the chest a little up from the side the body goes over to
  a.head = {-0.1f, 0.0f, -0.3f * side};  // looking at the ball
  a.shL = a.shR = {2.85f, 0.0f, -0.15f};
  a.elL = a.elR = 0.1f;
  a.clamp = 0.0f;
  for (int it = 0; it < 4; ++it) {
    a.body = {roll * d.z, 0.0f, roll * d.x};
    a.offset = {0.0f, 0.0f, 0.0f};
    Vector3 v = Vector3Subtract(handsMid(a, build), kJ[kPelvis]);  // from the pelvis to the hands
    a.offset = Vector3Subtract(hands, Vector3Add(kJ[kPelvis], v));
    if (kJ[kPelvis].y + a.offset.y >= floor - 1e-3f) break;
    // (v turns with the roll, in the plane of d and the vertical: rolled on
    // until it is no higher than the hands over the floor)
    float along = Vector3DotProduct(v, d), len = std::hypot(along, v.y);
    roll += std::acos(std::clamp((hands.y - floor) / len, -0.35f, 1.0f)) - std::atan2(along, v.y);
  }
}

// In the air, stretched out to the hands of the match at full stretch: the
// leg that pushed off straight on in line with the body, the other one bent.
void diveFly(const Body& b, const FigureStyle& st, float side, float up, Angles& a) {
  Vector3 d = diveDirection(b);
  float hs = st.heightScale;
  Vector3 hands = Vector3Add(Vector3Scale(d, match::dive::kArm / hs), Vector3{0.0f, (0.25f + 1.9f * up) / hs, 0.0f});
  stretchOut(a, d, side, 1.5f + (0.7f - 1.5f) * up, hands, 0.2f, st.build);
  bool left = side > 0.0f;  // the leg that pushed off (below)
  (left ? a.hipL : a.hipR) = {0.1f, 0.0f, -0.15f};
  (left ? a.knL : a.knR) = 0.2f;
  (left ? a.anL : a.anR) = 0.5f;
  (left ? a.hipR : a.hipL) = {0.6f, 0.0f, 0.1f};
  (left ? a.knR : a.knL) = 0.9f;
  (left ? a.anR : a.anL) = 0.3f;
  a.arL = a.arR = 0.0f;
}

// Lying on the side the dive went to (as the dive leaves the keeper, and as
// he gets up from it): the body along the grass, the hands beyond the head
// as far out as the match had them; the leg below straight along the grass,
// the other one bent over it, down onto the grass in front of it.
void diveLie(const Body& b, const FigureStyle& st, float side, Angles& a) {
  Vector3 d = diveDirection(b);
  Vector3 hands = Vector3Add(Vector3Scale(d, match::dive::kArm / st.heightScale), Vector3{0.0f, 0.26f, 0.0f});
  stretchOut(a, d, side, 1.5f, hands, 0.2f, st.build);
  bool left = side > 0.0f;  // the leg below
  (left ? a.hipL : a.hipR) = {0.1f, 0.0f, 0.04f};
  (left ? a.knL : a.knR) = 0.15f;
  (left ? a.anL : a.anR) = 0.4f;
  (left ? a.hipR : a.hipL) = {0.8f, 0.0f, -0.45f};
  (left ? a.knR : a.knL) = 1.1f;
  (left ? a.anR : a.anL) = 0.3f;
  a.arL = a.arR = 0.0f;
}

// The dive to the side `side` (+1 / -1). `a` comes in as the standing pose.
void divePose(const Body& b, const FigureStyle& st, const AnimState& s, float side, Angles& a) {
  float t = b.actTime, hs = st.heightScale;
  float up = std::clamp(b.actParam, 0.0f, 1.0f);
  Angles fly = a, lie = a;
  diveFly(b, st, side, up, fly);
  diveLie(b, st, side, lie);
  // off the push into the air, then down onto the grass
  float k = smooth01(t / 0.22f);
  float land = smooth01((t - diveLandStart(up)) / (diveLanded(up) - diveLandStart(up)));
  LegEnds ends = lerpEnds(legEnds(fly), legEnds(lie), land);
  for (size_t i = 0; i < 2; ++i) {
    float stand = i == 0 ? a.hipL.y : a.hipR.y;
    ends.twist[i] = stand + (ends.twist[i] - stand) * k;
  }
  Angles p = blend(blend(a, fly, k), lie, land);
  if (t < 0.16f) p.offset.y -= 0.05f * std::sin(PI * t / 0.16f);  // down a little first, to push
  // The foot on the side of the dive stays where it was while the body goes
  // over it, pushing (not for long into a dive along the grass: that leg
  // gives way and the body falls onto its side), then goes along with the
  // body; the other one swings across from where it was.
  size_t push = side > 0.0f ? 0 : 1, swing = 1 - push;
  if (s.diveFeetSet) {
    float off = smooth01((t - (0.08f + 0.13f * up)) / 0.12f), lift = smooth01(t / 0.25f);
    ends.ankle[push] = lerp3(toFigure(b, hs, s.diveFeet[push]), ends.ankle[push], off);
    ends.ankle[swing] = lerp3(toFigure(b, hs, s.diveFeet[swing]), ends.ankle[swing], lift);
    // (flat on the grass while they are on it, on an edge or the toes past
    // what the ankle turns)
    ends.flat[push] = 1.0f - off;
    ends.flat[swing] = 1.0f - smooth01(t / 0.12f);
  }
  reachLegs(p, ends);
  a = p;
}

// Forward smother onto a ball in front: the body goes forward and down onto
// the grass face down, the arms out over the head to the ball. `a` comes in
// as the standing pose. The feet stay where they are on the grass while the
// body goes forward over them, then come off it, the legs out behind.
void smotherPose(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  float t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 0.0f;
  float roll = keys(t, {{0.0f, 0.0f}, {0.25f, 1.0f}, {1.0f, 1.0f}});
  Angles down = a;
  down.body = {1.35f, 0.0f, 0.0f};
  down.offset = {0.0f, -0.75f, 0.25f};
  down.shL = down.shR = {2.9f, 0.0f, 0.2f};  // (along the grass, face down)
  down.elL = down.elR = 0.15f;
  down.hipL = {0.2f, 0.0f, 0.15f};
  down.hipR = {0.35f, 0.0f, 0.1f};
  down.knL = 0.35f;
  down.knR = 0.6f;
  down.clamp = 0.0f;
  LegEnds ends = lerpEnds(legEnds(a), legEnds(down), roll);
  Angles p = blend(a, down, roll);
  if (s.diveFeetSet) {
    float off = smooth01((b.actTime - 0.06f) / 0.14f);
    for (size_t i = 0; i < 2; ++i) {
      ends.ankle[i] = lerp3(toFigure(b, st.heightScale, s.diveFeet[i]), ends.ankle[i], off);
      ends.flat[i] = 1.0f - off;
    }
  }
  reachLegs(p, ends);
  a = p;
}

// Pose of the current action written over `a`. Returns its weight (0..1).
// Kneeling upright on both knees, the shins flat on the grass behind them,
// the body leaning `lean` (+ forward, - back): the knee slide, the knees after
// a chance missed. The thighs keep the shins level whatever the lean.
// Face down on the grass, as a fall leaves him (the legs by their angles).
void lyingFaceDown(Angles& a) {
  a.body.x = 1.42f;
  a.offset = {0.0f, -0.80f, -0.25f};
  a.clamp = 0.0f;
  a.shL = {2.4f, 0.0f, 0.5f};
  a.shR = {2.4f, 0.0f, 0.5f};
  a.elL = a.elR = 0.7f;
  a.hipL = {-0.15f, 0.0f, 0.12f};
  a.hipR = {-0.05f, 0.0f, 0.08f};
  a.knL = 0.5f;
  a.knR = 0.8f;
  a.anL = a.anR = 0.6f;
  a.head.x = -0.6f;
}

void kneelPose(Angles& a, float lean) {
  a.body = {lean, 0.0f, 0.0f};
  // (knee joints about 7 cm over the grass, the thighs 0.42 m long)
  a.offset = {0.0f, -0.455f, 0.0f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.hipL = {0.0f, 0.0f, 0.10f};
  a.hipR = {0.0f, 0.0f, 0.10f};
  a.knL = a.knR = 0.5f * PI - lean;
  a.anL = a.anR = 0.95f;  // the tops of the feet towards the grass
  a.arL = a.arR = 0.0f;
  a.clamp = 0.0f;
  a.ik = 0.0f;
}

// Up from a fall (render/Ragdoll), the poses on the way. On the back: the
// trunk pitched back onto the grass, the legs along it, a little bent, the
// arms by the sides, the head up to look along the body.
void lyingFaceUp(Angles& a) {
  a.body = {-1.42f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.80f, -0.45f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.shL = a.shR = {0.25f, 0.0f, 0.5f};
  a.elL = a.elR = 0.3f;
  a.hipL = {0.20f, 0.0f, 0.12f};
  a.hipR = {0.08f, 0.0f, 0.10f};
  a.knL = 0.5f;
  a.knR = 0.25f;
  a.anL = a.anR = 0.3f;
  a.arL = a.arR = 0.0f;
  a.head = {0.4f, 0.0f, 0.0f};
}

// Sitting up on the grass where he lay: leaning back on the hands behind
// him, the knees up and the feet flat in front, where he will stand (the
// pelvis joint 0.165 over the grass: the thighs 45 degrees up, the shins down
// to the soles, the arms straight to the grass behind).
void sittingUp(Angles& a) {
  a.body = {-0.30f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.805f, -0.45f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.15f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.hipL = {2.06f, 0.0f, 0.15f};
  a.hipR = {2.06f, 0.0f, 0.15f};
  a.knL = a.knR = 1.73f;
  a.anL = a.anR = 0.63f;
  a.arL = a.arR = 0.0f;
  a.shL = a.shR = {-0.6f, 0.0f, 0.25f};
  a.elL = a.elR = 0.1f;
  a.head = {0.15f, 0.0f, 0.0f};
}

// On the hands and knees: the trunk level, the thighs straight down onto the
// knees, the shins along the grass behind, the arms straight down onto it.
void handsAndKnees(Angles& a) {
  a.body = {1.35f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.45f, -0.25f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.hipL = {1.35f, 0.0f, 0.10f};
  a.hipR = {1.35f, 0.0f, 0.10f};
  a.knL = a.knR = 0.5f * PI;
  a.anL = a.anR = 0.95f;
  a.arL = a.arR = 0.0f;
  a.shL = a.shR = {1.35f, 0.0f, 0.15f};
  a.elL = a.elR = 0.1f;
  a.head = {-0.9f, 0.0f, 0.0f};
}

// Crouched over the feet on the way up: the trunk forward over them, the
// thighs a little under level, the shins back to the flat feet, the arms
// forward for the balance.
void squatUp(Angles& a) {
  a.body = {0.55f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.235f, -0.15f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.hipL = {1.6f, 0.0f, 0.12f};
  a.hipR = {1.6f, 0.0f, 0.12f};
  a.knL = a.knR = 1.36f;
  a.anL = a.anR = -0.305f;
  a.arL = a.arR = 0.0f;
  a.shL = a.shR = {0.7f, 0.0f, 0.2f};
  a.elL = a.elR = 0.5f;
  a.head = {-0.2f, 0.0f, 0.0f};
}

// Face down with the hands on the grass beside the chest, the elbows up,
// ready to push the body up (the legs as lyingFaceDown has them). The hands
// are put on the grass by getUpHands; these angles are the way there.
void pushUpReady(Angles& a) {
  lyingFaceDown(a);
  a.shL = a.shR = {-0.9f, 0.0f, 0.6f};
  a.elL = a.elR = 2.3f;
  a.head.x = -0.45f;
}

// The pose the get-up starts from, lying on the front or the back (the
// physics of the fall arranges the body that way before it, Ragdoll::kSettle).
Angles lyingToGetUp(bool onBack) {
  Angles a;
  if (onBack) lyingFaceUp(a);
  else pushUpReady(a);
  return a;
}

// Up from where a fall left him (the physics of it, render/Ragdoll): from
// the front pushed up onto the hands and knees, a foot at a time forward
// under the body; from the back sitting up, the heels drawn in, the hands
// pushing off the grass behind; then crouched over the feet and up. The
// lying pose starts where the body lay (turned and moved onto it), which
// fades on the way up: UpKeys has the poses so placed, and when the body
// reaches each (of the get-up's time).
struct UpKeys {
  Angles lie, mid, low;
};
constexpr float kUpMid = 0.42f, kUpLow = 0.72f;

struct UpFrom {
  bool onBack = false;
  float yaw = 0.0f;     // the lying body turned about the vertical (rad)
  Vector3 shift{};      // and moved (figure space)
};
UpFrom upFrom(const AnimState& s) { return {s.upOnBack, s.upYaw, s.upShift}; }

UpKeys upKeys(const UpFrom& u) {
  UpKeys k;
  if (u.onBack) {
    lyingFaceUp(k.lie);
    sittingUp(k.mid);
  } else {
    pushUpReady(k.lie);
    handsAndKnees(k.mid);
  }
  squatUp(k.low);
  k.lie.body.y += u.yaw;
  k.lie.offset = Vector3Add(k.lie.offset, u.shift);
  k.mid.body.y += 0.4f * u.yaw;
  k.mid.offset = Vector3Add(k.mid.offset, Vector3Scale(u.shift, 0.4f));
  return k;
}

// A point (figure space) seen from the pelvis of a pose as if the pose were
// not turned about the vertical, and back.
Vector3 pelvisAt(const Angles& a) { return Vector3Add(kJ[kPelvis], a.offset); }
Vector3 unturned(const Angles& a, Vector3 p) {
  Vector3 d = Vector3Subtract(p, pelvisAt(a));
  float c = std::cos(a.body.y), sn = std::sin(a.body.y);
  return {d.x * c - d.z * sn, d.y, d.x * sn + d.z * c};
}
Vector3 turnedWith(const Angles& a, Vector3 r) {
  float c = std::cos(a.body.y), sn = std::sin(a.body.y);
  return Vector3Add(pelvisAt(a), {r.x * c + r.z * sn, r.y, -r.x * sn + r.z * c});
}

float getUpFromFall(const AnimState& s, float t, Angles& a) {
  const UpKeys k = upKeys(upFrom(s));
  const float u1 = smooth01(t / kUpMid), u2 = smooth01((t - kUpMid) / (kUpLow - kUpMid));
  a = t < kUpMid ? blend(k.lie, k.mid, u1) : blend(k.mid, k.low, u2);
  // The legs by where the feet go: the angles of two poses blended would
  // sweep a foot through the grass on its way from behind the knees to under
  // the body. Coming up onto the knees (onto the seat) the feet are drawn
  // along the grass with the body; then from the knees a foot at a time is
  // brought forward under the body, the right one first, lifted over the
  // grass; sitting, the feet stay where they are as the body rises over them.
  LegEnds e;
  for (size_t i = 0; i < 2; ++i) {
    const bool left = i == 0;
    float p = 0.0f;
    const Vector3 lie = ankleOf(k.lie, left, p), mid = ankleOf(k.mid, left, p), low = ankleOf(k.low, left, p);
    if (t < kUpMid) {
      e.ankle[i] = turnedWith(a, lerp3(unturned(k.lie, lie), unturned(k.mid, mid), u1));
      e.flat[i] = s.upOnBack ? u1 : 0.0f;
    } else if (s.upOnBack) {
      e.ankle[i] = lerp3(mid, low, u2);
      e.flat[i] = 1.0f;
    } else {
      const float v = smooth01((t - kUpMid - (left ? 0.06f : 0.0f)) / 0.26f);
      // (across the grass as the turning pelvis sees it: from where the foot
      // is to under the body, it comes in behind the hip; straight across
      // the ground, with the body turning, it would pass by the side of the
      // hip, where the bent leg can only follow by throwing the knee round)
      e.ankle[i] = turnedWith(a, lerp3(unturned(a, mid), unturned(k.low, low), v));
      e.ankle[i].y = mid.y + (low.y - mid.y) * v + 0.13f * std::sin(PI * v);
      e.flat[i] = v;
      // (the foot turns at the ankle as it steps, not before: still behind
      // the knee it keeps its toes on the grass)
      (left ? a.anL : a.anR) = (left ? k.mid.anL : k.mid.anR) + ((left ? k.low.anL : k.low.anR) - (left ? k.mid.anL : k.mid.anR)) * v;
      (left ? a.arL : a.arR) = (left ? k.mid.arL : k.mid.arR) + ((left ? k.low.arL : k.low.arR) - (left ? k.mid.arL : k.mid.arR)) * v;
    }
    e.twist[i] = left ? a.hipL.y : a.hipR.y;
  }
  reachLegs(a, e);
  return keys(t, {{0.0f, 1.0f}, {kUpLow, 1.0f}, {1.0f, 0.0f}});
}

void trophyPose(const Body& b, const FigureStyle& st, Angles& a);  // (with the hands, below)

// Gestures of the ceremonies of a stoppage (match::Gesture): celebrations,
// reactions to a card, to a goal conceded, to a chance missed. Gestures of
// the arms leave the legs to the gait (they are made walking or running too);
// those on the grass (knees, sitting) give the legs by their angles; the
// crouch and the jump keep the feet of the gait. Where the hands go onto the
// body (hips, head), together (clapping) or round a teammate, the arms are
// solved to it (gestureHands); the angles here are the way there.
float gesturePose(const Body& b, const FigureStyle& st, float t, float ik0, Angles& a) {
  using match::Gesture;
  const Gesture g = match::gestureOf(b.actParam);
  const float sec = b.actTime;
  const float in = keys(t, {{0.0f, 0.0f}, {0.12f, 1.0f}, {0.88f, 1.0f}, {1.0f, 0.0f}});
  switch (g) {
    case Gesture::ArmsOpen:  // the aeroplane, running to the corner
      a.ik = ik0;
      a.shL = a.shR = {0.3f, 0.0f, 1.42f};
      a.elL = a.elR = 0.12f;
      a.spine.x -= 0.08f;
      a.head.x -= 0.12f;
      return in;
    case Gesture::ArmsUp: {  // both fists up, pumping
      a.ik = ik0;
      float pump = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.6f);
      // (actSpeed 0..1: people close on both sides, the arms straight up)
      const float close = std::clamp(b.actSpeed, 0.0f, 1.0f);
      a.shL = a.shR = {2.75f, 0.0f, 0.42f - 0.32f * close};
      a.elL = 0.2f + 0.55f * pump;
      a.elR = 0.2f + 0.55f * (1.0f - pump);
      if (close > 0.0f && in > 1e-3f) {
        // (and on the way there the hands past his own shoulders, the elbows
        // bent: not over whoever stands in front)
        const float fold = close * 1.9f * std::sin(PI * in) / in;
        a.elL += fold;
        a.elR += fold;
      }
      a.spine.x = std::min(a.spine.x, 0.0f) - 0.12f;
      a.head.x = -0.32f;
      return in;
    }
    case Gesture::Point:  // the arm on the teammate's side (solved along the line to him)
      a.ik = ik0;
      a.head.x = -0.05f;
      return in;
    case Gesture::Hug:  // arms round the teammate, leaning into him
      a.ik = ik0;
      a.shL = a.shR = {1.4f, 0.0f, 0.5f};
      a.elL = a.elR = 1.2f;
      a.spine.x += 0.12f;
      a.head.x = 0.1f;
      return in;
    case Gesture::Applaud:
      a.ik = ik0;
      a.shL = a.shR = {1.1f, 0.0f, 0.2f};
      a.elL = a.elR = 1.7f;
      return in;
    case Gesture::HandsOnHips:
      a.ik = ik0;
      a.shL = a.shR = {-0.15f, 0.0f, 0.7f};
      a.elL = a.elR = 1.85f;
      a.head.x += 0.12f;
      return in;
    case Gesture::HandsOnHead:
      a.ik = ik0;
      a.shL = a.shR = {2.3f, 0.0f, 1.0f};
      a.elL = a.elR = 2.3f;
      a.spine.x -= 0.06f;
      a.head.x = 0.05f;
      return in;
    case Gesture::LookUp:  // head back to the sky, hands behind it
      a.ik = ik0;
      a.shL = a.shR = {2.4f, 0.0f, 1.1f};
      a.elL = a.elR = 2.4f;
      a.spine.x -= 0.12f;
      a.head.x = -0.55f;
      return in;
    case Gesture::Protest: {  // arms out, palms up, at the referee
      a.ik = ik0;
      float beat = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.3f);
      a.shL = {0.65f + 0.3f * beat, 0.0f, 0.55f};
      a.shR = {0.65f + 0.3f * (1.0f - beat), 0.0f, 0.55f};
      a.elL = a.elR = 0.85f;
      a.spine.x += 0.06f;
      a.head.x = -0.08f;
      return in;
    }
    case Gesture::Plead: {  // hands together in front of the chest, pumped at the referee
      a.ik = ik0;
      const float pump = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.4f);
      a.shL = a.shR = {1.15f + 0.15f * pump, 0.0f, 0.18f};
      a.elL = a.elR = 1.5f;
      a.spine.x += 0.08f + 0.05f * pump;
      a.head.x = -0.12f;
      return in;
    }
    case Gesture::WaveOff: {  // the right hand up in front waving side to side, the head shaking
      a.ik = ik0;
      const float wave = std::sin(sec * 2.0f * PI * 2.1f);
      a.shR = {1.3f, 0.0f, 0.3f + 0.38f * wave};
      a.elR = 1.15f;
      a.shL = {0.12f, 0.0f, 0.14f};
      a.elL = 0.35f;
      a.head.y += 0.22f * std::sin(sec * 2.0f * PI * 1.5f);
      a.head.x = -0.04f;
      return in;
    }
    case Gesture::RaiseArm: {  // one arm straight up, the hand open (the arm on actDir's side, as Point)
      a.ik = ik0;
      const float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      const Vector3 up{2.85f, 0.0f, 0.2f};
      if (lat >= 0.0f) {
        a.shL = up;
        a.elL = 0.1f;
      } else {
        a.shR = up;
        a.elR = 0.1f;
      }
      a.head.x = -0.08f;
      return in;
    }
    case Gesture::HeadDown:  // shoulders down, looking at the grass
      a.ik = ik0;
      a.shL = a.shR = {0.02f, 0.0f, 0.07f};
      a.elL = a.elR = 0.15f;
      a.spine.x += 0.16f;
      a.head.x = 0.6f;
      return in;
    case Gesture::Calm:  // hands out in front, palms down: easy, easy
      a.ik = ik0;
      a.shL = a.shR = {1.0f, 0.0f, 0.25f};
      a.elL = a.elR = 0.6f;
      return in;
    case Gesture::Crouch: {  // down on the heels, hands on the head (the feet stay)
      a.offset.y -= 0.42f;
      a.offset.z -= 0.1f;
      a.pelvis.x += 0.35f;
      a.spine.x = 0.45f;
      a.head.x = 0.35f;
      a.shL = a.shR = {2.3f, 0.0f, 1.0f};
      a.elL = a.elR = 2.3f;
      a.clamp = 0.0f;
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return keys(t, {{0.0f, 0.0f}, {0.18f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::Jump: {
      // a crouch, up off both feet with a fist to the sky, down again. In a
      // row (a chant): actSpeed > 0, one every so many seconds, the arms kept
      // up all along (the right one, the left one with actDir.x < 0, both
      // with actDir.y > 0.5)
      const bool chant = b.actSpeed > 0.0f;
      const float u = chant ? std::fmod(sec, b.actSpeed) / b.actSpeed : t;
      float up = u < 0.25f || u > 0.75f ? 0.0f : 0.42f * std::sin(PI * (u - 0.25f) / 0.5f);
      float dip = u < 0.25f ? std::sin(PI * u / 0.25f) : u > 0.75f ? std::sin(PI * (u - 0.75f) / 0.25f) : 0.0f;
      if (chant) dip = u < 0.25f || u > 0.75f ? std::sin(PI * (u < 0.25f ? u + 0.25f : u - 0.75f) / 0.5f) : 0.0f;
      float air = std::clamp(up / 0.15f, 0.0f, 1.0f);
      a.offset.y += up - 0.12f * dip;
      a.clamp = 0.0f;
      a.hipL.x = a.hipR.x = 0.6f;
      a.hipL.z = a.hipR.z = 0.06f;
      a.knL = a.knR = 1.1f;
      a.anL = a.anR = 0.5f;
      a.arL = a.arR = 0.0f;
      a.footL.ankle.y += up * st.heightScale;
      a.footR.ankle.y += up * st.heightScale;
      a.ik = 1.0f - smooth01(air);
      a.shR = {2.9f, 0.0f, 0.3f};
      a.elR = 0.25f;
      a.shL = {0.9f + 0.6f * air, 0.0f, 0.6f};
      a.elL = 0.9f;
      a.spine.x = -0.1f * air;
      a.head.x = -0.3f;
      if (chant) {
        // (the other fist at the chest: there are people either side)
        a.shR = {2.9f, 0.0f, 0.12f};
        a.shL = {0.75f + 0.3f * air, 0.0f, 0.1f};
        a.elL = 1.75f;
        if (b.actDir.y > 0.5f) {
          a.shL = {2.75f, 0.0f, 0.12f};
          a.elL = 0.3f;
        } else if (b.actDir.x < 0.0f) {
          std::swap(a.shL, a.shR);
          std::swap(a.elL, a.elR);
        }
      }
      if (a.ik > 0.0f) mixSolvedLegs(b, st.heightScale, a);
      if (chant) return std::min(smooth01(sec / 0.12f), smooth01((b.actDur - sec) / 0.12f));
      return keys(t, {{0.0f, 0.0f}, {0.08f, 1.0f}, {0.92f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::KneeSlide:  // on the knees, chest out, head back, arms wide
      kneelPose(a, -0.12f);
      a.spine = {-0.3f, 0.0f, 0.0f};
      a.head = {-0.45f, 0.0f, 0.0f};
      a.shL = a.shR = {1.0f, 0.0f, 1.25f};
      a.elL = a.elR = 0.25f;
      return keys(t, {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.88f, 1.0f}, {1.0f, 0.0f}});
    case Gesture::KneelHead:  // on the knees, bent forward, hands on the head
      kneelPose(a, 0.15f);
      a.spine = {0.45f, 0.0f, 0.0f};
      a.head = {0.5f, 0.0f, 0.0f};
      a.shL = a.shR = {2.3f, 0.0f, 1.0f};
      a.elL = a.elR = 2.3f;
      return keys(t, {{0.0f, 0.0f}, {0.14f, 1.0f}, {0.86f, 1.0f}, {1.0f, 0.0f}});
    case Gesture::Despair: {
      // the chance of the match gone (item 13.1): he sinks to his knees,
      // falls forward face down on the grass and stays there, then comes
      // back up onto his knees with his hands on his head, and stands
      Angles kneel = a, lie = a;
      kneelPose(kneel, 0.15f);
      kneel.spine = {0.45f, 0.0f, 0.0f};
      kneel.head = {0.5f, 0.0f, 0.0f};
      kneel.shL = kneel.shR = {2.3f, 0.0f, 1.0f};
      kneel.elL = kneel.elR = 2.3f;
      // flat out: the belly and the legs down on the grass, the forehead
      // buried in the arms folded round the head (elbows and forearms on it)
      lie.body = {1.54f, 0.0f, 0.0f};
      lie.offset = {0.0f, -0.852f, -0.25f};
      lie.pelvis = {0.0f, 0.0f, 0.0f};
      lie.spine = {0.0f, 0.0f, 0.0f};
      lie.head = {-0.2f, 0.0f, 0.0f};
      lie.shL = {2.51f, 1.76f, -0.46f};
      lie.elL = 1.99f;
      lie.shR = {2.53f, 1.67f, -0.41f};
      lie.elR = 1.80f;
      lie.hipL = {0.11f, 0.0f, 0.13f};
      lie.hipR = {0.11f, 0.0f, 0.09f};
      lie.knL = lie.knR = 0.13f;
      lie.anL = lie.anR = 1.0f;
      lie.arL = lie.arR = 0.0f;
      lie.clamp = 0.0f;
      lie.ik = 0.0f;
      float down = smooth01(keys(t, {{0.0f, 0.0f}, {0.10f, 0.0f}, {0.24f, 1.0f}, {0.60f, 1.0f}, {0.74f, 0.0f}, {1.0f, 0.0f}}));
      a = blend(kneel, lie, down);
      return keys(t, {{0.0f, 0.0f}, {0.08f, 1.0f}, {0.94f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::BadgeKiss: {
      // the crest of the shirt pulled up to the lips with both hands and
      // kissed, the head bowed to it; then a fist to the stands, the other
      // hand beating on the crest, the chin up (the hands: gestureHands)
      a.ik = ik0;
      const float kiss = keys(t, {{0.0f, 0.0f}, {0.14f, 1.0f}, {0.52f, 1.0f}, {0.64f, 0.0f}, {1.0f, 0.0f}});
      a.shL = {1.2f + 1.55f * (1.0f - kiss), 0.0f, 0.35f + 0.1f * (1.0f - kiss)};
      a.elL = 1.9f - 1.6f * (1.0f - kiss);
      a.shR = {1.2f, 0.0f, 0.35f};
      a.elR = 1.9f;
      a.head.x = 0.42f * kiss - 0.22f * (1.0f - kiss) * smooth01((t - 0.5f) / 0.15f);
      a.head.y = 0.12f * kiss;  // to the crest's side (his left)
      a.spine.x += 0.06f * kiss;
      return in;
    }
    case Gesture::CupEar: {
      // a hand cupped behind the ear on the side of the stands, the face
      // turned away so the ear is to them, the other arm out, beckoning:
      // let me hear you
      a.ik = ik0;
      const float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      const float sx = lat >= 0.0f ? 1.0f : -1.0f;  // + the left hand
      const float beckon = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.1f);
      Vector3& cup = sx > 0.0f ? a.shL : a.shR;
      Vector3& free = sx > 0.0f ? a.shR : a.shL;
      cup = {2.3f, 0.0f, 1.2f};
      free = {0.85f, 0.0f, 0.95f};
      (sx > 0.0f ? a.elL : a.elR) = 2.2f;
      (sx > 0.0f ? a.elR : a.elL) = 0.45f + 0.5f * beckon;
      a.head.y = -sx * 0.32f;
      a.head.x = 0.05f;
      a.spine.x += 0.1f;
      a.spine.z += sx * 0.06f;
      return in;
    }
    case Gesture::Shush: {
      // a finger on the lips to the stands (the right hand: gestureHands),
      // chin up, leaning towards them, the other arm out a little
      a.ik = ik0;
      a.shR = {2.0f, 0.0f, 0.5f};
      a.elR = 2.3f;
      a.shL = {0.35f, 0.0f, 0.55f};
      a.elL = 0.3f;
      a.head.x = -0.1f;
      a.spine.x += 0.1f;
      return in;
    }
    case Gesture::SkyPoint: {
      // the fingers kissed, then both arms straight up to the sky, the head
      // back looking up after them
      a.ik = ik0;
      const float up = smooth01((t - 0.18f) / 0.14f);
      a.shL = {0.3f + 2.68f * up, 0.0f, 0.2f + 0.1f * up};
      a.shR = {0.3f + 2.68f * up, 0.0f, 0.2f + 0.1f * up};
      a.elL = a.elR = 0.05f + 0.25f * (1.0f - up);
      a.head.x = -0.1f - 0.48f * up;
      a.spine.x -= 0.1f * up;
      return in;
    }
    case Gesture::Trophy:  // as long as the ceremony needs, the hands going to it first
      a.ik = ik0;
      trophyPose(b, st, a);
      return smooth01(sec / 0.45f);
    case Gesture::Medal:  // the head bowed for the medal, the arms at the sides
      a.ik = ik0;
      a.spine.x += 0.12f;
      a.head.x = 0.45f;
      a.shL = a.shR = {0.05f, 0.0f, 0.1f};
      a.elL = a.elR = 0.2f;
      return keys(t, {{0.0f, 0.0f}, {0.3f, 1.0f}, {0.72f, 1.0f}, {1.0f, 0.0f}});
    case Gesture::Present: {
      // both hands up in front at head height, as over the head of the one
      // in front, then down again
      a.ik = ik0;
      const float up = keys(t, {{0.0f, 0.0f}, {0.35f, 1.0f}, {0.65f, 1.0f}, {1.0f, 0.0f}});
      a.shL = a.shR = {0.45f + 1.3f * up, 0.0f, 0.24f};
      a.elL = a.elR = 0.95f - 0.45f * up;
      a.head.x = 0.12f;
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::Anticipate: {
      // crouched, the hands on the knees (gestureHands), bouncing a little,
      // looking up at the captain: about to jump with the trophy
      const float bounce = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.8f);
      a.offset.y -= 0.2f + 0.05f * bounce;
      a.offset.z -= 0.04f;
      a.pelvis.x += 0.28f;
      a.spine.x = 0.36f;
      a.head.x = -0.28f;
      a.shL = a.shR = {0.75f, 0.0f, 0.22f};
      a.elL = a.elR = 0.3f;
      a.clamp = 0.0f;
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return std::clamp(sec / 0.4f, 0.0f, 1.0f);
    }
    case Gesture::Winded: {
      // bent over, the hands on the knees (gestureHands), the legs nearly
      // straight, the head hanging, the back going up and down as he breathes
      const float up = std::sin(sec * 2.0f * PI * 0.75f);
      a.offset.y -= 0.10f;
      a.offset.z -= 0.13f;
      a.pelvis = {a.pelvis.x + 0.62f, 0.0f, 0.0f};
      a.spine = {0.46f - 0.045f * up, 0.0f, 0.0f};
      a.head = {-0.30f + 0.05f * up, 0.0f, 0.0f};
      a.shL = a.shR = {0.95f, 0.0f, 0.2f};
      a.elL = a.elR = 0.4f;
      a.clamp = 0.0f;
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      const float left = b.actDur - sec;
      return std::clamp(std::min(sec / 0.55f, left / 0.45f), 0.0f, 1.0f);
    }
    case Gesture::PhotoKneel: {
      // the front row of the photo: down on one knee (the right one; the left
      // one with actDir.x < 0), upright, the other foot flat in front, a hand
      // on the raised knee and the other on the thigh (gestureHands)
      const bool leftDown = b.actDir.x < 0.0f;
      kneelPose(a, 0.0f);
      (leftDown ? a.hipR : a.hipL) = {1.63f, 0.0f, 0.17f};
      (leftDown ? a.knR : a.knL) = 1.63f;
      (leftDown ? a.anR : a.anL) = 0.0f;
      a.spine = {0.05f, leftDown ? 0.05f : -0.05f, 0.0f};
      a.head = {-0.05f, 0.0f, 0.0f};
      a.shL = a.shR = {0.45f, 0.0f, 0.22f};
      a.elL = a.elR = 0.7f;
      return std::clamp(sec / 0.5f, 0.0f, 1.0f);
    }
    case Gesture::Sit: {
      // on the grass, leaning back, knees up and the feet flat in front, the
      // hands behind on the grass
      a.body = {-0.35f, 0.0f, 0.0f};
      a.offset = {0.0f, -0.77f, 0.05f};
      a.pelvis = {0.0f, 0.0f, 0.0f};
      a.hipL = {1.85f, 0.0f, 0.2f};
      a.hipR = {1.85f, 0.0f, 0.14f};
      a.knL = 1.27f;
      a.knR = 1.4f;
      a.anL = a.anR = 0.9f;
      a.arL = a.arR = 0.0f;
      a.spine = {0.15f, 0.0f, 0.0f};
      a.head = {0.2f, 0.0f, 0.0f};
      a.shL = a.shR = {-0.25f, 0.0f, 0.35f};
      a.elL = a.elR = 0.08f;
      a.clamp = 0.0f;
      a.ik = 0.0f;
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    default: break;
  }
  return 0.0f;
}

float actionPose(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  const float ik0 = a.ik;  // the gait's (a gesture of the arms leaves the legs to it)
  a.ik = 0.0f;  // the legs as the action's angles say (the kicks solve theirs)
  float t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 0.0f;
  // throws and kicks from the hands go on past the release (follow-through)
  float tf = b.actDur > 0.0f ? std::max(0.0f, b.actTime / b.actDur) : 0.0f;
  Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
  float lat = b.actDir.x * left.x + b.actDir.y * left.y;
  switch (b.act) {
    case Act::Kick: return kickPose(b, st, s, a);
    case Act::Header: {
      // A short crouch, up so as to be highest when the head meets the ball
      // (as high as the ball needs), the back arched and snapped forward
      // through it, arms up and out for the balance (and the room) in the
      // air, down again in the follow-through.
      float ph = swingPhase(b);
      float jump = 0.06f + 0.40f * std::clamp(b.actParam, 0.0f, 1.0f);
      float r = (1.0f - ph) / 0.75f, f = ph - 1.0f;
      float up = ph < 0.25f ? 0.0f : ph <= 1.0f ? jump * (1.0f - r * r) : jump * (1.0f - f * f);
      float crouch = ph < 0.25f ? std::sin(PI * ph / 0.25f) : 0.0f;
      float air = std::clamp(up / 0.25f, 0.0f, 1.0f);  // (a little hop hardly tucks the legs)
      a.offset = {0.0f, up - 0.07f * crouch, 0.0f};
      a.clamp = 0.0f;
      // in the air the legs tuck up; on the grass (the crouch, the landing)
      // they stand on the feet of the gait, which stay where they are
      a.hipL.x = a.hipR.x = 0.5f;
      a.hipL.z = a.hipR.z = 0.06f;
      a.knL = a.knR = 0.85f;
      a.anL = a.anR = 0.45f;
      a.arL = a.arR = 0.0f;
      // (the feet of the gait go up with the body: they leave the grass
      // without scraping it)
      a.footL.ankle.y += up * st.heightScale;
      a.footR.ankle.y += up * st.heightScale;
      a.ik = 1.0f - smooth01(air);
      a.shL = {0.8f + 0.5f * air, 0.0f, 0.55f + 0.2f * air};
      a.shR = a.shL;
      a.elL = a.elR = 0.9f;
      // (the back arched while going up, then snapped forward, the head with
      // it, still going through the ball when it meets it and stopping in
      // the follow-through: fast, not instant)
      a.spine.x = keys(ph, {{0.0f, 0.1f}, {0.25f, 0.16f}, {0.65f, -0.22f}, {1.25f, 0.32f}, {2.0f, 0.06f}});
      a.head.x = keys(ph, {{0.0f, 0.0f}, {0.65f, -0.25f}, {1.25f, 0.3f}, {2.0f, 0.0f}});
      if (a.ik > 0.0f) mixSolvedLegs(b, st.heightScale, a);
      return smooth01(ph / 0.12f);
    }
    case Act::Tackle: return tacklePose(b, st, s, a);
    case Act::Slide: {
      slidePose(a, lat < 0.0f, slidePelvisZ(b, s));
      // once the tackle is done the legs come in under the body, the feet
      // onto the grass where he will stand up, and the trunk comes up
      float g = smooth01((t - 0.55f) / 0.45f);
      if (g > 0.0f) {
        // (the feet go over the grass from where the slide has them: the
        // legs are solved to them all the way, so they neither sink into
        // the grass nor lift the body off it)
        float hs = st.heightScale, pitchL = 0.0f, pitchR = 0.0f;
        Vector3 fromL = fromFigure(b, hs, ankleOf(a, true, pitchL));
        Vector3 fromR = fromFigure(b, hs, ankleOf(a, false, pitchR));
        Angles sit = a;
        sitAfterSlide(b, st, s, sit);
        a = blend(a, sit, g);
        a.footL = sit.footL, a.footR = sit.footR;
        a.footL.ankle = lerp3(fromL, sit.footL.ankle, g);
        a.footR.ankle = lerp3(fromR, sit.footR.ankle, g);
        a.footL.pitch = pitchL * (1.0f - g);
        a.footR.pitch = pitchR * (1.0f - g);
        a.ik = 1.0f;
        mixSolvedLegs(b, hs, a);
      }
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {1.0f, 1.0f}});
    }
    case Act::Fall:
    case Act::GetUp: {
      float w = downWeight(b.act, t);
      if (b.act == Act::GetUp && s.upSlide) {
        // Up from sitting after a slide, on the feet already on the grass:
        // the trunk comes forward over them, the hands push off the grass
        // and the hips rise into a crouch over the feet; from there he
        // stands up (the standing pose takes over).
        Angles sit = a, up = a;
        sitAfterSlide(b, st, s, sit);
        crouchAfterSlide(b, st, s, up);
        a = blend(sit, up, smooth01(t / 0.4f));
        a.offset.z = sit.offset.z + (up.offset.z - sit.offset.z) * smooth01(t / 0.32f);
        a.offset.y = sit.offset.y + (up.offset.y - sit.offset.y) * smooth01((t - 0.06f) / 0.34f);
        a.ik = 1.0f;
        mixSolvedLegs(b, st.heightScale, a);
        return keys(t, {{0.0f, 1.0f}, {0.4f, 1.0f}, {1.0f, 0.0f}});
      }
      if (b.act == Act::GetUp && s.upFromRag) return getUpFromFall(s, t, a);
      if (b.act == Act::GetUp && s.upSide != 0.0f) {
        // Up from lying on the side where the dive left the keeper: the body
        // rolls back up over the hips, the knees coming in under it halfway.
        diveLie(b, st, s.upSide, a);
        float kneel = std::sin(PI * t);
        a.hipL.x += 1.1f * kneel;
        a.hipR.x += 0.8f * kneel;
        a.knL += 1.5f * kneel;
        a.knR += 1.1f * kneel;
        a.spine.x = 0.35f * kneel;
        return w;
      }
      lyingFaceDown(a);
      return w;
    }
    case Act::ThrowIn: {
      // Both hands carry the ball (match/BallHold: up in front of the face,
      // behind the head, over it and released in front of the forehead); the
      // back arches with the wind-up and comes forward with the throw. The
      // arm angles below only show while the hands take or leave the ball.
      a.spine.x = keys(tf, {{0.0f, 0.0f}, {0.30f, -0.12f}, {0.50f, -0.24f}, {0.62f, -0.28f}, {0.85f, 0.0f}, {1.0f, 0.22f},
                            {1.49f, 0.30f}});
      a.head.x = keys(tf, {{0.0f, 0.0f}, {0.62f, 0.14f}, {1.0f, -0.08f}, {1.49f, -0.05f}});
      a.shL = {keys(tf, {{0.0f, 0.35f}, {0.50f, 2.6f}, {0.62f, 2.9f}, {1.0f, 2.1f}, {1.49f, 1.35f}}), 0.0f, 0.2f};
      a.shR = a.shL;
      a.elL = a.elR = keys(tf, {{0.0f, 1.9f}, {0.50f, 0.8f}, {0.62f, 1.7f}, {1.0f, 0.5f}, {1.49f, 0.3f}});
      // Both feet stay on the grass where they are (as the laws want them):
      // the knees give a little with the wind-up and straighten through the
      // throw.
      a.offset.y -= keys(tf, {{0.0f, 0.0f}, {0.62f, 0.03f}, {1.0f, 0.01f}, {1.49f, 0.0f}});
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return 1.0f;
    }
    case Act::GkDive: {
      float side = diveSide(b);  // 0: forward smother
      if (side == 0.0f) smotherPose(b, st, s, a);
      else divePose(b, st, s, side, a);
      return 1.0f;
    }
    case Act::GkCatch: {
      float high = std::clamp(b.actParam, 0.0f, 1.0f);
      a.shL = {1.35f + 1.3f * high, 0.0f, 0.18f};
      a.shR = a.shL;
      a.elL = a.elR = 0.55f;
      a.spine.x = 0.15f - 0.25f * high;
      a.offset.y = 0.25f * high * std::sin(PI * t);
      a.clamp = high > 0.5f ? 0.0f : 1.0f;
      return keys(t, {{0.0f, 0.0f}, {0.2f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::GkThrow: {
      // Overarm: the right hand takes the ball back behind the shoulder (the
      // trunk turns away) and throws it over the top, the left arm points
      // the way. The right arm follows the ball (match/BallHold).
      a.spine.x = keys(tf, {{0.0f, 0.0f}, {0.55f, -0.15f}, {1.0f, 0.30f}, {1.49f, 0.35f}});
      a.spine.y = keys(tf, {{0.0f, 0.0f}, {0.55f, -0.45f}, {1.0f, 0.25f}, {1.49f, 0.30f}});
      a.pelvis.y = 0.4f * a.spine.y;
      a.shL = {keys(tf, {{0.0f, 0.4f}, {0.3f, 1.3f}, {0.6f, 1.45f}, {1.0f, 0.9f}, {1.49f, 0.55f}}), 0.0f, 0.3f};
      a.elL = 0.25f;
      a.shR = {keys(tf, {{0.0f, 0.4f}, {0.55f, 1.9f}, {1.0f, 2.3f}, {1.49f, 1.0f}}), 0.0f, 0.7f};
      a.elR = keys(tf, {{0.0f, 1.9f}, {0.55f, 1.6f}, {1.0f, 0.4f}, {1.49f, 0.3f}});
      // the feet stay where they are on the grass (the keeper has stopped to
      // throw): the knees give a little in the wind-up
      a.offset.y -= keys(tf, {{0.0f, 0.0f}, {0.55f, 0.03f}, {1.0f, 0.015f}, {1.49f, 0.0f}});
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return 1.0f;
    }
    case Act::GkVolley: {
      // Kick from the hands: the ball is held out, let go (kVolleyDrop) and
      // met by the right foot as it falls (actTime = actDur).
      a.spine.x = keys(tf, {{0.0f, 0.05f}, {0.42f, 0.15f}, {0.75f, 0.10f}, {1.0f, -0.12f}, {1.4f, -0.08f}});
      a.hipR = {keys(tf, {{0.0f, 0.0f}, {0.42f, -0.2f}, {0.72f, -0.6f}, {1.0f, 1.1f}, {1.4f, 1.45f}}), 0.0f, -0.08f};
      a.knR = keys(tf, {{0.0f, 0.15f}, {0.42f, 0.45f}, {0.72f, 1.45f}, {1.0f, 0.25f}, {1.4f, 0.15f}});
      a.anR = keys(tf, {{0.0f, 0.0f}, {0.72f, 0.5f}, {1.0f, 0.75f}, {1.4f, 0.4f}});
      a.hipL = {0.18f, 0.0f, 0.04f};
      a.knL = 0.32f;
      a.anL = -0.12f;
      // arms on the ball until it drops, then out to the sides for balance
      float out = keys(tf, {{0.42f, 0.0f}, {0.7f, 1.0f}});
      a.shL = {0.9f - 0.45f * out, 0.0f, 0.2f + 0.8f * out};
      a.shR = {0.9f - 0.6f * out, 0.0f, 0.2f + 0.6f * out};
      a.elL = a.elR = 1.5f - 1.0f * out;
      a.clamp = 1.0f;
      return 1.0f;
    }
    case Act::Signal: {
      if (std::fabs(lat) > 0.35f) {  // point with the arm on that side
        (lat > 0 ? a.shL : a.shR) = {0.2f, 0.0f, 1.55f};
        (lat > 0 ? a.elL : a.elR) = 0.05f;
      } else {  // both arms forward
        a.shL = {1.5f, 0.0f, 0.2f};
        a.shR = {1.5f, 0.0f, 0.2f};
        a.elL = a.elR = 0.05f;
      }
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Card: {
      // the arm straight up and a little forward, towards the player the
      // card is shown to; the head up to him, not to the sky
      a.shR = {2.88f, 0.0f, 0.1f};
      a.elR = 0.04f;
      a.head.x = -0.06f;
      a.spine.x -= 0.03f;
      return keys(t, {{0.0f, 0.0f}, {0.12f, 1.0f}, {0.9f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Whistle: {
      a.shR = {0.95f, 0.0f, -0.1f};
      a.elR = 2.15f;
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Celebrate:
    case Act::React: return gesturePose(b, st, t, ik0, a);
    default: break;
  }
  if (b.holdingBall) {  // ball held at the chest (the hands are put on it in computePose)
    a.shL = {0.35f, 0.0f, 0.25f};
    a.shR = a.shL;
    a.elL = a.elR = 1.9f;
    return 1.0f;
  }
  return 0.0f;
}

// ---------------------------------------------------------------------------
// The ball in the hands
// ---------------------------------------------------------------------------
const float kArmMax = std::sqrt(0.184925f + 0.1815f);  // shoulder to hand, arm straight
constexpr float kElbowMax = 2.6f;
constexpr float kPalm = 0.029f;  // centre of the hand to the palm (hand mesh 0.026..0.032)

// Upper arm rotation (relative to the chest) and elbow bend that put the
// hand of one arm on `target` (figure space before the ground shift), the
// elbow turned towards `pole` (chest frame). A point out of reach is
// approached as close as the arm goes.
void solveArm(const Skeleton& sk, bool left, float build, Vector3 target, Vector3 pole, Matrix& rot, float& elbow) {
  const Matrix& chest = sk.W[kSpine];
  Vector3 shoulder = Vector3Transform(boneOffset(left ? kUpperArmL : kUpperArmR, kSpine, build), chest);
  Vector3 d = dirIn(chest, Vector3Subtract(target, shoulder));
  float dl = Vector3Length(d);
  Vector3 dn = dl > 1e-5f ? Vector3Scale(d, 1.0f / dl) : Vector3{0.0f, -1.0f, 0.0f};
  float minL = std::sqrt(0.184925f + 0.1815f * std::cos(kElbowMax));
  dl = std::clamp(dl, minL, kArmMax * 0.999f);
  elbow = std::acos(std::clamp((dl * dl - 0.184925f) / 0.1815f, std::cos(kElbowMax), 1.0f));
  Vector3 e = elbowOffset(left);
  Vector3 h{left ? 0.02f : -0.02f, -0.275f - 0.33f * std::cos(elbow), 0.33f * std::sin(elbow)};
  Vector3 hn = Vector3Normalize(h);
  Vector3 en = Vector3Normalize(Vector3Subtract(e, Vector3Scale(hn, Vector3DotProduct(e, hn))));
  Vector3 pn = Vector3Subtract(pole, Vector3Scale(dn, Vector3DotProduct(pole, dn)));
  if (Vector3Length(pn) < 1e-4f) pn = std::fabs(dn.y) < 0.9f ? Vector3{0.0f, -1.0f, 0.0f} : Vector3{0.0f, 0.0f, 1.0f};
  pn = Vector3Normalize(Vector3Subtract(pn, Vector3Scale(dn, Vector3DotProduct(pn, dn))));
  // the rotation takes (h, elbow side, normal) of the arm onto (d, pole side, normal)
  const Vector3 from[3] = {hn, en, Vector3CrossProduct(hn, en)};
  const Vector3 to[3] = {dn, pn, Vector3CrossProduct(dn, pn)};
  float q[3][3] = {};
  for (int k = 0; k < 3; ++k) {
    const float fa[3] = {from[k].x, from[k].y, from[k].z}, ta[3] = {to[k].x, to[k].y, to[k].z};
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) q[r][c] += ta[r] * fa[c];
  }
  rot = MatrixIdentity();
  rot.m0 = q[0][0], rot.m4 = q[0][1], rot.m8 = q[0][2];
  rot.m1 = q[1][0], rot.m5 = q[1][1], rot.m9 = q[1][2];
  rot.m2 = q[2][0], rot.m6 = q[2][1], rot.m10 = q[2][2];
}

// Elbow pole (chest frame): down and out with the ball in front of the
// chest, forward and out above the head; out to the side for the overarm
// throw.
Vector3 armPole(bool left, Vector3 shoulderToTarget, bool oneHand) {
  float side = left ? 1.0f : -1.0f;
  if (oneHand) return {side * 1.0f, -0.3f, 0.0f};
  float up = smooth01((shoulderToTarget.y + 0.15f) / 0.45f);
  return lerp3(Vector3{side * 0.6f, -1.0f, -0.3f}, Vector3{side * 0.75f, 0.15f, 0.65f}, up);
}

// Getting up from a fall (getUpFromFall) the hands push the body up off the
// grass: face down beside the chest, then under the shoulders on the hands
// and knees; on the back by the hips, then behind them sitting up. Each
// pose's place for them is worked out from its shoulders; between two the
// hand goes from the one to the other along the grass, and it comes off it
// as the body rises over the feet. The arms are solved to there (the hand
// lies on the grass however the forearm comes down to it: there is no
// wrist, so it is raised until nothing of it is in the grass), blended in
// over the angles of the pose.
// Points of the hand (forearm frame of the left arm, from the elbow): the
// tips of the fingers and of the thumb, the knuckles round, the heel of it.
constexpr Vector3 kHandPts[] = {{-0.017f, -0.426f, 0.008f}, {-0.005f, -0.362f, 0.050f}, {0.0f, -0.368f, 0.037f}, {0.0f, -0.368f, -0.034f},
                                {0.0135f, -0.368f, 0.0f},   {-0.0135f, -0.368f, 0.0f},  {0.0f, -0.315f, 0.039f}, {0.0f, -0.315f, -0.035f}};
constexpr float kHandSink = 0.004f;

void getUpHands(const UpFrom& u, float t, float build, Skeleton& sk) {
  const float off = u.onBack ? kUpMid : kUpMid + 0.04f;
  const float wh = 1.0f - smooth01((t - off) / 0.2f);
  if (wh <= 0.0f) return;
  const UpKeys k = upKeys(u);
  Skeleton kl, km;
  forward(k.lie, build, kl);
  forward(k.mid, build, km);
  // on the grass by the shoulders of a pose: `side` out, `back` towards the
  // feet, `behind` towards the back of the chest (level, metres)
  auto place = [](const Skeleton& K, bool left, float side, float back, float behind) {
    Vector3 sh = origin(K.W[left ? kUpperArmL : kUpperArmR]);
    auto level = [](Vector3 v) {
      v.y = 0.0f;
      float l = Vector3Length(v);
      return l > 1e-4f ? Vector3Scale(v, 1.0f / l) : Vector3{0.0f, 0.0f, 0.0f};
    };
    Vector3 out = level(dirOut(K.W[kSpine], {left ? 1.0f : -1.0f, 0.0f, 0.0f}));
    Vector3 head = level(dirOut(K.W[kSpine], {0.0f, 1.0f, 0.0f}));
    Vector3 front = level(dirOut(K.W[kSpine], {0.0f, 0.0f, 1.0f}));
    Vector3 p = Vector3Add(sh, Vector3Add(Vector3Scale(out, side), Vector3Add(Vector3Scale(head, -back), Vector3Scale(front, -behind))));
    p.y = 0.03f;
    return p;
  };
  const float u1 = smooth01(t / kUpMid);
  for (int i = 0; i < 2; ++i) {
    const bool left = i == 0;
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    Vector3 from = u.onBack ? place(kl, left, 0.10f, 0.50f, 0.0f) : place(kl, left, 0.08f, 0.10f, 0.0f);
    Vector3 to = u.onBack ? place(km, left, 0.06f, 0.0f, 0.12f) : place(km, left, 0.03f, 0.0f, 0.0f);
    Vector3 target = lerp3(from, to, u1);
    const float side = left ? 1.0f : -1.0f;
    const Vector3 pole = u.onBack ? Vector3{side * 0.5f, 0.0f, -1.0f} : Vector3{side * 0.6f, -0.6f, -0.8f};
    // (the body risen out of the arm's reach: the hand comes up off the
    // grass with it, the arm never locked straight)
    const Vector3 shoulder = origin(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, build))));
    Matrix rot = MatrixIdentity();
    float bend = 0.0f;
    for (int it = 0; it < 3; ++it) {
      const Vector3 reach = Vector3Subtract(target, shoulder);
      const float rl = Vector3Length(reach);
      if (rl > 0.96f * kArmMax) target = Vector3Add(shoulder, Vector3Scale(reach, 0.96f * kArmMax / rl));
      solveArm(sk, left, build, target, pole, rot, bend);
      Matrix upW = mul(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, build))), rot);
      Matrix foreW = mul(mul(upW, T(elbowOffset(left))), MatrixRotateX(-bend));
      float low = 1e9f;
      for (Vector3 c : kHandPts) low = std::min(low, Vector3Transform(left ? c : Vector3{-c.x, c.y, c.z}, foreW).y);
      if (low >= -kHandSink) break;
      target.y += -kHandSink - low;
    }
    // (blended over the arm the pose has now)
    Matrix base = mul(MatrixInvert(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, build)))), sk.W[upper]);
    Quaternion q = QuaternionSlerp(QuaternionFromMatrix(base), QuaternionFromMatrix(rot), wh);
    Vector3 e0 = dirOut(sk.W[upper], {0.0f, 1.0f, 0.0f}), e1 = dirOut(sk.W[fore], {0.0f, 1.0f, 0.0f});
    float el0 = std::acos(std::clamp(Vector3DotProduct(e0, e1), -1.0f, 1.0f));
    float el = el0 + (bend - el0) * wh;
    sk.W[upper] = mul(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, build))), QuaternionToMatrix(q));
    sk.W[fore] = mul(mul(sk.W[upper], T(elbowOffset(left))), MatrixRotateX(-el));
  }
}

// An arm the take-over from a fall brings into the grass (its forearm or
// hand) goes over it instead: the hand raised out of the grass and the arm
// solved to it, the elbow kept the way it points (the rest of the body is not
// lifted for it).
constexpr Vector3 kForearmPts[] = {{0.04f, -0.06f, 0.0f}, {-0.04f, -0.06f, 0.0f}, {0.0f, -0.06f, 0.04f},  {0.0f, -0.06f, -0.04f},
                                   {0.035f, -0.2f, 0.0f}, {-0.035f, -0.2f, 0.0f}, {0.0f, -0.2f, 0.035f}, {0.0f, -0.2f, -0.035f}};

float lowestOfArm(const Matrix& fore, bool left) {
  float low = 1e9f;
  auto at = [&](Vector3 c) { low = std::min(low, Vector3Transform(left ? c : Vector3{-c.x, c.y, c.z}, fore).y); };
  for (Vector3 c : kHandPts) at(c);
  for (Vector3 c : kForearmPts) at(c);
  return low;
}

void armsOverGrass(Skeleton& sk, float build) {
  for (int i = 0; i < 2; ++i) {
    const bool left = i == 0;
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    float low = lowestOfArm(sk.W[fore], left);
    if (low >= -kHandSink) continue;
    Vector3 target = Vector3Transform(handOffset(left), sk.W[fore]);
    const Vector3 pole = dirIn(sk.W[kSpine], Vector3Subtract(origin(sk.W[fore]), origin(sk.W[upper])));
    Matrix rot = MatrixIdentity();
    float bend = 0.0f;
    for (int it = 0; it < 4 && low < -kHandSink; ++it) {
      target.y += -kHandSink - low;
      solveArm(sk, left, build, target, pole, rot, bend);
      sk.W[upper] = mul(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, build))), rot);
      sk.W[fore] = mul(mul(sk.W[upper], T(elbowOffset(left))), MatrixRotateX(-bend));
      low = lowestOfArm(sk.W[fore], left);
    }
  }
}

// A leg the take-over from a fall brings into the grass (the knee, the shin,
// the boot) goes over it: the whole leg turned up at the hip by as much as
// its lowest point is in the grass (the rest of the body is not lifted for it).
void legsOverGrass(Skeleton& sk, float build) {
  const BodyHull& hull = bodyHull();
  const Matrix limb = MatrixScale(0.6f + 0.4f * build, 1.0f, 0.6f + 0.4f * build);
  for (int side = 0; side < 2; ++side) {
    const int bones[3] = {side == 0 ? kThighL : kThighR, side == 0 ? kShinL : kShinR, side == 0 ? kFootL : kFootR};
    auto which = [&](int b) { return b == bones[0] ? 0 : b == bones[1] ? 1 : b == bones[2] ? 2 : -1; };
    auto lowest = [&](Vector3& at) {
      Matrix M[3];
      for (int i = 0; i < 3; ++i)
        M[i] = mul(mul(sk.W[bones[i]], i == 0 ? limb : MatrixIdentity()), T(Vector3Negate(kJ[bones[i]])));
      float low = 1e9f;
      for (size_t k = 0; k < hull.pts.size(); ++k) {
        const VertexSkin& vs = hull.skin[k];
        const int i1 = which(vs.bone), i2 = vs.w2 > 0.0f ? which(vs.bone2) : i1;
        // (the shin and the boot, the knee between thigh and shin: what of the
        // thigh alone lies under the hip goes with the trunk)
        if (i1 < 0 || i2 < 0 || (i1 == 0 && i2 == 0)) continue;
        Vector3 p = lerp3(Vector3Transform(hull.pts[k], M[i1]), Vector3Transform(hull.pts[k], M[i2]), vs.w2);
        if (p.y < low) low = p.y, at = p;
      }
      return low;
    };
    Vector3 at{};
    float low = lowest(at);
    for (int it = 0; it < 3 && low < -kSoleSink; ++it) {
      const Vector3 hip = origin(sk.W[bones[0]]);
      const Vector3 r = Vector3Subtract(at, hip);
      const Vector3 axis = Vector3CrossProduct(r, {0.0f, 1.0f, 0.0f});
      const float al = Vector3Length(axis);
      if (al < 1e-4f) break;
      // (turning about r x up raises the point by the angle times |r x up|)
      const float ang = (-kSoleSink - low) / al;
      const Matrix turn = mul(mul(T(hip), MatrixRotate(Vector3Scale(axis, 1.0f / al), ang)), T(Vector3Negate(hip)));
      for (int b : bones) sk.W[b] = mul(turn, sk.W[b]);
      low = lowest(at);
    }
  }
}

// Where the hands of a gesture go (match::Gesture; figure space before the
// ground shift): onto the hips, onto the head or behind it, together in
// front of the chest (clapping), round a teammate, out in front palms down,
// or along the line to a teammate (pointing). Arms not listed go by the
// angles of the pose.
struct GestureHands {
  std::array<bool, 2> on{};          // 0 left, 1 right
  std::array<Vector3, 2> target{};
  std::array<Vector3, 2> pole{};     // chest frame
};

Vector3 figurePoint(Vector3 local) { return {local.z, local.y, local.x}; }

// How far overhead the hands with the trophy are: 0 in front of him .. 1.
float overhead(float handsY) { return smooth01((handsY - 1.42f) / 0.45f); }

// The trophy between the hands of whoever holds it (match::Gesture::Trophy).
// Where the hands are goes by the ceremony (Body::holdFrom the middle between
// them, actDir.x half the width between them), and the body goes with them:
// the knees give under it (actSpeed), the trunk leans as far forward as the
// arms need, the head bows until the lips are on it (actDir.y: kKissLips);
// with it overhead he stands tall, the chest out. The legs stay with the gait.
void trophyPose(const Body& b, const FigureStyle& st, Angles& a) {
  const float hs = std::max(0.3f, st.heightScale), half = std::clamp(b.actDir.x, 0.03f, 0.4f) / hs;
  const Vector3 mid = figurePoint(b.holdFrom);
  const float bow = std::clamp(b.actDir.y, 0.0f, 1.0f), give = std::clamp(b.actSpeed, 0.0f, 1.0f);
  const float over = overhead(mid.y) * (1.0f - bow);  // (kissing a tall one his hands are high as well)
  a.shL = a.shR = {0.95f + 2.0f * over, 0.0f, 0.32f - 0.12f * over};
  a.elL = a.elR = 1.55f - 1.3f * over;
  a.spine.x += (0.06f - a.spine.x) * bow;
  a.spine.x += (-0.10f - a.spine.x) * over;
  a.head.x = 0.1f + 0.14f * bow - 0.25f * over;
  a.offset.y -= 0.17f * give;
  a.offset.z -= 0.05f * give;
  a.pelvis.x += 0.14f * give;
  // over it as far as both hands need to reach it with the elbows a little
  // bent (less and less of it on the way overhead, where the arms are straight)
  const float reach = (0.93f + 0.1f * over) * kArmMax;
  auto leanOver = [](Angles& x, float lean) {
    x.pelvis.x += 0.45f * lean;
    x.spine.x += 0.55f * lean;
    x.offset.z -= 0.16f * std::sin(lean);  // (the hips go back as the chest goes forward)
    x.offset.y -= 0.03f * lean;
  };
  auto beyond = [&](float lean) {
    Angles x = a;
    leanOver(x, lean);
    Skeleton sk;
    forward(x, st.build, sk);
    float worst = -1.0f;
    for (bool left : {true, false}) {
      Vector3 shoulder = origin(sk.W[left ? kUpperArmL : kUpperArmR]);
      shoulder.y += sk.lift;
      worst = std::max(worst, Vector3Distance(Vector3{mid.x + (left ? half : -half), mid.y, mid.z}, shoulder) - reach);
    }
    return worst;
  };
  if (over < 1.0f && beyond(0.0f) > 0.0f) {
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 10; ++i) {
      const float lean = 0.5f * (lo + hi);
      (beyond(lean) > 0.0f ? lo : hi) = lean;
    }
    leanOver(a, hi);
  }
  if (a.ik > 0.0f) mixSolvedLegs(b, hs, a);
}

GestureHands gestureHands(const Body& b, const Skeleton& sk, float build, float hs) {
  using match::Gesture;
  GestureHands h;
  if (b.act != Act::Celebrate && b.act != Act::React) return h;
  const auto& W = sk.W;
  auto at = [&](int bone, Vector3 p) { return Vector3Transform(p, W[bone]); };
  auto both = [&](Vector3 local, int bone, Vector3 pole) {
    for (size_t i = 0; i < 2; ++i) {
      float sx = i == 0 ? 1.0f : -1.0f;
      h.on[i] = true;
      h.target[i] = at(bone, Vector3{sx * local.x, local.y, local.z});
      h.pole[i] = Vector3{sx * pole.x, pole.y, pole.z};
    }
  };
  switch (match::gestureOf(b.actParam)) {
    case Gesture::HandsOnHips: both({0.17f * build + 0.035f, 0.07f, 0.0f}, kPelvis, {1.0f, 0.0f, -0.6f}); break;
    case Gesture::HandsOnHead:
    case Gesture::Crouch:
    case Gesture::KneelHead: both({0.055f, 0.29f, -0.02f}, kHead, {1.0f, 0.3f, 0.5f}); break;
    case Gesture::LookUp: both({0.045f, 0.17f, -0.12f}, kHead, {1.0f, 0.4f, 0.2f}); break;
    case Gesture::Applaud: {
      // palm to palm in front of the breastbone, the forearms coming up to it
      // from the elbows at his sides; actSpeed 0..1: higher, up to over the head
      const float open = 0.5f + 0.5f * std::cos(b.actTime * 2.0f * PI * 2.6f), high = std::clamp(b.actSpeed, 0.0f, 1.0f);
      both(lerp3(Vector3{0.02f + 0.1f * open, 0.26f, 0.36f}, Vector3{0.02f + 0.13f * open, 0.86f, 0.12f}, high), kSpine,
           lerp3(Vector3{0.3f, -1.0f, -0.1f}, Vector3{1.0f, 0.0f, 0.35f}, high));
      break;
    }
    case Gesture::Hug: both({0.2f, 0.3f, 0.43f}, kSpine, {1.0f, 0.1f, -0.1f}); break;
    case Gesture::Calm: {
      float bob = 0.04f * std::sin(b.actTime * 2.0f * PI * 1.2f);
      both({0.17f, 0.17f + bob, 0.46f}, kSpine, {1.0f, -0.5f, -0.2f});
      break;
    }
    case Gesture::Plead: {  // palm to palm in front of the chest, pushed out and back
      const float pump = 0.5f + 0.5f * std::sin(b.actTime * 2.0f * PI * 1.4f);
      both({0.022f, 0.3f + 0.03f * pump, 0.34f + 0.08f * pump}, kSpine, {0.8f, -0.6f, -0.2f});
      break;
    }
    case Gesture::BadgeKiss: {
      // both hands pull the crest (left of the chest) up to the lips, then
      // the right hand beats on it (the left fist up to the stands: angles)
      const float t = b.actDur > 0.0f ? b.actTime / b.actDur : 0.0f;
      if (t < 0.58f) {
        h.on = {true, true};
        h.target[0] = at(kSpine, Vector3{0.08f, 0.44f, 0.2f});
        h.target[1] = at(kSpine, Vector3{0.0f, 0.45f, 0.21f});
        h.pole[0] = {1.0f, -0.7f, -0.1f};
        h.pole[1] = {-1.0f, -0.7f, -0.1f};
      } else {
        const float beat = 0.5f + 0.5f * std::cos(b.actTime * 2.0f * PI * 2.2f);
        h.on[1] = true;
        h.target[1] = at(kSpine, Vector3{0.08f, 0.31f, 0.16f + 0.05f * beat});
        h.pole[1] = {-1.0f, -0.4f, 0.2f};
      }
      break;
    }
    case Gesture::CupEar: {
      // the hand behind the ear on the stands' side (as the pose turns it)
      const float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      const size_t i = lat >= 0.0f ? 0 : 1;
      const float sx = i == 0 ? 1.0f : -1.0f;
      h.on[i] = true;
      h.target[i] = at(kHead, Vector3{sx * 0.13f, 0.16f, -0.02f});
      h.pole[i] = {sx * 1.0f, 0.05f, 0.25f};
      break;
    }
    case Gesture::Shush:
      // the right hand upright in front of the mouth, a finger on the lips
      h.on[1] = true;
      h.target[1] = at(kHead, Vector3{-0.005f, 0.045f, 0.165f});
      h.pole[1] = {-1.0f, -0.8f, 0.0f};
      break;
    case Gesture::SkyPoint:
      // first the fingers kissed (the right hand at the lips)
      if (b.actDur > 0.0f && b.actTime < 0.2f * b.actDur) {
        h.on[1] = true;
        h.target[1] = at(kHead, Vector3{-0.01f, 0.05f, 0.17f});
        h.pole[1] = {-1.0f, -0.8f, 0.0f};
      }
      break;
    case Gesture::Trophy: {
      // on the trophy, either side of it: the elbows down in front of the
      // chest (the palms facing each other), forward and out overhead
      const Vector3 mid = figurePoint(b.holdFrom);
      const float half = std::clamp(b.actDir.x, 0.03f, 0.4f) / std::max(0.3f, hs), over = overhead(mid.y);
      // (well below the shoulders, by the base of a trophy standing on
      // something: the elbows out at the sides, over it, not down into it)
      const float out = smooth01((1.31f - mid.y) / 0.2f);
      for (size_t i = 0; i < 2; ++i) {
        const float sx = i == 0 ? 1.0f : -1.0f;
        h.on[i] = true;
        h.target[i] = {mid.x + sx * half, mid.y - sk.lift, mid.z};
        h.pole[i] = lerp3(lerp3(Vector3{sx * 0.6f, -1.0f, -0.25f}, Vector3{sx, 0.15f, -0.1f}, out), Vector3{sx * 0.7f, 0.0f, 0.8f}, over);
      }
      break;
    }
    case Gesture::Anticipate:  // on the knees, just above them
      h.on = {true, true};
      h.target[0] = at(kShinL, Vector3{0.0f, 0.03f, 0.1f});
      h.target[1] = at(kShinR, Vector3{0.0f, 0.03f, 0.1f});
      h.pole[0] = {1.0f, 0.0f, -0.4f};
      h.pole[1] = {-1.0f, 0.0f, -0.4f};
      break;
    case Gesture::Winded:  // on the thighs, just above the knees, the elbows out
      h.on = {true, true};
      h.target[0] = at(kThighL, Vector3{0.0f, -0.33f, 0.095f});
      h.target[1] = at(kThighR, Vector3{0.0f, -0.33f, 0.095f});
      h.pole[0] = {1.0f, 0.1f, -0.5f};
      h.pole[1] = {-1.0f, 0.1f, -0.5f};
      break;
    case Gesture::PhotoKneel: {
      // one on the raised knee, the other on the thigh he kneels on
      const bool leftDown = b.actDir.x < 0.0f;
      const Vector3 knee{0.0f, -0.35f, 0.088f}, thigh{0.0f, -0.12f, 0.098f};
      h.on = {true, true};
      h.target[0] = at(kThighL, leftDown ? thigh : knee);
      h.target[1] = at(kThighR, leftDown ? knee : thigh);
      h.pole[0] = {1.0f, -0.3f, -0.5f};
      h.pole[1] = {-1.0f, -0.3f, -0.5f};
      break;
    }
    case Gesture::Point: {
      // (actDir in the world; the figure's left is +x, its front +z)
      float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      float ahead = b.actDir.x * std::cos(b.facing) + b.actDir.y * std::sin(b.facing);
      size_t i = lat >= 0.0f ? 0 : 1;  // the arm on his side
      float sx = i == 0 ? 1.0f : -1.0f;
      Vector3 dir = Vector3Normalize(Vector3{lat, 0.35f, std::max(ahead, -0.2f)});
      Vector3 shoulder = at(kSpine, boneOffset(i == 0 ? kUpperArmL : kUpperArmR, kSpine, build));
      h.on[i] = true;
      h.target[i] = Vector3Add(shoulder, Vector3Scale(dir, 0.7f));
      h.pole[i] = Vector3{sx, -0.4f, -0.3f};
      break;
    }
    default: break;
  }
  return h;
}

// Elbow pole (chest frame) of the arms stretched out in a dive to the side
// `side`: in front of the face, a little away from the grass. (Out to the
// side, as above, is down into the grass for the arm below once the body
// lies on that side.) Diving forward, face down (`side` 0): out to its own
// side and up from the grass, which the chest faces.
Vector3 divePole(float side, bool left) {
  if (side == 0.0f) return {left ? 0.8f : -0.8f, 0.1f, -0.4f};
  return {-side * 0.3f, 0.1f, 1.0f};
}

// What the hands do with the ball this frame (figure space: x left, y up,
// z forward, metres of the 1.80 m figure, ground at y = 0).
struct HandsPlan {
  bool active = false;     // the hands follow `point`
  bool ball = false;       // the ball is at `point` (in the hands, or dropped for a kick)
  bool oneHand = false;    // right hand only
  bool fromDive = false;   // `point` comes from the stretched arms (dive)
  bool fromChest = false;  // `point` stays in front of the chest (body not upright)
  bool fromDiveBall = false;  // getting up from a dive: starts where the dive held it
  bool dive = false;          // diving: the hands reach for where the match has them
  float down = 0.0f;          // on the ground: `point` goes to the stretched hands
  float t = 0.0f;             // 0..1 through the action
  Vector3 point{};
  Vector3 palm{0.0f, 1.0f, 0.0f};  // one hand: from the hand to the ball
  float reach = 1.0f;              // 0..1 hands going down to a ball that waits low
};

HandsPlan handsPlan(const Body& b, const FigureStyle& st, const AnimState& s) {
  HandsPlan h;
  if (b.act == Act::GkDive && !b.holdingBall) {
    // diving for the ball: the hands go where the match has them, from the
    // push-off until the body comes down
    h.active = h.dive = true;
    h.point = toFigure(b, st.heightScale, match::dive::hands(b));
    h.reach = diveHandsWeight(b.actTime, std::clamp(b.actParam, 0.0f, 1.0f));
    return h;
  }
  if (b.act == Act::PlaceBall) {
    // putting the ball down: the hands take it to the grass (the body bends
    // down as far as they need, see crouchFor), let it go and come back up
    // with the body straightening as they do
    match::hold::Point p = match::hold::path(b, st.role == FigureRole::Keeper, st.heightScale);
    float t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 1.0f;
    h.point = figurePoint(p.local);
    h.ball = b.holdingBall;
    h.active = true;
    h.reach = t < match::hold::kPlaceRelease ? 1.0f : 1.0f - smooth01((t - match::hold::kPlaceRelease) / (1.0f - match::hold::kPlaceRelease));
    return h;
  }
  bool released = !b.holdingBall && (b.act == Act::ThrowIn || b.act == Act::GkThrow) && b.actTime >= b.actDur;
  if (!b.holdingBall && !released) return h;
  if (b.holdingBall && b.act == Act::GkDive) {
    h.active = h.ball = h.fromDive = true;
    return h;
  }
  if (b.holdingBall && (b.act == Act::Fall || b.act == Act::GetUp)) {
    // On the ground the ball is held out between the hands; it comes to the
    // chest as the body comes up (from where the dive held it, after a dive).
    h.t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 1.0f;
    h.active = h.ball = h.fromChest = true;
    h.down = downWeight(b.act, h.t);
    // lying on the side the chest is free: the ball comes to it straight away
    if (b.act == Act::GetUp && s.upSide != 0.0f) h.down = 1.0f - smooth01(h.t / 0.4f);
    h.fromDiveBall = b.act == Act::GetUp && s.diveBallSet;
    return h;
  }
  if (b.holdingBall && (b.act == Act::Slide || b.act == Act::Tackle || b.act == Act::Header || b.act == Act::Kick)) {
    h.active = h.ball = h.fromChest = true;
    return h;
  }
  match::hold::Point p = match::hold::path(b, st.role == FigureRole::Keeper, st.heightScale);
  h.point = figurePoint(p.local);
  h.ball = b.holdingBall;
  h.active = p.inHands || released;
  h.oneHand = p.oneHand;
  h.reach = p.reach;
  if (h.oneHand) {
    // the ball sits on the palm: under it while carried back, behind it in the throw
    float t = b.actDur > 0.0f ? b.actTime / b.actDur : 1.0f;
    Vector3 n = t < 0.55f ? lerp3(Vector3{0.0f, 1.0f, 0.0f}, Vector3{0.55f, 0.8f, 0.0f}, smooth01((t - 0.2f) / 0.35f))
                          : lerp3(Vector3{0.55f, 0.8f, 0.0f}, Vector3{0.85f, 0.45f, 0.0f}, smooth01((t - 0.55f) / 0.45f));
    h.palm = Vector3Normalize(figurePoint(n));
  }
  return h;
}

// Where each hand goes (figure space, ground at y = 0): on the two sides of
// the ball, a little behind and below its centre, or under/behind it for
// the one-hand throw.
void handTargets(const HandsPlan& plan, const Skeleton& sk, float heightScale, Vector3& left, Vector3& right) {
  float rb = match::kBallRadius / heightScale;
  if (plan.oneHand) {
    right = Vector3Subtract(plan.point, Vector3Scale(plan.palm, rb + kPalm * 0.9f));
    left = plan.point;
    return;
  }
  const Matrix& chest = sk.W[kSpine];
  Vector3 ax = Vector3Normalize(dirOut(chest, {1.0f, 0.0f, 0.0f}));
  Vector3 ay = Vector3Normalize(dirOut(chest, {0.0f, 1.0f, 0.0f}));
  Vector3 az = Vector3Normalize(dirOut(chest, {0.0f, 0.0f, 1.0f}));
  Vector3 base = Vector3Subtract(plan.point, Vector3Add(Vector3Scale(ay, 0.018f), Vector3Scale(az, 0.022f)));
  left = Vector3Add(base, Vector3Scale(ax, rb + kPalm));
  right = Vector3Subtract(base, Vector3Scale(ax, rb + kPalm));
}

// Squat with the back bent forward (c = 1 puts the hands on a ball on the
// ground about 0.35 m in front of the feet).
void crouch(Angles& a, float c) {
  a.clamp = std::max(a.clamp, std::min(1.0f, c * 10.0f));  // the soles stay on the ground
  a.pelvis.x += 0.6f * c;
  a.spine.x += 0.85f * c;
  a.head.x -= 0.55f * c;
  a.hipL.x += 1.85f * c;
  a.hipR.x += 1.85f * c;
  a.hipL.z += 0.42f * c;  // knees apart: the ball comes up between them
  a.hipR.z += 0.42f * c;
  a.knL += 2.1f * c;
  a.knR += 2.1f * c;
  a.anL -= 0.6f * c;
  a.anR -= 0.6f * c;
}

// How far the hands of the plan are beyond a comfortable reach (< 0: within).
float reachExcess(const Angles& a, const HandsPlan& plan, float build, float heightScale) {
  Skeleton sk;
  forward(a, build, sk);
  Vector3 tl, tr;
  handTargets(plan, sk, heightScale, tl, tr);
  float worst = -1.0f;
  for (bool left : {true, false}) {
    if (left && plan.oneHand) continue;
    Vector3 sh = origin(sk.W[left ? kUpperArmL : kUpperArmR]);
    sh.y += sk.lift;
    worst = std::max(worst, Vector3Distance(left ? tl : tr, sh) - kArmMax * 0.93f);
  }
  return worst;
}

// Least crouch (0..1) that brings a low ball within reach of the hands.
float crouchFor(const Angles& a, const HandsPlan& plan, float build, float heightScale) {
  float e0 = reachExcess(a, plan, build, heightScale);
  if (e0 <= 0.0f) return 0.0f;
  Angles full = a;
  crouch(full, 1.0f);
  float e1 = reachExcess(full, plan, build, heightScale);
  if (e1 >= e0) return 0.0f;  // bending would not help (ball above the shoulders)
  if (e1 > 0.0f) return 1.0f;
  float lo = 0.0f, hi = 1.0f;
  for (int i = 0; i < 8; ++i) {
    float mid = 0.5f * (lo + hi);
    Angles x = a;
    crouch(x, mid);
    (reachExcess(x, plan, build, heightScale) > 0.0f ? lo : hi) = mid;
  }
  return hi;
}

void writeRows(Vector4* dst, const Matrix& m) {
  dst[0] = {m.m0, m.m4, m.m8, m.m12};
  dst[1] = {m.m1, m.m5, m.m9, m.m13};
  dst[2] = {m.m2, m.m6, m.m10, m.m14};
}

Vector4 v4(Rgb c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f}; }
Vector3 v3(Rgb c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; }

uint32_t hashKey(const std::string& s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) h = (h ^ c) * 16777619u;
  return gfx::hash32(h);
}

// --- tiny software painter for the head texture (src-over blending) ---
void blendPixel(Image& img, int x, int y, Color c, float coverage = 1.0f) {
  if (x < 0 || y < 0 || x >= img.width || y >= img.height) return;
  float a = c.a / 255.0f * std::clamp(coverage, 0.0f, 1.0f);
  if (a <= 0.0f) return;
  Color* px = static_cast<Color*>(img.data) + y * img.width + x;
  float da = px->a / 255.0f;
  float oa = a + da * (1.0f - a);
  auto ch = [&](unsigned char s, unsigned char d) {
    return static_cast<unsigned char>(std::clamp((s * a + d * da * (1.0f - a)) / std::max(oa, 1e-4f), 0.0f, 255.0f));
  };
  px->r = ch(c.r, px->r);
  px->g = ch(c.g, px->g);
  px->b = ch(c.b, px->b);
  px->a = static_cast<unsigned char>(std::clamp(oa * 255.0f, 0.0f, 255.0f));
}

void paintEllipse(Image& img, float cx, float cy, float rx, float ry, Color c) {
  int x0 = static_cast<int>(std::floor(cx - rx - 1)), x1 = static_cast<int>(std::ceil(cx + rx + 1));
  int y0 = static_cast<int>(std::floor(cy - ry - 1)), y1 = static_cast<int>(std::ceil(cy + ry + 1));
  float edge = std::min(rx, ry);
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
      float d = std::sqrt(dx * dx + dy * dy);
      blendPixel(img, x, y, c, (1.0f - d) * edge + 0.5f);
    }
}

void paintRect(Image& img, int x, int y, int w, int h, Color c) {
  for (int yy = y; yy < y + h; ++yy)
    for (int xx = x; xx < x + w; ++xx) blendPixel(img, xx, yy, c);
}

Color rgba(Rgb c, unsigned char a = 255) { return Color{c.r, c.g, c.b, a}; }

// The figure's frame in the world (figure units to metres): the body where
// it is on what it stands on, turned to its facing.
Matrix figureModel(Vector2 pos, float floorY, float facing, float hs) {
  return mul(mul(MatrixTranslate(pos.x, floorY, pos.y), MatrixRotateY(PI * 0.5f - facing)), MatrixScale(hs, hs, hs));
}

// A rigid frame part of the way to another (the turn slerped, the origin
// moved along).
Matrix rigidBlend(const Matrix& a, const Matrix& b, float t) {
  Matrix m = QuaternionToMatrix(QuaternionSlerp(QuaternionFromMatrix(a), QuaternionFromMatrix(b), t));
  m.m12 = a.m12 + (b.m12 - a.m12) * t;
  m.m13 = a.m13 + (b.m13 - a.m13) * t;
  m.m14 = a.m14 + (b.m14 - a.m14) * t;
  return m;
}

// A direction of the world in the frame of a figure facing `facing` (figure
// units).
Vector3 intoFigure(float facing, float hs, Vector2 world) {
  Vector2 fwd{std::cos(facing), std::sin(facing)}, left{std::sin(facing), -std::cos(facing)};
  return {(world.x * left.x + world.y * left.y) / hs, 0.0f, (world.x * fwd.x + world.y * fwd.y) / hs};
}

constexpr float kRagBlend = 0.3f;  // s: the get-up takes over from the fallen body
constexpr float kFallAgain = 0.25f;  // s: a fall no older than this is one the contact has just begun

// The bones from where the fall left them (`from`, figure space) to those of
// the pose (`to`) by `t`: the pelvis moved and turned between the two, and
// each bone turned at its joint from the one's angle to the other's, the
// skeleton held together on the way. (Each bone moved on its own between
// the two would cut across: an arm brought down from over the head to the
// side would swing its hand through the grass rather than over it.)
void blendSkeleton(const std::array<Matrix, kBoneCount>& from, std::array<Matrix, kBoneCount>& to, float t) {
  static constexpr std::array<int, kBoneCount> kParent{-1,      kPelvis, kSpine,  kSpine, kUpperArmL, kSpine, kUpperArmR,
                                                       kPelvis, kThighL, kShinL, kPelvis, kThighR,    kShinR};
  std::array<Matrix, kBoneCount> out;
  for (int i = 0; i < kBoneCount; ++i) {
    const size_t k = static_cast<size_t>(i);
    const int p = kParent[k];
    if (p < 0) {
      out[k] = rigidBlend(from[k], to[k], t);
      continue;
    }
    const size_t q = static_cast<size_t>(p);
    Matrix a = mul(MatrixInvert(from[q]), from[k]), b = mul(MatrixInvert(to[q]), to[k]);
    out[k] = mul(out[q], rigidBlend(a, b, t));
  }
  to = out;
}

// Knocked down: the bones by the physics of the fall (render/Ragdoll), in the
// figure's frame. `pre`: the pose he had when the contact came.
void ragdollSkeleton(const Body& b, const FigureStyle& st, AnimState& s, const Angles& pre, Skeleton& sk) {
  const float hs = std::max(0.3f, st.heightScale);
  // where the fall began, as the match has moved him since (fall::distance):
  // the physics is drawn from there, steered along the way the match takes
  // him, so the body is where the match has it (and goes along if the match
  // moves it, pushed by another player)
  const Vector2 v0 = b.fallVel;
  const float speed = std::hypot(v0.x, v0.y);
  const float gone = match::fall::distance(speed, b.actTime);
  const Vector2 way = speed > 1e-4f ? Vector2{v0.x / speed, v0.y / speed} : Vector2{0.0f, 0.0f};
  const Vector2 from{b.pos.x - way.x * gone, b.pos.y - way.y * gone};
  // (another fall than the one going on: brought down again while still on
  // the grass; or, the picture having gone to another moment — a replay —,
  // one he is already well into)
  const bool another = s.rag.active && (std::fabs(v0.x - s.ragVel.x) > 1e-3f || std::fabs(v0.y - s.ragVel.y) > 1e-3f);
  const bool again = another && b.actTime < kFallAgain;
  if (!s.rag.active || another) {
    ragdoll::Start start;
    if (again) {
      // on from where the first has him
      std::array<Matrix, kBoneCount> was;
      ragdoll::bones(s.rag, s.rag.t, was);
      Matrix move = mul(MatrixInvert(figureModel(from, b.floorY, b.facing, hs)), figureModel(s.ragFrom, b.floorY, s.ragFacing, hs));
      for (int i = 0; i < kBoneCount; ++i) start.bones[static_cast<size_t>(i)] = mul(move, was[static_cast<size_t>(i)]);
    } else {
      Skeleton pk;
      forward(pre, st.build, pk);
      for (int i = 0; i < kBoneCount; ++i) {
        start.bones[static_cast<size_t>(i)] = pk.W[static_cast<size_t>(i)];
        start.bones[static_cast<size_t>(i)].m13 += pk.lift;
      }
    }
    start.vel = intoFigure(b.facing, hs, Vector2{v0.x - b.hitPush.x, v0.y - b.hitPush.y});
    start.push = intoFigure(b.facing, hs, b.hitPush);
    start.pushHeight = b.hitHeight;
    start.mass = b.mass;
    start.firm = b.firm;
    start.build = st.build;
    start.heightScale = hs;
    if (speed > 1e-4f) {
      start.wayDir = Vector3Normalize(intoFigure(b.facing, hs, way));
      start.waySpeed = speed;
    }
    // (the get-up's first pose, the hands as it puts them)
    Skeleton down, up;
    forward(lyingToGetUp(false), st.build, down);
    forward(lyingToGetUp(true), st.build, up);
    getUpHands(UpFrom{false}, 0.0f, st.build, down);
    getUpHands(UpFrom{true}, 0.0f, st.build, up);
    ragdoll::getUpFrom(start, b.actDur, down.W, up.W);
    ragdoll::begin(s.rag, start);
    s.ragFacing = b.facing;
    s.ragVel = v0;
  }
  s.ragFrom = from;
  // the people standing around him, in the frame of the fall
  s.rag.obstacleCount = 0;
  for (int k = 0; k < s.nearCount && k < ragdoll::kMaxObstacles; ++k) {
    const AnimState::Near& o = s.near[static_cast<size_t>(k)];
    const Vector3 at = intoFigure(s.ragFacing, hs, Vector2{o.at.x - from.x, o.at.y - from.y});
    const Vector3 vel = intoFigure(s.ragFacing, hs, o.vel);
    s.rag.obstacles[static_cast<size_t>(s.rag.obstacleCount++)] = {{at.x, at.z}, 0.24f / hs, 1.85f / hs, {vel.x, vel.z}};
  }
  ragdoll::advance(s.rag, b.actTime);
  std::array<Matrix, kBoneCount> w;
  ragdoll::bones(s.rag, b.actTime, w);
  const Matrix toWorld = figureModel(from, b.floorY, s.ragFacing, hs);
  const Matrix toFigure = mul(MatrixInvert(figureModel(b.pos, b.floorY, b.facing, hs)), toWorld);
  for (int i = 0; i < kBoneCount; ++i) {
    sk.W[static_cast<size_t>(i)] = mul(toFigure, w[static_cast<size_t>(i)]);
    s.ragWorld[static_cast<size_t>(i)] = mul(toWorld, w[static_cast<size_t>(i)]);
  }
  sk.lift = 0.0f;
}

}  // namespace

// ---------------------------------------------------------------------------
// Styles
// ---------------------------------------------------------------------------
Vector3 restJoint(int bone) { return kJ[std::clamp(bone, 0, kBoneCount - 1)]; }

Kit officialsKit(const Kit& home, const Kit& away, const Kit* homeKeeper, const Kit* awayKeeper) {
  static const Rgb kShirts[] = {{22, 22, 26}, {236, 236, 40}, {230, 60, 70}, {70, 220, 120}, {70, 190, 240}, {240, 120, 200}};
  float best = -1;
  Kit k;
  k.type = KitType::Alternative;
  k.pattern = KitPattern::Plain;
  for (const Rgb& shirt : kShirts) {
    float d = std::min({colorDistance(shirt, home.dominant()), colorDistance(shirt, away.dominant()),
                        colorDistance(shirt, home.primary) + 40, colorDistance(shirt, away.primary) + 40});
    for (const Kit* keeper : {homeKeeper, awayKeeper})
      if (keeper) d = std::min(d, colorDistance(shirt, keeper->dominant()));
    if (d > best) {
      best = d;
      k.primary = shirt;
      k.secondary = shade(shirt, -0.25f);
      k.tertiary = Rgb{20, 20, 24};
      k.shorts = Rgb{22, 22, 26};
      k.socks = Rgb{22, 22, 26};
    }
  }
  return k;
}

FigureStyle makeFigureStyle(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role,
                            const std::string& seedKey) {
  FigureStyle s;
  s.role = role;
  s.seed = hashKey(seedKey);
  s.rightFooted = (s.seed % 100) >= 22;
  Rgb skin = skinTone(look.skin);
  Rgb sleeve = kit.effectiveSleeves();
  bool keeper = role == FigureRole::Keeper;
  s.slots[kSlotShirt] = v4(kit.primary);
  s.slots[kSlotSleeve] = v4(sleeve);
  s.slots[kSlotShorts] = v4(kit.shorts);
  s.slots[kSlotSocks] = v4(kit.socks);
  s.slots[kSlotSkin] = v4(skin);
  s.slots[kSlotFace] = v4(skin);
  s.slots[kSlotHair] = v4(look.hairColor);
  s.slots[kSlotBoots] = v4(look.bootColor);
  s.slots[kSlotGloves] = keeper ? v4(look.gloveColor) : v4(skin);
  s.slots[kSlotBeard] = look.beard == BeardStyle::Stubble ? v4(mix(skin, look.beardColor, 0.55f)) : v4(look.beardColor);
  s.slots[kSlotForearm] = keeper ? v4(sleeve) : v4(skin);
  s.slots[kSlotProp] = v4(Rgb{40, 40, 44});
  s.slots[kSlotPropCloth] = v4(Rgb{250, 220, 30});
  s.slots[kSlotSpare] = v4(Rgb{230, 40, 40});
  s.slots[kSlotLeg] = v4(skin);
  s.pattern = static_cast<float>(kit.pattern);
  s.shirt2 = v3(kit.secondary);
  s.shirt3 = v3(kit.tertiary);
  s.skinParts = keeper ? kSkinLegs : kSkinForearms | kSkinHands | kSkinLegs;
  if (role == FigureRole::Dignitary || role == FigureRole::Staff) {
    // Long sleeves and trousers (the kit's shorts colour from the waist to
    // the shoes): a suit (the kit's primary colour, the tie its secondary,
    // a white shirt at the neck) or the club's training top (a zip and a
    // collar in the tertiary colour). Shoes: the look's boots colour.
    s.slots[kSlotForearm] = v4(sleeve);
    s.slots[kSlotGloves] = v4(skin);
    s.slots[kSlotSocks] = s.slots[kSlotLeg] = v4(kit.shorts);
    s.pattern = role == FigureRole::Dignitary ? 10.0f : 11.0f;
    if (role == FigureRole::Dignitary) s.shirt3 = v3(Rgb{238, 238, 242});
    s.skinParts = kSkinHands;
  }
  if (role != FigureRole::Outfield && role != FigureRole::Keeper) number = 0;
  if (number <= 0) s.number = {-1, 0, 0, 0};
  else if (number < 10) s.number = {-1, static_cast<float>(number), 1, 0};
  else s.number = {static_cast<float>((number / 10) % 10), static_cast<float>(number % 10), 1, 0};
  s.numberColor = v3(kit.effectiveNumberColor());
  s.hairStyle = static_cast<float>(look.hair);
  s.beardStyle = static_cast<float>(look.beard);
  float h = heightCm > 0 ? heightCm / 100.0f : 1.78f + 0.08f * (gfx::hash01(s.seed) - 0.5f);
  s.heightScale = std::clamp(h, 1.55f, 2.08f) / 1.80f;
  s.build = std::clamp(look.build, 0.85f, 1.18f);
  static const Vector3 kHeads[4] = {{1.0f, 1.0f, 1.0f}, {1.06f, 0.96f, 1.02f}, {1.07f, 1.0f, 1.0f}, {0.95f, 1.07f, 0.99f}};
  s.headScale = kHeads[std::clamp(look.faceShape, 0, 3)];
  return s;
}

void releaseFigureStyle(FigureStyle& s) {
  if (s.headTexture.id) UnloadTexture(s.headTexture);
  s.headTexture = Texture2D{};
  // kit textures belong to the renderer's texture cache
}

Image buildHeadImage(const Appearance& a, const std::string& savesRoot) {
  const int W = 256, F = 128;
  Image img = GenImageColor(W, F, BLANK);
  Rgb skin = skinTone(a.skin);
  bool photo = false;
  if (a.faceMode != FaceMode::Generated && !a.face.file.empty()) {
    std::vector<unsigned char> bytes;
    fs::path p = pathFromUtf8(savesRoot) / pathFromUtf8(a.face.file);
    if (readFileBytes(p, bytes) && bytes.size() > 8) {
      bool png = bytes[0] == 0x89 && bytes[1] == 'P';
      Image face = LoadImageFromMemory(png ? ".png" : ".jpg", bytes.data(), static_cast<int>(bytes.size()));
      if (face.data) {
        ImageFormat(&face, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        float sc = std::clamp(a.face.scale, 0.3f, 3.0f);
        int fw = std::max(4, static_cast<int>(F * sc * std::clamp(a.face.aspect, 0.4f, 2.0f)));
        int fh = std::max(4, static_cast<int>(F * sc));
        ImageResize(&face, fw, fh);
        // Soft oval edge so the photo blends into the skin of the head.
        Color* fp = static_cast<Color*>(face.data);
        float opacity = std::clamp(a.face.opacity, 0.0f, 1.0f);
        for (int yy = 0; yy < fh; ++yy)
          for (int xx = 0; xx < fw; ++xx) {
            float dx = (xx + 0.5f) / fw * 2 - 1, dy = (yy + 0.5f) / fh * 2 - 1;
            float d = std::sqrt(dx * dx * 1.05f + dy * dy * 0.95f);
            float edge = std::clamp((1.0f - d) / 0.18f, 0.0f, 1.0f);
            Color& c = fp[yy * fw + xx];
            c.a = static_cast<unsigned char>(c.a * edge * opacity);
          }
        // Compose on a face-sized canvas so nothing spills into the hair half.
        Image canvas = GenImageColor(F, F, BLANK);
        float x = (F - fw) * 0.5f + a.face.offsetX * F;
        float y = (F - fh) * 0.5f + a.face.offsetY * F;
        ImageDraw(&canvas, face, {0, 0, static_cast<float>(fw), static_cast<float>(fh)},
                  {x, y, static_cast<float>(fw), static_cast<float>(fh)}, WHITE);
        ImageDraw(&img, canvas, {0, 0, static_cast<float>(F), static_cast<float>(F)}, {0, 0, static_cast<float>(F), static_cast<float>(F)},
                  WHITE);
        UnloadImage(canvas);
        UnloadImage(face);
        photo = true;
      }
    }
  }
  if (!photo) {
    // Generated features on the left half (128x128): forehead at the top, chin at the bottom.
    Rgb dark = shade(skin, -0.45f);
    Rgb brow = mix(a.hairColor, Rgb{20, 16, 12}, 0.3f);
    float eyeY = 54.0f + (a.eyes == 3 ? 2.0f : 0.0f);
    float eyeDx = 22.0f + (a.eyes == 1 ? 2.0f : 0.0f);
    float eyeW = a.eyes == 2 ? 9.0f : 8.0f, eyeH = a.eyes == 1 ? 3.2f : 4.0f;
    for (int s = -1; s <= 1; s += 2) {
      float cx = 64.0f + s * eyeDx;
      paintEllipse(img, cx, eyeY + 1.0f, eyeW + 2.0f, eyeH + 2.5f, rgba(shade(skin, -0.25f), 90));
      paintEllipse(img, cx, eyeY, eyeW, eyeH, Color{236, 236, 232, 255});
      paintEllipse(img, cx, eyeY, 3.2f, 3.2f, rgba(a.eyeColor));
      paintEllipse(img, cx, eyeY, 1.4f, 1.4f, Color{15, 12, 10, 255});
      paintRect(img, static_cast<int>(cx - eyeW), static_cast<int>(eyeY - eyeH - 1), static_cast<int>(eyeW * 2), 1,
                rgba(shade(skin, -0.55f), 200));
      // brows
      float by = eyeY - 10.0f - (a.brows == 2 ? 2.0f : 0.0f);
      float bw = a.brows == 1 ? 11.0f : 10.0f, bh = a.brows == 3 ? 2.6f : 1.9f;
      float tilt = a.brows == 2 ? 0.12f : 0.04f;
      for (int k = -static_cast<int>(bw); k <= static_cast<int>(bw); ++k) {
        float yy = by - tilt * k * s - (std::abs(k) < bw * 0.5f ? 0.6f : 0.0f);
        paintEllipse(img, cx + k, yy, 1.2f, bh, rgba(brow, 200));
      }
    }
    // nose
    float nl = 12.0f + a.nose * 3.0f;
    paintRect(img, 62, static_cast<int>(eyeY + 4), 2, static_cast<int>(nl), rgba(dark, 50));
    paintEllipse(img, 64, eyeY + 6 + nl, 6.0f + a.nose, 3.0f, rgba(dark, 80));
    paintEllipse(img, 60, eyeY + 7 + nl, 1.4f, 1.1f, rgba(dark, 200));
    paintEllipse(img, 68, eyeY + 7 + nl, 1.4f, 1.1f, rgba(dark, 200));
    // mouth
    float my = eyeY + 30.0f + a.nose;
    float mw = a.mouth == 1 ? 13.0f : a.mouth == 2 ? 9.0f : 11.0f;
    Rgb lip = mix(skin, Rgb{150, 60, 60}, 0.45f);
    paintEllipse(img, 64, my, mw, a.mouth == 3 ? 3.2f : 2.4f, rgba(lip));
    paintRect(img, static_cast<int>(64 - mw + 2), static_cast<int>(my), static_cast<int>((mw - 2) * 2), 1, rgba(shade(lip, -0.4f)));
    // jaw shading
    paintEllipse(img, 64, 122, 40, 10, rgba(dark, 30));
    if (a.beard == BeardStyle::Stubble) {
      for (int k = 0; k < 900; ++k) {
        uint32_t h = gfx::hash32(static_cast<uint32_t>(k) * 2654435761u + 77u);
        int x = 26 + static_cast<int>(h % 76);
        int y = static_cast<int>(my) - 8 + static_cast<int>((h >> 8) % 44);
        float dx = (x - 64) / 40.0f, dy = (y - 120) / 50.0f;
        if (dx * dx + dy * dy > 1.0f || (std::abs(x - 64) < mw + 1 && std::abs(y - my) < 3)) continue;
        blendPixel(img, x, y, rgba(a.beardColor, 70));
      }
    }
  }
  // Painted hair layers on the right half (u around the head, 0.5 = forehead; v top -> nape).
  for (const auto& l : a.hairLayers) {
    if (!l.visible || l.mask.size() != static_cast<size_t>(kHairMaskW) * kHairMaskH) continue;
    for (int y = 0; y < F; ++y)
      for (int x = 0; x < F; ++x) {
        int mx = x * kHairMaskW / F, myy = y * kHairMaskH / F;
        uint8_t m = l.mask[static_cast<size_t>(myy) * kHairMaskW + static_cast<size_t>(mx)];
        if (m) blendPixel(img, F + x, y, rgba(l.color, static_cast<unsigned char>(m * std::clamp(l.opacity, 0.0f, 1.0f))));
      }
  }
  return img;
}

// ---------------------------------------------------------------------------
// Mesh levels
// ---------------------------------------------------------------------------
void buildPlayerMeshes(PlayerMeshBuilders& out, int limbSegments, bool light) {
  gfx::MeshBuilder all;
  buildMesh(all, limbSegments, light);
  // vertex color: r = group (0 body, 1 hair, 2 beard, 3 prop), g = style
  out.base.clear();
  out.base.appendTriangles(all, [](Color c) { return c.r == 0; });
  auto split = [&all](auto& parts, int group) {
    for (size_t i = 0; i < parts.size(); ++i) {
      parts[i].clear();
      if (i == 0) continue;  // no hair / no beard / no prop
      parts[i].appendTriangles(all, [group, i](Color c) { return c.r == group && c.g == i; });
    }
  };
  split(out.hair, 1);
  split(out.beard, 2);
  split(out.prop, 3);
}

VertexSkin vertexSkin(const gfx::MeshBuilder& b, size_t v) {
  VertexSkin s;
  Color c = b.vertexColor(v);
  s.bone = static_cast<int>(std::lround(b.vertexUv2(v).x));
  s.bone2 = c.b;
  s.w2 = static_cast<float>(255 - c.a) / 255.0f;
  return s;
}

Vector3 skinPoint(const Pose& pose, Vector3 p, const VertexSkin& s) {
  Vector3 a = Vector3Transform(p, pose.skin[static_cast<size_t>(std::clamp(s.bone, 0, kBoneSlots - 1))]);
  if (s.w2 <= 0.0f) return a;
  return lerp3(a, Vector3Transform(p, pose.skin[static_cast<size_t>(std::clamp(s.bone2, 0, kBoneSlots - 1))]), s.w2);
}

float projectedHeightPx(const Camera3D& cam, float heightM, float distance, int viewportHeight) {
  if (viewportHeight <= 0) return 0.0f;
  if (cam.projection == CAMERA_ORTHOGRAPHIC) return cam.fovy > 0.0f ? heightM / cam.fovy * viewportHeight : 0.0f;
  float halfTan = std::tan(cam.fovy * DEG2RAD * 0.5f);
  if (halfTan <= 0.0f) return 0.0f;
  return heightM / (2.0f * std::max(distance, 0.05f) * halfTan) * static_cast<float>(viewportHeight);
}

int nextFigureLod(int current, float heightPx, float lightBelowPx) {
  constexpr float kMargin = 0.08f;
  if (current == kLodLight) return heightPx > lightBelowPx * (1.0f + kMargin) ? kLodFull : kLodLight;
  return heightPx < lightBelowPx * (1.0f - kMargin) ? kLodLight : kLodFull;
}

namespace {
int variantIndex(float style, int count) { return std::clamp(static_cast<int>(std::lround(style)), 0, count - 1); }
// Looking at a point of the world (AnimState::gazeAt) instead of where the
// pose has the head: the shoulders take a little of a wide turn, the head the
// rest, as far as the neck goes, easing from one thing to the next.
void lookAtPoint(const Body& b, float hs, float dt, bool first, AnimState& s, Angles& a) {
  const float want = std::clamp(s.gazeWeight, 0.0f, 1.0f), k = first ? 1.0f : approach(6.0f, dt);
  if (want > 0.0f) {
    // from the eyes, as the trunk has them
    const Matrix chest = mul(mul(pelvisMatrix(a), T(boneOffset(kSpine, kPelvis, 1.0f))), R(a.spine.x, a.spine.y, a.spine.z));
    const Vector3 eyes = Vector3Transform(Vector3{0.0f, kHeadC.y - kJ[kSpine].y, 0.09f}, chest);
    const Vector3 to = Vector3Subtract(toFigure(b, hs, {s.gazeAt.x, s.gazeAt.y - b.floorY, s.gazeAt.z}), eyes);
    const float turn = std::clamp(std::atan2(to.x, to.z), -1.3f, 1.3f);
    const float up = std::clamp(std::atan2(to.y, std::max(0.08f, std::hypot(to.x, to.z))), -0.75f, 0.85f);
    const float go = s.gazeOn > 0.0f ? k : 1.0f;  // (looking up at something: the turn starts there)
    s.gazeTurn += (turn - s.gazeTurn) * go;
    s.gazeUp += (up - s.gazeUp) * go;
  }
  s.gazeOn += (want - s.gazeOn) * k;
  if (s.gazeOn < 0.005f) {
    s.gazeOn = 0.0f;
    return;
  }
  a.spine.y += std::clamp(0.28f * s.gazeTurn, -0.32f, 0.32f) * s.gazeOn;
  const float chestTurn = a.body.y + a.pelvis.y + a.spine.y, chestLean = a.body.x + a.pelvis.x + a.spine.x;
  a.head.y += (std::clamp(s.gazeTurn - chestTurn, -1.1f, 1.1f) - a.head.y) * s.gazeOn;
  a.head.x += (std::clamp(-s.gazeUp - chestLean, -0.62f, 0.55f) - a.head.x) * s.gazeOn;
}

}  // namespace

// ---------------------------------------------------------------------------
// PlayerModel
// ---------------------------------------------------------------------------
bool PlayerModel::init(int limbSegments, const std::string& fontFile) {
  shutdown();
  for (int lod = 0; lod < kFigureLods; ++lod) {
    PlayerMeshBuilders parts;
    buildPlayerMeshes(parts, limbSegments, lod == kLodLight);
    MeshSet& set = lods_[static_cast<size_t>(lod)];
    set.base = parts.base.build(false);
    for (size_t i = 0; i < set.hair.size(); ++i) set.hair[i] = parts.hair[i].build(false);
    for (size_t i = 0; i < set.beard.size(); ++i) set.beard[i] = parts.beard[i].build(false);
    for (size_t i = 0; i < set.prop.size(); ++i) set.prop[i] = parts.prop[i].build(false);
  }
  // (the points that keep a figure out of the grass: made now, not at the
  // first fall of a match)
  bodyHull();
  material_ = LoadMaterialDefault();
  Image w = GenImageColor(4, 4, WHITE);
  white_ = LoadTextureFromImage(w);
  UnloadImage(w);
  // Digit atlas for the shirt numbers (white glyphs, 10 cells of 64x96).
  Image atlas = GenImageColor(640, 96, BLANK);
  std::vector<unsigned char> bytes;
  if (readFileBytes(pathFromUtf8(fontFile), bytes) && !bytes.empty()) {
    int cps[10];
    for (int i = 0; i < 10; ++i) cps[i] = '0' + i;
    Font f = LoadFontFromMemory(".ttf", bytes.data(), static_cast<int>(bytes.size()), 104, cps, 10);
    if (f.glyphCount > 0 && f.texture.id) {
      for (int i = 0; i < 10; ++i) {
        char s[2] = {static_cast<char>('0' + i), 0};
        Vector2 sz = MeasureTextEx(f, s, 104, 0);
        ImageDrawTextEx(&atlas, f, s, {i * 64.0f + (64 - sz.x) * 0.5f, (96 - sz.y) * 0.5f + 4}, 104, 0, WHITE);
      }
    }
    UnloadFont(f);
  }
  digits_ = gfx::textureFromImage(atlas, true, false, false);
  UnloadImage(atlas);
  return ready();
}

void PlayerModel::shutdown() {
  for (MeshSet& set : lods_) {
    gfx::unloadMesh(set.base);
    for (Mesh& m : set.hair) gfx::unloadMesh(m);
    for (Mesh& m : set.beard) gfx::unloadMesh(m);
    for (Mesh& m : set.prop) gfx::unloadMesh(m);
  }
  // The material only borrows shaders and textures: free the map array only.
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
  if (digits_.id) UnloadTexture(digits_);
  if (white_.id) UnloadTexture(white_);
  digits_ = white_ = Texture2D{};
}

void PlayerModel::computePose(const Body& b, const FigureStyle& st, float time, float dt, AnimState& s, Pose& out) {
  // A kick or a header whose ball is still too far off for the wind-up to
  // have begun: the player runs on until it does.
  Act shown = b.act;
  if ((b.act == Act::Kick || b.act == Act::Header) && swingPhase(b) <= 0.0f) shown = Act::None;
  // (whatever he is doing: he goes on from it into his run)
  feelAccel(b, dt, s);
  feelContact(b, dt, s);
  bool first = !s.init;
  if (first) {
    s.init = true;
    s.idlePhase = gfx::hash01(st.seed) * 10.0f;
    s.lastAct = shown;
  }
  // one gesture after another (both Celebrate or React): a change of pose too
  bool gestureNow = shown == Act::Celebrate || shown == Act::React;
  bool newGesture = gestureNow && shown == s.lastAct && b.actParam != s.lastGesture;
  if (gestureNow) s.lastGesture = b.actParam;
  if (shown != s.lastAct || newGesture) {
    if (shown == Act::Kick) {
      Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
      float lat = b.actDir.x * left.x + b.actDir.y * left.y;
      float leg = st.rightFooted ? 1.0f : -1.0f;
      // (a free kick or a penalty: always his stronger foot)
      bool setPiece = b.actShaped || b.actKick == match::KickType::Penalty;
      if (lat > 0.5f && !setPiece) leg = -1.0f;  // ball going left: left foot
      if (lat < -0.5f && !setPiece) leg = 1.0f;
      s.kickLeg = leg;
    }
    if (shown == Act::Kick || shown == Act::Tackle) startPlant(b, st, s);
    if (shown == Act::GetUp) {
      // from the side the dive went to (a forward smother gets up from the front)
      s.upSide = s.lastAct == Act::GkDive ? diveSide(b) : 0.0f;
    }
    s.upSlide = shown == Act::GetUp && s.lastAct == Act::Slide;
    if (shown == Act::GkDive) {
      // where the feet are as the dive begins (they push off from there)
      Angles last;
      std::memcpy(static_cast<void*>(&last), s.last.data(), sizeof(Angles));
      for (size_t i = 0; i < 2; ++i) {
        float pitch = 0.0f;
        s.diveFeet[i] = fromFigure(b, st.heightScale, ankleOf(last, i == 0, pitch));
      }
      s.diveFeetSet = true;
    }
    if (shown == Act::Slide) s.slideRun = match::slide::restDistance(std::hypot(b.vel.x, b.vel.y), b.actTime);
    if (shown == Act::Fall) s.rag.active = false;  // (a new fall: its own physics)
    s.upFromRag = false;
    if (shown == Act::GetUp && s.lastAct == Act::Fall && s.ragShown) {
      // up from where the fall left him: on his back or his front, the body
      // lying where it is, turned the way it is (the get-up starts there)
      s.upFromRag = true;
      s.upOnBack = ragdoll::onBack(s.rag);
      const float hs = std::max(0.3f, st.heightScale);
      Matrix inv = MatrixInvert(figureModel(b.pos, b.floorY, b.facing, hs));
      Matrix pelvis = mul(inv, s.ragWorld[kPelvis]), spine = mul(inv, s.ragWorld[kSpine]);
      Vector3 up = dirOut(spine, {0.0f, 1.0f, 0.0f});  // towards the head
      float along = std::hypot(up.x, up.z);
      s.upYaw = along < 0.3f ? 0.0f : s.upOnBack ? std::atan2(-up.x, -up.z) : std::atan2(up.x, up.z);
      Vector3 lying = Vector3Add(kJ[kPelvis], lyingToGetUp(s.upOnBack).offset);
      Vector3 at = origin(pelvis);
      s.upShift = {at.x - lying.x, 0.0f, at.z - lying.z};
    }
    s.from = s.last;
    s.fadeGround = s.lastGround;
    // (up from the physics of a fall: the bones go from where it left them
    // (kRagBlend), not from the angles of the pose the fall had before)
    s.fade = s.upFromRag ? 0.0f : 1.0f;
    // (kicks, tackles and headers start from the feet of the gait; a kick or
    // tackle that handed the feet back leaves them to the gait, and so does
    // a header, whose feet are the gait's all through it)
    bool fromGait = shown == Act::Kick || shown == Act::Tackle || shown == Act::Header;
    bool toGait = ((s.lastAct == Act::Kick || s.lastAct == Act::Tackle) && s.handedOver) || s.lastAct == Act::Header;
    s.fadeFeet = !(fromGait || toGait);
    s.lastAct = shown;
  }
  // (aimed again as the body slows or turns, until the foot is about to
  // come down: from then on where it lands stays put)
  if (shown == Act::Kick && !s.handedOver && !woundUp(b) && swingPhase(b) < 0.75f * s.plantPhase) aimPlant(b, st, s);
  if ((shown == Act::Kick || shown == Act::Tackle) && !s.handedOver && woundUp(b)) handOver(b, st, s, swingPhase(b));
  const float hs0 = st.heightScale;
  if (shown == Act::Slide || (shown == Act::GetUp && s.upSlide)) {
    // where the body comes to rest; getting up, the feet stand there (the
    // gait goes on from them)
    float sp = std::hypot(b.vel.x, b.vel.y);
    float tg = shown == Act::Slide ? b.actTime : match::slide::kDuration + b.actTime;
    float d = sp > 1e-3f ? match::slide::restDistance(sp, tg) / sp : 0.0f;
    s.slideRest = {b.pos.x + b.vel.x * d, b.pos.y + b.vel.y * d};
    if (shown == Act::GetUp) gait::stand(s.gait, b, hs0, gait::stance(s.slideRest, b.facing, hs0));
  }
  Angles loco;
  locomotion(b, st, time, dt, s, loco);
  Angles act = loco;
  float w = shown == b.act ? std::clamp(actionPose(b, st, s, act), 0.0f, 1.0f) : 0.0f;
  Angles a = blend(loco, act, w);
  // Lying, sliding, diving, getting up: the legs of the pose go by their
  // angles, and between it and another pose they reach ankles on the way
  // from the one to the other (see reachLegs).
  bool groundGesture = (shown == Act::Celebrate || shown == Act::React) && match::groundGesture(match::gestureOf(b.actParam));
  bool ground = (shown == Act::Slide || shown == Act::Fall || shown == Act::GetUp || shown == Act::GkDive || groundGesture) &&
                act.ik < 1.0f;
  LegEnds ends{};
  if (ground) ends = lerpEnds(legEnds(loco), legEnds(act), w);
  bool faded = false, reach = ground;
  if (s.fade > 0.0f && !first) {
    Angles from;
    std::memcpy(static_cast<void*>(&from), s.from.data(), sizeof(Angles));
    float f = smooth01(s.fade);
    if (ground || s.fadeGround) {
      if (!ground) {
        // from the ground to a pose standing on its feet: from the legs it has
        Angles now = a;
        if (now.ik > 0.0f) mixSolvedLegs(b, hs0, now);
        ends = legEnds(now);
      }
      ends = lerpEnds(ends, legEnds(from), f);
      reach = true;
    } else if (!s.fadeFeet && a.ik > 0.0f) {
      // the feet go on from where they are: only the body and arms fade
      from.footL = a.footL, from.footR = a.footR;
      from.ik = a.ik;
    }
    a = blend(a, from, f);
    s.fade = std::max(0.0f, s.fade - dt / 0.16f);
    faded = true;
  }
  s.lastGround = ground;
  // Between two poses the legs go to the blended feet from the blended
  // pelvis (blending the angles of two legs with their feet in the same
  // place would move the foot) — the last frame of a fade too.
  bool between = (w > 0.0f && w < 1.0f) || faded;
  if (between && reach) reachLegs(a, ends);
  else if (between && a.ik > 0.0f) mixSolvedLegs(b, hs0, a);
  // The ball in the hands: a low ball bends the body until the hands reach it.
  HandsPlan plan = handsPlan(b, st, s);
  float bw = st.build, hs = st.heightScale;
  if (plan.active && !plan.fromDive && !plan.fromChest && !plan.dive) {
    float c = crouchFor(a, plan, bw, hs);
    if (c > 0.0f) crouch(a, c * plan.reach);
  }
  // Watching the ball while running another way: the head turns to it and
  // the shoulders take a part of a larger turn (Body::lookTurn, + towards a
  // larger facing angle, which is to the right; a turn about the figure's
  // vertical goes to its left). An action that drives the body has its own.
  if (b.lookTurn != 0.0f && w < 1.0f) {
    float lt = std::clamp(b.lookTurn, -match::kMaxLookTurn, match::kMaxLookTurn) * (1.0f - w);
    float chest = std::clamp(0.35f * lt, -0.5f, 0.5f);
    float head = std::clamp(lt - chest, -1.3f, 1.3f);
    a.spine.y -= chest;
    a.head.y -= head;
  }
  std::memcpy(s.last.data(), &a, sizeof(Angles));
  // (after the pose is kept: the next one fades from the pose, not the look)
  if (s.gazeWeight > 0.0f || s.gazeOn > 0.0f) lookAtPoint(b, hs, dt, first, s, a);

  Skeleton sk;
  // Knocked down by a contact: the bones go by the physics of the fall
  // (render/Ragdoll), from the pose he had when it came. Getting up, the pose
  // takes over from where the fall left the body.
  const bool knocked = shown == Act::Fall && match::fall::knockedDown(b) && !b.holdingBall;
  if (knocked) {
    Angles pre = loco;
    if (!first) std::memcpy(static_cast<void*>(&pre), s.from.data(), sizeof(Angles));
    ragdollSkeleton(b, st, s, pre, sk);
  } else {
    forward(a, bw, sk);
    if (shown != Act::Fall) s.rag.active = false;
    if (shown == Act::GetUp && s.upFromRag && w > 0.0f) getUpHands(upFrom(s), std::clamp(b.actTime / std::max(0.05f, b.actDur), 0.0f, 1.0f), bw, sk);
  }
  const bool fromRag = shown == Act::GetUp && s.upFromRag && b.actTime < kRagBlend;
  if (fromRag) {
    const float g = smooth01(b.actTime / kRagBlend);
    const Matrix inv = MatrixInvert(figureModel(b.pos, b.floorY, b.facing, std::max(0.3f, hs)));
    std::array<Matrix, kBoneCount> rag;
    for (int i = 0; i < kBoneCount; ++i) {
      rag[static_cast<size_t>(i)] = mul(inv, s.ragWorld[static_cast<size_t>(i)]);
      sk.W[static_cast<size_t>(i)].m13 += sk.lift;
    }
    blendSkeleton(rag, sk.W, g);
    armsOverGrass(sk, bw);
    legsOverGrass(sk, bw);
    sk.lift = 0.0f;
  }
  s.ragShown = knocked;
  if (knocked) s.ikWeight = {0.0f, 0.0f};
  std::array<Matrix, kBoneCount>& W = sk.W;
  Vector3 lift{0.0f, sk.lift, 0.0f};
  auto handAt = [&](int fore) { return Vector3Add(Vector3Transform(handOffset(fore == kForearmL), W[fore]), lift); };
  // just beyond the middle of the hands of the pose, the way the arms reach
  auto handsTip = [&] {
    Vector3 mid = Vector3Scale(Vector3Add(handAt(kForearmL), handAt(kForearmR)), 0.5f);
    Vector3 reachDir = Vector3Normalize(Vector3Subtract(mid, Vector3Add(origin(W[kSpine]), lift)));
    return Vector3Add(mid, Vector3Scale(reachDir, 0.04f));
  };
  if (!b.holdingBall) s.diveBallSet = false;
  if (plan.active && plan.fromDive) {
    // caught in a dive: between the stretched hands (reached from where it
    // was caught), where the match has them while they reach out for it
    Vector3 tip = lerp3(handsTip(), toFigure(b, hs0, match::dive::hands(b)),
                        diveHandsWeight(b.actTime, std::clamp(b.actParam, 0.0f, 1.0f)));
    plan.point = lerp3(figurePoint(b.holdFrom), tip, smooth01(b.holdTime / 0.15f));
    s.diveBall = plan.point;
    s.diveBallSet = true;
  } else if (plan.active && plan.fromChest) {
    Vector3 p = Vector3Add(Vector3Transform(Vector3{0.0f, 0.13f, 0.29f}, W[kSpine]), lift);
    if (plan.down > 0.0f) p = lerp3(p, handsTip(), plan.down);
    if (plan.fromDiveBall) p = lerp3(s.diveBall, p, smooth01(plan.t / 0.15f));
    p.y = std::max(p.y, (match::kBallRadius + 0.01f) / hs);  // never into the ground
    plan.point = p;
  }
  // Arms on the ball: each arm solved towards its hand target and blended
  // in or out (a few frames) when the hands take or leave the ball. Without
  // the ball, the hands of a gesture (on the hips, the head...) as well.
  if (!knocked) {
    Vector3 tl{}, tr{};
    if (plan.active) handTargets(plan, sk, hs, tl, tr);
    GestureHands gh;
    if (!plan.active && w > 0.0f) gh = gestureHands(b, sk, bw, hs);
    for (int i = 0; i < 2; ++i) {
      bool left = i == 0;
      bool gesture = !plan.active && gh.on[static_cast<size_t>(i)];
      bool on = (plan.active && !(left && plan.oneHand)) || gesture;
      float want = !on ? 0.0f : gesture ? w : plan.reach;
      float& wk = s.ikWeight[static_cast<size_t>(i)];
      wk = first ? want : (want > wk ? std::min(want, wk + dt / 0.09f) : std::max(want, wk - dt / 0.12f));
      if (wk <= 0.0f) continue;
      int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
      if (on) {
        Vector3 target = gesture ? gh.target[static_cast<size_t>(i)] : Vector3Subtract(left ? tl : tr, lift);
        Vector3 toTarget = dirIn(W[kSpine], Vector3Subtract(target, origin(W[upper])));
        Matrix rot;
        float bend;
        bool dive = plan.dive || plan.fromDive;
        Vector3 pole = gesture ? gh.pole[static_cast<size_t>(i)] : dive ? divePole(diveSide(b), left) : armPole(left, toTarget, plan.oneHand);
        solveArm(sk, left, bw, target, pole, rot, bend);
        s.ikRot[static_cast<size_t>(i)] = QuaternionFromMatrix(rot);
        s.ikElbow[static_cast<size_t>(i)] = bend;
      }
      Quaternion q = QuaternionSlerp(QuaternionFromMatrix(upperArmRot(a, left)), s.ikRot[static_cast<size_t>(i)], wk);
      float el = (left ? a.elL : a.elR) + (s.ikElbow[static_cast<size_t>(i)] - (left ? a.elL : a.elR)) * wk;
      W[upper] = mul(mul(W[kSpine], T(boneOffset(upper, kSpine, bw))), QuaternionToMatrix(q));
      W[fore] = mul(mul(W[upper], T(elbowOffset(left))), MatrixRotateX(-el));
    }
  }

  Matrix torsoScale = MatrixScale(bw, 1.0f, 0.5f + 0.5f * bw);
  Matrix limbScale = MatrixScale(0.6f + 0.4f * bw, 1.0f, 0.6f + 0.4f * bw);
  Matrix headScale = mul(T({0, 0.17f, 0}), mul(MatrixScale(st.headScale.x, st.headScale.y, st.headScale.z), T({0, -0.17f, 0})));
  for (int i = 0; i < kBoneCount; ++i) {
    Matrix local = MatrixIdentity();
    if (i == kSpine || i == kPelvis) local = torsoScale;
    else if (i == kUpperArmL || i == kUpperArmR || i == kThighL || i == kThighR) local = limbScale;
    else if (i == kHead) local = headScale;
    out.skin[static_cast<size_t>(i)] = mul(mul(W[i], local), T(Vector3Negate(kJ[i])));
    out.skin[static_cast<size_t>(i)].m13 += sk.lift;
  }
  // Nothing of the body goes into the ground: a figure that is not standing
  // on its feet (diving, sliding, falling, lying, getting up, and on the way
  // into those) is lifted onto it where a part of it would go in.
  out.groundLift = 0.0f;
  if (a.clamp < 1.0f || knocked || fromRag) {
    const BodyHull& hull = bodyHull();
    float low = 0.0f;
    for (size_t k = 0; k < hull.pts.size(); ++k) low = std::min(low, skinPoint(out, hull.pts[k], hull.skin[k]).y);
    float up = std::max(0.0f, -low - kSoleSink);
    if (up > 0.0f) {
      for (int i = 0; i < kBoneCount; ++i) out.skin[static_cast<size_t>(i)].m13 += up;
      plan.point.y += up;
    }
    out.groundLift = up;
  }
  for (int i = kBoneCount; i < kBoneSlots; ++i) out.skin[static_cast<size_t>(i)] = MatrixIdentity();
  float yaw = PI * 0.5f - b.facing;
  out.model = mul(mul(MatrixTranslate(b.pos.x, b.floorY, b.pos.y), MatrixRotateY(yaw)), MatrixScale(hs, hs, hs));
  auto world = [&](Vector3 bindPoint, int bone) {
    return Vector3Transform(Vector3Transform(bindPoint, out.skin[static_cast<size_t>(bone)]), out.model);
  };
  out.handR = world(Vector3Add(kWristR, {0, -0.06f, 0}), kForearmR);
  out.handL = world(Vector3Add(kWristL, {0, -0.06f, 0}), kForearmL);
  out.holdsBall = plan.ball;
  if (plan.ball) out.ball = Vector3Transform(plan.point, out.model);
  out.head = world({0.0f, 1.66f, 0.0f}, kHead);
  out.chest = world({0.0f, 1.27f, 0.125f * st.build}, kSpine);
  out.chestFwd = Vector3Normalize(Vector3Subtract(world({0.0f, 1.27f, 1.0f}, kSpine), world({0.0f, 1.27f, 0.0f}, kSpine)));
  out.propStyle = 0;
  if (st.role == FigureRole::Assistant) out.propStyle = 1;
  if (b.act == Act::Card && st.role == FigureRole::Referee) {
    out.propStyle = 2;
    out.propColor = b.actParam >= 1.5f ? Vector3{0.88f, 0.12f, 0.12f} : Vector3{0.98f, 0.86f, 0.1f};
    out.card = world(kCardCentre, kForearmR);
    const Vector3 face = Vector3Subtract(world(Vector3Add(kCardCentre, {0.0f, 0.0f, 1.0f}), kForearmR), out.card);
    out.cardFace = Vector3Normalize(face);
  }
}

void PlayerModel::uploadPose(const ShaderLib& lib, const FigureStyle& st, const Pose& pose) {
  const Shader& sh = lib.player;
  Vector4 rows[kBoneSlots * 3];
  for (int i = 0; i < kBoneSlots; ++i) writeRows(&rows[i * 3], pose.skin[static_cast<size_t>(i)]);
  if (lib.playerU.bones >= 0) SetShaderValueV(sh, lib.playerU.bones, rows, SHADER_UNIFORM_VEC4, kBoneSlots * 3);
  gfx::setFloat(sh, lib.playerU.hairStyle, st.hairStyle);
  gfx::setFloat(sh, lib.playerU.beardStyle, st.beardStyle);
  gfx::setFloat(sh, lib.playerU.prop, pose.propStyle);
}

void PlayerModel::draw(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, Vector4 tint, int lod) {
  if (!ready()) return;
  const Shader& sh = lib.player;
  uploadPose(lib, st, pose);
  std::array<Vector4, kSlotCount> slots = st.slots;
  if (pose.propStyle == 2) slots[kSlotPropCloth] = {pose.propColor.x, pose.propColor.y, pose.propColor.z, 1};
  if (lib.playerU.slotColors >= 0) SetShaderValueV(sh, lib.playerU.slotColors, slots.data(), SHADER_UNIFORM_VEC4, kSlotCount);
  gfx::setFloat(sh, lib.playerU.pattern, st.pattern);
  gfx::setVec3(sh, lib.playerU.shirt2, st.shirt2);
  gfx::setVec3(sh, lib.playerU.shirt3, st.shirt3);
  gfx::setVec4(sh, lib.playerU.number, st.number);
  gfx::setVec3(sh, lib.playerU.numberColor, st.numberColor);
  gfx::setFloat(sh, lib.playerU.kitTex, st.kitTexture.id ? 1.0f : 0.0f);
  gfx::setFloat(sh, lib.playerU.headTex, st.headTexture.id ? 1.0f : 0.0f);
  // (hands and forearms are skin, but a keeper's are gloves and sleeves)
  gfx::setFloat(sh, lib.playerU.limbSkin, static_cast<float>(st.skinParts));
  gfx::setFloat(sh, lib.playerU.shadowPass, 0.0f);
  gfx::setVec4(sh, lib.playerU.tint, tint);
  material_.shader = sh;
  material_.maps[MATERIAL_MAP_DIFFUSE].texture = st.kitTexture.id ? st.kitTexture : white_;
  material_.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  material_.maps[MATERIAL_MAP_SPECULAR].texture = digits_;
  material_.maps[MATERIAL_MAP_NORMAL].texture = st.headTexture.id ? st.headTexture : white_;
  drawParts(lods_[static_cast<size_t>(std::clamp(lod, 0, kFigureLods - 1))], st, pose, pose.model);
}

void PlayerModel::drawParts(const MeshSet& set, const FigureStyle& st, const Pose& pose, const Matrix& xf) {
  auto put = [&](const Mesh& m) {
    if (m.vertexCount > 0) DrawMesh(m, material_, xf);
  };
  put(set.base);
  put(set.hair[static_cast<size_t>(variantIndex(st.hairStyle, kHairStyleCount))]);
  put(set.beard[static_cast<size_t>(variantIndex(st.beardStyle, kBeardStyleCount))]);
  put(set.prop[static_cast<size_t>(variantIndex(pose.propStyle, kPropStyles))]);
}

size_t PlayerModel::triangles(const FigureStyle& st, const Pose& pose, int lod) const {
  const MeshSet& set = lods_[static_cast<size_t>(std::clamp(lod, 0, kFigureLods - 1))];
  auto n = [](const Mesh& m) { return static_cast<size_t>(m.triangleCount); };
  return n(set.base) + n(set.hair[static_cast<size_t>(variantIndex(st.hairStyle, kHairStyleCount))]) +
         n(set.beard[static_cast<size_t>(variantIndex(st.beardStyle, kBeardStyleCount))]) +
         n(set.prop[static_cast<size_t>(variantIndex(pose.propStyle, kPropStyles))]);
}

void PlayerModel::drawShadow(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, const Matrix& shadowMatrix) {
  if (!ready()) return;
  const Shader& sh = lib.player;
  uploadPose(lib, st, pose);
  gfx::setFloat(sh, lib.playerU.shadowPass, 1.0f);
  material_.shader = sh;
  material_.maps[MATERIAL_MAP_DIFFUSE].texture = white_;
  material_.maps[MATERIAL_MAP_SPECULAR].texture = white_;
  material_.maps[MATERIAL_MAP_NORMAL].texture = white_;
  drawParts(lods_[kLodLight], st, pose, MatrixMultiply(pose.model, shadowMatrix));
  gfx::setFloat(sh, lib.playerU.shadowPass, 0.0f);
}

}  // namespace rsf::render
