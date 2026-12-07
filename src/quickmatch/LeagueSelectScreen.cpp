#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "ui/GameViews.hpp"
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
      else views::leagueCard(db, *db.league(ids[static_cast<size_t>(i)]), r, focused);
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
  void drawCustomCard(const Database& db, Rectangle r, bool focused, bool enabled) {
    views::selectionCard(r, focused && enabled);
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
