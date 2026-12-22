#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/App.hpp"
#include "career/Career.hpp"
#include "career/CareerMenuScreen.hpp"
#include "career/Season.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "teams/Formation.hpp"
#include "ui/Widgets.hpp"

// Shared state and tab views of the career hub. Each tab lives in its own
// file (HubCentralTab.cpp, HubSquadTab.cpp, ...) and draws inside `area`.
namespace rsf::hub {

enum class SquadView { Overview, Attributes, Development };
enum class SquadSort { Position, Number, Name, Age, Overall, Potential };

struct State {
  CareerSave career;
  bool loaded = false;
  bool dirty = false;  // unsaved changes (e.g. messages read)
  CareerHubTab tab = CareerHubTab::Central;

  // Derived data, rebuilt by refresh()
  TeamRatings ratings;
  Lineup bestXI;
  std::vector<std::string> roles;  // squad role per squad index
  std::vector<int> prospects;      // young players, best margin first

  // Squad tab
  widgets::ListState squadList;
  SquadView squadView = SquadView::Overview;
  SquadSort squadSort = SquadSort::Position;
  bool sortDescending = false;
  std::vector<int> squadOrder;  // squad indices in display order

  // Season tab: the competition shown (index into seasonViews())
  widgets::ListState fixtureList, tableList, cupList, historyList;
  int compView = 0;
  std::string fixturePlacedFor;  // the fixture list was opened on the next match of this key
  int cupView = 0;         // groups + knockout: 0 the groups, 1 the knockout
  std::string cupViewFor;  // the competition cupView was chosen for
  // A match played in 3D: the match screen leaves its result here; the hub
  // records it when it is back on top.
  std::shared_ptr<std::optional<MatchOutcome>> pendingOutcome;
  bool autosave = false;  // a day went by or a match was recorded: saved on the next frame
  // The state itself, as the hub screen owns it: the season's dialogs keep
  // this and close when the hub is gone (a dialog outlives a screen that is
  // replaced while it is open).
  std::weak_ptr<State> self;
  // Office tab
  widgets::ListState inboxList;
  // Development tab
  widgets::ListState devList;
};

void refresh(State& s);
void sortSquad(State& s);
const char* sortLabel(SquadSort s);

const Club* managedClub(App& app, const State& s);
const Kit* managedKit(App& app, const State& s);
// Kit a squad player of the managed club is shown in: the club's goalkeeper
// kit for goalkeepers, the home kit for the others.
const Kit* managedKitFor(App& app, const State& s, const Player& p);
// Most recent messages first (indices into career.inbox).
std::vector<int> inboxOrder(const State& s);
void markRead(State& s, int inboxIndex);
// "Pré-temporada", "Dia de jogo", "Rodada N"... for the current date.
std::string seasonPhase(const State& s);

// ---- the season (HubMatchDay.cpp) ----
// The AVANÇAR action: the days go by to the club's next match (the other
// matches of each day simulated); on a match day it opens the match (play it
// in 3D or simulate it); when the season is over, its review and the next.
void advanceAction(App& app, State& s);
// The title of that action now: "AVANÇAR", "DIA DE JOGO", "FIM DA TEMPORADA".
std::string advanceTitle(const State& s);
// A match played in 3D came back: its result is recorded and shown.
void collectPlayedMatch(App& app, State& s);
// Today's match simulated (the report shown), or played in 3D (the lineup,
// or with `preMatch` the pre-match screen); playToday goes to the next
// match day first when there is none today.
void simulateToday(App& app, State& s);
void playToday(App& app, State& s, bool preMatch = false);
// The competitions shown in the Season tab (indices into career.competitions,
// the club's first) and whether the history is there too (last).
std::vector<int> seasonViews(const State& s);
// A table as shown: before anybody has played, in alphabetical order.
std::vector<comp::Row> shownTable(const Database& db, const comp::Competition& k, int stage, int group);
// "Rodada 5", "Copa Nacional — Oitavas de final"... with the competition.
std::string fixtureCaption(const CareerSave& c, const career::MatchRef& m, bool withCompetition = true);
Color roleColor(const std::string& role);

void centralTab(App& app, State& s, Rectangle area);
void squadTab(App& app, State& s, Rectangle area);
void seasonTab(App& app, State& s, Rectangle area);
void officeTab(App& app, State& s, Rectangle area);
void developmentTab(App& app, State& s, Rectangle area);

}  // namespace rsf::hub
