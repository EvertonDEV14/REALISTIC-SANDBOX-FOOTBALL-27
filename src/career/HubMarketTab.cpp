// The Mercado tab of the career hub (official Etapa 3, item 2.4): the
// players of the universe (the search and the shortlist), the negotiations
// (the offers made and received), the squad's contracts and the moves of
// the career, under the windows and the budgets. Every button goes through
// career/Market: the clubs and the players answer, nothing is decided by
// the interface.
#include <algorithm>
#include <cmath>

#include "app/Dialogs.hpp"
#include "career/HubState.hpp"
#include "career/Universe.hpp"
#include "career/Market.hpp"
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

using career::moneyFor;

// ---------------------------------------------------------------------------
// Shared helpers (HubState.hpp)
// ---------------------------------------------------------------------------
bool segmented(const char* idBase, Rectangle r, const std::vector<std::string>& labels, int& active, const std::vector<int>& badges) {
  const int n = static_cast<int>(labels.size());
  if (n == 0) return false;
  const int before = active;
  const float gap = 10;
  const float w = (r.width - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
  for (int i = 0; i < n; ++i) {
    widgets::ButtonOpts o;
    o.style = i == active ? widgets::Style::Primary : widgets::Style::Secondary;
    o.textSize = 22;
    std::string label = labels[static_cast<size_t>(i)];
    if (i < static_cast<int>(badges.size()) && badges[static_cast<size_t>(i)] > 0) label += str::fmt("  (%d)", badges[static_cast<size_t>(i)]);
    if (widgets::button(wid(idBase, i), {r.x + static_cast<float>(i) * (w + gap), r.y, w, r.height}, label, o)) active = i;
  }
  return before != active;
}

const Kit* kitOfClub(App& app, const std::string& clubId, const Player& p) {
  const Club* c = clubId.empty() ? nullptr : app.db().club(clubId);
  if (!c) return nullptr;
  if (p.isGoalkeeper())
    if (const Kit* gk = c->goalkeeperKit()) return gk;
  return &c->homeKit();
}

namespace {

constexpr float kRowH = 56;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
std::string clubName(const Database& db, const std::string& id) {
  if (id.empty()) return "Sem clube";
  if (id == career::kRetired) return "Aposentado";
  const Club* c = db.club(id);
  return c ? c->name : id;
}

void crestOrIcon(const Database& db, const std::string& id, Rectangle box) {
  if (const Club* c = id.empty() ? nullptr : db.club(id)) drawClubCrest(*c, box);
  else drawIcon(Icon::User, draw::shrink(box, box.width * 0.18f), theme::textMuted);
}

Color rowFill(int i, bool selected, bool hot) {
  return hot ? theme::lime : (selected ? theme::panelLighter : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
}

// A step for amounts around `v`: 1, 2 or 5 times a power of ten, about v / 40.
double niceStep(double v) {
  if (v <= 1) return 1000;
  const double raw = v / 40.0;
  const double p = std::pow(10.0, std::floor(std::log10(raw)));
  const double m = raw / p;
  return (m < 1.5 ? 1.0 : m < 3.5 ? 2.0 : m < 7.5 ? 5.0 : 10.0) * p;
}
double roundTo(double v, double step) { return step > 0 ? std::round(v / step) * step : v; }

// The market's state changed: the views are worked out again, the career saved.
void changed(State& s) {
  ++s.marketRev;
  s.marketKey.clear();
  s.dirty = s.autosave = true;
  refresh(s);
}

// A player as the market sees him, worked out once per day and change.
const MarketLook& lookAt(App& app, State& s, const std::string& playerId) {
  const CareerSave& c = s.career;
  const std::string key = playerId + "|" + c.currentDate.iso() + str::fmt("|%d|%zu|%zu", s.marketRev, c.world.moves.size(), c.squad.size());
  MarketLook& L = s.look;
  if (L.key == key) return L;
  L = MarketLook{};
  L.key = key;
  const Database& db = app.db();
  auto p = career::careerPlayer(db, c, playerId);
  if (!p) return L;
  L.found = true;
  L.player = *p;
  L.clubId = career::clubOfPlayer(db, c, playerId);
  career::SquadCache squads(db, c);
  if (!L.clubId.empty() && L.clubId != career::kRetired && L.clubId != c.clubId) {
    L.sale = career::saleView(db, c, *p, c.clubId, squads);
  } else {
    L.contract = career::contractOf(db, c, *p, squads);
    L.sale.value = career::marketValue(*p, c.currentDate, L.clubId.empty() ? 1 : std::max(1, career::yearsLeft(c, L.contract)));
  }
  if (!L.clubId.empty()) {
    L.contract = career::contractOf(db, c, *p, squads);
    L.years = career::yearsLeft(c, L.contract);
  }
  if (L.clubId != c.clubId && L.clubId != career::kRetired) L.demand = career::askedWage(db, c, playerId);
  for (const TransferOffer& o : c.world.offers)
    if (o.playerId == playerId && career::offerOpen(o)) L.offerId = o.id;
  return L;
}

// The player's strip at the top of a dialog.
void playerStrip(App& app, const CareerSave& c, const MarketLook& L, Rectangle r) {
  const Player& p = L.player;
  drawPlayerAvatar(p, kitOfClub(app, L.clubId, p), {r.x, r.y, r.height, r.height});
  const float tx = r.x + r.height + 22, tw = r.width - r.height - 22 - 260;
  drawTextBox(views::positionsLabel(p) + "  \xE2\x80\xA2  " + views::ageLabel(p, c.currentDate), {tx, r.y + 2, tw, 28},
              ts(Face::Heading, 22, theme::cyan), HAlign::Left, VAlign::Middle, 14);
  drawTextBox(p.name, {tx, r.y + 32, tw, 46}, ts(Face::Display, 38, theme::lime), HAlign::Left, VAlign::Middle, 22);
  crestOrIcon(app.db(), L.clubId, {tx, r.y + 86, 36, 36});
  drawTextBox(clubName(app.db(), L.clubId), {tx + 46, r.y + 84, tw - 46, 40}, ts(Face::BodySemi, 24, theme::textSoft), HAlign::Left,
              VAlign::Middle, 15);
  widgets::ratingBox({r.x + r.width - 250, r.y + 8, 112, 100}, p.overall(), "GER");
  widgets::ratingBox({r.x + r.width - 126, r.y + 8, 112, 100}, std::max(p.potential, p.overall()), "POT", true);
}

// The answer of the other side, in a box.
void answerBox(const std::string& text, bool good, Rectangle r) {
  if (text.empty()) return;
  draw::rounded(r, 8, Color{12, 16, 30, 230});
  draw::rect({r.x, r.y, 5, r.height}, good ? theme::lime : theme::warning);
  drawIcon(good ? Icon::Check : Icon::Info, {r.x + 18, r.y + 16, 30, 30}, good ? theme::lime : theme::warning);
  drawWrapped(text, {r.x + 60, r.y + 12, r.width - 76, r.height - 20}, ts(Face::BodySemi, 22, theme::text), 1.28f);
}

bool backPressed() {
  Ui& u = ui();
  if (u.interactive() && u.in().pressed(Action::Back)) {
    u.in().consume(Action::Back);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// The player's terms (a transfer: wage and years; a loan: he agrees to come)
// ---------------------------------------------------------------------------
class TermsDialog : public Dialog {
 public:
  TermsDialog(State& s, std::string offerId) : state_(s.self), offerId_(std::move(offerId)) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;
    State& s = *held;
    CareerSave& c = s.career;
    const Database& db = app.db();
    const TransferOffer* o = career::findOffer(c, offerId_);
    if (!o) return false;
    const MarketLook& L = lookAt(app, s, o->playerId);
    if (!L.found) return false;
    const std::string cur = c.finances.currency;
    const bool loan = o->loan;
    if (!init_) {
      init_ = true;
      asked_ = career::fromEur(career::askedWage(db, c, o->playerId), cur);
      wage_ = static_cast<float>(roundTo(asked_, niceStep(asked_)));
      const auto [a, b] = career::yearsWanted(L.player, c.currentDate);
      ymin_ = a;
      ymax_ = b;
      years_ = std::clamp(3, a, b);
      answer_ = o->note;
      good_ = true;
    }
    Rectangle r = drawDialogFrame(1120, 760, loan ? "Empréstimo: a palavra do jogador" : "Contrato do jogador", Icon::Briefcase, theme::lime);
    playerStrip(app, c, L, {r.x, r.y, r.width, 126});
    float y = r.y + 146;
    const float x = r.x, w = r.width;
    const bool open = o->state == "agreed";
    if (open && loan) {
      const double part = L.contract.wageWeekly * o->wageShare;
      std::string text = "O " + clubName(db, o->seller) + " aceita o empréstimo até " + c.seasonEnd.br() + ". Taxa: " +
                         moneyFor(c, o->fee) + str::fmt(". Seu clube paga %d%% do salário: ", static_cast<int>(std::lround(o->wageShare * 100))) +
                         moneyFor(c, part) + " por semana.";
      drawWrapped(text, {x, y, w, 90}, ts(Face::BodySemi, 24, theme::text), 1.3f);
      y += 100;
    } else if (open) {
      drawWrapped(L.player.name + " pede cerca de " + str::money(asked_, cur) + str::fmt(" por semana e aceita contratos de %d a %d temporada(s).", ymin_, ymax_),
                  {x, y, w, 64}, ts(Face::BodySemi, 24, theme::text), 1.3f);
      y += 74;
      const double step = niceStep(asked_);
      widgets::slider(wid("terms.wage"), {x, y, w, 64}, "Salário semanal", wage_, static_cast<float>(roundTo(asked_ * 0.5, step)),
                      static_cast<float>(roundTo(asked_ * 2.0, step)), static_cast<float>(step), str::money(wage_, cur));
      y += 76;
      if (int d = widgets::selector(wid("terms.years"), {x, y, w, 60}, "Duração do contrato",
                                    str::fmt("%d temporada(s): até %d", years_, career::contractEnd(c, years_).year)))
        years_ = std::clamp(years_ + d, 1, 5);
      y += 74;
      const double after = c.finances.wagesWeekly + wage_;
      drawTextBox("Folha salarial com ele: " + str::money(after, cur) + " de " + str::money(c.finances.wageBudgetWeekly, cur) + " por semana",
                  {x, y, w, 30}, ts(Face::BodySemi, 21, after > c.finances.wageBudgetWeekly ? theme::warning : theme::textSoft), HAlign::Left,
                  VAlign::Middle, 14);
      y += 42;
    }
    answerBox(answer_, good_, {x, y, w, r.y + r.height - 84 - y});
    // the buttons
    const float by = r.y + r.height - 64;
    bool close = false;
    if (open) {
      widgets::ButtonOpts go;
      go.style = widgets::Style::Primary;
      go.icon = Icon::Check;
      WidgetId gid = wid("terms.go");
      ui().setDefaultFocus(gid);
      if (widgets::button(gid, {x + w - 380, by, 380, 64}, loan ? "Confirmar empréstimo" : "Oferecer contrato", go)) {
        const std::string name = L.player.name;
        const career::Answer a = career::offerTerms(db, c, offerId_, loan ? 0.0 : career::toEur(wage_, cur), years_);
        answer_ = a.text;
        good_ = a.ok;
        changed(s);
        if (a.ok) {
          app.toast(name + (loan ? " chegou por empréstimo." : " é o novo reforço do clube."), ToastKind::Success);
          openSpecialConference(app, s);  // the presentation, when he is a big signing
          return false;
        }
      }
      widgets::ButtonOpts quit;
      quit.style = widgets::Style::Danger;
      if (widgets::button(wid("terms.quit"), {x + w - 380 - 20 - 260, by, 260, 64}, "Desistir", quit)) {
        career::withdrawOffer(c, offerId_);
        changed(s);
        return false;
      }
    }
    widgets::ButtonOpts back;
    back.icon = Icon::ArrowLeft;
    close = widgets::button(wid("terms.back"), {x, by, 220, 64}, "Fechar", back) || backPressed();
    return !close;
  }

 private:
  std::weak_ptr<State> state_;
  std::string offerId_;
  bool init_ = false;
  double asked_ = 0;
  float wage_ = 0;
  int years_ = 3, ymin_ = 1, ymax_ = 5;
  std::string answer_;
  bool good_ = true;
};

// ---------------------------------------------------------------------------
// An offer to the player's club (a transfer or a loan)
// ---------------------------------------------------------------------------
class OfferDialog : public Dialog {
 public:
  OfferDialog(State& s, std::string playerId, bool loan) : state_(s.self), playerId_(std::move(playerId)), loan_(loan) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;
    State& s = *held;
    CareerSave& c = s.career;
    const Database& db = app.db();
    const MarketLook& L = lookAt(app, s, playerId_);
    if (!L.found) return false;
    const std::string cur = c.finances.currency;
    const double value = career::fromEur(L.sale.value, cur);
    const double step = niceStep(loan_ ? value * 0.1 : value);
    const TransferOffer* o = L.offerId.empty() ? nullptr : career::findOffer(c, L.offerId);
    if (!init_) {
      init_ = true;
      fee_ = static_cast<float>(roundTo(loan_ ? value * 0.03 : value, step));
      if (o && o->buyer == c.clubId) {
        fee_ = static_cast<float>(career::fromEur(o->state == "countered" ? o->counter : o->fee, cur));
        answer_ = o->note;
        good_ = o->state != "rejected";
        if (o->loan) share_ = o->wageShare >= 0.99 ? 2 : o->wageShare >= 0.74 ? 1 : 0;
      }
    }
    Rectangle r = drawDialogFrame(1120, 760, loan_ ? "Proposta de empréstimo" : "Proposta de transferência", Icon::Money, theme::lime);
    playerStrip(app, c, L, {r.x, r.y, r.width, 126});
    float y = r.y + 146;
    const float x = r.x, w = r.width;
    drawTextBox("Valor de mercado estimado: " + str::money(value, cur) + "   \xE2\x80\xA2   Orçamento de transferências: " +
                    str::money(c.finances.transferBudget, cur),
                {x, y, w, 30}, ts(Face::BodySemi, 22, theme::textSoft), HAlign::Left, VAlign::Middle, 14);
    y += 46;
    const float top = static_cast<float>(roundTo(loan_ ? value * 0.25 : std::max(value * 3.0, c.finances.transferBudget), step));
    widgets::slider(wid("offer.fee"), {x, y, w, 64}, loan_ ? "Taxa do empréstimo" : "Valor oferecido", fee_, 0.0f, std::max(top, fee_),
                    static_cast<float>(step), str::money(fee_, cur));
    y += 76;
    static const double kShares[] = {0.5, 0.75, 1.0};
    if (loan_) {
      if (int d = widgets::selector(wid("offer.share"), {x, y, w, 60}, "Salário pago pelo seu clube",
                                    str::fmt("%d%%  (", static_cast<int>(kShares[share_] * 100)) +
                                        moneyFor(c, L.contract.wageWeekly * kShares[share_]) + " por semana)"))
        share_ = std::clamp(share_ + d, 0, 2);
      y += 72;
    }
    if (fee_ > c.finances.transferBudget + 0.5) {
      drawTextBox("O valor passa do orçamento de transferências.", {x, y, w, 30}, ts(Face::BodySemi, 21, theme::warning), HAlign::Left);
      y += 38;
    }
    if (answer_.empty()) {
      // before the first answer: his contract and how the talks go
      std::string terms = "Contrato atual até " + std::to_string(L.contract.until.year) + "  \xE2\x80\xA2  " +
                          moneyFor(c, L.contract.wageWeekly) + " por semana";
      drawTextBox(terms, {x, y, w, 30}, ts(Face::BodySemi, 21, theme::textSoft), HAlign::Left, VAlign::Middle, 14);
      y += 40;
      const char* how = loan_ ? "Empréstimo até o fim da temporada. O clube dono do jogador cobra uma taxa e quer que você pague parte do "
                                "salário (titulares não são emprestados). Com o acordo entre os clubes, falta o jogador aceitar."
                              : "O clube responde na hora: aceita, faz uma contraproposta com o valor que pede ou recusa. Três propostas "
                                "recusadas em duas semanas encerram as negociações por 14 dias. Com o acordo entre os clubes, você "
                                "negocia o salário e a duração do contrato com o jogador.";
      drawWrapped(how, {x, y, w, r.y + r.height - 96 - y}, ts(Face::Body, 21, theme::textMuted), 1.3f);
    }
    answerBox(answer_, good_, {x, y, w, r.y + r.height - 84 - y});
    // the buttons
    const float by = r.y + r.height - 64;
    widgets::ButtonOpts send;
    send.style = widgets::Style::Primary;
    send.icon = Icon::Mail;
    WidgetId sid = wid("offer.send");
    ui().setDefaultFocus(sid);
    if (widgets::button(sid, {x + w - 320, by, 320, 64}, "Enviar proposta", send)) {
      const career::Answer a = career::makeOffer(db, c, playerId_, career::toEur(fee_, cur), loan_, kShares[share_]);
      answer_ = a.text;
      good_ = a.ok;
      changed(s);
      if (const TransferOffer* now = career::findOffer(c, a.offerId); now && now->state == "agreed") {
        app.openDialog(std::make_unique<TermsDialog>(s, a.offerId));
        return false;
      }
    }
    // the counter-offer of the other club, accepted
    o = L.offerId.empty() ? nullptr : career::findOffer(c, L.offerId);
    if (o && o->state == "countered" && o->buyer == c.clubId) {
      widgets::ButtonOpts acc;
      acc.icon = Icon::Check;
      if (widgets::button(wid("offer.accept"), {x + w - 320 - 20 - 400, by, 400, 64}, "Aceitar " + moneyFor(c, o->counter), acc)) {
        const std::string id = o->id;
        const career::Answer a = career::acceptCounter(db, c, id);
        answer_ = a.text;
        good_ = a.ok;
        changed(s);
        if (a.ok) {
          app.openDialog(std::make_unique<TermsDialog>(s, id));
          return false;
        }
      }
    }
    widgets::ButtonOpts back;
    back.icon = Icon::ArrowLeft;
    const bool close = widgets::button(wid("offer.back"), {x, by, 220, 64}, "Fechar", back) || backPressed();
    return !close;
  }

 private:
  std::weak_ptr<State> state_;
  std::string playerId_;
  bool loan_ = false;
  bool init_ = false;
  float fee_ = 0;
  int share_ = 1;
  std::string answer_;
  bool good_ = true;
};

// ---------------------------------------------------------------------------
// A renewal of a player of the squad
// ---------------------------------------------------------------------------
class RenewDialog : public Dialog {
 public:
  RenewDialog(State& s, std::string playerId) : state_(s.self), playerId_(std::move(playerId)) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;
    State& s = *held;
    CareerSave& c = s.career;
    const Database& db = app.db();
    const MarketLook& L = lookAt(app, s, playerId_);
    if (!L.found || L.clubId != c.clubId) return false;
    const std::string cur = c.finances.currency;
    if (!init_) {
      init_ = true;
      asked_ = career::fromEur(career::renewalWage(db, c, playerId_), cur);
      wage_ = static_cast<float>(roundTo(asked_, niceStep(asked_)));
      const auto [a, b] = career::yearsWanted(L.player, c.currentDate);
      ymin_ = a;
      ymax_ = b;
      years_ = std::clamp(3, a, b);
    }
    Rectangle r = drawDialogFrame(1120, 760, "Renovação de contrato", Icon::Briefcase, theme::lime);
    playerStrip(app, c, L, {r.x, r.y, r.width, 126});
    float y = r.y + 146;
    const float x = r.x, w = r.width;
    const SquadStatus* st = career::findStatus(c, playerId_);
    std::string now = "Contrato atual até " + L.contract.until.br() + str::fmt(" (%d temporada(s))", L.years) + ", " +
                      moneyFor(c, L.contract.wageWeekly) + " por semana.";
    if (st) now += str::fmt("  Moral: %d.", st->morale);
    drawTextBox(now, {x, y, w, 30}, ts(Face::BodySemi, 22, theme::textSoft), HAlign::Left, VAlign::Middle, 14);
    y += 40;
    drawWrapped(L.player.name + " pede cerca de " + str::money(asked_, cur) + str::fmt(" por semana e aceita de %d a %d temporada(s).", ymin_, ymax_),
                {x, y, w, 64}, ts(Face::BodySemi, 24, theme::text), 1.3f);
    y += 70;
    const double step = niceStep(asked_);
    widgets::slider(wid("renew.wage"), {x, y, w, 64}, "Salário semanal", wage_, static_cast<float>(roundTo(asked_ * 0.5, step)),
                    static_cast<float>(roundTo(asked_ * 2.0, step)), static_cast<float>(step), str::money(wage_, cur));
    y += 76;
    if (int d = widgets::selector(wid("renew.years"), {x, y, w, 60}, "Duração",
                                  str::fmt("%d temporada(s): até %d", years_, career::contractEnd(c, years_).year)))
      years_ = std::clamp(years_ + d, 1, 5);
    y += 74;
    answerBox(answer_, good_, {x, y, w, r.y + r.height - 84 - y});
    const float by = r.y + r.height - 64;
    widgets::ButtonOpts go;
    go.style = widgets::Style::Primary;
    go.icon = Icon::Check;
    WidgetId gid = wid("renew.go");
    ui().setDefaultFocus(gid);
    if (widgets::button(gid, {x + w - 360, by, 360, 64}, "Propor renovação", go)) {
      const career::Answer a = career::renewContract(db, c, playerId_, career::toEur(wage_, cur), years_);
      answer_ = a.text;
      good_ = a.ok;
      changed(s);
      if (a.ok) {
        app.toast(a.text, ToastKind::Success);
        return false;
      }
    }
    widgets::ButtonOpts back;
    back.icon = Icon::ArrowLeft;
    const bool close = widgets::button(wid("renew.back"), {x, by, 220, 64}, "Fechar", back) || backPressed();
    return !close;
  }

 private:
  std::weak_ptr<State> state_;
  std::string playerId_;
  bool init_ = false;
  double asked_ = 0;
  float wage_ = 0;
  int years_ = 3, ymin_ = 1, ymax_ = 5;
  std::string answer_;
  bool good_ = true;
};

// ---------------------------------------------------------------------------
// A counter-offer to a club that wants a player of the squad
// ---------------------------------------------------------------------------
class CounterDialog : public Dialog {
 public:
  CounterDialog(State& s, std::string offerId) : state_(s.self), offerId_(std::move(offerId)) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;
    State& s = *held;
    CareerSave& c = s.career;
    const Database& db = app.db();
    const TransferOffer* o = career::findOffer(c, offerId_);
    if (!o) return false;
    const MarketLook& L = lookAt(app, s, o->playerId);
    if (!L.found) return false;
    const std::string cur = c.finances.currency;
    const double value = career::fromEur(L.sale.value, cur);
    const double offered = career::fromEur(o->fee, cur);
    const double step = niceStep(std::max(value, offered));
    if (!init_) {
      init_ = true;
      fee_ = static_cast<float>(roundTo(std::max(offered * 1.25, value * 1.1), step));
    }
    Rectangle r = drawDialogFrame(1120, 700, "Contraproposta", Icon::Money, theme::lime);
    playerStrip(app, c, L, {r.x, r.y, r.width, 126});
    float y = r.y + 146;
    const float x = r.x, w = r.width;
    drawWrapped("O " + clubName(db, o->buyer) + (o->loan ? " oferece " : " oferece ") + moneyFor(c, o->fee) +
                    (o->loan ? " pelo empréstimo." : " pela transferência.") + " Valor de mercado estimado: " + str::money(value, cur) +
                    ". Peça mais: o clube aceita, melhora a oferta ou desiste.",
                {x, y, w, 70}, ts(Face::BodySemi, 24, theme::text), 1.3f);
    y += 80;
    widgets::slider(wid("counter.fee"), {x, y, w, 64}, "Valor pedido", fee_, static_cast<float>(roundTo(offered, step)),
                    static_cast<float>(roundTo(std::max(value * 4.0, offered * 3.0), step)), static_cast<float>(step), str::money(fee_, cur));
    y += 80;
    answerBox(answer_, good_, {x, y, w, r.y + r.height - 84 - y});
    const float by = r.y + r.height - 64;
    bool close = false;
    if (o->state == "pending") {
      widgets::ButtonOpts go;
      go.style = widgets::Style::Primary;
      go.icon = Icon::Mail;
      WidgetId gid = wid("counter.go");
      ui().setDefaultFocus(gid);
      if (widgets::button(gid, {x + w - 380, by, 380, 64}, "Enviar contraproposta", go)) {
        const career::Answer a = career::counterIncoming(db, c, offerId_, career::toEur(fee_, cur));
        answer_ = a.text;
        good_ = a.ok;
        changed(s);
        if (const TransferOffer* now = career::findOffer(c, offerId_); now && now->state == "done") {
          app.toast(a.text, ToastKind::Success);
          return false;
        }
      }
    }
    widgets::ButtonOpts back;
    back.icon = Icon::ArrowLeft;
    close = widgets::button(wid("counter.back"), {x, by, 220, 64}, "Fechar", back) || backPressed();
    return !close;
  }

 private:
  std::weak_ptr<State> state_;
  std::string offerId_;
  bool init_ = false;
  float fee_ = 0;
  std::string answer_;
  bool good_ = true;
};

// ---------------------------------------------------------------------------
// The header: the window and the money
// ---------------------------------------------------------------------------
void header(State& s, Rectangle r) {
  const CareerSave& c = s.career;
  const bool open = career::windowOn(c, c.currentDate).has_value();
  widgets::panel(r);
  drawIcon(Icon::Swap, {r.x + 20, r.y + (r.height - 34) / 2, 34, 34}, open ? theme::lime : theme::textMuted);
  drawTextBox(career::windowStatus(c), {r.x + 66, r.y, 820, r.height}, ts(Face::Heading, 25, open ? theme::limeText : theme::textSoft),
              HAlign::Left, VAlign::Middle, 15);
  const CareerFinances& f = c.finances;
  drawTextBox("Transferências: " + str::money(f.transferBudget, f.currency) + "     Folha: " + str::money(f.wagesWeekly, f.currency) + " de " +
                  str::money(f.wageBudgetWeekly, f.currency) + " por semana" + str::fmt("     Elenco: %zu", c.squad.size()),
              {r.x + 880, r.y, r.width - 900, r.height}, ts(Face::BodySemi, 22, theme::text), HAlign::Right, VAlign::Middle, 14);
}

// ---------------------------------------------------------------------------
// A player of another club (or without one): the detail and the actions
// ---------------------------------------------------------------------------
void playerPanel(App& app, State& s, const std::string& playerId, Rectangle r) {
  widgets::panel(r);
  if (playerId.empty()) {
    drawTextBox("Nenhum jogador", r, ts(Face::Heading, 28, theme::textMuted), HAlign::Center);
    return;
  }
  const MarketLook& L = lookAt(app, s, playerId);
  CareerSave& c = s.career;
  const Database& db = app.db();
  if (!L.found) {
    drawTextBox("Jogador não encontrado", r, ts(Face::Heading, 28, theme::textMuted), HAlign::Center);
    return;
  }
  const Player& p = L.player;
  const float x = r.x + 26, w = r.width - 52;
  float y = r.y + 22;
  drawPlayerAvatar(p, kitOfClub(app, L.clubId, p), {x, y, 120, 120});
  const float tx = x + 138, tw = w - 138;
  drawTextBox(views::positionsLabel(p), {tx, y, tw, 28}, ts(Face::Heading, 23, theme::cyan), HAlign::Left, VAlign::Middle, 14);
  drawTextBox(p.name, {tx, y + 30, tw, 44}, ts(Face::Display, 36, theme::lime), HAlign::Left, VAlign::Middle, 20);
  const Country* nat = db.country(p.nationality);
  drawFlag(nat, {tx, y + 86, 38, 25});
  drawTextBox((nat ? nat->name : p.nationality) + "  \xE2\x80\xA2  " + views::ageLabel(p, c.currentDate), {tx + 48, y + 82, tw - 48, 32},
              ts(Face::BodyMedium, 21, theme::textSoft), HAlign::Left, VAlign::Middle, 13);
  y += 140;
  crestOrIcon(db, L.clubId, {x, y, 40, 40});
  drawTextBox(clubName(db, L.clubId), {x + 52, y, w - 52, 40}, ts(Face::Heading, 25, theme::text), HAlign::Left, VAlign::Middle, 15);
  y += 46;
  const std::string contract = L.clubId.empty() ? std::string("Sem contrato")
                                                : str::fmt("Contrato até %d", L.contract.until.year) + "  \xE2\x80\xA2  " +
                                                      moneyFor(c, L.contract.wageWeekly) + " por semana";
  drawTextBox(contract, {x, y, w, 28}, ts(Face::BodySemi, 20, theme::textSoft), HAlign::Left, VAlign::Middle, 13);
  y += 40;
  widgets::ratingBox({x, y, 100, 90}, p.overall(), "GER");
  widgets::ratingBox({x + 110, y, 100, 90}, std::max(p.potential, p.overall()), "POT", true);
  drawTextBox("VALOR DE MERCADO", {x + 230, y + 4, w - 230, 24}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
  drawTextBox(moneyFor(c, L.sale.value), {x + 230, y + 28, w - 230, 40}, ts(Face::Display, 34, theme::limeText), HAlign::Left);
  drawTextBox("Estimativa do RSF27", {x + 230, y + 66, w - 230, 22}, ts(Face::Body, 16, theme::textMuted), HAlign::Left);
  y += 106;
  // the situation
  std::string situation;
  Color sc = theme::text;
  const TransferOffer* o = L.offerId.empty() ? nullptr : career::findOffer(c, L.offerId);
  if (L.clubId == c.clubId) situation = "Jogador do seu elenco: veja a aba Contratos.";
  else if (L.clubId == career::kRetired) situation = "Encerrou a carreira.";
  else if (L.clubId.empty())
    situation = "Sem clube: pode ser contratado a qualquer momento, sem custo de transferência. Pede cerca de " + moneyFor(c, L.demand) +
                " por semana.";
  else if (!L.sale.forSale) {
    situation = L.sale.reason;
    sc = theme::warning;
  } else {
    situation = std::string("O clube aceita negociar.") + (L.sale.loanable ? " Também aceita emprestá-lo." : "");
  }
  if (o && o->buyer == c.clubId) situation += std::string("\nNegociação: ") + career::offerStateLabel(*o, c.clubId) + ".";
  drawWrapped(situation, {x, y, w, r.y + r.height - 160 - y}, ts(Face::BodySemi, 21, sc), 1.25f);
  // the actions
  if (L.clubId == c.clubId || L.clubId == career::kRetired) return;
  const bool window = career::windowOn(c, c.currentDate).has_value();
  const bool free = L.clubId.empty();
  const float by = r.y + r.height - 136;
  const float bw = (w - 14) / 2;
  widgets::ButtonOpts buy;
  buy.style = widgets::Style::Primary;
  buy.icon = Icon::Money;
  buy.textSize = 23;
  std::string buyLabel = free ? "Contratar" : "Fazer proposta";
  if (o && o->buyer == c.clubId && o->state == "agreed") buyLabel = "Negociar contrato";
  if (!free && !window) {
    buy.enabled = false;
    buy.disabledReason = career::windowStatus(c) + ". Jogadores sem clube podem ser contratados a qualquer momento.";
  } else if (!free && !L.sale.forSale && !(o && o->buyer == c.clubId)) {
    buy.enabled = false;
    buy.disabledReason = L.sale.reason;
  }
  if (widgets::button(wid("hub.m.buy"), {x, by, bw, 60}, buyLabel, buy)) {
    if (o && o->buyer == c.clubId && o->state == "agreed") {
      app.openDialog(std::make_unique<TermsDialog>(s, o->id));
    } else if (free) {
      const career::Answer a = career::makeOffer(db, c, playerId, 0, false);
      changed(s);
      if (a.ok) app.openDialog(std::make_unique<TermsDialog>(s, a.offerId));
      else app.toast(a.text, ToastKind::Warning);
    } else {
      app.openDialog(std::make_unique<OfferDialog>(s, playerId, false));
    }
  }
  widgets::ButtonOpts lend;
  lend.icon = Icon::Swap;
  lend.textSize = 23;
  if (free) {
    lend.enabled = false;
    lend.disabledReason = "Um jogador sem clube não pode ser emprestado.";
  } else if (!window) {
    lend.enabled = false;
    lend.disabledReason = career::windowStatus(c) + ".";
  } else if (!L.sale.loanable) {
    lend.enabled = false;
    lend.disabledReason = L.sale.forSale ? "O " + clubName(db, L.clubId) + " não empresta " + p.name + ": ele é titular." : L.sale.reason;
  }
  if (widgets::button(wid("hub.m.loan"), {x + bw + 14, by, bw, 60}, "Pedir empréstimo", lend))
    app.openDialog(std::make_unique<OfferDialog>(s, playerId, true));
  widgets::ButtonOpts watch;
  watch.icon = Icon::Star;
  watch.textSize = 23;
  const bool on = career::shortlisted(c, playerId);
  if (widgets::button(wid("hub.m.watch"), {x, by + 72, w, 60}, on ? "Remover dos observados" : "Observar", watch)) {
    career::toggleShortlist(c, playerId);
    s.dirty = true;
    app.toast(on ? p.name + " saiu da lista de observados." : p.name + " está na lista de observados.", ToastKind::Info);
  }
}

// One row of a list of players of the market.
void marketRow(App& app, const State& s, const career::MarketRow& m, int i, Rectangle row, bool selected, bool focused) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  const bool hot = selected && focused;
  draw::rect({row.x, row.y + 1, row.width, row.height - 2}, rowFill(i, selected, hot));
  const Player* p = career::findPlayer(db, c, m.playerId);
  if (!p) return;
  const Color text = hot ? theme::textOnLime : theme::text;
  drawTextBox(posCode(p->mainPos()), {row.x + 6, row.y, 66, row.height}, ts(Face::Heading, 22, hot ? theme::textOnLime : theme::cyan),
              HAlign::Center);
  drawTextBox(views::compactName(*p, 320, 23, Face::BodySemi), {row.x + 80, row.y, 320, row.height}, ts(Face::BodySemi, 23, text),
              HAlign::Left, VAlign::Middle, 14);
  drawTextBox(std::to_string(m.age), {row.x + 404, row.y, 56, row.height}, ts(Face::BodySemi, 23, text), HAlign::Center);
  widgets::ratingPill({row.x + 468, row.y + (row.height - 30) / 2, 50, 30}, m.ovr);
  drawTextBox(std::to_string(m.pot), {row.x + 524, row.y, 56, row.height}, ts(Face::Heading, 24, hot ? theme::textOnLime : theme::ratingColor(m.pot)),
              HAlign::Center);
  crestOrIcon(db, m.clubId, {row.x + 592, row.y + 10, row.height - 20, row.height - 20});
  drawTextBox(clubName(db, m.clubId), {row.x + 592 + row.height - 10, row.y, 250, row.height}, ts(Face::BodyMedium, 21, text), HAlign::Left,
              VAlign::Middle, 13);
  drawTextBox(moneyFor(c, m.value), {row.x + row.width - 210, row.y, 160, row.height}, ts(Face::Heading, 22, hot ? theme::textOnLime : theme::limeText),
              HAlign::Right, VAlign::Middle, 14);
  if (career::shortlisted(c, m.playerId)) drawIcon(Icon::Star, {row.x + row.width - 38, row.y + (row.height - 26) / 2, 26, 26}, hot ? theme::textOnLime : theme::warning);
}

void listHeader(Rectangle head) {
  draw::rect(head, Color{12, 16, 30, 220});
  const TextStyle hs = ts(Face::Heading, 19, theme::textMuted);
  drawTextBox("POS", {head.x + 6, head.y, 66, head.height}, hs, HAlign::Center);
  drawTextBox("NOME", {head.x + 80, head.y, 300, head.height}, hs, HAlign::Left);
  drawTextBox("IDADE", {head.x + 404, head.y, 56, head.height}, hs, HAlign::Center);
  drawTextBox("GER", {head.x + 468, head.y, 50, head.height}, hs, HAlign::Center);
  drawTextBox("POT", {head.x + 524, head.y, 56, head.height}, hs, HAlign::Center);
  drawTextBox("CLUBE", {head.x + 592, head.y, 300, head.height}, hs, HAlign::Left);
  drawTextBox("VALOR", {head.x + head.width - 210, head.y, 160, head.height}, hs, HAlign::Right);
}

// ---------------------------------------------------------------------------
// The views
// ---------------------------------------------------------------------------
std::vector<double> valueSteps(const CareerSave& c) {
  if (c.finances.currency == "R$") return {0, 5e6, 15e6, 50e6, 100e6, 300e6};
  return {0, 1e6, 3e6, 10e6, 25e6, 60e6};
}

void searchView(App& app, State& s, Rectangle list, Rectangle detail) {
  const Database& db = app.db();
  CareerSave& c = s.career;
  career::PlayerFilter& f = s.marketFilter;
  widgets::panel(list);
  float x = list.x + 12, y = list.y + 12;
  const float w = list.width - 24;
  // the filters
  widgets::textField(wid("hub.m.name"), {x, y, 330, 54}, f.text, "Nome do jogador", 30);
  static const char* kGroups[] = {"Todas", "Goleiros", "Defensores", "Meio-campistas", "Atacantes"};
  if (int d = widgets::selector(wid("hub.m.group"), {x + 340, y, 360, 54}, "Posição", kGroups[f.group])) f.group = (f.group + d + 5) % 5;
  std::vector<std::string> leagueIds = {""}, leagueNames = {"Todas"};
  for (const League& l : career::universeLeagues(db, c)) {
    leagueIds.push_back(l.id);
    leagueNames.push_back(l.shortName.empty() ? l.name : l.shortName);
  }
  leagueIds.push_back("#livres");
  leagueNames.push_back("Sem clube");
  const int nl = static_cast<int>(leagueIds.size());
  s.marketLeague = std::clamp(s.marketLeague, 0, nl - 1);
  if (int d = widgets::selector(wid("hub.m.league"), {x + 710, y, w - 710, 54}, "Liga", leagueNames[static_cast<size_t>(s.marketLeague)]))
    s.marketLeague = (s.marketLeague + d + nl) % nl;
  f.freeOnly = leagueIds[static_cast<size_t>(s.marketLeague)] == "#livres";
  f.leagueId = f.freeOnly ? std::string() : leagueIds[static_cast<size_t>(s.marketLeague)];
  y += 62;
  static const int kMinOvr[] = {0, 60, 65, 70, 75, 80, 85};
  static const int kMaxAge[] = {99, 33, 30, 27, 24, 21};
  const std::vector<double> values = valueSteps(c);
  s.marketMinOvr = std::clamp(s.marketMinOvr, 0, 6);
  s.marketMaxAge = std::clamp(s.marketMaxAge, 0, 5);
  s.marketMaxValue = std::clamp(s.marketMaxValue, 0, static_cast<int>(values.size()) - 1);
  if (int d = widgets::selector(wid("hub.m.ovr"), {x, y, 300, 54}, "Geral",
                                s.marketMinOvr ? str::fmt("%d ou mais", kMinOvr[s.marketMinOvr]) : std::string("Todos")))
    s.marketMinOvr = (s.marketMinOvr + d + 7) % 7;
  if (int d = widgets::selector(wid("hub.m.age"), {x + 310, y, 300, 54}, "Idade",
                                s.marketMaxAge ? str::fmt("até %d", kMaxAge[s.marketMaxAge]) : std::string("Todas")))
    s.marketMaxAge = (s.marketMaxAge + d + 6) % 6;
  const int nv = static_cast<int>(values.size());
  if (int d = widgets::selector(wid("hub.m.value"), {x + 620, y, w - 620, 54}, "Valor",
                                s.marketMaxValue ? "até " + str::money(values[static_cast<size_t>(s.marketMaxValue)], c.finances.currency)
                                                 : std::string("Qualquer")))
    s.marketMaxValue = (s.marketMaxValue + d + nv) % nv;
  f.minOvr = kMinOvr[s.marketMinOvr];
  f.maxAge = kMaxAge[s.marketMaxAge];
  f.maxValue = career::toEur(values[static_cast<size_t>(s.marketMaxValue)], c.finances.currency);
  y += 64;
  // the search (again when the filter, the day or the market changes)
  const std::string key = f.text + str::fmt("|%d|%d|%d|%.0f|%d|", f.group, f.minOvr, f.maxAge, f.maxValue, f.freeOnly ? 1 : 0) + f.leagueId + "|" +
                          c.currentDate.iso() + str::fmt("|%d|%zu", s.marketRev, c.world.moves.size());
  if (s.marketKey != key) {
    s.marketKey = key;
    s.marketRows = career::searchPlayers(db, c, f, 300);
    s.marketList.selected = std::clamp(s.marketList.selected, 0, std::max(0, static_cast<int>(s.marketRows.size()) - 1));
  }
  Rectangle head{x, y, w, 34};
  listHeader(head);
  Rectangle listR{x, y + 38, w, list.y + list.height - y - 38 - 12};
  WidgetId id = wid("hub.m.list");
  ui().setDefaultFocus(id);
  if (s.marketRows.empty())
    drawTextBox("Nenhum jogador com esses filtros.", listR, ts(Face::Heading, 26, theme::textMuted), HAlign::Center);
  widgets::list(id, listR, static_cast<int>(s.marketRows.size()), kRowH, s.marketList, [&](int i, Rectangle row, bool selected, bool focused) {
    marketRow(app, s, s.marketRows[static_cast<size_t>(i)], i, row, selected, focused);
  });
  const int sel = std::clamp(s.marketList.selected, 0, std::max(0, static_cast<int>(s.marketRows.size()) - 1));
  playerPanel(app, s, s.marketRows.empty() ? std::string() : s.marketRows[static_cast<size_t>(sel)].playerId, detail);
}

void shortlistView(App& app, State& s, Rectangle list, Rectangle detail) {
  const Database& db = app.db();
  CareerSave& c = s.career;
  widgets::panel(list);
  // the shortlist as rows (the players who retired stay until removed)
  std::vector<career::MarketRow> rows;
  for (const std::string& id : c.world.shortlist) {
    auto p = career::careerPlayer(db, c, id);
    if (!p) continue;
    career::MarketRow m;
    m.playerId = id;
    m.clubId = career::clubOfPlayer(db, c, id);
    m.ovr = p->overall();
    m.pot = std::max(p->potential, m.ovr);
    m.age = p->age(c.currentDate).value_or(0);
    m.value = career::marketValue(*p, c.currentDate, 2);
    rows.push_back(std::move(m));
  }
  const float x = list.x + 12, w = list.width - 24;
  widgets::sectionTitle({x + 8, list.y + 12, w - 16, 40}, "Jogadores observados", str::fmt("%zu jogador(es)", rows.size()));
  Rectangle head{x, list.y + 64, w, 34};
  listHeader(head);
  Rectangle listR{x, head.y + 38, w, list.y + list.height - head.y - 38 - 12};
  WidgetId id = wid("hub.m.short");
  ui().setDefaultFocus(id);
  if (rows.empty())
    drawWrapped("Nenhum jogador observado. Na busca, escolha um jogador e use \"Observar\" para acompanhar o valor, o clube e a situação dele.",
                {listR.x + 40, listR.y + 60, listR.width - 80, 120}, ts(Face::Heading, 24, theme::textMuted), 1.3f, HAlign::Center);
  widgets::list(id, listR, static_cast<int>(rows.size()), kRowH, s.shortList, [&](int i, Rectangle row, bool selected, bool focused) {
    marketRow(app, s, rows[static_cast<size_t>(i)], i, row, selected, focused);
  });
  const int sel = std::clamp(s.shortList.selected, 0, std::max(0, static_cast<int>(rows.size()) - 1));
  playerPanel(app, s, rows.empty() ? std::string() : rows[static_cast<size_t>(sel)].playerId, detail);
}

// The offers, the open ones first (those waiting for the coach on top), then the newest.
std::vector<int> offerOrder(const CareerSave& c) {
  std::vector<int> order(c.world.offers.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
  auto rank = [&](const TransferOffer& o) {
    if (o.seller == c.clubId && o.state == "pending") return 0;
    if (career::offerOpen(o)) return 1;
    return 2;
  };
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    const TransferOffer& x = c.world.offers[static_cast<size_t>(a)];
    const TransferOffer& y = c.world.offers[static_cast<size_t>(b)];
    if (rank(x) != rank(y)) return rank(x) < rank(y);
    return y.made < x.made;
  });
  return order;
}

void offerPanel(App& app, State& s, const std::string& offerId, Rectangle r) {
  widgets::panel(r);
  CareerSave& c = s.career;
  const Database& db = app.db();
  const TransferOffer* o = offerId.empty() ? nullptr : career::findOffer(c, offerId);
  if (!o) {
    drawTextBox("Nenhuma negociação", r, ts(Face::Heading, 28, theme::textMuted), HAlign::Center);
    return;
  }
  const MarketLook& L = lookAt(app, s, o->playerId);
  const bool selling = o->seller == c.clubId;
  const float x = r.x + 26, w = r.width - 52;
  float y = r.y + 22;
  drawTextBox(selling ? (o->loan ? "PEDIDO DE EMPRÉSTIMO RECEBIDO" : "PROPOSTA RECEBIDA") : (o->loan ? "PEDIDO DE EMPRÉSTIMO" : "PROPOSTA DO CLUBE"),
              {x, y, w, 30}, ts(Face::Heading, 24, theme::cyan), HAlign::Left);
  y += 40;
  if (L.found) {
    drawPlayerAvatar(L.player, kitOfClub(app, L.clubId, L.player), {x, y, 100, 100});
    drawTextBox(L.player.name, {x + 118, y + 6, w - 118, 44}, ts(Face::Display, 34, theme::lime), HAlign::Left, VAlign::Middle, 20);
    drawTextBox(views::positionsLabel(L.player) + str::fmt("  \xE2\x80\xA2  geral %d  \xE2\x80\xA2  ", L.player.overall()) +
                    views::ageLabel(L.player, c.currentDate),
                {x + 118, y + 54, w - 118, 30}, ts(Face::BodySemi, 21, theme::textSoft), HAlign::Left, VAlign::Middle, 13);
  }
  y += 116;
  // from and to
  crestOrIcon(db, o->seller, {x, y, 44, 44});
  drawTextBox(clubName(db, o->seller), {x + 52, y, w / 2 - 70, 44}, ts(Face::Heading, 22, theme::text), HAlign::Left, VAlign::Middle, 13);
  drawIcon(Icon::ArrowRight, {x + w / 2 - 14, y + 8, 28, 28}, theme::textSoft);
  crestOrIcon(db, o->buyer, {x + w / 2 + 24, y, 44, 44});
  drawTextBox(clubName(db, o->buyer), {x + w / 2 + 76, y, w / 2 - 76, 44}, ts(Face::Heading, 22, theme::text), HAlign::Left, VAlign::Middle, 13);
  y += 60;
  std::string terms = (o->loan ? "Empréstimo até o fim da temporada: taxa de " : "Transferência: ") + moneyFor(c, o->fee);
  if (o->loan) terms += str::fmt(", %d%% do salário pago por quem recebe", static_cast<int>(std::lround(o->wageShare * 100)));
  if (o->state == "countered") terms += "\nContraproposta: " + moneyFor(c, o->counter);
  if (L.found) terms += "\nValor de mercado estimado: " + moneyFor(c, L.sale.value);
  terms += "\nFeita em " + o->made.br() + (career::offerOpen(*o) ? "  \xE2\x80\xA2  válida até " + o->expires.br() : std::string());
  drawWrapped(terms, {x, y, w, 120}, ts(Face::BodySemi, 21, theme::text), 1.3f);
  y += 126;
  const bool open = career::offerOpen(*o);
  drawTextBox(utf8::upper(career::offerStateLabel(*o, c.clubId)), {x, y, w, 30},
              ts(Face::Heading, 23, open ? theme::limeText : theme::textMuted), HAlign::Left);
  y += 34;
  drawWrapped(o->note, {x, y, w, r.y + r.height - 150 - y}, ts(Face::Body, 20, theme::textSoft), 1.28f);
  // the actions
  const float by = r.y + r.height - 136;
  const float bw = (w - 14) / 2;
  const std::string id = o->id;
  if (selling && o->state == "pending") {
    widgets::ButtonOpts acc;
    acc.style = widgets::Style::Primary;
    acc.icon = Icon::Check;
    if (!career::windowOn(c, c.currentDate)) {
      acc.enabled = false;
      acc.disabledReason = career::windowStatus(c) + ".";
    }
    if (widgets::button(wid("hub.m.inAccept"), {x, by, bw, 60}, "Aceitar", acc)) {
      const career::Answer a = career::acceptIncoming(db, c, id);
      app.toast(a.text, a.ok ? ToastKind::Success : ToastKind::Warning);
      changed(s);
      return;
    }
    widgets::ButtonOpts no;
    no.style = widgets::Style::Danger;
    no.icon = Icon::Close;
    if (widgets::button(wid("hub.m.inReject"), {x + bw + 14, by, bw, 60}, "Recusar", no)) {
      const career::Answer a = career::rejectIncoming(db, c, id);
      app.toast(a.text, ToastKind::Info);
      changed(s);
      return;
    }
    widgets::ButtonOpts ctr;
    ctr.icon = Icon::Money;
    if (widgets::button(wid("hub.m.inCounter"), {x, by + 72, w, 60}, "Fazer contraproposta", ctr))
      app.openDialog(std::make_unique<CounterDialog>(s, id));
    return;
  }
  if (!selling && open) {
    widgets::ButtonOpts go;
    go.style = widgets::Style::Primary;
    go.icon = o->state == "agreed" ? Icon::Briefcase : Icon::Money;
    const std::string label = o->state == "agreed" ? (o->loan ? "Falar com o jogador" : "Negociar contrato") : "Negociar valor";
    if (widgets::button(wid("hub.m.outGo"), {x, by, w, 60}, label, go)) {
      if (o->state == "agreed") app.openDialog(std::make_unique<TermsDialog>(s, id));
      else app.openDialog(std::make_unique<OfferDialog>(s, o->playerId, o->loan));
    }
    widgets::ButtonOpts quit;
    quit.style = widgets::Style::Danger;
    if (widgets::button(wid("hub.m.outQuit"), {x, by + 72, w, 60}, "Desistir da negociação", quit)) {
      career::withdrawOffer(c, id);
      changed(s);
    }
  }
}

void offersView(App& app, State& s, Rectangle list, Rectangle detail) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  widgets::panel(list);
  const std::vector<int> order = offerOrder(c);
  const float x = list.x + 12, w = list.width - 24;
  int open = 0;
  for (const TransferOffer& o : c.world.offers) open += career::offerOpen(o) ? 1 : 0;
  widgets::sectionTitle({x + 8, list.y + 12, w - 16, 40}, "Negociações", str::fmt("%d em andamento  \xE2\x80\xA2  %d aguardando você", open, career::offersWaiting(c)));
  Rectangle listR{x, list.y + 64, w, list.height - 76};
  WidgetId id = wid("hub.m.offers");
  ui().setDefaultFocus(id);
  if (order.empty())
    drawWrapped("Nenhuma negociação ainda. As propostas que o clube faz e as que recebe pelos seus jogadores aparecem aqui.",
                {listR.x + 40, listR.y + 60, listR.width - 80, 120}, ts(Face::Heading, 24, theme::textMuted), 1.3f, HAlign::Center);
  widgets::list(id, listR, static_cast<int>(order.size()), 64, s.offersList, [&](int i, Rectangle row, bool selected, bool focused) {
    const TransferOffer& o = c.world.offers[static_cast<size_t>(order[static_cast<size_t>(i)])];
    const bool hot = selected && focused;
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, rowFill(i, selected, hot));
    const bool selling = o.seller == c.clubId;
    const bool waiting = selling && o.state == "pending";
    if (waiting && !hot) draw::rect({row.x, row.y + 1, 5, row.height - 2}, theme::tabRed);
    const Color text = hot ? theme::textOnLime : theme::text;
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    drawIcon(selling ? Icon::ArrowLeft : Icon::ArrowRight, {row.x + 14, row.y + 18, 28, 28}, hot ? theme::textOnLime : selling ? theme::warning : theme::cyan);
    const Player* p = career::findPlayer(db, c, o.playerId);
    drawTextBox(p ? views::compactName(*p, 300, 23, Face::BodySemi) : o.playerId, {row.x + 54, row.y + 4, 300, 30}, ts(Face::BodySemi, 23, text),
                HAlign::Left, VAlign::Middle, 14);
    drawTextBox(std::string(selling ? "para " : "do ") + clubName(db, selling ? o.buyer : o.seller) + (o.loan ? "  (empréstimo)" : ""),
                {row.x + 54, row.y + 32, 420, 28}, ts(Face::BodyMedium, 18, soft), HAlign::Left, VAlign::Middle, 12);
    drawTextBox(moneyFor(c, o.state == "countered" ? o.counter : o.fee), {row.x + 480, row.y, 170, row.height},
                ts(Face::Heading, 23, hot ? theme::textOnLime : theme::limeText), HAlign::Right, VAlign::Middle, 14);
    drawTextBox(career::offerStateLabel(o, c.clubId), {row.x + 680, row.y, row.width - 690 - 120, row.height},
                ts(Face::BodySemi, 20, career::offerOpen(o) ? text : soft), HAlign::Left, VAlign::Middle, 12);
    drawTextBox(o.made.br(), {row.x + row.width - 124, row.y, 112, row.height}, ts(Face::Label, 18, soft), HAlign::Right);
  });
  const int sel = std::clamp(s.offersList.selected, 0, std::max(0, static_cast<int>(order.size()) - 1));
  offerPanel(app, s, order.empty() ? std::string() : c.world.offers[static_cast<size_t>(order[static_cast<size_t>(sel)])].id, detail);
}

// The squad by the end of the contracts (the soonest first).
std::vector<int> contractOrder(App& app, State& s) {
  const CareerSave& c = s.career;
  std::vector<int> order(c.squad.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
  auto until = [&](int i) {
    auto it = c.world.contracts.find(c.squad[static_cast<size_t>(i)].id);
    return it == c.world.contracts.end() ? Date{} : it->second.until;
  };
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    const Date ua = until(a), ub = until(b);
    if (!(ua == ub)) return ua < ub;
    return c.squad[static_cast<size_t>(a)].overall() > c.squad[static_cast<size_t>(b)].overall();
  });
  (void)app;
  return order;
}

void contractPanel(App& app, State& s, const Player* sel, Rectangle r) {
  widgets::panel(r);
  if (!sel) return;
  CareerSave& c = s.career;
  const Database& db = app.db();
  const std::string pid = sel->id;
  const MarketLook& L = lookAt(app, s, pid);
  if (!L.found) return;
  const Player& p = L.player;
  const float x = r.x + 26, w = r.width - 52;
  float y = r.y + 22;
  drawPlayerAvatar(p, managedKitFor(app, s, p), {x, y, 110, 110});
  drawTextBox(views::positionsLabel(p), {x + 128, y, w - 128, 28}, ts(Face::Heading, 23, theme::cyan), HAlign::Left, VAlign::Middle, 14);
  drawTextBox(p.name, {x + 128, y + 30, w - 128, 44}, ts(Face::Display, 34, theme::lime), HAlign::Left, VAlign::Middle, 20);
  drawTextBox(views::ageLabel(p, c.currentDate) + str::fmt("  \xE2\x80\xA2  geral %d  \xE2\x80\xA2  potencial %d", p.overall(), std::max(p.potential, p.overall())),
              {x + 128, y + 76, w - 128, 30}, ts(Face::BodyMedium, 20, theme::textSoft), HAlign::Left, VAlign::Middle, 13);
  y += 130;
  const Contract& k = L.contract;
  const bool loanee = !k.loanFrom.empty();
  std::string info;
  if (loanee) {
    info = "Emprestado pelo " + clubName(db, k.loanFrom) + " até " + k.loanUntil.br() +
           str::fmt(". O clube paga %d%% do salário (", static_cast<int>(std::lround(k.loanWageShare * 100))) +
           moneyFor(c, k.wageWeekly * k.loanWageShare) + " por semana).";
  } else {
    info = "Contrato até " + k.until.br() + str::fmt(" (%d temporada(s))", L.years) + "\nSalário: " + moneyFor(c, k.wageWeekly) + " por semana";
  }
  info += "\nValor de mercado estimado: " + moneyFor(c, L.sale.value);
  if (const SquadStatus* st = career::findStatus(c, pid)) info += str::fmt("\nMoral: %d  \xE2\x80\xA2  jogos na temporada: %d", st->morale, st->apps);
  drawWrapped(info, {x, y, w, 140}, ts(Face::BodySemi, 22, theme::text), 1.32f);
  y += 150;
  if (loanee) {
    drawWrapped("Ao fim do empréstimo ele volta ao clube de origem. Liberá-lo antes devolve o jogador sem custo.", {x, y, w, 80},
                ts(Face::Body, 20, theme::textMuted), 1.3f);
  } else {
    bool sale = career::listedForSale(c, pid), loan = career::listedForLoan(c, pid);
    if (widgets::toggle(wid("hub.m.sale"), {x, y, w, 54}, "À venda", sale)) {
      career::setListed(c, pid, sale, loan);
      changed(s);
    }
    if (widgets::toggle(wid("hub.m.lend"), {x, y + 62, w, 54}, "Disponível para empréstimo", loan)) {
      career::setListed(c, pid, sale, loan);
      changed(s);
    }
  }
  // the actions
  const float by = r.y + r.height - 76;
  const float bw = (w - 14) / 2;
  widgets::ButtonOpts renew;
  renew.style = widgets::Style::Primary;
  renew.icon = Icon::Briefcase;
  if (loanee) {
    renew.enabled = false;
    renew.disabledReason = "Um jogador emprestado renova com o clube de origem.";
  }
  if (widgets::button(wid("hub.m.renew"), {x, by, bw, 60}, "Renovar", renew)) app.openDialog(std::make_unique<RenewDialog>(s, pid));
  widgets::ButtonOpts rel;
  rel.style = widgets::Style::Danger;
  rel.icon = Icon::Close;
  if (static_cast<int>(c.squad.size()) <= career::kMinSquad) {
    rel.enabled = false;
    rel.disabledReason = str::fmt("O elenco precisa de pelo menos %d jogadores.", career::kMinSquad);
  }
  if (widgets::button(wid("hub.m.release"), {x + bw + 14, by, bw, 60}, loanee ? "Devolver" : "Rescindir", rel)) {
    const double cost = career::releaseCost(db, c, pid);
    std::weak_ptr<State> weak = s.self;
    const Database* dbp = &db;
    App* ap = &app;
    const std::string body = loanee ? p.name + " volta ao " + clubName(db, k.loanFrom) + " antes do fim do empréstimo, sem custo."
                                    : "O contrato de " + p.name + " termina agora. Custo da rescisão: " + str::money(cost, c.finances.currency) +
                                          " (metade dos salários que faltam). Ele fica sem clube e pode assinar com qualquer equipe.";
    app.confirm(loanee ? "Devolver " + p.name + "?" : "Rescindir o contrato de " + p.name + "?", body, loanee ? "Devolver" : "Rescindir",
                [weak, dbp, ap, pid]() {
                  if (auto h = weak.lock()) {
                    const career::Answer a = career::releasePlayer(*dbp, h->career, pid);
                    ap->toast(a.text, a.ok ? ToastKind::Success : ToastKind::Warning);
                    changed(*h);
                  }
                },
                true);
  }
}

void contractsView(App& app, State& s, Rectangle list, Rectangle detail) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  widgets::panel(list);
  const std::vector<int> order = contractOrder(app, s);
  const float x = list.x + 12, w = list.width - 24;
  int ending = 0;
  for (const Player& p : c.squad)
    if (auto it = c.world.contracts.find(p.id); it != c.world.contracts.end() && it->second.loanFrom.empty() && !(c.seasonEnd < it->second.until)) ++ending;
  widgets::sectionTitle({x + 8, list.y + 12, w - 16, 40}, "Contratos do elenco",
                        str::fmt("%zu jogadores  \xE2\x80\xA2  %d terminam nesta temporada", c.squad.size(), ending));
  Rectangle head{x, list.y + 64, w, 34};
  draw::rect(head, Color{12, 16, 30, 220});
  const TextStyle hs = ts(Face::Heading, 19, theme::textMuted);
  drawTextBox("POS", {head.x + 6, head.y, 66, head.height}, hs, HAlign::Center);
  drawTextBox("NOME", {head.x + 80, head.y, 300, head.height}, hs, HAlign::Left);
  drawTextBox("IDADE", {head.x + 404, head.y, 56, head.height}, hs, HAlign::Center);
  drawTextBox("GER", {head.x + 468, head.y, 50, head.height}, hs, HAlign::Center);
  drawTextBox("CONTRATO", {head.x + 540, head.y, 150, head.height}, hs, HAlign::Left);
  drawTextBox("SALÁRIO / SEM.", {head.x + 690, head.y, 170, head.height}, hs, HAlign::Right);
  drawTextBox("SITUAÇÃO", {head.x + 890, head.y, 200, head.height}, hs, HAlign::Left);
  Rectangle listR{x, head.y + 38, w, list.y + list.height - head.y - 38 - 12};
  WidgetId id = wid("hub.m.contracts");
  ui().setDefaultFocus(id);
  widgets::list(id, listR, static_cast<int>(order.size()), kRowH, s.contractsList, [&](int i, Rectangle row, bool selected, bool focused) {
    const Player& p = c.squad[static_cast<size_t>(order[static_cast<size_t>(i)])];
    const bool hot = selected && focused;
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, rowFill(i, selected, hot));
    const Color text = hot ? theme::textOnLime : theme::text;
    drawTextBox(posCode(p.mainPos()), {row.x + 6, row.y, 66, row.height}, ts(Face::Heading, 22, hot ? theme::textOnLime : theme::cyan), HAlign::Center);
    drawTextBox(views::compactName(p, 320, 23, Face::BodySemi), {row.x + 80, row.y, 320, row.height}, ts(Face::BodySemi, 23, text), HAlign::Left,
                VAlign::Middle, 14);
    drawTextBox(std::to_string(p.age(c.currentDate).value_or(0)), {row.x + 404, row.y, 56, row.height}, ts(Face::BodySemi, 23, text), HAlign::Center);
    widgets::ratingPill({row.x + 468, row.y + (row.height - 30) / 2, 50, 30}, p.overall());
    auto it = c.world.contracts.find(p.id);
    std::string until = "\xE2\x80\x94", wage, situation;
    Color uc = text;
    if (it != c.world.contracts.end()) {
      const Contract& k = it->second;
      if (!k.loanFrom.empty()) {
        until = "Empréstimo";
        situation = "Emprestado pelo " + clubName(db, k.loanFrom);
        wage = moneyFor(c, k.wageWeekly * k.loanWageShare);
      } else {
        until = std::to_string(k.until.year);
        wage = moneyFor(c, k.wageWeekly);
        if (!(c.seasonEnd < k.until)) uc = hot ? theme::textOnLime : theme::warning;
      }
    }
    if (career::listedForSale(c, p.id)) situation = "À venda";
    if (career::listedForLoan(c, p.id)) situation += situation.empty() ? "Para empréstimo" : " e empréstimo";
    drawTextBox(until, {row.x + 540, row.y, 150, row.height}, ts(Face::Heading, 22, uc), HAlign::Left);
    drawTextBox(wage, {row.x + 690, row.y, 170, row.height}, ts(Face::BodySemi, 21, text), HAlign::Right, VAlign::Middle, 13);
    drawTextBox(situation, {row.x + 890, row.y, row.width - 900, row.height}, ts(Face::BodyMedium, 19, hot ? theme::textOnLime : theme::limeText),
                HAlign::Left, VAlign::Middle, 12);
  });
  const int sel = std::clamp(s.contractsList.selected, 0, std::max(0, static_cast<int>(order.size()) - 1));
  contractPanel(app, s, order.empty() ? nullptr : &c.squad[static_cast<size_t>(order[static_cast<size_t>(sel)])], detail);
}

const char* moveKind(const PlayerMove& m) {
  if (m.kind == "loan") return "Empréstimo";
  if (m.kind == "loan-return") return "Fim do empréstimo";
  if (m.kind == "release") return "Rescisão";
  if (m.kind == "contract-end") return "Fim de contrato";
  if (m.kind == "retire") return "Aposentadoria";
  if (m.kind == "base") return "Promovido da base";
  if (m.from.empty()) return "Sem custo";
  return "Transferência";
}

void movesView(App& app, State& s, Rectangle r) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  widgets::panel(r);
  std::vector<int> order;
  for (int i = static_cast<int>(c.world.moves.size()) - 1; i >= 0; --i) {
    const PlayerMove& m = c.world.moves[static_cast<size_t>(i)];
    if (s.movesMineOnly && m.from != c.clubId && m.to != c.clubId) continue;
    order.push_back(i);
  }
  const float x = r.x + 12, w = r.width - 24;
  widgets::sectionTitle({x + 8, r.y + 12, w - 460, 40}, "Movimentações da carreira", str::fmt("%zu registro(s)", order.size()));
  widgets::toggle(wid("hub.m.mine"), {x + w - 440, r.y + 10, 440, 50}, "Só do meu clube", s.movesMineOnly);
  Rectangle listR{x, r.y + 70, w, r.height - 82};
  WidgetId id = wid("hub.m.moves");
  ui().setDefaultFocus(id);
  if (order.empty())
    drawTextBox("Nenhuma movimentação registrada.", listR, ts(Face::Heading, 26, theme::textMuted), HAlign::Center);
  widgets::list(id, listR, static_cast<int>(order.size()), kRowH, s.movesList, [&](int i, Rectangle row, bool selected, bool focused) {
    const PlayerMove& m = c.world.moves[static_cast<size_t>(order[static_cast<size_t>(i)])];
    const bool hot = selected && focused;
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, rowFill(i, selected, hot));
    const Color text = hot ? theme::textOnLime : theme::text;
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    drawTextBox(m.date.br(), {row.x + 12, row.y, 130, row.height}, ts(Face::Label, 20, soft), HAlign::Left);
    const Player* p = career::findPlayer(db, c, m.playerId);
    drawTextBox(p ? p->name + " (" + posCode(p->mainPos()) + ")" : m.playerId, {row.x + 150, row.y, 420, row.height}, ts(Face::BodySemi, 22, text),
                HAlign::Left, VAlign::Middle, 13);
    const float cs = row.height - 20;
    crestOrIcon(db, m.from, {row.x + 590, row.y + 10, cs, cs});
    drawTextBox(clubName(db, m.from), {row.x + 590 + cs + 10, row.y, 300, row.height}, ts(Face::BodyMedium, 20, text), HAlign::Left, VAlign::Middle, 12);
    drawIcon(Icon::ArrowRight, {row.x + 930, row.y + (row.height - 26) / 2, 26, 26}, soft);
    crestOrIcon(db, m.to, {row.x + 972, row.y + 10, cs, cs});
    drawTextBox(clubName(db, m.to), {row.x + 972 + cs + 10, row.y, 300, row.height}, ts(Face::BodyMedium, 20, text), HAlign::Left, VAlign::Middle, 12);
    std::string what = moveKind(m);
    if (m.fee > 0) what += "  \xE2\x80\xA2  " + moneyFor(c, m.fee);
    drawTextBox(what, {row.x + row.width - 380, row.y, 368, row.height}, ts(Face::Heading, 20, hot ? theme::textOnLime : theme::limeText), HAlign::Right,
                VAlign::Middle, 12);
  });
}

}  // namespace

void openOfferDialog(App& app, State& s, const std::string& playerId, bool loan) {
  app.openDialog(std::make_unique<OfferDialog>(s, playerId, loan));
}

void marketTab(App& app, State& s, Rectangle area) {
  header(s, {area.x, area.y, area.width, 58});
  const std::vector<std::string> views = {"Buscar jogadores", "Observados", "Negociações", "Contratos", "Movimentações"};
  segmented("hub.m.view", {area.x, area.y + 68, area.width, 54}, views, s.marketView,
            {0, static_cast<int>(s.career.world.shortlist.size()), career::offersWaiting(s.career), 0, 0});
  const Rectangle body{area.x, area.y + 132, area.width, area.height - 132};
  const Rectangle list{body.x, body.y, 1150, body.height};
  const Rectangle detail{body.x + 1166, body.y, body.width - 1166, body.height};
  switch (s.marketView) {
    case 0: searchView(app, s, list, detail); break;
    case 1: shortlistView(app, s, list, detail); break;
    case 2: offersView(app, s, list, detail); break;
    case 3: contractsView(app, s, list, detail); break;
    default: movesView(app, s, body); break;
  }
}

}  // namespace rsf::hub
