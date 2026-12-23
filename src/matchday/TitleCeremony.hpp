#pragma once
// The title ceremony after the final whistle of the match that decides a
// title (official Etapa 3, item 5.3), in the 3D scene of the match: the
// referee's whistle, the champions' joy and the beaten side's sorrow, the
// champions' fans, the podium, the medals (the captain last), the captain
// taking the trophy, a moment's suspense, the lift with confetti in the
// champions' colours, the stadium from above with fireworks, the lap to the
// fans and the team photo on the podium. Then the champion's screen.
//
// Like MatchIntro it drives its own bodies (taken from the match at the
// whistle) and the camera; the scene draws them, the podium, the trophy and
// the effects (render::CeremonyRenderer), the HUD its captions.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "match/MatchPlayer.hpp"
#include "render/Ceremony.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"

namespace rsf::render {
class CrowdMoodTracker;
class StadiumModel;
}  // namespace rsf::render

namespace rsf::matchday {

enum class CeremonyStep : uint8_t {
  Whistle,      // 1 the referee blows the final whistle
  Joy,          // 2 the champions celebrate
  Sorrow,       // 3 the beaten side, heads down (nothing overdone)
  Fans,         // 4 the champions' fans: flares, smoke, flags
  Preparation,  // 5 the podium; the authorities take their places; the beaten side walks off
  Medals,       // 6-7 the medals, one by one, from the authorities; the captain last
  Trophy,       // 8 the captain walks to the trophy and takes it
  Suspense,     // 9 a moment's wait
  Lift,         // 10-11 the lift, everybody cheering; confetti in the champions' colours
  Aerial,       // 12 the stadium from above, fireworks
  Lap,          // 13 to the fans, the captain lifting the trophy again
  Photo,        // 14 the team photo on the podium, players and staff
  Done,         // 15 over: the champion's screen
};
inline constexpr int kCeremonySteps = static_cast<int>(CeremonyStep::Done);
// "whistle", "joy", ... (the screenshot tour)
const char* ceremonyStepKey(CeremonyStep s);

// Who takes part, from the match at the final whistle (scene slots: players
// 0..21, the home side first).
struct CeremonyCast {
  int champion = 0;  // the side that lifts the trophy: 0 home, 1 away
  std::array<bool, render::kScenePlayers> onPitch{};      // not sent off
  std::array<int, render::kScenePlayers> team{};          // 0 home, 1 away
  std::array<int, render::kScenePlayers> captainRank{};   // Player::captainRank (1 the captain)
  std::array<int, render::kScenePlayers> rating{};
  std::array<bool, render::kScenePlayers> keeper{};
  std::string homeName, awayName, competition;
  int homeGoals = 0, awayGoals = 0;
  std::string decidedBy;  // extra time and penalties simulated ("": none)
  // the champions' colours (the confetti, the smoke of their fans)
  Color primary{200, 30, 40, 255}, secondary{255, 255, 255, 255};
  uint32_t seed = 1;
};

// The captain of a side among those on the pitch: the lowest captaincy rank
// (1 the captain, 2 his deputy), else the best of them; -1 nobody. He leads
// his file at the entrance of a final and lifts the trophy.
int captainOf(const CeremonyCast& cast, int team);

// A caption of the HUD (the lower third).
struct CeremonyCaption {
  bool on = false;
  std::string title, subtitle, note;
  float fade = 0.0f;  // 0..1
};

class TitleCeremony {
 public:
  // The ceremony from the bodies of the match at the whistle (players and
  // officials, as the session filled them).
  void start(const render::SceneFrame& atWhistle, const CeremonyCast& cast, const render::StadiumModel& stadium);
  void update(float dt, render::CrowdMoodTracker& crowd);
  void next();  // on to the next step
  void skip();  // to the end
  void jumpTo(CeremonyStep s);  // (the tour)
  // Half the width between the trophy's handles (render::TrophyModel::grip):
  // where the captain's hands hold it.
  void setGrip(float halfWidth) { gripX_ = std::clamp(halfWidth, 0.05f, 0.38f); }
  bool started() const { return started_; }
  bool done() const { return started_ && step_ == CeremonyStep::Done; }
  CeremonyStep step() const { return step_; }
  float stepTime() const { return stepTime_; }
  float stepLength() const;
  int captain() const { return captain_; }
  int champion() const { return cast_.champion; }
  // the medals handed out (scene indices: players, officials, extras)
  bool hasMedal(int i) const { return i >= 0 && i < render::kSceneCast && medal_[static_cast<size_t>(i)]; }
  int medalsGiven() const;
  int medalsDue() const { return static_cast<int>(procession_.size()); }
  bool trophyHeld() const { return holder_ >= 0; }
  // seconds since the captain took hold of it at the plinth (0: not yet)
  float trophyHeldFor() const { return holder_ >= 0 ? heldFor_ : 0.0f; }
  float trophyLift() const { return lift_; }
  // where a figure of the ceremony is (scene index) and whether it is on show
  bool visible(int i) const { return i >= 0 && i < render::kSceneCast && actors_[static_cast<size_t>(i)].on; }
  Vector2 position(int i) const { return bodies_[static_cast<size_t>(std::clamp(i, 0, render::kSceneCast - 1))].pos; }
  const match::Body& body(int i) const { return bodies_[static_cast<size_t>(std::clamp(i, 0, render::kSceneCast - 1))]; }

  void fillFrame(render::SceneFrame& f) const;
  void driveCamera(render::MatchCamera& cam, float dt);
  CeremonyCaption caption() const;
  float flash() const;  // the white of a camera flash over the screen (the photo), 0..1

 private:
  enum class Mood : uint8_t { Still, Joy, Sorrow, Clap, Cheer, Fans };
  struct Actor {
    bool on = false;
    std::array<Vector2, 8> path{};
    int pathLen = 0, pathAt = 0;
    float speed = 1.35f;
    float wait = 0.0f;     // seconds before setting off
    float face = 9.0f;     // the facing once there (> 7: the way it walked)
    bool vanish = false;   // gone at the end of its path (into the tunnel)
    int follow = -1;       // in a procession: keeps behind this one
    Mood mood = Mood::Still;
    float moodWait = 0.0f;  // until the next gesture
    Vector2 lookAt{0.0f, 0.0f};
    bool inner = false;    // the inner ring of a huddle (hugs)
  };

  void enter(CeremonyStep s);
  void advanceStep();
  void move(int i, float dt);
  void animate(int i, float dt);
  void pickGesture(int i);
  void gesture(int i, match::Gesture g, float dur, Vector2 dir = {1.0f, 0.0f});
  void walkTo(int i, Vector2 goal, float speed, float face = 9.0f, float wait = 0.0f, bool around = true);
  void appendTo(int i, Vector2 goal, bool around = true);
  void place(int i, Vector2 at, float facing);
  void walkOff(int i, float wait);
  bool arrived(int i) const;
  bool winner(int i) const;
  bool loser(int i) const;
  void updateMedals(float dt);
  void compressMedals();
  void giveAllMedals();
  void toWaiting(int k, bool snap);
  void toLiftRows(bool snap);
  void toFans(bool snap);
  void toPhoto();
  void setLift(float target, float rate) {
    liftTarget_ = target;
    liftRate_ = rate;
  }
  Vector2 waitingSlot(int k) const;
  Vector2 liftSlot(int k) const;
  float rnd();

  bool started_ = false;
  CeremonyCast cast_;
  CeremonyStep step_ = CeremonyStep::Done;
  float stepTime_ = 0.0f, time_ = 0.0f;
  uint32_t rng_ = 1;
  std::array<match::Body, render::kSceneCast> bodies_{};
  std::array<Actor, render::kSceneCast> actors_{};
  std::array<bool, render::kSceneCast> medal_{};
  match::BallState ball_{};
  bool ballShown_ = true;
  Vector3 tunnel_{0.0f, 0.0f, -44.0f};
  // the champions' ultras (where their flares burn) and the point of the
  // pitch in front of them; the way from the pitch to them
  std::array<Vector3, 2> fans_{};
  std::array<Vector2, 2> fanFront_{};
  std::array<Vector2, 2> fanDir_{};
  // the bowl: the top of the stands' roofs and half their extent (the
  // blimp's shot frames the stage and the fireworks over the far roof)
  float bowlRoof_ = 30.0f;
  Vector2 bowlHalf_{80.0f, 60.0f};
  Vector2 huddle_{0.0f, 0.0f};  // where the champions celebrate
  Vector2 whistleAt_{0.0f, 0.0f};
  int captain_ = -1;
  int focusLoser_ = -1;  // the one of the beaten side the camera shows
  std::vector<int> procession_;  // the medals: staff, players, the captain last
  std::array<int, render::kSceneCast> queueAt_{};  // place in the procession (-1 none)
  std::array<uint8_t, render::kSceneCast> medalPhase_{};  // 0 on the way, 1 at the authority, 2 done
  std::array<float, render::kSceneCast> medalTime_{};
  int atSpot_ = -1;  // at the authority now
  bool compressed_ = false;
  float captainDone_ = -1.0f;  // stepTime_ the captain got his medal
  // the trophy
  int holder_ = -1;
  float grab_ = 0.0f;   // 0 on the plinth .. 1 in the hands
  float heldFor_ = 0.0f;
  float lift_ = 0.0f, liftTarget_ = 0.0f, liftRate_ = 1.0f;
  float liftPump_ = 0.0f;  // (the lap and the stadium shot: the trophy up and down)
  bool podium_ = false;
  float confetti_ = -1.0f, fireworks_ = -1.0f, flares_ = -1.0f, paper_ = -1.0f;
  float flash_ = 0.0f;
  bool bothEnds_ = false;
  int shotId_ = -1;  // the camera shot on screen (a new one: a cut)
  float orbit_ = 0.0f;
  // the crowd: one-shot reactions due
  bool roared_ = false;
  float gripX_ = 0.2f;
};

}  // namespace rsf::matchday
