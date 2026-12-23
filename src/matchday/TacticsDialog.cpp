#include "matchday/TacticsDialog.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Icons.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "matchday/MatchHud.hpp"
#include "players/RatingModel.hpp"
#include "ui/FormationBoard.hpp"
#include "ui/GameViews.hpp"
#include "ui/Widgets.hpp"

namespace rsf::matchday {

using namespace rsf::match;

namespace {

constexpr float kToken = 50.0f;      // shirt size on the board
using board::kDragStart;
using board::kPickRadius;

std::string shortPos(Pos p) { return ratingModel().position(p).shortLabel; }
std::string longPos(Pos p) { return ratingModel().position(p).name; }

std::string nameOf(const Player& p) { return p.shortName.empty() ? p.name : p.shortName; }

}  // namespace

TacticsDialog::TacticsDialog(Match& m, int team) : m_(m), team_(team & 1) {
  // the player's own man first (or nobody)
  int c = m_.controlled();
  if (c >= 0 && m_.teamOf(c) == team_ && m_.players[c].active) selected_ = m_.players[c].keeper ? 0 : m_.players[c].slot;
}

void TacticsDialog::flash(std::string text, bool good) {
  note_ = std::move(text);
  noteGood_ = good;
  noteAge_ = 0.0f;
}

Vector2 TacticsDialog::boardPoint(Vector2 spot, Rectangle board) const {
  return views::slotPosition(FormationSlot{Pos::CM, spot.x, spot.y}, board);
}

bool TacticsDialog::frame(App& app) {
  Ui& u = ui();
  noteAge_ += u.dt();
  Rectangle c = drawDialogFrame(1780, 1010, "Tática e substituições", Icon::Formation, theme::lime);
  const TeamSheet& sheet = m_.config().teams[static_cast<size_t>(team_)];
  drawTextBox(utf8::upper(sheet.name), {c.x + 700, c.y - 92, c.width - 700, 40}, ts(Face::Heading, 26, theme::textSoft), HAlign::Right);

  Rectangle board{c.x, c.y, 620, c.height - 84};
  Rectangle side{c.x + 652, c.y, c.width - 652, c.height - 84};
  drawBoard(board);
  drawSide(app, side);

  // footer: what the board does, the note of the last change, done
  float fy = c.y + c.height - 64;
  if (noteAge_ < 3.5f && !note_.empty()) {
    Color col = noteGood_ ? theme::success : theme::warning;
    drawTextBox(note_, {c.x, fy, c.width - 300, 64}, ts(Face::BodySemi, 24, col), HAlign::Left, VAlign::Middle, 16);
  } else {
    drawTextBox("Arraste qualquer jogador para qualquer lugar do campo: ao soltar, a posição e a formação são identificadas (no gol, ele "
                "troca com o goleiro). Clique nele para a função ou a substituição.",
                {c.x, fy, c.width - 300, 64}, ts(Face::Body, 22, theme::textSoft), HAlign::Left, VAlign::Middle, 15);
  }
  widgets::ButtonOpts done;
  done.style = widgets::Style::Primary;
  done.icon = Icon::Check;
  bool close = widgets::button(wid("tac.done"), {c.x + c.width - 270, fy, 270, 64}, "Concluir", done);
  if (u.interactive() && u.in().pressed(Action::Back)) {
    u.in().consume(Action::Back);
    if (swapMode_) swapMode_ = false;
    else close = true;
  }
  return !close;
}

// ---------------------------------------------------------------------------
// The board
// ---------------------------------------------------------------------------
void TacticsDialog::holdDrag(int slot, Vector2 spot) {
  if (slot < 0 || slot >= 11) return;
  press_ = slot;
  selected_ = slot;
  dragging_ = true;
  swapMode_ = false;
  scripted_ = true;
  scriptedDrop_ = false;
  scriptedAt_ = spot;
}

std::vector<TacticsDialog::Token> TacticsDialog::tokensOn(Rectangle board) const {
  // who stands where: the keeper in goal, the others at their slots
  std::vector<Token> tokens;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m_.first(team_) + k;
    const MatchPlayer& p = m_.players[i];
    bool onPitch = p.active || (p.leaving && p.subBench >= 0);
    if (!onPitch) continue;
    int slot = p.keeper && p.active ? 0 : p.slot;
    tokens.push_back({i, slot, boardPoint(m_.slotSpot(team_, slot), board)});
  }
  return tokens;
}

board::BoardSlots TacticsDialog::slotsOn(const std::vector<Token>& tokens) const {
  board::BoardSlots b;
  const TeamState& st = m_.teams[static_cast<size_t>(team_)];
  b.shape = st.shape;
  b.pos = st.slotPos;
  b.used = m_.usedSlots(team_);
  for (const Token& t : tokens) {
    const MatchPlayer& p = m_.players[t.player];
    b.at[static_cast<size_t>(t.slot)] = t.at;
    b.swappable[static_cast<size_t>(t.slot)] = t.slot > 0 && p.active && !p.leaving;
  }
  return b;
}

board::DropPlan TacticsDialog::planDrop(Vector2 pointer, Rectangle board, const std::vector<Token>& tokens) const {
  return board::planDrop(slotsOn(tokens), press_, pointer, board);
}

void TacticsDialog::keeperSwap(int slot) {
  int gk = m_.keeperOf(team_), out = m_.playerInSlot(team_, slot);
  if (gk < 0 || out < 0 || !m_.swapKeeper(team_, slot)) {
    ui().cue(Cue::Back);
    flash("Agora não dá para trocar o goleiro: um dos dois está com a bola nas mãos, vai cobrar a reposição ou está saindo.", false);
    return;
  }
  ui().cue(Cue::Confirm);
  selected_ = 0;
  flash("Posição identificada: " + shortPos(Pos::GK) + "  ·  " + nameOf(m_.players[out].info) + " vai para o gol e " +
            nameOf(m_.players[gk].info) + " joga como " + longPos(m_.slotPos(team_, slot)) + ".",
        true);
}

void TacticsDialog::drop(const board::DropPlan& d) {
  switch (d.kind) {
    case board::DropKind::None: return;
    case board::DropKind::Move: {
      std::string before = m_.formationName(team_);
      if (!m_.moveSlot(team_, press_, d.want)) {
        flash("Sem espaço livre ali: a posição não mudou.", false);
        return;
      }
      ui().cue(Cue::Confirm);
      Pos pos = m_.slotPos(team_, press_);
      std::string after = m_.formationName(team_);
      flash("Posição identificada: " + shortPos(pos) + " (" + longPos(pos) + ")  ·  formação " +
                (after != before ? before + " » " + after : after) + ".",
            true);
      return;
    }
    case board::DropKind::NoRoom: flash("Sem espaço livre ali: a posição não mudou.", false); return;
    case board::DropKind::ToGoal:
    case board::DropKind::KeeperSwap: keeperSwap(d.target); return;
    case board::DropKind::KeeperNowhere:
      flash("O time precisa de um goleiro: solte o goleiro sobre um jogador para os dois trocarem de lugar.", false);
      return;
  }
}

// The formation as it stands (or as the drop would leave it) and its lines.
void TacticsDialog::drawHeader(Rectangle board, const board::DropPlan& d, const std::vector<Token>& tokens) {
  const TeamState& st = m_.teams[static_cast<size_t>(team_)];
  std::string now = m_.formationName(team_);
  std::string base = st.formation ? st.formation->id : std::string();
  ShapeLines lines = board::planLines(slotsOn(tokens), d);
  if (d.kind == board::DropKind::Move && d.formation != now) {
    board::header(board, now + "  »  " + d.formation, theme::cyan, lines);
  } else {
    std::string tag;
    if (st.shapeEdited) tag = now == base ? "  ·  AJUSTADA" : "  ·  PERSONALIZADA (BASE " + base + ")";
    board::header(board, now + tag, st.shapeEdited ? theme::cyan : theme::limeText, lines);
  }
}

// While a player is dragged: the zones of the pitch, the position each one
// makes (the one under him lit) and the team's goal.
void TacticsDialog::drawZones(Rectangle board, const board::DropPlan& d) {
  board::ZoneLight light;
  light.zone = d.kind == board::DropKind::Move || d.kind == board::DropKind::NoRoom;
  light.pos = posForSpot(d.kind == board::DropKind::Move ? d.spot : clampSpot(d.want));
  light.warn = d.kind == board::DropKind::NoRoom;
  light.goal = d.kind == board::DropKind::ToGoal;
  board::zones(board, light);
}

// The lines of the shape (as the drop would leave it): the players of each
// line joined across the pitch.
void TacticsDialog::drawLines(const std::vector<Token>& tokens, const board::DropPlan& d) {
  bool moving = d.kind == board::DropKind::Move;
  std::array<Vector2, 11> at{};
  std::array<bool, 11> show{};
  for (const Token& t : tokens) {
    if (t.slot < 1) continue;
    at[static_cast<size_t>(t.slot)] = moving && t.slot == press_ ? d.ghost : t.at;
    show[static_cast<size_t>(t.slot)] = true;
  }
  board::lines(board::planLines(slotsOn(tokens), d), at, show,
               theme::withAlpha(moving ? theme::cyan : WHITE, moving ? 0.34f : 0.22f));
}

void TacticsDialog::drawBoard(Rectangle board) {
  Ui& u = ui();
  Input& in = u.in();
  views::pitch(board);
  const TeamSheet& sheet = m_.config().teams[static_cast<size_t>(team_)];

  // the tour's drag, dropped
  if (scriptedDrop_) {
    drop(planDrop(boardPoint(scriptedAt_, board), board, tokensOn(board)));
    scripted_ = scriptedDrop_ = false;
    press_ = -1;
    dragging_ = false;
  }
  std::vector<Token> tokens = tokensOn(board);

  // press, drag, release
  if (u.interactive() && !scripted_) {
    Vector2 mouse = in.mouse();
    if (in.mousePressed() && draw::inside(mouse, board)) {
      press_ = -1;
      float best = kPickRadius;
      for (const Token& t : tokens) {
        float d = std::hypot(mouse.x - t.at.x, mouse.y - t.at.y);
        if (d < best) {
          best = d;
          press_ = t.slot;
        }
      }
      if (press_ >= 0) {
        pressAt_ = mouse;
        dragging_ = false;
        in.consumeMouse();
      }
    }
    if (press_ >= 0 && in.mouseDown() && !dragging_ && std::hypot(mouse.x - pressAt_.x, mouse.y - pressAt_.y) > kDragStart) {
      dragging_ = true;
      selected_ = press_;
      swapMode_ = false;
    }
    if (press_ >= 0 && !in.mouseDown()) {
      if (dragging_) {
        drop(planDrop(mouse, board, tokens));
      } else if (swapMode_ && selected_ >= 0 && press_ != selected_) {
        // two players swap places (with the goalkeeper: the other goes in goal)
        if (selected_ == 0 || press_ == 0) {
          keeperSwap(selected_ == 0 ? press_ : selected_);
        } else if (m_.swapSlots(team_, selected_, press_)) {
          flash("Os dois trocaram de posição.", true);
          u.cue(Cue::Confirm);
          selected_ = press_;
        }
        swapMode_ = false;
      } else {
        selected_ = press_;
        swapMode_ = false;
        u.cue(Cue::Toggle);
      }
      press_ = -1;
      dragging_ = false;
      in.consumeMouse();
      tokens = tokensOn(board);
    }
  }
  const bool held = dragging_ && press_ >= 0;
  board::DropPlan plan = held ? planDrop(scripted_ ? boardPoint(scriptedAt_, board) : in.mouse(), board, tokens) : board::DropPlan{};

  drawHeader(board, plan, tokens);
  if (held && press_ >= 1) drawZones(board, plan);
  drawLines(tokens, plan);

  // shirts (the one being dragged last, at the spot it would get)
  int pendingOut[22];
  std::fill(std::begin(pendingOut), std::end(pendingOut), 0);
  for (const PendingSub& s : m_.pendingSubs())
    if (s.out >= 0 && s.out < 22) pendingOut[s.out] = 1;
  for (int pass = 0; pass < 2; ++pass) {
    for (const Token& t : tokens) {
      bool dragged = held && t.slot == press_;
      if ((pass == 1) != dragged) continue;
      const MatchPlayer& p = m_.players[t.player];
      Vector2 at = t.at;
      // the goalkeeper's place for the one dropped in goal; the place the
      // goalkeeper would take, for the one he is dropped on
      bool swapTarget = (plan.kind == board::DropKind::ToGoal && t.slot == 0) || (plan.kind == board::DropKind::KeeperSwap && t.slot == plan.target);
      if (swapTarget) {
        draw::ring(at, kToken * 0.5f + 4.0f, kToken * 0.5f + 8.0f, theme::withAlpha(theme::cyan, 0.9f));
        Pos goes = plan.kind == board::DropKind::ToGoal ? m_.slotPos(team_, press_) : Pos::GK;
        drawTextBox("» " + shortPos(goes), {at.x + kToken * 0.5f + 6, at.y - 14, 90, 28}, ::rsf::ts(Face::Heading, 22, theme::cyan),
                    HAlign::Left);
      }
      if (dragged) {
        at = plan.ghost;
        Color col = plan.kind == board::DropKind::NoRoom || plan.kind == board::DropKind::KeeperNowhere ? theme::warning : theme::cyan;
        draw::glowLine(t.at, at, 2.0f, theme::withAlpha(col, 0.7f));
        draw::ring(t.at, kToken * 0.5f, kToken * 0.5f + 2.0f, theme::withAlpha(col, 0.5f));
        // the position the drop makes him
        board::dragLabel(at, kToken,
                         plan.kind == board::DropKind::NoRoom          ? "SEM ESPAÇO"
                         : plan.kind == board::DropKind::KeeperNowhere ? "FICA NO GOL"
                                                                : shortPos(plan.pos),
                         col);
      }
      Pos pos = t.slot == 0 ? Pos::GK : m_.slotPos(team_, t.slot);
      int rating = ratingInSlot(p.info, pos);
      WidgetId id = wid("tac.slot", t.slot);
      Rectangle hit{at.x - kPickRadius, at.y - kPickRadius, kPickRadius * 2, kPickRadius * 2};
      bool foc = u.focusable(id, hit);
      if (!dragging_ && u.isFocused(id) && u.interactive() && in.pressed(Action::Confirm)) {
        in.consume(Action::Confirm);
        if (swapMode_ && selected_ >= 0 && t.slot != selected_) {
          if (selected_ == 0 || t.slot == 0) keeperSwap(selected_ == 0 ? t.slot : selected_);
          else if (m_.swapSlots(team_, selected_, t.slot)) flash("Os dois trocaram de posição.", true), selected_ = t.slot;
          swapMode_ = false;
        } else {
          selected_ = t.slot;
          swapMode_ = false;
        }
      }
      const Kit& kit = p.keeper ? sheet.keeperKit : sheet.kit;
      views::pitchToken(p.info, kit, at, kToken, rating, rating < p.info.overall(), foc && !dragged, t.slot == selected_);
      // position, cards, a substitution on its way
      Rectangle pb{at.x - kToken * 0.5f - 40, at.y - kToken * 0.62f, 40, 22};
      draw::rounded(pb, 4, Color{12, 16, 28, 220});
      drawTextBox(shortPos(pos), pb, ::rsf::ts(Face::Heading, 17, theme::textSoft), HAlign::Center);
      if (p.yellows > 0) draw::rounded({at.x + kToken * 0.42f, at.y + kToken * 0.05f, 12, 17}, 2, Color{250, 210, 40, 255});
      if (pendingOut[t.player] || p.leaving) {
        Rectangle sb{at.x - kToken * 0.5f - 40, at.y - kToken * 0.62f + 24, 40, 28};
        draw::rounded(sb, 4, theme::warning);
        drawIcon(Icon::Swap, draw::shrink(sb, 10, 4), theme::textOnLime);
      }
    }
  }
  if (swapMode_)
    drawTextBox(selected_ == 0 ? "Clique no jogador que vai para o gol no lugar dele" : "Clique no jogador que vai trocar de posição com ele",
                {board.x + 20, board.y + board.height - 54, board.width - 40, 30}, ::rsf::ts(Face::Heading, 22, theme::cyan),
                HAlign::Center);
}

// ---------------------------------------------------------------------------
// The side panel: formation, the player chosen, his role, the bench
// ---------------------------------------------------------------------------
void TacticsDialog::drawSide(App&, Rectangle side) {
  Ui& u = ui();
  const TeamState& ts = m_.teams[static_cast<size_t>(team_)];
  // formation
  const auto& all = formations();
  int fi = 0;
  for (size_t k = 0; k < all.size(); ++k)
    if (ts.formation && all[k].id == ts.formation->id) fi = static_cast<int>(k);
  int d = widgets::selector(wid("tac.form"), {side.x, side.y, 470, 60}, "Formação", all[static_cast<size_t>(fi)].name);
  if (d != 0) {
    fi = (fi + d + static_cast<int>(all.size())) % static_cast<int>(all.size());
    m_.setFormation(team_, all[static_cast<size_t>(fi)]);
    flash("Formação " + all[static_cast<size_t>(fi)].name + ": cada um no lugar em que rende mais.", true);
  }
  widgets::ButtonOpts rb;
  rb.icon = Icon::Refresh;
  rb.textSize = 22;
  rb.enabled = ts.shapeEdited;
  rb.disabledReason = "A formação não foi ajustada.";
  if (widgets::button(wid("tac.reset"), {side.x + 486, side.y, 250, 60}, "Restaurar", rb) && ts.formation) {
    m_.setFormation(team_, *ts.formation);
    flash("Formação restaurada.", true);
  }
  // substitutions made / left
  std::string subs = str::fmt("SUBSTITUIÇÕES %d/%d", ts.subsMade, kMaxSubstitutions);
  std::string stops = str::fmt("PARADAS %d/%d", ts.subStops, kMaxSubstitutionStops);
  drawTextBox(subs, {side.x + 752, side.y, side.width - 752, 30}, ::rsf::ts(Face::Heading, 22, theme::limeText), HAlign::Right);
  drawTextBox(stops, {side.x + 752, side.y + 30, side.width - 752, 30}, ::rsf::ts(Face::Heading, 20, theme::textSoft), HAlign::Right);

  Rectangle body{side.x, side.y + 80, side.width, side.height - 80};
  int player = selected_ >= 0 ? (selected_ == 0 ? m_.keeperOf(team_) : m_.playerInSlot(team_, selected_)) : -1;
  if (player < 0) {
    widgets::panel(body);
    drawTextBox("Escolha um jogador no campo", draw::shrink(body, 30), ::rsf::ts(Face::Heading, 28, theme::textMuted), HAlign::Center);
    return;
  }
  drawPlayerCard({body.x, body.y, body.width, 150}, player, selected_);
  drawRoles({body.x, body.y + 166, body.width, 200}, selected_);
  drawBench({body.x, body.y + 382, body.width, body.height - 382}, player, selected_);
  (void)u;
}

void TacticsDialog::drawPlayerCard(Rectangle r, int i, int slot) {
  const MatchPlayer& p = m_.players[i];
  const TeamSheet& sheet = m_.config().teams[static_cast<size_t>(team_)];
  widgets::card(r, Color{24, 30, 46, 235});
  drawPlayerAvatar(p.info, p.keeper ? &sheet.keeperKit : &sheet.kit, {r.x + 12, r.y + 12, r.height - 24, r.height - 24});
  float x = r.x + r.height + 4;
  Pos pos = slot == 0 ? Pos::GK : m_.slotPos(team_, slot);
  std::string head = (p.info.number > 0 ? std::to_string(p.info.number) + "  " : std::string()) + utf8::upper(nameOf(p.info));
  drawTextBox(head, {x, r.y + 14, r.width - (x - r.x) - 150, 40}, ::rsf::ts(Face::Display, 32, theme::text), HAlign::Left, VAlign::Middle, 20);
  drawTextBox(longPos(pos) + (p.yellows > 0 ? "  ·  amarelado" : ""), {x, r.y + 58, r.width - (x - r.x) - 150, 30},
              ::rsf::ts(Face::BodySemi, 22, p.yellows > 0 ? Color{250, 210, 40, 255} : theme::textSoft), HAlign::Left);
  // breath (it slows him down when low), and how far a rest still brings it back
  Rectangle bar{x, r.y + 104, 300, 14};
  const float e = std::clamp(p.energy, 0.0f, 1.0f), back = std::clamp(p.reserve, e, 1.0f);
  auto pct = [](float v) { return static_cast<int>(std::lround(100.0f * v)); };
  drawTextBox("FÔLEGO", {x, r.y + 84, 90, 18}, ::rsf::ts(Face::Heading, 16, theme::textMuted), HAlign::Left);
  drawTextBox(str::fmt("%d%%  ·  RECUPERA ATÉ %d%%", pct(e), pct(back)), {x + 90, r.y + 84, bar.width - 90, 18},
              ::rsf::ts(Face::Heading, 16, theme::textMuted), HAlign::Right);
  widgets::progressBar(bar, e, breathColor(e), Color{255, 255, 255, 30});
  drawBreathMark(bar, p, 1.0f);
  int rating = ratingInSlot(p.info, pos);
  widgets::ratingBox({r.x + r.width - 160, r.y + 18, 140, 112}, rating, "NA POSIÇÃO", rating >= p.info.overall());
  // swap places with another player
  if (slot >= 0 && !p.leaving) {
    widgets::ButtonOpts so;
    so.icon = Icon::Swap;
    so.textSize = 20;
    so.style = swapMode_ ? widgets::Style::Primary : widgets::Style::Secondary;
    if (widgets::button(wid("tac.swap"), {x + 320, r.y + 88, 260, 48}, swapMode_ ? "Escolha no campo" : "Trocar de posição", so))
      swapMode_ = !swapMode_;
  }
}

void TacticsDialog::drawRoles(Rectangle r, int slot) {
  Pos pos = slot == 0 ? Pos::GK : m_.slotPos(team_, slot);
  PlayerRole cur = m_.slotRole(team_, slot == 0 ? 0 : slot);
  drawTextBox("FUNÇÃO  ·  " + utf8::upper(longPos(pos)), {r.x, r.y, r.width, 30}, ::rsf::ts(Face::Heading, 22, theme::limeText), HAlign::Left);
  auto roles = rolesFor(pos);
  float gap = 12.0f;
  float bw = (r.width - gap * static_cast<float>(roles.size() - 1)) / static_cast<float>(roles.size());
  for (size_t k = 0; k < roles.size(); ++k) {
    widgets::ButtonOpts bo;
    bo.style = roles[k] == cur ? widgets::Style::Primary : widgets::Style::Secondary;
    bo.textSize = 22;
    if (roles[k] == cur) bo.icon = Icon::Check;
    if (widgets::button(wid("tac.role", static_cast<int>(k)), {r.x + static_cast<float>(k) * (bw + gap), r.y + 38, bw, 60}, roleName(roles[k]), bo) &&
        roles[k] != cur) {
      if (m_.setSlotRole(team_, slot, roles[k])) flash(std::string("Função: ") + roleName(roles[k]) + ".", true);
      cur = roles[k];
    }
  }
  drawWrapped(roleDescription(cur), {r.x + 4, r.y + 110, r.width - 8, 84}, ::rsf::ts(Face::Body, 23, theme::textSoft), 30);
}

void TacticsDialog::drawBench(Rectangle r, int out, int slot) {
  Ui& u = ui();
  const TeamState& ts = m_.teams[static_cast<size_t>(team_)];
  const TeamSheet& sheet = m_.config().teams[static_cast<size_t>(team_)];
  const MatchPlayer& op = m_.players[out];
  // a substitution already asked for him
  for (const PendingSub& s : m_.pendingSubs()) {
    if (s.out != out) continue;
    const Player& in = ts.bench[static_cast<size_t>(s.bench)];
    widgets::card(r, Color{24, 30, 46, 235});
    drawTextBox(s.started ? "SUBSTITUIÇÃO EM ANDAMENTO" : "SUBSTITUIÇÃO PEDIDA", {r.x + 24, r.y + 18, r.width - 48, 32},
                ::rsf::ts(Face::Heading, 24, theme::warning), HAlign::Left);
    drawTextBox("Sai " + nameOf(op.info) + ", entra " + nameOf(in) + ".", {r.x + 24, r.y + 58, r.width - 48, 36},
                ::rsf::ts(Face::BodySemi, 26, theme::text), HAlign::Left, VAlign::Middle, 18);
    drawWrapped(s.started ? "Ele está saindo pelo ponto mais próximo da linha; o reserva entra pelo meio-campo."
                          : "Ela é feita na próxima parada do jogo: ele sai pelo ponto mais próximo da linha e o reserva entra pelo meio-campo.",
                {r.x + 24, r.y + 104, r.width - 48, 90}, ::rsf::ts(Face::Body, 22, theme::textSoft), 28);
    if (!s.started) {
      widgets::ButtonOpts co;
      co.icon = Icon::Close;
      if (widgets::button(wid("tac.cancel"), {r.x + 24, r.y + 200, 320, 58}, "Cancelar substituição", co)) {
        m_.cancelSubstitution(team_, out);
        flash("Substituição cancelada.", true);
      }
    }
    return;
  }
  bool halfTime = m_.phase() == Phase::HalfTime;
  drawTextBox("SUBSTITUIR POR", {r.x, r.y, 400, 30}, ::rsf::ts(Face::Heading, 22, theme::limeText), HAlign::Left);
  drawTextBox(halfTime ? "no intervalo: na hora" : "na próxima parada do jogo", {r.x + 300, r.y, r.width - 300, 30},
              ::rsf::ts(Face::Body, 20, theme::textMuted), HAlign::Right);
  Rectangle view{r.x, r.y + 38, r.width, r.height - 38};
  if (ts.bench.empty()) {
    drawTextBox("Sem reservas no banco", view, ::rsf::ts(Face::Body, 24, theme::textMuted), HAlign::Center);
    return;
  }
  if (op.leaving) return;
  Pos pos = slot == 0 ? Pos::GK : m_.slotPos(team_, slot);
  const int cols = 2;
  float cw = (view.width - 12) / cols, ch = 72;
  int rows = (static_cast<int>(ts.bench.size()) + cols - 1) / cols;
  float content = rows * (ch + 10);
  u.beginScrollRegion(wid("tac.bench"), view, benchScroll_, content);
  canvas::pushClip(view);
  for (size_t b = 0; b < ts.bench.size(); ++b) {
    int col = static_cast<int>(b) % cols, row = static_cast<int>(b) / cols;
    Rectangle cr{view.x + col * (cw + 12), view.y + row * (ch + 10) - benchScroll_, cw, ch};
    const Player& bp = ts.bench[b];
    bool used = ts.benchUsed[b];
    bool asked = false;
    for (const PendingSub& s : m_.pendingSubs()) asked = asked || (s.team == team_ && s.bench == static_cast<int>(b));
    WidgetId id = wid("tac.benchp", static_cast<int>(b));
    bool foc = !used && !asked && u.focusable(id, cr);
    bool act = !used && !asked && u.activated(id, cr);
    views::benchCard(bp, bp.isGoalkeeper() ? &sheet.keeperKit : &sheet.kit, cr, ratingInSlot(bp, pos), foc, false);
    if (used || asked) {
      draw::rounded(cr, 6, Color{8, 10, 18, 170});
      // left of the rating column of the card
      drawTextBox(used ? "JÁ ENTROU" : "PEDIDO", {cr.x + cr.width * 0.42f, cr.y, cr.width * 0.58f - 86, cr.height},
                  ::rsf::ts(Face::Heading, 22, theme::textSoft), HAlign::Right);
    }
    if (act) {
      SubCheck res = m_.requestSubstitution(team_, out, static_cast<int>(b));
      if (res == SubCheck::Ok) {
        u.cue(Cue::Confirm);
        flash(halfTime ? "Substituição feita: " + nameOf(bp) + " entra no lugar de " + nameOf(op.info) + "."
                       : "Substituição pedida: " + nameOf(bp) + " entra na próxima parada.",
              true);
      } else {
        u.cue(Cue::Back);
        flash(subCheckMessage(res), false);
      }
    }
  }
  canvas::popClip();
  u.endScrollRegion();
  widgets::scrollbar({view.x + view.width + 4, view.y, 6, view.height}, benchScroll_, content, view.height);
}

std::unique_ptr<Dialog> makeTacticsDialog(Match& m, int team) { return std::make_unique<TacticsDialog>(m, team); }

}  // namespace rsf::matchday
