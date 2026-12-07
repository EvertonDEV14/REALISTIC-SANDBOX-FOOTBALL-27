#include <algorithm>

#include "career/HubState.hpp"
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

}  // namespace

void officeTab(App& app, State& s, Rectangle area) {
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
