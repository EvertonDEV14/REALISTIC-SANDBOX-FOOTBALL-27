#include "celebration/ChampionInfo.hpp"

#include <algorithm>

#include "competitions/Competition.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"

namespace rsf {

namespace {

std::string clubName(const Database& db, const std::string& id) {
  const Club* c = db.club(id);
  return c ? c->name : id;
}

// The last match a club played in a competition (the final, or its second leg).
const comp::Fixture* lastMatchOf(const comp::Competition& c, const std::string& club) {
  const comp::Fixture* last = nullptr;
  for (const comp::Fixture& f : c.fixtures)
    if (f.played && f.involves(club) && (!last || last->date < f.date || (last->date == f.date && last->id < f.id))) last = &f;
  return last;
}

// The first leg of a second leg's tie.
const comp::Fixture* firstLegOf(const comp::Competition& c, const comp::Fixture& second) {
  if (second.leg < 2 || second.tie < 0) return nullptr;
  for (const comp::Fixture& f : c.fixtures)
    if (f.stage == second.stage && f.tie == second.tie && f.leg == 1 && f.played) return &f;
  return nullptr;
}

// "Agregado: Fulano 3 x 2 Sicrano" for the champion of a two-legged tie.
std::string aggregateLine(const Database& db, const comp::Competition& c, const comp::Fixture& second, const std::string& champion) {
  const comp::Fixture* first = firstLegOf(c, second);
  if (!first) return "";
  auto goalsOf = [](const comp::Fixture& f, const std::string& club) { return f.home == club ? f.hg : f.ag; };
  const std::string other = second.home == champion ? second.away : second.home;
  const int a = goalsOf(*first, champion) + goalsOf(second, champion);
  const int b = goalsOf(*first, other) + goalsOf(second, other);
  return str::fmt("Agregado: %s %d x %d %s", clubName(db, champion).c_str(), a, b, clubName(db, other).c_str());
}

}  // namespace

std::string fixtureScoreText(const comp::Fixture& f) {
  std::string s = str::fmt("%d x %d", f.hg, f.ag);
  if (f.penalties) s += str::fmt("  (pên. %d x %d)", f.hp, f.ap);
  else if (f.extraTime) s += "  (prorr.)";
  return s;
}

ChampionInfo championInfoOf(const Database& db, const comp::Competition& c, const PlayerNameFn& playerName) {
  ChampionInfo info;
  info.competitionName = c.name;
  info.clubId = c.champion;
  info.trophy = c.trophy;
  info.primary = c.primary;
  info.secondary = c.secondary;
  // the final (or the last match of the champion), or the league's campaign
  const comp::Fixture* last = c.champion.empty() ? nullptr : lastMatchOf(c, c.champion);
  if (c.rules.format != comp::Format::League && last) {
    const std::string label = last->leg >= 2 ? "Final — jogo de volta: " : "Final: ";
    info.lines.push_back(label + clubName(db, last->home) + " " + fixtureScoreText(*last) + " " + clubName(db, last->away));
    if (last->leg >= 2) {
      const std::string agg = aggregateLine(db, c, *last, c.champion);
      if (!agg.empty()) info.lines.push_back(agg);
    }
  } else if (c.rules.format == comp::Format::League) {
    const auto rows = comp::standings(c, 0, 0);
    if (!rows.empty())
      info.lines.push_back(str::fmt("%d pontos em %d jogos (%d vitórias)", rows.front().points, rows.front().played, rows.front().won));
  }
  if (!c.runnerUp.empty()) info.lines.push_back("Vice-campeão: " + clubName(db, c.runnerUp));
  const auto scorers = comp::topScorers(c, 1);
  if (!scorers.empty() && playerName) {
    const std::string who = playerName(scorers.front().first);
    if (!who.empty()) info.lines.push_back(str::fmt("Artilheiro: %s (%d gols)", who.c_str(), scorers.front().second));
  }
  return info;
}

std::optional<TitleDecision> titleDecidedIn(const Database& db, const comp::Competition& c, int fixtureId, bool simulatedDecider,
                                            const PlayerNameFn& playerName) {
  if (!c.finished || c.champion.empty()) return std::nullopt;
  const comp::Fixture* f = c.fixture(fixtureId);
  if (!f || !f->played || !f->involves(c.champion)) return std::nullopt;
  TitleDecision d;
  d.side = f->home == c.champion ? 0 : 1;
  d.info = championInfoOf(db, c, playerName);
  const std::string who = clubName(db, c.champion);
  if (simulatedDecider && f->penalties)
    d.decidedBy = str::fmt("Prorrogação e pênaltis simulados: %s vence a disputa por %d x %d.", who.c_str(), std::max(f->hp, f->ap),
                           std::min(f->hp, f->ap));
  else if (simulatedDecider && f->extraTime)
    d.decidedBy = str::fmt("Prorrogação simulada: %s %d x %d %s.", clubName(db, f->home).c_str(), f->hg, f->ag, clubName(db, f->away).c_str());
  if (f->leg >= 2) {
    const std::string agg = aggregateLine(db, c, *f, c.champion);
    if (!agg.empty()) d.decidedBy = d.decidedBy.empty() ? agg + "." : d.decidedBy + " " + agg + ".";
  }
  return d;
}

}  // namespace rsf
