#include "career/News.hpp"

#include <algorithm>
#include <map>

#include "career/World.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"

namespace rsf::career {

namespace {

constexpr size_t kMaxNews = 500;

std::string name(const Database& db, const std::string& clubId) { return clubLabel(db, clubId); }

std::string playerName(const Database& db, const CareerSave& c, const std::string& id) {
  const Player* p = findPlayer(db, c, id);
  if (!p) return "";
  return p->name;
}

Rng rngFor(const CareerSave& c, const std::string& salt) {
  return Rng(hashString(c.id + "|" + c.currentDate.iso() + "|" + salt));
}

const std::string& pick(Rng& rng, const std::vector<std::string>& v) { return v[static_cast<size_t>(rng.range(0, static_cast<int>(v.size()) - 1))]; }

// "{a}" placeholders
std::string fill(std::string t, const std::map<std::string, std::string>& vars) {
  for (const auto& [k, v] : vars) {
    const std::string key = "{" + k + "}";
    for (size_t at = t.find(key); at != std::string::npos; at = t.find(key, at + v.size())) t.replace(at, key.size(), v);
  }
  return t;
}

bool decidedBy(const comp::Fixture& f, const std::string& club, bool& won, bool& drawn) {
  if (!f.played) return false;
  const bool home = f.home == club;
  const int mine = home ? f.hg : f.ag, theirs = home ? f.ag : f.hg;
  won = mine > theirs;
  drawn = mine == theirs;
  if (drawn && f.penalties) {
    won = home ? f.hp > f.ap : f.ap > f.hp;
    drawn = false;
  }
  return true;
}

std::string scoreLine(const Database& db, const comp::Fixture& f) {
  std::string s = name(db, f.home) + " " + std::to_string(f.hg) + " x " + std::to_string(f.ag) + " " + name(db, f.away);
  if (f.penalties) s += str::fmt(" (pênaltis: %d x %d)", f.hp, f.ap);
  else if (f.extraTime) s += " (após a prorrogação)";
  return s;
}

// a streak of the same letter at the start of a form string
int streak(const std::string& form, char what) {
  int n = 0;
  for (char ch : form) {
    if (ch != what) break;
    ++n;
  }
  return n;
}

int unbeaten(const std::string& form) {
  int n = 0;
  for (char ch : form) {
    if (ch == 'L') break;
    ++n;
  }
  return n;
}

bool recentlyPosted(const CareerSave& c, const std::string& category, const std::string& prefix, int days) {
  for (auto it = c.news.rbegin(); it != c.news.rend(); ++it) {
    if (it->date.toDays() < c.currentDate.toDays() - days) break;
    if (it->category == category && it->headline.rfind(prefix, 0) == 0) return true;
  }
  return false;
}

std::string timeOut(int days) { return days < 14 ? str::fmt("%d dias", days) : str::fmt("cerca de %d semanas", (days + 3) / 7); }

}  // namespace

// ---------------------------------------------------------------------------
// The inbox and the feed
// ---------------------------------------------------------------------------
void mail(CareerSave& c, const std::string& from, const std::string& category, const std::string& subject,
          const std::string& body) {
  InboxMessage m;
  m.id = str::fmt("msg-%s-%zu", c.currentDate.iso().c_str(), c.inbox.size());
  m.date = c.currentDate;
  m.from = from;
  m.category = category;
  m.subject = subject;
  m.body = body;
  c.inbox.push_back(std::move(m));
  // the oldest messages already read go first when the box is full
  constexpr size_t kMax = 400;
  for (size_t i = 0; c.inbox.size() > kMax && i < c.inbox.size();)
    if (c.inbox[i].read) c.inbox.erase(c.inbox.begin() + static_cast<std::ptrdiff_t>(i));
    else ++i;
}

NewsItem& addNews(CareerSave& c, const std::string& category, const std::string& headline, const std::string& body,
                  std::vector<std::string> clubs, int importance, const std::string& playerId) {
  int sameDay = 0;
  for (auto it = c.news.rbegin(); it != c.news.rend() && it->date == c.currentDate; ++it) ++sameDay;
  NewsItem n;
  n.id = str::fmt("news-%s-%d", c.currentDate.iso().c_str(), sameDay + 1);
  n.date = c.currentDate;
  n.category = category;
  n.headline = headline;
  n.body = body;
  n.aboutClub = std::find(clubs.begin(), clubs.end(), c.clubId) != clubs.end();
  n.clubs = std::move(clubs);
  n.importance = std::clamp(importance, 1, 3);
  n.playerId = playerId;
  c.news.push_back(std::move(n));
  // the oldest read ones first, then the oldest
  for (size_t i = 0; c.news.size() > kMaxNews && i < c.news.size();)
    if (c.news[i].read) c.news.erase(c.news.begin() + static_cast<std::ptrdiff_t>(i));
    else ++i;
  while (c.news.size() > kMaxNews) c.news.erase(c.news.begin());
  return c.news.back();
}

int unreadNews(const CareerSave& c) {
  return static_cast<int>(std::count_if(c.news.begin(), c.news.end(), [](const NewsItem& n) { return !n.read; }));
}

const char* newsCategoryLabel(const std::string& k) {
  if (k == "resultado") return "Resultado";
  if (k == "destaque") return "Destaque";
  if (k == "lesao") return "Lesão";
  if (k == "mercado") return "Mercado";
  if (k == "rumor") return "Rumor";
  if (k == "competicao") return "Competição";
  if (k == "tabela") return "Tabela";
  if (k == "titulo") return "Título";
  if (k == "crise") return "Crise";
  if (k == "desempenho") return "Desempenho";
  if (k == "coletiva") return "Coletiva";
  if (k == "patrocinio") return "Patrocínio";
  if (k == "treino") return "Treino";
  return "Notícia";
}

bool newsMatchesFilter(const NewsItem& n, int filter) {
  switch (filter) {
    case 1: return n.aboutClub;
    case 2: return n.category == "resultado" || n.category == "destaque" || n.category == "desempenho" || n.category == "lesao";
    case 3: return n.category == "mercado" || n.category == "rumor";
    case 4: return n.category == "competicao" || n.category == "tabela" || n.category == "titulo" || n.category == "crise";
    default: return true;
  }
}

TableWatch tableWatch(const CareerSave& c) {
  TableWatch w;
  if (const comp::Competition* lg = c.league()) {
    const auto t = comp::standings(*lg, 0, 0);
    if (!t.empty() && t.front().played > 0) w.leader = t.front().club;
  }
  w.position = c.clubPosition();
  return w;
}

std::string recentForm(const CareerSave& c, const std::string& clubId, size_t count, bool leagueOnly) {
  std::vector<const comp::Fixture*> fx;
  for (const comp::Competition& k : c.competitions) {
    if (leagueOnly && k.kind != "league") continue;
    for (const comp::Fixture& f : k.fixtures)
      if (f.played && f.involves(clubId)) fx.push_back(&f);
  }
  std::stable_sort(fx.begin(), fx.end(), [](const comp::Fixture* a, const comp::Fixture* b) { return a->date > b->date; });
  std::string out;
  for (const comp::Fixture* f : fx) {
    if (out.size() >= count) break;
    bool won = false, drawn = false;
    decidedBy(*f, clubId, won, drawn);
    out += won ? 'W' : drawn ? 'D' : 'L';
  }
  return out;
}

// ---------------------------------------------------------------------------
// The club's match
// ---------------------------------------------------------------------------
void newsOfMyMatch(const Database& db, CareerSave& c, const MatchReport& rep) {
  const comp::Competition* k = competitionOf(c, rep.ref);
  const comp::Fixture* f = fixtureOf(c, rep.ref);
  if (!k || !f || !f->played) return;
  const bool home = f->home == c.clubId;
  const std::string opp = home ? f->away : f->home;
  const int mine = home ? f->hg : f->ag, theirs = home ? f->ag : f->hg;
  bool won = false, drawn = false;
  decidedBy(*f, c.clubId, won, drawn);
  Rng rng = rngFor(c, "match|" + std::to_string(f->id) + k->id);
  // the goals, in order: who scored first, the winner's minute
  std::vector<comp::GoalRecord> goals = f->goals;
  std::stable_sort(goals.begin(), goals.end(), [](const comp::GoalRecord& a, const comp::GoalRecord& b) { return a.minute < b.minute; });
  const bool weScoredFirst = !goals.empty() && goals.front().home == home;
  int lastMinute = goals.empty() ? 0 : goals.back().minute;
  const bool lateWinner = won && !f->penalties && mine - theirs == 1 && !goals.empty() && goals.back().home == home && lastMinute >= 85;
  const bool comeback = won && !goals.empty() && !weScoredFirst && !f->penalties;
  const std::map<std::string, std::string> v = {{"club", name(db, c.clubId)},
                                                {"opp", name(db, opp)},
                                                {"score", str::fmt("%d x %d", mine, theirs)},
                                                {"comp", k->name}};
  std::string headline;
  if (f->penalties)
    headline = fill(won ? pick(rng, {"{club} vence o {opp} nos pênaltis", "Nos pênaltis, {club} supera o {opp}",
                                     "{club} leva a melhor sobre o {opp} na disputa de pênaltis"})
                        : pick(rng, {"{club} perde para o {opp} nos pênaltis", "Nos pênaltis, {opp} elimina o {club}"}),
                    v);
  else if (won && mine - theirs >= 3)
    headline = fill(pick(rng, {"{club} goleia o {opp} por {score}", "{club} atropela o {opp}: {score}",
                               "Noite de gala: {club} faz {score} no {opp}"}),
                    v);
  else if (lateWinner)
    headline = fill(pick(rng, {"No fim, {club} vence o {opp} por {score}", "Gol nos acréscimos dá a vitória ao {club} sobre o {opp}",
                               "{club} vence o {opp} no apagar das luzes"}),
                    v);
  else if (comeback)
    headline = fill(pick(rng, {"Virada! {club} vence o {opp} por {score}", "{club} busca a virada e vence o {opp}",
                               "De virada, {club} bate o {opp}"}),
                    v);
  else if (won)
    headline = fill(pick(rng, {"{club} vence o {opp} por {score}", "{club} supera o {opp} ({score})", "Vitória do {club} sobre o {opp}"}), v);
  else if (drawn)
    headline = fill(mine == 0 ? pick(rng, {"{club} e {opp} ficam no 0 x 0", "Sem gols entre {club} e {opp}"})
                              : pick(rng, {"{club} e {opp} empatam por {score}", "Empate entre {club} e {opp}: {score}"}),
                    v);
  else if (theirs - mine >= 3)
    headline = fill(pick(rng, {"{club} é goleado pelo {opp}: {score}", "Noite para esquecer: {opp} goleia o {club}",
                               "{opp} atropela o {club} ({score})"}),
                    v);
  else
    headline = fill(pick(rng, {"{club} perde para o {opp} ({score})", "{opp} vence o {club} por {score}", "Derrota do {club} para o {opp}"}), v);

  // the body: the match, the scorers, the table, what comes next
  std::string body = k->name + " — " + matchLabel(*k, *f) + ".\n" + scoreLine(db, *f) + ".";
  std::map<std::string, std::vector<int>> ours;
  std::vector<std::string> order;
  for (const comp::GoalRecord& g : goals)
    if (g.home == home && !g.ownGoal && !g.player.empty()) {
      if (!ours.count(g.player)) order.push_back(g.player);
      ours[g.player].push_back(g.minute);
    }
  if (!order.empty()) {
    body += "\nGols do " + name(db, c.clubId) + ": ";
    for (size_t i = 0; i < order.size(); ++i) {
      if (i) body += ", ";
      body += playerName(db, c, order[i]) + " (";
      for (size_t m = 0; m < ours[order[i]].size(); ++m) body += (m ? ", " : "") + std::to_string(ours[order[i]][m]) + "'";
      body += ")";
    }
    body += ".";
  }
  for (const std::string& n : rep.notes) body += "\n" + n;
  if (k->kind == "league") {
    const int pos = c.clubPosition();
    if (pos > 0) body += str::fmt("\nCom o resultado, o %s está em %dº lugar na %s.", name(db, c.clubId).c_str(), pos, k->name.c_str());
  }
  if (auto next = nextMatch(c)) {
    const comp::Fixture* nf = fixtureOf(c, *next);
    const comp::Competition* nk = competitionOf(c, *next);
    if (nf && nk)
      body += "\nPróximo jogo: " + name(db, nf->home == c.clubId ? nf->away : nf->home) + " (" + nk->shortName + "), " +
              nf->date.longPt() + ".";
  }
  addNews(c, "resultado", headline, body, {c.clubId, opp}, 3);

  // the highlights: two goals or more; the season's milestones
  for (const std::string& id : order) {
    const int n = static_cast<int>(ours[id].size());
    const std::string who = playerName(db, c, id);
    if (n >= 2) {
      const std::map<std::string, std::string> pv = {{"player", who}, {"club", name(db, c.clubId)}, {"opp", name(db, opp)}};
      const std::string h = n >= 3 ? fill(pick(rng, {"Hat-trick de {player} contra o {opp}", "{player} marca três vezes e brilha contra o {opp}"}), pv)
                                   : fill(pick(rng, {"{player} marca duas vezes contra o {opp}", "Dois gols de {player} diante do {opp}"}), pv);
      addNews(c, "destaque", h,
              who + str::fmt(" marcou %d gols na partida (", n) + k->name + ") e é o destaque do " + name(db, c.clubId) + ".",
              {c.clubId}, 2, id);
    }
    if (const SquadStatus* st = findStatus(c, id)) {
      for (int milestone : {10, 20, 30, 40, 50})
        if (st->goals >= milestone && st->goals - n < milestone) {
          addNews(c, "destaque", str::fmt("%s chega a %d gols na temporada", who.c_str(), milestone),
                  who + str::fmt(" soma %d gols pelo ", st->goals) + name(db, c.clubId) + " na temporada " + c.season +
                      ", em todas as competições.",
                  {c.clubId}, 2, id);
          break;
        }
    }
  }

  // the form: streaks of the club
  const std::string form = recentForm(c, c.clubId, 25);
  const int losses = streak(form, 'L'), wins = streak(form, 'W'), unb = unbeaten(form);
  if (losses == 3 || losses == 5)
    addNews(c, "crise", str::fmt("Pressão no %s: %s derrota seguida", name(db, c.clubId).c_str(), losses == 3 ? "terceira" : "quinta"),
            "A sequência negativa aumenta a cobrança da torcida e da diretoria sobre " + c.managerName + ".", {c.clubId}, 2);
  if (wins == 5 || wins == 8 || wins == 12)
    addNews(c, "desempenho", str::fmt("%s vence a %dª partida seguida", name(db, c.clubId).c_str(), wins),
            str::fmt("O time de %s vive grande fase: %d vitórias consecutivas em todas as competições.", c.managerName.c_str(), wins),
            {c.clubId}, 2);
  else if (unb == 10 || unb == 15 || unb == 20 || unb == 30)
    addNews(c, "desempenho", str::fmt("%s chega a %d jogos sem perder", name(db, c.clubId).c_str(), unb),
            "A invencibilidade do time de " + c.managerName + str::fmt(" já dura %d partidas.", unb), {c.clubId}, 2);
  if (c.boardConfidence < 30 && !recentlyPosted(c, "crise", "Cargo de", 21))
    addNews(c, "crise", "Cargo de " + c.managerName + " em risco",
            "Nos bastidores do " + name(db, c.clubId) + ", a diretoria já discute o futuro do técnico após os maus resultados.",
            {c.clubId}, 3);
}

// ---------------------------------------------------------------------------
// The day
// ---------------------------------------------------------------------------
void newsOfDay(const Database& db, CareerSave& c, const std::vector<MatchRef>& matches, const TableWatch& before) {
  if (matches.empty()) return;
  SquadCache squads(db, c);
  Rng rng = rngFor(c, "day");
  // the notable results of the others: upsets and big wins
  struct Pick {
    const comp::Competition* k;
    const comp::Fixture* f;
    int score;
    bool upset;
  };
  std::vector<Pick> picks;
  for (const MatchRef& m : matches) {
    const comp::Competition* k = competitionOf(c, m);
    const comp::Fixture* f = fixtureOf(c, m);
    if (!k || !f || !f->played || f->involves(c.clubId)) continue;
    if (k->kind == "league" && k->id != c.leagueId) continue;
    bool homeWon = false, drawn = false;
    decidedBy(*f, f->home, homeWon, drawn);
    if (drawn) continue;
    const std::string winner = homeWon ? f->home : f->away, loser = homeWon ? f->away : f->home;
    const int diff = squads.overall(loser) - squads.overall(winner);
    const int margin = std::abs(f->hg - f->ag);
    if (diff >= 5) picks.push_back({k, f, diff * 2 + margin, true});
    else if (margin >= 4) picks.push_back({k, f, margin * 2, false});
  }
  std::stable_sort(picks.begin(), picks.end(), [](const Pick& a, const Pick& b) { return a.score > b.score; });
  std::vector<std::string> usedComps;
  int shown = 0;
  for (const Pick& p : picks) {
    if (shown >= 2 || std::find(usedComps.begin(), usedComps.end(), p.k->id) != usedComps.end()) continue;
    bool homeWon = false, drawn = false;
    decidedBy(*p.f, p.f->home, homeWon, drawn);
    const std::string winner = homeWon ? p.f->home : p.f->away, loser = homeWon ? p.f->away : p.f->home;
    const std::map<std::string, std::string> v = {{"w", name(db, winner)}, {"l", name(db, loser)}, {"comp", p.k->shortName},
                                                  {"score", str::fmt("%d x %d", std::max(p.f->hg, p.f->ag), std::min(p.f->hg, p.f->ag))}};
    const std::string h = p.upset ? fill(pick(rng, {"Zebra na {comp}: {w} vence o {l}", "{w} surpreende o {l} ({score})",
                                                    "Surpresa: {w} derrota o favorito {l}"}),
                                         v)
                                  : fill(pick(rng, {"{w} goleia o {l} por {score}", "Goleada do {w} sobre o {l}: {score}"}), v);
    addNews(c, "resultado", h, p.k->name + " — " + matchLabel(*p.k, *p.f) + ".\n" + scoreLine(db, *p.f) + ".", {winner, loser}, 1);
    usedComps.push_back(p.k->id);
    ++shown;
  }

  // the table of the club's league
  if (const comp::Competition* lg = c.league()) {
    const auto t = comp::standings(*lg, 0, 0);
    if (!t.empty() && t.front().played >= 4 && !before.leader.empty() && t.front().club != before.leader && !lg->finished) {
      const std::string leader = t.front().club;
      addNews(c, "tabela",
              fill(pick(rng, {"{club} assume a liderança da {league}", "Novo líder: {club} chega ao topo da {league}"}),
                   {{"club", name(db, leader)}, {"league", lg->name}}),
              str::fmt("Após %d rodadas, o %s lidera com %d pontos; o %s, que liderava, tem %d.", t.front().played,
                       name(db, leader).c_str(), t.front().points, name(db, before.leader).c_str(),
                       [&] {
                         for (const comp::Row& r : t)
                           if (r.club == before.leader) return r.points;
                         return 0;
                       }()),
              {leader, before.leader}, leader == c.clubId ? 3 : 2);
    }
    const int pos = c.clubPosition(), clubs = static_cast<int>(t.size());
    const int zone = clubs - lg->rules.relegated;
    if (lg->rules.relegated > 0 && before.position > 0 && pos > 0 && t.front().played >= 5) {
      if (pos > zone && before.position <= zone)
        addNews(c, "crise", name(db, c.clubId) + " entra na zona de rebaixamento",
                str::fmt("Com a rodada, o %s caiu para o %dº lugar da %s.", name(db, c.clubId).c_str(), pos, lg->name.c_str()), {c.clubId}, 3);
      else if (pos <= zone && before.position > zone)
        addNews(c, "tabela", name(db, c.clubId) + " deixa a zona de rebaixamento",
                str::fmt("O %s agora é o %dº colocado da %s.", name(db, c.clubId).c_str(), pos, lg->name.c_str()), {c.clubId}, 2);
    }
    if (lg->rules.promoted > 0 && before.position > lg->rules.promoted && pos > 0 && pos <= lg->rules.promoted && t.front().played >= 5)
      addNews(c, "tabela", name(db, c.clubId) + " entra na zona de classificação para a Copa Internacional",
              str::fmt("O %s é o %dº colocado da %s e, hoje, estaria na próxima Copa Internacional de Clubes RSF27.",
                       name(db, c.clubId).c_str(), pos, lg->name.c_str()),
              {c.clubId}, 2);

    // crises of the others: five league defeats in a row
    for (const MatchRef& m : matches) {
      const comp::Fixture* f = fixtureOf(c, m);
      if (!f || competitionOf(c, m) != lg) continue;
      for (const std::string& club : {f->home, f->away}) {
        if (club == c.clubId) continue;
        const int l = streak(recentForm(c, club, 8, true), 'L');
        if (l == 5 || l == 8)
          addNews(c, "crise", str::fmt("Crise no %s: %d derrotas seguidas", name(db, club).c_str(), l),
                  "A torcida protesta e o técnico do " + name(db, club) + " está pressionado depois de mais uma derrota na " +
                      lg->name + ".",
                  {club}, 1);
      }
    }
  }
}

// ---------------------------------------------------------------------------
// The competitions
// ---------------------------------------------------------------------------
void newsOfChampion(const Database& db, CareerSave& c, const comp::Competition& k) {
  if (k.champion.empty()) return;
  const bool ours = k.champion == c.clubId;
  std::string body;
  if (k.kind == "league") {
    const auto t = comp::standings(k, 0, 0);
    if (!t.empty())
      body = str::fmt("O %s terminou a %s com %d pontos (%d vitórias, %d empates e %d derrotas).", name(db, k.champion).c_str(),
                      k.name.c_str(), t.front().points, t.front().won, t.front().drawn, t.front().lost);
  } else {
    // the final
    const comp::Fixture* last = nullptr;
    for (const comp::Fixture& f : k.fixtures)
      if (f.played && (!last || f.date > last->date || (f.date == last->date && f.id > last->id))) last = &f;
    if (last) body = "Na decisão: " + scoreLine(db, *last) + ".";
    if (!k.runnerUp.empty()) body += " Vice-campeão: " + name(db, k.runnerUp) + ".";
  }
  addNews(c, "titulo", name(db, k.champion) + " é campeão da " + k.name, body, {k.champion, k.runnerUp},
          ours || k.id == c.leagueId ? 3 : 2);
}

void newsOfDraw(const Database& db, CareerSave& c, const comp::Competition& k, const std::string& stageName,
                const std::string& opponent) {
  if (opponent.empty())
    addNews(c, "competicao", name(db, c.clubId) + " folga na " + stageName + " da " + k.shortName,
            "Pelo sorteio da " + k.name + ", o " + name(db, c.clubId) + " avança direto para a fase seguinte.", {c.clubId}, 1);
  else
    addNews(c, "competicao", k.shortName + ": " + name(db, c.clubId) + " enfrenta o " + name(db, opponent) + " na " + stageName,
            "O sorteio da " + k.name + " definiu o adversário do " + name(db, c.clubId) + ": o " + name(db, opponent) + ".",
            {c.clubId, opponent}, 2);
}

void newsOfElimination(const Database& db, CareerSave& c, const comp::Competition& k) {
  addNews(c, "competicao", name(db, c.clubId) + " está fora da " + k.name,
          "A campanha do " + name(db, c.clubId) + " na " + k.name + " terminou: " + comp::reachedLabel(k, c.clubId) + ".",
          {c.clubId}, 2);
}

void newsOfInjury(const Database& db, CareerSave& c, const std::string& playerId, const std::string& injury, int days) {
  const std::string who = playerName(db, c, playerId);
  addNews(c, "lesao", who + " se lesiona e desfalca o " + name(db, c.clubId),
          who + " sofreu " + injury + " e deve ficar fora por " + timeOut(days) + ". Previsão de retorno: " +
              c.currentDate.addDays(days).br() + ".",
          {c.clubId}, days > 20 ? 2 : 1, playerId);
}

}  // namespace rsf::career
