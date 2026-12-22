#include "celebration/ChampionScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "render/PreviewStage.hpp"
#include "rlgl.h"
#include "ui/Widgets.hpp"

namespace rsf {

std::string championHeadline(const std::string& name) {
  const std::string competitionName = str::trim(name);
  // the first word decides the article: "a Copa", "a Liga", "o Campeonato"
  std::string first;
  for (char ch : utf8::fold(competitionName)) {
    if (ch == ' ') {
      if (!first.empty()) break;
      continue;
    }
    first += ch;
  }
  static const char* kFeminine[] = {"copa", "taca", "liga", "supercopa", "recopa", "eurocopa", "premier", "serie", "champions",
                                    "libertadores", "sul-americana", "bundesliga", "eredivisie", "ligue", "superliga", "primeira",
                                    "la", "super", "coppa", "fa"};
  bool feminine = false;
  for (const char* f : kFeminine) feminine = feminine || first == f;
  return std::string("CAMPEÃO ") + (feminine ? "DA " : "DO ") + utf8::upper(competitionName);
}

namespace {

struct Confetti {
  float x, y, vx, vy, rot, spin, flip, flipSpeed, w, h, sway, phase;
  Color color;
};

class ChampionScreen : public Screen {
 public:
  explicit ChampionScreen(ChampionInfo info) : info_(std::move(info)), rng_(hashString(info_.clubId + info_.competitionName)) {}
  const char* name() const override { return "champion"; }
  Backdrop backdrop() const override { return Backdrop::None; }

  void onEnter(App& app) override {
    if (start_ < 0) start_ = app.time();
  }
  void onLeave(App&) override { stage_.shutdown(); }

  void drawWorld(App& app) override {
    stage_.setTrophy(info_.trophy, theme::fromRgb(info_.primary), theme::fromRgb(info_.secondary));
    if (!stage_.hasTrophy()) return;
    const float t = app.time() - std::max(0.0f, start_);
    const float h = stage_.trophyHeight();
    const float size = std::max(h, stage_.trophyRadius() * 2.0f * 1000.0f / 900.0f);
    // it turns slowly; the lights of the studio turn the other way
    const float yaw = 200.0f + t * 20.0f;
    if (stage_.begin(900, 1000, {0, h * 0.5f, 0}, size * 2.05f, yaw, 8.0f, Color{0, 0, 0, 0}, Color{0, 0, 0, 0})) {
      stage_.drawTrophy(0.0f, -t * 0.35f);
      stage_.end();
    }
  }

  void frame(App& app) override {
    Ui& u = ui();
    const float dt = std::min(GetFrameTime(), 0.05f);
    const float t = app.time() - start_;
    const Club* club = app.db().club(info_.clubId);
    const Color clubA = club ? theme::fromRgb(club->primary) : theme::fromRgb(info_.primary);
    const Color clubB = club ? theme::fromRgb(club->secondary) : theme::fromRgb(info_.secondary);

    // ---- the night behind: the club's colour, dark, and moving spotlights ----
    const Color top{static_cast<unsigned char>(clubA.r / 6 + 6), static_cast<unsigned char>(clubA.g / 6 + 8),
                    static_cast<unsigned char>(clubA.b / 6 + 16), 255};
    DrawRectangleGradientV(0, 0, 1920, 1080, top, Color{4, 6, 12, 255});
    spotlights(t);
    const float in = std::clamp(t / 1.2f, 0.0f, 1.0f);
    const float ease = 1.0f - (1.0f - in) * (1.0f - in) * (1.0f - in);
    DrawCircleGradient(960, 470, 430.0f * (0.7f + 0.3f * ease), Color{255, 236, 190, static_cast<unsigned char>(70 * ease)},
                       Color{255, 236, 190, 0});

    // ---- the trophy, rising into place ----
    if (stage_.hasImage()) {
      // above the words: from the top of the screen to y 780
      const float s = 0.86f + 0.14f * ease;
      const float hh = 720 * s, w = hh * 0.9f;
      render::drawStageTexture(stage_.texture(), {960 - w / 2, 420 - hh / 2 + (1.0f - ease) * 80.0f, w, hh},
                               Color{255, 255, 255, static_cast<unsigned char>(255 * ease)});
    }

    // ---- the crest on the left, the campaign on the right ----
    const float slide = (1.0f - ease) * 160.0f;
    if (club) {
      DrawCircleGradient(330, 470, 230, Color{clubA.r, clubA.g, clubA.b, 90}, Color{clubA.r, clubA.g, clubA.b, 0});
      drawClubCrest(*club, {180 - slide, 320, 300, 300});
    }
    if (!info_.lines.empty()) {
      Rectangle box{1420 + slide, 300, 430, 360};
      draw::rounded(box, 12, Color{10, 14, 26, static_cast<unsigned char>(200 * ease)});
      drawTextBox("CAMPANHA", {box.x + 24, box.y + 18, box.width - 48, 34}, ts(Face::Heading, 26, theme::limeText), HAlign::Left);
      float y = box.y + 64;
      const TextStyle st = ts(Face::BodySemi, 22, theme::text);
      for (const std::string& line : info_.lines) {
        const float h = wrappedHeight(line, box.width - 48, st, 1.2f);
        if (y + h > box.y + box.height - 16) break;
        drawWrapped(line, {box.x + 24, y, box.width - 48, h}, st, 1.2f);
        y += h + 14;
      }
    }

    // ---- the words ----
    const float wordsIn = std::clamp((t - 0.5f) / 0.8f, 0.0f, 1.0f);
    const unsigned char a = static_cast<unsigned char>(255 * wordsIn);
    drawTextBox(championHeadline(info_.competitionName), {80, 812, 1760, 64}, ts(Face::Heading, 52, Color{255, 214, 102, a}),
                HAlign::Center, VAlign::Middle, 26);
    drawTextBox(club ? utf8::upper(club->name) : info_.clubId, {80, 872, 1760, 120}, ts(Face::Display, 104, Color{255, 255, 255, a}),
                HAlign::Center, VAlign::Middle, 48);

    // ---- the confetti, in the club's colours ----
    confetti(dt, t, clubA, clubB);

    widgets::hintBar({{Action::Confirm, "Continuar"}});
    if (u.interactive() && t > 0.6f && (u.in().pressed(Action::Confirm) || u.in().pressed(Action::Back))) {
      u.in().consume(Action::Confirm);
      u.in().consume(Action::Back);
      u.cue(Cue::Confirm);
      app.pop();
    }
  }

 private:
  void spotlights(float t) {
    // four beams from above the stands, sweeping slowly
    for (int i = 0; i < 4; ++i) {
      const float baseX = i < 2 ? 160.0f + i * 260.0f : 1760.0f - (i - 2) * 260.0f;
      const float ang = std::sin(t * (0.35f + 0.07f * i) + i * 1.9f) * 0.42f + (i < 2 ? 0.25f : -0.25f);
      const float len = 1250.0f, half = 150.0f;
      const Vector2 o{baseX, -40.0f};
      const Vector2 d{std::sin(ang), std::cos(ang)};
      const Vector2 nrm{d.y, -d.x};
      const Vector2 end{o.x + d.x * len, o.y + d.y * len};
      const Vector2 l{end.x - nrm.x * half, end.y - nrm.y * half}, r{end.x + nrm.x * half, end.y + nrm.y * half};
      rlBegin(RL_TRIANGLES);
      rlColor4ub(255, 246, 220, 46);
      rlVertex2f(o.x, o.y);
      rlColor4ub(255, 246, 220, 0);
      rlVertex2f(l.x, l.y);
      rlVertex2f(r.x, r.y);
      rlEnd();
    }
  }

  void spawn(Color a, Color b, bool burst) {
    const Color gold{255, 206, 84, 255};
    const Color palette[] = {a, b, WHITE, gold, a};
    Confetti c{};
    c.x = static_cast<float>(rng_.uniform() * 1920.0);
    c.y = burst ? static_cast<float>(-rng_.uniform() * 700.0) : -20.0f;
    c.vx = static_cast<float>(rng_.uniform() * 120.0 - 60.0);
    c.vy = static_cast<float>(90.0 + rng_.uniform() * 140.0);
    c.rot = static_cast<float>(rng_.uniform() * 360.0);
    c.spin = static_cast<float>(rng_.uniform() * 360.0 - 180.0);
    c.flip = static_cast<float>(rng_.uniform() * 6.28);
    c.flipSpeed = static_cast<float>(3.0 + rng_.uniform() * 6.0);
    c.w = static_cast<float>(10.0 + rng_.uniform() * 8.0);
    c.h = static_cast<float>(5.0 + rng_.uniform() * 4.0);
    c.sway = static_cast<float>(20.0 + rng_.uniform() * 40.0);
    c.phase = static_cast<float>(rng_.uniform() * 6.28);
    Color col = palette[rng_.range(0, 4)];
    // a very dark club colour would vanish in the night: lift it
    if (col.r + col.g + col.b < 120) col = Color{static_cast<unsigned char>(col.r + 90), static_cast<unsigned char>(col.g + 90),
                                                 static_cast<unsigned char>(col.b + 90), 255};
    c.color = col;
    pieces_.push_back(c);
  }

  void confetti(float dt, float t, Color a, Color b) {
    if (!burst_) {
      burst_ = true;
      for (int i = 0; i < 260; ++i) spawn(a, b, true);
    }
    spawnAcc_ += dt * (t < 6.0f ? 70.0f : 34.0f);
    while (spawnAcc_ >= 1.0f && pieces_.size() < 700) {
      spawnAcc_ -= 1.0f;
      spawn(a, b, false);
    }
    for (Confetti& c : pieces_) {
      c.vy += 30.0f * dt;
      c.vy = std::min(c.vy, 260.0f);
      c.x += (c.vx + std::sin(t * 2.2f + c.phase) * c.sway) * dt;
      c.y += c.vy * dt;
      c.rot += c.spin * dt;
      c.flip += c.flipSpeed * dt;
      // the paper turns over: its width (and its light) follow
      const float face = std::cos(c.flip);
      const float w = c.w * std::max(0.15f, std::fabs(face));
      const float shade = 0.65f + 0.35f * std::fabs(face);
      const Color col{static_cast<unsigned char>(c.color.r * shade), static_cast<unsigned char>(c.color.g * shade),
                      static_cast<unsigned char>(c.color.b * shade), 235};
      DrawRectanglePro({c.x, c.y, w, c.h}, {w / 2, c.h / 2}, c.rot, col);
    }
    pieces_.erase(std::remove_if(pieces_.begin(), pieces_.end(), [](const Confetti& c) { return c.y > 1120.0f; }), pieces_.end());
  }

  ChampionInfo info_;
  Rng rng_;
  float start_ = -1.0f;
  bool burst_ = false;
  float spawnAcc_ = 0.0f;
  std::vector<Confetti> pieces_;
  render::PreviewStage stage_;
};

}  // namespace

std::unique_ptr<Screen> makeChampionScreen(ChampionInfo info) { return std::make_unique<ChampionScreen>(std::move(info)); }

}  // namespace rsf
