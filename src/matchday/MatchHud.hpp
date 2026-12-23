#pragma once
#include <array>
#include <deque>
#include <string>
#include <vector>

#include "controls/HumanController.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "matchday/Cinematics.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/MatchIntro.hpp"
#include "matchday/TitleCeremony.hpp"
#include "raylib.h"
#include "storage/Settings.hpp"

namespace rsf::matchday {

// What the goal card shows for one goal of the match, taken from the match
// records: the club credited with the goal, the scorer, the minute and how
// many goals the scorer has in the match ("23' — 2 GOLS NA PARTIDA").
struct GoalCardInfo {
  int goal = -1;          // index in Match::stats.goals (-1 = none)
  int team = 0;           // team credited with the goal
  int scorer = -1;        // match player index of the scorer (-1 = unknown)
  int scorerTeam = 0;     // the scorer's own team (the other one on an own goal)
  bool ownGoal = false, penalty = false;
  std::string scorerName;
  std::string minute;     // "23'", "45+2'"
  int goalsInMatch = 0;   // goals of the scorer in the match up to this one (own goals not counted)
  std::string line;       // minute and goals: "23' — 2 GOLS NA PARTIDA"
};
GoalCardInfo goalCardInfo(const match::Match& m, size_t goal);

// What the substitution card shows for one change, taken from the match
// records: the club and the minute, then the player coming on (green arrow
// up, on top) and the player going off (red arrow down, below), each with
// shirt number, name and main position.
struct SubCardInfo {
  int sub = -1;           // index in Match::stats.subs (-1 = none)
  int team = 0;
  bool halfTime = false;  // made in the dressing room: shown as the second half starts
  std::string minute;     // "67'", "90+2'", "INTERVALO"
  struct Side {
    int number = 0;       // shirt number (0 = none)
    std::string name, pos;
  } on, off;
};
SubCardInfo subCardInfo(const match::Match& m, size_t sub);

// The colour of a player's breath (MatchPlayer::energy) on a bar: green while
// it costs him next to nothing, then the warning, then the danger.
Color breathColor(float energy);
// The mark on that bar (left end `bar.x`, or the right one when `fromRight`)
// for how far a rest still brings the breath back (MatchPlayer::reserve).
void drawBreathMark(Rectangle bar, const match::MatchPlayer& p, float alpha, bool fromRight = false);

// How a free kick struck at `contact` (the point of the ball the foot meets,
// as the kicker sees it: x + its right side, y + its top; the unit disk) by
// a right- or left-footed taker reads on the HUD: where on the ball, what
// the ball will do, and the foot and the part of it that strikes it.
struct ContactText {
  std::string where;   // "Embaixo à direita", "No meio da bola"
  std::string effect;  // "Curva para a esquerda · sobe mais (trajetória alta)"
  std::string foot;    // "Pé direito · parte interna"
};
ContactText freeKickContactText(Vector2 contact, bool rightFooted);

// What is on screen under the match HUD (matchday/Cinematics): live play
// gets all of it; a scene of the presentation only the scoreboard and its
// cards (no marker, panels, radar or aim); a replay none of it, not even the
// scoreboard: the frame shows the past (the replay's own tag, transition and
// skip key are drawCinematic's).
enum class HudMode : uint8_t { Live, Scene, Replay };

// Minimalist broadcast-style HUD of the match: scoreboard with clock,
// competition and added time, the goal card that opens under the scoreboard
// (GOL! and the club, then the scorer's miniface, name, crest, minute and
// goals in the match), the substitution card (the player coming on with a
// green arrow up, the one going off with a red arrow down: shirt number,
// name and position), controlled player panel (crest, number, name,
// position, stamina, kick power), nearest opponent panel, radar, pass
// indicator, marker over the controlled player, and discreet referee notes
// under the scoreboard (fouls, cards, offside, advantage, penalty). Also
// draws the presentation overlays (title card, lineups) and the half/full
// time summary.
class MatchHud {
 public:
  void init(const MatchBundle& bundle, const Database& db);
  void onEvent(const match::MatchEvent& e, const match::Match& m);
  void update(const match::Match& m, float dt);

  // `mode`: what is on screen (HudMode). While a replay hides the scoreboard,
  // its cards and the referee's notes wait (update) and go on from where
  // they were when the match is back on screen.
  void draw(const match::Match& m, const controls::HumanController& hc, const controls::ControlMap& map, const Camera3D& cam,
            const HudPrefs& prefs, bool penaltyView, HudMode mode = HudMode::Live);
  // The presentation's overlays (matchday/Cinematics): the black bars and
  // darkened edges of the cinematic shots, the replay's tag (the camera, the
  // slow motion, how far it has gone), the transition with the competition's
  // logo (an original "RSF 27" mark for a friendly) and, when the scene can
  // be skipped, the key that skips it.
  // The cinematic shots: the darkened edges and the black bars (under the
  // scoreboard, which stays over them), then the replay's tag, the
  // transition with the competition's logo and the skip key (over all).
  void drawCinematicBars(const CineView& v);
  // `controlKey`: the key of what the player does in the scene (CineView::control).
  void drawCinematic(const CineView& v, const std::string& skipKey, const std::string& controlKey = std::string());
  void drawIntro(const MatchIntro& intro);
  // The title ceremony: its captions (the lower third, the champion's crest)
  // and the white of the photographers' flashes.
  void drawCeremony(const TitleCeremony& c);
  // Summary panel for half time / full time (content only, buttons are the screen's).
  Rectangle drawSummary(const match::Match& m, bool fullTime);
  void drawSkipHint(const char* text, bool bottom = false);
  void clearMessages();

  // Goal card and referee notes (read by the tests).
  static constexpr float kGoalCardLength = 7.6f;  // seconds on screen
  bool goalCardActive() const { return card_.goal >= 0 && cardAge_ < kGoalCardLength; }
  // Substitution cards: one per change, in the order they were made, never
  // repeated. A card waits while the goal card is up and through the break.
  static constexpr float kSubCardLength = 4.6f;  // seconds on screen
  static constexpr float kSubCardQuick = 3.2f;   // while more changes wait behind it
  bool subCardActive() const { return !subCards_.empty(); }
  const SubCardInfo& subCard() const { return subCards_.front().info; }     // the one on screen
  const SubCardInfo& lastSubCard() const { return subCards_.back().info; }  // the latest change
  float subCardAge() const { return subCards_.empty() ? 0.0f : subCards_.front().age; }
  size_t subCardsWaiting() const { return subCards_.size(); }
  int subCardsShown() const { return subsShown_; }  // changes of the match already taken in
  const GoalCardInfo& goalCard() const { return card_; }
  int goalCardsShown() const { return cardsShown_; }
  // The free kick's point of contact (while it is aimed): the big square
  // round the ball where the camera shows it (kept on the screen, above the
  // free-kick panel), the ball's outline in it (kContactBall of its side
  // across) and where the small square of the point of contact goes in it.
  static constexpr float kContactBall = 0.80f;
  static Rectangle contactFrame(Vector2 ballOnScreen, float scale);
  static Vector2 contactMarker(Rectangle frame, Vector2 contact);
  // The player's penalty: the slim bar at the bottom of the screen (its
  // style, what is happening, the keys) that stands for the old side panel.
  static Rectangle penaltyBarBox(float scale);
  size_t messageCount() const { return messages_.size(); }
  std::string lastMessage() const { return messages_.empty() ? std::string() : messages_.back().title; }
  std::string lastDetail() const { return messages_.empty() ? std::string() : messages_.back().detail; }

 private:
  struct Message {  // referee note under the scoreboard
    std::string title, detail;
    Color accent;
    float age = 0.0f, duration = 2.6f;
  };
  struct TeamInfo {
    std::string name, shortName;
    Color color, text;
    const Club* club = nullptr;
    Kit kit, keeperKit;
    std::vector<Player> starters;
    std::string formation;                  // as it stands: "4-3-3", "5-2-3" (a shape dragged before the match)
    std::array<FormationSlot, 11> slots{};  // where each one plays
  };

  void push(std::string title, std::string detail, Color accent, float duration = 2.6f);
  void presentGoals(const match::Match& m);
  void presentSubs(const match::Match& m);
  void drawScoreboard(const match::Match& m, const HudPrefs& prefs, float scale, float alpha);
  void drawPlayerPanel(const match::Match& m, int player, bool right, float power, const char* kickLabel, const HudPrefs& prefs,
                       float scale, float alpha);
  void drawRadar(const match::Match& m, const HudPrefs& prefs, float scale, float alpha);
  // The free kick the human aims: distance to the goal, the point of contact
  // chosen (where on the ball, what it does, the foot) and the keys.
  void drawFreeKickPanel(const match::Match& m, const controls::HumanController& hc, const controls::ControlMap& map,
                         float scale, float alpha);
  // The big square round the ball and the small one of the point of contact.
  void drawFreeKickContact(const match::Match& m, const controls::HumanController& hc, const Camera3D& cam, float scale,
                           float alpha);
  // The penalty the human takes: the style, the circle round the ball and the keys.
  void drawPenaltyBar(const match::Match& m, const controls::HumanController& hc, const controls::ControlMap& map, float s,
                      float a);
  void drawMessages(const HudPrefs& prefs, float scale, float alpha);
  void drawGoalCard(const HudPrefs& prefs, float scale, float alpha);
  void drawSubCard(const HudPrefs& prefs, float scale, float alpha);
  void drawMarker(const match::Match& m, const Camera3D& cam, int player, float alpha);
  void drawLineupCard(int team, float t);
  std::string playerName(const match::Match& m, int i) const;
  const Player* playerInfo(const match::Match& m, int i) const;

  std::array<TeamInfo, 2> teams_;
  std::string competition_, matchStage_, stadium_, city_;  // matchStage_: "Final", "Rodada 12"
  // the competition's badge (the replays' transition)
  bool leagueBadge_ = false;
  std::string leagueShort_, leagueImage_;
  Color leaguePrimary_{40, 60, 160, 255}, leagueSecondary_{255, 255, 255, 255};
  std::array<int, 2> star_{0, 0};
  std::deque<Message> messages_;
  match::RestartKind lastRestart_ = match::RestartKind::None;
  int lastAdded_ = 0;
  float time_ = 0.0f;
  float addedFlash_ = 10.0f;  // seconds since the added time appeared on the scoreboard
  // goal card: one per goal, never repeated
  GoalCardInfo card_;
  Player cardPlayer_;
  bool cardKeeper_ = false;
  float cardAge_ = 0.0f;
  int cardsShown_ = 0;  // goals of the match already presented
  // substitution cards waiting their turn (the front one is on screen)
  struct SubCard {
    SubCardInfo info;
    float age = 0.0f, length = kSubCardLength;
  };
  std::deque<SubCard> subCards_;
  int subsShown_ = 0;
};

}  // namespace rsf::matchday
