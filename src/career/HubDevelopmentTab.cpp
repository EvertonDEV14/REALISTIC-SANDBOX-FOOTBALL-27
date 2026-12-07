#include <algorithm>

#include "career/HubState.hpp"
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

void prospectDetail(App& app, State& s, const Player& p, Rectangle r) {
  widgets::panel(r);
  const Kit* kit = managedKit(app, s);
  float x = r.x + 32, w = r.width - 64, y = r.y + 28;
  drawPlayerAvatar(p, kit, {x, y, 140, 140});
  float tx = x + 164, tw = w - 164;
  drawTextBox(views::positionsLabel(p), {tx, y + 4, tw, 30}, ts(Face::Heading, 26, theme::cyan), HAlign::Left);
  drawTextBox(p.name, {tx, y + 36, tw, 50}, ts(Face::Display, 44, theme::lime), HAlign::Left, VAlign::Middle, 26);
  const Country* nat = app.db().country(p.nationality);
  drawFlag(nat, {tx, y + 98, 42, 28});
  drawTextBox((nat ? nat->name : p.nationality) + "  •  " + views::ageLabel(p, s.career.currentDate), {tx + 54, y + 96, tw - 54, 32},
              ts(Face::BodyMedium, 23, theme::textSoft), HAlign::Left, VAlign::Middle, 16);
  y += 172;

  int ovr = p.overall(), pot = std::max(p.potential, ovr);
  widgets::ratingBox({x, y, 130, 112}, ovr, "GER");
  drawIcon(Icon::ArrowRight, {x + 160, y + 36, 44, 44}, theme::textSoft);
  widgets::ratingBox({x + 230, y, 130, 112}, pot, "POT", true);
  float ix = x + 400, iw = w - 400;
  drawTextBox("MARGEM DE EVOLUÇÃO", {ix, y + 6, iw, 24}, ts(Face::Label, 20, theme::textMuted), HAlign::Left);
  drawTextBox(pot > ovr ? str::fmt("+%d", pot - ovr) : std::string("No auge"), {ix, y + 30, iw, 50},
              ts(Face::Display, 46, theme::limeText), HAlign::Left);
  {
    TextStyle bs = ts(Face::Heading, 20, theme::textSoft);
    std::string from = utf8::upper(ratingModel().bandLabel(ovr)), to = utf8::upper(ratingModel().bandLabel(pot));
    float fw = std::min(textWidth(from, bs), iw * 0.45f);
    drawTextBox(from, {ix, y + 80, fw, 28}, bs, HAlign::Left, VAlign::Middle, 14);
    drawIcon(Icon::ChevronRight, {ix + fw + 6, y + 84, 20, 20}, theme::limeText);
    drawTextBox(to, {ix + fw + 32, y + 80, iw - fw - 32, 28}, ts(Face::Heading, 20, theme::limeText), HAlign::Left, VAlign::Middle, 14);
  }
  y += 136;
  growthBar({x, y, w, 14}, ovr, pot, false);
  y += 44;

  widgets::sectionTitle({x - 6, y, w + 6, 40}, "Plano de desenvolvimento");
  y += 56;
  widgets::button(wid("hub.d.plan"), {x, y, 420, 62}, "Definir plano de treino",
                  {widgets::Style::Secondary, Icon::Chart, false,
                   "Os planos de treino individuais serão implementados em uma etapa futura."});
  widgets::badge({x + 436, y + 17, 96, 28}, "Futuro", theme::panelLighter, theme::textSoft);
  y += 86;
  drawWrapped("O potencial é uma estimativa do RSF27 baseada na idade e no nível atual do jogador. A evolução dos jogadores ao "
              "longo da temporada será implementada em uma etapa futura.",
              {x, y, w, r.y + r.height - y - 20}, ts(Face::Body, 21, theme::textMuted), 1.35f);
}

}  // namespace

void developmentTab(App& app, State& s, Rectangle area) {
  Ui& u = ui();
  Rectangle panel{area.x, area.y, 1010, area.height};
  widgets::panel(panel);
  widgets::sectionTitle({panel.x + 20, panel.y + 16, panel.width - 40, 40}, "Jovens do elenco",
                        str::fmt("%zu jogador(es) de até 23 anos", s.prospects.size()));
  Rectangle head{panel.x + 12, panel.y + 68, panel.width - 24, 36};
  draw::rect(head, Color{12, 16, 30, 220});
  TextStyle hs = ts(Face::Heading, 20, theme::textMuted);
  drawTextBox("POS", {head.x + 8, head.y, 70, head.height}, hs, HAlign::Center);
  drawTextBox("NOME", {head.x + 92, head.y, 300, head.height}, hs, HAlign::Left);
  drawTextBox("IDADE", {head.x + 470, head.y, 70, head.height}, hs, HAlign::Center);
  drawTextBox("GER", {head.x + 545, head.y, 64, head.height}, hs, HAlign::Center);
  drawTextBox("POT", {head.x + 612, head.y, 64, head.height}, hs, HAlign::Center);
  drawTextBox("EVOLUÇÃO", {head.x + 692, head.y, 200, head.height}, hs, HAlign::Left);

  Rectangle listR{panel.x + 12, head.y + head.height + 4, panel.width - 24, panel.y + panel.height - head.y - head.height - 20};
  WidgetId id = wid("hub.d.list");
  u.setDefaultFocus(id);
  const Kit* kit = managedKit(app, s);
  if (s.prospects.empty()) {
    drawTextBox("Nenhum jogador de até 23 anos com data de nascimento verificada.", listR, ts(Face::Heading, 26, theme::textMuted),
                HAlign::Center);
  }
  widgets::list(id, listR, static_cast<int>(s.prospects.size()), 64, s.devList, [&](int i, Rectangle row, bool selected, bool focused) {
    const Player& p = s.career.squad[static_cast<size_t>(s.prospects[static_cast<size_t>(i)])];
    bool hot = selected && focused;
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, fill);
    Color text = hot ? theme::textOnLime : theme::text;
    drawTextBox(posCode(p.mainPos()), {row.x + 8, row.y, 70, row.height}, ts(Face::Heading, 24, hot ? theme::textOnLime : theme::cyan),
                HAlign::Center);
    float as = row.height - 14;
    drawPlayerAvatar(p, kit, {row.x + 90, row.y + 7, as, as});
    float nx = row.x + 90 + as + 14;
    drawTextBox(views::compactName(p, row.x + 460 - nx, 24, Face::BodySemi), {nx, row.y, row.x + 460 - nx, row.height},
                ts(Face::BodySemi, 24, text), HAlign::Left);
    auto age = p.age(s.career.currentDate);
    drawTextBox(age ? std::to_string(*age) : std::string("–"), {row.x + 470, row.y, 70, row.height}, ts(Face::BodySemi, 24, text),
                HAlign::Center);
    widgets::ratingPill({row.x + 552, row.y + (row.height - 32) / 2, 50, 32}, p.overall());
    int pot = std::max(p.potential, p.overall());
    drawTextBox(std::to_string(pot), {row.x + 612, row.y, 64, row.height},
                ts(Face::Heading, 26, hot ? theme::textOnLime : theme::ratingColor(pot)), HAlign::Center);
    growthBar({row.x + 692, row.y + row.height / 2 - 5, 200, 10}, p.overall(), pot, hot);
    drawTextBox(pot > p.overall() ? str::fmt("+%d", pot - p.overall()) : std::string("–"), {row.x + 900, row.y, 70, row.height},
                ts(Face::Heading, 24, hot ? theme::textOnLime : theme::limeText), HAlign::Left);
  });

  Rectangle detail{area.x + 1034, area.y, area.width - 1034, area.height};
  if (!s.prospects.empty()) {
    int sel = std::clamp(s.devList.selected, 0, static_cast<int>(s.prospects.size()) - 1);
    prospectDetail(app, s, s.career.squad[static_cast<size_t>(s.prospects[static_cast<size_t>(sel)])], detail);
  } else {
    widgets::panel(detail);
  }
}

}  // namespace rsf::hub
