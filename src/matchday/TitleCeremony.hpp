#pragma once
// The title ceremony after the final whistle of the match that decides a
// title (official Etapa 3, item 5.3), in the 3D scene of the match: the
// referee's whistle, the champions' joy and the beaten side's sorrow, the
// champions' fans, the podium, the medals (the captain last), the captain
// at the trophy (he takes it off its pedestal, kisses it, shows it to both
// sides and puts it down again), a moment's suspense with everybody crouched
// round him, the lift with jets of sparks and confetti in the champions'
// colours, the stadium from above with fireworks, the lap to the fans and
// the team photo on the podium. Then the champion's screen.
//
// Like MatchIntro it drives its own bodies (taken from the match at the
// whistle) and the camera; the scene draws them, the podium, the trophy and
// the effects (render::CeremonyRenderer), the HUD its captions. The steps
// and the cameras are in TitleCeremony.cpp; the medals, the trophy in the
// captain's hands and what everybody looks at in TrophyDelivery.cpp; the
// places on the stage in CeremonyPlaces.hpp.
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

#include "match/MatchPlayer.hpp"
#include "render/Ceremony.hpp"
#include "render/DepthOfField.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "render/TrophyModel.hpp"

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
  Trophy,       // 8 the captain walks to the trophy, takes it, kisses it, shows it and puts it down
  Suspense,     // 9 his hands on its base, everybody crouched round him: a moment's wait
  Lift,         // 10-11 the lift, everybody cheering; the jets, confetti in the champions' colours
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
  std::array<std::string, render::kScenePlayers> names{};  // as the captions write them
  std::string homeName, awayName, competition;
  render::TrophyHandling trophy;  // how the competition's trophy is held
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
  // The captain at the trophy, seconds since his hands went to it: until
  // they are on it, until he has kissed it, until he has shown it to both
  // sides, until it stands on the pedestal again.
  static constexpr float kReached = 0.6f, kKissed = 2.15f, kShown = 4.6f, kDelivered = 5.5f;
  static constexpr float kSuspense = 3.0f;  // the length of that step
  // The beat of the jumps after the lift: the first one, one every.
  static constexpr float kBeat0 = 0.3f, kBeat = 1.2f;
  // The ceremony from the bodies of the match at the whistle (players and
  // officials, as the session filled them).
  void start(const render::SceneFrame& atWhistle, const CeremonyCast& cast, const render::StadiumModel& stadium);
  void update(float dt, render::CrowdMoodTracker& crowd);
  void next();  // on to the next step
  void skip();  // to the end
  void jumpTo(CeremonyStep s);  // (the tour)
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
  // the captain is at the trophy, his hands on it, and for how long (s)
  bool trophyHeld() const { return holder_ >= 0; }
  float trophyHeldFor() const { return holder_ >= 0 ? heldFor_ : 0.0f; }
  // how high he has it: 0 on the pedestal or in front of him .. 1 overhead
  float trophyLift() const;
  // his lips on it (0..1)
  float trophyKiss() const { return hold().bow; }
  // where a figure of the ceremony is (scene index) and whether it is on show
  bool visible(int i) const { return i >= 0 && i < render::kSceneCast && actors_[static_cast<size_t>(i)].on; }
  Vector2 position(int i) const { return bodies_[static_cast<size_t>(std::clamp(i, 0, render::kSceneCast - 1))].pos; }
  const match::Body& body(int i) const { return bodies_[static_cast<size_t>(std::clamp(i, 0, render::kSceneCast - 1))]; }

  void fillFrame(render::SceneFrame& f) const;
  void driveCamera(render::MatchCamera& cam, float dt);
  // The lens of the shot on screen: what is in focus in the shots of the
  // medals and the trophy (off in the others).
  render::DofParams dof() const;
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
    match::Gesture due = match::Gesture::Count;  // the next gesture, whatever the mood (Count: by the mood)
    float dueFor = 0.0f;                         // how long it lasts
    Vector2 lookAt{0.0f, 0.0f};
    int partner = -1;      // the one he runs into the arms of (match::hug)
  };

  void enter(CeremonyStep s);
  void advanceStep();
  void move(int i, float dt);
  Vector2 steerClear(int i, Vector2 want, float left) const;
  void spreadOut();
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
  void toRow(int k, bool snap);  // from the medal to his place behind the trophy
  void closeRow(float farther);  // the front row round the captain (at once from farther than that)
  void captainToTrophy(bool fromMedal);
  void captainHolds(Vector2 where);
  void onStageOnly(bool others);
  void toFans(bool snap);
  void toPhoto();
  void afterwards(int i, match::Gesture g, float dur, float wait);
  // The champions together: who goes where and into whose arms, and the
  // side it is filmed from.
  void gather();
  Vector2 joyLens(float angle, float t) const;
  void openArms();     // the two of a pair near each other: into each other's arms
  void letGo(int i);   // out of them, both
  void stepBack(int i);
  // The first moments happen wherever the match ended: the side to film
  // them from is chosen at the cut, with nobody in front of the lens.
  std::vector<Vector2> bystanders(const std::function<bool(int)>& counts) const;
  struct Side {
    float angle = 0.0f;  // round the subject (radians, 0 = +x)
    float drift = 0.0f;  // which way the lens drifts from there (-1, 1)
    int blocked = 0;     // how many still stand in the way
  };
  Side openSide(Vector2 now, Vector2 subject, float facing, const std::vector<Vector2>& people, std::initializer_list<float> angles,
                float near, float far, float drift) const;
  void filmSorrow();
  int others() const { return static_cast<int>(procession_.size()) - (captain_ >= 0 ? 1 : 0); }
  // The trophy and the captain's hands on it, by the step and its time, in
  // his frame: x forward, y up from the floor under him, z to his left (m).
  struct Hold {
    Vector3 foot{};             // of the trophy
    Vector2 grip{0.2f, 0.4f};   // half the width between his hands, their height on it
    Vector3 hands{};            // the middle between them
    float tilt = 0.0f;          // its top towards him (radians)
    float bow = 0.0f;           // his lips on it (0..1)
    float knees = 0.0f;         // how far they give under it (0..1)
    float grab = 0.0f;          // 0 standing on the pedestal .. 1 held
  };
  Hold hold() const;
  // What everybody looks at (CeremonyFrame::gaze).
  void fillGaze(render::CeremonyFrame& c) const;
  Vector3 faceOf(int i) const;
  Vector3 trophyMiddle() const;
  float rnd();

  bool started_ = false;
  CeremonyCast cast_;
  CeremonyStep step_ = CeremonyStep::Done;
  float stepTime_ = 0.0f, time_ = 0.0f;
  uint32_t rng_ = 1;
  std::array<match::Body, render::kSceneCast> bodies_{};
  std::array<Actor, render::kSceneCast> actors_{};
  std::array<bool, render::kSceneCast> medal_{};
  std::array<uint16_t, render::kSceneCast> placed_{};  // (CeremonyFrame::placed)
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
  Side side_;  // the shot of the whistle, or of the sorrow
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
  float heldFor_ = 0.0f;
  float cheer_ = 0.0f;  // since he started to lift it: the beat of the cheering
  bool podium_ = false;
  float confetti_ = -1.0f, jets_ = -1.0f, fireworks_ = -1.0f, flares_ = -1.0f, paper_ = -1.0f;
  float flash_ = 0.0f;
  bool bothEnds_ = false;
  int shotId_ = -1;  // the camera shot on screen (a new one: a cut)
  float orbit_ = 0.0f;
  float focus_ = 0.0f, blur_ = 0.0f, sharp_ = 1.0f, ramp_ = 8.0f;  // its lens (DofParams)
  float joy_ = 0.85f;  // of the champions' fans, easing (CrowdMoodTracker::hold)
  // the crowd: one-shot reactions due
  bool roared_ = false;
};

}  // namespace rsf::matchday
