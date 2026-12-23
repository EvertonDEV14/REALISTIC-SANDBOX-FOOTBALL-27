#include "render/MetalParts.hpp"

#include <algorithm>
#include <cmath>

#include "raymath.h"

namespace rsf::render::metal {

using gfx::MeshBuilder;

void lathe(MeshBuilder& mb, const std::vector<Vector2>& prof, int segs, Color col, Finish f) {
  const size_t n = prof.size();
  if (n < 2) return;
  std::vector<Vector2> nrm(n);
  for (size_t i = 0; i < n; ++i) {
    const Vector2 a = prof[i == 0 ? 0 : i - 1], b = prof[i + 1 < n ? i + 1 : n - 1];
    const Vector2 t{b.x - a.x, b.y - a.y};
    const float len = std::sqrt(t.x * t.x + t.y * t.y);
    nrm[i] = len < 1e-6f ? Vector2{1, 0} : Vector2{t.y / len, -t.x / len};
  }
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (size_t i = 0; i < n; ++i)
    for (int j = 0; j <= segs; ++j) {
      const float a = static_cast<float>(j) / static_cast<float>(segs) * kTau;
      const float c = std::cos(a), s = std::sin(a);
      mb.vertex({prof[i].x * c, prof[i].y, prof[i].x * s}, {nrm[i].x * c, nrm[i].y, nrm[i].x * s},
                {static_cast<float>(j) / static_cast<float>(segs), static_cast<float>(i) / static_cast<float>(n - 1)}, col, uv2(f));
    }
  const int row = segs + 1;
  for (size_t i = 0; i + 1 < n; ++i)
    for (int j = 0; j < segs; ++j) {
      const uint16_t a = static_cast<uint16_t>(base + i * row + j), b = static_cast<uint16_t>(base + (i + 1) * row + j);
      mb.triangle(a, b, static_cast<uint16_t>(b + 1));
      mb.triangle(a, static_cast<uint16_t>(b + 1), static_cast<uint16_t>(a + 1));
    }
}

void disc(MeshBuilder& mb, float r0, float r1, float y, int segs, Color col, Finish f) {
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (int j = 0; j <= segs; ++j) {
    const float a = static_cast<float>(j) / static_cast<float>(segs) * kTau;
    const float c = std::cos(a), s = std::sin(a);
    mb.vertex({r0 * c, y, r0 * s}, {0, 1, 0}, {static_cast<float>(j) / static_cast<float>(segs), 0}, col, uv2(f));
    mb.vertex({r1 * c, y, r1 * s}, {0, 1, 0}, {static_cast<float>(j) / static_cast<float>(segs), 1}, col, uv2(f));
  }
  for (int j = 0; j < segs; ++j) {
    const uint16_t a = static_cast<uint16_t>(base + j * 2);
    mb.triangle(a, static_cast<uint16_t>(a + 3), static_cast<uint16_t>(a + 1));
    mb.triangle(a, static_cast<uint16_t>(a + 2), static_cast<uint16_t>(a + 3));
  }
}

Vector3 bezier(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t) {
  const float u = 1.0f - t;
  const float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
  return {a * p0.x + b * p1.x + c * p2.x + d * p3.x, a * p0.y + b * p1.y + c * p2.y + d * p3.y, a * p0.z + b * p1.z + c * p2.z + d * p3.z};
}

std::vector<Vector3> bezierPath(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, int samples) {
  std::vector<Vector3> out;
  for (int i = 0; i <= samples; ++i) out.push_back(bezier(p0, p1, p2, p3, static_cast<float>(i) / static_cast<float>(samples)));
  return out;
}

std::vector<Vector3> tangents(const std::vector<Vector3>& path) {
  const size_t n = path.size();
  std::vector<Vector3> t(n);
  for (size_t i = 0; i < n; ++i) t[i] = Vector3Normalize(Vector3Subtract(path[std::min(i + 1, n - 1)], path[i == 0 ? 0 : i - 1]));
  return t;
}

void tube(MeshBuilder& mb, const std::vector<Vector3>& path, float radius, int segs, Color col, Finish f) {
  const size_t n = path.size();
  if (n < 2) return;
  const std::vector<Vector3> t = tangents(path);
  Vector3 up = std::fabs(t[0].y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
  Vector3 nrm = Vector3Normalize(Vector3Subtract(up, Vector3Scale(t[0], Vector3DotProduct(up, t[0]))));
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (size_t i = 0; i < n; ++i) {
    nrm = Vector3Normalize(Vector3Subtract(nrm, Vector3Scale(t[i], Vector3DotProduct(nrm, t[i]))));
    const Vector3 bin = Vector3CrossProduct(t[i], nrm);
    for (int j = 0; j <= segs; ++j) {
      const float a = static_cast<float>(j) / static_cast<float>(segs) * kTau;
      const Vector3 d = Vector3Add(Vector3Scale(nrm, std::cos(a)), Vector3Scale(bin, std::sin(a)));
      mb.vertex(Vector3Add(path[i], Vector3Scale(d, radius)), d, {static_cast<float>(j) / static_cast<float>(segs), 0}, col, uv2(f));
    }
  }
  const int row = segs + 1;
  for (size_t i = 0; i + 1 < n; ++i)
    for (int j = 0; j < segs; ++j) {
      const uint16_t a = static_cast<uint16_t>(base + i * row + j), b = static_cast<uint16_t>(base + (i + 1) * row + j);
      mb.triangle(a, static_cast<uint16_t>(b + 1), b);
      mb.triangle(a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(b + 1));
    }
}

void torus(MeshBuilder& mb, Vector3 center, Vector3 axis, float ringR, float tubeR, int segU, int segV, Color col, Finish f) {
  axis = Vector3Normalize(axis);
  const Vector3 helper = std::fabs(axis.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
  const Vector3 e1 = Vector3Normalize(Vector3CrossProduct(axis, helper));
  const Vector3 e2 = Vector3CrossProduct(axis, e1);
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (int i = 0; i <= segU; ++i) {
    const float u = static_cast<float>(i) / static_cast<float>(segU) * kTau;
    const Vector3 d = Vector3Add(Vector3Scale(e1, std::cos(u)), Vector3Scale(e2, std::sin(u)));
    const Vector3 c = Vector3Add(center, Vector3Scale(d, ringR));
    for (int j = 0; j <= segV; ++j) {
      const float v = static_cast<float>(j) / static_cast<float>(segV) * kTau;
      const Vector3 nrm = Vector3Add(Vector3Scale(d, std::cos(v)), Vector3Scale(axis, std::sin(v)));
      mb.vertex(Vector3Add(c, Vector3Scale(nrm, tubeR)), nrm, {static_cast<float>(i) / static_cast<float>(segU), 0}, col, uv2(f));
    }
  }
  const int row = segV + 1;
  for (int i = 0; i < segU; ++i)
    for (int j = 0; j < segV; ++j) {
      const uint16_t a = static_cast<uint16_t>(base + i * row + j), b = static_cast<uint16_t>(base + (i + 1) * row + j);
      mb.triangle(a, b, static_cast<uint16_t>(b + 1));
      mb.triangle(a, static_cast<uint16_t>(b + 1), static_cast<uint16_t>(a + 1));
    }
}

void strip(MeshBuilder& mb, const std::vector<Vector3>& path, Vector3 side, float width, Color col, Finish f) {
  strip(mb, path, std::vector<Vector3>(path.size(), side), width, col, f);
}

void strip(MeshBuilder& mb, const std::vector<Vector3>& path, const std::vector<Vector3>& sides, float width, Color col, Finish f) {
  const size_t n = path.size();
  if (n < 2 || sides.size() < n) return;
  const std::vector<Vector3> t = tangents(path);
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (size_t i = 0; i < n; ++i) {
    const Vector3 s = Vector3Normalize(Vector3Subtract(sides[i], Vector3Scale(t[i], Vector3DotProduct(sides[i], t[i]))));
    const Vector3 nrm = Vector3Normalize(Vector3CrossProduct(s, t[i]));
    // the end cut in a V
    const float tail = i + 1 == n ? width * 0.45f : 0.0f;
    mb.vertex(Vector3Add(path[i], Vector3Scale(s, -width * 0.5f)), nrm, {0, 0}, col, uv2(f));
    mb.vertex(Vector3Add(path[i], Vector3Scale(s, width * 0.5f)), nrm, {1, 0}, col, uv2(f));
    if (tail > 0) {
      // the middle of the last edge goes up: a swallow-tail
      const Vector3 mid = Vector3Subtract(path[i], Vector3Scale(t[i], tail));
      mb.vertex(mid, nrm, {0.5f, 0}, col, uv2(f));
    }
  }
  for (size_t i = 0; i + 1 < n; ++i) {
    const uint16_t a = static_cast<uint16_t>(base + i * 2);
    if (i + 2 == n) {
      // the last quad split around the notch
      const uint16_t l0 = a, r0 = static_cast<uint16_t>(a + 1), l1 = static_cast<uint16_t>(a + 2), r1 = static_cast<uint16_t>(a + 3),
                     m = static_cast<uint16_t>(a + 4);
      mb.triangle(l0, l1, m);
      mb.triangle(l0, m, r0);
      mb.triangle(r0, m, r1);
    } else {
      mb.triangle(a, static_cast<uint16_t>(a + 2), static_cast<uint16_t>(a + 3));
      mb.triangle(a, static_cast<uint16_t>(a + 3), static_cast<uint16_t>(a + 1));
    }
  }
}

}  // namespace rsf::render::metal
