#include "career/Market.hpp"

#include <algorithm>
#include <cmath>

#include "career/News.hpp"
#include "career/Season.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "leagues/Database.hpp"
#include "teams/Formation.hpp"

namespace rsf::career {

namespace {

std::string club(const Database& db, const std::string& id) { return clubLabel(db, id); }

std::string fill(std::string t, const std::vector<std::pair<std::string, std::string>>& vars) {
  for (const auto& [k, v] : vars) {
    const std::string key = "{" + k + "}";
    for (size_t at = t.find(key); at != std::string::npos; at = t.find(key, at + v.size())) t.replace(at, key.size(), v);
  }
  return t;
}

std::vector<std::string> universeClubs(const Database& db) {
  std::vector<std::string> out;
  for (const League& l : db.leagues())
    if (l.tier == 1)
      for (const std::string& id : l.clubs) out.push_back(id);
  return out;
}

std::string leagueOf(const Database& db, const std::string& clubId) {
  const Club* cl = db.club(clubId);
  return cl ? cl->leagueId : std::string();
}

int ageOf(const Player& p, const Date& on) { return p.age(on).value_or(26); }

// the date of the player's last arrival at a club
std::optional<Date> arrivedOn(const CareerSave& c, const std::string& playerId, const std::string& clubId) {
  for (auto it = c.world.moves.rbegin(); it != c.world.moves.rend(); ++it)
    if (it->playerId == playerId) return it->to == clubId ? std::optional<Date>(it->date) : std::nullopt;
  return std::nullopt;
}

TransferOffer* openOffer(CareerSave& c, const std::string& playerId, bool buying) {
  for (TransferOffer& o : c.world.offers)
    if (o.playerId == playerId && offerOpen(o) && (buying ? o.buyer == c.clubId : o.seller == c.clubId)) return &o;
  return nullptr;
}

std::string newOfferId(const CareerSave& c) {
  // unique even after the oldest offers were dropped
  for (size_t n = c.world.offers.size() + 1;; ++n) {
    std::string id = str::fmt("of-%s-%zu", c.currentDate.iso().c_str(), n);
    bool used = false;
    for (const TransferOffer& o : c.world.offers) used = used || o.id == id;
    if (!used) return id;
  }
}

// the place of a player among a squad by overall (1 = the best)
int rankIn(const std::vector<Player>& squad, const Player& p) {
  int r = 1;
  for (const Player& q : squad)
    if (q.id != p.id && (q.overall() > p.overall() || (q.overall() == p.overall() && q.id < p.id))) ++r;
  return r;
}

double localOf(const CareerSave& c, double euros) { return fromEur(euros, c.finances.currency); }

// the weakest starter of a club in a 4-3-3: its position and rating there
struct Need {
  Pos pos = Pos::CM;
  int rating = 0;
  int xiAverage = 0;
  bool valid = false;
};
Need weakestPosition(const std::vector<Player>& squad) {
  Need n;
  if (squad.size() < 11) return n;
  const Formation& f = formationById("4-3-3");
  const Lineup xi = autoLineup(squad, f, 0);
  int sum = 0, cnt = 0, worst = 1000;
  for (size_t k = 0; k < xi.starters.size(); ++k) {
    const int idx = xi.starters[k];
    if (idx < 0 || idx >= static_cast<int>(squad.size())) continue;
    const Pos pos = f.slots[k].pos;
    const int r = squad[static_cast<size_t>(idx)].overallAt(pos);
    sum += r;
    ++cnt;
    if (r < worst) {
      worst = r;
      n.pos = pos;
    }
  }
  if (!cnt) return n;
  n.rating = worst;
  n.xiAverage = sum / cnt;
  n.valid = true;
  return n;
}

bool fits(const Player& q, Pos pos) {
  if (q.playsAt(pos)) return true;
  // the wide and central variants of a position
  switch (pos) {
    case Pos::LW: return q.playsAt(Pos::LM);
    case Pos::RW: return q.playsAt(Pos::RM);
    case Pos::LB: return q.playsAt(Pos::LWB);
    case Pos::RB: return q.playsAt(Pos::RWB);
    case Pos::CDM: return q.playsAt(Pos::CM);
    case Pos::CM: return q.playsAt(Pos::CDM) || q.playsAt(Pos::CAM);
    default: return false;
  }
}

Contract withoutLoan(Contract k) {
  k.loanFrom.clear();
  k.loanUntil = Date{};
  k.loanWageShare = 1;
  return k;
}

}  // namespace

// ---------------------------------------------------------------------------
// The windows
// ---------------------------------------------------------------------------
std::vector<TransferWindow> transferWindows(const CareerSave& c) {
  const int start = c.seasonStart.toDays(), end = std::max(c.seasonEnd.toDays(), start + 120);
  const int mid = start + (end - start) / 2;
  return {{"Janela de pré-temporada", Date::fromDays(start - 45), Date::fromDays(start + 24)},
          {"Janela do meio da temporada", Date::fromDays(mid - 10), Date::fromDays(mid + 20)}};
}

std::optional<TransferWindow> windowOn(const CareerSave& c, const Date& d) {
  for (const TransferWindow& w : transferWindows(c))
    if (!(d < w.open) && !(w.close < d)) return w;
  return std::nullopt;
}

std::optional<TransferWindow> nextWindow(const CareerSave& c) {
  for (const TransferWindow& w : transferWindows(c))
    if (c.currentDate < w.open) return w;
  return std::nullopt;
}

std::string windowStatus(const CareerSave& c) {
  if (auto w = windowOn(c, c.currentDate)) return w->name + " aberta até " + w->close.br();
  if (auto n = nextWindow(c)) return "Janela fechada: a próxima abre em " + n->open.br();
  return "Janela fechada até a próxima temporada";
}

// ---------------------------------------------------------------------------
// How a club sees a sale
// ---------------------------------------------------------------------------
SaleView saleView(const Database& db, const CareerSave& c, const Player& p, const std::string& buyer, SquadCache& squads) {
  SaleView v;
  const std::string seller = clubOfPlayer(db, c, p.id);
  const Contract k = contractOf(db, c, p, squads);
  v.value = marketValue(p, c.currentDate, std::max(1, yearsLeft(c, k)));
  if (seller.empty()) {  // a free agent
    v.loanable = false;
    return v;
  }
  if (seller == kRetired) {
    v.forSale = false;
    v.reason = p.name + " encerrou a carreira.";
    return v;
  }
  const std::vector<Player>& sq = squads.get(seller);
  v.rank = rankIn(sq, p);
  double imp = v.rank <= 3 ? 1.45 : v.rank <= 11 ? 1.2 : v.rank <= 18 ? 1.0 : 0.85;
  const int age = ageOf(p, c.currentDate);
  if (age <= 21 && p.potential - p.overall() >= 8) imp *= 1.15;
  if (!buyer.empty() && leagueOf(db, buyer) == leagueOf(db, seller)) imp *= 1.08;  // to a rival
  if (auto w = windowOn(c, c.currentDate))
    if (w->close.toDays() - c.currentDate.toDays() <= 5 && v.rank <= 11) imp *= 1.1;  // no time to replace him
  v.asking = roundFee(v.value * imp);
  const int sellerOvr = squads.overall(seller), buyerOvr = buyer.empty() ? 0 : squads.overall(buyer);
  const std::string name = p.name;
  auto closed = c.world.talksClosed.find(p.id);
  if (!k.loanFrom.empty()) {
    v.forSale = false;
    v.reason = name + " está emprestado ao " + club(db, seller) + " pelo " + club(db, k.loanFrom) + ".";
  } else if (closed != c.world.talksClosed.end() && c.currentDate < closed->second) {
    v.forSale = false;
    v.reason = "O " + club(db, seller) + " encerrou as negociações por " + name + " até " + closed->second.br() + ".";
  } else if (sq.size() <= 18) {
    v.forSale = false;
    v.reason = "O " + club(db, seller) + " tem poucos jogadores e não quer vender.";
  } else if (v.rank == 1 && buyerOvr < sellerOvr + 4) {
    v.forSale = false;
    v.reason = name + " é o principal jogador do " + club(db, seller) + " e não está à venda.";
  } else if (auto at = arrivedOn(c, p.id, seller); at && c.currentDate.toDays() - at->toDays() < 150) {
    v.forSale = false;
    v.reason = name + " chegou ao " + club(db, seller) + " há pouco tempo e não está à venda.";
  }
  v.loanable = k.loanFrom.empty() && (v.rank > 11 || (age <= 21 && v.rank > 6)) && sq.size() > 18;
  return v;
}

// ---------------------------------------------------------------------------
// The managed club buys or borrows
// ---------------------------------------------------------------------------
std::pair<int, int> yearsWanted(const Player& p, const Date& on) {
  const int age = ageOf(p, on);
  if (age <= 23) return {1, 5};
  if (age <= 29) return {2, 5};
  if (age <= 32) return {2, 3};
  return {1, 2};
}

double askedWage(const Database& db, const CareerSave& c, const std::string& playerId) {
  auto p = careerPlayer(db, c, playerId);
  if (!p) return 0;
  SquadCache squads(db, c);
  return wageDemand(db, c, *p, c.clubId, squads);
}

Answer makeOffer(const Database& db, CareerSave& c, const std::string& playerId, double fee, bool loan, double wageShare) {
  Answer a;
  auto pl = careerPlayer(db, c, playerId);
  if (!pl) {
    a.text = "Jogador não encontrado.";
    return a;
  }
  const std::string seller = clubOfPlayer(db, c, playerId);
  const std::string name = pl->name;
  if (seller == c.clubId) {
    a.text = name + " já é do seu clube.";
    return a;
  }
  if (seller == kRetired) {
    a.text = name + " encerrou a carreira.";
    return a;
  }
  if (!seller.empty() && !windowOn(c, c.currentDate)) {
    a.text = "A janela de transferências está fechada. " + windowStatus(c) + ". Jogadores sem clube podem ser contratados a qualquer momento.";
    return a;
  }
  if (static_cast<int>(c.squad.size()) >= kMaxSquad) {
    a.text = str::fmt("O elenco já tem %d jogadores: libere alguém antes de contratar.", kMaxSquad);
    return a;
  }
  fee = roundFee(fee);
  if (!seller.empty() && localOf(c, fee) > c.finances.transferBudget + 1) {
    a.text = "O valor passa do orçamento de transferências (" + str::money(c.finances.transferBudget, c.finances.currency) + ").";
    return a;
  }
  TransferOffer* o = openOffer(c, playerId, true);
  const bool first = !o;
  if (!o) {
    TransferOffer n;
    // the offers his club turned down in the last two weeks count: it
    // tires of low offers (three and the talks are closed)
    for (const TransferOffer& x : c.world.offers)
      if (x.playerId == playerId && x.buyer == c.clubId && x.state == "rejected" && c.currentDate.toDays() - x.made.toDays() <= 14)
        n.rounds = std::max(n.rounds, x.rounds);
    n.id = newOfferId(c);
    n.playerId = playerId;
    n.seller = seller;
    n.buyer = c.clubId;
    n.made = c.currentDate;
    c.world.offers.push_back(std::move(n));
    o = &c.world.offers.back();
  }
  o->loan = loan && !seller.empty();
  o->fee = seller.empty() ? 0 : fee;
  o->wageShare = std::clamp(wageShare, 0.25, 1.0);
  o->expires = c.currentDate.addDays(7);
  if (auto w = windowOn(c, c.currentDate); w && !seller.empty() && w->close < o->expires) o->expires = w->close;
  ++o->rounds;
  a.offerId = o->id;
  if (seller.empty()) {
    o->state = "agreed";
    o->note = name + " está sem clube: negocie o contrato diretamente com ele.";
    a.ok = true;
    a.text = o->note;
    return a;
  }
  SquadCache squads(db, c);
  const SaleView sv = saleView(db, c, *pl, c.clubId, squads);
  const std::vector<std::pair<std::string, std::string>> vars = {
      {"seller", club(db, seller)}, {"name", name}, {"fee", moneyFor(c, o->fee)}, {"asking", moneyFor(c, sv.asking)}};
  if (!o->loan) {
    if (!sv.forSale) {
      o->state = "rejected";
      o->note = sv.reason;
    } else if (o->fee >= sv.asking) {
      o->state = "agreed";
      o->note = fill("O {seller} aceitou a proposta de {fee}. Agora, negocie o contrato com {name}.", vars);
    } else if (o->fee >= sv.asking * 0.8) {
      o->state = "countered";
      o->counter = sv.asking;
      o->note = fill("O {seller} recusou {fee}, mas libera {name} por {asking}.", vars);
    } else {
      o->state = "rejected";
      o->note = fill("O {seller} recusou: {fee} está muito abaixo do que o clube pede por {name}.", vars);
    }
  } else {
    if (!sv.loanable) {
      o->state = "rejected";
      o->note = sv.forSale ? fill("O {seller} não empresta {name}: ele é titular do time.", vars) : sv.reason;
    } else {
      const double minShare = sv.rank <= 18 ? 0.75 : 0.5;
      const double loanFee = roundFee(sv.value * 0.03);
      if (o->wageShare + 1e-6 >= minShare && o->fee + 1 >= loanFee) {
        o->state = "agreed";
        o->note = fill("O {seller} aceita emprestar {name} até o fim da temporada. Falta o jogador aceitar.", vars);
      } else {
        o->state = "countered";
        o->counter = std::max(loanFee, o->fee);
        o->wageShare = std::max(o->wageShare, minShare);
        o->note = fill("O {seller} pede ", vars) + moneyFor(c, o->counter) + str::fmt(" pelo empréstimo e que o seu clube pague %d%% do salário.",
                                                                                     static_cast<int>(std::lround(o->wageShare * 100)));
      }
    }
  }
  if (o->state == "rejected" && o->rounds >= 3) {
    c.world.talksClosed[playerId] = c.currentDate.addDays(14);
    o->note += " Negociações encerradas por 14 dias.";
  }
  if (first && o->state != "rejected" && (sv.value >= 8e6 || pl->overall() >= 78))
    addNews(c, "rumor", club(db, c.clubId) + " faz proposta por " + name,
            "O " + club(db, c.clubId) + " procurou o " + club(db, seller) + (o->loan ? " para pedir o empréstimo de " : " para contratar ") +
                name + ". As conversas continuam.",
            {c.clubId, seller}, 1, playerId);
  a.ok = o->state == "agreed" || o->state == "countered";
  a.text = o->note;
  return a;
}

Answer acceptCounter(const Database& db, CareerSave& c, const std::string& offerId) {
  Answer a;
  TransferOffer* o = findOffer(c, offerId);
  a.offerId = offerId;
  if (!o || o->state != "countered" || o->buyer != c.clubId) {
    a.text = "Não há contraproposta para aceitar.";
    return a;
  }
  if (localOf(c, o->counter) > c.finances.transferBudget + 1) {
    a.text = "O valor pedido passa do orçamento de transferências (" + str::money(c.finances.transferBudget, c.finances.currency) + ").";
    return a;
  }
  o->fee = o->counter;
  o->state = "agreed";
  const Player* p = findPlayer(db, c, o->playerId);
  o->note = "Acordo com o " + club(db, o->seller) + ": " + moneyFor(c, o->fee) + ". Agora, " +
            (o->loan ? "falta o jogador aceitar o empréstimo." : "negocie o contrato com " + (p ? p->name : std::string("o jogador")) + ".");
  a.ok = true;
  a.text = o->note;
  return a;
}

void withdrawOffer(CareerSave& c, const std::string& offerId) {
  if (TransferOffer* o = findOffer(c, offerId); o && offerOpen(*o)) {
    o->state = "withdrawn";
    o->note = "Proposta retirada.";
  }
}

Answer offerTerms(const Database& db, CareerSave& c, const std::string& offerId, double wage, int years) {
  Answer a;
  a.offerId = offerId;
  TransferOffer* o = findOffer(c, offerId);
  if (!o || o->buyer != c.clubId || o->state != "agreed") {
    a.text = "Não há acordo com o clube do jogador.";
    return a;
  }
  auto pl = careerPlayer(db, c, o->playerId);
  if (!pl || clubOfPlayer(db, c, o->playerId) != o->seller) {
    o->state = "withdrawn";
    a.text = o->note = "O jogador não está mais disponível.";
    return a;
  }
  const std::string name = pl->name;
  if (!o->seller.empty() && !windowOn(c, c.currentDate)) {
    o->state = "expired";
    a.text = o->note = "A janela de transferências fechou antes do acordo.";
    return a;
  }
  if (static_cast<int>(c.squad.size()) >= kMaxSquad) {
    a.text = str::fmt("O elenco já tem %d jogadores: libere alguém antes de contratar.", kMaxSquad);
    return a;
  }
  if (localOf(c, o->fee) > c.finances.transferBudget + 1) {
    a.text = "O valor da transferência passa do orçamento disponível (" + str::money(c.finances.transferBudget, c.finances.currency) + ").";
    return a;
  }
  SquadCache squads(db, c);
  const SaleView sv = saleView(db, c, *pl, c.clubId, squads);
  std::vector<Player> withHim = c.squad;
  withHim.push_back(*pl);
  const int rankHere = rankIn(withHim, *pl);
  const int age = ageOf(*pl, c.currentDate);
  auto refuse = [&](const std::string& why) {
    ++o->rounds;
    o->note = why;
    if (o->rounds >= 6) {
      o->state = "refused";
      o->note += " " + name + " encerrou as conversas.";
    }
    a.text = o->note;
    return a;
  };
  if (o->loan) {
    if (rankHere > 16 && age > 22)
      return refuse(name + " prefere continuar no " + club(db, o->seller) + " a ser reserva no " + club(db, c.clubId) + ".");
    Contract k = contractOf(db, c, *pl, squads);
    k.loanFrom = o->seller;
    k.loanUntil = c.seasonEnd;
    k.loanWageShare = o->wageShare;
    if (localOf(c, k.wageWeekly * k.loanWageShare) + c.finances.wagesWeekly > c.finances.wageBudgetWeekly + 1)
      return refuse("A diretoria não aprova: a parte do salário passa do orçamento salarial.");
    const std::string seller = o->seller;
    const double fee = o->fee;
    movePlayer(db, c, o->playerId, c.clubId, fee, "loan", &k);
    c.finances.transferBudget -= localOf(c, fee);
    c.finances.balance -= localOf(c, fee);
    c.world.budgets[seller] += fee;
    o = findOffer(c, offerId);
    o->state = "done";
    o->note = name + " chega por empréstimo até o fim da temporada.";
    c.training.cohesion = std::max(0, c.training.cohesion - 1);
    addNews(c, "mercado", club(db, c.clubId) + " acerta o empréstimo de " + name,
            name + " (" + posCode(pl->mainPos()) + str::fmt(", %d anos, geral %d) chega do ", age, pl->overall()) + club(db, seller) +
                " por empréstimo até " + c.seasonEnd.br() + str::fmt(". O clube paga %d%% do salário.", static_cast<int>(std::lround(o->wageShare * 100))),
            {c.clubId, seller}, 2, o->playerId);
    mail(c, "Diretoria", "board", "Empréstimo concluído: " + name, o->note);
    a.ok = true;
    a.text = o->note;
    return a;
  }
  // a transfer: his club, the years, the wage, the board's budget
  const auto [ymin, ymax] = yearsWanted(*pl, c.currentDate);
  const double demand = wageDemand(db, c, *pl, c.clubId, squads);
  const int buyerOvr = squads.overall(c.clubId);
  const int sellerOvr = o->seller.empty() ? 0 : squads.overall(o->seller);
  if (!o->seller.empty() && buyerOvr < sellerOvr - 5 && sv.rank <= 14)
    return refuse(name + " não quer trocar o " + club(db, o->seller) + " por um clube de menor expressão.");
  if (years < ymin || years > ymax) return refuse(name + str::fmt(" quer um contrato de %d a %d anos.", ymin, ymax));
  if (wage < demand * 0.97) return refuse(name + " pede " + moneyFor(c, demand) + " por semana.");
  if (localOf(c, wage) + c.finances.wagesWeekly > c.finances.wageBudgetWeekly + 1)
    return refuse("A diretoria não aprova: o salário de " + moneyFor(c, wage) + " passa do orçamento salarial (restam " +
                  str::money(std::max(0.0, c.finances.wageBudgetWeekly - c.finances.wagesWeekly), c.finances.currency) + " por semana).");
  Contract k;
  k.wageWeekly = roundWage(wage);
  k.until = contractEnd(c, years);
  const std::string seller = o->seller;
  const double fee = o->fee;
  movePlayer(db, c, o->playerId, c.clubId, fee, seller.empty() ? "free" : "transfer", &k);
  c.finances.transferBudget -= localOf(c, fee);
  c.finances.balance -= localOf(c, fee);
  if (!seller.empty()) c.world.budgets[seller] += fee;
  o = findOffer(c, offerId);
  o->state = "done";
  o->note = name + " é o novo reforço do " + club(db, c.clubId) + ".";
  c.training.cohesion = std::max(0, c.training.cohesion - 2);
  const std::string body = name + " (" + posCode(pl->mainPos()) + str::fmt(", %d anos, geral %d) ", age, pl->overall()) +
                           (seller.empty() ? "estava sem clube e assina" : "chega do " + club(db, seller) + " por " + moneyFor(c, fee) + " e assina") +
                           " contrato até " + k.until.br() + ".";
  addNews(c, "mercado", club(db, c.clubId) + " contrata " + name, body, {c.clubId, seller}, fee >= 10e6 || pl->overall() >= 80 ? 3 : 2,
          o->playerId);
  mail(c, "Diretoria", "board", "Contratação concluída: " + name, body);
  // a big signing is presented to the press
  if (rankIn(c.squad, *pl) <= 5 || fee >= 15e6) c.press.special.push_back("signing:" + o->playerId);
  a.ok = true;
  a.text = o->note;
  return a;
}

// ---------------------------------------------------------------------------
// The managed club's players
// ---------------------------------------------------------------------------
double renewalWage(const Database& db, const CareerSave& c, const std::string& playerId) {
  for (const Player& p : c.squad)
    if (p.id == playerId) {
      SquadCache squads(db, c);
      return wageDemand(db, c, p, c.clubId, squads);
    }
  return 0;
}

Answer renewContract(const Database& db, CareerSave& c, const std::string& playerId, double wage, int years) {
  Answer a;
  const Player* p = nullptr;
  for (const Player& q : c.squad)
    if (q.id == playerId) p = &q;
  auto kt = c.world.contracts.find(playerId);
  if (!p || kt == c.world.contracts.end()) {
    a.text = "O jogador não é do seu elenco.";
    return a;
  }
  Contract& k = kt->second;
  if (!k.loanFrom.empty()) {
    a.text = p->name + " está emprestado: o contrato dele é com o " + club(db, k.loanFrom) + ".";
    return a;
  }
  const SquadStatus* st = findStatus(c, playerId);
  if (st && st->morale < 35) {
    a.text = p->name + " está insatisfeito e não quer conversar sobre renovação agora.";
    return a;
  }
  const auto [ymin, ymax] = yearsWanted(*p, c.currentDate);
  if (years < ymin || years > ymax) {
    a.text = p->name + str::fmt(" quer um contrato de %d a %d anos.", ymin, ymax);
    return a;
  }
  const double demand = renewalWage(db, c, playerId);
  if (wage < demand * 0.97) {
    a.text = p->name + " pede " + moneyFor(c, demand) + " por semana para renovar.";
    return a;
  }
  const double delta = localOf(c, wage - k.wageWeekly);
  if (delta > 0 && c.finances.wagesWeekly + delta > c.finances.wageBudgetWeekly + 1) {
    a.text = "A diretoria não aprova: o novo salário passa do orçamento salarial.";
    return a;
  }
  k.wageWeekly = roundWage(wage);
  k.until = contractEnd(c, years);
  refreshWages(c);
  statusOf(c, playerId).morale = std::min(100, statusOf(c, playerId).morale + 8);
  a.ok = true;
  a.text = p->name + " renovou até " + k.until.br() + ", com salário de " + moneyFor(c, k.wageWeekly) + " por semana.";
  if (rankIn(c.squad, *p) <= 8)
    addNews(c, "mercado", p->name + " renova com o " + club(db, c.clubId),
            p->name + " assinou a renovação do contrato com o " + club(db, c.clubId) + " até " + k.until.br() + ".", {c.clubId}, 2, playerId);
  return a;
}

double releaseCost(const Database& db, const CareerSave& c, const std::string& playerId) {
  (void)db;
  auto it = c.world.contracts.find(playerId);
  if (it == c.world.contracts.end() || !it->second.loanFrom.empty()) return 0;
  const int weeks = std::max(0, (it->second.until.toDays() - c.currentDate.toDays()) / 7);
  return std::round(localOf(c, it->second.wageWeekly * weeks * 0.5) / 1000.0) * 1000.0;
}

Answer releasePlayer(const Database& db, CareerSave& c, const std::string& playerId) {
  Answer a;
  const Player* p = nullptr;
  for (const Player& q : c.squad)
    if (q.id == playerId) p = &q;
  if (!p) {
    a.text = "O jogador não é do seu elenco.";
    return a;
  }
  if (static_cast<int>(c.squad.size()) <= kMinSquad) {
    a.text = str::fmt("O elenco precisa de pelo menos %d jogadores.", kMinSquad);
    return a;
  }
  const std::string name = p->name;
  const Contract k = c.world.contracts.count(playerId) ? c.world.contracts.at(playerId) : Contract{};
  if (!k.loanFrom.empty()) {
    const std::string parent = k.loanFrom;
    movePlayer(db, c, playerId, parent, 0, "loan-return");
    a.ok = true;
    a.text = "O empréstimo de " + name + " foi encerrado: ele voltou ao " + club(db, parent) + ".";
    return a;
  }
  const double cost = releaseCost(db, c, playerId);
  c.finances.balance -= cost;
  movePlayer(db, c, playerId, "", 0, "release");
  a.ok = true;
  a.text = "O contrato de " + name + " foi rescindido (" + str::money(cost, c.finances.currency) + " pagos). Ele está livre no mercado.";
  addNews(c, "mercado", club(db, c.clubId) + " rescinde com " + name, a.text, {c.clubId}, 1, playerId);
  return a;
}

void setListed(CareerSave& c, const std::string& playerId, bool forSale, bool forLoan) {
  auto set = [&](std::vector<std::string>& v, bool on) {
    v.erase(std::remove(v.begin(), v.end(), playerId), v.end());
    if (on) v.push_back(playerId);
  };
  set(c.world.forSale, forSale);
  set(c.world.forLoan, forLoan && !forSale);
}

bool listedForSale(const CareerSave& c, const std::string& id) {
  return std::find(c.world.forSale.begin(), c.world.forSale.end(), id) != c.world.forSale.end();
}
bool listedForLoan(const CareerSave& c, const std::string& id) {
  return std::find(c.world.forLoan.begin(), c.world.forLoan.end(), id) != c.world.forLoan.end();
}

void toggleShortlist(CareerSave& c, const std::string& id) {
  auto& v = c.world.shortlist;
  auto it = std::find(v.begin(), v.end(), id);
  if (it != v.end()) v.erase(it);
  else v.push_back(id);
}

bool shortlisted(const CareerSave& c, const std::string& id) {
  return std::find(c.world.shortlist.begin(), c.world.shortlist.end(), id) != c.world.shortlist.end();
}

TransferOffer* findOffer(CareerSave& c, const std::string& id) {
  for (TransferOffer& o : c.world.offers)
    if (o.id == id) return &o;
  return nullptr;
}

const TransferOffer* findOffer(const CareerSave& c, const std::string& id) {
  for (const TransferOffer& o : c.world.offers)
    if (o.id == id) return &o;
  return nullptr;
}

bool offerOpen(const TransferOffer& o) { return o.state == "pending" || o.state == "countered" || o.state == "agreed"; }

int offersWaiting(const CareerSave& c) {
  int n = 0;
  for (const TransferOffer& o : c.world.offers)
    if (o.seller == c.clubId && o.state == "pending") ++n;
    else if (o.buyer == c.clubId && (o.state == "countered" || o.state == "agreed")) ++n;
  return n;
}

const char* offerStateLabel(const TransferOffer& o, const std::string& managed) {
  const bool selling = o.seller == managed;
  if (o.state == "pending") return selling ? "Aguardando sua resposta" : "Aguardando resposta";
  if (o.state == "countered") return "Contraproposta";
  if (o.state == "agreed") return o.loan ? "Clubes de acordo: falta o jogador" : "Clubes de acordo: negocie o contrato";
  if (o.state == "done") return "Concluída";
  if (o.state == "rejected") return "Recusada";
  if (o.state == "withdrawn") return "Encerrada";
  if (o.state == "expired") return "Expirada";
  if (o.state == "refused") return "O jogador recusou";
  return "";
}

namespace {

// the managed club sells (or lends) the player of an offer received
Answer completeSale(const Database& db, CareerSave& c, TransferOffer& o) {
  Answer a;
  a.offerId = o.id;
  auto pl = careerPlayer(db, c, o.playerId);
  if (!pl || clubOfPlayer(db, c, o.playerId) != c.clubId) {
    o.state = "withdrawn";
    a.text = o.note = "O jogador não está mais no elenco.";
    return a;
  }
  if (!windowOn(c, c.currentDate)) {
    o.state = "expired";
    a.text = o.note = "A janela de transferências fechou.";
    return a;
  }
  if (static_cast<int>(c.squad.size()) <= kMinSquad) {
    a.text = str::fmt("O elenco precisa de pelo menos %d jogadores.", kMinSquad);
    return a;
  }
  const std::string name = pl->name, buyer = o.buyer, id = o.id, playerId = o.playerId;
  const double fee = o.fee;
  const bool loan = o.loan;
  const int rank = rankIn(c.squad, *pl);
  if (loan) {
    Contract k = c.world.contracts.count(playerId) ? c.world.contracts.at(playerId) : Contract{};
    k.loanFrom = c.clubId;
    k.loanUntil = c.seasonEnd;
    k.loanWageShare = o.wageShare;
    movePlayer(db, c, playerId, buyer, fee, "loan", &k);
  } else {
    movePlayer(db, c, playerId, buyer, fee, "transfer");
  }
  // the board keeps a fifth of a sale
  c.finances.transferBudget += localOf(c, fee) * (loan ? 1.0 : 0.8);
  c.finances.balance += localOf(c, fee);
  c.world.budgets[buyer] -= fee;
  TransferOffer* done = findOffer(c, id);
  done->state = "done";
  done->note = loan ? name + " foi emprestado ao " + club(db, buyer) + " até o fim da temporada."
                    : name + " foi vendido ao " + club(db, buyer) + " por " + moneyFor(c, fee) + ".";
  if (!loan && rank <= 3) c.press.fanSupport = std::max(0, c.press.fanSupport - 4);
  addNews(c, "mercado",
          loan ? club(db, c.clubId) + " empresta " + name + " ao " + club(db, buyer)
               : club(db, c.clubId) + " vende " + name + " ao " + club(db, buyer),
          done->note + (loan ? "" : " A diretoria libera 80% do valor para novas contratações."), {c.clubId, buyer},
          !loan && (rank <= 5 || fee >= 10e6) ? 3 : 2, playerId);
  a.ok = true;
  a.text = done->note;
  return a;
}

double aiMaxFor(const TransferOffer& o, double value) {
  // how far the club goes: decided for each offer
  const double extra = static_cast<double>(hashString(o.id + "|teto") % 1000) / 1000.0;
  return roundFee(value * (1.1 + 0.25 * extra));
}

}  // namespace

Answer acceptIncoming(const Database& db, CareerSave& c, const std::string& offerId) {
  Answer a;
  TransferOffer* o = findOffer(c, offerId);
  if (!o || o->seller != c.clubId || o->state != "pending") {
    a.text = "Não há proposta aguardando resposta.";
    return a;
  }
  return completeSale(db, c, *o);
}

Answer rejectIncoming(const Database& db, CareerSave& c, const std::string& offerId) {
  Answer a;
  TransferOffer* o = findOffer(c, offerId);
  if (!o || o->seller != c.clubId || o->state != "pending") {
    a.text = "Não há proposta aguardando resposta.";
    return a;
  }
  o->state = "rejected";
  o->note = "Proposta recusada.";
  a.ok = true;
  a.text = "Você recusou a proposta do " + club(db, o->buyer) + ".";
  // a bigger club wanted him: he is disappointed
  SquadCache squads(db, c);
  if (!o->loan && squads.overall(o->buyer) > squads.overall(c.clubId) + 3) {
    SquadStatus& st = statusOf(c, o->playerId);
    st.morale = std::max(10, st.morale - 8);
    const Player* p = findPlayer(db, c, o->playerId);
    a.text += " " + (p ? p->name : std::string("O jogador")) + " ficou decepcionado por não poder ir para um clube maior.";
  }
  return a;
}

Answer counterIncoming(const Database& db, CareerSave& c, const std::string& offerId, double fee) {
  Answer a;
  TransferOffer* o = findOffer(c, offerId);
  if (!o || o->seller != c.clubId || o->state != "pending") {
    a.text = "Não há proposta aguardando resposta.";
    return a;
  }
  auto pl = careerPlayer(db, c, o->playerId);
  if (!pl) {
    a.text = "Jogador não encontrado.";
    return a;
  }
  SquadCache squads(db, c);
  const double value = marketValue(*pl, c.currentDate, std::max(1, yearsLeft(c, contractOf(db, c, *pl, squads))));
  double top = aiMaxFor(*o, value);
  auto bud = c.world.budgets.find(o->buyer);
  if (bud != c.world.budgets.end()) top = std::min(top, std::max(o->fee, bud->second));
  fee = roundFee(fee);
  if (fee <= top) {
    o->fee = fee;
    Answer done = completeSale(db, c, *o);
    if (done.ok) done.text = "O " + club(db, o->buyer) + " aceitou pagar " + moneyFor(c, fee) + ". " + done.text;
    return done;
  }
  ++o->rounds;
  if (o->rounds < 3 && top > o->fee) {
    o->fee = top;
    o->note = "O " + club(db, o->buyer) + " melhorou a proposta para " + moneyFor(c, top) + " e diz que é a oferta final.";
    a.ok = true;
    a.text = o->note;
    return a;
  }
  o->state = "withdrawn";
  o->note = "O " + club(db, o->buyer) + " desistiu da negociação.";
  a.text = o->note;
  return a;
}

// ---------------------------------------------------------------------------
// The search
// ---------------------------------------------------------------------------
int positionGroup(Pos p) {
  switch (p) {
    case Pos::GK: return 1;
    case Pos::CB:
    case Pos::LB:
    case Pos::RB:
    case Pos::LWB:
    case Pos::RWB: return 2;
    case Pos::CDM:
    case Pos::CM:
    case Pos::CAM:
    case Pos::LM:
    case Pos::RM: return 3;
    default: return 4;
  }
}

std::vector<MarketRow> searchPlayers(const Database& db, const CareerSave& c, const PlayerFilter& f, size_t limit) {
  std::vector<MarketRow> out;
  SquadCache squads(db, c);
  const std::string query = utf8::fold(str::trim(f.text));
  auto consider = [&](const Player& p, const std::string& clubId) {
    if (f.group && positionGroup(p.mainPos()) != f.group) return;
    const int ovr = p.overall();
    if (ovr < f.minOvr) return;
    const int age = ageOf(p, c.currentDate);
    if (age > f.maxAge) return;
    if (!query.empty() && utf8::fold(p.name).find(query) == std::string::npos) return;
    MarketRow r;
    r.playerId = p.id;
    r.clubId = clubId;
    r.ovr = ovr;
    r.pot = std::max(p.potential, ovr);
    r.age = age;
    r.value = marketValue(p, c.currentDate, clubId.empty() ? 1 : std::max(1, yearsLeft(c, contractOf(db, c, p, squads))));
    if (f.maxValue > 0 && r.value > f.maxValue) return;
    out.push_back(std::move(r));
  };
  if (!f.freeOnly)
    for (const std::string& cid : universeClubs(db)) {
      if (cid == c.clubId) continue;
      if (!f.leagueId.empty() && leagueOf(db, cid) != f.leagueId) continue;
      for (const Player& p : squads.get(cid)) consider(p, cid);
    }
  if (f.leagueId.empty() || f.freeOnly)
    for (const Player& p : freeAgents(db, c)) consider(p, "");
  std::stable_sort(out.begin(), out.end(), [](const MarketRow& a, const MarketRow& b) {
    if (a.ovr != b.ovr) return a.ovr > b.ovr;
    return a.value < b.value;
  });
  if (out.size() > limit) out.resize(limit);
  return out;
}

// ---------------------------------------------------------------------------
// The days
// ---------------------------------------------------------------------------
namespace {

bool notable(const Database& db, const CareerSave& c, const Player& p, const std::string& a, const std::string& b, double fee) {
  return p.overall() >= 78 || fee >= 15e6 || leagueOf(db, a) == c.leagueId || leagueOf(db, b) == c.leagueId;
}

// a club of the AI looks for a player for its weakest position
void aiLookForPlayer(const Database& db, CareerSave& c, SquadCache& squads, const std::string& buyer, const TransferWindow& w, Rng& rng) {
  const std::vector<Player>& bsq = squads.get(buyer);
  if (bsq.size() >= 33) return;
  const Need need = weakestPosition(bsq);
  if (!need.valid) return;
  if (need.rating >= need.xiAverage - 1 && bsq.size() >= 22) return;  // no real need
  const double budget = c.world.budgets.count(buyer) ? c.world.budgets.at(buyer) : 0.0;
  const int buyerOvr = squads.overall(buyer);
  struct Cand {
    std::string id, from;
    double fee;
    double score;
  };
  std::optional<Cand> best;
  auto consider = [&](const Player& q, const std::string& from) {
    if (!fits(q, need.pos)) return;
    const int r = q.overallAt(need.pos);
    if (r < need.rating + 3 || q.overall() > need.xiAverage + 6 || ageOf(q, c.currentDate) > 31) return;
    for (const PendingDeal& d : c.world.pending)
      if (d.playerId == q.id) return;
    double fee = 0;
    if (!from.empty()) {
      if (squads.overall(from) > buyerOvr + 2 && from != "") {
        // a bigger club sells only the players it does not need
        if (rankIn(squads.get(from), q) <= 14) return;
      }
      const SaleView sv = saleView(db, c, q, buyer, squads);
      if (!sv.forSale) return;
      fee = roundFee(sv.asking * (0.95 + 0.13 * rng.uniform()));
      if (fee > budget) return;
    }
    const double score = (r - need.rating) * 3.0 - (budget > 0 ? fee / budget * 4.0 : 0.0) + rng.uniform() * 2.0;
    if (!best || score > best->score) best = Cand{q.id, from, fee, score};
  };
  for (const std::string& cid : universeClubs(db)) {
    if (cid == buyer || cid == c.clubId) continue;
    for (const Player& q : squads.get(cid)) consider(q, cid);
  }
  for (const Player& q : freeAgents(db, c)) consider(q, "");
  if (!best) return;
  PendingDeal d;
  d.playerId = best->id;
  d.from = best->from;
  d.to = buyer;
  d.fee = best->fee;
  d.announced = c.currentDate;
  d.completes = Date::fromDays(std::min(w.close.toDays(), c.currentDate.toDays() + rng.range(2, 6)));
  d.fallsThrough = rng.uniform() < 0.15;
  c.world.budgets[buyer] = budget - d.fee;  // kept for the deal
  c.world.pending.push_back(d);
  auto pl = careerPlayer(db, c, d.playerId);
  if (pl && notable(db, c, *pl, d.from, d.to, d.fee))
    addNews(c, "rumor", club(db, buyer) + " negocia a contratação de " + pl->name,
            d.from.empty() ? pl->name + " está sem clube e conversa com o " + club(db, buyer) + "."
                           : "O " + club(db, buyer) + " está perto de um acordo com o " + club(db, d.from) + " por " + pl->name + " (" +
                                 posCode(pl->mainPos()) + str::fmt(", geral %d). Valor estimado: ", pl->overall()) + moneyFor(c, d.fee) + ".",
            {buyer, d.from}, 1, d.playerId);
}

// the interest of a club of the AI in a player of the managed club
void aiInterestInOurs(const Database& db, CareerSave& c, SquadCache& squads, const TransferWindow& w, Rng& rng) {
  const int ourOvr = squads.overall(c.clubId);
  std::vector<const Player*> order;
  for (const Player& p : c.squad) order.push_back(&p);
  std::stable_sort(order.begin(), order.end(), [](const Player* a, const Player* b) { return a->overall() > b->overall(); });
  for (size_t i = 0; i < order.size(); ++i) {
    const Player& p = *order[i];
    const bool sale = listedForSale(c, p.id), loan = listedForLoan(c, p.id);
    bool busy = false;
    for (const PendingDeal& d : c.world.pending) busy = busy || d.playerId == p.id;
    for (const TransferOffer& o : c.world.offers) busy = busy || (o.playerId == p.id && offerOpen(o));
    if (busy) continue;
    const auto kt = c.world.contracts.find(p.id);
    if (kt != c.world.contracts.end() && !kt->second.loanFrom.empty()) continue;  // ours on loan from another club
    const double chance = sale ? 0.12 : loan ? 0.15 : i < 8 ? 0.006 : 0.002;
    if (rng.uniform() >= chance) continue;
    const double value = marketValue(p, c.currentDate, std::max(1, yearsLeft(c, kt != c.world.contracts.end() ? kt->second : Contract{})));
    std::vector<std::string> fitsAt;
    for (const std::string& cid : universeClubs(db)) {
      if (cid == c.clubId) continue;
      const int bo = squads.overall(cid);
      const double budget = c.world.budgets.count(cid) ? c.world.budgets.at(cid) : 0.0;
      const std::vector<Player>& sq = squads.get(cid);
      if (sq.size() >= 33) continue;
      if (loan) {
        if (bo > ourOvr || rankIn(sq, p) > 14) continue;
      } else {
        if (budget < value * 0.85) continue;
        if (!sale && bo < ourOvr - 3) continue;  // unsolicited: clubs of a similar size or bigger
        const Need n = weakestPosition(sq);
        if (!n.valid || !fits(p, n.pos) || p.overallAt(n.pos) <= n.rating + 1) continue;
      }
      fitsAt.push_back(cid);
    }
    if (fitsAt.empty()) continue;
    const std::string buyer = fitsAt[static_cast<size_t>(rng.range(0, static_cast<int>(fitsAt.size()) - 1))];
    PendingDeal d;
    d.playerId = p.id;
    d.from = c.clubId;
    d.to = buyer;
    d.loan = loan;
    d.fee = loan ? roundFee(value * 0.02) : roundFee(value * (0.85 + 0.2 * rng.uniform()) * (sale ? 0.92 : 1.0));
    d.announced = c.currentDate;
    d.completes = Date::fromDays(std::min(w.close.toDays() - 1, c.currentDate.toDays() + rng.range(1, 4)));
    d.fallsThrough = rng.uniform() < (sale || loan ? 0.1 : 0.3);
    if (d.completes < c.currentDate) continue;
    c.world.pending.push_back(d);
    if (!sale && !loan)
      addNews(c, "rumor", club(db, buyer) + " de olho em " + p.name,
              "O " + club(db, buyer) + " acompanha " + p.name + ", do " + club(db, c.clubId) + ", e pode fazer uma proposta nos próximos dias.",
              {c.clubId, buyer}, 2, p.id);
  }
}

}  // namespace

namespace {

// The contracts of the squad that end with the season: the coach is told
// when the season starts and two months before it ends.
void contractReminder(const Database& db, CareerSave& c) {
  const bool start = c.currentDate == c.seasonStart, late = c.currentDate == c.seasonEnd.addDays(-60);
  if (!start && !late) return;
  std::vector<std::string> names;
  for (const Player& p : c.squad) {
    auto it = c.world.contracts.find(p.id);
    if (it != c.world.contracts.end() && it->second.loanFrom.empty() && !(c.seasonEnd < it->second.until))
      names.push_back(p.name + " (" + posCode(p.mainPos()) + str::fmt(", geral %d)", p.overall()));
  }
  if (names.empty()) return;
  std::string body = start ? "Estes contratos terminam ao fim da temporada:" : "Faltam dois meses para o fim da temporada e estes contratos ainda não foram renovados:";
  for (const std::string& n : names) body += "\n• " + n;
  body += "\n\nQuem não renovar deixa o clube sem custo ao fim da temporada. Negocie na aba Mercado, em Contratos.";
  mail(c, "Diretor de futebol", "board", str::fmt("Contratos a vencer: %zu jogador(es)", names.size()), body);
  (void)db;
}

}  // namespace

void marketDay(const Database& db, CareerSave& c) {
  const Date today = c.currentDate;
  contractReminder(db, c);
  // the offers that expire
  for (TransferOffer& o : c.world.offers)
    if (offerOpen(o) && o.expires < today) {
      o.state = "expired";
      o.note = "A proposta expirou.";
    }
  for (auto it = c.world.talksClosed.begin(); it != c.world.talksClosed.end();)
    if (it->second < today) it = c.world.talksClosed.erase(it);
    else ++it;
  // the history of finished offers: the last 120
  while (c.world.offers.size() > 160) {
    auto it = std::find_if(c.world.offers.begin(), c.world.offers.end(), [](const TransferOffer& o) { return !offerOpen(o); });
    if (it == c.world.offers.end()) break;
    c.world.offers.erase(it);
  }
  const auto w = windowOn(c, today);
  if (!w) {
    c.world.pending.clear();
    return;
  }
  Rng rng(hashString(c.id + "|mercado|" + today.iso()));
  SquadCache squads(db, c);
  // the deals that complete today
  std::vector<PendingDeal> due, later;
  for (const PendingDeal& d : c.world.pending) (d.completes <= today ? due : later).push_back(d);
  c.world.pending = later;
  for (const PendingDeal& d : due) {
    auto pl = careerPlayer(db, c, d.playerId);
    if (!pl) continue;
    if (d.from == c.clubId) {
      // the interest in our player becomes an offer
      if (d.fallsThrough || clubOfPlayer(db, c, d.playerId) != c.clubId) continue;
      TransferOffer o;
      o.id = newOfferId(c);
      o.playerId = d.playerId;
      o.seller = c.clubId;
      o.buyer = d.to;
      o.loan = d.loan;
      o.fee = d.fee;
      o.wageShare = d.loan ? 0.5 + 0.1 * rng.range(0, 5) : 1.0;
      o.made = today;
      o.expires = Date::fromDays(std::min(w->close.toDays(), today.toDays() + 4));
      o.state = "pending";
      o.note = d.loan ? "O " + club(db, d.to) + " quer " + pl->name +
                            str::fmt(" emprestado e pagaria %d%% do salário.", static_cast<int>(std::lround(o.wageShare * 100)))
                      : "O " + club(db, d.to) + " oferece " + moneyFor(c, d.fee) + " por " + pl->name + ".";
      c.world.offers.push_back(o);
      mail(c, "Diretor de futebol", "board", (d.loan ? "Pedido de empréstimo: " : "Proposta por ") + pl->name,
           o.note + " Responda na aba Mercado até " + o.expires.br() + ".");
      if (!d.loan)
        addNews(c, "mercado", club(db, d.to) + " faz proposta por " + pl->name, o.note, {c.clubId, d.to}, 2, d.playerId);
      continue;
    }
    if (d.fallsThrough || clubOfPlayer(db, c, d.playerId) != d.from) {
      c.world.budgets[d.to] += d.fee;  // the money comes back
      if (d.fallsThrough && notable(db, c, *pl, d.from, d.to, d.fee))
        addNews(c, "rumor", "Negociação entre " + club(db, d.to) + " e " + pl->name + " esfria",
                "O " + club(db, d.to) + " desistiu da contratação de " + pl->name + " depois de não chegar a um acordo.", {d.to, d.from}, 1,
                d.playerId);
      continue;
    }
    if (d.loan) {
      Contract k = contractOf(db, c, *pl, squads);
      k.loanFrom = d.from;
      k.loanUntil = c.seasonEnd;
      k.loanWageShare = 0.75;
      movePlayer(db, c, d.playerId, d.to, d.fee, "loan", &k);
    } else {
      movePlayer(db, c, d.playerId, d.to, d.fee, d.from.empty() ? "free" : "transfer");
    }
    if (!d.from.empty()) c.world.budgets[d.from] += d.fee;
    squads.invalidate(d.from);
    squads.invalidate(d.to);
    if (notable(db, c, *pl, d.from, d.to, d.fee))
      addNews(c, "mercado", club(db, d.to) + " acerta com " + pl->name,
              d.from.empty() ? pl->name + " estava sem clube e assinou com o " + club(db, d.to) + "."
                             : pl->name + " deixa o " + club(db, d.from) + " e reforça o " + club(db, d.to) + " por " + moneyFor(c, d.fee) + ".",
              {d.to, d.from}, pl->overall() >= 82 || d.fee >= 30e6 ? 2 : 1, d.playerId);
  }
  // new deals of the clubs of the AI
  std::vector<std::string> clubs;
  for (const std::string& id : universeClubs(db))
    if (id != c.clubId) clubs.push_back(id);
  if (!clubs.empty()) {
    const int attempts = std::max(1, static_cast<int>(std::lround(clubs.size() * 0.05)));
    for (int i = 0; i < attempts; ++i) {
      const std::string& buyer = clubs[static_cast<size_t>(rng.range(0, static_cast<int>(clubs.size()) - 1))];
      aiLookForPlayer(db, c, squads, buyer, *w, rng);
    }
  }
  // the interest in the managed club's players
  aiInterestInOurs(db, c, squads, *w, rng);
}

std::vector<std::string> marketSeasonEnd(const Database& db, CareerSave& c) {
  std::vector<std::string> lines;
  // the loans end
  std::vector<std::pair<std::string, Contract>> loans;
  for (const auto& [id, k] : c.world.contracts)
    if (!k.loanFrom.empty()) loans.push_back({id, k});
  for (const auto& [id, k] : loans) {
    const std::string at = clubOfPlayer(db, c, id);
    const Player* p = findPlayer(db, c, id);
    const std::string name = p ? p->name : id;
    if (k.loanFrom == c.clubId) {
      const Contract back = withoutLoan(k);
      movePlayer(db, c, id, c.clubId, 0, "loan-return", &back);
      lines.push_back(name + " voltou do empréstimo ao " + club(db, at) + ".");
    } else {
      movePlayer(db, c, id, k.loanFrom, 0, "loan-return");
      c.world.contracts.erase(id);
      if (at == c.clubId) lines.push_back(name + " voltou ao " + club(db, k.loanFrom) + " ao fim do empréstimo.");
    }
  }
  // the managed club's contracts that end
  std::vector<std::string> ending;
  for (const Player& p : c.squad) {
    auto it = c.world.contracts.find(p.id);
    if (it != c.world.contracts.end() && it->second.loanFrom.empty() && !(c.seasonEnd < it->second.until)) ending.push_back(p.id);
  }
  for (const std::string& id : ending) {
    const Player* p = findPlayer(db, c, id);
    const std::string name = p ? p->name : id;
    movePlayer(db, c, id, "", 0, "contract-end");
    lines.push_back(name + " deixou o clube ao fim do contrato.");
    addNews(c, "mercado", name + " deixa o " + club(db, c.clubId), name + " não renovou e deixa o clube ao fim do contrato.", {c.clubId},
            2, id);
  }
  for (TransferOffer& o : c.world.offers)
    if (offerOpen(o)) {
      o.state = "expired";
      o.note = "A temporada terminou.";
    }
  c.world.pending.clear();
  c.world.talksClosed.clear();
  return lines;
}

void marketSeasonStart(const Database& db, CareerSave& c) {
  SquadCache squads(db, c);
  for (const std::string& cid : universeClubs(db)) {
    if (cid == c.clubId) continue;
    const Club* cl = db.club(cid);
    if (!cl) continue;
    const CareerFinances f = estimateFinances(cl->country, squads.overall(cid));
    c.world.budgets[cid] = roundFee(toEur(f.transferBudget, f.currency) * 0.5);
  }
}

}  // namespace rsf::career
