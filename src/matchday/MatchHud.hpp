#pragma once
#include <array>
#include <deque>
#include <string>
#include <vector>

#include "controls/HumanController.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/MatchIntro.hpp"
#include "raylib.h"
#include "storage/Settings.hpp"

namespace rsf::matchday {

// Minimalist broadcast-style HUD of the match: scoreboard with clock,
// competition and added time, controlled player panel (crest, miniface,
// number, name, position, stamina, kick power), nearest opponent panel,
// radar, pass indicator, marker over the controlled player, and messages
// for goals, fouls, cards and restarts. Also draws the presentation
// overlays (title card, lineups) and the half/full time summary.
class MatchHud {
 public:
  void init(const MatchBundle& bundle, const Database& db);
  void onEvent(const match::MatchEvent& e, const match::Match& m);
  void update(const match::Match& m, float dt);

  void draw(const match::Match& m, const controls::HumanController& hc, const controls::ControlMap& map, const Camera3D& cam,
            const HudPrefs& prefs, bool penaltyView);
  void drawIntro(const MatchIntro& intro);
  // Summary panel for half time / full time (content only, buttons are the screen's).
  Rectangle drawSummary(const match::Match& m, bool fullTime);
  void drawSkipHint(const char* text);
  void clearMessages() { messages_.clear(); }

 private:
  struct Message {
    std::string title, detail;
    Color accent;
    float age = 0.0f, duration = 2.6f;
    bool big = false;
  };
  struct TeamInfo {
    std::string name, shortName;
    Color color, text;
    const Club* club = nullptr;
    Kit kit, keeperKit;
    std::vector<Player> starters;
    std::string formation;
  };

  void push(std::string title, std::string detail, Color accent, float duration = 2.6f, bool big = false);
  void drawScoreboard(const match::Match& m, const HudPrefs& prefs, float scale, float alpha);
  void drawPlayerPanel(const match::Match& m, int player, bool right, float power, const char* kickLabel, const HudPrefs& prefs,
                       float scale, float alpha);
  void drawRadar(const match::Match& m, const HudPrefs& prefs, float scale, float alpha);
  void drawMessages(float scale, float alpha);
  void drawMarker(const match::Match& m, const Camera3D& cam, int player, float alpha);
  void drawLineupCard(int team, float t);
  std::string playerName(const match::Match& m, int i) const;
  const Player* playerInfo(const match::Match& m, int i) const;

  std::array<TeamInfo, 2> teams_;
  std::string competition_, stadium_, city_;
  std::array<int, 2> star_{0, 0};
  std::deque<Message> messages_;
  match::RestartKind lastRestart_ = match::RestartKind::None;
  int lastAdded_ = 0;
  match::Phase lastPhase_ = match::Phase::Kickoff;
  float time_ = 0.0f;
};

}  // namespace rsf::matchday
