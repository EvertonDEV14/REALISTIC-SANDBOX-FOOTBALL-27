#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

class KitSelectScreen : public Screen {
 public:
  explicit KitSelectScreen(std::shared_ptr<MatchSetup> m) : m_(std::move(m)) {}
  const char* name() const override { return "qm-kits"; }

  void frame(App& app) override {
    Ui& u = ui();
    const Database& db = app.db();
    const Club* home = db.club(m_->home.clubId);
    const Club* away = db.club(m_->away.clubId);
    widgets::header("Partida Rápida", "Passo 4 de 5  \xE2\x80\xA2  Escolha os uniformes");
    if (!home || !away) {
      app.pop();
      return;
    }
    const Kit& hk = kitOrHome(*home, m_->home.kitId);
    const Kit& ak = kitOrHome(*away, m_->away.kitId);
    // Side figures
    drawFigure(*home, hk, {70, 190, 330, 720}, theme::limeText, "MANDANTE");
    drawFigure(*away, ak, {1520, 190, 330, 720}, theme::lightBlue, "VISITANTE");
    drawPanel(app, 0, *home, hk, ak, {440, 200, 510, 560});
    drawPanel(app, 1, *away, ak, hk, {970, 200, 510, 560});
    // goalkeeper kits (primary or secondary), chosen automatically unless the player picks one
    drawKeeperRow(app, 0, *home, {440, 776, 510, 64});
    drawKeeperRow(app, 1, *away, {970, 776, 510, 64});
    bool clash = kitsClash(hk, ak);
    if (clash) {
      Rectangle warn{440, 856, 1040, 64};
      draw::rounded(warn, 8, Color{90, 20, 34, 230});
      drawIcon(Icon::Warning, {warn.x + 20, warn.y + 16, 32, 32}, theme::danger);
      drawTextBox("Os uniformes estão muito parecidos. Escolha outra combinação para continuar.", {warn.x + 66, warn.y, warn.width - 86, warn.height},
                  ts(Face::BodySemi, 24, theme::text), HAlign::Left, VAlign::Middle, 16);
    }
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.enabled = !clash;
    bo.disabledReason = "Combinação de uniformes bloqueada: as cores estão parecidas demais.";
    if (widgets::flatButton(wid("qm.kits.next"), {860, 936, 200, 56}, "Continuar", bo)) proceed(app);

    widgets::hintBar({{Action::Confirm, side_ == 0 ? "Confirmar mandante" : "Confirmar visitante"},
                      {Action::Back, "Voltar"},
                      {Action::Left, "Trocar uniforme"},
                      {Action::Option, "Uniforme do goleiro"}});
    if (!u.interactive()) return;
    Input& in = u.in();
    TeamSelection& t = side_ == 0 ? m_->home : m_->away;
    const Club& c = side_ == 0 ? *home : *away;
    if (in.pressed(Action::Left)) cycle(db, c, t, -1);
    if (in.pressed(Action::Right)) cycle(db, c, t, +1);
    if (in.pressed(Action::Option)) {
      in.consume(Action::Option);
      cycleKeeper(db, c, t, +1);
    }
    for (Action a : {Action::Left, Action::Right, Action::Up, Action::Down}) in.consume(a);
    if (in.pressed(Action::Confirm)) {
      in.consume(Action::Confirm);
      if (kitsClash(kitOrHome(*home, m_->home.kitId), kitOrHome(*away, m_->away.kitId))) {
        u.cue(Cue::Error);
        app.toast("Uniforme muito parecido com o do adversário. Escolha outro.", ToastKind::Warning);
      } else if (side_ == 0) {
        side_ = 1;
        u.cue(Cue::Confirm);
      } else {
        proceed(app);
      }
    }
    if (in.pressed(Action::Back)) {
      in.consume(Action::Back);
      if (side_ == 1) {
        side_ = 0;
        u.cue(Cue::Back);
      } else {
        app.pop();
      }
    }
  }

 private:
  void cycle(const Database& db, const Club& c, TeamSelection& t, int d) {
    auto kits = selectableKits(c);
    int idx = 0;
    for (size_t i = 0; i < kits.size(); ++i)
      if (kits[i]->id == t.kitId) idx = static_cast<int>(i);
    idx = (idx + d + static_cast<int>(kits.size())) % static_cast<int>(kits.size());
    t.kitId = kits[static_cast<size_t>(idx)]->id;
    refreshKeeperKits(db, *m_);  // the automatic goalkeeper kits follow the outfield kits
    ui().cue(Cue::Navigate);
  }

  void cycleKeeper(const Database& db, const Club& c, TeamSelection& t, int d) {
    auto kits = c.goalkeeperKits();
    if (kits.size() < 2) return;
    int idx = 0;
    for (size_t i = 0; i < kits.size(); ++i)
      if (kits[i]->id == t.keeperKitId) idx = static_cast<int>(i);
    idx = (idx + d + static_cast<int>(kits.size())) % static_cast<int>(kits.size());
    t.keeperKitId = kits[static_cast<size_t>(idx)]->id;
    t.keeperKitChosen = true;
    refreshKeeperKits(db, *m_);  // the other keeper, if automatic, avoids this one
    ui().cue(Cue::Navigate);
  }

  void drawKeeperRow(App& app, int s, const Club& club, Rectangle r) {
    Ui& u = ui();
    const Database& db = app.db();
    const Club* other = db.club(s == 0 ? m_->away.clubId : m_->home.clubId);
    if (!other) return;
    TeamSelection& t = s == 0 ? m_->home : m_->away;
    const TeamSelection& o = s == 0 ? m_->away : m_->home;
    const Kit& gk = keeperKitOr(club, t.keeperKitId);
    auto kits = club.goalkeeperKits();
    int n = static_cast<int>(kits.size()), idx = 0;
    for (int i = 0; i < n; ++i)
      if (kits[static_cast<size_t>(i)]->id == gk.id) idx = i;
    // the keeper must stand out from both outfield kits and from the other keeper
    bool clash = keeperKitClash(gk, kitOrHome(club, t.kitId)) || keeperKitClash(gk, kitOrHome(*other, o.kitId)) ||
                 keeperKitClash(gk, keeperKitOr(*other, o.keeperKitId));
    bool active = side_ == s;
    draw::rect(r, active ? Color{36, 44, 62, 245} : Color{26, 31, 46, 240});
    draw::outline(r, active ? 2.0f : 1.0f, clash ? theme::warning : active ? theme::lime : Color{255, 255, 255, 26});
    drawShirt(gk, {r.x + 52, r.y + 6, 52, 52});
    std::string head = std::string("GOLEIRO") + (clash ? "  ·  CORES PARECIDAS" : t.keeperKitChosen ? "" : "  ·  AUTOMÁTICO");
    drawTextBox(head, {r.x + 118, r.y + 4, r.width - 176, 24}, ts(Face::Label, 18, clash ? theme::warning : theme::textMuted), HAlign::Left);
    std::string name = (gk.name.empty() ? std::string("Goleiro") : gk.name) + "  ·  " + (idx == 0 ? "principal" : "secundário");
    drawTextBox(name, {r.x + 118, r.y + 28, r.width - 176, 32}, ts(Face::Heading, 24, theme::text), HAlign::Left, VAlign::Middle, 16);
    if (n > 1) {
      drawIcon(Icon::ChevronLeft, {r.x + 10, r.y + 16, 32, 32}, theme::textSoft);
      drawIcon(Icon::ChevronRight, {r.x + r.width - 42, r.y + 16, 32, 32}, theme::textSoft);
    }
    if (!u.interactive() || n < 2) return;
    if (u.clicked(wid("qm.kits.gkprev", s), {r.x, r.y, 50, r.height})) {
      side_ = s;
      cycleKeeper(db, club, t, -1);
    } else if (u.clicked(wid("qm.kits.gk", s), {r.x + 50, r.y, r.width - 50, r.height})) {
      side_ = s;
      cycleKeeper(db, club, t, +1);
    }
  }

  void drawFigure(const Club& club, const Kit& kit, Rectangle r, Color accent, const char* label) {
    drawTextBox(label, {r.x, r.y - 30, r.width, 34}, ts(Face::Heading, 28, accent), HAlign::Center);
    for (int i = 5; i >= 1; --i) draw::circle({r.x + r.width / 2, r.y + r.height * 0.42f}, 60.0f * i, Color{76, 141, 255, 9});
    drawKitFull(kit, {r.x + 20, r.y + 30, r.width - 40, r.height - 170});
    drawClubCrest(club, {r.x + r.width / 2 - 34, r.y + r.height - 126, 68, 68});
    drawTextBox(utf8::upper(club.name), {r.x - 20, r.y + r.height - 52, r.width + 40, 36}, ts(Face::Heading, 28, theme::text), HAlign::Center,
                VAlign::Middle, 18);
  }

  void drawPanel(App& app, int s, const Club& club, const Kit& current, const Kit& opponent, Rectangle r) {
    Ui& u = ui();
    bool active = side_ == s;
    bool clash = kitsClash(current, opponent);
    Color bg = active ? theme::lime : Color{26, 31, 46, 240};
    Color text = active ? theme::textOnLime : theme::text;
    draw::shadow(r, 6, 16, Color{0, 0, 0, 140});
    draw::rect(r, bg);
    if (!active) draw::outline(r, 1.0f, Color{255, 255, 255, 26});
    drawTextBox(utf8::upper(kitTypeLabel(current.type)), {r.x + 20, r.y + 18, r.width - 40, 56}, ts(Face::Display, 50, active ? theme::textOnLime : theme::cyan),
                HAlign::Center);
    auto kits = selectableKits(club);
    int idx = 0;
    for (size_t i = 0; i < kits.size(); ++i)
      if (kits[i]->id == current.id) idx = static_cast<int>(i);
    int n = static_cast<int>(kits.size());
    // Carousel: neighbours small and dimmed, current big.
    if (n > 1) {
      const Kit* prev = kits[static_cast<size_t>((idx - 1 + n) % n)];
      const Kit* next = kits[static_cast<size_t>((idx + 1) % n)];
      drawShirt(*prev, {r.x + 46, r.y + 150, 130, 130});
      if (n > 2) drawShirt(*next, {r.x + r.width - 176, r.y + 150, 130, 130});
      else drawShirt(*prev, {r.x + r.width - 176, r.y + 150, 130, 130});
      draw::rect({r.x + 30, r.y + 130, 170, 170}, active ? Color{225, 242, 92, 140} : Color{26, 31, 46, 150});
      draw::rect({r.x + r.width - 200, r.y + 130, 170, 170}, active ? Color{225, 242, 92, 140} : Color{26, 31, 46, 150});
    }
    drawShirt(current, {r.x + r.width / 2 - 115, r.y + 100, 230, 230});
    Color arrow = active ? theme::textOnLime : theme::textSoft;
    if (n > 1) {
      drawIcon(Icon::ChevronLeft, {r.x + 8, r.y + 196, 36, 36}, arrow);
      drawIcon(Icon::ChevronRight, {r.x + r.width - 44, r.y + 196, 36, 36}, arrow);
    }
    drawTextBox(current.name.empty() ? kitTypeLabel(current.type) : current.name, {r.x + 20, r.y + 350, r.width - 40, 36},
                ts(Face::Heading, 30, text), HAlign::Center, VAlign::Middle, 18);
    drawTextBox(str::fmt("%d de %d", idx + 1, n), {r.x + 20, r.y + 386, r.width - 40, 28}, ts(Face::Label, 22, active ? Color{40, 48, 20, 255} : theme::textMuted),
                HAlign::Center);
    // Dominant colors
    Rgb cols[3] = {current.dominant(), current.accent(), current.shorts};
    float sw = 44, gap = 12, total = 3 * sw + 2 * gap;
    float sx = r.x + (r.width - total) / 2;
    for (int i = 0; i < 3; ++i) {
      Rectangle sq{sx + i * (sw + gap), r.y + 430, sw, sw};
      draw::rounded(sq, 6, theme::fromRgb(cols[i]));
      draw::roundedOutline(sq, 6, 1.5f, active ? Color{10, 15, 31, 120} : Color{255, 255, 255, 60});
    }
    drawTextBox("CORES PREDOMINANTES", {r.x + 20, r.y + 482, r.width - 40, 24}, ts(Face::Label, 19, active ? Color{40, 48, 20, 255} : theme::textMuted),
                HAlign::Center);
    // Status
    Rectangle st{r.x + 40, r.y + r.height - 44, r.width - 80, 32};
    if (clash) {
      widgets::badge(st, "Conflito com o adversário", theme::danger, WHITE);
    } else {
      widgets::badge(st, "Combinação disponível", active ? Color{20, 60, 30, 255} : Color{30, 90, 50, 255}, WHITE);
    }
    if (!active) draw::rect(r, Color{5, 8, 23, 60});

    if (!u.interactive()) return;
    TeamSelection& t = s == 0 ? m_->home : m_->away;
    if (u.clicked(wid("qm.kits.prev", s), {r.x, r.y + 120, 200, 200})) {
      side_ = s;
      cycle(app.db(), club, t, -1);
    } else if (u.clicked(wid("qm.kits.next", s), {r.x + r.width - 200, r.y + 120, 200, 200})) {
      side_ = s;
      cycle(app.db(), club, t, +1);
    } else if (u.clicked(wid("qm.kits.panel", s), r) && side_ != s) {
      side_ = s;
      u.cue(Cue::Navigate);
    }
  }

  void proceed(App& app) {
    const Club* home = app.db().club(m_->home.clubId);
    const Club* away = app.db().club(m_->away.clubId);
    if (!home || !away) return;
    if (kitsClash(kitOrHome(*home, m_->home.kitId), kitOrHome(*away, m_->away.kitId))) {
      ui().cue(Cue::Error);
      app.toast("Uniforme muito parecido com o do adversário. Escolha outro.", ToastKind::Warning);
      return;
    }
    ui().cue(Cue::Confirm);
    app.push(makeLineupScreen(m_));
  }

  std::shared_ptr<MatchSetup> m_;
  int side_ = 0;
};

}  // namespace

std::unique_ptr<Screen> makeKitSelectScreen(std::shared_ptr<MatchSetup> setup) {
  return std::make_unique<KitSelectScreen>(std::move(setup));
}

}  // namespace rsf
