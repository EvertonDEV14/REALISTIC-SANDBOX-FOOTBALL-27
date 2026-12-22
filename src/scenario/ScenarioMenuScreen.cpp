// The scenario creator's menu (official Etapa 3, item 4): a copy of the
// game's universe or a blank scenario to start from, a career in one of the
// scenarios, and the saved scenarios (opened, duplicated or deleted).
#include <algorithm>

#include "app/App.hpp"
#include "career/CareerMenuScreen.hpp"
#include "core/Strings.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "scenario/Scenario.hpp"
#include "scenario/ScenarioScreens.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

// "2026-12-07T18:20:11" -> "07/12/2026 18:20"
std::string formatTimestamp(const std::string& iso) {
  if (iso.size() < 16) return iso;
  auto d = Date::parse(iso.substr(0, 10));
  if (!d) return iso;
  return d->br() + " " + iso.substr(11, 5);
}

class ScenarioMenuScreen : public Screen {
 public:
  const char* name() const override { return "scenario-menu"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override { refresh(app); }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Criador de Cenários", "Universos alternativos para a carreira, independentes do jogo");

    // ---- left column: the actions ----
    WidgetId gameId = wid("sm.game");
    u.setDefaultFocus(gameId);
    if (widgets::tile(gameId, {64, 236, 520, 236}, "Universo do jogo",
                      "Uma cópia das ligas, dos clubes e das copas do jogo para mudar à vontade.", Icon::Grid))
      app.push(makeScenarioEditorScreen(ScenarioStart::Game));
    if (widgets::tile(wid("sm.blank"), {64, 488, 520, 236}, "Cenário em branco",
                      "Crie as ligas, escolha os clubes e monte as competições do zero.", Icon::Plus))
      app.push(makeScenarioEditorScreen(ScenarioStart::Blank));
    const ScenarioSummary* chosen = nullptr;
    if (!saves_.empty()) chosen = &saves_[static_cast<size_t>(std::clamp(list_.selected, 0, static_cast<int>(saves_.size()) - 1))];
    int ready = 0;
    for (size_t i = 0; i < saves_.size(); ++i) ready += saves_[i].compatible && problems_[i] == 0 ? 1 : 0;
    const std::string careerSub = ready == 0 ? std::string("Nenhum cenário pronto para uma carreira.")
                                             : str::fmt("%d cenário%s pronto%s para uma carreira.", ready, ready == 1 ? "" : "s",
                                                        ready == 1 ? "" : "s");
    if (widgets::tile(wid("sm.career"), {64, 740, 520, 236}, "Carreira em um cenário", careerSub, Icon::Briefcase, ready > 0, {},
                      "Crie um cenário e resolva as pendências dele para começar uma carreira.")) {
      std::string id;
      if (chosen && chosen->compatible) id = chosen->id;
      app.push(makeNewCareerScreen(0, {}, id));
    }

    // ---- right column: the saved scenarios ----
    Rectangle panel{608, 236, 1248, 740};
    widgets::panel(panel);
    widgets::sectionTitle({panel.x + 24, panel.y + 18, panel.width - 48, 44}, "Cenários salvos",
                          saves_.empty() ? std::string() : str::fmt("%zu salvo(s)", saves_.size()));
    Rectangle listR{panel.x + 16, panel.y + 78, panel.width - 32, panel.height - 94};
    bool listFocused = false;
    if (saves_.empty()) {
      Rectangle e = draw::center(listR, 820, 300);
      drawIcon(Icon::Grid, {e.x + (e.width - 96) / 2, e.y, 96, 96}, theme::textDisabled);
      drawTextBox("Nenhum cenário salvo", {e.x, e.y + 120, e.width, 44}, ts(Face::Heading, 34, theme::textSoft), HAlign::Center);
      drawWrapped("Comece de uma cópia do universo do jogo ou de um cenário em branco. As ligas e as competições originais "
                  "não mudam.",
                  {e.x, e.y + 172, e.width, 80}, ts(Face::Body, 24, theme::textMuted), 1.3f, HAlign::Center);
    } else {
      WidgetId listId = wid("sm.saves");
      auto res = widgets::list(listId, listR, static_cast<int>(saves_.size()), 124, list_, [&](int i, Rectangle row, bool selected, bool focused) {
        drawRow(saves_[static_cast<size_t>(i)], problems_[static_cast<size_t>(i)], row, selected, focused);
      });
      listFocused = u.isFocused(listId);
      if (res.activated >= 0) open(app, saves_[static_cast<size_t>(res.activated)]);
      if (listFocused && u.interactive() && u.in().pressed(Action::Option)) {
        u.in().consume(Action::Option);
        askDelete(app, saves_[static_cast<size_t>(list_.selected)]);
      }
      if (listFocused && u.interactive() && u.in().pressed(Action::Special)) {
        u.in().consume(Action::Special);
        duplicate(app, saves_[static_cast<size_t>(list_.selected)]);
      }
    }

    std::vector<widgets::Hint> hints = {{Action::Confirm, "Selecionar"}};
    if (listFocused) {
      hints.push_back({Action::Special, "Duplicar"});
      hints.push_back({Action::Option, "Excluir cenário"});
    }
    hints.push_back({Action::Back, "Voltar"});
    widgets::hintBar(hints);

    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  void refresh(App& app) {
    saves_ = app.scenarios().list();
    problems_.assign(saves_.size(), 0);
    for (size_t i = 0; i < saves_.size(); ++i) {
      if (!saves_[i].compatible) continue;
      Scenario s;
      if (app.scenarios().load(saves_[i].id, s)) problems_[i] = static_cast<int>(scenario::problems(app.db(), s).size());
      else saves_[i].compatible = false;
    }
    list_.selected = std::clamp(list_.selected, 0, std::max(0, static_cast<int>(saves_.size()) - 1));
  }

  void open(App& app, const ScenarioSummary& s) {
    if (!s.compatible) {
      app.error("Não é possível abrir este cenário", s.problem.empty() ? "Arquivo incompatível." : s.problem);
      return;
    }
    app.push(makeScenarioEditorScreen(ScenarioStart::Open, s.id));
  }

  void duplicate(App& app, const ScenarioSummary& s) {
    if (!s.compatible) {
      app.error("Não é possível duplicar este cenário", s.problem.empty() ? "Arquivo incompatível." : s.problem);
      return;
    }
    Scenario copy;
    std::string err;
    if (!app.scenarios().load(s.id, copy, &err)) {
      app.error("Não foi possível duplicar", err);
      return;
    }
    copy.id.clear();
    copy.createdAt.clear();
    copy.name = copy.name + " (cópia)";
    if (!app.scenarios().save(copy, &err)) {
      app.error("Não foi possível duplicar", err);
      return;
    }
    app.toast("Cenário duplicado: " + copy.name + ".", ToastKind::Success);
    refresh(app);
  }

  void askDelete(App& app, const ScenarioSummary& s) {
    std::string id = s.id;
    App* a = &app;
    app.confirm("Excluir cenário?",
                "O cenário \"" + s.name + "\" será apagado deste computador. As carreiras já começadas nele continuam: cada uma "
                "guarda a sua cópia. Essa ação não pode ser desfeita.",
                "Excluir", [this, a, id]() {
                  std::string err;
                  if (a->scenarios().remove(id, &err)) a->toast("Cenário excluído.", ToastKind::Success);
                  else a->error("Não foi possível excluir", err);
                  refresh(*a);
                },
                true);
  }

  void drawRow(const ScenarioSummary& s, int problems, Rectangle row, bool selected, bool focused) {
    Rectangle b{row.x, row.y + 4, row.width, row.height - 8};
    const bool hot = selected && focused;
    draw::rounded(b, 8, hot ? theme::lime : (selected ? theme::panelLighter : theme::rowAlt));
    const Color text = hot ? theme::textOnLime : theme::text;
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    const Color muted = hot ? Color{40, 52, 24, 255} : theme::textMuted;
    Rectangle icon{b.x + 18, b.y + 18, b.height - 36, b.height - 36};
    draw::rounded(icon, 10, hot ? Color{60, 70, 30, 255} : theme::panelLight);
    drawIcon(Icon::Grid, draw::shrink(icon, 16), hot ? theme::textOnLime : theme::limeText);
    const float tx = icon.x + icon.width + 20, rightW = 300;
    const float tw = b.x + b.width - rightW - tx - 16;
    drawTextBox(s.name, {tx, b.y + 8, tw, 38}, ts(Face::Heading, 31, text), HAlign::Left, VAlign::Middle, 20);
    drawTextBox(str::fmt("%d liga%s  •  %d clubes  •  %d competiç%s", s.leagues, s.leagues == 1 ? "" : "s", s.clubs, s.cups,
                         s.cups == 1 ? "ão" : "ões"),
                {tx, b.y + 48, tw, 28}, ts(Face::BodyMedium, 21, soft), HAlign::Left, VAlign::Middle, 14);
    if (!s.description.empty())
      drawTextBox(s.description, {tx, b.y + 78, tw, 28}, ts(Face::Body, 18, muted), HAlign::Left, VAlign::Middle, 13);
    const float rx = b.x + b.width - rightW - 18;
    if (!s.compatible) {
      widgets::badge({rx + rightW - 220, b.y + 16, 220, 30}, "Incompatível", theme::danger, WHITE);
      drawTextBox(s.problem, {rx, b.y + 54, rightW, 28}, ts(Face::Body, 18, soft), HAlign::Right, VAlign::Middle, 13);
      return;
    }
    const bool ready = problems == 0;
    widgets::badge({rx + rightW - 210, b.y + 16, 210, 30}, ready ? std::string("Pronto") : str::fmt("%d pendência%s", problems, problems == 1 ? "" : "s"),
                   hot ? theme::textOnLime : (ready ? theme::glowBlue : theme::warning), hot ? theme::lime : WHITE);
    drawTextBox("Salvo em " + formatTimestamp(s.updatedAt), {rx, b.y + 60, rightW, 26}, ts(Face::Body, 18, muted), HAlign::Right,
                VAlign::Middle, 13);
  }

  std::vector<ScenarioSummary> saves_;
  std::vector<int> problems_;
  widgets::ListState list_;
};

}  // namespace

std::unique_ptr<Screen> makeScenarioMenuScreen() { return std::make_unique<ScenarioMenuScreen>(); }

}  // namespace rsf
