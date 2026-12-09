#pragma once
#include <string>
#include <vector>

#include "app/App.hpp"
#include "career/Career.hpp"
#include "career/CareerMenuScreen.hpp"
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

  // Season tab
  widgets::ListState fixtureList, tableList;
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
// "Pré-temporada" or "Rodada N" for the current date.
std::string seasonPhase(const State& s);
Color roleColor(const std::string& role);

void centralTab(App& app, State& s, Rectangle area);
void squadTab(App& app, State& s, Rectangle area);
void seasonTab(App& app, State& s, Rectangle area);
void officeTab(App& app, State& s, Rectangle area);
void developmentTab(App& app, State& s, Rectangle area);

}  // namespace rsf::hub
