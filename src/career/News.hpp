#pragma once
// The career's news centre (official Etapa 3, item 2.6): results,
// highlights, injuries, transfers and rumours, the state of the
// competitions, the tables, titles, crises and form, written from what
// happens in the career (never canned text unrelated to it). The inbox of
// the Escritório stays for the messages addressed to the coach.
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "career/Season.hpp"

namespace rsf {
class Database;
}

namespace rsf::career {

// An inbox message dated today (the oldest read ones go when it is full).
void mail(CareerSave& c, const std::string& from, const std::string& category, const std::string& subject,
          const std::string& body);

// A news item dated today (the centre keeps the last 500).
NewsItem& addNews(CareerSave& c, const std::string& category, const std::string& headline, const std::string& body,
                  std::vector<std::string> clubs = {}, int importance = 1, const std::string& playerId = "");
int unreadNews(const CareerSave& c);
// "Resultados", "Mercado"... for a category.
const char* newsCategoryLabel(const std::string& category);
// The filters of the news centre: 0 all, 1 the club, 2 results and
// highlights, 3 the market, 4 competitions, tables and titles.
bool newsMatchesFilter(const NewsItem& n, int filter);

// What the tables looked like before a day (to see who took the lead).
struct TableWatch {
  std::string leader;        // the club's league
  int position = 0;          // the club's place
};
TableWatch tableWatch(const CareerSave& c);

// ---- the generators ----
// The club's match: the result, its highlights, the cards.
void newsOfMyMatch(const Database& db, CareerSave& c, const MatchReport& rep);
// A day of the season: the notable results of the others, the tables, crises.
void newsOfDay(const Database& db, CareerSave& c, const std::vector<MatchRef>& matches, const TableWatch& before);
// The competitions: a champion, the club out of or through a stage.
void newsOfChampion(const Database& db, CareerSave& c, const comp::Competition& k);
void newsOfDraw(const Database& db, CareerSave& c, const comp::Competition& k, const std::string& stageName,
                const std::string& opponent);
void newsOfElimination(const Database& db, CareerSave& c, const comp::Competition& k);
// An injury of the club's player.
void newsOfInjury(const Database& db, CareerSave& c, const std::string& playerId, const std::string& injury, int days);

// The club's last league results, newest first ('W', 'D', 'L').
std::string recentForm(const CareerSave& c, const std::string& clubId, size_t count = 5, bool leagueOnly = false);

}  // namespace rsf::career
