#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

class LeagueSelectScreen : public Screen {
 public:
  const char* name() const override { return "qm-league"; }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Partida Rápida", "Passo 1 de 5  \xE2\x80\xA2  Escolha a liga");
    const Database& db = app.db();
    std::vector<std::string> ids;
    for (const auto& l : db.leagues()) ids.push_back(l.id);
    ids.push_back(kCustomCollection);
    int n = static_cast<int>(ids.size());
    float gap = 28;
    float w = std::min(430.0f, (1920 - 2 * theme::margin - (n - 1) * gap) / n);
    float total = n * w + (n - 1) * gap;
    float x0 = (1920 - total) / 2;
    int chosen = -1;
    for (int i = 0; i < n; ++i) {
      Rectangle r{x0 + i * (w + gap), 230, w, 620};
      WidgetId id = wid("qm.league", i);
      if (i == 0) u.setDefaultFocus(id);
      bool custom = ids[static_cast<size_t>(i)] == kCustomCollection;
      bool enabled = !custom || !db.customClubs().empty();
      bool focused = u.focusable(id, r);
      if (u.activated(id, r)) {
        if (enabled) {
          u.cue(Cue::Confirm);
          chosen = i;
        } else {
          u.cue(Cue::Error);
          app.toast("Nenhum clube criado ainda. Crie um em Personalização > Criar clube.", ToastKind::Warning);
        }
      }
      if (custom) drawCustomCard(db, r, focused, enabled);
      else drawLeagueCard(db, *db.league(ids[static_cast<size_t>(i)]), r, focused);
    }
    drawWrapped("Os clubes de cada lado podem ser trocados de liga de forma independente na próxima tela.", {x0, 880, total, 40},
                ts(Face::Body, 24, theme::textMuted), 1.3f, HAlign::Center);
    widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::Back, "Voltar"}});
    if (chosen >= 0) {
      auto setup = std::make_shared<MatchSetup>();
      setup->collection = ids[static_cast<size_t>(chosen)];
      auto clubs = clubsInCollection(db, setup->collection);
      setup->home.collection = setup->away.collection = setup->collection;
      if (!clubs.empty()) {
        setup->home.clubId = clubs[0]->id;
        setup->away.clubId = clubs[clubs.size() > 1 ? 1 : 0]->id;
      }
      app.push(makeTeamSelectScreen(setup));
    }
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  static void cardBase(Rectangle r, bool focused) {
    Rectangle b = r;
    if (focused) {
      draw::shadow(b, 8, 22, Color{225, 242, 92, 60});
      draw::rounded(b, 8, theme::lime);
    } else {
      draw::shadow(b, 8, 16, Color{0, 0, 0, 150});
      draw::rounded(b, 8, Color{26, 31, 46, 240});
      draw::gradientV({b.x + 1, b.y + 1, b.width - 2, 200}, Color{255, 255, 255, 14}, Color{255, 255, 255, 0});
      draw::roundedOutline(b, 8, 1.0f, Color{255, 255, 255, 26});
    }
  }

  void drawLeagueCard(const Database& db, const League& l, Rectangle r, bool focused) {
    cardBase(r, focused);
    Color text = focused ? theme::textOnLime : theme::text;
    Color soft = focused ? Color{40, 48, 20, 255} : theme::textSoft;
    float bs = 190;
    Rectangle badge{r.x + (r.width - bs) / 2, r.y + 40, bs, bs};
    draw::circle({badge.x + bs / 2, badge.y + bs / 2}, bs * 0.56f, focused ? Color{255, 255, 255, 120} : Color{255, 255, 255, 14});
    drawLeagueBadge(l.shortName, theme::fromRgb(l.primary), theme::fromRgb(l.secondary), l.logoImage, badge);
    float y = badge.y + bs + 30;
    drawTextBox(utf8::upper(l.shortName.empty() ? l.name : l.shortName), {r.x + 20, y, r.width - 40, 54},
                ts(Face::Display, 50, text), HAlign::Center, VAlign::Middle, 30);
    y += 56;
    std::string sub = l.name != l.shortName ? l.name : str::fmt("%dª divisão", l.tier);
    drawTextBox(sub, {r.x + 20, y, r.width - 40, 30}, ts(Face::BodyMedium, 22, soft), HAlign::Center, VAlign::Middle, 16);
    y += 44;
    const Country* c = db.country(l.country);
    float fw = 54, fh = 36;
    std::string cn = c ? c->name : l.country;
    float tw = textWidth(cn, ts(Face::Heading, 26, text));
    float fx = r.x + (r.width - fw - 12 - tw) / 2;
    drawFlag(c, {fx, y, fw, fh});
    drawTextBox(cn, {fx + fw + 12, y, tw + 4, fh}, ts(Face::Heading, 26, text), HAlign::Left);
    y += 56;
    draw::rect({r.x + 40, y, r.width - 80, 1}, focused ? Color{10, 15, 31, 60} : Color{255, 255, 255, 30});
    y += 16;
    auto line = [&](const std::string& k, const std::string& v) {
      drawTextBox(utf8::upper(k), {r.x + 34, y, r.width * 0.45f, 30}, ts(Face::Label, 21, soft), HAlign::Left);
      drawTextBox(v, {r.x + r.width * 0.4f, y, r.width * 0.6f - 34, 30}, ts(Face::BodySemi, 22, text), HAlign::Right, VAlign::Middle, 15);
      y += 36;
    };
    line("Temporada", l.season);
    line("Clubes", std::to_string(l.clubs.size()));
    if (l.seasonStart && l.seasonEnd) line("Período", l.seasonStart->br() + " a " + l.seasonEnd->br());
    if (!l.promoted.empty()) {
      std::vector<std::string> names;
      for (const auto& id : l.promoted)
        if (const Club* cl = db.club(id)) names.push_back(cl->name);
      drawTextBox("PROMOVIDOS", {r.x + 34, y, r.width - 68, 26}, ts(Face::Label, 21, soft), HAlign::Left);
      y += 28;
      drawWrapped(str::join(names, ", "), {r.x + 34, y, r.width - 68, 56}, ts(Face::Body, 21, text), 1.25f);
    }
  }

  void drawCustomCard(const Database& db, Rectangle r, bool focused, bool enabled) {
    cardBase(r, focused && enabled);
    if (focused && !enabled) draw::roundedOutline(r, 8, 2.0f, theme::panelBorder);
    Color text = focused && enabled ? theme::textOnLime : (enabled ? theme::text : theme::textDisabled);
    Color soft = focused && enabled ? Color{40, 48, 20, 255} : theme::textMuted;
    float bs = 150;
    drawIcon(enabled ? Icon::Users : Icon::Lock, {r.x + (r.width - bs) / 2, r.y + 60, bs, bs}, text);
    drawTextBox("CLUBES CRIADOS", {r.x + 20, r.y + 270, r.width - 40, 54}, ts(Face::Display, 46, text), HAlign::Center, VAlign::Middle, 28);
    size_t n = db.customClubs().size();
    std::string sub = n ? str::fmt("%zu clube(s) criado(s) na Personalização", n)
                        : std::string("Nenhum clube criado ainda. Crie o seu em Personalização > Criar clube.");
    drawWrapped(sub, {r.x + 34, r.y + 340, r.width - 68, 120}, ts(Face::BodyMedium, 23, soft), 1.3f, HAlign::Center);
  }
};

}  // namespace

std::unique_ptr<Screen> makeQuickMatchLeagueScreen() { return std::make_unique<LeagueSelectScreen>(); }

}  // namespace rsf
