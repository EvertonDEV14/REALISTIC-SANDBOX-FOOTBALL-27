// The press conferences of the career in the hub (official Etapa 3, item
// 2.2): the reporters' questions one by one, the coach's answer to each
// (three tones), and what the answers changed (the squad's and a player's
// morale, the board, the fans, the news). The questions come from
// career/Press, from what is happening in the career.
#include <algorithm>

#include "app/Dialogs.hpp"
#include "career/HubState.hpp"
#include "career/Press.hpp"
#include "career/World.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "leagues/Database.hpp"
#include "ui/GameViews.hpp"

namespace rsf::hub {

namespace {

// bold answers in lime, careful ones in blue, harsh ones in amber, the rest in cyan
Color toneColor(const std::string& tone) {
  static const char* kBold[] = {"Confiante", "Ofensiva", "Firme", "Ambiciosa", "Eufórica", "Entusiasmada", "Desafiadora",
                                "Otimista", "Festiva", "Provocativa"};
  static const char* kCareful[] = {"Cautelosa", "Calma", "Contida", "Defensiva", "Diplomática", "Evasiva", "Humilde",
                                   "Neutra", "Respeitosa", "Leve"};
  static const char* kHarsh[] = {"Dura", "Exigente", "Cobrança", "Insatisfeita", "Revoltada", "Franca", "Direta", "Séria"};
  for (const char* t : kBold)
    if (tone == t) return theme::lime;
  for (const char* t : kCareful)
    if (tone == t) return theme::lightBlue;
  for (const char* t : kHarsh)
    if (tone == t) return theme::warning;
  return theme::cyan;
}

// An answer as a card: the tone and what the coach says.
bool answerCard(WidgetId id, Rectangle r, const career::PressAnswer& a, int index) {
  Ui& u = ui();
  const bool focused = u.focusable(id, r);
  const bool act = u.activated(id, r);
  draw::shadow(r, 3, 10, Color{0, 0, 0, 120});
  draw::rounded(r, 10, focused ? theme::panelLighter : theme::panelLight);
  draw::roundedOutline(r, 10, focused ? 3.0f : 1.0f, focused ? theme::lime : theme::panelBorder);
  const Color tc = toneColor(a.tone);
  draw::rect({r.x, r.y + 10, 6, r.height - 20}, tc);
  const std::string tone = str::fmt("%d  ", index + 1) + utf8::upper(a.tone);
  drawTextBox(tone, {r.x + 24, r.y + 10, 300, 28}, ts(Face::Heading, 21, tc), HAlign::Left);
  if (a.promise) widgets::badge({r.x + r.width - 230, r.y + 10, 210, 28}, "Promete a vitória", theme::warning, theme::textOnLime);
  drawWrapped("\xE2\x80\x9C" + a.text + "\xE2\x80\x9D", {r.x + 24, r.y + 42, r.width - 48, r.height - 50},
              ts(Face::BodySemi, 23, focused ? theme::text : theme::textSoft), 1.25f);
  return act;
}

class PressDialog : public Dialog {
 public:
  PressDialog(State& s, career::PressConference pc, std::function<void()> then)
      : state_(s.self), pc_(std::move(pc)), then_(std::move(then)) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;
    State& s = *held;
    CareerSave& c = s.career;
    const Database& db = app.db();
    Rectangle r = drawDialogFrame(1320, 880, pc_.title, Icon::Users, theme::cyan);
    drawTextBox(pc_.subtitle, {r.x, r.y, r.width, 30}, ts(Face::Heading, 23, theme::limeText), HAlign::Center, VAlign::Middle, 15);
    const float x = r.x, w = r.width;
    if (!done_) {
      if (pc_.questions.empty()) return finish(app, s, false);
      const career::PressQuestion& q = pc_.questions[static_cast<size_t>(step_)];
      float y = r.y + 44;
      drawTextBox(str::fmt("PERGUNTA %d DE %zu", step_ + 1, pc_.questions.size()), {x, y, 400, 28}, ts(Face::Label, 20, theme::textMuted),
                  HAlign::Left);
      drawTextBox(str::fmt("Torcida: %s  \xE2\x80\xA2  Diretoria: %d", career::fanMoodLabel(c.press.fanSupport), c.boardConfidence),
                  {x + w - 520, y, 520, 28}, ts(Face::Label, 20, theme::textMuted), HAlign::Right);
      y += 40;
      float qx = x;
      if (!q.playerId.empty())
        if (const Player* p = career::findPlayer(db, c, q.playerId)) {
          const std::string club = career::clubOfPlayer(db, c, q.playerId);
          drawPlayerAvatar(*p, kitOfClub(app, club, *p), {x, y, 96, 96});
          qx = x + 116;
        }
      drawIcon(Icon::Mail, {qx, y + 2, 28, 28}, theme::cyan);
      drawTextBox(q.reporter, {qx + 38, y, w - (qx - x) - 38, 32}, ts(Face::Heading, 24, theme::cyan), HAlign::Left, VAlign::Middle, 15);
      drawWrapped(q.text, {qx, y + 40, w - (qx - x), 110}, ts(Face::Heading, 31, theme::text), 1.2f);
      y += 166;
      const float cardH = 120, gap = 12;  // three cards end above the buttons
      for (size_t i = 0; i < q.answers.size(); ++i) {
        Rectangle card{x, y + static_cast<float>(i) * (cardH + gap), w, cardH};
        WidgetId id = wid("press.answer", static_cast<int>(i));
        if (i == 1) ui().setDefaultFocus(id);
        if (answerCard(id, card, q.answers[i], static_cast<int>(i))) {
          answers_.push_back(static_cast<int>(i));
          ui().cue(Cue::Confirm);
          if (++step_ >= static_cast<int>(pc_.questions.size())) {
            outcome_ = career::holdConference(db, c, pc_, answers_);
            done_ = true;
            s.dirty = s.autosave = true;
          }
          return true;
        }
      }
      // not answering: the first question only (afterwards the coach is in the room)
      const float by = r.y + r.height - 60;
      if (step_ == 0) {
        widgets::ButtonOpts skip;
        skip.style = widgets::Style::Danger;
        skip.icon = Icon::Close;
        if (widgets::button(wid("press.skip"), {x, by, 330, 60}, "Não comparecer", skip)) {
          career::skipConference(db, c, pc_);
          s.dirty = s.autosave = true;
          app.toast("O técnico não foi à coletiva: a torcida e a diretoria não gostaram.", ToastKind::Warning);
          return finish(app, s, false);
        }
        drawTextBox("Não comparecer irrita um pouco a torcida e a diretoria.", {x + 350, by, w - 350, 60}, ts(Face::Body, 19, theme::textMuted),
                    HAlign::Left);
        Ui& u = ui();
        if (u.interactive() && u.in().pressed(Action::Back)) {  // later (the conference waits)
          u.in().consume(Action::Back);
          return finish(app, s, false);
        }
      }
      return true;
    }
    // what the answers changed
    float y = r.y + 50;
    drawTextBox("FIM DA COLETIVA", {x, y, w, 34}, ts(Face::Heading, 28, theme::cyan), HAlign::Left);
    y += 50;
    if (!outcome_.headline.empty()) {
      draw::rounded({x, y, w, 110}, 10, Color{12, 16, 30, 230});
      drawTextBox("NOS JORNAIS", {x + 24, y + 12, 400, 24}, ts(Face::Label, 19, theme::textMuted), HAlign::Left);
      drawWrapped(outcome_.headline, {x + 24, y + 40, w - 48, 64}, ts(Face::Heading, 28, theme::lime), 1.15f);
      y += 128;
    }
    std::string lines;
    for (const std::string& l : outcome_.lines) lines += "\xE2\x80\xA2 " + l + "\n";
    drawWrapped(lines, {x, y, w, r.y + r.height - 90 - y}, ts(Face::BodySemi, 25, theme::text), 1.4f);
    widgets::ButtonOpts ok;
    ok.style = widgets::Style::Primary;
    ok.icon = Icon::ChevronRight;
    WidgetId oid = wid("press.ok");
    ui().setDefaultFocus(oid);
    bool close = widgets::button(oid, {x + w - 280, r.y + r.height - 64, 280, 64}, "Continuar", ok);
    Ui& u = ui();
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      close = true;
    }
    if (close) return finish(app, s, true);
    return true;
  }

 private:
  bool finish(App& app, State& s, bool heldIt) {
    (void)app;
    (void)heldIt;
    refresh(s);
    if (then_) {
      auto then = std::move(then_);
      then_ = nullptr;
      then();
    }
    return false;
  }

  std::weak_ptr<State> state_;
  career::PressConference pc_;
  std::function<void()> then_;
  int step_ = 0;
  std::vector<int> answers_;
  bool done_ = false;
  career::PressOutcome outcome_;
};

}  // namespace

void openPressConference(App& app, State& s, const career::PressConference& pc, std::function<void()> then) {
  ui().cue(Cue::Confirm);
  app.openDialog(std::make_unique<PressDialog>(s, pc, std::move(then)));
}

bool openSpecialConference(App& app, State& s) {
  auto pc = career::specialConference(app.db(), s.career);
  if (!pc) return false;
  openPressConference(app, s, *pc);
  return true;
}

}  // namespace rsf::hub
