// The tournament mode's menu: the game's competitions, a tournament made
// from scratch, the latest one to continue and the saved tournaments
// (opened or deleted).
#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "tournament/Tournament.hpp"
#include "tournament/TournamentScreens.hpp"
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

class TournamentMenuScreen : public Screen {
 public:
  const char* name() const override { return "tournament-menu"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override { refresh(app); }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Modo Torneio", "Competições do jogo e torneios criados por você");

    // ---- left column: the actions ----
    const TournamentSummary* latest = nullptr;
    for (const auto& s : saves_)
      if (s.compatible && !s.finished) {
        latest = &s;
        break;
      }
    WidgetId presetsId = wid("tm.presets");
    u.setDefaultFocus(presetsId);
    if (widgets::tile(presetsId, {64, 236, 520, 236}, "Competições do jogo",
                      "As ligas e as copas do jogo com os seus formatos: escolha uma, ajuste se quiser e jogue.", Icon::Trophy))
      app.push(makeTournamentCreatorScreen("", 0));
    if (widgets::tile(wid("tm.new"), {64, 488, 520, 236}, "Criar torneio",
                      "Nome, troféu, formato, regras, participantes e o estádio da final.", Icon::Plus))
      app.push(makeTournamentCreatorScreen("", 1));
    std::string contSub = "Nenhum torneio em andamento.";
    if (latest) contSub = latest->name + str::fmt("  •  %d de %d jogos", latest->played, latest->total);
    if (widgets::tile(wid("tm.continue"), {64, 740, 520, 236}, "Continuar", contSub, Icon::Play, latest != nullptr, {},
                      "Nenhum torneio em andamento. Crie um torneio para começar.") &&
        latest)
      app.push(makeTournamentHubScreen(latest->id));

    // ---- right column: the saved tournaments ----
    Rectangle panel{608, 236, 1248, 740};
    widgets::panel(panel);
    widgets::sectionTitle({panel.x + 24, panel.y + 18, panel.width - 48, 44}, "Torneios salvos",
                          saves_.empty() ? std::string() : str::fmt("%zu salvo(s)", saves_.size()));
    Rectangle listR{panel.x + 16, panel.y + 78, panel.width - 32, panel.height - 94};
    bool listFocused = false;
    if (saves_.empty()) {
      Rectangle e = draw::center(listR, 760, 260);
      drawIcon(Icon::Trophy, {e.x + (e.width - 96) / 2, e.y, 96, 96}, theme::textDisabled);
      drawTextBox("Nenhum torneio salvo", {e.x, e.y + 120, e.width, 44}, ts(Face::Heading, 34, theme::textSoft), HAlign::Center);
      drawTextBox("Escolha uma competição do jogo ou crie o seu torneio.", {e.x, e.y + 170, e.width, 32},
                  ts(Face::Body, 24, theme::textMuted), HAlign::Center);
    } else {
      WidgetId listId = wid("tm.saves");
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
    if (listFocused) hints.push_back({Action::Option, "Excluir torneio"});
    hints.push_back({Action::Back, "Voltar"});
    widgets::hintBar(hints);

    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  void refresh(App& app) {
    saves_ = app.tournaments().list();
    list_.selected = std::clamp(list_.selected, 0, std::max(0, static_cast<int>(saves_.size()) - 1));
  }

  void open(App& app, const TournamentSummary& s) {
    if (!s.compatible) {
      app.error("Não é possível abrir este torneio", s.problem.empty() ? "Arquivo incompatível." : s.problem);
      return;
    }
    app.push(makeTournamentHubScreen(s.id));
  }

  void askDelete(App& app, const TournamentSummary& s) {
    std::string id = s.id;
    App* a = &app;
    app.confirm("Excluir torneio?", "O torneio \"" + s.name + "\" será apagado deste computador. Essa ação não pode ser desfeita.",
                "Excluir", [this, a, id]() {
                  std::string err;
                  if (a->tournaments().remove(id, &err)) a->toast("Torneio excluído.", ToastKind::Success);
                  else a->error("Não foi possível excluir", err);
                  refresh(*a);
                },
                true);
  }

  void drawSaveRow(App& app, const TournamentSummary& s, Rectangle row, bool selected, bool focused) {
    Rectangle b{row.x, row.y + 4, row.width, row.height - 8};
    const bool hot = selected && focused;
    draw::rounded(b, 8, hot ? theme::lime : (selected ? theme::panelLighter : theme::rowAlt));
    const Color text = hot ? theme::textOnLime : theme::text;
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    const Color muted = hot ? Color{40, 52, 24, 255} : theme::textMuted;
    Rectangle icon{b.x + 18, b.y + 14, b.height - 28, b.height - 28};
    const Club* champ = s.finished ? app.db().club(s.champion) : nullptr;
    if (champ) drawClubCrest(*champ, icon);
    else drawIcon(Icon::Trophy, icon, s.finished ? theme::limeText : muted);
    const float tx = icon.x + icon.width + 20, rightW = 320;
    const float tw = b.x + b.width - rightW - tx - 16;
    drawTextBox(s.name, {tx, b.y + 10, tw, 38}, ts(Face::Heading, 32, text), HAlign::Left, VAlign::Middle, 22);
    std::string line = s.format;
    if (s.compatible) line += str::fmt("  •  %d de %d jogos", s.played, s.total);
    if (champ) line += "  •  campeão: " + champ->name;
    drawTextBox(line, {tx, b.y + 52, tw, 30}, ts(Face::BodyMedium, 22, soft), HAlign::Left, VAlign::Middle, 16);
    const float rx = b.x + b.width - rightW - 18;
    if (!s.compatible) {
      widgets::badge({rx + rightW - 220, b.y + 16, 220, 30}, "Incompatível", theme::danger, WHITE);
      drawTextBox(s.problem, {rx, b.y + 54, rightW, 28}, ts(Face::Body, 19, soft), HAlign::Right, VAlign::Middle, 14);
      return;
    }
    widgets::badge({rx + rightW - 170, b.y + 14, 170, 30}, s.finished ? "Encerrado" : "Em andamento",
                   s.finished ? (hot ? theme::textOnLime : theme::panelLighter) : (hot ? theme::textOnLime : theme::glowBlue),
                   hot ? theme::lime : WHITE);
    drawTextBox("Salvo em " + formatTimestamp(s.updatedAt), {rx, b.y + 56, rightW, 24}, ts(Face::Body, 19, muted), HAlign::Right,
                VAlign::Middle, 14);
  }

  std::vector<TournamentSummary> saves_;
  widgets::ListState list_;
};

}  // namespace

std::unique_ptr<Screen> makeTournamentMenuScreen() { return std::make_unique<TournamentMenuScreen>(); }

}  // namespace rsf
