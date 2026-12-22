#include <algorithm>
#include <optional>
#include <string_view>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "ui/GameViews.hpp"
#include "ui/LineupEditor.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

class LineupScreen : public Screen {
 public:
  explicit LineupScreen(std::shared_ptr<MatchSetup> m) : m_(std::move(m)) {}
  const char* name() const override { return "qm-lineup"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void frame(App& app) override {
    Ui& u = ui();
    const Database& db = app.db();
    const Club* home = db.club(m_->home.clubId);
    const Club* away = db.club(m_->away.clubId);
    if (!home || !away) {
      app.pop();
      return;
    }
    // a career's match: only the player's side is picked here
    const int locked = m_->context.lockedSide;
    if (locked == 0 || locked == 1) team_ = 1 - locked;
    if (m_->context.active())
      widgets::header("Escalação", m_->context.competitionName + "  \xE2\x80\xA2  " + m_->context.stageLabel);
    else
      widgets::header("Escalações", "Passo 5 de 5  \xE2\x80\xA2  Titulares, reservas e formação");
    std::vector<std::string> labels{"Mandante: " + home->name, "Visitante: " + away->name};
    if (locked == 0 || locked == 1) labels = {(team_ == 0 ? "Mandante: " + home->name : "Visitante: " + away->name)};
    int before = team_;
    int shown = locked == 0 || locked == 1 ? 0 : team_;
    widgets::tabs(wid("lu.tabs"), {theme::margin, 150, 1000, 64}, labels, shown);
    if (!(locked == 0 || locked == 1)) team_ = shown;
    if (before != team_) editor_.reset();

    const Club& club = team_ == 0 ? *home : *away;
    TeamSelection& t = team_ == 0 ? m_->home : m_->away;
    const auto& squad = squadOf(db, t);
    const Kit& kit = kitOrHome(club, t.kitId);
    const Kit& keeperKit = keeperKitOr(club, t.keeperKitId);
    LineupEditor::Result r = editor_.frame(app, squad, t.lineup, kit, keeperKit, club, db.universe().referenceDate, {64, 236, 1792, 764});

    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.icon = Icon::ChevronRight;
    if (widgets::button(wid("lu.next"), {1606, 150, 250, 60}, "Pré-jogo", bo)) next(app);

    if (locked == 0 || locked == 1)  // a career's match: only the club's own lineup
      widgets::hintBar({{Action::Confirm, editor_.picking() ? "Trocar com selecionado" : "Selecionar jogador"},
                        {Action::Back, editor_.picking() ? "Cancelar troca" : "Voltar"},
                        {Action::Option, "Formação"},
                        {Action::Special, "Reservas"},
                        {Action::Menu, "Pré-jogo"}});
    else
      widgets::hintBar({{Action::Confirm, editor_.picking() ? "Trocar com selecionado" : "Selecionar jogador"},
                        {Action::Back, editor_.picking() ? "Cancelar troca" : "Voltar"},
                        {Action::PrevTab, "Mandante"},
                        {Action::NextTab, "Visitante"},
                        {Action::Option, "Formação"},
                        {Action::Special, "Reservas"},
                        {Action::Menu, "Pré-jogo"}});
    if (r.message.size()) app.toast(r.message, ToastKind::Info);
    if (!u.interactive()) return;
    Input& in = u.in();
    if (in.pressed(Action::Menu)) {
      in.consume(Action::Menu);
      next(app);
    }
    if (in.pressed(Action::Back)) {
      in.consume(Action::Back);
      if (editor_.picking()) {
        editor_.reset();
        u.cue(Cue::Back);
      } else {
        app.pop();
      }
    }
  }

  // (screenshot tour) a starter of the home side dragged to the middle of
  // the back line, then dropped there
  bool tourCommand(std::string_view name, int value) override {
    if (name == "drag-to-back-line") {
      editor_.holdDrag(value, Vector2{0.50f, 0.21f});
      return true;
    }
    if (name == "drop") {
      editor_.dropHeld();
      return true;
    }
    return false;
  }

 private:
  void next(App& app) {
    ui().cue(Cue::Confirm);
    editor_.reset();
    app.push(makePreMatchScreen(m_));
  }

  std::shared_ptr<MatchSetup> m_;
  int team_ = 0;
  LineupEditor editor_;
};

}  // namespace

std::unique_ptr<Screen> makeLineupScreen(std::shared_ptr<MatchSetup> setup) { return std::make_unique<LineupScreen>(std::move(setup)); }

}  // namespace rsf
