#include "players/HairPaint.hpp"

#include <algorithm>
#include <cmath>

namespace rsf::hairpaint {

namespace {
constexpr int W = kHairMaskW, H = kHairMaskH;

void dabOne(std::vector<uint8_t>& m, float x, float y, const Stroke& s) {
  float r = std::max(0.5f, s.radius);
  float hard = std::clamp(s.hardness, 0.0f, 1.0f);
  float strength = std::clamp(s.strength, 0.0f, 1.0f);
  int y0 = std::max(0, static_cast<int>(std::floor(y - r))), y1 = std::min(H - 1, static_cast<int>(std::ceil(y + r)));
  int x0 = static_cast<int>(std::floor(x - r)), x1 = static_cast<int>(std::ceil(x + r));
  for (int cy = y0; cy <= y1; ++cy) {
    for (int cxu = x0; cxu <= x1; ++cxu) {
      float dx = cxu + 0.5f - x, dy = cy + 0.5f - y;
      float d = std::sqrt(dx * dx + dy * dy);
      if (d > r) continue;
      float t = d / r;
      float fall = t <= hard ? 1.0f : 1.0f - (t - hard) / std::max(1e-4f, 1.0f - hard);
      int cx = ((cxu % W) + W) % W;  // around the head
      uint8_t& v = m[static_cast<size_t>(cy) * W + static_cast<size_t>(cx)];
      if (s.tool == Tool::Eraser) {
        auto bound = static_cast<uint8_t>(std::lround(255.0f * (1.0f - fall * strength)));
        v = std::min(v, bound);
      } else {
        auto val = static_cast<uint8_t>(std::lround(255.0f * fall * strength));
        v = std::max(v, val);
      }
    }
  }
}
}  // namespace

void ensureMask(std::vector<uint8_t>& mask) {
  if (mask.size() != static_cast<size_t>(W) * H) mask.assign(static_cast<size_t>(W) * H, 0);
}

void dab(std::vector<uint8_t>& mask, float x, float y, const Stroke& s) {
  ensureMask(mask);
  if (s.tool == Tool::Fill) return;
  dabOne(mask, x, y, s);
  if (s.mirror) dabOne(mask, static_cast<float>(W) - x, y, s);
}

void line(std::vector<uint8_t>& mask, float x0, float y0, float x1, float y1, const Stroke& s) {
  ensureMask(mask);
  if (s.tool == Tool::Fill) return;
  // straight on the flat map (points past its edges wrap around the head)
  float dx = x1 - x0;
  float dy = y1 - y0;
  float len = std::sqrt(dx * dx + dy * dy);
  float step = std::max(0.25f, std::max(0.5f, s.radius) / 3.0f);
  int n = std::max(1, static_cast<int>(std::ceil(len / step)));
  for (int i = 0; i <= n; ++i) {
    float t = static_cast<float>(i) / n;
    dab(mask, x0 + dx * t, y0 + dy * t, s);
  }
}

void fill(std::vector<uint8_t>& mask, int x, int y, uint8_t value, int tolerance, bool mirror) {
  ensureMask(mask);
  auto run = [&](int sx, int sy) {
    if (sy < 0 || sy >= H) return;
    sx = ((sx % W) + W) % W;
    std::vector<uint8_t> before = mask;
    int start = before[static_cast<size_t>(sy) * W + static_cast<size_t>(sx)];
    std::vector<uint8_t> seen(before.size(), 0);
    std::vector<int> stack{sy * W + sx};
    seen[static_cast<size_t>(sy * W + sx)] = 1;
    while (!stack.empty()) {
      int i = stack.back();
      stack.pop_back();
      mask[static_cast<size_t>(i)] = value;
      int cx = i % W, cy = i / W;
      const int nb[4][2] = {{cx - 1, cy}, {cx + 1, cy}, {cx, cy - 1}, {cx, cy + 1}};
      for (const auto& p : nb) {
        if (p[1] < 0 || p[1] >= H) continue;
        int nx = ((p[0] % W) + W) % W;
        int j = p[1] * W + nx;
        if (seen[static_cast<size_t>(j)]) continue;
        if (std::abs(static_cast<int>(before[static_cast<size_t>(j)]) - start) > tolerance) continue;
        seen[static_cast<size_t>(j)] = 1;
        stack.push_back(j);
      }
    }
  };
  run(x, y);
  if (mirror) run(W - 1 - x, y);
}

float coverage(const std::vector<uint8_t>& mask) {
  if (mask.empty()) return 0.0f;
  double sum = 0;
  for (uint8_t v : mask) sum += v;
  return static_cast<float>(sum / (255.0 * static_cast<double>(mask.size())));
}

bool isEmpty(const std::vector<uint8_t>& mask) {
  return std::all_of(mask.begin(), mask.end(), [](uint8_t v) { return v == 0; });
}

}  // namespace rsf::hairpaint
