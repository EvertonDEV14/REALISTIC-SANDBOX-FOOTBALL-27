#pragma once
// The career's press conferences (official Etapa 3, item 2.2). Before and
// after the club's matches, and at the moments that matter (a signing's
// presentation, a title, a run of bad results), reporters ask about what
// is happening in the career: a derby, a final, the second leg of a tie,
// the table, the run of results, a player in form, a new signing, the
// injured, the coach's job. Each question has three answers with different
// tones; an answer moves the squad's morale (which counts in the matches:
// see trainingEdge), a player's morale, the board's confidence and the
// fans' mood, and it can make the news. A win promised before a match is
// remembered: kept, the fans celebrate; broken, they complain. The same
// question is not asked again in the next conferences.
#include <optional>
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "career/Season.hpp"

namespace rsf {
class Database;
}

namespace rsf::career {

struct PressAnswer {
  std::string tone;  // "Confiante", "Equilibrada", "Cautelosa"...
  std::string text;  // what the coach says
  int team = 0, player = 0, board = 0, fans = 0;
  bool promise = false;  // promises the win
  std::string headline;  // the news it makes ("" none)
};

struct PressQuestion {
  std::string id;        // the template (not repeated in the next conferences)
  std::string reporter;  // "Ana Ribeiro, Rádio Grande Área"
  std::string text;
  std::string playerId;  // the player it is about ("" none)
  std::vector<PressAnswer> answers;
};

struct PressConference {
  std::string key;   // "pre:<comp>:<fixture>", "post:<comp>:<fixture>", "special:<what>"
  std::string kind;  // "pre", "post", "special"
  std::string title;
  std::string subtitle;
  std::vector<PressQuestion> questions;
};

bool conferenceHeld(const CareerSave& c, const std::string& key);
// Today's match of the club, before it is played.
std::optional<PressConference> preMatchConference(const Database& db, const CareerSave& c);
// Right after the club's match.
std::optional<PressConference> postMatchConference(const Database& db, const CareerSave& c, const MatchReport& rep);
// The special conference waiting (a signing's presentation, a title, a crisis).
std::optional<PressConference> specialConference(const Database& db, const CareerSave& c);

struct PressOutcome {
  std::vector<std::string> lines;  // what changed: "Moral do elenco: +2", "Torcida: -1"...
  std::string headline;            // the news it made ("" none)
};
// The coach answers (one index per question): the effects, the news, the
// conference held.
PressOutcome holdConference(const Database& db, CareerSave& c, const PressConference& pc, const std::vector<int>& answers);
// The coach does not go: the fans and the board do not like it.
void skipConference(const Database& db, CareerSave& c, const PressConference& pc);
// After a match of the club: a promise kept or broken; a crisis conference
// after a run of bad results; a title conference.
void pressAfterMatch(const Database& db, CareerSave& c, const MatchRef& ref);

const char* fanMoodLabel(int support);  // "Eufórica", "Confiante", "Dividida", "Impaciente", "Revoltada"

}  // namespace rsf::career
