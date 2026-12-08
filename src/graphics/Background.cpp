#include "graphics/Background.hpp"

#include <cmath>

#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Theme.hpp"
#include "rlgl.h"

namespace rsf {

namespace {

void vertex(Vector2 p, Color c) {
  rlColor4ub(c.r, c.g, c.b, c.a);
  rlVertex2f(p.x, p.y);
}

// Triangles and quads with one color per vertex (smooth light falloff).
void gradientTri(Vector2 a, Vector2 b, Vector2 c, Color ca, Color cb, Color cc) {
  rlBegin(RL_TRIANGLES);
  vertex(a, ca);
  vertex(b, cb);
  vertex(c, cc);
  rlEnd();
}

void gradientQuad(Vector2 a, Vector2 b, Vector2 c, Vector2 d, Color ca, Color cb, Color cc, Color cd) {
  gradientTri(a, b, c, ca, cb, cc);
  gradientTri(a, c, d, ca, cc, cd);
}

// Smooth radial light (center color fading to transparent).
void radial(Vector2 c, float radius, Color inner) {
  Color outer = inner;
  outer.a = 0;
  const int seg = 72;
  rlBegin(RL_TRIANGLES);
  for (int i = 0; i < seg; ++i) {
    float a0 = 2.0f * PI * i / seg, a1 = 2.0f * PI * (i + 1) / seg;
    vertex(c, inner);
    vertex({c.x + std::cos(a0) * radius, c.y + std::sin(a0) * radius}, outer);
    vertex({c.x + std::cos(a1) * radius, c.y + std::sin(a1) * radius}, outer);
  }
  rlEnd();
}

// Stadium spotlight: halo, bright core and a soft beam towards the floor.
void spotlight(Vector2 p, float size, float strength, float beamAngleDeg, float beamLength) {
  radial(p, size * 9.0f, theme::withAlpha(theme::glowBlue, 0.22f * strength));
  radial(p, size * 3.5f, theme::withAlpha(theme::glowBright, 0.45f * strength));
  radial(p, size * 1.2f, theme::withAlpha(Color{200, 225, 255, 255}, 0.9f * strength));
  radial(p, size * 0.45f, theme::withAlpha(WHITE, strength));
  float a = beamAngleDeg * DEG2RAD;
  Vector2 dir{std::cos(a), std::sin(a)};
  Vector2 nrm{-dir.y, dir.x};
  Vector2 end{p.x + dir.x * beamLength, p.y + dir.y * beamLength};
  float spread = beamLength * 0.28f;
  Color top = theme::withAlpha(theme::glowBright, 0.10f * strength);
  Color bottom = theme::withAlpha(theme::glowBlue, 0.0f);
  gradientTri(p, {end.x + nrm.x * spread, end.y + nrm.y * spread}, {end.x - nrm.x * spread, end.y - nrm.y * spread}, top, bottom, bottom);
}

}  // namespace

void drawBackdrop(Backdrop style, float time, bool animate, const Texture2D* image) {
  if (style == Backdrop::None) return;
  Rectangle v = canvas::visibleArea();
  float t = animate ? time : 0.0f;
  draw::gradientV(v, theme::bgNavy, theme::bgDeep);
  if (image && image->id) {
    draw::textureFit(*image, v, WHITE, true);
    draw::gradientV(v, Color{5, 8, 23, 170}, Color{5, 8, 23, 235});
  }
  float k = style == Backdrop::Menu ? 1.0f : style == Backdrop::Hub ? 0.75f : 0.55f;
  float right = v.x + v.width, bottom = v.y + v.height;

  // Wide ambient light from the upper right and the lower left.
  radial({right - 420.0f, v.y + 140.0f}, 1300.0f, theme::withAlpha(theme::glowDeep, 0.55f * k));
  radial({v.x + 160.0f, bottom - 120.0f}, 900.0f, theme::withAlpha(theme::glowDeep, 0.35f * k));
  radial({v.x + v.width * 0.5f, v.y + v.height * 0.55f}, 760.0f, theme::withAlpha(theme::glowBlue, 0.10f * k));

  // Spotlights (slow breathing)
  float breathe = 0.9f + 0.1f * std::sin(t * 0.8f);
  spotlight({right - 330.0f, v.y + 70.0f}, 20.0f, 1.0f * k * breathe, 118.0f, 900.0f);
  spotlight({right - 760.0f, v.y + 190.0f}, 9.0f, 0.55f * k, 110.0f, 600.0f);
  spotlight({v.x + 40.0f, v.y + 330.0f}, 14.0f, 0.45f * k, 70.0f, 700.0f);

  // Floor: luminous angular shards in perspective (the RSF27 "pitch light").
  float floorY = v.y + v.height * 0.80f;
  radial({v.x + v.width * 0.62f, floorY + 60.0f}, 900.0f, theme::withAlpha(theme::glowBlue, 0.18f * k));
  for (int i = 0; i < 9; ++i) {
    float drift = std::fmod(t * 14.0f + i * 260.0f, v.width + 700.0f) - 350.0f;
    float x = v.x + drift;
    float w = 120.0f + (i % 3) * 70.0f;
    float y0 = floorY + (i % 4) * 34.0f;
    float y1 = std::min(bottom + 20.0f, y0 + 90.0f + (i % 3) * 40.0f);
    float lean = 160.0f;
    Color bright = theme::withAlpha(i % 2 ? theme::glowBright : theme::glowBlue, (0.26f + 0.08f * (i % 3)) * k);
    Color fade = theme::withAlpha(theme::glowBlue, 0.02f);
    gradientQuad({x, y0}, {x + w, y0}, {x + w - lean, y1}, {x - lean, y1}, bright, fade, fade, bright);
  }
  draw::gradientV({v.x, floorY - 160.0f, v.width, 160.0f}, Color{47, 107, 255, 0}, Color{47, 107, 255, static_cast<unsigned char>(22 * k)});
  draw::glowLine({v.x, floorY}, {right, floorY}, 1.0f, theme::withAlpha(theme::glowBright, 0.18f * k), 0.5f);

  // Geometric luminous lines
  for (int i = 0; i < 4; ++i) {
    float off = i * 520.0f + std::sin(t * 0.15f + i) * 24.0f;
    Vector2 a{v.x + off - 260.0f, bottom};
    Vector2 b{v.x + off + 760.0f, v.y - 40.0f};
    draw::glowLine(a, b, 1.2f, theme::withAlpha(theme::glowBright, (i % 2 ? 0.07f : 0.12f) * k), 0.6f);
  }

  // Dust in the light
  if (style != Backdrop::Calm) {
    for (int i = 0; i < 28; ++i) {
      float seed = i * 12.9898f;
      float px = v.x + std::fmod(std::fabs(std::sin(seed) * 43758.5453f), 1.0f) * v.width;
      float speed = 5.0f + std::fmod(seed, 7.0f);
      float py = bottom - std::fmod(t * speed + i * 97.0f, v.height + 40.0f);
      float a = 0.12f + 0.2f * std::fabs(std::sin(t * 0.6f + i));
      radial({px, py}, 3.0f + std::fmod(seed, 2.0f), theme::withAlpha(theme::lightBlue, a * k));
    }
  }
  // Vignette for readability
  draw::gradientV({v.x, bottom - 260.0f, v.width, 260.0f}, Color{5, 8, 23, 0}, Color{5, 8, 23, 170});
}

}  // namespace rsf
