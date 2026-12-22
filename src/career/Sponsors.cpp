#include "career/Sponsors.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "career/News.hpp"
#include "career/Season.hpp"
#include "career/World.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"

namespace rsf::career {

namespace {

// ---- the brands: invented syllables and the sector's word ----
struct Sector {
  const char* name;
  const char* pattern;
};
const Sector kSectors[] = {
    {"Seguros", "%s Seguros"},         {"Telecomunicações", "%s Telecom"}, {"Banco digital", "Banco %s"},
    {"Energia", "%s Energia"},         {"Alimentos", "%s Alimentos"},      {"Logística", "%s Logística"},
    {"Tecnologia", "%s Tecnologia"},   {"Saúde", "%s Saúde"},              {"Varejo", "Lojas %s"},
    {"Aviação", "%s Linhas Aéreas"},   {"Construção", "Construtora %s"},   {"Educação", "%s Educação"},
    {"Combustíveis", "%s Combustíveis"}, {"Bebidas", "%s Bebidas"},       {"Veículos", "%s Veículos"},
};
const char* kHead[] = {"Ar",  "Bel", "Cal",  "Dor",  "Ev",   "Fal",  "Gar",  "Hel", "Jor", "Kal",
                       "Lor", "Mar", "Nor",  "Pal",  "Quir", "Ros",  "Sar",  "Tav", "Ur",  "Val",
                       "Zel", "Brav", "Clar", "Trel", "Vent", "Sil", "Dav",  "Mir", "Ter", "Fen"};
const char* kTail[] = {"anta", "exo", "ivia", "ora", "unis", "eta", "ano", "alto", "uro",
                       "ova",  "ama", "ilo",  "aris", "endo", "ita", "ondo", "avia", "esta"};

template <typename T, size_t N>
const T& pick(const T (&a)[N], Rng& rng) {
  return a[static_cast<size_t>(rng.range(0, static_cast<int>(N) - 1))];
}

std::string brandName(Rng& rng, const Sector& s) {
  const std::string core = std::string(pick(kHead, rng)) + pick(kTail, rng);
  return str::fmt(s.pattern, core.c_str());
}

double slotWeeks(const std::string& slot) {
  if (slot == "master") return 9.0;
  if (slot == "manga") return 2.5;
  return 1.2;
}

// what the club can expect this season (its strength in its league)
struct Outlook {
  int rank = 1, clubs = 1, rounds = 0, matches = 0;
  double wr = 0.4, lr = 0.3, gpm = 1.4;
};
Outlook outlook(const Database& db, const CareerSave& c) {
  Outlook o;
  const comp::Competition* lg = c.league();
  if (!lg) return o;
  SquadCache sq(db, c);
  const int mine = sq.overall(c.clubId);
  o.clubs = std::max<int>(1, static_cast<int>(lg->clubs.size()));
  for (const std::string& id : lg->clubs)
    if (id != c.clubId && sq.overall(id) > mine) ++o.rank;
  for (const comp::Fixture& f : lg->fixtures)
    if (f.involves(c.clubId)) ++o.rounds;
  if (!o.rounds) o.rounds = (o.clubs - 1) * 2;
  const double t = o.clubs > 1 ? (o.rank - 1.0) / (o.clubs - 1.0) : 0.5;
  o.wr = 0.62 - 0.40 * t;
  o.lr = 0.14 + 0.40 * t;
  o.gpm = 1.85 - 0.75 * t;
  o.matches = o.rounds;
  for (const comp::Competition& k : c.competitions)
    if (k.kind != "league" && comp::takesPart(k, c.clubId)) o.matches += k.kind == "international" ? 7 : 4;
  return o;
}

std::string leagueName(const CareerSave& c) {
  const comp::Competition* lg = c.league();
  return lg ? lg->name : std::string("liga");
}

// "à semifinal", "às quartas de final", "aos 16 avos de final", "à fase de grupos"
std::string toStage(const std::string& name) {
  std::string lower = name;
  if (!lower.empty() && lower[0] >= 'A' && lower[0] <= 'Z') lower[0] = static_cast<char>(lower[0] - 'A' + 'a');
  if (name.rfind("Quartas", 0) == 0 || name.rfind("Oitavas", 0) == 0) return "às " + lower;
  if (name.find("avos") != std::string::npos) return "aos " + lower;
  if (name == "Final" || name == "Semifinal") return "à " + lower;
  return "à fase \"" + name + "\"";
}

// whether the club played in a stage of a competition
bool reachedStage(const comp::Competition& k, int stage, const std::string& club) {
  if (stage < 0 || stage >= static_cast<int>(k.stages.size())) return false;
  const comp::Stage& s = k.stages[static_cast<size_t>(stage)];
  for (const comp::Tie& t : s.ties)
    if (t.a == club || t.b == club) return true;
  for (const auto& g : s.groups)
    if (std::find(g.begin(), g.end(), club) != g.end()) return true;
  return false;
}

int stageWithClubs(const comp::Competition& k, int clubs) {
  const std::string name = comp::knockoutRoundName(clubs);
  for (size_t i = 0; i < k.stages.size(); ++i)
    if (k.stages[i].kind == comp::StageKind::Knockout && k.stages[i].name == name) return static_cast<int>(i);
  return -1;
}

struct LeagueStats {
  int won = 0, drawn = 0, lost = 0, left = 0;
};
LeagueStats leagueStats(const CareerSave& c) {
  LeagueStats s;
  const comp::Competition* lg = c.league();
  if (!lg) return s;
  for (const comp::Fixture& f : lg->fixtures) {
    if (!f.involves(c.clubId)) continue;
    if (!f.played) {
      ++s.left;
      continue;
    }
    const bool home = f.home == c.clubId;
    const int mine = home ? f.hg : f.ag, theirs = home ? f.ag : f.hg;
    if (mine > theirs) ++s.won;
    else if (mine < theirs) ++s.lost;
    else ++s.drawn;
  }
  return s;
}

int seasonGoals(const CareerSave& c) {
  int n = 0;
  for (const comp::Competition& k : c.competitions)
    for (const comp::Fixture& f : k.fixtures)
      if (f.played && f.involves(c.clubId)) n += f.home == c.clubId ? f.hg : f.ag;
  return n;
}

double roundMoney(double v) {
  const double step = v >= 10e6 ? 250e3 : v >= 1e6 ? 50e3 : 10e3;
  return std::max(step, std::round(v / step) * step);
}

// the share of the season still to come (1 before it starts)
double seasonShare(const CareerSave& c) {
  const int len = std::max(1, c.seasonEnd.toDays() - c.seasonStart.toDays());
  const int from = std::max(c.currentDate.toDays(), c.seasonStart.toDays());
  return std::clamp(static_cast<double>(c.seasonEnd.toDays() - from) / len, 0.0, 1.0);
}

bool hasOffers(const CareerSave& c, const std::string& slot) {
  for (const SponsorDeal& d : c.sponsors)
    if (!d.signedDeal && d.slot == slot) return true;
  return false;
}

void addOffers(const Database& db, CareerSave& c, const std::string& slot, bool tell) {
  std::vector<SponsorDeal> offers = sponsorOffers(db, c, slot);
  if (offers.empty()) return;
  for (SponsorDeal& o : offers) c.sponsors.push_back(o);
  if (tell) {
    std::string body = "O departamento comercial recebeu propostas para o espaço \"" + std::string(sponsorSlotName(slot)) + "\":";
    for (const SponsorDeal& o : offers)
      body += "\n• " + o.brand + " (" + o.sector + "): " + str::money(o.perSeason, c.finances.currency) + " por temporada";
    body += "\n\nAs propostas valem até " + offers.front().offerExpires.br() + ". Responda na aba Escritório.";
    mail(c, "Departamento comercial", "board", "Propostas de patrocínio: " + std::string(sponsorSlotName(slot)), body);
  }
}

}  // namespace

const char* sponsorSlotName(const std::string& slot) {
  if (slot == "master") return "Patrocínio master (frente da camisa)";
  if (slot == "manga") return "Patrocínio da manga";
  if (slot == "treino") return "Uniforme de treino";
  return "Patrocínio";
}

std::string sponsorGoalText(const CareerSave& c, const SponsorDeal& d) {
  if (d.goalKind == "position")
    return d.goalValue <= 1 ? "Ser campeão da " + leagueName(c) : str::fmt("Terminar a %s entre os %d primeiros", leagueName(c).c_str(), d.goalValue);
  if (d.goalKind == "wins") return str::fmt("Vencer %d jogos da %s", d.goalValue, leagueName(c).c_str());
  if (d.goalKind == "goals") return str::fmt("Marcar %d gols na temporada (todas as competições)", d.goalValue);
  if (d.goalKind == "unbeaten") return str::fmt("Perder no máximo %d jogos da %s", d.goalValue, leagueName(c).c_str());
  if (d.goalKind == "stage") {
    const comp::Competition* k = c.competition(d.goalComp);
    if (!k || d.goalValue < 0 || d.goalValue >= static_cast<int>(k->stages.size())) return "Meta numa copa que não é disputada nesta temporada";
    return "Chegar " + toStage(k->stages[static_cast<size_t>(d.goalValue)].name) + " da " + k->name;
  }
  return "Sem meta";
}

GoalProgress sponsorProgress(const CareerSave& c, const SponsorDeal& d) {
  GoalProgress p;
  p.target = d.goalValue;
  const comp::Competition* lg = c.league();
  if (d.goalKind == "position") {
    p.now = c.clubPosition();
    const bool over = lg && lg->finished;
    p.met = over && p.now > 0 && p.now <= d.goalValue;
    p.failed = over && !p.met;
    p.text = p.now > 0 ? str::fmt("%dº lugar (meta: até o %dº)", p.now, d.goalValue) : str::fmt("meta: até o %dº lugar", d.goalValue);
  } else if (d.goalKind == "wins") {
    const LeagueStats s = leagueStats(c);
    p.now = s.won;
    p.met = s.won >= d.goalValue;
    p.failed = !p.met && s.won + s.left < d.goalValue;
    p.text = str::fmt("%d de %d vitórias", s.won, d.goalValue);
  } else if (d.goalKind == "goals") {
    p.now = seasonGoals(c);
    p.met = p.now >= d.goalValue;
    p.failed = !p.met && seasonOver(c);
    p.text = str::fmt("%d de %d gols", p.now, d.goalValue);
  } else if (d.goalKind == "unbeaten") {
    const LeagueStats s = leagueStats(c);
    p.now = s.lost;
    p.failed = s.lost > d.goalValue;
    p.met = !p.failed && lg && lg->finished;
    p.text = str::fmt("%d derrota(s) (máximo: %d)", s.lost, d.goalValue);
  } else if (d.goalKind == "stage") {
    const comp::Competition* k = c.competition(d.goalComp);
    if (!k || !comp::takesPart(*k, c.clubId) || d.goalValue >= static_cast<int>(k->stages.size())) {
      p.applies = false;
      p.text = "o clube não disputa a competição nesta temporada";
      return p;
    }
    p.met = reachedStage(*k, d.goalValue, c.clubId);
    p.failed = !p.met && (k->finished || !comp::alive(*k, c.clubId));
    p.text = p.met ? "fase alcançada" : p.failed ? "o clube foi eliminado antes" : "em disputa";
  } else {
    p.applies = false;
  }
  return p;
}

bool dealActive(const CareerSave& c, const SponsorDeal& d) {
  return d.signedDeal && d.fromSeason <= c.seasonNumber && c.seasonNumber < d.fromSeason + d.seasons;
}

int seasonsLeft(const CareerSave& c, const SponsorDeal& d) { return d.fromSeason + d.seasons - c.seasonNumber; }

const SponsorDeal* activeSponsor(const CareerSave& c, const std::string& slot) {
  for (const SponsorDeal& d : c.sponsors)
    if (d.slot == slot && dealActive(c, d)) return &d;
  return nullptr;
}

double sponsorIncomeSeason(const CareerSave& c) {
  double sum = 0;
  for (const SponsorDeal& d : c.sponsors)
    if (dealActive(c, d)) sum += d.dueThisSeason;
  return sum;
}

std::vector<SponsorDeal> sponsorOffers(const Database& db, const CareerSave& c, const std::string& slot, int count) {
  std::vector<SponsorDeal> out;
  Rng rng(hashString(c.id + "|patrocinio|" + slot + "|" + c.currentDate.iso() + "|" + std::to_string(c.sponsors.size())));
  const Outlook o = outlook(db, c);
  const double fans = 0.85 + 0.3 * std::clamp(c.press.fanSupport, 0, 100) / 100.0;
  const double base = std::max(1.0, c.finances.wageBudgetWeekly) * slotWeeks(slot) * fans;
  std::set<std::string> taken, sectorsTaken;
  for (const SponsorDeal& d : c.sponsors) {
    taken.insert(d.brand);
    if (dealActive(c, d)) sectorsTaken.insert(d.sector);
  }
  // the club's cups this season (for the targets in a cup)
  std::vector<const comp::Competition*> cups;
  for (const comp::Competition& k : c.competitions)
    if (k.kind != "league" && comp::takesPart(k, c.clubId) && !k.finished && comp::alive(k, c.clubId)) cups.push_back(&k);
  for (int i = 0; i < count; ++i) {
    const int profile = i % 3;  // 0 a larger fixed value, 1 balanced, 2 by performance
    SponsorDeal d;
    for (int guard = 0; guard < 30; ++guard) {
      const Sector& s = pick(kSectors, rng);
      if (sectorsTaken.count(s.name) && guard < 20) continue;
      d.brand = brandName(rng, s);
      d.sector = s.name;
      if (!taken.count(d.brand)) break;
    }
    taken.insert(d.brand);
    sectorsTaken.insert(d.sector);
    d.id = str::fmt("sp-%s-%s-%zu", slot.c_str(), c.currentDate.iso().c_str(), c.sponsors.size() + out.size() + 1);
    d.slot = slot;
    static const double kFixed[] = {1.1, 0.95, 0.75};
    static const double kBonus[] = {0.1, 0.3, 0.65};
    static const double kCut[] = {0.0, 0.1, 0.2};
    d.perSeason = roundMoney(base * kFixed[profile] * (0.92 + 0.16 * rng.uniform()));
    d.bonus = roundMoney(d.perSeason * kBonus[profile]);
    d.cutIfMissed = kCut[profile];
    d.seasons = slot == "master" ? rng.range(2, 3) : slot == "manga" ? rng.range(1, 3) : rng.range(1, 2);
    d.fromSeason = c.seasonNumber;
    d.offerExpires = c.currentDate.addDays(21);
    // the target
    static const double kEase[] = {0.85, 1.0, 1.12};
    std::vector<std::string> kinds;
    if (profile == 0) kinds = {"position", "goals", "wins"};
    else if (profile == 1) kinds = {"position", "wins", "goals", "unbeaten"};
    else kinds = {"position", "unbeaten", "wins"};
    if (profile >= 1 && !cups.empty()) kinds.push_back("stage");
    d.goalKind = kinds[static_cast<size_t>(rng.range(0, static_cast<int>(kinds.size()) - 1))];
    if (d.goalKind == "position") {
      static const int kShift[] = {2, 0, -2};
      d.goalValue = std::clamp(o.rank + kShift[profile], 1, std::max(1, o.clubs - 1));
    } else if (d.goalKind == "wins") {
      d.goalValue = std::max(3, static_cast<int>(std::lround(o.rounds * o.wr * kEase[profile])));
    } else if (d.goalKind == "goals") {
      d.goalValue = std::max(10, static_cast<int>(std::lround(o.matches * o.gpm * kEase[profile])));
    } else if (d.goalKind == "unbeaten") {
      d.goalValue = std::max(1, static_cast<int>(std::lround(o.rounds * o.lr / kEase[profile])));
    } else {
      const comp::Competition* k = cups[static_cast<size_t>(rng.range(0, static_cast<int>(cups.size()) - 1))];
      SquadCache sq(db, c);
      const int mine = sq.overall(c.clubId);
      int better = 0;
      for (const std::string& id : k->clubs)
        if (id != c.clubId && sq.overall(id) > mine) ++better;
      const double share = k->clubs.empty() ? 0.5 : static_cast<double>(better) / static_cast<double>(k->clubs.size());
      int clubsLeft = share < 0.12 ? 4 : share < 0.3 ? 8 : 16;
      if (profile == 2) clubsLeft = std::max(2, clubsLeft / 2);
      int stage = stageWithClubs(*k, clubsLeft);
      if (stage < 0) stage = stageWithClubs(*k, 8);
      if (stage < 0 || reachedStage(*k, stage, c.clubId)) {
        d.goalKind = "position";
        d.goalValue = std::clamp(o.rank + (profile == 2 ? -2 : 0), 1, std::max(1, o.clubs - 1));
      } else {
        d.goalComp = k->id;
        d.goalValue = stage;
        d.seasons = 1;  // a cup target is for this season only
      }
    }
    out.push_back(std::move(d));
  }
  return out;
}

void ensureSponsors(const Database& db, CareerSave& c) {
  if (!c.sponsors.empty()) return;
  // the shirt already has a sponsor when the career starts
  std::vector<SponsorDeal> master = sponsorOffers(db, c, "master", 2);
  if (!master.empty()) {
    SponsorDeal d = master[1 % master.size()];
    d.signedDeal = true;
    Rng rng(hashString(c.id + "|patrocinio-inicial"));
    d.seasons = rng.range(1, 2);
    d.dueThisSeason = d.perSeason * seasonShare(c);
    d.paidThisSeason = 0;
    c.sponsors.push_back(d);
  }
  addOffers(db, c, "manga", true);
  addOffers(db, c, "treino", true);
}

std::string signSponsor(const Database& db, CareerSave& c, const std::string& offerId) {
  auto it = std::find_if(c.sponsors.begin(), c.sponsors.end(), [&](const SponsorDeal& d) { return d.id == offerId; });
  if (it == c.sponsors.end() || it->signedDeal) return "A proposta não está mais disponível.";
  if (it->offerExpires < c.currentDate) return "A proposta expirou.";
  if (activeSponsor(c, it->slot)) return "Esse espaço já tem um patrocinador nesta temporada.";
  SponsorDeal& d = *it;
  d.signedDeal = true;
  d.fromSeason = c.seasonNumber;
  d.dueThisSeason = std::round(d.perSeason * seasonShare(c));
  d.paidThisSeason = 0;
  const std::string slot = d.slot;
  const SponsorDeal signedCopy = d;
  // the other offers of the slot are declined
  c.sponsors.erase(std::remove_if(c.sponsors.begin(), c.sponsors.end(),
                                  [&](const SponsorDeal& o) { return !o.signedDeal && o.slot == slot; }),
                   c.sponsors.end());
  const std::string club = clubLabel(db, c.clubId);
  const std::string body = club + " e " + signedCopy.brand + " (" + signedCopy.sector + ") assinaram um contrato de " +
                           str::fmt("%d temporada(s)", signedCopy.seasons) + " para o espaço \"" + sponsorSlotName(slot) + "\": " +
                           str::money(signedCopy.perSeason, c.finances.currency) + " por temporada. Meta: " +
                           sponsorGoalText(c, signedCopy) + " (bônus de " + str::money(signedCopy.bonus, c.finances.currency) + ").";
  addNews(c, "patrocinio", club + " anuncia novo patrocinador: " + signedCopy.brand, body, {c.clubId}, slot == "master" ? 2 : 1);
  mail(c, "Departamento comercial", "board", "Contrato assinado: " + signedCopy.brand, body);
  return "";
}

void declineSponsor(CareerSave& c, const std::string& offerId) {
  c.sponsors.erase(std::remove_if(c.sponsors.begin(), c.sponsors.end(),
                                  [&](const SponsorDeal& d) { return !d.signedDeal && d.id == offerId; }),
                   c.sponsors.end());
}

void sponsorDay(const Database& db, CareerSave& c) {
  const Date& today = c.currentDate;
  // the offers that expire
  c.sponsors.erase(std::remove_if(c.sponsors.begin(), c.sponsors.end(),
                                  [&](const SponsorDeal& d) { return !d.signedDeal && d.offerExpires < today; }),
                   c.sponsors.end());
  // the month's money, on its first day
  if (today.day == 1 && !(today < c.seasonStart) && !(c.seasonEnd < today)) {
    const int monthsLeft = (c.seasonEnd.year - today.year) * 12 + c.seasonEnd.month - today.month + 1;
    const int month = today.year * 100 + today.month;
    for (SponsorDeal& d : c.sponsors) {
      if (!dealActive(c, d) || d.lastPaidMonth == month) continue;
      const double pay = std::max(0.0, (d.dueThisSeason - d.paidThisSeason) / std::max(1, monthsLeft));
      d.paidThisSeason += pay;
      d.lastPaidMonth = month;
      c.finances.balance += pay;
    }
  }
  // the targets
  const std::string club = clubLabel(db, c.clubId);
  for (SponsorDeal& d : c.sponsors) {
    if (!dealActive(c, d) || d.metSeason == c.seasonNumber || d.missedSeason == c.seasonNumber) continue;
    const GoalProgress p = sponsorProgress(c, d);
    if (!p.applies) continue;
    if (p.met) {
      d.metSeason = c.seasonNumber;
      c.finances.balance += d.bonus;
      c.finances.transferBudget += d.bonus * 0.5;
      const std::string body = "Meta cumprida: " + sponsorGoalText(c, d) + ". A " + d.brand + " paga o bônus de " +
                               str::money(d.bonus, c.finances.currency) + ". A diretoria libera metade do valor para contratações.";
      mail(c, "Departamento comercial", "board", "Bônus de patrocínio: " + d.brand, body);
      addNews(c, "patrocinio", club + " garante bônus da " + d.brand, body, {c.clubId}, 1);
    } else if (p.failed) {
      d.missedSeason = c.seasonNumber;
      std::string body = "A meta do contrato com a " + d.brand + " não foi cumprida: " + sponsorGoalText(c, d) + " (" + p.text + ").";
      if (d.cutIfMissed > 0 && seasonsLeft(c, d) > 1)
        body += str::fmt(" O contrato prevê um corte de %d%% no valor da próxima temporada.", static_cast<int>(std::lround(d.cutIfMissed * 100)));
      else
        body += " O bônus não será pago.";
      mail(c, "Departamento comercial", "board", "Meta de patrocínio não cumprida: " + d.brand, body);
    }
  }
  // the empty slots: new offers now and then (on Mondays)
  if (today.weekday() == 0)
    for (const char* slot : kSponsorSlots) {
      if (activeSponsor(c, slot) || hasOffers(c, slot)) continue;
      Rng rng(hashString(c.id + "|novas-ofertas|" + slot + "|" + today.iso()));
      if (rng.uniform() < 0.35) addOffers(db, c, slot, true);
    }
}

std::vector<std::string> sponsorSeasonEnd(const Database& db, CareerSave& c) {
  (void)db;
  std::vector<std::string> lines;
  double paid = 0, bonus = 0;
  for (SponsorDeal& d : c.sponsors) {
    if (!dealActive(c, d)) continue;
    const double rest = std::max(0.0, d.dueThisSeason - d.paidThisSeason);
    d.paidThisSeason += rest;
    c.finances.balance += rest;
    paid += d.paidThisSeason;
    if (d.metSeason == c.seasonNumber) bonus += d.bonus;
    else if (d.missedSeason != c.seasonNumber) {
      const GoalProgress p = sponsorProgress(c, d);
      if (p.applies) d.missedSeason = c.seasonNumber;
    }
    if (seasonsLeft(c, d) <= 1) lines.push_back("O contrato com a " + d.brand + " (" + sponsorSlotName(d.slot) + ") terminou.");
  }
  if (paid > 0 || bonus > 0)
    lines.insert(lines.begin(), "Patrocínios na temporada: " + str::money(paid, c.finances.currency) +
                                    (bonus > 0 ? " e " + str::money(bonus, c.finances.currency) + " em bônus." : "."));
  // the deals that end and the offers left are gone
  c.sponsors.erase(std::remove_if(c.sponsors.begin(), c.sponsors.end(),
                                  [&](const SponsorDeal& d) { return !d.signedDeal || seasonsLeft(c, d) <= 1; }),
                   c.sponsors.end());
  return lines;
}

void sponsorSeasonStart(const Database& db, CareerSave& c) {
  for (SponsorDeal& d : c.sponsors) {
    if (!dealActive(c, d)) continue;
    const bool cut = d.missedSeason == c.seasonNumber - 1 && d.cutIfMissed > 0;
    d.dueThisSeason = std::round(d.perSeason * (cut ? 1.0 - d.cutIfMissed : 1.0));
    d.paidThisSeason = 0;
  }
  for (const char* slot : kSponsorSlots)
    if (!activeSponsor(c, slot) && !hasOffers(c, slot)) addOffers(db, c, slot, true);
}

}  // namespace rsf::career
