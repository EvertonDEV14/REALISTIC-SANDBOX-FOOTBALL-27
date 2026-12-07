#include "career/CareerMenuScreen.hpp"

#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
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

class CareerMenuScreen : public Screen {
 public:
  const char* name() const override { return "career-menu"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override { refresh(app); }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Modo Carreira", "Treinador  •  Fundação do modo carreira");

    // ---- Left column: actions ----
    const CareerSummary* latest = nullptr;
    for (const auto& s : saves_)
      if (s.compatible) {
        latest = &s;
        break;
      }
    WidgetId newId = wid("cm.new");
    u.setDefaultFocus(newId);
    if (widgets::tile(newId, {64, 236, 520, 236}, "Nova carreira",
                      "Assuma um clube das ligas cadastradas: elenco, calendário, diretoria e finanças.", Icon::Plus)) {
      app.push(makeNewCareerScreen());
    }
    std::string contSub = "Nenhuma carreira salva ainda.";
    if (latest) {
      const Club* c = app.db().club(latest->clubId);
      contSub = latest->name + "  •  " + (c ? c->name : latest->clubId) + "  •  " + latest->currentDate.br();
    }
    if (widgets::tile(wid("cm.continue"), {64, 488, 520, 236}, "Continuar", contSub, Icon::Play, latest != nullptr, {},
                      "Nenhuma carreira salva. Crie uma nova carreira para começar.") &&
        latest) {
      app.push(makeCareerHubScreen(latest->id));
    }
    widgets::tile(wid("cm.player"), {64, 740, 520, 236}, "Carreira de jogador",
                  "Controle a trajetória de um atleta. Disponível em uma etapa futura.", Icon::User, false, "Futuro",
                  "A carreira de jogador será desenvolvida em uma etapa futura.");

    // ---- Right column: saved careers ----
    Rectangle panel{608, 236, 1248, 740};
    widgets::panel(panel);
    widgets::sectionTitle({panel.x + 24, panel.y + 18, panel.width - 48, 44}, "Carreiras salvas",
                          saves_.empty() ? std::string() : str::fmt("%zu salva(s)", saves_.size()));
    Rectangle listR{panel.x + 16, panel.y + 78, panel.width - 32, panel.height - 94};
    bool listFocused = false;
    if (saves_.empty()) {
      Rectangle e = draw::center(listR, 700, 260);
      drawIcon(Icon::Briefcase, {e.x + (e.width - 96) / 2, e.y, 96, 96}, theme::textDisabled);
      drawTextBox("Nenhuma carreira salva", {e.x, e.y + 120, e.width, 44}, ts(Face::Heading, 34, theme::textSoft), HAlign::Center);
      drawTextBox("Escolha \"Nova carreira\" para assumir um clube.", {e.x, e.y + 170, e.width, 32},
                  ts(Face::Body, 24, theme::textMuted), HAlign::Center);
    } else {
      WidgetId listId = wid("cm.saves");
      auto res = widgets::list(listId, listR, static_cast<int>(saves_.size()), 112, list_,
                               [&](int i, Rectangle row, bool selected, bool focused) {
                                 drawSaveRow(app, saves_[static_cast<size_t>(i)], row, selected, focused);
                               });
      listFocused = u.isFocused(listId);
      if (res.activated >= 0) open(app, saves_[static_cast<size_t>(res.activated)]);
      if (listFocused && u.interactive() && u.in().pressed(Action::Option)) {
        u.in().consume(Action::Option);
        askDelete(app, saves_[static_cast<size_t>(list_.selected)]);
      }
    }

    std::vector<widgets::Hint> hints = {{Action::Confirm, "Selecionar"}};
    if (listFocused) hints.push_back({Action::Option, "Excluir carreira"});
    hints.push_back({Action::Back, "Voltar"});
    widgets::hintBar(hints);

    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  void refresh(App& app) {
    saves_ = app.careers().list();
    list_.selected = std::clamp(list_.selected, 0, std::max(0, static_cast<int>(saves_.size()) - 1));
  }

  void open(App& app, const CareerSummary& s) {
    if (!s.compatible) {
      app.error("Não é possível abrir esta carreira", s.problem.empty() ? "Arquivo incompatível." : s.problem);
      return;
    }
    app.push(makeCareerHubScreen(s.id));
  }

  void askDelete(App& app, const CareerSummary& s) {
    std::string id = s.id;
    App* a = &app;
    app.confirm("Excluir carreira?",
                "A carreira \"" + s.name + "\" será apagada deste computador. Essa ação não pode ser desfeita.",
                "Excluir", [this, a, id]() {
                  std::string err;
                  if (a->careers().remove(id, &err)) {
                    a->toast("Carreira excluída.", ToastKind::Success);
                  } else {
                    a->error("Não foi possível excluir", err);
                  }
                  refresh(*a);
                },
                true);
  }

  void drawSaveRow(App& app, const CareerSummary& s, Rectangle row, bool selected, bool focused) {
    Rectangle b{row.x, row.y + 4, row.width, row.height - 8};
    bool hot = selected && focused;
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : theme::rowAlt);
    draw::rounded(b, 8, fill);
    Color text = hot ? theme::textOnLime : theme::text;
    Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    Color muted = hot ? Color{40, 52, 24, 255} : theme::textMuted;
    const Club* club = app.db().club(s.clubId);
    Rectangle crest{b.x + 18, b.y + 12, b.height - 24, b.height - 24};
    if (club) drawClubCrest(*club, crest);
    else drawIcon(Icon::Shield, crest, muted);
    float tx = crest.x + crest.width + 20;
    float rightW = 300;
    float tw = b.x + b.width - rightW - tx - 16;
    drawTextBox(s.name, {tx, b.y + 10, tw, 38}, ts(Face::Heading, 32, text), HAlign::Left, VAlign::Middle, 22);
    std::string line = "Té" "cnico: " + (s.managerName.empty() ? std::string("—") : s.managerName) +
                       "  •  " + (club ? club->name : s.clubId) + "  •  Temporada " + s.season;
    drawTextBox(line, {tx, b.y + 52, tw, 30}, ts(Face::BodyMedium, 22, soft), HAlign::Left, VAlign::Middle, 16);
    float rx = b.x + b.width - rightW - 18;
    if (!s.compatible) {
      widgets::badge({rx + rightW - 220, b.y + 16, 220, 30}, "Incompatível", theme::danger, WHITE);
      drawTextBox(s.problem, {rx, b.y + 54, rightW, 28}, ts(Face::Body, 19, soft), HAlign::Right, VAlign::Middle, 14);
      return;
    }
    drawTextBox("DATA NA CARREIRA", {rx, b.y + 12, rightW, 22}, ts(Face::Label, 19, muted), HAlign::Right);
    drawTextBox(s.currentDate.br(), {rx, b.y + 32, rightW, 28}, ts(Face::Heading, 26, text), HAlign::Right);
    drawTextBox("Salvo em " + formatTimestamp(s.updatedAt), {rx, b.y + 62, rightW, 24}, ts(Face::Body, 19, muted), HAlign::Right,
                VAlign::Middle, 14);
  }

  std::vector<CareerSummary> saves_;
  widgets::ListState list_;
};

}  // namespace

std::unique_ptr<Screen> makeCareerMenuScreen() { return std::make_unique<CareerMenuScreen>(); }

}  // namespace rsf
