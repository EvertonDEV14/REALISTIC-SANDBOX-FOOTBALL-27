#include "render/CeremonyStage.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/Utf8.hpp"
#include "raymath.h"
#include "render/Ceremony.hpp"
#include "render/MetalParts.hpp"
#include "render/SceneText.hpp"
#include "render/TrophyModel.hpp"

namespace rsf::render {

using gfx::MeshBuilder;

namespace {

float linear(unsigned char v) {
  const float c = v / 255.0f;
  return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
float luminance(Color c) { return 0.2126f * linear(c.r) + 0.7152f * linear(c.g) + 0.0722f * linear(c.b); }

Color mixc(Color a, Color b, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  auto ch = [&](unsigned char x, unsigned char y) { return static_cast<unsigned char>(std::lround(x + (y - x) * t)); };
  return Color{ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), 255};
}

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

}  // namespace

float contrastRatio(Color a, Color b) {
  const float x = luminance(a) + 0.05f, y = luminance(b) + 0.05f;
  return x > y ? x / y : y / x;
}

CeremonyPalette ceremonyPalette(Color primary, Color secondary) {
  CeremonyPalette p;
  const bool first = luminance(primary) <= luminance(secondary);
  p.base = first ? primary : secondary;
  p.accent = first ? secondary : primary;
  p.base.a = p.accent.a = 255;
  // (a pure black would swallow the relief: never darker than a dark grey)
  const int top = std::max({p.base.r, p.base.g, p.base.b});
  if (top < 40) p.base = mixc(p.base, Color{70, 74, 86, 255}, 0.4f * (1.0f - top / 40.0f));
  // two colours that hardly differ: the accent goes light (or dark) enough
  if (contrastRatio(p.base, p.accent) < 1.6f)
    p.accent = luminance(p.base) < 0.35f ? mixc(p.accent, WHITE, 0.75f) : mixc(p.accent, BLACK, 0.7f);
  // written on the base: white where it reads, else the dark of the accent
  p.ink = contrastRatio(p.base, WHITE) >= 3.0f ? WHITE : mixc(p.accent, Color{14, 16, 24, 255}, contrastRatio(p.base, p.accent) >= 4.5f ? 0.0f : 0.85f);
  return p;
}

namespace stage {

namespace {

constexpr int kRound = 72;  // segments round the pedestal
// The outline of the pedestal's body (radius, height), foot to neck.
constexpr Vector2 kBody[] = {{0.385f, 0.055f}, {0.36f, 0.075f}, {0.335f, 0.11f}, {0.315f, 0.17f}, {0.302f, 0.25f}, {0.296f, 0.35f},
                             {0.295f, 0.45f},  {0.298f, 0.55f}, {0.306f, 0.64f}, {0.32f, 0.71f},  {0.335f, 0.755f}, {0.345f, 0.785f}};
constexpr float kBandR = 0.345f, kBandLo = 0.806f, kBandHi = 0.918f;  // the name running round it
constexpr float kEmblemY = 0.46f, kEmblemHalf = 0.135f;              // the emblem on its front
// The print: the band along the top, the emblem below it at the left.
constexpr int kPrintW = 2048, kPrintH = 512, kPrintBand = 108, kPrintEmblem = 384;

float bodyRadius(float y) {
  const size_t n = sizeof(kBody) / sizeof(kBody[0]);
  if (y <= kBody[0].y) return kBody[0].x;
  for (size_t i = 1; i < n; ++i)
    if (y <= kBody[i].y) {
      const float t = (y - kBody[i - 1].y) / (kBody[i].y - kBody[i - 1].y);
      return kBody[i - 1].x + (kBody[i].x - kBody[i - 1].x) * t;
    }
  return kBody[n - 1].x;
}

// A small diamond (what separates the name from itself round the band).
void diamond(Image& img, float cx, float cy, float r, Color col) {
  auto* px = static_cast<Color*>(img.data);
  const int x0 = std::max(0, static_cast<int>(cx - r - 1)), x1 = std::min(img.width - 1, static_cast<int>(cx + r + 1));
  const int y0 = std::max(0, static_cast<int>(cy - r - 1)), y1 = std::min(img.height - 1, static_cast<int>(cy + r + 1));
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      const float d = r - (std::fabs(x + 0.5f - cx) + std::fabs(y + 0.5f - cy));
      if (d > 0.0f) px[y * img.width + x] = mixc(px[y * img.width + x], col, std::min(1.0f, d));
    }
}

}  // namespace

Image emblem(int model, const CeremonyPalette& pal, int size) {
  Image img = GenImageColor(size, size, Color{pal.base.r, pal.base.g, pal.base.b, 0});
  auto* px = static_cast<Color*>(img.data);
  Image cup = TrophyModel::silhouette(model, std::max(16, static_cast<int>(size * 0.62f)));
  const auto* cp = static_cast<const Color*>(cup.data);
  const float c = 0.5f * size, r = c - 1.0f;
  const Color gold = metal::kGold, deep = mixc(pal.base, BLACK, 0.45f), light = mixc(pal.base, WHITE, 0.10f);
  const float cx = c - 0.5f * cup.width, cy = c - 0.5f * cup.height - 0.01f * size;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      const float dx = x + 0.5f - c, dy = y + 0.5f - c, d = std::sqrt(dx * dx + dy * dy) / r;
      const float px1 = 1.0f / r;  // one pixel
      if (d > 1.0f + px1) continue;
      // a field lighter at the top, two gold rings with a dark one between
      Color col = mixc(light, deep, 0.5f + 0.5f * dy / r);
      const float ray = 0.5f + 0.5f * std::cos(std::atan2(dx, -dy) * 24.0f);
      col = mixc(col, pal.accent, 0.10f * ray * smooth01((d - 0.25f) / 0.45f));
      auto ring = [&](float a, float b, Color to) {
        const float k = std::min(smooth01((d - a) / px1 + 0.5f), 1.0f - smooth01((d - b) / px1 + 0.5f));
        col = mixc(col, to, std::clamp(k, 0.0f, 1.0f));
      };
      ring(0.78f, 0.805f, gold);
      ring(0.805f, 0.93f, deep);
      ring(0.93f, 1.01f, mixc(gold, WHITE, 0.15f * (1.0f - dy / r)));
      // the trophy in gold, lighter to its left
      const int u = static_cast<int>(std::floor(x - cx)), v = static_cast<int>(std::floor(y - cy));
      if (u >= 0 && v >= 0 && u < cup.width && v < cup.height) {
        const float a = cp[v * cup.width + u].a / 255.0f;
        const float side = 0.5f + 0.5f * std::sin((u / static_cast<float>(cup.width)) * 9.0f + 0.6f);
        col = mixc(col, mixc(mixc(gold, Color{120, 78, 20, 255}, 0.35f), Color{255, 236, 176, 255}, side), a);
      }
      col.a = static_cast<unsigned char>(255.0f * std::clamp(0.5f + (1.0f - d) / px1, 0.0f, 1.0f));
      px[y * size + x] = col;
    }
  UnloadImage(cup);
  return img;
}

void buildPedestal(MeshBuilder& solid, MeshBuilder& light, MeshBuilder& print, const CeremonyPalette& pal) {
  using namespace metal;
  const Color enamel = mixc(pal.base, BLACK, 0.12f);
  // the foot: a round of dark stone with a gold rim
  lathe(solid, {{podium::kPlinthRadius, 0.0f}, {podium::kPlinthRadius, 0.040f}}, kRound, kStoneColor, kStone);
  lathe(solid, {{0.4005f, 0.040f}, {0.4045f, 0.045f}, {0.4035f, 0.052f}, {0.392f, 0.056f}, {0.384f, 0.0565f}}, kRound, kGold, kPolished);
  // the body, waisted, in the competition's colour
  lathe(solid, std::vector<Vector2>(std::begin(kBody), std::end(kBody)), kRound, enamel, kEnamel);
  torus(solid, {0, 0.792f, 0}, {0, 1, 0}, 0.347f, 0.0068f, kRound, 8, kGold, kPolished);
  torus(solid, {0, 0.925f, 0}, {0, 1, 0}, 0.347f, 0.0068f, kRound, 8, kGold, kPolished);
  // the table on top, a gold ring round the foot of the trophy
  lathe(solid, {{0.350f, 0.930f}, {0.368f, 0.934f}, {0.372f, 0.940f}, {0.371f, 0.946f}, {0.364f, 0.950f}}, kRound, kGold, kPolished);
  disc(solid, 0.0f, 0.365f, podium::kPlinthHeight, kRound, enamel, kEnamel);
  disc(solid, 0.196f, 0.206f, podium::kPlinthHeight + 0.0008f, kRound, kGold, kSatin);
  // the ring of light under the name
  light.cylinder({0, 0.799f, 0}, {0, 0.806f, 0}, 0.3458f, 0.3458f, kRound, mixc(pal.accent, WHITE, 0.55f), false, {1.0f, 0.0f});
  // the name running round it: u goes from the back, by the left (-x) seen
  // from the front, to the front (0.5) and on to the back
  const Vector2 lit{0.42f, 0.0f};
  const float vLo = static_cast<float>(kPrintBand) / kPrintH, vHi = 0.0f;
  auto strip = [&](auto&& radius, float y0, float y1, float a0, float a1, float u0, float u1, float v0, float v1, int cols, int rows) {
    // angles from the front (+z) towards +x
    const uint16_t base = static_cast<uint16_t>(print.vertexCount());
    for (int j = 0; j <= rows; ++j)
      for (int i = 0; i <= cols; ++i) {
        const float s = static_cast<float>(i) / cols, t = static_cast<float>(j) / rows, a = a0 + (a1 - a0) * s, y = y0 + (y1 - y0) * t;
        const Vector3 n{std::sin(a), 0.0f, std::cos(a)};
        const float r = radius(y);
        print.vertex({n.x * r, y, n.z * r}, n, {u0 + (u1 - u0) * s, v0 + (v1 - v0) * t}, WHITE, lit);
      }
    for (int j = 0; j < rows; ++j)
      for (int i = 0; i < cols; ++i) {
        const uint16_t a = static_cast<uint16_t>(base + j * (cols + 1) + i), b = static_cast<uint16_t>(a + cols + 1);
        print.triangle(a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(b + 1));
        print.triangle(a, static_cast<uint16_t>(b + 1), b);
      }
  };
  strip([](float) { return kBandR; }, kBandLo, kBandHi, -PI, PI, 0.0f, 1.0f, vLo, vHi, kRound, 1);
  // the emblem on the front of the body
  const float half = kEmblemHalf / 0.297f, e0 = (kPrintBand + 10.0f) / kPrintH, e1 = (kPrintBand + 10.0f + kPrintEmblem) / kPrintH;
  strip([](float y) { return bodyRadius(y) + 0.003f; }, kEmblemY - kEmblemHalf, kEmblemY + kEmblemHalf, -half, half, 0.0f,
        static_cast<float>(kPrintEmblem) / kPrintW, e1, e0, 14, 10);
}

Image pedestalPrint(const std::string& name, int trophy, const CeremonyPalette& pal, const SceneFont& font) {
  Image img = GenImageColor(kPrintW, kPrintH, mixc(pal.base, BLACK, 0.12f));
  auto* px = static_cast<Color*>(img.data);
  // the band: the competition's colour, lighter in its middle
  for (int y = 0; y < kPrintBand; ++y) {
    const float d = std::fabs((y + 0.5f) / kPrintBand - 0.5f) * 2.0f;
    const Color c = mixc(mixc(pal.base, WHITE, 0.10f), mixc(pal.base, BLACK, 0.30f), d * d);
    for (int x = 0; x < kPrintW; ++x) px[y * kPrintW + x] = c;
  }
  const std::string text = utf8::upper(name);
  if (font.ok() && !text.empty()) {
    // as many times as it fits, one of them in the middle (the front); three
    // at least, a long name smaller: whole from wherever it is seen
    const float size = 0.74f * kPrintBand, spacing = 3.0f;
    const float w = std::max(1.0f, font.measure(text, size, spacing).x);
    const int n = std::clamp(static_cast<int>(kPrintW / (w + 130.0f)), 3, 7);
    const float cell = static_cast<float>(kPrintW) / n;
    Image band = GenImageColor(kPrintW * 2, kPrintBand, BLANK);
    // (painted twice as long and folded: the copy across the seam at the back is whole)
    for (int k = 0; k <= 2 * n; ++k) {
      const float cx = 0.5f * kPrintW + (k - n) * cell + 0.5f * kPrintW;
      font.drawFit(band, text, Rectangle{cx - 0.5f * (cell - 110.0f), 0.0f, cell - 110.0f, static_cast<float>(kPrintBand)}, size, pal.ink, spacing);
      diamond(band, cx + 0.5f * cell, 0.5f * kPrintBand, 11.0f, metal::kGold);
    }
    const auto* bp = static_cast<const Color*>(band.data);
    for (int y = 0; y < kPrintBand; ++y)
      for (int x = 0; x < kPrintW; ++x) {
        const Color c = bp[y * kPrintW * 2 + x + kPrintW / 2];
        if (c.a) px[y * kPrintW + x] = mixc(px[y * kPrintW + x], c, c.a / 255.0f);
      }
    UnloadImage(band);
  }
  Image em = emblem(trophy, pal, kPrintEmblem);
  ImageDraw(&img, em, Rectangle{0, 0, static_cast<float>(kPrintEmblem), static_cast<float>(kPrintEmblem)},
            Rectangle{0.0f, kPrintBand + 10.0f, static_cast<float>(kPrintEmblem), static_cast<float>(kPrintEmblem)}, WHITE);
  UnloadImage(em);
  return img;
}

void buildDais(MeshBuilder& solid, MeshBuilder& light, const CeremonyPalette& pal) {
  using namespace metal;
  constexpr int kSeg = 96;
  const Color pearl{238, 239, 243, 255}, side = mixc(pal.base, BLACK, 0.12f);
  const float r0 = podium::kDaisRadius, r1 = 0.78f, h0 = 0.5f * podium::kDaisHeight, h1 = podium::kDaisHeight;
  auto step = [&](float r, float inner, float y0, float y1, Color top) {
    lathe(solid, {{r, y0}, {r, y1 - 0.016f}}, kSeg, side, kEnamel);
    lathe(solid, {{r + 0.001f, y1 - 0.016f}, {r + 0.006f, y1 - 0.011f}, {r + 0.005f, y1 - 0.004f}, {r - 0.004f, y1}}, kSeg, kGold, kPolished);
    disc(solid, inner, r - 0.003f, y1, kSeg, top, kStone);
  };
  step(r0, r1 - 0.01f, 0.0f, h0, pearl);
  step(r1, 0.0f, h0, h1, pearl);
  // a ring of the competition's colour inlaid in the upper step
  disc(solid, 0.50f, 0.56f, h1 + 0.0008f, kSeg, side, kEnamel);
  // light at the foot of each step
  const Color glow = mixc(pal.accent, WHITE, 0.45f);
  light.cylinder({0, 0.006f, 0}, {0, 0.018f, 0}, r0 + 0.002f, r0 + 0.002f, kSeg, glow, false, {1.0f, 0.0f});
  light.cylinder({0, h0 + 0.006f, 0}, {0, h0 + 0.018f, 0}, r1 + 0.002f, r1 + 0.002f, kSeg, glow, false, {1.0f, 0.0f});
}

Image contactShadow(int size, float core) {
  Image img = GenImageColor(size, size, Color{255, 255, 255, 0});
  auto* px = static_cast<Color*>(img.data);
  const float c = 0.5f * size;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      const float d = std::hypot(x + 0.5f - c, y + 0.5f - c) / c;
      px[y * size + x].a = static_cast<unsigned char>(255.0f * (1.0f - smooth01((d - core) / std::max(0.01f, 1.0f - core))));
    }
  return img;
}

}  // namespace stage

}  // namespace rsf::render
