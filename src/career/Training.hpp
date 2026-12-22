#pragma once
// The career's training (official Etapa 3, item 2.3): the squad's plan
// (physical, attacking, defending, technical, tactical, recovery or match
// preparation, at a light, normal or intense load), the individual plans and
// what a day of training does:
//   - the condition: recovery after the matches, the load of the sessions;
//   - the injuries: the risk grows with the load and with tired legs;
//   - the growth: the young with room to grow improve the attributes of the
//     trained group (the ones that count for their position first), up to
//     their potential; the veterans decline less with physical work;
//   - the cohesion: tactical work makes the team understand its system;
//   - the preparation of the next match: a small edge in it.
// The effects on a simulated match: the condition, the cohesion, the
// preparation and the morale (see career::sideStrength / Strengths).
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "career/Season.hpp"

namespace rsf {
class Database;
}

namespace rsf::career {

const char* trainingFocusName(TrainingFocus f);         // "Físico", "Ofensivo"...
const char* trainingFocusDescription(TrainingFocus f);  // what it does
const char* trainingLoadName(TrainingLoad l);           // "Leve", "Normal", "Intenso"

// The individual plans: "" (the team's) and the attribute groups.
struct IndividualPlan {
  const char* key;
  const char* name;
};
const std::vector<IndividualPlan>& individualPlans();
const char* individualPlanName(const std::string& key);

// The attribute groups training works on (6): physical, finishing,
// technique, defending, mental, goalkeeping.
const char* attributeGroupName(int group);
std::vector<Attr> groupAttributes(int group);

// What the squad trains today (the plan, or the staff's choice around the
// matches when autoAdjust is on) and at which load.
TrainingFocus focusToday(const CareerSave& c);
TrainingLoad loadToday(const CareerSave& c);

// A day of training (the career's new day): condition, injuries, growth,
// cohesion and the preparation of the next match.
void trainingDay(const Database& db, CareerSave& c);

// The edge the training gives the club in a match (cohesion, preparation and
// the XI's morale), in rating points, -4..+4.
int trainingEdge(const CareerSave& c, const std::vector<std::string>& xiIds, const std::string& matchKey);
// "competition:fixture" of a match of the club (the preparation's key).
std::string matchKey(const CareerSave& c, const MatchRef& m);

// The players' morale after a match of the club (the ones who played, the
// ones left out).
void moraleAfterMatch(CareerSave& c, const std::vector<std::string>& played, bool won, bool drawn);

// The end of a season: the veterans decline (less with physical work), the
// season's growth is reset.
void trainingSeasonEnd(CareerSave& c);

}  // namespace rsf::career
