// The Treinos tab of the career hub (official Etapa 3, item 2.3): the
// squad's training plan (the focus, the load, the staff's adjustments
// around the matches), its cohesion and the preparation of the next match,
// and the players' development: the young with room to grow (or the whole
// squad), each with an individual plan and the progress of each group of
// attributes. What a day of training does is in career/Training.
#include <algorithm>

#include "career/HubState.hpp"
#include "career/Training.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "players/RatingModel.hpp"
#include "ui/GameViews.hpp"

namespace rsf::hub {

namespace {

void growthBar(Rectangle bar, int ovr, int pot, bool onLime) {
  draw::rounded(bar, bar.height / 2, onLime ? Color{10, 15, 31, 50} : Color{255, 255, 255, 24});
  float tp = std::clamp(pot / 99.0f, 0.0f, 1.0f), to = std::clamp(ovr / 99.0f, 0.0f, 1.0f);
  draw::rounded({bar.x, bar.y, bar.width * tp, bar.height}, bar.height / 2, onLime ? Color{10, 15, 31, 90} : Color{225, 242, 92, 70});
  draw::rounded({bar.x, bar.y, bar.width * to, bar.height}, bar.height / 2, onLime ? theme::textOnLime : theme::ratingColor(ovr));
}

Color focusColor(TrainingFocus f) {
  switch (f) {
    case TrainingFocus::Physical: return theme::warning;
    case TrainingFocus::Attacking: return theme::tabRed;
    case TrainingFocus::Defending: return theme::lightBlue;
    case TrainingFocus::Technical: return theme::cyan;
    case TrainingFocus::Tactical: return theme::violet;
    case TrainingFocus::Recovery: return theme::success;
    case TrainingFocus::MatchPrep: return theme::lime;
  }
  return theme::textSoft;
}

// the chips of the last days: one word each
const char* focusShort(TrainingFocus f) {
  switch (f) {
    case TrainingFocus::Physical: return "Físico";
    case TrainingFocus::Attacking: return "Ofensivo";
    case TrainingFocus::Defending: return "Defensivo";
    case TrainingFocus::Technical: return "Técnico";
    case TrainingFocus::Tactical: return "Tático";
    case TrainingFocus::Recovery: return "Recuperação";
    case TrainingFocus::MatchPrep: return "Preparação";
  }
  return "";
}

int groupAverage(const Player& p, int g) {
  const std::vector<Attr> attrs = career::groupAttributes(g);
  if (attrs.empty()) return 0;
  int sum = 0;
  for (Attr a : attrs) sum += p.attributes.get(a);
  return sum / static_cast<int>(attrs.size());
}

// ---------------------------------------------------------------------------
// The squad's plan
// ---------------------------------------------------------------------------
void planPanel(State& s, Rectangle r) {
  CareerSave& c = s.career;
  TrainingPlan& t = c.training;
  widgets::panel(r);
  const float x = r.x + 20, w = r.width - 40;
  float y = r.y + 14;
  widgets::sectionTitle({x - 6, y, w + 6, 40}, "Plano de treino da equipe",
                        str::fmt("Hoje: %s (%s)", career::trainingFocusName(career::focusToday(c)), career::trainingLoadName(career::loadToday(c))));
  y += 52;
  const float half = (w - 12) / 2;
  int focus = static_cast<int>(t.focus);
  if (int d = widgets::selector(wid("hub.d.focus"), {x, y, half, 54}, "Foco", career::trainingFocusName(t.focus))) {
    focus = (focus + d + kTrainingFocusCount) % kTrainingFocusCount;
    t.focus = static_cast<TrainingFocus>(focus);
    s.dirty = true;
  }
  int load = static_cast<int>(t.load);
  if (int d = widgets::selector(wid("hub.d.load"), {x + half + 12, y, half, 54}, "Carga", career::trainingLoadName(t.load))) {
    load = std::clamp(load + d, 0, kTrainingLoadCount - 1);
    t.load = static_cast<TrainingLoad>(load);
    s.dirty = true;
  }
  y += 62;
  if (widgets::toggle(wid("hub.d.auto"), {x, y, half, 50}, "Ajustes da comissão", t.autoAdjust)) s.dirty = true;
  drawWrapped(t.autoAdjust ? "Recuperação no dia seguinte aos jogos e preparação na véspera; nos outros dias, o plano escolhido."
                           : "O elenco treina o plano escolhido todos os dias (no dia de jogo, só a ativação).",
              {x + half + 12, y + 2, half, 50}, ts(Face::Body, 17, theme::textMuted), 1.2f);
  y += 58;
  drawWrapped(career::trainingFocusDescription(t.focus), {x, y, w, 50}, ts(Face::BodySemi, 19, theme::textSoft), 1.25f);
  y += 54;
  // the cohesion, the preparation, the last days
  drawTextBox("ENTROSAMENTO", {x, y, 200, 24}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
  widgets::progressBar({x + 190, y + 8, 220, 10}, t.cohesion / 100.0f, t.cohesion >= 70 ? theme::lime : t.cohesion >= 45 ? theme::cyan : theme::warning,
                       Color{255, 255, 255, 24});
  drawTextBox(std::to_string(t.cohesion), {x + 420, y, 50, 24}, ts(Face::Heading, 20, theme::text), HAlign::Left);
  int prepared = 0;
  if (auto next = career::nextMatch(c))
    if (t.preparedFor == career::matchKey(c, *next)) prepared = t.prepared;
  drawTextBox(str::fmt("PREPARAÇÃO DO PRÓXIMO JOGO: %d DE 3 DIAS", prepared), {x + 490, y, w - 490, 24}, ts(Face::Label, 18, prepared ? theme::limeText : theme::textMuted),
              HAlign::Right);
  y += 32;
  drawTextBox("ÚLTIMOS DIAS", {x, y, 180, 26}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
  float cx = x + 190;
  for (int f : t.lastDays) {
    const TrainingFocus tf = static_cast<TrainingFocus>(std::clamp(f, 0, kTrainingFocusCount - 1));
    const std::string name = focusShort(tf);
    const float bw = textWidth(utf8::upper(name), ts(Face::Heading, 26 * 0.66f, WHITE)) + 24;  // the badge's own text size
    if (cx + bw > x + w) break;
    widgets::badge({cx, y, bw, 26}, name, focusColor(tf), theme::textOnLime);
    cx += bw + 6;
  }
  if (t.lastDays.empty()) drawTextBox("Nenhum dia de treino ainda.", {cx, y, w - 190, 26}, ts(Face::Body, 17, theme::textMuted), HAlign::Left);
}

// ---------------------------------------------------------------------------
// A player's development
// ---------------------------------------------------------------------------
void playerDetail(App& app, State& s, Player& p, Rectangle r) {
  CareerSave& c = s.career;
  widgets::panel(r);
  const Kit* kit = managedKitFor(app, s, p);
  float x = r.x + 30, w = r.width - 60, y = r.y + 24;
  drawPlayerAvatar(p, kit, {x, y, 120, 120});
  float tx = x + 140, tw = w - 140;
  drawTextBox(views::positionsLabel(p), {tx, y + 2, tw, 28}, ts(Face::Heading, 24, theme::cyan), HAlign::Left, VAlign::Middle, 14);
  drawTextBox(p.name, {tx, y + 32, tw, 46}, ts(Face::Display, 40, theme::lime), HAlign::Left, VAlign::Middle, 24);
  const Country* nat = app.db().country(p.nationality);
  drawFlag(nat, {tx, y + 88, 40, 26});
  drawTextBox((nat ? nat->name : p.nationality) + "  \xE2\x80\xA2  " + views::ageLabel(p, c.currentDate), {tx + 52, y + 86, tw - 52, 30},
              ts(Face::BodyMedium, 22, theme::textSoft), HAlign::Left, VAlign::Middle, 14);
  y += 140;
  const int ovr = p.overall(), pot = std::max(p.potential, ovr);
  widgets::ratingBox({x, y, 110, 96}, ovr, "GER");
  drawIcon(Icon::ArrowRight, {x + 122, y + 32, 34, 34}, theme::textSoft);
  widgets::ratingBox({x + 168, y, 110, 96}, pot, "POT", true);
  SquadStatus& st = career::statusOf(c, p.id);
  const int start = st.training.ovrAtSeasonStart > 0 ? st.training.ovrAtSeasonStart : ovr;
  const float ix = x + 300, iw = w - 300;
  drawTextBox("NA TEMPORADA", {ix, y + 4, iw, 24}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
  drawTextBox(ovr > start ? str::fmt("+%d de geral", ovr - start) : ovr < start ? str::fmt("%d de geral", ovr - start) : std::string("Geral estável"),
              {ix, y + 28, iw, 40}, ts(Face::Display, 34, ovr > start ? theme::limeText : ovr < start ? theme::warning : theme::text), HAlign::Left);
  drawTextBox(str::fmt("%d ponto(s) de atributo nos treinos  \xE2\x80\xA2  margem %s", st.training.growth,
                       pot > ovr ? str::fmt("+%d", pot - ovr).c_str() : "no auge"),
              {ix, y + 68, iw, 26}, ts(Face::Body, 18, theme::textSoft), HAlign::Left, VAlign::Middle, 12);
  y += 110;
  growthBar({x, y, w, 12}, ovr, pot, false);
  y += 26;
  // the individual plan
  const auto& plans = career::individualPlans();
  int pi = 0;
  for (size_t i = 0; i < plans.size(); ++i)
    if (st.training.focus == plans[i].key) pi = static_cast<int>(i);
  if (int d = widgets::selector(wid("hub.d.plan"), {x, y, w, 54}, "Plano individual", plans[static_cast<size_t>(pi)].name)) {
    const int n = static_cast<int>(plans.size());
    int next = (pi + d + n) % n;
    if (!p.isGoalkeeper() && std::string(plans[static_cast<size_t>(next)].key) == "goleiro") next = (next + d + n) % n;  // keepers only
    st.training.focus = plans[static_cast<size_t>(next)].key;
    s.dirty = true;
  }
  y += 64;
  // the groups of attributes: their level and the progress of the training
  const std::vector<int> groups = p.isGoalkeeper() ? std::vector<int>{5, 0, 4} : std::vector<int>{0, 1, 2, 3, 4};
  const float rowH = std::min(40.0f, (r.y + r.height - 70 - y) / static_cast<float>(groups.size()));
  for (int g : groups) {
    drawTextBox(career::attributeGroupName(g), {x, y, 220, rowH}, ts(Face::BodySemi, 20, theme::text), HAlign::Left);
    const int avg = groupAverage(p, g);
    drawTextBox(std::to_string(avg), {x + 220, y, 50, rowH}, ts(Face::Heading, 22, theme::ratingColor(avg)), HAlign::Center);
    const float xp = std::clamp(st.training.xp[static_cast<size_t>(g)] / 100.0f, 0.0f, 1.0f);
    widgets::progressBar({x + 290, y + rowH / 2 - 5, w - 380, 10}, xp, theme::cyan, Color{255, 255, 255, 24});
    drawTextBox(str::fmt("%d%%", static_cast<int>(xp * 100)), {x + w - 80, y, 80, rowH}, ts(Face::Label, 18, theme::textMuted), HAlign::Right);
    y += rowH;
  }
  drawWrapped(str::fmt("Condição %d%%  \xE2\x80\xA2  moral %d. Cada barra é o caminho até +1 em um atributo do grupo; a evolução para no potencial "
                       "(estimativa do RSF27 pela idade e pelo nível).",
                       st.fitness, st.morale),
              {x, r.y + r.height - 62, w, 52}, ts(Face::Body, 17, theme::textMuted), 1.25f);
}

}  // namespace

void developmentTab(App& app, State& s, Rectangle area) {
  Ui& u = ui();
  CareerSave& c = s.career;
  planPanel(s, {area.x, area.y, 1010, 300});

  // the players: the young (best margin first) or the whole squad (best first)
  std::vector<int> order = s.prospects;
  if (s.devWholeSquad) {
    order.resize(c.squad.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return c.squad[static_cast<size_t>(a)].overall() > c.squad[static_cast<size_t>(b)].overall(); });
  }
  Rectangle panel{area.x, area.y + 316, 1010, area.height - 316};
  widgets::panel(panel);
  widgets::sectionTitle({panel.x + 20, panel.y + 12, 560, 40}, s.devWholeSquad ? "Elenco" : "Jovens do elenco",
                        str::fmt("%zu jogador(es)", order.size()));
  bool whole = s.devWholeSquad;
  if (widgets::toggle(wid("hub.d.whole"), {panel.x + panel.width - 400, panel.y + 10, 388, 46}, "Elenco inteiro", whole)) {
    s.devWholeSquad = whole;
    s.devList = widgets::ListState{};
  }
  Rectangle head{panel.x + 12, panel.y + 62, panel.width - 24, 32};
  draw::rect(head, Color{12, 16, 30, 220});
  TextStyle hs = ts(Face::Heading, 18, theme::textMuted);
  drawTextBox("POS", {head.x + 8, head.y, 64, head.height}, hs, HAlign::Center);
  drawTextBox("NOME", {head.x + 84, head.y, 300, head.height}, hs, HAlign::Left);
  drawTextBox("IDADE", {head.x + 400, head.y, 64, head.height}, hs, HAlign::Center);
  drawTextBox("GER", {head.x + 470, head.y, 56, head.height}, hs, HAlign::Center);
  drawTextBox("POT", {head.x + 530, head.y, 56, head.height}, hs, HAlign::Center);
  drawTextBox("PLANO", {head.x + 600, head.y, 160, head.height}, hs, HAlign::Left);
  drawTextBox("TEMP.", {head.x + 760, head.y, 70, head.height}, hs, HAlign::Center);
  drawTextBox("EVOLUÇÃO", {head.x + 840, head.y, 130, head.height}, hs, HAlign::Left);

  Rectangle listR{panel.x + 12, head.y + head.height + 4, panel.width - 24, panel.y + panel.height - head.y - head.height - 16};
  WidgetId id = wid("hub.d.list");
  u.setDefaultFocus(id);
  if (order.empty())
    drawTextBox("Nenhum jogador de até 23 anos com data de nascimento verificada.", listR, ts(Face::Heading, 24, theme::textMuted), HAlign::Center);
  widgets::list(id, listR, static_cast<int>(order.size()), 56, s.devList, [&](int i, Rectangle row, bool selected, bool focused) {
    const Player& p = c.squad[static_cast<size_t>(order[static_cast<size_t>(i)])];
    const SquadStatus* st = career::findStatus(c, p.id);
    bool hot = selected && focused;
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, fill);
    Color text = hot ? theme::textOnLime : theme::text;
    drawTextBox(posCode(p.mainPos()), {row.x + 8, row.y, 64, row.height}, ts(Face::Heading, 22, hot ? theme::textOnLime : theme::cyan), HAlign::Center);
    float as = row.height - 12;
    drawPlayerAvatar(p, managedKitFor(app, s, p), {row.x + 84, row.y + 6, as, as});
    float nx = row.x + 84 + as + 12;
    drawTextBox(views::compactName(p, row.x + 395 - nx, 22, Face::BodySemi), {nx, row.y, row.x + 395 - nx, row.height}, ts(Face::BodySemi, 22, text),
                HAlign::Left);
    auto age = p.age(c.currentDate);
    drawTextBox(age ? std::to_string(*age) : std::string("\xE2\x80\x93"), {row.x + 400, row.y, 64, row.height}, ts(Face::BodySemi, 22, text),
                HAlign::Center);
    widgets::ratingPill({row.x + 474, row.y + (row.height - 30) / 2, 48, 30}, p.overall());
    int pot = std::max(p.potential, p.overall());
    drawTextBox(std::to_string(pot), {row.x + 530, row.y, 56, row.height}, ts(Face::Heading, 24, hot ? theme::textOnLime : theme::ratingColor(pot)),
                HAlign::Center);
    drawTextBox(st ? career::individualPlanName(st->training.focus) : "", {row.x + 600, row.y, 160, row.height},
                ts(Face::BodyMedium, 18, hot ? theme::textOnLime : theme::textSoft), HAlign::Left, VAlign::Middle, 12);
    const int start = st && st->training.ovrAtSeasonStart > 0 ? st->training.ovrAtSeasonStart : p.overall();
    const int delta = p.overall() - start;
    drawTextBox(delta > 0 ? str::fmt("+%d", delta) : delta < 0 ? str::fmt("%d", delta) : std::string("\xE2\x80\x93"), {row.x + 760, row.y, 70, row.height},
                ts(Face::Heading, 22, hot ? theme::textOnLime : delta > 0 ? theme::limeText : delta < 0 ? theme::warning : theme::textMuted), HAlign::Center);
    growthBar({row.x + 840, row.y + row.height / 2 - 5, 130, 10}, p.overall(), pot, hot);
  });

  Rectangle detail{area.x + 1026, area.y, area.width - 1026, area.height};
  if (!order.empty()) {
    int sel = std::clamp(s.devList.selected, 0, static_cast<int>(order.size()) - 1);
    playerDetail(app, s, c.squad[static_cast<size_t>(order[static_cast<size_t>(sel)])], detail);
  } else {
    widgets::panel(detail);
  }
}

}  // namespace rsf::hub
