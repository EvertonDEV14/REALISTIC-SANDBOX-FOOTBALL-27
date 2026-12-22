#include <algorithm>

#include "career/HubState.hpp"
#include "career/Press.hpp"
#include "career/Sponsors.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"

namespace rsf::hub {

namespace {

Icon categoryIcon(const std::string& category) {
  if (category == "board") return Icon::Briefcase;
  if (category == "staff") return Icon::Users;
  if (category == "calendar") return Icon::Calendar;
  return Icon::Info;
}

void messageView(const InboxMessage& m, Rectangle r) {
  widgets::panel(r);
  float x = r.x + 32, w = r.width - 64, y = r.y + 28;
  drawIcon(categoryIcon(m.category), {x, y, 40, 40}, theme::cyan);
  drawTextBox(m.from, {x + 54, y, w - 260, 40}, ts(Face::Heading, 28, theme::cyan), HAlign::Left, VAlign::Middle, 18);
  drawTextBox(m.date.br(), {x + w - 200, y, 200, 40}, ts(Face::Label, 22, theme::textMuted), HAlign::Right);
  y += 60;
  TextStyle title = ts(Face::Display, 42, theme::text);
  float th = drawWrapped(m.subject, {x, y, w, 110}, title, 1.1f);
  y += th + 18;
  draw::rect({x, y, w, 1}, Color{255, 255, 255, 30});
  y += 22;
  drawWrapped(m.body, {x, y, w, r.y + r.height - y - 24}, ts(Face::Body, 25, theme::textSoft), 1.4f);
}

void financesPanel(App& app, State& s, Rectangle r) {
  const CareerFinances& f = s.career.finances;
  widgets::panel(r);
  float x = r.x + 26, w = r.width - 52, y = r.y + 16;
  widgets::sectionTitle({x - 6, y, w + 6, 40}, "Finanças");
  y += 56;
  auto item = [&](const char* label, const std::string& value, Color c) {
    drawTextBox(label, {x, y, w, 24}, ts(Face::Label, 20, theme::textMuted), HAlign::Left);
    drawTextBox(value, {x, y + 24, w, 44}, ts(Face::Display, 38, c), HAlign::Left, VAlign::Middle, 24);
    y += 80;
  };
  item("ORÇAMENTO DE TRANSFERÊNCIAS", str::money(f.transferBudget, f.currency), theme::lime);
  item("ORÇAMENTO SALARIAL (SEMANAL)", str::money(f.wageBudgetWeekly, f.currency), theme::text);
  item("FOLHA SALARIAL (SEMANAL)", str::money(f.wagesWeekly, f.currency), theme::text);
  float used = f.wageBudgetWeekly > 0 ? static_cast<float>(f.wagesWeekly / f.wageBudgetWeekly) : 0.0f;
  widgets::progressBar({x, y - 12, w, 10}, used, used > 0.95f ? theme::warning : theme::cyan, Color{255, 255, 255, 24});
  drawTextBox(str::fmt("%d%% do orçamento salarial em uso", static_cast<int>(used * 100 + 0.5f)), {x, y + 2, w, 24},
              ts(Face::Body, 19, theme::textMuted), HAlign::Left);
  y += 40;
  item("SALDO", str::money(f.balance, f.currency), theme::text);

  widgets::sectionTitle({x - 6, y, w + 6, 40}, "Diretoria");
  y += 52;
  drawTextBox("OBJETIVO DA TEMPORADA", {x, y, w, 24}, ts(Face::Label, 20, theme::textMuted), HAlign::Left);
  drawWrapped(s.career.objective, {x, y + 26, w, 64}, ts(Face::Heading, 28, theme::cyan), 1.1f);
  y += 96;
  drawTextBox("EXIGÊNCIA", {x, y, w, 24}, ts(Face::Label, 20, theme::textMuted), HAlign::Left);
  drawTextBox(boardStrictnessLabel(s.career.boardStrictness), {x, y + 24, w, 32}, ts(Face::BodySemi, 24, theme::text), HAlign::Left);
  drawWrapped("Valores estimados pelo RSF27 a partir da força do elenco; não são dados financeiros reais dos clubes.",
              {x, r.y + r.height - 70, w, 60}, ts(Face::Body, 18, theme::textMuted), 1.25f);
  (void)app;
}

// ---------------------------------------------------------------------------
// The sponsors (item 2.5)
// ---------------------------------------------------------------------------
// The deal of a slot in force this season.
void dealCard(const CareerSave& c, const SponsorDeal& d, Rectangle r) {
  draw::rounded(r, 10, Color{12, 16, 30, 230});
  draw::rect({r.x, r.y + 10, 6, r.height - 20}, theme::lime);
  const float x = r.x + 24, w = r.width - 44;
  float y = r.y + 16;
  drawTextBox(d.brand, {x, y, w, 46}, ts(Face::Display, 38, theme::lime), HAlign::Left, VAlign::Middle, 22);
  y += 48;
  drawTextBox(utf8::upper(d.sector), {x, y, w, 24}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
  y += 34;
  const int left = career::seasonsLeft(c, d);
  drawTextBox(str::money(d.perSeason, c.finances.currency) + " por temporada" + str::fmt("  \xE2\x80\xA2  %d temporada(s) restante(s)", left),
              {x, y, w, 30}, ts(Face::BodySemi, 22, theme::text), HAlign::Left, VAlign::Middle, 14);
  y += 34;
  drawTextBox("Recebido nesta temporada: " + str::money(d.paidThisSeason, c.finances.currency) + " de " +
                  str::money(d.dueThisSeason, c.finances.currency),
              {x, y, w, 28}, ts(Face::Body, 19, theme::textSoft), HAlign::Left, VAlign::Middle, 13);
  y += 40;
  drawTextBox("META DA TEMPORADA", {x, y, w, 24}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
  y += 26;
  drawWrapped(career::sponsorGoalText(c, d), {x, y, w, 56}, ts(Face::Heading, 23, theme::cyan), 1.15f);
  y += 60;
  const career::GoalProgress g = career::sponsorProgress(c, d);
  std::string state;
  Color sc = theme::text;
  if (!g.applies) {
    state = "O clube não disputa a competição da meta nesta temporada.";
    sc = theme::textMuted;
  } else if (d.metSeason == c.seasonNumber || g.met) {
    state = "Meta cumprida: bônus de " + str::money(d.bonus, c.finances.currency) + (d.metSeason == c.seasonNumber ? " recebido." : " ao fim.");
    sc = theme::limeText;
  } else if (g.failed || d.missedSeason == c.seasonNumber) {
    state = "Meta perdida" + (d.cutIfMissed > 0 ? str::fmt(": a próxima temporada paga %d%% menos.", static_cast<int>(d.cutIfMissed * 100 + 0.5))
                                               : std::string("."));
    sc = theme::warning;
  } else {
    std::u32string first = utf8::decode(g.text);  // the progress starts the line: capitalised
    if (!first.empty()) first[0] = utf8::toUpper(first[0]);
    state = utf8::encode(first) + "  \xE2\x80\xA2  bônus de " + str::money(d.bonus, c.finances.currency);
  }
  if (g.applies && g.target > 0 && d.goalKind != "position" && d.goalKind != "stage" && d.goalKind != "unbeaten")
    widgets::progressBar({x, y + 4, w, 10}, std::clamp(static_cast<float>(g.now) / static_cast<float>(g.target), 0.0f, 1.0f),
                         g.met ? theme::lime : theme::cyan, Color{255, 255, 255, 24});
  y += 22;
  drawWrapped(state, {x, y, w, r.y + r.height - y - 10}, ts(Face::BodySemi, 20, sc), 1.25f);
}

// An offer for an empty slot, with its buttons; returns true when something changed.
bool offerCard(App& app, State& s, const SponsorDeal& d, Rectangle r, int index) {
  CareerSave& c = s.career;
  draw::rounded(r, 10, Color{22, 28, 44, 235});
  draw::roundedOutline(r, 10, 1.0f, theme::panelBorder);
  const float x = r.x + 18, w = r.width - 36;
  float y = r.y + 10;
  drawTextBox(d.brand, {x, y, w - 150, 34}, ts(Face::Heading, 27, theme::text), HAlign::Left, VAlign::Middle, 16);
  drawTextBox(utf8::upper(d.sector), {x + w - 150, y, 150, 34}, ts(Face::Label, 16, theme::textMuted), HAlign::Right, VAlign::Middle, 11);
  y += 36;
  drawTextBox(str::money(d.perSeason, c.finances.currency) + str::fmt(" por temporada  \xE2\x80\xA2  %d temporada(s)", d.seasons), {x, y, w, 26},
              ts(Face::BodySemi, 20, theme::limeText), HAlign::Left, VAlign::Middle, 13);
  y += 28;
  std::string terms = "Meta: " + career::sponsorGoalText(c, d) + "  \xE2\x80\xA2  bônus " + str::money(d.bonus, c.finances.currency);
  if (d.cutIfMissed > 0) terms += str::fmt("  \xE2\x80\xA2  corte de %d%% se não cumprir", static_cast<int>(d.cutIfMissed * 100 + 0.5));
  drawWrapped(terms, {x, y, w, 48}, ts(Face::Body, 18, theme::textSoft), 1.2f);
  const float by = r.y + r.height - 50;
  drawTextBox("Até " + d.offerExpires.br(), {x, by, 140, 40}, ts(Face::Label, 17, theme::textMuted), HAlign::Left);
  widgets::ButtonOpts yes;
  yes.style = widgets::Style::Primary;
  yes.textSize = 20;
  const std::string id = d.id, brand = d.brand;
  if (widgets::button(wid("hub.o.sign", index), {x + w - 300, by, 160, 42}, "Assinar", yes)) {
    const std::string why = career::signSponsor(app.db(), c, id);
    if (why.empty()) app.toast("Contrato assinado com " + brand + ".", ToastKind::Success);
    else app.toast(why, ToastKind::Warning);
    s.dirty = s.autosave = true;
    return true;
  }
  widgets::ButtonOpts no;
  no.textSize = 20;
  if (widgets::button(wid("hub.o.decline", index), {x + w - 130, by, 130, 42}, "Recusar", no)) {
    career::declineSponsor(c, id);
    s.dirty = true;
    return true;
  }
  return false;
}

void sponsorsView(App& app, State& s, Rectangle area) {
  CareerSave& c = s.career;
  const float gap = 16;
  const float colW = (area.width - 2 * gap) / 3;
  int index = 0;
  for (int k = 0; k < 3; ++k) {
    const std::string slot = career::kSponsorSlots[k];
    Rectangle col{area.x + static_cast<float>(k) * (colW + gap), area.y, colW, area.height};
    widgets::panel(col);
    widgets::sectionTitle({col.x + 16, col.y + 12, col.width - 32, 40}, career::sponsorSlotName(slot));
    Rectangle inner{col.x + 14, col.y + 64, col.width - 28, col.height - 78};
    if (const SponsorDeal* d = career::activeSponsor(c, slot)) {
      dealCard(c, *d, {inner.x, inner.y, inner.width, std::min(inner.height, 420.0f)});
      continue;
    }
    std::vector<const SponsorDeal*> offers;
    for (const SponsorDeal& d : c.sponsors)
      if (!d.signedDeal && d.slot == slot && !(d.offerExpires < c.currentDate)) offers.push_back(&d);
    if (offers.empty()) {
      drawWrapped("Sem patrocinador. Novas propostas chegam pela caixa de entrada ao longo da temporada (o mercado procura o clube "
                  "às segundas-feiras).",
                  {inner.x + 20, inner.y + 30, inner.width - 40, 160}, ts(Face::Heading, 22, theme::textMuted), 1.3f, HAlign::Center);
      continue;
    }
    drawTextBox("SEM PATROCINADOR: PROPOSTAS", {inner.x, inner.y, inner.width, 28}, ts(Face::Label, 18, theme::warning), HAlign::Left);
    const float cardH = std::min(176.0f, (inner.height - 34 - 10 * static_cast<float>(offers.size() - 1)) / static_cast<float>(offers.size()));
    float y = inner.y + 34;
    for (const SponsorDeal* d : offers) {
      if (offerCard(app, s, *d, {inner.x, y, inner.width, cardH}, index++)) return;  // the list changed
      y += cardH + 10;
    }
  }
}

}  // namespace

void officeTab(App& app, State& s, Rectangle area) {
  const std::vector<std::string> views = {"Caixa de entrada", "Patrocínios"};
  int sponsorOffers = 0;
  for (const SponsorDeal& d : s.career.sponsors) sponsorOffers += !d.signedDeal && !(d.offerExpires < s.career.currentDate) ? 1 : 0;
  segmented("hub.o.view", {area.x, area.y, 640, 54}, views, s.officeView, {s.career.unreadCount(), sponsorOffers});
  const CareerSave& c = s.career;
  drawTextBox("Patrocínios na temporada: " + str::money(career::sponsorIncomeSeason(c), c.finances.currency) +
                  str::fmt("     Torcida: %s (%d)     Diretoria: %d", career::fanMoodLabel(c.press.fanSupport), c.press.fanSupport, c.boardConfidence),
              {area.x + 660, area.y, area.width - 660, 54}, ts(Face::BodySemi, 22, theme::textSoft), HAlign::Right, VAlign::Middle, 14);
  area.y += 64;
  area.height -= 64;
  if (s.officeView == 1) {
    sponsorsView(app, s, area);
    return;
  }
  Ui& u = ui();
  auto order = inboxOrder(s);
  Rectangle inbox{area.x, area.y, 600, area.height};
  widgets::panel(inbox);
  int unread = s.career.unreadCount();
  widgets::sectionTitle({inbox.x + 20, inbox.y + 16, inbox.width - 40, 40}, "Caixa de entrada",
                        unread ? str::fmt("%d não lida(s)", unread) : std::string("Tudo lido"));
  Rectangle listR{inbox.x + 12, inbox.y + 68, inbox.width - 24, inbox.height - 80};
  WidgetId id = wid("hub.o.inbox");
  u.setDefaultFocus(id);
  widgets::list(id, listR, static_cast<int>(order.size()), 96, s.inboxList, [&](int i, Rectangle row, bool selected, bool focused) {
    const InboxMessage& m = s.career.inbox[static_cast<size_t>(order[static_cast<size_t>(i)])];
    bool hot = selected && focused;
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y + 2, row.width, row.height - 4}, fill);
    if (!m.read) draw::circle({row.x + 18, row.y + row.height / 2}, 7, hot ? theme::textOnLime : theme::lime);
    Color text = hot ? theme::textOnLime : theme::text;
    Color soft = hot ? Color{30, 40, 20, 255} : theme::cyan;
    drawIcon(categoryIcon(m.category), {row.x + 36, row.y + 16, 28, 28}, soft);
    drawTextBox(m.from, {row.x + 74, row.y + 12, row.width - 220, 30}, ts(Face::Heading, 22, soft), HAlign::Left);
    drawTextBox(m.date.br(), {row.x + row.width - 150, row.y + 12, 136, 30}, ts(Face::Label, 19, hot ? soft : theme::textMuted),
                HAlign::Right);
    drawTextBox(m.subject, {row.x + 36, row.y + 48, row.width - 52, 36}, ts(m.read ? Face::BodyMedium : Face::BodyBold, 23, text),
                HAlign::Left, VAlign::Middle, 16);
  });
  int sel = std::clamp(s.inboxList.selected, 0, std::max(0, static_cast<int>(order.size()) - 1));
  if (!order.empty()) {
    int msg = order[static_cast<size_t>(sel)];
    if (u.isFocused(id)) markRead(s, msg);
    messageView(s.career.inbox[static_cast<size_t>(msg)], {area.x + 616, area.y, 700, area.height});
  } else {
    Rectangle empty{area.x + 616, area.y, 700, area.height};
    widgets::panel(empty);
    drawTextBox("Nenhuma mensagem", empty, ts(Face::Heading, 30, theme::textMuted), HAlign::Center);
  }
  financesPanel(app, s, {area.x + 1332, area.y, area.width - 1332, area.height});
}

}  // namespace rsf::hub
