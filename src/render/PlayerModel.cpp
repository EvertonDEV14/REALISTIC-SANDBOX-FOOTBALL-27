#include "render/PlayerModel.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "core/Paths.hpp"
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
const Vector3 kHeadC{0.0f, 1.66f, 0.012f};
const Vector3 kHeadR{0.093f, 0.118f, 0.104f};

Color tag(int group = 0, int style = 0) { return Color{static_cast<unsigned char>(group), static_cast<unsigned char>(style), 0, 255}; }
Vector2 bs(int bone, int slot) { return {static_cast<float>(bone), static_cast<float>(slot)}; }
uint16_t u16(size_t v) { return static_cast<uint16_t>(v); }

// Point of an ellipsoid (lon 0 = +Z front, growing towards +X; lat -pi/2..pi/2).
Vector3 ellipsoidPoint(Vector3 c, Vector3 r, float lat, float lon, Vector3* normal) {
  Vector3 u{std::sin(lon) * std::cos(lat), std::sin(lat), std::cos(lon) * std::cos(lat)};
  if (normal) *normal = Vector3Normalize({u.x / r.x, u.y / r.y, u.z / r.z});
  return {c.x + u.x * r.x, c.y + u.y * r.y, c.z + u.z * r.z};
}

// Ellipsoid patch. uv.x = (lon + pi) / 2pi (0.5 = front), uv.y = (lat + pi/2) / pi.
// `latLow(lon)` may raise the lower border per longitude (hairlines).
template <typename LatLow>
void patchFn(gfx::MeshBuilder& b, Vector3 c, Vector3 r, LatLow latLow, float lat1, float lon0, float lon1, int rings, int segs,
             Color col, Vector2 uv2) {
  size_t base = b.vertexCount();
  for (int j = 0; j <= rings; ++j)
    for (int i = 0; i <= segs; ++i) {
      float lon = lon0 + (lon1 - lon0) * i / segs;
      float l0 = latLow(lon);
      float lat = l0 + (lat1 - l0) * j / rings;
      Vector3 n;
      Vector3 p = ellipsoidPoint(c, r, lat, lon, &n);
      b.vertex(p, n, {(lon + PI) / (2 * PI), (lat + PI / 2) / PI}, col, uv2);
    }
  int stride = segs + 1;
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < segs; ++i) {
      size_t a = base + static_cast<size_t>(j * stride + i);
      b.quadIdx(u16(a), u16(a + 1), u16(a + stride + 1), u16(a + stride));
    }
}

void patch(gfx::MeshBuilder& b, Vector3 c, Vector3 r, float lat0, float lat1, float lon0, float lon1, int rings, int segs, Color col,
           Vector2 uv2) {
  patchFn(b, c, r, [lat0](float) { return lat0; }, lat1, lon0, lon1, rings, segs, col, uv2);
}

void sphere(gfx::MeshBuilder& b, Vector3 c, Vector3 r, int rings, int segs, Color col, Vector2 uv2) {
  patch(b, c, r, -PI / 2, PI / 2, -PI, PI, rings, segs, col, uv2);
}

// Vertical tube with elliptical rings (torso, shorts). Rings: {y, rx, rz}.
// uv.x = 0 at the front (+Z) and 0.5 at the back, uv.y from v0 (bottom) to v1.
void tube(gfx::MeshBuilder& b, const std::vector<Vector3>& rings, int segs, Color col, Vector2 uv2, float v0, float v1) {
  size_t base = b.vertexCount();
  float y0 = rings.front().x, y1 = rings.back().x;
  for (size_t j = 0; j < rings.size(); ++j) {
    const Vector3& rg = rings[j];
    const Vector3& lo = rings[j > 0 ? j - 1 : j];
    const Vector3& hi = rings[j + 1 < rings.size() ? j + 1 : j];
    float dy = std::max(0.001f, hi.x - lo.x);
    float slope = -(hi.y - lo.y) / dy;  // radius shrinking upwards -> normal tilts up
    for (int i = 0; i <= segs; ++i) {
      float s = static_cast<float>(i) / segs;
      float lon = s * 2.0f * PI;
      Vector3 p{std::sin(lon) * rg.y, rg.x, std::cos(lon) * rg.z};
      Vector3 n = Vector3Normalize({std::sin(lon) / rg.y, slope / rg.y, std::cos(lon) / rg.z});
      float v = v0 + (v1 - v0) * (rg.x - y0) / (y1 - y0);
      b.vertex(p, n, {s, v}, col, uv2);
    }
  }
  int stride = segs + 1;
  for (size_t j = 0; j + 1 < rings.size(); ++j)
    for (int i = 0; i < segs; ++i) {
      size_t a = base + j * static_cast<size_t>(stride) + static_cast<size_t>(i);
      b.quadIdx(u16(a), u16(a + 1), u16(a + stride + 1), u16(a + stride));
    }
}

Vector3 lerp3(Vector3 a, Vector3 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }

// Column-vector product a*b (b applied first).
Matrix mul(const Matrix& a, const Matrix& b) { return MatrixMultiply(b, a); }
Matrix T(Vector3 v) { return MatrixTranslate(v.x, v.y, v.z); }
Matrix R(float x, float y, float z) { return mul(mul(MatrixRotateY(y), MatrixRotateX(x)), MatrixRotateZ(z)); }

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

// Hair cap that follows the head (grown by `grow`) with a hairline that is
// higher on the forehead (latFront) than on the nape (latBack).
void scalp(gfx::MeshBuilder& b, int style, float grow, float latFront, float latBack, float topBoost, int segs, int rings) {
  Vector3 r{kHeadR.x + grow, kHeadR.y + grow + topBoost, kHeadR.z + grow};
  Vector3 c{kHeadC.x, kHeadC.y - topBoost * 0.35f, kHeadC.z};
  auto low = [latFront, latBack](float lon) {
    float f = 0.5f + 0.5f * std::cos(lon);  // 1 at the front, 0 at the back
    return latBack + (latFront - latBack) * f;
  };
  patchFn(b, c, r, low, PI / 2, -PI, PI, rings, segs, tag(1, style), bs(kHead, kSlotHair));
}

// Beard pieces leave the lips free: chin (below the mouth), cheeks and moustache.
void beardPieces(gfx::MeshBuilder& b, const Detail& d, int style, float grow, bool chin, float chinWidth, bool cheeks, bool moustache,
                 float chinDrop) {
  Vector3 r{kHeadR.x + grow, kHeadR.y + grow, kHeadR.z + grow};
  Color col = tag(2, style);
  Vector2 uv = bs(kHead, kSlotBeard);
  if (chin) patch(b, kHeadC, {r.x, r.y + chinDrop, r.z}, -1.42f, -0.575f, -chinWidth, chinWidth, d.rings(4), d.fixed(8), col, uv);
  if (cheeks) {
    patch(b, kHeadC, r, -1.30f, -0.20f, 0.30f, 1.52f, d.rings(5), d.fixed(6), col, uv);
    patch(b, kHeadC, r, -1.30f, -0.20f, -1.52f, -0.30f, d.rings(5), d.fixed(6), col, uv);
  }
  if (moustache) patch(b, kHeadC, r, -0.462f, -0.36f, -0.44f, 0.44f, d.rings(2), d.fixed(8), col, uv);
}

void buildMesh(gfx::MeshBuilder& b, int seg, bool light) {
  Detail d;
  d.light = light;
  d.ls = light ? 6 : std::max(6, seg);
  const int ls = d.ls;
  // ---- Torso (shirt) ----
  tube(b,
       {{0.93f, 0.150f, 0.104f},
        {1.05f, 0.157f, 0.107f},
        {1.20f, 0.178f, 0.117f},
        {1.33f, 0.190f, 0.121f},
        {1.42f, 0.196f, 0.112f},
        {1.475f, 0.135f, 0.088f},
        {1.505f, 0.066f, 0.060f}},
       ls + d.extra(6), tag(), bs(kSpine, kSlotShirt), 0.0f, 1.0f);
  // ---- Shorts ----
  tube(b, {{0.80f, 0.172f, 0.120f}, {0.92f, 0.168f, 0.117f}, {1.0f, 0.163f, 0.113f}}, ls + d.extra(4), tag(), bs(kPelvis, kSlotShorts), 0.0f,
       1.0f);
  // ---- Neck and head ----
  b.cylinder({0, 1.455f, -0.004f}, {0, 1.575f, 0.008f}, 0.056f, 0.052f, ls, tag(), false, bs(kHead, kSlotSkin));
  sphere(b, kHeadC, kHeadR, d.rings(12), ls + d.extra(8), tag(), bs(kHead, kSlotFace));
  if (!light) {  // nose and ears: a pixel or two at a distance
    sphere(b, {0.0f, 1.646f, 0.110f}, {0.017f, 0.027f, 0.021f}, 4, 6, tag(), bs(kHead, kSlotSkin));
    for (int s = -1; s <= 1; s += 2) sphere(b, {s * 0.092f, 1.655f, 0.0f}, {0.015f, 0.03f, 0.022f}, 4, 6, tag(), bs(kHead, kSlotSkin));
  }
  // ---- Hair styles (group 1, style = HairStyle) ----
  const int hs = ls + d.extra(6), hr = d.rings(7);
  scalp(b, 1, 0.0045f, 0.62f, -0.30f, 0.0f, hs, hr);   // buzz
  scalp(b, 2, 0.011f, 0.56f, -0.36f, 0.006f, hs, hr);  // short
  scalp(b, 3, 0.019f, 0.44f, -0.62f, 0.010f, hs, hr);  // medium
  scalp(b, 4, 0.019f, 0.46f, -0.70f, 0.008f, hs, hr);  // long: cap + fall on the back
  {
    size_t first = b.vertexCount();
    patch(b, {0, 0, 0}, {0.104f, 0.17f, 0.05f}, -PI / 2, PI / 2, -PI, PI, d.rings(6), ls + d.extra(2), tag(1, 4), bs(kHead, kSlotHair));
    b.transform(first, mul(T({0.0f, 1.565f, -0.068f}), MatrixRotateX(0.12f)));
  }
  {  // afro: large rounded volume above the forehead
    Vector3 c{0.0f, 1.692f, -0.012f}, r{0.142f, 0.132f, 0.136f};
    auto low = [](float lon) { return -0.38f + 0.86f * (0.5f + 0.5f * std::cos(lon)); };
    patchFn(b, c, r, low, PI / 2, -PI, PI, d.rings(8), ls + d.extra(8), tag(1, 5), bs(kHead, kSlotHair));
  }
  {  // curly: cap + curls
    scalp(b, 6, 0.020f, 0.50f, -0.45f, 0.008f, hs, hr);
    for (int k = 0; k < 16; ++k) {
      float lon = -PI + 2 * PI * gfx::hash01(static_cast<uint32_t>(k * 3 + 1));
      float lat = -0.15f + 1.45f * gfx::hash01(static_cast<uint32_t>(k * 7 + 5));
      float hairline = -0.45f + 0.95f * (0.5f + 0.5f * std::cos(lon));
      if (lat < hairline + 0.05f) lat = hairline + 0.12f;
      Vector3 p = ellipsoidPoint(kHeadC, {kHeadR.x + 0.022f, kHeadR.y + 0.022f, kHeadR.z + 0.022f}, lat, lon, nullptr);
      sphere(b, p, {0.03f, 0.028f, 0.03f}, d.rings(3), d.fixed(5), tag(1, 6), bs(kHead, kSlotHair));
    }
  }
  {  // mohawk: shaved sides + crest
    scalp(b, 7, 0.0035f, 0.62f, -0.30f, 0.0f, hs, hr);
    size_t first = b.vertexCount();
    b.box(Vector3{0, 0, 0}, Vector3{0.017f, 0.032f, 0.095f}, tag(1, 7), bs(kHead, kSlotHair));
    b.transform(first, mul(T({0.0f, 1.772f, -0.005f}), MatrixRotateX(-0.25f)));
  }
  {  // ponytail
    scalp(b, 8, 0.015f, 0.50f, -0.40f, 0.004f, hs, hr);
    b.cylinder({0.0f, 1.71f, -0.1f}, {0.0f, 1.50f, -0.165f}, 0.034f, 0.016f, ls, tag(1, 8), true, bs(kHead, kSlotHair));
  }
  {  // bun
    scalp(b, 9, 0.012f, 0.50f, -0.40f, 0.004f, hs, hr);
    sphere(b, {0.0f, 1.77f, -0.072f}, {0.05f, 0.045f, 0.05f}, d.rings(5), d.fixed(8), tag(1, 9), bs(kHead, kSlotHair));
  }
  // ---- Beards (group 2, style = BeardStyle) ----
  beardPieces(b, d, 1, 0.0022f, true, 0.62f, true, true, 0.0f);    // stubble
  beardPieces(b, d, 2, 0.008f, true, 0.34f, false, true, 0.006f);  // goatee
  beardPieces(b, d, 3, 0.007f, true, 0.62f, true, true, 0.004f);   // short
  beardPieces(b, d, 4, 0.016f, true, 0.66f, true, true, 0.022f);   // full
  beardPieces(b, d, 5, 0.008f, false, 0.0f, false, true, 0.0f);    // moustache
  // ---- Arms ----
  for (int side = 0; side < 2; ++side) {
    float sx = side == 0 ? 1.0f : -1.0f;
    int upper = side == 0 ? kUpperArmL : kUpperArmR;
    int fore = side == 0 ? kForearmL : kForearmR;
    Vector3 sh = kJ[upper], el = kJ[fore];
    Vector3 wr = side == 0 ? kWristL : kWristR;
    sphere(b, sh, {0.064f, 0.064f, 0.062f}, d.rings(5), ls, tag(), bs(upper, kSlotSleeve));
    Vector3 mid = lerp3(sh, el, 0.62f);
    b.cylinder(sh, mid, 0.058f, 0.050f, ls, tag(), false, bs(upper, kSlotSleeve));
    // below the sleeve: skin for outfield players, sleeve for keepers (forearm slot)
    b.cylinder(Vector3Add(mid, {0, 0.01f, 0}), el, 0.045f, 0.040f, ls, tag(), false, bs(upper, kSlotForearm));
    sphere(b, el, {0.041f, 0.041f, 0.041f}, d.rings(4), ls, tag(), bs(fore, kSlotForearm));
    b.cylinder(el, wr, 0.040f, 0.031f, ls, tag(), false, bs(fore, kSlotForearm));
    sphere(b, {wr.x + sx * 0.004f, wr.y - 0.065f, wr.z + 0.008f}, {0.032f, 0.072f, 0.026f}, d.rings(5), ls, tag(), bs(fore, kSlotGloves));
  }
  // ---- Legs ----
  for (int side = 0; side < 2; ++side) {
    int thigh = side == 0 ? kThighL : kThighR;
    int shin = side == 0 ? kShinL : kShinR;
    int foot = side == 0 ? kFootL : kFootR;
    Vector3 hip = kJ[thigh], knee = kJ[shin], ankle = kJ[foot];
    Vector3 top = Vector3Add(hip, {0, 0.02f, 0});
    Vector3 sh = lerp3(top, knee, 0.44f);
    b.cylinder(top, sh, 0.094f, 0.086f, ls + d.extra(2), tag(), false, bs(thigh, kSlotShorts));
    b.cylinder(Vector3Add(sh, {0, 0.012f, 0}), knee, 0.074f, 0.054f, ls, tag(), false, bs(thigh, kSlotSkin));
    sphere(b, knee, {0.055f, 0.058f, 0.058f}, d.rings(4), ls, tag(), bs(shin, kSlotSkin));
    Vector3 sock = lerp3(knee, ankle, 0.10f);
    b.cylinder(knee, sock, 0.055f, 0.054f, ls, tag(), false, bs(shin, kSlotSkin));
    b.cylinder(sock, Vector3Add(ankle, {0, 0.01f, 0}), 0.053f, 0.035f, ls, tag(), false, bs(shin, kSlotSocks));
    sphere(b, {ankle.x, 0.105f, 0.0f}, {0.04f, 0.05f, 0.045f}, d.rings(4), ls, tag(), bs(foot, kSlotSocks));
    b.box(Vector3{ankle.x, 0.042f, 0.058f}, Vector3{0.047f, 0.042f, 0.115f}, tag(), bs(foot, kSlotBoots));
    patch(b, {ankle.x, 0.038f, 0.168f}, {0.047f, 0.038f, 0.05f}, -PI / 2, PI / 2, -PI / 2, PI / 2, d.rings(4), d.fixed(6), tag(),
          bs(foot, kSlotBoots));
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
  b.box(Vector3{-0.215f, 0.79f, 0.035f}, Vector3{0.004f, 0.046f, 0.032f}, tag(3, 2), bs(kForearmR, kSlotPropCloth));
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
  float clamp = 1.0f;  // feet kept on the ground
};
static_assert(sizeof(Angles) <= sizeof(float) * 40, "AnimState buffers too small");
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
  r.clamp = l(a.clamp, b.clamp);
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

float approach(float k, float dt) { return 1.0f - std::exp(-k * dt); }

void locomotion(const Body& b, const FigureStyle& st, float time, float dt, AnimState& s, Angles& a) {
  Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
  float speed = std::sqrt(b.vel.x * b.vel.x + b.vel.y * b.vel.y);
  float vf = b.vel.x * fwd.x + b.vel.y * fwd.y;
  float vl = b.vel.x * left.x + b.vel.y * left.y;
  float ph = b.stride * 2.0f * PI;
  float amp = std::clamp(0.17f * speed, 0.0f, 0.42f) + std::clamp((speed - 3.0f) * 0.085f, 0.0f, 0.45f);
  float kAmp = std::clamp(0.2f + 0.14f * speed, 0.0f, 1.35f);
  float moving = std::clamp(speed / 0.6f, 0.0f, 1.0f);
  float idle = 1.0f - moving;
  float cf = speed > 0.05f ? vf / speed : 1.0f;
  float cl = speed > 0.05f ? vl / speed : 0.0f;
  float side = std::fabs(cl);
  float dirSign = cf < -0.2f ? -1.0f : 1.0f;
  float swL = amp * std::sin(ph), swR = amp * std::sin(ph + PI);
  float fore = std::max(std::fabs(cf), 0.25f);
  a.hipL.x = swL * fore * dirSign;
  a.hipR.x = swR * fore * dirSign;
  a.hipL.z = (cl > 0 ? 1.0f : -1.0f) * side * amp * 0.6f * (0.5f + 0.5f * std::sin(ph)) + 0.03f;
  a.hipR.z = (cl < 0 ? 1.0f : -1.0f) * side * amp * 0.6f * (0.5f + 0.5f * std::sin(ph + PI)) + 0.03f;
  a.knL = 0.08f + kAmp * (0.5f + 0.5f * std::cos(ph + 0.3f)) * moving;
  a.knR = 0.08f + kAmp * (0.5f + 0.5f * std::cos(ph + PI + 0.3f)) * moving;
  // Ankles keep the sole roughly parallel to the ground, push off at the end of the stance.
  a.anL = std::clamp(0.8f * (a.hipL.x - a.knL) + 0.5f * amp * std::max(0.0f, -std::sin(ph + 0.6f)), -0.32f, 0.85f);
  a.anR = std::clamp(0.8f * (a.hipR.x - a.knR) + 0.5f * amp * std::max(0.0f, -std::sin(ph + PI + 0.6f)), -0.32f, 0.85f);
  // Arms counter-swing
  float armAmp = 0.85f * std::max(std::fabs(cf), 0.3f);
  a.shL.x = -swL * armAmp * dirSign + 0.05f;
  a.shR.x = -swR * armAmp * dirSign + 0.05f;
  a.shL.z = a.shR.z = 0.10f + 0.06f * std::clamp(speed / 8.0f, 0.0f, 1.0f);
  a.elL = a.elR = 0.22f + 1.05f * std::clamp(speed / 6.5f, 0.0f, 1.0f);
  // Torso
  float lean = 0.03f + 0.024f * speed * std::max(cf, 0.0f) + 0.18f * b.lean;
  s.lean += (lean - s.lean) * approach(10.0f, dt);
  a.spine.x = s.lean;
  a.spine.y = -0.14f * std::sin(ph) * amp;
  a.pelvis.y = 0.10f * std::sin(ph) * amp;
  a.head.x = -0.45f * s.lean;
  float bank = std::clamp(-b.turn * speed * 0.018f, -0.3f, 0.3f);
  s.bank += (bank - s.bank) * approach(8.0f, dt);
  a.body.z = s.bank;
  // Idle: breathing and weight shift
  if (idle > 0.0f) {
    float br = std::sin(time * 1.7f + s.idlePhase);
    a.spine.x += 0.02f * br * idle;
    a.shL.z += 0.03f * br * idle;
    a.shR.z += 0.03f * br * idle;
    a.knL += 0.06f * idle;
    a.knR += 0.04f * idle;
    a.pelvis.z = 0.03f * std::sin(time * 0.6f + s.idlePhase * 1.7f) * idle;
  }
  // Keeper ready stance when standing still
  if (st.role == FigureRole::Keeper && !b.holdingBall && speed < 2.5f) {
    float k = (1.0f - speed / 2.5f) * 0.85f;
    a.knL += 0.45f * k;
    a.knR += 0.45f * k;
    a.hipL.x += 0.32f * k;
    a.hipR.x += 0.32f * k;
    a.anL += 0.1f * k;
    a.anR += 0.1f * k;
    a.spine.x += 0.22f * k;
    a.shL.z += 0.42f * k;
    a.shR.z += 0.42f * k;
    a.shL.x += 0.3f * k;
    a.shR.x += 0.3f * k;
    a.elL += 0.5f * k;
    a.elR += 0.5f * k;
    a.hipL.z += 0.08f * k;
    a.hipR.z += 0.08f * k;
  }
  if (b.hasBall) {
    a.shL.z += 0.12f;
    a.shR.z += 0.12f;
  }
}

// Pose of the current action written over `a`. Returns its weight (0..1).
float actionPose(const Body& b, const AnimState& s, Angles& a) {
  float t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 0.0f;
  Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
  Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  float lat = b.actDir.x * left.x + b.actDir.y * left.y;
  float ahead = b.actDir.x * fwd.x + b.actDir.y * fwd.y;
  switch (b.act) {
    case Act::Kick: {
      bool right = s.kickLeg > 0;
      float thigh = keys(t, {{0.0f, 0.0f}, {0.45f, -0.6f}, {0.62f, 0.95f}, {0.8f, 1.15f}, {1.0f, 0.3f}});
      float knee = keys(t, {{0.0f, 0.2f}, {0.45f, 1.35f}, {0.6f, 0.15f}, {0.8f, 0.35f}, {1.0f, 0.2f}});
      float ankle = keys(t, {{0.0f, 0.0f}, {0.45f, 0.5f}, {0.6f, 0.6f}, {1.0f, 0.1f}});
      (right ? a.hipR : a.hipL) = {thigh, 0.0f, 0.05f};
      (right ? a.knR : a.knL) = knee;
      (right ? a.anR : a.anL) = ankle;
      (right ? a.hipL : a.hipR) = {0.12f, 0.0f, 0.04f};
      (right ? a.knL : a.knR) = 0.32f;
      (right ? a.anL : a.anR) = -0.2f;
      (right ? a.shL : a.shR) = {0.35f, 0.0f, 0.95f};
      (right ? a.shR : a.shL) = {-0.35f, 0.0f, 0.45f};
      a.elL = a.elR = 0.45f;
      a.spine.x = keys(t, {{0.0f, 0.1f}, {0.45f, -0.05f}, {0.62f, 0.12f}, {1.0f, 0.08f}});
      a.spine.y = (right ? 1.0f : -1.0f) * keys(t, {{0.0f, 0.0f}, {0.45f, 0.25f}, {0.62f, -0.2f}, {1.0f, 0.0f}});
      a.clamp = 1.0f;
      return keys(t, {{0.0f, 0.0f}, {0.12f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Header: {
      a.offset.y = std::sin(PI * t) * 0.42f;
      a.clamp = 0.0f;
      a.knL = a.knR = 0.65f;
      a.hipL.x = a.hipR.x = 0.35f;
      a.anL = a.anR = 0.4f;
      a.shL = {0.6f, 0.0f, 0.55f};
      a.shR = {0.6f, 0.0f, 0.55f};
      a.elL = a.elR = 0.9f;
      a.spine.x = keys(t, {{0.0f, 0.0f}, {0.4f, -0.35f}, {0.6f, 0.5f}, {1.0f, 0.1f}});
      a.head.x = keys(t, {{0.0f, 0.0f}, {0.4f, -0.3f}, {0.6f, 0.4f}, {1.0f, 0.0f}});
      return keys(t, {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.9f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Tackle: {
      bool right = lat < 0.0f;
      (right ? a.hipR : a.hipL) = {0.95f, 0.0f, 0.35f};
      (right ? a.knR : a.knL) = 0.15f;
      (right ? a.hipL : a.hipR) = {-0.15f, 0.0f, 0.0f};
      (right ? a.knL : a.knR) = 0.8f;
      a.spine.x = 0.38f;
      a.shL = {0.3f, 0.0f, 0.7f};
      a.shR = {0.3f, 0.0f, 0.7f};
      a.elL = a.elR = 0.5f;
      return keys(t, {{0.0f, 0.0f}, {0.2f, 1.0f}, {0.8f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Slide: {
      // Leaning back, leading leg along the ground, the other tucked under.
      a.body.x = -1.0f;
      a.offset = {0.0f, -0.69f, 0.1f};
      a.clamp = 0.0f;
      bool right = lat < 0.0f;
      (right ? a.hipR : a.hipL) = {0.25f, 0.0f, 0.1f};
      (right ? a.knR : a.knL) = 0.05f;
      (right ? a.anR : a.anL) = 0.3f;
      (right ? a.hipL : a.hipR) = {-0.25f, 0.0f, 0.18f};
      (right ? a.knL : a.knR) = 1.6f;
      (right ? a.shR : a.shL) = {-1.5f, 0.0f, 0.5f};
      (right ? a.shL : a.shR) = {0.9f, 0.0f, 0.5f};
      a.elL = 0.3f;
      a.elR = 0.6f;
      a.spine.x = 0.35f;
      a.head.x = 0.5f;
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.5f}});
    }
    case Act::Fall:
    case Act::GetUp: {
      float w = b.act == Act::Fall ? keys(t, {{0.0f, 0.0f}, {0.35f, 1.0f}, {1.0f, 1.0f}})
                                   : keys(t, {{0.0f, 1.0f}, {0.5f, 0.6f}, {1.0f, 0.0f}});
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
      return w;
    }
    case Act::ThrowIn: {
      float swing = keys(t, {{0.0f, 0.0f}, {0.55f, 0.0f}, {0.85f, 1.0f}, {1.0f, 1.0f}});
      a.shL = {2.95f - 1.3f * swing, 0.0f, 0.12f};
      a.shR = a.shL;
      a.elL = a.elR = 1.5f - 1.2f * swing;
      a.spine.x = -0.25f + 0.5f * swing;
      a.hipL.x = 0.25f;
      a.knL = 0.3f;
      return 1.0f;
    }
    case Act::GkDive: {
      float side = lat >= 0.0f ? 1.0f : -1.0f;
      if (std::fabs(lat) < 0.25f && ahead > 0.0f) side = 0.0f;  // forward smother
      float up = std::clamp(b.actParam, 0.0f, 1.0f);
      float arc = keys(t, {{0.0f, 0.0f}, {0.35f, 1.0f}, {0.62f, 0.85f}, {0.8f, 0.0f}, {1.0f, 0.0f}});
      float roll = keys(t, {{0.0f, 0.0f}, {0.25f, 1.0f}, {1.0f, 1.0f}});
      if (side == 0.0f) {
        a.body.x = 1.35f * roll;
        a.offset = {0.0f, -0.75f * roll, 0.25f * roll};
        a.shL = {2.8f, 0.0f, 0.2f};
        a.shR = a.shL;
      } else {
        a.body.z = side * (1.2f + 0.25f * up) * roll;
        a.offset = {side * 0.2f * roll, -0.62f * roll + (0.15f + 1.05f * up) * arc, 0.0f};
        a.shL = {2.9f, 0.0f, side > 0 ? 0.9f : 0.1f};
        a.shR = {2.9f, 0.0f, side < 0 ? 0.9f : 0.1f};
      }
      a.elL = a.elR = 0.15f;
      a.hipL = {0.2f, 0.0f, 0.15f};
      a.hipR = {0.35f, 0.0f, 0.1f};
      a.knL = 0.35f;
      a.knR = 0.6f;
      a.clamp = 0.0f;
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
      a.shR = {keys(t, {{0.0f, 2.9f}, {0.4f, 3.0f}, {0.75f, 1.2f}, {1.0f, 0.8f}}), 0.0f, 0.2f};
      a.elR = keys(t, {{0.0f, 1.3f}, {0.4f, 1.4f}, {0.75f, 0.1f}, {1.0f, 0.2f}});
      a.shL = {0.6f, 0.0f, 0.4f};
      a.spine.x = keys(t, {{0.0f, -0.2f}, {0.75f, 0.3f}, {1.0f, 0.2f}});
      a.hipL.x = 0.4f;
      a.knR = 0.4f;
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
      a.shR = {3.05f, 0.0f, 0.15f};
      a.elR = 0.05f;
      a.head.x = -0.15f;
      return keys(t, {{0.0f, 0.0f}, {0.12f, 1.0f}, {0.9f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Whistle: {
      a.shR = {0.95f, 0.0f, -0.1f};
      a.elR = 2.15f;
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    default: break;
  }
  if (b.holdingBall) {  // ball held at the chest
    a.shL = {0.75f, 0.0f, 0.12f};
    a.shR = a.shL;
    a.elL = a.elR = 1.55f;
    return 1.0f;
  }
  return 0.0f;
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

}  // namespace

// ---------------------------------------------------------------------------
// Styles
// ---------------------------------------------------------------------------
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
  s.pattern = static_cast<float>(kit.pattern);
  s.shirt2 = v3(kit.secondary);
  s.shirt3 = v3(kit.tertiary);
  if (role == FigureRole::Referee || role == FigureRole::Assistant || number <= 0) s.number = {-1, 0, 0, 0};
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
  bool first = !s.init;
  if (first) {
    s.init = true;
    s.idlePhase = gfx::hash01(st.seed) * 10.0f;
    s.lastAct = b.act;
  }
  if (b.act != s.lastAct) {
    if (b.act == Act::Kick) {
      Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
      float lat = b.actDir.x * left.x + b.actDir.y * left.y;
      float leg = st.rightFooted ? 1.0f : -1.0f;
      if (lat > 0.5f) leg = -1.0f;  // ball going left: left foot
      if (lat < -0.5f) leg = 1.0f;
      s.kickLeg = leg;
    }
    s.from = s.last;
    s.fade = 1.0f;
    s.lastAct = b.act;
  }
  Angles loco;
  locomotion(b, st, time, dt, s, loco);
  Angles act = loco;
  float w = actionPose(b, s, act);
  Angles a = blend(loco, act, std::clamp(w, 0.0f, 1.0f));
  if (s.fade > 0.0f && !first) {
    Angles from;
    std::memcpy(static_cast<void*>(&from), s.from.data(), sizeof(Angles));
    a = blend(a, from, smooth01(s.fade));
    s.fade = std::max(0.0f, s.fade - dt / 0.16f);
  }
  std::memcpy(s.last.data(), &a, sizeof(Angles));

  std::array<Matrix, kBoneCount> W{};
  Matrix body = mul(mul(MatrixRotateY(a.body.y), MatrixRotateX(a.body.x)), MatrixRotateZ(-a.body.z));
  W[kPelvis] = mul(mul(T(Vector3Add(kJ[kPelvis], a.offset)), body), R(a.pelvis.x, a.pelvis.y, a.pelvis.z));
  auto child = [&](int bone, int parent, const Matrix& rot) {
    Vector3 off = Vector3Subtract(kJ[bone], kJ[parent]);
    if (bone == kUpperArmL || bone == kUpperArmR) off.x *= st.build;  // broader shoulders
    W[bone] = mul(mul(W[parent], T(off)), rot);
  };
  child(kSpine, kPelvis, R(a.spine.x, a.spine.y, a.spine.z));
  child(kHead, kSpine, R(a.head.x, a.head.y, a.head.z));
  child(kUpperArmL, kSpine, mul(mul(MatrixRotateY(a.shL.y), MatrixRotateX(-a.shL.x)), MatrixRotateZ(a.shL.z)));
  child(kForearmL, kUpperArmL, MatrixRotateX(-a.elL));
  child(kUpperArmR, kSpine, mul(mul(MatrixRotateY(-a.shR.y), MatrixRotateX(-a.shR.x)), MatrixRotateZ(-a.shR.z)));
  child(kForearmR, kUpperArmR, MatrixRotateX(-a.elR));
  child(kThighL, kPelvis, mul(mul(MatrixRotateY(a.hipL.y), MatrixRotateX(-a.hipL.x)), MatrixRotateZ(a.hipL.z)));
  child(kShinL, kThighL, MatrixRotateX(a.knL));
  child(kFootL, kShinL, MatrixRotateX(a.anL));
  child(kThighR, kPelvis, mul(mul(MatrixRotateY(-a.hipR.y), MatrixRotateX(-a.hipR.x)), MatrixRotateZ(-a.hipR.z)));
  child(kShinR, kThighR, MatrixRotateX(a.knR));
  child(kFootR, kShinR, MatrixRotateX(a.anR));

  float bw = st.build;
  Matrix torsoScale = MatrixScale(bw, 1.0f, 0.5f + 0.5f * bw);
  Matrix limbScale = MatrixScale(0.6f + 0.4f * bw, 1.0f, 0.6f + 0.4f * bw);
  Matrix headScale = mul(T({0, 0.17f, 0}), mul(MatrixScale(st.headScale.x, st.headScale.y, st.headScale.z), T({0, -0.17f, 0})));
  for (int i = 0; i < kBoneCount; ++i) {
    Matrix local = MatrixIdentity();
    if (i == kSpine || i == kPelvis) local = torsoScale;
    else if (i == kUpperArmL || i == kUpperArmR || i == kThighL || i == kThighR) local = limbScale;
    else if (i == kHead) local = headScale;
    out.skin[static_cast<size_t>(i)] = mul(mul(W[i], local), T(Vector3Negate(kJ[i])));
  }
  for (int i = kBoneCount; i < kBoneSlots; ++i) out.skin[static_cast<size_t>(i)] = MatrixIdentity();
  // Feet on the ground: the lowest sole point touches y = 0.
  if (a.clamp > 0.0f) {
    float minY = 1e9f;
    for (int f : {kFootL, kFootR}) {
      float x = kJ[f].x;
      for (Vector3 p : {Vector3{x, 0.004f, -0.055f}, Vector3{x, 0.004f, 0.205f}})
        minY = std::min(minY, Vector3Transform(p, out.skin[static_cast<size_t>(f)]).y);
    }
    float off = -minY * a.clamp;
    for (int i = 0; i < kBoneCount; ++i) out.skin[static_cast<size_t>(i)].m13 += off;
  }
  float yaw = PI * 0.5f - b.facing;
  float hs = st.heightScale;
  out.model = mul(mul(MatrixTranslate(b.pos.x, 0.0f, b.pos.y), MatrixRotateY(yaw)), MatrixScale(hs, hs, hs));
  auto world = [&](Vector3 bindPoint, int bone) {
    return Vector3Transform(Vector3Transform(bindPoint, out.skin[static_cast<size_t>(bone)]), out.model);
  };
  out.handR = world(Vector3Add(kWristR, {0, -0.06f, 0}), kForearmR);
  out.handL = world(Vector3Add(kWristL, {0, -0.06f, 0}), kForearmL);
  out.head = world({0.0f, 1.66f, 0.0f}, kHead);
  out.propStyle = 0;
  if (st.role == FigureRole::Assistant) out.propStyle = 1;
  if (b.act == Act::Card && st.role == FigureRole::Referee) {
    out.propStyle = 2;
    out.propColor = b.actParam >= 1.5f ? Vector3{0.88f, 0.12f, 0.12f} : Vector3{0.98f, 0.86f, 0.1f};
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
