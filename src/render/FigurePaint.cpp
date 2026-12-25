// The picture of the head (see Figure.hpp): painted texel by texel from where
// each one lies on the head and from the maps of the file (lips, lids,
// creases, beard, scalp).
#include <algorithm>
#include <cmath>

#include "core/Parallel.hpp"
#include "core/Paths.hpp"
#include "render/FigureParts.hpp"
#include "render/Gfx.hpp"

namespace rsf::render::figure {

namespace {

Vector3 rgb(Rgb c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; }
Vector3 mixc(Vector3 a, Vector3 b, float t) { return {mixf(a.x, b.x, t), mixf(a.y, b.y, t), mixf(a.z, b.z, t)}; }
Vector3 times(Vector3 a, Vector3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
float bright(Vector3 c) { return 0.299f * c.x + 0.587f * c.y + 0.114f * c.z; }

// Even noise between texels, 0..1.
float grain(int x, int y, uint32_t seed) {
  return gfx::hash01(gfx::hash32(static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed));
}

// Fine lines: noise along `down`, close together across it (0..1).
float lines(float across, float down, uint32_t seed) {
  const float x0 = std::floor(across);
  auto line = [&](int i) {  // (each changes at places of its own)
    const int x = static_cast<int>(x0) + i;
    const float at = down + grain(x, 0, seed ^ 0x5bd1e995u), y0 = std::floor(at);
    const int y = static_cast<int>(y0);
    return mixf(grain(x, y, seed), grain(x, y + 1, seed), ease(0, 1, at - y0));
  };
  return mixf(line(0), line(1), ease(0, 1, across - x0));
}

// Round spots at places of their own, one or none to a cell (0..1).
float spots(float x, float y, float share, uint32_t seed) {
  float most = 0.0f;
  const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
  for (int j = y0 - 1; j <= y0 + 1; ++j)
    for (int i = x0 - 1; i <= x0 + 1; ++i) {
      if (grain(i, j, seed) > share) continue;
      const float dx = x - static_cast<float>(i) - grain(i, j, seed + 1), dy = y - static_cast<float>(j) - grain(i, j, seed + 2);
      const float r = 0.16f + 0.20f * grain(i, j, seed + 3);
      most = std::max(most, (1.0f - ease(0.5f * r, 1.3f * r, std::sqrt(dx * dx + dy * dy))) * (0.5f + 0.5f * grain(i, j, seed + 4)));
    }
  return most;
}

// An imported face over the window (transparent where there is none).
std::vector<Color> photo(const Appearance& look, const std::string& savesRoot, int side) {
  std::vector<Color> out;
  if (look.faceMode == FaceMode::Generated || look.face.file.empty()) return out;
  std::vector<unsigned char> bytes;
  if (!readFileBytes(pathFromUtf8(savesRoot) / pathFromUtf8(look.face.file), bytes) || bytes.size() <= 8) return out;
  const bool png = bytes[0] == 0x89 && bytes[1] == 'P';
  Image face = LoadImageFromMemory(png ? ".png" : ".jpg", bytes.data(), static_cast<int>(bytes.size()));
  if (!face.data) return out;
  ImageFormat(&face, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  const float F = static_cast<float>(side), scale = std::clamp(look.face.scale, 0.3f, 3.0f);
  const int fw = std::max(4, static_cast<int>(F * scale * std::clamp(look.face.aspect, 0.4f, 2.0f)));
  const int fh = std::max(4, static_cast<int>(F * scale));
  ImageResize(&face, fw, fh);
  const auto* px = static_cast<const Color*>(face.data);
  const float opacity = std::clamp(look.face.opacity, 0.0f, 1.0f);
  const int x0 = static_cast<int>(std::lround((F - static_cast<float>(fw)) * 0.5f + look.face.offsetX * F));
  const int y0 = static_cast<int>(std::lround((F - static_cast<float>(fh)) * 0.5f + look.face.offsetY * F));
  out.assign(static_cast<size_t>(side) * static_cast<size_t>(side), Color{0, 0, 0, 0});
  for (int y = std::max(0, y0); y < std::min(side, y0 + fh); ++y)
    for (int x = std::max(0, x0); x < std::min(side, x0 + fw); ++x) {
      // a soft oval edge: it goes over into the skin of the head
      const float dx = (static_cast<float>(x - x0) + 0.5f) / static_cast<float>(fw) * 2.0f - 1.0f;
      const float dy = (static_cast<float>(y - y0) + 0.5f) / static_cast<float>(fh) * 2.0f - 1.0f;
      const float edge = std::clamp((1.0f - std::sqrt(dx * dx * 1.05f + dy * dy * 0.95f)) / 0.18f, 0.0f, 1.0f);
      Color c = px[static_cast<size_t>(y - y0) * static_cast<size_t>(fw) + static_cast<size_t>(x - x0)];
      c.a = static_cast<unsigned char>(static_cast<float>(c.a) * edge * opacity);
      out[static_cast<size_t>(y) * static_cast<size_t>(side) + static_cast<size_t>(x)] = c;
    }
  UnloadImage(face);
  return out;
}

// The eyebrows of a person: from the root over the nose to the tail.
struct Brow {
  float in = 0.0125f, out = 0.0500f;  // where it starts and ends (m from the middle)
  float height = 0.0178f;             // of its root over the middle of the eye
  float arch = 0.0034f, peak = 0.60f;  // how much higher it goes, and where along it
  float thick = 0.0037f, dense = 0.85f;
};

Brow browOf(const Appearance& look, uint32_t seed) {
  Brow b;
  b.thick *= 1.0f + 0.14f * normalOf(seed, 401);
  b.arch *= std::max(0.3f, 1.0f + 0.30f * normalOf(seed, 402));
  b.in += 0.0010f * normalOf(seed, 403);
  b.dense = std::clamp(0.85f + 0.05f * normalOf(seed, 404), 0.7f, 0.95f);
  switch (std::clamp(look.brows, 0, 3)) {
    case 0: b.arch *= 0.40f; break;                                // straight
    case 1: b.out += 0.0035f; break;                               // long
    case 2: b.arch *= 1.35f, b.thick *= 0.92f, b.peak = 0.62f; break;  // arched
    default: b.thick *= 1.42f, b.in -= 0.0012f, b.dense = 0.94f; break;  // thick
  }
  return b;
}

// How much of a brow is at a place (0..1), the hairs of it apart.
float browAt(const Brow& b, Vector3 p, float eyeY, uint32_t seed) {
  const float x = std::fabs(p.x), t = (x - b.in) / (b.out - b.in);
  if (t < -0.12f || t > 1.08f || p.z < 0.05f) return 0.0f;
  // up to the arch, and down to a tail a little under the root
  const float past = std::max(0.0f, (t - b.peak) / (1.0f - b.peak));
  const float mid = eyeY + b.height + b.arch * ease(-0.25f, b.peak, t) - (0.85f * b.arch + 0.0016f) * std::pow(past, 1.6f);
  const float half = b.thick * mixf(1.0f, 0.36f, ease(0.40f, 1.05f, t));
  // (rounded at both ends)
  const float end = std::max({0.0f, 0.06f - t, (t - 0.96f) * 0.8f}) * (b.out - b.in);
  const float d = std::hypot(p.y - mid, end * 1.6f) / half;
  const float body = 1.0f - ease(0.35f, 1.35f, d);
  if (body <= 0.0f) return 0.0f;
  // the hairs: upright at the root, along the brow towards the tail
  const float lean = mixf(1.05f, 0.30f, ease(0.0f, 0.5f, t));
  const float across = (x * std::sin(lean) - (p.y - mid) * std::cos(lean)) / 0.0010f, along = (x * std::cos(lean) + (p.y - mid) * std::sin(lean)) / 0.0070f;
  const float hair = lines(across, along, seed + (p.x > 0.0f ? 17u : 0u));
  return body * (0.70f + 0.42f * hair) * b.dense * mixf(0.62f, 1.0f, ease(-0.08f, 0.30f, t));
}

}  // namespace

Rgb skinInLight(int tone) {
  const Rgb c = skinTone(tone);
  const float k = mixf(1.0f, 0.80f, ease(0.25f, 0.90f, bright(rgb(c))));
  const float warm = ease(0.55f, 0.95f, bright(rgb(c)));  // (and the light of the sky takes the warmth of a fair one)
  auto part = [k](unsigned char v, float w) { return static_cast<unsigned char>(std::lround(static_cast<float>(v) * k * w)); };
  return {part(c.r, 1.0f), part(c.g, 1.0f - 0.045f * warm), part(c.b, 1.0f - 0.10f * warm)};
}

Image paintHead(const Appearance& look, const Physique& body, uint32_t seed, int side, const std::string& savesRoot) {
  side = std::clamp(side, 32, 1024);
  Image img = GenImageColor(2 * side, side, Color{128, 96, 80, 255});
  auto* px = static_cast<Color*>(img.data);
  const Vector3 skin = rgb(skinInLight(look.skin));
  const Asset* file = asset();
  if (!file) return img;
  const Asset& a = *file;

  const float light = bright(skin), dark = 1.0f - ease(0.28f, 0.62f, light);  // 1: the darkest skins
  const Vector3 hair = rgb(look.hairColor), beard = rgb(look.beardColor);
  const Vector3 browColor = mixc(hair, {0.10f, 0.07f, 0.05f}, bright(hair) > 0.45f ? 0.42f : 0.25f);
  // the blood under the skin; the lips
  const Vector3 flushed = times(skin, mixc({1.10f, 0.84f, 0.82f}, {1.04f, 0.88f, 0.86f}, dark));
  const float rosy = std::max(0.2f, 0.75f + 0.30f * normalOf(seed, 411));
  Vector3 lip = mixc(mixc(skin, {0.70f, 0.36f, 0.34f}, 0.34f), times(skin, {0.95f, 0.78f, 0.78f}), dark);
  lip = mixc(lip, times(lip, {0.95f, 0.87f, 0.87f}), 0.5f + 0.3f * normalOf(seed, 412));
  const Brow brow = browOf(look, seed);
  const float years = static_cast<float>(body.age), old = ease(26.0f, 62.0f, years);
  const float crease = 0.13f * (1.0f + 1.1f * old) * (1.0f - 0.25f * dark);
  const float tired = std::max(0.0f, 0.030f + 0.012f * normalOf(seed, 413) + 0.045f * old);
  // what shows of a shaved beard; the stubble; a beard under its hair
  const float dark_ = 1.0f - ease(0.25f, 0.60f, bright(beard));
  float shaven = (0.05f + 0.16f * evenOf(seed, 414)) * ease(17.0f, 23.0f, years) * dark_ * (1.0f - 0.6f * dark);
  float beardDense = 0.0f;
  switch (look.beard) {
    case BeardStyle::None: break;
    case BeardStyle::Stubble: beardDense = 0.58f + 0.16f * (evenOf(seed, 415) - 0.5f), shaven = 0.0f; break;
    default: beardDense = 0.95f; break;
  }
  if (look.beard == BeardStyle::Stubble) beardDense *= mixf(1.0f, 0.38f, ease(0.35f, 0.75f, bright(beard)));  // (a fair one hardly shows)
  const bool freckled = look.skin <= 3 && evenOf(seed, 416) < (hair.x > hair.z * 1.9f && bright(hair) > 0.22f ? 0.6f : 0.10f);
  // the hair where it meets the skin
  float hairDense = 1.0f;
  if (look.hair == HairStyle::Buzz) hairDense = 0.80f;
  if (look.hair == HairStyle::Bald) hairDense = std::max(0.0f, 0.34f * evenOf(seed, 417) - 0.06f) * (1.0f - ease(0.3f, 0.7f, bright(hair)));
  const bool faded = fadedSides(seed, look.hair);
  // (between the ends of fair hair cut to millimetres the skin shows, in their shade)
  const float fair = ease(0.24f, 0.56f, bright(hair));
  const Vector3 croppedHair = mixc(hair, mixc(Vector3Scale(skin, 0.74f), Vector3Scale(hair, 0.90f), 0.50f), fair);
  const Hairline hairline = hairlineOf(seed, body.age);
  const std::vector<Color> face = photo(look, savesRoot, side);

  std::vector<const HairLayer*> layers;
  for (const HairLayer& l : look.hairLayers)
    if (l.visible && l.mask.size() == static_cast<size_t>(kHairMaskW) * kHairMaskH) layers.push_back(&l);

  const float inv = 1.0f / static_cast<float>(side);
  const float mapScale = static_cast<float>(a.mapSide) * inv;
  // (the rows of the window of the face, then those of the whole head)
  inParallel(2 * side, [&](int first, int last) {
    for (int row = first; row < last; ++row) {
      const int h = row / side, y = row % side;
      const std::vector<Vector3>& where = h ? a.headPos : a.facePos;
      for (int x = 0; x < side; ++x) {
        const float fx = (static_cast<float>(x) + 0.5f) * inv, fy = (static_cast<float>(y) + 0.5f) * inv;
        // u, v of the head and the place in the window of the face
        const Vector2 uv = h ? Vector2{fx, 1.0f - fy} : Vector2{(fx - 0.5f) * 0.36f + 0.5f, 0.12f + (1.0f - fy) * 0.66f};
        const Vector2 w = h ? windowOf(uv) : Vector2{fx, fy};
        const bool window = w.x > 0.0f && w.x < 1.0f && w.y > 0.0f && w.y < 1.0f;
        // the place on the head
        const float mx = static_cast<float>(x) * mapScale + 0.5f * (mapScale - 1.0f), my = static_cast<float>(y) * mapScale + 0.5f * (mapScale - 1.0f);
        const int m0 = std::clamp(static_cast<int>(std::floor(mx)), 0, a.mapSide - 1), n0 = std::clamp(static_cast<int>(std::floor(my)), 0, a.mapSide - 1);
        const int m1 = std::min(m0 + 1, a.mapSide - 1), n1 = std::min(n0 + 1, a.mapSide - 1);
        const float tx = std::clamp(mx - static_cast<float>(m0), 0.0f, 1.0f), ty = std::clamp(my - static_cast<float>(n0), 0.0f, 1.0f);
        auto at = [&](int i, int j) { return where[static_cast<size_t>(j) * static_cast<size_t>(a.mapSide) + static_cast<size_t>(i)]; };
        const Vector3 p = Vector3Lerp(Vector3Lerp(at(m0, n0), at(m1, n0), tx), Vector3Lerp(at(m0, n1), at(m1, n1), tx), ty);
        const float ear = headField(a, 1, uv), ax = std::fabs(p.x);

        // --- the skin
        Vector3 c = skin;
        auto spot = [&](float cx, float cy, float cz, float r) {
          const float dx = ax - cx, dy = p.y - cy, dz = p.z - cz;
          return std::exp(-(dx * dx + dy * dy + dz * dz) / (r * r));
        };
        const float blood = rosy * (0.40f * spot(0.044f, a.eye.y - 0.036f, 0.100f, 0.032f) + 0.38f * spot(0.0f, a.eye.y - 0.040f, 0.150f, 0.014f) +
                                    0.16f * spot(0.0f, a.eye.y - 0.098f, 0.135f, 0.018f)) + 0.45f * ear;
        c = mixc(c, flushed, std::clamp(blood, 0.0f, 1.0f));
        c = Vector3Scale(c, 1.0f + 0.022f * noiseAt(p, 0.014f, seed) + 0.012f * noiseAt(p, 0.0045f, seed + 3) + 0.030f * (grain(x + h * side, y, 911u) - 0.5f));
        c = mixc(c, times(c, {0.90f, 0.84f, 0.86f}), std::clamp((tired / 0.10f) * spot(0.031f, a.eye.y - 0.0165f, 0.112f, 0.0115f), 0.0f, 0.9f));
        if (freckled) {
          const float where = spot(0.026f, a.eye.y - 0.028f, 0.112f, 0.042f);
          if (where > 0.03f) c = mixc(c, times(skin, {0.80f, 0.66f, 0.54f}), 0.62f * std::sqrt(where) * spots((uv.x - 0.5f) * 185.0f, p.y / 0.0030f, 0.75f * where, seed + 9));
        }
        float hairy = 0.0f;
        if (window) {
          const float fold = faceField(a, 2, w) * 2.0f - 1.0f;
          c = Vector3Scale(c, 1.0f - (fold > 0.0f ? crease : 0.35f * crease) * fold);
          // the edge of the lids, with the lashes on the upper one
          const float lid = faceField(a, 1, w), upper = ease(-0.0025f, 0.0025f, p.y - a.eye.y);
          c = Vector3Scale(c, 1.0f - 0.10f * lid);
          c = mixc(c, mixc({0.09f, 0.06f, 0.05f}, browColor, 0.3f), ease(0.72f, 0.96f, lid) * mixf(0.28f, 0.80f, upper));
          // the lips
          const float l = ease(0.44f, 0.60f, faceField(a, 0, w));
          if (l > 0.0f) {
            Vector3 q = Vector3Scale(lip, p.y > a.eye.y - 0.0735f ? 0.90f : 1.03f);
            q = Vector3Scale(q, 0.94f + 0.12f * lines(p.x / 0.0014f, p.y / 0.012f, seed + 21));
            c = mixc(c, q, l * 0.92f);
            hairy = -l;
          }
        }
        if (hairy >= 0.0f) {
          // the beard: a shade of all its hairs, and the ends of them (a
          // stubble) or the hairs lying over each other (a beard)
          const float in = beardStyleDepth(a, look.beard, p, beardDepth(a, uv));
          if (in > -0.004f && (shaven > 0.0f || beardDense > 0.0f)) {
            const float dots = grain(x + h * side, y, seed + 31u);
            const float some = ease(-0.0030f, 0.0100f, in + 0.0035f * (dots - 0.5f) + 0.0020f * noiseAt(p, 0.007f, seed + 32u));
            if (shaven > 0.0f) c = mixc(c, mixc(times(c, {0.80f, 0.84f, 0.90f}), beard, 0.35f), shaven * some * (0.8f + 0.4f * dots));
            if (look.beard == BeardStyle::Stubble) {
              c = mixc(c, times(beard, mixc({1, 1, 1}, skin, 0.35f)), beardDense * some * (0.72f + 0.56f * dots));
            } else if (beardDense > 0.0f && some > 0.0f) {
              const float strand = lines((std::fabs(p.x) - p.z) / 0.0014f, p.y / 0.0060f, seed + 33u);
              const float alpha = std::clamp(some * (0.80f + 0.45f * strand), 0.0f, 1.0f) * beardDense;
              c = mixc(c, Vector3Scale(beard, 0.88f + 0.22f * strand), alpha);
              hairy = std::max(hairy, alpha);
            }
          }
          // the hair of the head
          float into = (headField(a, 0, uv) - 0.5f) * 0.048f - hairline.at(p);
          if (hairDense > 0.0f && into > -0.006f && ear < 0.5f) {
            const float around = std::atan2(p.x, p.z - 0.01f), down = std::sqrt(p.x * p.x + p.z * p.z);
            float dense = hairDense, cropped = look.hair == HairStyle::Buzz || look.hair == HairStyle::Bald ? 1.0f : 0.0f;  // (to a few millimetres)
            if (look.hair == HairStyle::Mohawk) {
              const float crest = std::exp(-(p.x * p.x) / (0.022f * 0.022f));
              dense *= mixf(0.42f, 1.0f, crest), cropped = 1.0f - crest;
            } else if (faded) {
              const float up = ease(1.648f, 1.716f, p.y + 0.015f * ease(0.03f, 0.09f, p.z));
              dense *= mixf(0.36f, 1.0f, up), cropped = std::max(cropped, 1.0f - up);
            }
            // long hair lies in locks and strands, cropped hair is a velvet of its ends
            const float dots = 0.25f + 0.55f * grain(x + h * side, y, seed + 43u);
            const float lock = mixf(lines(around * 30.0f, (1.80f - p.y + down) / 0.030f, seed + 41), 0.5f, cropped);
            const float fine = mixf(lines(around * 95.0f, (1.80f - p.y + down) / 0.022f, seed + 42), dots, cropped);
            const float thin = fair * cropped;
            const float some2 = ease(-0.0030f, mixf(0.0040f, 0.0070f, cropped) + 0.0060f * thin, into + 0.0050f * (fine - 0.5f));
            const float much = dense * some2;
            const float alpha = std::clamp(ease(1.0f - much - 0.45f, 1.0f - much + 0.30f, 0.25f + 0.75f * fine) * std::min(1.0f, much * 1.2f), 0.0f, 1.0f);
            const float shade = (0.88f + 0.16f * lock) * mixf(0.92f + 0.14f * fine, 0.86f + 0.30f * fine, thin);
            c = mixc(c, Vector3Scale(mixc(hair, croppedHair, cropped), shade), alpha);
            hairy = std::max(hairy, alpha * (look.hair == HairStyle::Bald ? 0.0f : 1.0f));
          }
        }
        if (face.empty()) {
          const float b = browAt(brow, p, a.eye.y, seed + 51);
          if (b > 0.0f) c = mixc(c, browColor, b), hairy = std::max(hairy, 0.6f * b);
        } else if (window) {
          const int fxi = std::clamp(static_cast<int>(w.x * static_cast<float>(side)), 0, side - 1), fyi = std::clamp(static_cast<int>(w.y * static_cast<float>(side)), 0, side - 1);
          const Color q = face[static_cast<size_t>(fyi) * static_cast<size_t>(side) + static_cast<size_t>(fxi)];
          const float k = q.a / 255.0f;
          c = mixc(c, {q.r / 255.0f, q.g / 255.0f, q.b / 255.0f}, k);
          hairy *= 1.0f - k;
        }
        // what was painted in the hair editor
        if (!layers.empty()) {
          const int cx = std::clamp(static_cast<int>(uv.x * kHairMaskW), 0, kHairMaskW - 1), cy = std::clamp(static_cast<int>((1.0f - uv.y) * kHairMaskH), 0, kHairMaskH - 1);
          for (const HairLayer* l : layers) {
            const float k = l->mask[static_cast<size_t>(cy) * kHairMaskW + static_cast<size_t>(cx)] / 255.0f * std::clamp(l->opacity, 0.0f, 1.0f);
            if (k > 0.0f) c = mixc(c, rgb(l->color), k);
          }
        }
        auto byte = [](float v) { return static_cast<unsigned char>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
        px[static_cast<size_t>(y) * static_cast<size_t>(2 * side) + static_cast<size_t>(x + h * side)] = {
            byte(c.x), byte(c.y), byte(c.z), byte(1.0f - std::clamp(hairy, 0.0f, 1.0f))};
      }
    }
  });
  return img;
}

}  // namespace rsf::render::figure
