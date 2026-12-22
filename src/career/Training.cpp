#include "career/Training.hpp"

#include <algorithm>
#include <cmath>

#include "career/News.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "players/RatingModel.hpp"

namespace rsf::career {

namespace {

int ageOf(const Player& p, const Date& on) { return p.age(on).value_or(26); }

// the group of attributes that counts most for a position
int positionGroup(const Player& p) {
  switch (p.mainPos()) {
    case Pos::GK: return 5;
    case Pos::ST:
    case Pos::LW:
    case Pos::RW:
    case Pos::CAM: return 1;
    case Pos::CM:
    case Pos::LM:
    case Pos::RM: return 2;
    default: return 3;
  }
}

int groupOfPlan(const std::string& key) {
  if (key == "fisico") return 0;
  if (key == "finalizacao") return 1;
  if (key == "tecnica") return 2;
  if (key == "defesa") return 3;
  if (key == "mental") return 4;
  if (key == "goleiro") return 5;
  return -1;
}

double loadMult(TrainingLoad l) { return l == TrainingLoad::Light ? 0.6 : l == TrainingLoad::Intense ? 1.35 : 1.0; }

bool playedOn(const CareerSave& c, const Date& d) {
  for (const comp::Competition& k : c.competitions)
    for (const comp::Fixture& f : k.fixtures)
      if (f.played && f.date == d && f.involves(c.clubId)) return true;
  return false;
}

int clubMatchesPlayed(const CareerSave& c) {
  int n = 0;
  for (const comp::Competition& k : c.competitions)
    for (const comp::Fixture& f : k.fixtures)
      if (f.played && f.involves(c.clubId)) ++n;
  return n;
}

// +1 to an attribute of the group: the ones that count for his position first
bool improve(Player& p, int group, Rng& rng) {
  const PositionDef& pos = ratingModel().position(p.mainPos());
  const int ovr = p.overall();
  const int ceiling = std::max(p.potential, ovr) + 12;
  std::vector<std::pair<Attr, int>> options;
  int total = 0;
  for (Attr a : groupAttributes(group)) {
    const int v = p.attributes.get(a);
    if (v >= 99 || v >= ceiling) continue;
    int w = 8;
    for (const WeightedAttr& wa : pos.weights)
      if (wa.attr == a) w += wa.w100;
    options.push_back({a, w});
    total += w;
  }
  if (options.empty() || total <= 0) return false;
  int x = rng.range(1, total);
  for (const auto& [a, w] : options) {
    x -= w;
    if (x <= 0) {
      p.attributes.set(a, p.attributes.get(a) + 1);
      return true;
    }
  }
  return false;
}

void grow(Player& p, SquadStatus& s, TrainingFocus focus, TrainingLoad load, int clubPlayed, const Date& today, Rng& rng) {
  const int ovr = p.overall();
  const int pot = std::max(p.potential, ovr);
  if (ovr >= pot) return;  // at his ceiling
  const int age = ageOf(p, today);
  double ageRate = 0.05;
  if (age <= 18) ageRate = 1.0;
  else if (age <= 20) ageRate = 0.9;
  else if (age <= 22) ageRate = 0.75;
  else if (age <= 24) ageRate = 0.55;
  else if (age <= 27) ageRate = 0.3;
  else if (age <= 29) ageRate = 0.15;
  const double potF = std::min(1.5, 0.3 + (pot - ovr) / 8.0);
  const double moraleF = 0.8 + s.morale / 250.0;
  const double minutesF = 0.85 + 0.3 * std::min(1.0, s.apps / std::max(1.0, clubPlayed * 0.6));
  double focusMult = 1.0;
  if (focus == TrainingFocus::Recovery) focusMult = 0.25;
  else if (focus == TrainingFocus::MatchPrep) focusMult = 0.4;
  else if (focus == TrainingFocus::Tactical) focusMult = 0.8;
  const double xp = ageRate * potF * loadMult(load) * moraleF * minutesF * focusMult * 6.0;
  if (xp <= 0) return;
  // where the work goes
  const int posG = positionGroup(p);
  std::vector<std::pair<int, double>> share;
  const int indiv = groupOfPlan(s.training.focus);
  if (indiv >= 0 && !(indiv == 5 && !p.isGoalkeeper())) share.push_back({indiv, 1.0});
  else if (p.isGoalkeeper()) share.push_back({focus == TrainingFocus::Physical ? 0 : 5, 1.0});
  else {
    int g = -1;
    switch (focus) {
      case TrainingFocus::Physical: g = 0; break;
      case TrainingFocus::Attacking: g = 1; break;
      case TrainingFocus::Technical: g = 2; break;
      case TrainingFocus::Defending: g = 3; break;
      case TrainingFocus::Tactical: g = 4; break;
      default: break;
    }
    if (g < 0 || g == posG) share.push_back({posG, 1.0});
    else {
      share.push_back({g, 0.7});
      share.push_back({posG, 0.3});
    }
  }
  for (const auto& [g, part] : share) {
    float& acc = s.training.xp[static_cast<size_t>(g)];
    acc += static_cast<float>(xp * part);
    while (acc >= 100.0f) {
      acc -= 100.0f;
      if (!improve(p, g, rng)) break;
      ++s.training.growth;
      if (p.overall() >= pot) return;
    }
  }
}

std::string trainingInjury(Rng& rng, int days) {
  static const char* kShort[] = {"um desconforto muscular", "uma pancada no tornozelo", "uma contratura na coxa",
                                 "dores na panturrilha"};
  static const char* kMid[] = {"um estiramento na coxa", "uma lesão muscular na panturrilha", "uma entorse no tornozelo"};
  if (days <= 8) return kShort[rng.range(0, 3)];
  return kMid[rng.range(0, 2)];
}

}  // namespace

// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------
const char* trainingFocusName(TrainingFocus f) {
  switch (f) {
    case TrainingFocus::Physical: return "Físico";
    case TrainingFocus::Attacking: return "Ofensivo";
    case TrainingFocus::Defending: return "Defensivo";
    case TrainingFocus::Technical: return "Técnico";
    case TrainingFocus::Tactical: return "Tático";
    case TrainingFocus::Recovery: return "Recuperação";
    case TrainingFocus::MatchPrep: return "Preparação para a partida";
  }
  return "";
}

const char* trainingFocusDescription(TrainingFocus f) {
  switch (f) {
    case TrainingFocus::Physical:
      return "Força, velocidade e resistência. Desgasta mais e aumenta um pouco o risco de lesão; reduz o declínio físico dos "
             "veteranos.";
    case TrainingFocus::Attacking: return "Finalização, posicionamento e chutes. Evolui os atacantes e a criação de jogadas.";
    case TrainingFocus::Defending: return "Marcação, desarmes, interceptações e jogo aéreo. Evolui os defensores.";
    case TrainingFocus::Technical: return "Domínio, drible e passe. Evolui os meio-campistas e a técnica de todo o elenco.";
    case TrainingFocus::Tactical:
      return "O sistema de jogo: aumenta o entrosamento da equipe (vantagem nas partidas) e a leitura de jogo.";
    case TrainingFocus::Recovery: return "Atividades leves e fisioterapia: a condição física volta mais rápido, sem evolução.";
    case TrainingFocus::MatchPrep:
      return "Estudo do próximo adversário e bolas paradas: até três dias de preparação dão vantagem na partida seguinte.";
  }
  return "";
}

const char* trainingLoadName(TrainingLoad l) {
  switch (l) {
    case TrainingLoad::Light: return "Leve";
    case TrainingLoad::Normal: return "Normal";
    case TrainingLoad::Intense: return "Intenso";
  }
  return "";
}

const std::vector<IndividualPlan>& individualPlans() {
  static const std::vector<IndividualPlan> kPlans = {{"", "Plano da equipe"},   {"fisico", "Físico"},     {"finalizacao", "Finalização"},
                                                     {"tecnica", "Técnica"},    {"defesa", "Defesa"},     {"mental", "Leitura de jogo"},
                                                     {"goleiro", "Goleiro"}};
  return kPlans;
}

const char* individualPlanName(const std::string& key) {
  for (const IndividualPlan& p : individualPlans())
    if (key == p.key) return p.name;
  return "Plano da equipe";
}

const char* attributeGroupName(int g) {
  static const char* kNames[] = {"Físico", "Finalização", "Técnica", "Defesa", "Leitura de jogo", "Goleiro"};
  return g >= 0 && g < 6 ? kNames[g] : "";
}

std::vector<Attr> groupAttributes(int g) {
  switch (g) {
    case 0: return {Attr::Acceleration, Attr::SprintSpeed, Attr::Stamina, Attr::Strength, Attr::Agility, Attr::Jumping};
    case 1: return {Attr::Finishing, Attr::Positioning, Attr::ShotPower, Attr::LongShots, Attr::Heading};
    case 2: return {Attr::BallControl, Attr::Dribbling, Attr::ShortPassing, Attr::LongPassing, Attr::Crossing, Attr::Vision};
    case 3: return {Attr::Marking, Attr::Tackling, Attr::Interceptions, Attr::Heading, Attr::Aggression};
    case 4: return {Attr::Reactions, Attr::Composure, Attr::Positioning, Attr::Vision, Attr::Interceptions};
    case 5: return {Attr::GkDiving, Attr::GkHandling, Attr::GkKicking, Attr::GkReflexes, Attr::GkPositioning};
    default: return {};
  }
}

// ---------------------------------------------------------------------------
// The day
// ---------------------------------------------------------------------------
TrainingFocus focusToday(const CareerSave& c) {
  if (matchToday(c)) return TrainingFocus::MatchPrep;  // the morning activation
  if (c.training.autoAdjust) {
    if (playedOn(c, c.currentDate.addDays(-1))) return TrainingFocus::Recovery;
    if (auto next = nextMatch(c))
      if (const comp::Fixture* f = fixtureOf(c, *next))
        if (f->date == c.currentDate.addDays(1)) return TrainingFocus::MatchPrep;
  }
  return c.training.focus;
}

TrainingLoad loadToday(const CareerSave& c) {
  const TrainingFocus f = focusToday(c);
  if (f == TrainingFocus::Recovery || matchToday(c)) return TrainingLoad::Light;
  if (f == TrainingFocus::MatchPrep && c.training.autoAdjust && f != c.training.focus) return TrainingLoad::Light;
  return c.training.load;
}

std::string matchKey(const CareerSave& c, const MatchRef& m) {
  const comp::Competition* k = competitionOf(c, m);
  return k ? k->id + ":" + std::to_string(m.fixture) : std::string();
}

void trainingDay(const Database& db, CareerSave& c) {
  const TrainingFocus focus = focusToday(c);
  const TrainingLoad load = loadToday(c);
  const bool matchDay = matchToday(c).has_value();
  Rng rng(hashString(c.id + "|treino|" + c.currentDate.iso()));
  const int clubPlayed = clubMatchesPlayed(c);
  int loadMod = load == TrainingLoad::Light ? 2 : load == TrainingLoad::Intense ? -3 : 0;
  int focusMod = 0;
  if (focus == TrainingFocus::Recovery) focusMod = 4;
  else if (focus == TrainingFocus::Physical) focusMod = -2;
  else if (focus == TrainingFocus::MatchPrep) focusMod = 1;
  const int cap = load == TrainingLoad::Intense ? (focus == TrainingFocus::Physical ? 92 : 95) : 100;
  for (Player& p : c.squad) {
    SquadStatus& s = statusOf(c, p.id);
    const int stamina = p.attributes.get(Attr::Stamina);
    if (s.injuryDays > 0) {
      s.fitness = std::min(100, s.fitness + 4);  // rest and physiotherapy
      continue;
    }
    const int rec = 6 + stamina / 25 + loadMod + focusMod;
    s.fitness = std::clamp(std::min(s.fitness + rec, cap), 0, 100);
    if (matchDay) continue;
    // the risk of an injury in the session
    if (focus != TrainingFocus::Recovery) {
      double risk = load == TrainingLoad::Light ? 0.0004 : load == TrainingLoad::Intense ? 0.0025 : 0.0009;
      if (s.fitness < 60) risk *= 2.5;
      else if (s.fitness < 75) risk *= 1.6;
      if (focus == TrainingFocus::Physical) risk *= 1.3;
      if (ageOf(p, c.currentDate) >= 32) risk *= 1.3;
      if (rng.uniform() < risk) {
        s.injuryDays = rng.range(3, 14);
        s.injury = trainingInjury(rng, s.injuryDays);
        mail(c, "Departamento médico", "staff", "Lesão no treino: " + p.name,
             p.name + " sentiu " + s.injury + " no treino (" + trainingFocusName(focus) + ", carga " + trainingLoadName(load) +
                 "). Previsão de retorno: " + c.currentDate.addDays(s.injuryDays).br() + ".");
        newsOfInjury(db, c, p.id, s.injury + " no treino", s.injuryDays);
        continue;
      }
    }
    grow(p, s, focus, load, clubPlayed, c.currentDate, rng);
  }
  // the team's understanding of its system
  double coh = 0;
  switch (focus) {
    case TrainingFocus::Tactical: coh = 1.0; break;
    case TrainingFocus::MatchPrep: coh = 0.4; break;
    case TrainingFocus::Physical: coh = 0.15; break;
    case TrainingFocus::Recovery: coh = 0.0; break;
    default: coh = 0.25; break;
  }
  if (!matchDay) {
    coh *= loadMult(load);
    const int whole = static_cast<int>(coh);
    c.training.cohesion = std::clamp(c.training.cohesion + whole + (rng.uniform() < coh - whole ? 1 : 0), 0, 100);
  }
  // the preparation of the next match
  if (focus == TrainingFocus::MatchPrep && !matchDay)
    if (auto next = nextMatch(c))
      if (const comp::Fixture* f = fixtureOf(c, *next))
        if (f->date.toDays() - c.currentDate.toDays() <= 2) {
          const std::string key = matchKey(c, *next);
          if (c.training.preparedFor != key) {
            c.training.preparedFor = key;
            c.training.prepared = 0;
          }
          c.training.prepared = std::min(3, c.training.prepared + 1);
        }
  c.training.lastDays.push_back(static_cast<int>(focus));
  while (c.training.lastDays.size() > 7) c.training.lastDays.erase(c.training.lastDays.begin());
}

int trainingEdge(const CareerSave& c, const std::vector<std::string>& xiIds, const std::string& key) {
  double morale = 0;
  int n = 0;
  for (const std::string& id : xiIds)
    if (const SquadStatus* s = findStatus(c, id)) {
      morale += s->morale;
      ++n;
    }
  const double avg = n ? morale / n : 70.0;
  double e = (avg - 65.0) / 12.0 + (c.training.cohesion - 55) / 15.0;
  if (!key.empty() && c.training.preparedFor == key) e += c.training.prepared * 0.6;
  return std::clamp(static_cast<int>(std::lround(e)), -4, 4);
}

void moraleAfterMatch(CareerSave& c, const std::vector<std::string>& played, bool won, bool drawn) {
  // the 14th best of the squad: better players left out want to play
  std::vector<int> ovrs;
  for (const Player& p : c.squad) ovrs.push_back(p.overall());
  std::sort(ovrs.rbegin(), ovrs.rend());
  const int regular = ovrs.size() >= 14 ? ovrs[13] : (ovrs.empty() ? 0 : ovrs.back());
  for (const Player& p : c.squad) {
    SquadStatus& s = statusOf(c, p.id);
    const bool in = std::find(played.begin(), played.end(), p.id) != played.end();
    int d = 0;
    if (in) d = won ? 4 : drawn ? 1 : -4;
    else {
      d = won ? 1 : drawn ? 0 : -1;
      if (s.injuryDays == 0 && p.overall() >= regular) d -= 1;
    }
    s.morale = std::clamp(s.morale + d, 10, 100);
  }
}

void trainingSeasonEnd(CareerSave& c) {
  for (Player& p : c.squad) {
    SquadStatus& s = statusOf(c, p.id);
    const int age = p.age(c.seasonEnd).value_or(26);
    Rng rng(hashString(p.id + "|declinio|" + std::to_string(c.seasonNumber)));
    int delta = 0;
    if (age >= 34) delta = rng.range(-4, -2);
    else if (age >= 32) delta = rng.range(-2, -1);
    else if (age >= 30) delta = rng.range(-1, 0);
    // physical work slows the decline of the body
    const bool physical = s.training.focus == "fisico";
    if (delta < 0) {
      const std::vector<Attr> body = groupAttributes(0);
      for (int a = 0; a < kAttrCount; ++a) {
        const Attr at = attrAt(a);
        const bool isBody = std::find(body.begin(), body.end(), at) != body.end();
        int d = isBody ? delta + (physical ? 1 : 0) : (delta - 1) / 2;  // the mind lasts longer
        d = std::min(0, d);
        if (d) p.attributes.set(at, std::max(1, p.attributes.get(at) + d));
      }
    }
    if (p.potential < p.overall()) p.potential = p.overall();
    s.training.growth = 0;
    s.training.ovrAtSeasonStart = p.overall();
  }
}

}  // namespace rsf::career
