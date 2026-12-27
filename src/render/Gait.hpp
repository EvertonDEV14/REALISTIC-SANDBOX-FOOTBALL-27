#pragma once
#include <array>

#include "raylib.h"

namespace rsf::match {
struct Body;
}

namespace rsf::render::gait {

// Walking and running of a 1.80 m footballer. The numbers are typical values
// of gait studies (step length and cadence against speed, the share of the
// stride a foot spends on the ground, the rise of the swinging foot).
// Speeds in m/s and lengths in metres of the 1.80 m figure; a taller or
// shorter player moves like the 1.80 m one at speed / heightScale.
float stepLength(float speed);   // one step: from one foot landing to the other foot landing
float duty(float speed);         // share of a stride a foot is on the ground (walking > 0.5, running < 0.5)
float runAmount(float speed);    // 0 walking .. 1 running (style of the legs, arms and trunk)
float swingHeight(float speed);  // highest rise of the ankle while the foot swings forward

// Ankle above the ground point of a foot (`at`, where the ankle is when the
// foot lies flat) rolled by `pitch` (+ heel up, turning on the tip of the
// boot; - toes up, turning on the heel), heading `yaw` (as Body::facing).
// Metres of the world for a figure scaled by `scale`.
Vector3 rollAnkle(Vector2 at, float yaw, float pitch, float scale);

// The pitch of that foot, `pitch` if the ankle lets it: it bends only so far,
// and with the shin leaning further than that over the foot, the hip (`hip`,
// world) low or well ahead of it, the heel comes up.
float heelUp(Vector3 hip, Vector2 at, float yaw, float pitch, float scale);

// Something that has a weight and is given a way to go, picture by picture.
// Where that way jumps, or changes its speed at once (he is knocked, stops
// dead, turns about), it goes on as it was going and comes over to the new one
// in a moment; else it is where it is told to be.
struct Follows {
  Vector3 way{}, goes{};     // the way last given, and how fast it goes along it
  Vector3 off{}, offGoes{};  // how far off it is, and how fast that changes
  int seen = 0;              // pictures it has been told (2: enough to know how it was going)
};

// One foot. `at` and `yaw` stay fixed in the world while it is on the ground,
// so it cannot slide; in the air it goes from where it left the ground to
// where it will land, predicted from the body's motion every frame.
struct Foot {
  bool planted = true;
  Vector2 at{0.0f, 0.0f};      // ground point (world XZ)
  float yaw = 0.0f;            // heading of the foot (world)
  Vector3 liftAnkle{};         // ankle when it left the ground (world)
  Vector3 liftHip{};           // the hip of its leg then
  float liftYaw = 0.0f;
  float liftPitch = 0.0f;
  float air = 0.0f;            // how long it has been in the air (s) ...
  float through = 0.0f;        // ... and how much of its way it has done (0..1)
  bool rests = false;          // it left from standing still (the first step)
  // how much the leg swings from the hip, against the foot going across the
  // ground (0..1; < 0: it has just left)
  float swings = -1.0f;
  Vector3 ankleNow{};          // ankle this frame (world)
  float pitchNow = 0.0f;
  // Standing: on its way to its place by a short step (0..1; 0: it stands)
  // of this length, from here (world).
  float shift = 0.0f, shiftFar = 0.0f;
  Vector2 shiftFrom{0.0f, 0.0f};
  float shiftYaw = 0.0f;
  // the landing spot, fixed once the foot is over it and only comes down
  bool landFixed = false;
  bool landSet = false;  // `landAt` chosen since it lifted
  Vector2 landAt{0.0f, 0.0f};
  // Handed over by an action (resume): how much longer it takes to come down
  // at the soonest (s); how much it is pitched off the way the gait has it,
  // and turned further from the way of the body than a foot stays (it goes
  // over to that).
  float needs = 0.0f;
  float pitchOff = 0.0f, yawOff = 0.0f;
  Follows follows;  // (the ankle in the air, world)
};

struct State {
  bool init = false;
  bool stepping = false;       // walking/running/turning (else standing)
  float phase = 0.0f;          // strides; the left foot lands at whole numbers, the right one half a stride later
  std::array<Foot, 2> feet{};  // 0 left, 1 right
  Vector2 lastPos{0.0f, 0.0f};
  float lastFacing = 0.0f;
  float pelvis = 0.0f;         // height of the pelvis against the upright stance (figure metres)
  float level = -1.0f;         // the same without the wave of the step (-1: to be found from the pelvis)
  float rising = 0.0f;         // how fast that goes up (figure metres a second)
  Vector2 way{0.0f, 0.0f};     // the way he was last going (a unit vector; stepping)
  float shape = 0.0f;          // the speed his stride is shaped for: the one he has, but it does not jump
  float back = 0.0f;           // how much of it backwards (0..1) ...
  float along = 1.0f;          // ... and along the feet, not across them (0..1), as the feet roll to it
  float hips = 0.0f;           // Options::hips of the last frame
};

// What changes the stance of a figure (from its role and what it does).
struct Options {
  float width = 0.0f;       // feet further apart (figure metres), e.g. the keeper's ready stance
  float crouch = 0.0f;      // pelvis lower (figure metres)
  float stepScale = 1.0f;   // shorter steps (dribbling)
  // How the body speeds up, brakes or turns (world XZ, m/s^2). The feet push
  // the other way: they come down behind him when he drives off, ahead of
  // him when he brakes, outside when he turns, in line with the lean of the
  // body; and they land where he will be, going faster or slower by then.
  Vector2 accel{0.0f, 0.0f};
  // How far the pelvis sinks over the foot that takes the weight running,
  // against what the flight before it asks for: more for a heavy body.
  float sink = 1.0f;
  // How far the hips are turned from the facing towards the way he goes
  // (rad, + to his left): the legs go, and the feet land and point, by them.
  float hips = 0.0f;
  // The lean of the body to the side (rad, + to his left): into a turn the
  // hip outside it is the higher one, and that leg has less to spare.
  float roll = 0.0f;
  // How the pelvis turns (rad, + to his left) and lists (+ to his right)
  // through a stride: the cosine and sine of its phase, and of three times the
  // phase (motion::Stride). The hips are where the legs begin.
  std::array<float, 4> turns{}, lists{};
  // How high the hips go up and down running, against most people.
  float bounce = 1.0f;
};

// The legs this frame.
struct Plan {
  std::array<Vector3, 2> ankle{};  // world
  std::array<float, 2> yaw{};      // world heading of each foot
  std::array<float, 2> pitch{};    // + heel up / toes down
  std::array<bool, 2> planted{};
  std::array<float, 2> stance{};   // 0..1 through the time on the ground (planted feet)
  std::array<float, 2> swing{};    // 0..1 through the swing (feet in the air; 1 for a foot that is down)
  // how firmly the pitch of each foot is kept: 1 near the ground, less in the
  // middle of the swing, where the foot just follows the shin, its ankle at
  // `hangs` (rad, + toes down)
  std::array<float, 2> hold{}, hangs{0.2f, 0.2f};
  // how much the leg stands over its foot, the knee over the toes, pointing
  // where they do: 1 on the ground; in the swing it lets go little by little
  // (0: the leg hangs from the hip)
  std::array<float, 2> stands{1.0f, 1.0f};
  // lowest the sole of a swinging foot may come to the ground (figure
  // metres; < 0 for a planted foot)
  std::array<float, 2> clear{};
  // a foot in the air: how long until it comes down (s), and how it is then:
  // its ankle (world), heading and pitch
  std::array<float, 2> landsIn{};
  std::array<Vector3, 2> lands{};
  std::array<float, 2> landYaw{}, landPitch{};
  float pelvis = 0.0f;             // pelvis height against the upright stance (figure metres)
  float run = 0.0f;                // 0 walking .. 1 running
  float speed = 0.0f;              // the speed the stride is shaped for (figure m/s)
  bool stepping = false;
};

// What his stride goes by in the frame that comes: the speed it is shaped for
// (figure m/s) and the way he goes (a unit vector). They are what he has, but
// a knock that stops him or sends him off does not change them at once, nor
// does the way turn about while he hardly moves. (Put somewhere else, for a
// restart, he starts afresh there.)
float shapeNext(const State& s, const match::Body& b, float scale, float dt);
Vector2 wayNext(const State& s, const match::Body& b, float dt);

// Advances the gait of a body by `dt` and returns where the feet go. `scale`
// is the figure's height scale (1 = 1.80 m).
Plan update(State& s, const match::Body& b, float scale, float dt, const Options& opt);

// The feet as an action (a kick, a tackle) leaves them: one on the ground, as
// far through its time there as the body has gone past it; the other one in
// the air, on its way to its next step. The gait goes on from there.
struct Handed {
  int planted = 0;  // the one on the ground (0 left, 1 right) ...
  Vector2 at{};     // ... its ground point, heading (world) and pitch
  float yaw = 0.0f, pitch = 0.0f;
  Vector3 ankle{};  // the other one: its ankle and heading (world) ...
  float ankleYaw = 0.0f;
  float needs = 0.15f;  // ... and how long it takes to come down at the soonest (s), however quick the pace
};
void resume(State& s, const match::Body& b, float scale, const Handed& feet);

// Where the feet of a figure standing still at `pos` facing `facing` are:
// ground points and headings (world; 0 left, 1 right).
struct Stance {
  std::array<Vector2, 2> at{};
  std::array<float, 2> yaw{};
};
Stance stance(Vector2 pos, float facing, float scale);

// The figure stands on both feet where `feet` has them (up from the ground,
// say): the gait goes on from there.
void stand(State& s, const match::Body& b, float scale, const Stance& feet);

}  // namespace rsf::render::gait
