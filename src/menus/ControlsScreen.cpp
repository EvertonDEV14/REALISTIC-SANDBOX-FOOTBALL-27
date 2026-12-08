#include "menus/ControlsScreen.hpp"

#include <algorithm>
#include <functional>

#include "app/App.hpp"
#include "app/Dialogs.hpp"
#include "controls/Bindings.hpp"
#include "core/Strings.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Icons.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "raylib.h"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

using controls::Binding;
using controls::Cmd;
using controls::Ctx;

const char* ctxShort(Ctx c) {
  switch (c) {
    case Ctx::Movement: return "MOVIMENTO";
    case Ctx::Attack: return "COM A BOLA";
    case Ctx::Defense: return "SEM A BOLA";
    default: return "GERAL";
  }
}
const char* ctxLong(Ctx c) {
  switch (c) {
    case Ctx::Movement: return "Movimento: funciona com e sem a bola.";
    case Ctx::Attack: return "Com a bola: ataque, passes e finalizações.";
    case Ctx::Defense: return "Sem a bola: marcação e goleiro.";
    default: return "Geral: funciona em qualquer momento da partida.";
  }
}
Color ctxColor(Ctx c) {
  switch (c) {
    case Ctx::Movement: return theme::lightBlue;
    case Ctx::Attack: return theme::lime;
    case Ctx::Defense: return theme::warning;
    default: return theme::textSoft;
  }
}

// Keys the game keeps for itself: Esc (pause/back), F11 (full screen), F12 (screenshot).
bool reservedKey(const Binding& b) {
  return b.device == Binding::Key && (b.code == KEY_ESCAPE || b.code == KEY_F11 || b.code == KEY_F12);
}

std::string labelOf(const Binding& b) { return b.empty() ? std::string("—") : controls::bindingLabel(b); }

// Commands every match needs.
bool essential(Cmd c) {
  return c == Cmd::MoveUp || c == Cmd::MoveDown || c == Cmd::MoveLeft || c == Cmd::MoveRight || c == Cmd::Shoot ||
         c == Cmd::Pass || c == Cmd::SwitchPlayer || c == Cmd::Tackle;
}

// Waits for the next key or mouse button.
class CaptureDialog : public Dialog {
 public:
  CaptureDialog(Cmd cmd, int slot, std::function<void(Binding)> done) : cmd_(cmd), slot_(slot), done_(std::move(done)) {}

  bool frame(App&) override {
    Ui& u = ui();
    Rectangle c = drawDialogFrame(940, 390, "Trocar tecla", Icon::Keyboard, theme::lime);
    const controls::CmdInfo& ci = controls::info(cmd_);
    drawTextBox("Pressione a nova tecla ou o botão do mouse para", {c.x, c.y + 4, c.width, 34}, ts(Face::Body, 26, theme::textSoft),
                HAlign::Center);
    drawTextBox(str::fmt("%s  (%s)", ci.label, slot_ == 0 ? "principal" : "alternativa"), {c.x, c.y + 46, c.width, 56},
                ts(Face::Display, 42, theme::limeText), HAlign::Center, VAlign::Middle, 24);
    float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(GetTime()) * 5.0f);
    draw::roundedOutline({c.x + c.width * 0.5f - 160, c.y + 122, 320, 64}, 10, 2.0f,
                         Color{214, 255, 64, static_cast<unsigned char>(90 + 120 * pulse)});
    drawTextBox("aguardando...", {c.x + c.width * 0.5f - 160, c.y + 122, 320, 64}, ts(Face::Heading, 26, theme::text), HAlign::Center);
    drawTextBox("Esc cancela  ·  Delete deixa este comando sem tecla", {c.x, c.y + 204, c.width, 32},
                ts(Face::Body, 23, theme::textMuted), HAlign::Center);
    if (!note_.empty())
      drawTextBox(note_, {c.x, c.y + 238, c.width, 32}, ts(Face::BodySemi, 23, theme::danger), HAlign::Center);
    // The click or Enter that opened the dialog belongs to the previous frame.
    if (frames_++ < 2) return true;
    if (u.in().pressed(Action::Back) || IsKeyPressed(KEY_ESCAPE)) {
      u.in().consumeAll();
      return false;
    }
    if (IsKeyPressed(KEY_DELETE)) {
      u.in().consumeAll();
      done_(Binding{});
      return false;
    }
    Binding b;
    if (controls::captureBinding(&b)) {
      if (reservedKey(b)) {
        note_ = controls::bindingLabel(b) + " é reservada pelo jogo. Escolha outra tecla.";
        return true;
      }
      u.in().consumeAll();
      done_(b);
      return false;
    }
    return true;
  }

 private:
  Cmd cmd_;
  int slot_;
  std::function<void(Binding)> done_;
  int frames_ = 0;
  std::string note_;
};

class ControlsScreen : public Screen {
 public:
  const char* name() const override { return "controls"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (!loaded_) {
      map_ = app.settings().bindings;
      loaded_ = true;
    }
    // commands grouped by context (movement, attack, defense, general)
    if (order_.empty()) {
      for (Ctx ctx : {Ctx::Movement, Ctx::Attack, Ctx::Defense, Ctx::Global})
        for (const auto& ci : controls::commandTable())
          if (ci.ctx == ctx) order_.push_back(ci.cmd);
    }
  }

  void frame(App& app) override {
    Ui& u = ui();
    bool dirty = !(map_ == app.settings().bindings);
    widgets::header("Controles da partida", "Teclado e mouse  ·  selecione um comando e pressione Enter ou clique na tecla para trocar",
                    dirty ? "Alterações não salvas" : "");

    // ---- list of commands ----
    Rectangle listR{theme::margin, 236, 1120, 744};
    widgets::panel({listR.x - 12, listR.y - 60, listR.width + 24, listR.height + 72});
    drawTextBox("COMANDO", {listR.x + 18, listR.y - 52, 400, 40}, ts(Face::Heading, 22, theme::textSoft), HAlign::Left);
    drawTextBox("PRINCIPAL", {listR.x + 560, listR.y - 52, 240, 40}, ts(Face::Heading, 22, theme::textSoft), HAlign::Center);
    drawTextBox("ALTERNATIVA", {listR.x + 820, listR.y - 52, 240, 40}, ts(Face::Heading, 22, theme::textSoft), HAlign::Center);
    WidgetId listId = wid("ctl.list");
    u.setDefaultFocus(listId);
    bool listFocused = u.isFocused(listId);
    if (listFocused && u.interactive()) {
      // Left/Right pick the key column; Right on the second column moves on to the buttons
      if (u.in().pressed(Action::Left) && slot_ == 1) {
        slot_ = 0;
        u.in().consume(Action::Left);
        u.cue(Cue::Navigate);
      } else if (u.in().pressed(Action::Right) && slot_ == 0) {
        slot_ = 1;
        u.in().consume(Action::Right);
        u.cue(Cue::Navigate);
      }
      if (IsKeyPressed(KEY_DELETE) && list_.selected >= 0 && list_.selected < static_cast<int>(order_.size())) {
        map_.set(order_[static_cast<size_t>(list_.selected)], slot_, Binding{});
        u.cue(Cue::Navigate);
      }
    }
    auto conflicts = controls::findConflicts(map_);
    auto inConflict = [&](Cmd c, int s) {
      const Binding& b = map_.get(c, s);
      if (b.empty()) return false;
      for (const auto& k : conflicts)
        if ((k.a == c || k.b == c) && k.binding == b) return true;
      return false;
    };
    slotRects_.clear();
    Vector2 mouse = u.in().mouse();
    auto res = widgets::list(listId, listR, static_cast<int>(order_.size()), 58, list_, [&](int i, Rectangle row, bool selected, bool focused) {
      Cmd cmd = order_[static_cast<size_t>(i)];
      const controls::CmdInfo& ci = controls::info(cmd);
      Color bg = selected && focused ? Color{255, 255, 255, 18} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0});
      draw::rounded({row.x, row.y + 2, row.width, row.height - 4}, 8, bg);
      if (selected && focused) draw::rect({row.x, row.y + 6, 4, row.height - 12}, theme::lime);
      draw::rounded({row.x + 16, row.y + 16, 128, 26}, 6, Color{255, 255, 255, 14});
      drawTextBox(ctxShort(ci.ctx), {row.x + 16, row.y + 16, 128, 26}, ts(Face::Heading, 16, ctxColor(ci.ctx)), HAlign::Center);
      drawTextBox(ci.label, {row.x + 160, row.y, 390, row.height}, ts(Face::BodySemi, 24, theme::text), HAlign::Left, VAlign::Middle, 17);
      for (int s = 0; s < 2; ++s) {
        Rectangle box{row.x + 560 + s * 260.0f, row.y + 8, 240, row.height - 16};
        slotRects_.push_back({i, s, box});
        bool active = selected && focused && slot_ == s;
        bool hot = CheckCollisionPointRec(mouse, box) && u.interactive();
        bool conflict = inConflict(cmd, s);
        Color fill = active ? theme::lime : hot ? Color{255, 255, 255, 34} : Color{255, 255, 255, 16};
        draw::rounded(box, 8, fill);
        if (conflict) draw::roundedOutline(box, 8, 2.0f, theme::danger);
        const Binding& b = map_.get(cmd, s);
        Color tc = active ? theme::textOnLime : b.empty() ? theme::textMuted : conflict ? theme::danger : theme::text;
        drawTextBox(labelOf(b), box, ts(Face::Heading, 22, tc), HAlign::Center, VAlign::Middle, 15);
      }
    });
    // which slot was clicked (mouse) or chosen with the arrows (keyboard)
    if (res.activated >= 0) {
      int slot = slot_;
      for (const SlotRect& sr : slotRects_)
        if (sr.row == res.activated && CheckCollisionPointRec(mouse, sr.box)) slot = sr.slot;
      slot_ = slot;
      startCapture(app, order_[static_cast<size_t>(res.activated)], slot);
    } else if (u.interactive() && u.in().mouseReleased()) {
      // a click on a slot of a row that was not selected yet
      for (const SlotRect& sr : slotRects_) {
        if (CheckCollisionPointRec(mouse, sr.box) && CheckCollisionPointRec(mouse, listR)) {
          list_.selected = sr.row;
          slot_ = sr.slot;
          u.setFocus(listId);
          startCapture(app, order_[static_cast<size_t>(sr.row)], sr.slot);
          break;
        }
      }
    }

    // ---- details and actions ----
    Rectangle side{1220, 176, 636, 804};
    widgets::panel(side);
    float x = side.x + 30, w = side.width - 60, y = side.y + 24;
    int sel = std::clamp(list_.selected, 0, static_cast<int>(order_.size()) - 1);
    Cmd cmd = order_[static_cast<size_t>(sel)];
    const controls::CmdInfo& ci = controls::info(cmd);
    drawTextBox(ci.label, {x, y, w, 44}, ts(Face::Display, 34, theme::text), HAlign::Left, VAlign::Middle, 22);
    y += 48;
    drawTextBox(ctxLong(ci.ctx), {x, y, w, 30}, ts(Face::BodyMedium, 22, ctxColor(ci.ctx)), HAlign::Left);
    y += 36;
    std::string help = ci.help[0] ? ci.help : "Sem descrição adicional.";
    drawWrapped(help, {x, y, w, 64}, ts(Face::Body, 23, theme::textSoft), 1.3f);
    y += 72;
    drawTextBox(str::fmt("Padrão: %s%s%s", labelOf(ci.primary).c_str(), ci.secondary.empty() ? "" : "  /  ",
                         ci.secondary.empty() ? "" : labelOf(ci.secondary).c_str()),
                {x, y, w, 30}, ts(Face::Body, 22, theme::textMuted), HAlign::Left);
    y += 44;
    draw::rect({x, y, w, 1}, Color{255, 255, 255, 30});
    y += 16;

    // situation: conflicts, commands without a key
    widgets::sectionTitle({x, y, w, 36}, "Situação");
    y += 44;
    auto unbound = controls::unboundCommands(map_);
    int lines = 0;
    for (const auto& k : conflicts) {
      if (lines >= 4) break;
      std::string t = str::fmt("%s: %s e %s", controls::bindingLabel(k.binding).c_str(), controls::info(k.a).label, controls::info(k.b).label);
      drawIcon(Icon::Warning, {x, y + 3, 24, 24}, theme::danger);
      drawTextBox(t, {x + 34, y, w - 34, 30}, ts(Face::BodyMedium, 21, theme::danger), HAlign::Left, VAlign::Middle, 14);
      y += 32;
      ++lines;
    }
    if (conflicts.size() > 4) {
      drawTextBox(str::fmt("... e mais %d conflitos", static_cast<int>(conflicts.size()) - 4), {x + 34, y, w - 34, 28},
                  ts(Face::Body, 20, theme::danger), HAlign::Left);
      y += 30;
    }
    if (!unbound.empty()) {
      std::string t = "Sem tecla: ";
      for (size_t i = 0; i < unbound.size() && i < 4; ++i) t += (i ? ", " : "") + std::string(controls::info(unbound[i]).label);
      if (unbound.size() > 4) t += "...";
      drawIcon(Icon::Info, {x, y + 3, 24, 24}, theme::warning);
      drawTextBox(t, {x + 34, y, w - 34, 30}, ts(Face::BodyMedium, 21, theme::warning), HAlign::Left, VAlign::Middle, 14);
      y += 32;
    }
    if (conflicts.empty() && unbound.empty()) {
      drawIcon(Icon::Check, {x, y + 3, 24, 24}, theme::success);
      drawTextBox("Nenhum conflito: cada tecla tem uma única função por situação.", {x + 34, y, w - 34, 30},
                  ts(Face::BodyMedium, 21, theme::success), HAlign::Left, VAlign::Middle, 14);
      y += 32;
    }
    y += 8;
    drawWrapped("Uma tecla pode servir a um comando com a bola e outro sem a bola (por exemplo, Espaço protege a bola no ataque e "
                "desarma na defesa). Esc sempre abre a pausa; F11 e F12 são reservadas.",
                {x, y, w, 96}, ts(Face::Body, 20, theme::textMuted), 1.3f);

    // actions
    widgets::ButtonOpts primary;
    primary.style = widgets::Style::Primary;
    primary.icon = Icon::Save;
    widgets::ButtonOpts secondary;
    secondary.icon = Icon::Refresh;
    float by = side.y + side.height - 228;
    if (widgets::button(wid("ctl.save"), {x, by, w, 64}, dirty ? "Salvar controles" : "Controles salvos", primary)) save(app);
    if (widgets::button(wid("ctl.defaults"), {x, by + 76, w, 64}, "Restaurar padrão", secondary)) {
      app.confirm("Restaurar controles padrão", "Todas as teclas voltam ao padrão do jogo (W A S D, Shift, mouse...). Você ainda poderá salvar ou descartar.",
                  "Restaurar", [this] { map_ = controls::defaultControls(); });
    }
    widgets::ButtonOpts back;
    back.icon = Icon::ArrowLeft;
    if (widgets::button(wid("ctl.back"), {x, by + 152, w, 64}, dirty ? "Descartar e voltar" : "Voltar", back)) leave(app, dirty, true);

    widgets::hintBar({{Action::Confirm, "Trocar tecla"}, {Action::Left, "Principal"}, {Action::Right, "Alternativa"}, {Action::Back, "Voltar"}});
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      leave(app, dirty, false);
    }
  }

 private:
  struct SlotRect {
    int row, slot;
    Rectangle box;
  };

  void startCapture(App& app, Cmd cmd, int slot) {
    app.openDialog(std::make_unique<CaptureDialog>(cmd, slot, [this, &app, cmd, slot](Binding b) { assign(app, cmd, slot, b); }));
  }

  // Applies a new key, checking duplicates and conflicts first.
  void assign(App& app, Cmd cmd, int slot, Binding b) {
    controls::AssignCheck chk = controls::checkAssign(map_, cmd, slot, b);
    if (chk.unchanged) return;
    if (b.empty() || chk.clashes.empty()) {
      controls::applyAssign(map_, cmd, slot, b, false);
      if (!chk.shared.empty())
        app.toast(str::fmt("%s também é usada em \"%s\" (outra situação de jogo, sem conflito).", controls::bindingLabel(b).c_str(),
                           controls::info(chk.shared.front()).label));
      return;
    }
    Binding previous = map_.get(cmd, slot);
    std::string names;
    for (size_t i = 0; i < chk.clashes.size(); ++i)
      names += (i ? ", " : "") + std::string("\"") + controls::info(chk.clashes[i].first).label + "\"";
    std::string body = str::fmt(
        "%s já está em uso por %s. Os dois comandos funcionam ao mesmo tempo, então usar a mesma tecla causa conflito.\n\n"
        "Trocar: %s fica com a tecla anterior (%s).",
        controls::bindingLabel(b).c_str(), names.c_str(), names.c_str(), labelOf(previous).c_str());
    std::vector<DialogChoice> choices;
    choices.push_back({"Trocar as teclas", widgets::Style::Primary, [this, cmd, slot, b] { controls::applyAssign(map_, cmd, slot, b, true); }});
    choices.push_back({"Usar mesmo assim", widgets::Style::Secondary, [this, cmd, slot, b] { controls::applyAssign(map_, cmd, slot, b, false); }});
    choices.push_back({"Cancelar", widgets::Style::Secondary, nullptr, true});
    app.openDialog(std::make_unique<MessageDialog>("Tecla já em uso", body, std::move(choices), Icon::Warning, theme::warning));
  }

  bool save(App& app) {
    std::string missing;
    for (const auto& ci : controls::commandTable()) {
      if (!essential(ci.cmd)) continue;
      if (map_.get(ci.cmd, 0).empty() && map_.get(ci.cmd, 1).empty()) missing += (missing.empty() ? "" : ", ") + std::string(ci.label);
    }
    if (!missing.empty()) {
      app.error("Faltam teclas", "Defina uma tecla para: " + missing + ".");
      return false;
    }
    app.settings().bindings = map_;
    if (app.saveSettings()) {
      auto n = controls::findConflicts(map_).size();
      app.toast(n ? str::fmt("Controles salvos (%d conflito%s).", static_cast<int>(n), n > 1 ? "s" : "") : std::string("Controles salvos."),
                n ? ToastKind::Warning : ToastKind::Success);
    }
    return true;
  }

  void leave(App& app, bool dirty, bool discard) {
    if (!dirty || discard) {
      app.pop();
      return;
    }
    std::vector<DialogChoice> choices;
    choices.push_back({"Salvar e voltar", widgets::Style::Primary, [this, &app] {
                         if (save(app)) app.pop();
                       }});
    choices.push_back({"Descartar", widgets::Style::Secondary, [&app] { app.pop(); }});
    choices.push_back({"Continuar editando", widgets::Style::Secondary, nullptr, true});
    app.openDialog(std::make_unique<MessageDialog>("Alterações não salvas", "Você trocou teclas e ainda não salvou.", std::move(choices),
                                                   Icon::Keyboard, theme::lime));
  }

  controls::ControlMap map_;
  bool loaded_ = false;
  std::vector<Cmd> order_;
  widgets::ListState list_;
  int slot_ = 0;
  std::vector<SlotRect> slotRects_;
};

}  // namespace

std::unique_ptr<Screen> makeControlsScreen() { return std::make_unique<ControlsScreen>(); }

}  // namespace rsf
