#pragma once
#include <array>

#include "raylib.h"
#include "render/Gait.hpp"

namespace rsf::match {
struct Body;
}

namespace rsf::render::strike {

// The feet of a kick and of a standing tackle. One carries the body, put
// down beside where the ball will be; the other goes through the ball the
// moment it is struck. Both start from where they are and going as they go,
// and get there by the way that takes the least effort (of all the ways there,
// the one with the least acceleration), so neither is dragged off its way
// from one picture to the next. Once the ball is struck the gait has the
// supporting foot; the other one swings on, up to where the kick takes it,
// and comes down where the gait puts his next step.
//
// "Figure metres" are metres of the 1.80 m figure; headings are as
// Body::facing (+ towards the right).

// A kick: of a ball on the grass or in the air, or of the one a keeper drops
// from his hands (he has it in them until the leg begins to swing).
bool kicks(const match::Body& b);

// --- When --------------------------------------------------------------------

// The match strikes the ball at a step and moves it on in that same step, so
// between the step before and that one, where the renderer draws, the ball
// is already going: the boot (the head) meets it at the step before, and
// that is where the strike is drawn (the ball goes off the boot as it
// moves, with no hold on the ball and no jump of the leg).

// Kick / header: actTime at which the boot (the head) meets the ball, < 0
// before. (A body not from the match, with neither the strike nor an
// estimate of it: the ball was there at the end of the wind-up.)
float struckAt(const match::Body& b);

// Kick / header before the ball is met: seconds until then, from when the
// match expects to strike it while the ball is still coming, else the rest
// of the wind-up.
float strikeIn(const match::Body& b);

// Through a kick or a header: 0..1 the wind-up, timed to end the moment the
// ball is met however long it takes to come (below 0: the ball is still too
// far off for it to have begun), 1..2 the follow-through after it, to the
// end of the act (hold::kFollow after the strike). Through a standing
// tackle: 0..2 over its time, the foot in at 1.
float swingPhase(const match::Body& b);

// The ball struck (the tackle in): the gait goes on from the feet.
bool woundUp(const match::Body& b);

// --- How ---------------------------------------------------------------------

// How a kick swings the leg, by the kind of kick: a pass is put with the
// inside of the foot (turned out, a short back-swing), a shot driven with the
// laces (toes down, the knee over the ball), a lofted ball or a cross struck
// under the ball leaning back, the swing high (a cross carried across).
struct KickStyle {
  float tuck;     // how far the knee folds in the back-swing (the foot comes up so much: figure metres)
  float through;  // height of the ankle at the top of the follow-through
  float turnOut;  // foot turned out from the way of the ball (its inside to the ball)
  float pitch;    // foot pitch at the ball (+ toes down)
  float lean;     // trunk over the ball (+) or leaning back (-)
  float across;   // swing carried across the body
  float speed;    // of the boot at the ball (m/s)
};
KickStyle styleOf(const match::Body& b, bool rightLeg);

// --- The feet ----------------------------------------------------------------

// Something on its way: where it is and how fast it goes.
struct Way {
  float at = 0.0f, rate = 0.0f;
};

// A foot as the action finds it, and how it moves (world).
struct FootNow {
  Vector3 ankle{}, vel{};
  Vector3 hip{}, hipVel{};  // the hip of its leg
  Way hips;                 // the way the pelvis is turned (a heading)
  Way yaw, pitch, turn;     // (`turn`: how far the leg is turned out at the hip)
  float hold = 1.0f, stands = 1.0f;  // (as gait::Plan has them)
  bool planted = false;              // on the grass, where the gait has it:
  Vector2 at{};
};

// Where a foot goes this frame (world), as the legs are solved to it (`keeps`:
// the foot points the way of `yaw`; at 0 its leg is turned by as much as that
// is off the way of the pelvis, and the foot goes with it).
struct Foot {
  Vector3 ankle{};
  float yaw = 0.0f, pitch = 0.0f, hold = 1.0f, clear = -1.0f, stands = 1.0f, keeps = 1.0f;
};

// The moment the ball is met (or the tackle is in): where things are, from
// the body then, in the axes of the world (figure metres).
struct Aim {
  Vector2 body{};            // where the body is then (world)
  Vector2 way{1.0f, 0.0f};   // the ball goes this way (unit vector) ...
  Vector2 left{0.0f, -1.0f};  // ... and this is to the left of it
  float facing = 0.0f, hips = 0.0f;  // the body faces, the pelvis is turned to
  Vector3 ball{};
  Vector3 ankle{};  // of the kicking leg
  float yaw = 0.0f, pitch = 0.0f;
  Vector2 plant{};  // the ground point of the supporting foot
};

// A leg swinging from its hip, as the pelvis has it (the hips of somebody
// still turning to the way of the ball take the leg round with them): how far
// ahead of straight down it is turned, how long it is from the hip to the
// ankle (figure metres), how far to the left it is held.
struct Leg {
  Way turn, length, side;
};

struct State {
  bool on = false;      // a kick (a tackle) has the legs ...
  bool struck = false;  // ... and the ball is on its way: the foot swings on and comes down
  int plant = 0;        // the supporting foot (0 left, 1 right)
  Aim aim;
  float total = 0.0f;  // how long the wind-up takes (s), as it began
  float since = 0.0f;  // how long it has gone on; once struck, how long ago that was
  // the supporting foot: on the grass at `at`, or on a step to there
  bool stepping = false;
  Vector2 at{};
  float yaw = 0.0f;                       // its heading there
  float along = 0.0f, beside = 0.0f;      // where: ahead of the body, to the side of the line of the ball (figure metres)
  float early = 0.0f, stepTime = 0.0f;    // down so long before the ball is met; how long the step takes
  float stepUp = 0.0f, stepHold = 1.0f, stepStands = 1.0f;
  bool stepHops = false;  // (it stood on the grass)
  Way stepX, stepY, stepZ, roll;  // (`roll`: its pitch)
  Way stepTurn;                   // its leg turned out at the hip
  // the kicking leg
  Leg leg, meets;  // as it is; as it meets the ball
  Way turn, pitch;        // the leg turned out at the hip; the foot
  float turnMeets = 0.0f;
  float speed = 0.0f;  // of the boot at the ball (m/s)
  float tuck = 0.0f;   // how much shorter the leg is in the middle of the wind-up
  float hold = 1.0f, stands = 1.0f;  // as it began
  // struck: to the top of the follow-through, and then down
  float after = -1.0f;                            // the time to go on by in the first picture (< 0: all of the frame)
  float upIn = 0.0f, longIn = 0.0f, stay = 0.0f;  // s left until the top, until the leg is long; a tackle's foot stays in
  Vector3 top{};  // the ankle there, from its hip, in the axes of the world (figure metres)
  float topPitch = 0.0f;
};

// The action begins: which leg kicks (the one that has it easier, the
// stronger one if there is not much in it; a free kick or a penalty is always
// taken with that one) and where the other foot goes. `feet`: as the last
// picture had them, `dt` seconds ago (< 0: nothing was drawn before this, the
// feet are as he stands).
void begin(State& s, const match::Body& b, float scale, bool rightFooted, const std::array<FootNow, 2>& feet, float dt);

// Every frame until the ball is struck, before the feet: where it will be met
// now (he slows down, turns, the ball moves).
void look(State& s, const match::Body& b, float scale);

// The supporting foot as it comes down at the end of its step (State::stepping).
// (`hip`, that of its leg then).
Foot landing(const State& s, float scale, Vector3 hip);

// The supporting foot, `dt` further on: `hip` that of its leg (world) and
// `hips` the way the pelvis is turned (a heading) now, `turnThen` how far its
// leg is turned out as it comes down.
Foot support(State& s, const match::Body& b, float scale, float dt, Vector3 hip, float hips, float turnThen);

// The kicking foot, `dt` further on: `hip` that of its leg (world) and
// `hips` the way the pelvis is turned (a heading) now; `hipThen` where the hip
// will be as the ball is met, and `turnThen` how far the leg has to be turned
// out there for the foot to point the way it should.
Foot swing(State& s, const match::Body& b, float scale, float dt, Vector3 hip, float hips, Vector3 hipThen, float turnThen);

// The ball struck since the last picture, `dt` ago (< 0: there was none): the
// gait goes on from the supporting foot.
void hit(State& s, const match::Body& b, float scale, float dt, gait::State& g);

// The kicking foot after that, on to its next step, `dt` further on (`g`: the
// gait's plan of this frame). The foot down again, the action has no legs any
// more (State::on).
Foot comeDown(State& s, const match::Body& b, float scale, float dt, Vector3 hip, float hips, const gait::Plan& g);

}  // namespace rsf::render::strike
