#include "matchday/MatchScreen.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "app/App.hpp"
#include "audio/MatchAudio.hpp"
#include "celebration/ChampionScreen.hpp"
#include "controls/Bindings.hpp"
#include "core/Log.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Icons.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "matchday/CameraDirector.hpp"
#include "matchday/Cinematics.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/MatchHud.hpp"
#include "matchday/MatchIntro.hpp"
#include "matchday/TitleCeremony.hpp"
#include "matchday/MatchOutcome.hpp"
#include "matchday/MatchSession.hpp"
#include "matchday/TacticsDialog.hpp"
#include "matchday/ViewOptions.hpp"
#include "match/BallHold.hpp"
#include "match/MatchAccess.hpp"
#include "menus/ControlsScreen.hpp"
#include "menus/MainMenuScreen.hpp"
#include "raymath.h"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

using matchday::CameraDirector;
using matchday::CinematicDirector;
using matchday::CinematicPrefs;
using matchday::CineView;
using matchday::Handback;
using matchday::SceneKind;
using matchday::cinematicLevelFromKey;
using matchday::CameraInputs;
using matchday::IntroStage;
using matchday::MatchBundle;
using matchday::MatchHud;
using matchday::MatchIntro;
using matchday::MatchSession;
using matchday::CeremonyCast;
using matchday::CeremonyStep;
using matchday::TitleCeremony;
using matchday::ceremonyStepKey;
using matchday::kCeremonySteps;
using match::Phase;
using match::RestartKind;
using Clock = std::chrono::steady_clock;

float msSince(Clock::time_point t0) { return std::chrono::duration<float, std::milli>(Clock::now() - t0).count(); }

matchday::CinematicPrefs cinematicPrefs(const Settings& s) {
  matchday::CinematicPrefs p;
  p.scenes = matchday::cinematicLevelFromKey(s.cinematics);
  p.replays = matchday::replayLevelFromKey(s.replays);
  p.extended = matchday::extendedLevelFromKey(s.extendedScenes);
  return p;
}

render::CameraPrefs cameraPrefs(const Settings& s) {
  return render::CameraPrefs{s.cameraStyle, s.cameraHeight, s.cameraZoom, s.cameraSpeed};
}

// The players of a match for the scenes of a final: who is on the pitch, on
// which side, the captains.
CeremonyCast castOf(const match::Match& m) {
  CeremonyCast cast;
  for (int i = 0; i < render::kScenePlayers && i < static_cast<int>(m.players.size()); ++i) {
    const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
    const size_t k = static_cast<size_t>(i);
    cast.onPitch[k] = p.active;
    cast.team[k] = m.teamOf(i);
    cast.captainRank[k] = p.info.captainRank;
    cast.rating[k] = p.info.overall();
    cast.keeper[k] = p.keeper;
    cast.names[k] = p.info.shortName.empty() ? p.info.name : p.info.shortName;
  }
  return cast;
}

// ---------------------------------------------------------------------------
// Dialogs of the pause menu
// ---------------------------------------------------------------------------

// Every command of the match with its keys (read-only; remapped in
// Configurações > Controles).
class CommandsDialog : public Dialog {
 public:
  bool frame(App& app) override {
    Ui& u = ui();
    Rectangle c = drawDialogFrame(1300, 900, "Comandos da partida", Icon::Keyboard, theme::lime);
    const controls::ControlMap& map = app.settings().bindings;
    const auto& table = controls::commandTable();
    int rows = (static_cast<int>(table.size()) + 1) / 2;
    float colW = (c.width - 40) / 2, rowH = std::min(52.0f, (c.height - 90) / static_cast<float>(rows));
    for (size_t i = 0; i < table.size(); ++i) {
      const controls::CmdInfo& ci = table[i];
      int col = static_cast<int>(i) / rows, row = static_cast<int>(i) % rows;
      Rectangle r{c.x + col * (colW + 40), c.y + row * rowH, colW, rowH - 6};
      if (row % 2 == 0) draw::rounded(r, 6, theme::rowAlt);
      drawTextBox(ci.label, {r.x + 14, r.y, r.width * 0.55f, r.height}, ts(Face::BodyMedium, 22, theme::text), HAlign::Left,
                  VAlign::Middle, 15);
      std::string keys = controls::bindingLabel(map.get(ci.cmd, 0));
      std::string alt = controls::bindingLabel(map.get(ci.cmd, 1));
      if (map.get(ci.cmd, 0).empty()) keys = "—";
      if (!map.get(ci.cmd, 1).empty()) keys += "  /  " + alt;
      drawTextBox(keys, {r.x + r.width * 0.55f, r.y, r.width * 0.45f - 14, r.height}, ts(Face::Heading, 22, theme::limeText),
                  HAlign::Right, VAlign::Middle, 14);
    }
    drawTextBox("Esc sempre abre a pausa. As teclas também podem ser trocadas em Configurações > Controles.",
                {c.x, c.y + c.height - 60, c.width - 600, 60}, ts(Face::Body, 21, theme::textSoft), HAlign::Left, VAlign::Middle, 15);
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    widgets::ButtonOpts edit;
    edit.icon = Icon::Keyboard;
    bool done = widgets::button(wid("cmd.done"), {c.x + c.width - 260, c.y + c.height - 60, 260, 60}, "Fechar", bo);
    if (widgets::button(wid("cmd.edit"), {c.x + c.width - 560, c.y + c.height - 60, 280, 60}, "Trocar teclas", edit)) {
      app.push(makeControlsScreen());  // the match stays paused underneath
      done = true;
    }
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      done = true;
    }
    return !done;
  }
};

// Camera and HUD options applied live (saved with the settings).
class ViewOptionsDialog : public Dialog {
 public:
  bool frame(App& app) override {
    Ui& u = ui();
    Rectangle c = drawDialogFrame(1300, 860, "Câmera e HUD", Icon::Gear, theme::lime);
    if (matchday::viewOptions(app.settings(), {c.x, c.y, c.width, c.height - 76})) changed_ = true;
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bool done = widgets::button(wid("vo.done"), {c.x + c.width - 260, c.y + c.height - 60, 260, 60}, "Concluir", bo);
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      done = true;
    }
    if (done && changed_) app.saveSettings();
    return !done;
  }

 private:
  bool changed_ = false;
};

// ---------------------------------------------------------------------------
// The match screen
// ---------------------------------------------------------------------------
enum class Stage { Loading, Intro, Play, HalfTime, FullTime, Ceremony, Failed };

class MatchScreen : public Screen {
 public:
  explicit MatchScreen(std::shared_ptr<MatchSetup> setup) : setup_(std::move(setup)) {}
  ~MatchScreen() override {
    audio_.shutdown();
    scene_.shutdown();
    if (menuAudio_) menuAudio_->setMenuSuspended(false);
  }

  const char* name() const override { return "match"; }
  Backdrop backdrop() const override { return world() ? Backdrop::None : Backdrop::Calm; }

  void onEnter(App& app) override {
    menuAudio_ = &app.audio();
    app.audio().previewClose();
    app.audio().setMenuSuspended(true);
    audio_.suspend(false);
  }
  void onLeave(App&) override { audio_.suspend(true); }

  void update(App& app, float dt) override;
  void drawWorld(App& app) override;
  void frame(App& app) override;
  bool command(std::string_view c);
  bool commandImpl(std::string_view c);
  bool query(std::string_view what) const {
    if (what == "sub-card") return hud_.subCardActive();
    if (what == "sub-card-open") return hud_.subCardActive() && !hud_.goalCardActive() && hud_.subCardAge() >= 1.4f;
    // the cinematic scenes (the screenshot tour): "cine:<shot>" the shot on
    // screen ("cine:goal-crowd@1.5": for at least 1.5 s), the logo of the
    // replays' transition, a replay past its first camera, no scene at all
    std::string_view at;
    float after = 0.0f;
    if (size_t k = what.find('@'); k != std::string_view::npos) {
      at = what.substr(k + 1);
      what = what.substr(0, k);
      after = std::strtof(std::string(at).c_str(), nullptr);
    }
    if (what.substr(0, 5) == "cine:")
      return what.substr(5) == matchday::cineShotKey(cine_.view().shot) && cine_.shotTime() >= after;
    if (what == "cine-logo")
      return cine_.view().wipe > 0.97f && (cine_.scene() == SceneKind::GoalReplay || cine_.scene() == SceneKind::FoulReplay);
    if (what == "cine-replay-seg1") return cine_.replaySegment() >= 1 && cine_.shotTime() >= after;
    if (what == "cine-idle") return !cine_.active();
    // the title ceremony: "ceremony:<step>" its step on screen ("ceremony:medals@6":
    // for at least 6 s), "ceremony-medal:<n>" at least n medals handed out
    if (what.substr(0, 9) == "ceremony:")
      return stage_ == Stage::Ceremony && what.substr(9) == ceremonyStepKey(ceremony_.step()) && ceremony_.stepTime() >= after;
    if (what.substr(0, 15) == "ceremony-medal:")
      return stage_ == Stage::Ceremony && ceremony_.medalsGiven() >= std::atoi(std::string(what.substr(15)).c_str());
    if (what == "ceremony-done") return ceremony_.done();
    if (what == "ceremony-captain-medal") return stage_ == Stage::Ceremony && ceremony_.hasMedal(ceremony_.captain());
    if (what == "ceremony-trophy-held") return stage_ == Stage::Ceremony && ceremony_.trophyHeld() && ceremony_.trophyHeldFor() >= after;
    // the walk-out: "intro-walk@t" t seconds into it, "intro-trophy@t" into
    // the scene of the trophy (a final), "intro-row@t" after that scene (the
    // files opening to both sides of the trophy), "intro-lineup" the cards
    const float scene = intro_.stageTime() - intro_.trophySceneAt();
    if (what == "intro-walk") return stage_ == Stage::Intro && intro_.stage() == IntroStage::WalkOut && intro_.stageTime() >= after;
    if (what == "intro-trophy") return stage_ == Stage::Intro && intro_.trophyShot() && scene >= after;
    if (what == "intro-row")
      return stage_ == Stage::Intro && intro_.stage() == IntroStage::WalkOut && intro_.trophyOnShow() &&
             scene >= MatchIntro::kTrophyScene + after;
    if (what == "intro-lineup")
      return stage_ == Stage::Intro && (intro_.stage() == IntroStage::LineupHome || intro_.stage() == IntroStage::LineupAway) &&
             intro_.stageTime() >= after;
    if (!session_) return false;
    if (what == "phase-play") return session_->match().phase() == Phase::Play;
    // the main camera on the match, no scene or special shot
    if (what == "camera-main") return !cine_.active() && director_.shot() == matchday::CameraShot::Play;
    // the ball in the hands of whoever takes the restart, up at his chest
    if (what == "ball-in-hands") {
      const match::RestartState& r = session_->match().restart;
      if (r.taker < 0) return false;
      const match::Body& b = session_->match().players[static_cast<size_t>(r.taker)].body;
      return b.holdingBall && match::hold::ballPoint(b, false).y > 0.9f;
    }
    if (what == "penalty-ring") return session_->human().penaltyRingLive();
    // the player brought down by "knock-down": "down-fall@t" t seconds into
    // his fall, "down-getup@t" into getting up
    if ((what == "down-fall" || what == "down-getup") && tourDown_ >= 0) {
      const match::Body& b = session_->match().players[static_cast<size_t>(tourDown_)].body;
      return b.act == (what == "down-fall" ? match::Act::Fall : match::Act::GetUp) && b.actTime >= after;
    }
    return false;
  }

 private:
  bool world() const { return scene_.ready() && stage_ != Stage::Loading && stage_ != Stage::Failed; }
  void load(App& app);
  void startPlay();
  void updatePlay(App& app, float dt);
  void syncFigures(App& app, const match::Match& m);
  void updateCamera(float dt);
  controls::AimInfo aimInfo() const;
  void drawLoading(App& app);
  void drawPause(App& app);
  void drawDiagnostics(App& app);
  void leaveMatch(App& app);
  // A competition's match (a career): its result goes back once, at the end
  // or when the match is left (the rest then simulated).
  void reportResult(bool abandoned);
  bool reported_ = false;
  // The title the result decides (MatchContext::titleOf, at the final
  // whistle): its champion's screen, and the hub told it was shown.
  void celebrateTitle(App& app);
  // The 3D ceremony of the title (item 5.3), from the final whistle, when
  // the scene has the podium and the trophy (SceneSetup::ceremony).
  void startCeremony();
  void updateCeremony(App& app, float dt);
  TitleCeremony ceremony_;
  std::optional<TitleDecision> title_;
  bool titleAsked_ = false;
  bool titleCelebrated_ = false;
  // the team whose tactics the player changes (the home side when the
  // computer plays both)
  int tacticsTeam() const { return std::max(0, session_->match().config().humanTeam); }
  // The match's events to everything that shows or plays them; `crowd`: also
  // to the stands (the session gives them its own steps' events itself).
  void deliverEvents(const std::vector<match::MatchEvent>& events, bool crowd);
  void measurePerformance(App& app, float dt, bool live);

  std::shared_ptr<MatchSetup> setup_;
  Stage stage_ = Stage::Loading;
  int loadFrames_ = 0;
  std::string failure_;
  MatchBundle bundle_;
  std::unique_ptr<MatchSession> session_;
  render::MatchScene scene_;
  render::MatchCamera cam_;
  render::SceneFrame frame_{};
  MatchIntro intro_;
  MatchHud hud_;
  MatchAudio audio_;
  AudioManager* menuAudio_ = nullptr;
  bool paused_ = false;
  bool openViewOptions_ = false;  // tour: open the Câmera e HUD dialog on the next frame
  int openTactics_ = -1;          // tour: open the tactics dialog on the next frame, this slot chosen
  std::string tourTactics_;       // tour: "hold" (a player dragged on the tactics board) or "drop"
  Vector2 tourDragAt_{0, 0};      // ... where (shape coordinates)
  int tourSlot_ = -1;             // tour: the slot the tactics commands work on
  // tour: the run that ends in the penalty ("foul-penalty"): the player's
  // forward going into the box with the ball, the defender after him, since
  // when (match time)
  struct TourRun {
    int victim = -1, offender = -1;
    float since = -1.0f;
  } tourRun_;
  float tourFoulSince_ = -1.0f;  // tour: waiting for a duel to give a foul in, since when (match time)
  // tour: the player brought down by contact in open play ("knock-down"),
  // and when (match time)
  int tourDown_ = -1;
  float tourDownAt_ = -1.0f;
  bool diagnostics_ = false;
  bool snapCamera_ = true;
  bool kickoffWhistled_ = false;
  // players wearing the goalkeeper's kit (the starting keepers, and an outfield
  // player who goes in goal when his keeper is sent off)
  std::array<bool, render::kScenePlayers> keeperDressed_{};
  size_t subsShown_ = 0;  // substitutions whose player already has his own figure
  // shots of the match camera: the main one, corners and penalties (item 10)
  CameraDirector director_;
  // the cinematic scenes of the stoppages and the replays (Etapa 3)
  CinematicDirector cine_;
  Vector2 lastMouse_{-1.0f, -1.0f};  // the pointer last frame (AimInfo::pointerMoved)
  bool penaltyCam_ = false;  // a penalty shot is on screen (aim at its goal, penalty HUD)
  int penaltyDir_ = 1;
  float time_ = 0.0f;
  float frameMs_ = 16.7f, simMs_ = 0.0f, renderMs_ = 0.0f, loadSeconds_ = 0.0f;
  float worstFrameMs_ = 0.0f;
  // Frame rate of live play, measured once per match for the automatic
  // quality fallback (see measurePerformance).
  float perfWarmup_ = 0.0f;
  double perfTime_ = 0.0, perfFrames_ = 0.0;
  bool perfDone_ = false;
  std::vector<std::string> warnings_;
  std::vector<render::CrowdReaction> reactions_;
};

void MatchScreen::load(App& app) {
  auto t0 = Clock::now();
  const Settings& prefs = app.settings();
  bundle_ = matchday::buildMatch(app.db(), *setup_, prefs, app.paths());
  for (const std::string& n : matchday::applyEquipment(bundle_, app.equipment(), app.paths())) warnings_.push_back(n);
  matchday::applySystemSounds(bundle_, app.media());
  std::string warning;
  if (!scene_.init(bundle_.scene, &warning)) {
    failure_ = warning.empty() ? "Não foi possível preparar a cena 3D da partida neste computador." : warning;
    stage_ = Stage::Failed;
    log::error("Cena da partida não iniciada: %s", failure_.c_str());
    return;
  }
  if (!warning.empty()) warnings_.push_back(warning);
  session_ = std::make_unique<MatchSession>(bundle_.config);
  for (size_t i = 0; i < keeperDressed_.size(); ++i)
    keeperDressed_[i] = bundle_.scene.players[i].role == render::FigureRole::Keeper;
  hud_.init(bundle_, app.db());

  MatchAudioSetup as;
  as.homeChant = pathFromUtf8(bundle_.sounds.homeChant);
  as.awayChant = pathFromUtf8(bundle_.sounds.awayChant);
  as.homeGoal = pathFromUtf8(bundle_.sounds.homeGoal);
  as.awayGoal = pathFromUtf8(bundle_.sounds.awayGoal);
  as.homeAnthem = pathFromUtf8(bundle_.sounds.homeAnthem);
  as.stadiumAmbience = pathFromUtf8(bundle_.sounds.stadiumAmbience);
  as.whistle = pathFromUtf8(bundle_.sounds.whistle);
  as.goalEffect = pathFromUtf8(bundle_.sounds.goalEffect);
  as.cacheDir = app.paths().saves / "cache";
  as.fill = bundle_.scene.crowd.fill;
  as.awayShare = 0.06f + 0.12f * bundle_.scene.crowd.awayFill;
  float front = scene_.stadium().standFront();
  as.awaySector = Vector3{52.5f + front + 6.0f, 5.0f, 3.0f};
  audio_.init(as, &warnings_);

  cam_.setPrefs(cameraPrefs(prefs));
  cine_.setPrefs(cinematicPrefs(prefs));
  // a final or a match that may decide a title: all of its moments matter
  // for the extended scenes, its walk-out shown whole (item 6.5)
  const bool bigMatch = setup_->context.finalShow.on || setup_->context.finalShow.titleAtStake;
  cine_.setup(scene_.stadium().standVolumes(), static_cast<uint32_t>(bundle_.config.seed ^ (bundle_.config.seed >> 32)), bigMatch);
  diagnostics_ = prefs.diagnostics;
  float secs = introSecondsFor(prefs, bigMatch);
  if (secs > 0.0f) {
    intro_.start(secs, scene_.stadium().tunnelMouth(), front, static_cast<uint32_t>(bundle_.config.seed));
    // a final: the walk-out of a decision (items 5.1 and 5.2), drawn by the
    // ceremony's effects (built for finals only)
    const FinalShow& fs = setup_->context.finalShow;
    if (fs.on && scene_.ceremony().ready()) {
      matchday::IntroFinal fin;
      fin.on = true;
      fin.trophy = fs.trophyOnShow;
      fin.trophyHeight = scene_.ceremony().trophyHeight();
      const CeremonyCast cast = castOf(session_->match());
      for (int t = 0; t < 2; ++t) fin.captain[static_cast<size_t>(t)] = std::max(0, matchday::captainOf(cast, t) - t * match::kPlayersPerTeam);
      const render::CrowdSide* sides[2] = {&bundle_.scene.crowd.home, &bundle_.scene.crowd.away};
      for (int k = 0; k < 2; ++k) {
        fin.fans[static_cast<size_t>(2 * k)] = Color{sides[k]->colorA.r, sides[k]->colorA.g, sides[k]->colorA.b, 255};
        fin.fans[static_cast<size_t>(2 * k + 1)] = Color{sides[k]->colorB.r, sides[k]->colorB.g, sides[k]->colorB.b, 255};
      }
      intro_.setFinal(fin);
    }
    stage_ = Stage::Intro;
    audio_.setAnthem(true);
  } else {
    startPlay();
  }
  for (const std::string& w : warnings_) app.toast(w, ToastKind::Warning);
  loadSeconds_ = msSince(t0) / 1000.0f;
  log::info("Partida preparada em %.2f s (qualidade %s, escala %.2f). %s", loadSeconds_, render::qualityLabel(bundle_.quality),
            bundle_.renderScale, bundle_.qualityNote.c_str());
}

void MatchScreen::startPlay() {
  stage_ = Stage::Play;
  frame_.ceremony = render::CeremonyFrame{};  // (the walk-out of a final: the smoke, the paper and the trophy go)
  audio_.setAnthem(false);
  audio_.setPresentation(0.0f);
  hud_.clearMessages();
  snapCamera_ = true;
}

controls::AimInfo MatchScreen::aimInfo() const {
  controls::AimInfo a;
  const Camera3D& c = cam_.camera();
  a.cameraYaw = cam_.yaw();
  Ray ray = GetScreenToWorldRay(GetMousePosition(), c);
  if (std::fabs(ray.direction.y) > 1e-4f) {
    float t = -ray.position.y / ray.direction.y;
    if (t > 0.0f) {
      a.ground = Vector2{ray.position.x + ray.direction.x * t, ray.position.z + ray.direction.z * t};
      a.groundValid = true;
    }
  }
  const match::Match& m = session_->match();
  float gx;
  if (penaltyCam_) gx = static_cast<float>(penaltyDir_) * 52.5f;
  else gx = m.oppGoal(std::max(0, m.config().humanTeam)).x;
  if (std::fabs(ray.direction.x) > 1e-4f) {
    float t = (gx - ray.position.x) / ray.direction.x;
    if (t > 0.0f) {
      a.goalPlane = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
      a.goalValid = true;
    }
  }
  return a;
}

void MatchScreen::updateCamera(float dt) {
  match::Match& m = session_->match();
  // a scene of the presentation has the camera while it is on screen; when
  // it ends the match camera comes back (eased, or a cut after a transition)
  const float aspect = static_cast<float>(GetScreenWidth()) / static_cast<float>(std::max(1, GetScreenHeight()));
  cine_.update(m, session_->replay(), frame_, cam_, paused_ ? 0.0f : dt, aspect);
  switch (cine_.takeHandback()) {
    case Handback::Smooth:
      director_.reset();
      cam_.smoothNextChange(1.2f);
      break;
    case Handback::Cut:
      director_.reset();
      snapCamera_ = true;
      break;
    default: break;
  }
  if (cine_.view().camera) {
    penaltyCam_ = false;
    return;
  }
  // the main camera, or the corner and penalty cameras with their states
  // (preparation, the kick, the ball, the outcome, back to play)
  CameraInputs in;
  in.ball = session_->ballPosition();
  in.ballVel = session_->ballVelocity();
  int focus = m.config().humanTeam >= 0 ? m.controlled() : m.owner;
  in.focus = focus >= 0 ? session_->playerBody(focus).pos : m.ballGround();
  in.hasFocus = focus >= 0;
  in.taker = m.restart.taker >= 0 ? session_->playerBody(m.restart.taker).pos : m.restart.spot;
  in.aspect = static_cast<float>(GetScreenWidth()) / static_cast<float>(std::max(1, GetScreenHeight()));
  director_.update(m, cam_, in, dt);
  penaltyCam_ = director_.penaltyView();
  penaltyDir_ = director_.penaltyDir();
  if (snapCamera_) {
    cam_.snap();
    snapCamera_ = false;
  }
}

void MatchScreen::update(App& app, float dt) {
  if (stage_ == Stage::Loading) {
    if (++loadFrames_ >= 3) load(app);  // the loading card is on screen first
    return;
  }
  if (stage_ == Stage::Failed || !session_) return;
  auto t0 = Clock::now();
  // dt is capped at 0.1 s for the simulation; timing uses the real frame time
  // so slow machines are not shown (or measured) faster than they are.
  const float realDt = GetFrameTime();
  frameMs_ = frameMs_ * 0.92f + realDt * 1000.0f * 0.08f;
  worstFrameMs_ = std::max(worstFrameMs_ * 0.995f, realDt * 1000.0f);
  time_ += dt;
  Settings& prefs = app.settings();
  audio_.setVolumes(MatchVolumes{prefs.masterVolume, prefs.musicVolume, prefs.effectsVolume, prefs.ambienceVolume, prefs.crowdVolume,
                                 prefs.muteWhenUnfocused && !IsWindowFocused()});
  cam_.setPrefs(cameraPrefs(prefs));
  if (IsKeyPressed(KEY_F3)) diagnostics_ = !diagnostics_;
  const controls::ControlMap& map = prefs.bindings;
  bool dialog = app.hasDialog();

  if (stage_ == Stage::Ceremony) {
    updateCeremony(app, dt);
    simMs_ = msSince(t0);
    if (stage_ == Stage::Ceremony) return;
  }
  if (stage_ == Stage::Intro) {
    bool skip = !dialog && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ESCAPE) ||
                            IsMouseButtonPressed(MOUSE_BUTTON_LEFT));
    if (skip) {
      intro_.skip();
      app.input().consumeAll();
    }
    intro_.update(dt);
    if (intro_.done()) {
      startPlay();
    } else {
      float pres = intro_.stage() == IntroStage::WalkOut ? 1.0f : intro_.stage() == IntroStage::Stadium ? 0.6f : 0.8f;
      audio_.setPresentation(pres);
      session_->frame(dt, false, map, controls::AimInfo{}, false);
      session_->fillFrame(frame_, time_);
      frame_.controlled = -1;
      frame_.passTarget = -1;
      frame_.showAim = false;
      intro_.fillFrame(frame_);
      intro_.driveCamera(cam_, dt);
      audio_.setListener(cam_.camera());
      reactions_ = session_->crowd().takeReactions();
      audio_.update(dt, session_->crowd(), reactions_);
      scene_.update(frame_, session_->crowd().mood(), dt);
      simMs_ = msSince(t0);
      return;
    }
  }
  updatePlay(app, dt);
  simMs_ = msSince(t0);
}

void MatchScreen::syncFigures(App& app, const match::Match& m) {
  // A substitute who comes on gets his own figure (face, build, number,
  // boots). The match records are read rather than the events, so a change
  // made at half-time (with the clock stopped) is shown too.
  for (; subsShown_ < m.stats.subs.size(); ++subsShown_) {
    int i = m.stats.subs[subsShown_].player;
    if (i < 0 || i >= render::kScenePlayers || i >= static_cast<int>(m.players.size())) continue;
    const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
    const match::TeamSheet& sheet = bundle_.config.teams[static_cast<size_t>(m.teamOf(i))];
    render::SceneFigure f = matchday::figureFor(p.info, p.keeper ? sheet.keeperKit : sheet.kit, p.keeper);
    bool missing = false;
    f.boots = matchday::bootsFor(f.look, app.equipment(), app.paths(), &missing);
    if (missing) log::warn("Modelo de chuteira de %s não encontrado; usando a chuteira padrão.", p.info.name.c_str());
    bundle_.scene.players[static_cast<size_t>(i)] = f;
    scene_.setPlayerFigure(i, f);
    keeperDressed_[static_cast<size_t>(i)] = p.keeper;
  }
  // A player who takes over in goal puts on the keeper's kit and gloves, and
  // takes them off when a goalkeeper comes on in his place.
  for (int i = 0; i < render::kScenePlayers && i < static_cast<int>(m.players.size()); ++i) {
    const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
    if (!p.active || p.keeper == keeperDressed_[static_cast<size_t>(i)]) continue;
    const match::TeamSheet& sheet = bundle_.config.teams[static_cast<size_t>(m.teamOf(i))];
    render::SceneFigure f = bundle_.scene.players[static_cast<size_t>(i)];
    f.kit = p.keeper ? sheet.keeperKit : sheet.kit;
    f.role = p.keeper ? render::FigureRole::Keeper : render::FigureRole::Outfield;
    bundle_.scene.players[static_cast<size_t>(i)] = f;
    scene_.setPlayerFigure(i, f);
    keeperDressed_[static_cast<size_t>(i)] = p.keeper;
  }
}

void MatchScreen::updatePlay(App& app, float dt) {
  Settings& prefs = app.settings();
  const controls::ControlMap& map = prefs.bindings;
  match::Match& m = session_->match();
  bool dialog = app.hasDialog();
  // Esc always pauses, whatever the Pause command is bound to
  if (stage_ == Stage::Play && !dialog && (controls::pressed(map, controls::Cmd::Pause) || IsKeyPressed(KEY_ESCAPE))) {
    paused_ = !paused_;
    app.input().consume(Action::Back);
    app.input().consume(Action::Menu);
  }
  bool live = stage_ == Stage::Play && !paused_ && !dialog;
  if (live && controls::pressed(map, controls::Cmd::ToggleRadar)) prefs.hud.radar = !prefs.hud.radar;
  if (live && controls::pressed(map, controls::Cmd::CameraZoom)) cam_.setZoomToggle(!cam_.zoomToggle());
  // The skip key: the scene on screen (a card only after its first 2.5 s;
  // the match finishes what it showed), otherwise the preparation of a set
  // piece (Match::skipRestartPrep). Nothing else changes.
  if (live && controls::pressed(map, controls::Cmd::SkipScene)) {
    if (cine_.active()) cine_.skip(m);
    else m.skipRestartPrep();
  }
  audio_.setPaused(paused_ || dialog);

  const CineView& cv = cine_.view();
  controls::AimInfo aim = aimInfo();
  // (the pointer moved since the last frame: an aim that follows it goes
  // there; otherwise the keys keep the aim where they put it)
  Vector2 mouse = GetMousePosition();
  aim.pointerMoved = mouse.x != lastMouse_.x || mouse.y != lastMouse_.y;
  lastMouse_ = mouse;
  // the player celebrates his team's goals himself when the scenes follow
  // the scorer (official Etapa 3, item 6.1)
  m.setControlledCelebration(cine_.prefs().scenes != matchday::CinematicLevel::Off);
  // a replay holds the match still (it shows the past); a cinematic shot
  // takes the controls away (they are relative to the camera), unless the
  // scene gives the player somebody to move (the scorer of his goal): then
  // up is where the scene says
  if (cv.control) aim.cameraYaw = cv.controlYaw;
  session_->frame(dt, !paused_ && !dialog && !cv.freeze, map, aim, live && (!cv.camera || cv.control));
  deliverEvents(session_->frameEvents(), false);
  syncFigures(app, m);
  hud_.update(m, paused_ ? 0.0f : dt);

  // referee whistle when the kick-off can be taken
  bool koReady = m.phase() == Phase::Kickoff && m.restart.ready;
  if (koReady && !kickoffWhistled_) audio_.whistle(sfx::MatchShot::WhistleShort);
  kickoffWhistled_ = m.phase() == Phase::Kickoff ? (kickoffWhistled_ || koReady) : false;

  if (stage_ == Stage::Play && m.phase() == Phase::HalfTime && m.phaseTime() > 2.5f) stage_ = Stage::HalfTime;
  // the final whistle: whether the result decides a title (item 5.3), asked
  // once, at once (the ceremony starts from the whistle)
  if (stage_ == Stage::Play && m.phase() == Phase::FullTime && !titleAsked_) {
    titleAsked_ = true;
    if (setup_->context.titleOf) title_ = setup_->context.titleOf(outcomeOf(m, false));
    if (title_) log::info("Título decidido: %s campeão de %s.", title_->info.clubId.c_str(), title_->info.competitionName.c_str());
    // the ceremony from the whistle (the scene ready for it: a final, a
    // league's last matchday); otherwise the champion's screen after it
    if (title_ && scene_.ceremony().ready()) {
      startCeremony();
      return;
    }
  }
  if (stage_ == Stage::Play && m.phase() == Phase::FullTime && m.phaseTime() > 3.0f) {
    stage_ = Stage::FullTime;
    reportResult(false);
    if (title_) celebrateTitle(app);
  }

  session_->setPenaltyAimShown(prefs.hud.penaltyAim);  // (hidden, the aim still follows the mouse and the keys)
  session_->fillFrame(frame_, time_);
  // after the ceremony its last picture stays behind the summary
  if (ceremony_.started()) {
    ceremony_.fillFrame(frame_);
    ceremony_.driveCamera(cam_, dt);
  } else {
    updateCamera(dt);
  }
  audio_.setListener(cam_.camera());
  reactions_ = session_->crowd().takeReactions();
  audio_.update(dt, session_->crowd(), reactions_);
  if (cine_.view().replay) cine_.fillReplay(frame_);  // the moment the replay shows
  if (!prefs.hud.passIndicator) frame_.passTarget = -1;
  if (paused_ || stage_ != Stage::Play) frame_.showAim = frame_.freeKickAim = false;
  if (cine_.view().camera) {
    // no ring under the controlled player, no aim, in a cinematic shot
    frame_.controlled = frame_.passTarget = -1;
    frame_.showAim = frame_.freeKickAim = frame_.penaltyRing = frame_.penaltyAim = false;
    frame_.aimPathCount = 0;
  }
  // the people on it move by the time of the picture: slowed down in a
  // replay, still while the match is held (a dialog, a transition)
  const float sceneDt = paused_ || dialog ? 0.0f : dt * cine_.view().pace;
  scene_.showMoment(cine_.replayCut(), sceneDt,
                    [this](float before, render::SceneFrame& f) { return cine_.fillReplay(f, before); });
  scene_.update(frame_, session_->crowd().mood(), sceneDt);
  measurePerformance(app, GetFrameTime(), live);  // real frame time, not the capped dt
}

// With the automatic level, 30 s of live play are timed (after a warm-up):
// if the average stays clearly below the target frame rate, the next matches
// on this video card use one level less (Configurações > Gráficos shows the
// limit and removes it). The running match keeps its scene.
void MatchScreen::measurePerformance(App& app, float dt, bool live) {
  if (perfDone_ || !bundle_.autoQuality) return;
  if (!live || !IsWindowFocused() || IsWindowMinimized() || dt <= 0.0f || dt > 0.5f) return;
  perfWarmup_ += dt;
  if (perfWarmup_ < 8.0f) return;
  perfTime_ += dt;
  perfFrames_ += 1.0;
  if (perfTime_ < 30.0) return;
  perfDone_ = true;
  Settings& prefs = app.settings();
  float avgMs = static_cast<float>(perfTime_ * 1000.0 / perfFrames_);
  float target = prefs.fpsLimit > 0 ? static_cast<float>(std::min(prefs.fpsLimit, 60)) : 60.0f;
  if (prefs.vsync) {
    int hz = GetMonitorRefreshRate(GetCurrentMonitor());
    if (hz > 0) target = std::min(target, static_cast<float>(hz));
  }
  float fps = 1000.0f / avgMs;
  render::Quality next = render::refineWithFrameTime(bundle_.quality, avgMs, target);
  log::info("Desempenho medido: %.1f FPS de média (meta %.0f) com qualidade %s", fps, target, render::qualityLabel(bundle_.quality));
  if (next >= bundle_.quality || prefs.quality != "auto") return;
  prefs.autoQualityCap = render::qualityKey(next);
  prefs.autoQualityFps = fps;
  prefs.autoQualityGpu = bundle_.gpuRenderer;
  app.saveSettings();
  app.toast(str::fmt("Partida a %.0f FPS (meta %.0f): a qualidade automática será %s nas próximas partidas.", fps, target,
                     render::qualityLabel(next)),
            ToastKind::Warning);
}

void MatchScreen::drawWorld(App& app) {
  if (!world()) return;
  auto t0 = Clock::now();
  (void)app;
  float scale = std::clamp(bundle_.renderScale, 0.5f, 1.0f);
  float aspect = static_cast<float>(GetRenderWidth()) / static_cast<float>(std::max(1, GetRenderHeight()));
  const CineView& cv = cine_.view();
  render::DofParams lens;
  if (stage_ == Stage::Intro) lens = intro_.dof();
  else if (stage_ == Stage::Ceremony) lens = ceremony_.dof();
  else if (cv.camera) lens = cv.dof;
  const render::DofParams* dof = lens.on ? &lens : nullptr;
  scene_.render(cam_.camera(), frame_, session_->crowd().mood(), cam_.visibleSections(aspect, scene_.stadium().standVolumes()), scale,
                dof);
  renderMs_ = renderMs_ * 0.9f + msSince(t0) * 0.1f;
}

void MatchScreen::drawLoading(App& app) {
  const Database& db = app.db();
  const Club* home = db.club(setup_->home.clubId);
  const Club* away = db.club(setup_->away.clubId);
  Rectangle r{(canvas::kWidth - 1000) * 0.5f, 330, 1000, 380};
  draw::shadow(r, 14, 30, Color{0, 0, 0, 160});
  draw::rounded(r, 14, theme::panel);
  draw::rect({r.x, r.y, r.width, 8}, theme::lime);
  if (home) drawClubCrest(*home, {r.x + 90, r.y + 70, 170, 170});
  if (away) drawClubCrest(*away, {r.x + r.width - 260, r.y + 70, 170, 170});
  drawTextBox("x", {r.x, r.y + 110, r.width, 90}, ts(Face::Display, 80, theme::limeText), HAlign::Center);
  drawTextBox("PREPARANDO A PARTIDA", {r.x, r.y + 262, r.width, 50}, ts(Face::Display, 42, theme::text), HAlign::Center);
  drawTextBox("Montando o estádio, a torcida e os sons do jogo...", {r.x, r.y + 312, r.width, 34}, ts(Face::Body, 24, theme::textSoft),
              HAlign::Center);
  float t = app.time();
  for (int i = 0; i < 3; ++i) {
    float a = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(t * 5.0f - static_cast<float>(i) * 0.9f));
    draw::circle({canvas::kWidth * 0.5f - 30 + i * 30.0f, r.y + 236}, 7, theme::withAlpha(theme::lime, a));
  }
}

void MatchScreen::drawDiagnostics(App& app) {
  const render::SceneStats& st = scene_.stats();
  const render::QualityProfile& qp = scene_.profile();
  std::vector<std::string> lines = {
      str::fmt("%d FPS  |  quadro %.1f ms (pior %.1f)  |  lógica %.2f ms  |  cena %.2f ms", GetFPS(), frameMs_, worstFrameMs_, simMs_,
               renderMs_),
      str::fmt("Qualidade %s  |  cena %dx%d  |  janela %dx%d", render::qualityLabel(bundle_.quality), st.renderWidth, st.renderHeight,
               GetScreenWidth(), GetScreenHeight()),
      str::fmt("Triângulos %zu  |  nas sombras %zu  |  pessoas em campo: %d de perto (%.0f px ou mais), %d médias, %d leves (abaixo de %.0f px)",
               st.triangles, st.shadowTriangles, st.figures[render::kLodFull], qp.figureFullAbovePx, st.figures[render::kLodMiddle],
               st.figures[render::kLodLight], qp.figureLightBelowPx),
      st.instancedCrowd
          ? str::fmt("Torcedores %zu instanciados: %zu perto, %zu médios, %zu longe (desenhados)  |  bandeiras %zu", st.spectators,
                     st.spectatorsByLevel[0], st.spectatorsByLevel[1], st.spectatorsByLevel[2], st.flags)
          : str::fmt("Torcedores %zu (malha única, sem instâncias)  |  bandeiras %zu", st.spectators, st.flags),
      str::fmt("Sombras: %d luz(es), mapa %d, a cada %d quadro(s)  |  rede %s", st.shadowLights, qp.shadowMapSize, qp.shadowEvery,
               qp.clothSim ? "dinâmica" : "estática"),
      audio_.describe(),
      str::fmt("Simulação %.0f s reais  |  carregamento %.2f s  |  %s", session_->simSeconds(), loadSeconds_,
               st.degradedShaders ? "shaders simplificados" : "shaders completos"),
  };
  if (!bundle_.qualityNote.empty()) lines.push_back(bundle_.qualityNote);
  float h = 16 + lines.size() * 30.0f;
  Rectangle r{30, canvas::kHeight - h - 316, 1040, h};  // above the restart hint and the radar
  draw::rounded(r, 8, Color{0, 0, 0, 185});
  for (size_t i = 0; i < lines.size(); ++i)
    drawTextBox(lines[i], {r.x + 14, r.y + 8 + i * 30.0f, r.width - 28, 30}, ts(Face::BodyMedium, 20, i == 0 ? theme::lime : theme::textSoft),
                HAlign::Left, VAlign::Middle, 13);
  (void)app;
}

void MatchScreen::leaveMatch(App& app) {
  if (setup_->context.active()) {
    app.confirm("Sair da partida",
                "A partida será encerrada e o restante será simulado a partir do placar atual. O resultado conta na carreira.",
                "Sair e simular", [this, &app] {
                  reportResult(true);
                  app.popUntil(setup_->context.hubScreen);
                }, true);
    return;
  }
  app.confirm("Sair da partida", "A partida será encerrada e o resultado não será registrado.", "Sair", [&app] { app.pop(); }, true);
}

void MatchScreen::reportResult(bool abandoned) {
  if (reported_ || !setup_->context.onFinished || !session_) return;
  reported_ = true;
  MatchOutcome o = outcomeOf(session_->match(), abandoned && stage_ != Stage::FullTime);
  if (o.abandoned && (stage_ == Stage::Intro || stage_ == Stage::Loading)) o.minute = 0;  // left before the kick-off
  setup_->context.onFinished(o);
}

void MatchScreen::startCeremony() {
  const match::Match& m = session_->match();
  CeremonyCast cast = castOf(m);
  cast.champion = std::clamp(title_->side, 0, 1);
  cast.homeName = bundle_.names[0];
  cast.awayName = bundle_.names[1];
  cast.competition = title_->info.competitionName;
  const MatchOutcome o = outcomeOf(m, false);
  cast.homeGoals = o.homeGoals;
  cast.awayGoals = o.awayGoals;
  cast.decidedBy = title_->decidedBy;
  // the confetti and the smoke in the champions' colours (the kit they wear)
  const Kit& kit = bundle_.config.teams[static_cast<size_t>(cast.champion)].kit;
  Rgb a = kit.primary, b = kit.secondary;
  if (colorDistance(a, b) < 40.0f) b = a.isLight() ? Rgb{24, 26, 34} : Rgb{245, 245, 245};
  cast.primary = Color{a.r, a.g, a.b, 255};
  cast.secondary = Color{b.r, b.g, b.b, 255};
  cast.seed = static_cast<uint32_t>(bundle_.config.seed ^ (bundle_.config.seed >> 29));
  session_->fillFrame(frame_, time_);
  cast.trophy = scene_.ceremony().trophyHandling();
  ceremony_.start(frame_, cast, scene_.stadium());
  stage_ = Stage::Ceremony;
  paused_ = false;
  hud_.clearMessages();
  reportResult(false);
  log::info("Cerimônia do título: %d medalhas, capitão no slot %d.", ceremony_.medalsDue(), ceremony_.captain());
}

void MatchScreen::updateCeremony(App& app, float dt) {
  const controls::ControlMap& map = app.settings().bindings;
  const bool dialog = app.hasDialog();
  // Espaço / clique: the next moment; Enter / Esc: to the end
  const bool all = !dialog && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_ESCAPE));
  const bool step = !dialog && (IsKeyPressed(KEY_SPACE) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT));
  if (all) ceremony_.skip();
  else if (step) ceremony_.next();
  if (all || step) app.input().consumeAll();
  audio_.setPaused(dialog);
  session_->frame(dt, false, map, controls::AimInfo{}, false);
  deliverEvents(session_->frameEvents(), false);
  ceremony_.update(dialog ? 0.0f : dt, session_->crowd());
  if (ceremony_.done()) {
    // the champion's screen; the summary of the match behind it
    stage_ = Stage::FullTime;
    celebrateTitle(app);
    return;
  }
  const CeremonyStep cs = ceremony_.step();
  audio_.setPresentation(cs >= CeremonyStep::Lift && cs <= CeremonyStep::Lap ? 1.0f : 0.75f);
  session_->fillFrame(frame_, time_);
  ceremony_.fillFrame(frame_);
  ceremony_.driveCamera(cam_, dt);
  audio_.setListener(cam_.camera());
  reactions_ = session_->crowd().takeReactions();
  audio_.update(dt, session_->crowd(), reactions_);
  scene_.update(frame_, session_->crowd().mood(), dialog ? 0.0f : dt);
}

void MatchScreen::celebrateTitle(App& app) {
  if (!title_ || titleCelebrated_) return;
  titleCelebrated_ = true;
  app.push(makeChampionScreen(title_->info));
  if (setup_->context.onTitleCelebrated) setup_->context.onTitleCelebrated();
}

void MatchScreen::drawPause(App& app) {
  if (openViewOptions_) {
    openViewOptions_ = false;
    app.openDialog(std::make_unique<ViewOptionsDialog>());
  }
  if (openTactics_ >= 0) {
    auto d = std::make_unique<matchday::TacticsDialog>(session_->match(), tacticsTeam());
    d->select(openTactics_);
    openTactics_ = -1;
    app.openDialog(std::move(d));
  }
  draw::rect(canvas::visibleArea(), Color{2, 4, 12, 150});
  Rectangle r{(canvas::kWidth - 560) * 0.5f, 210, 560, 684};
  draw::shadow(r, 14, 30, Color{0, 0, 0, 180});
  draw::rounded(r, 14, theme::panelSolid);
  draw::rect({r.x, r.y, r.width, 8}, theme::lime);
  drawTextBox("PAUSA", {r.x, r.y + 26, r.width, 60}, ts(Face::Display, 54, theme::text), HAlign::Center);
  const match::Match& m = session_->match();
  drawTextBox(str::fmt("%s %d  x  %d %s", bundle_.shortNames[0].c_str(), m.teams[0].score, m.teams[1].score, bundle_.shortNames[1].c_str()),
              {r.x, r.y + 88, r.width, 36}, ts(Face::Heading, 28, theme::textSoft), HAlign::Center);
  struct Item {
    const char* label;
    Icon icon;
  };
  const Item items[] = {{"Continuar", Icon::Play},
                        {"Tática e substituições", Icon::Formation},
                        {"Comandos", Icon::Keyboard},
                        {"Câmera e HUD", Icon::Gear},
                        {"Reiniciar partida", Icon::Refresh},
                        {"Sair da partida", Icon::Power}};
  constexpr int kItems = static_cast<int>(sizeof(items) / sizeof(items[0]));
  int chosen = -1;
  for (int i = 0; i < kItems; ++i) {
    widgets::ButtonOpts bo;
    bo.style = i == 0 ? widgets::Style::Primary : widgets::Style::Secondary;
    bo.icon = items[i].icon;
    WidgetId id = wid("pause.item", i);
    if (i == 0) ui().setDefaultFocus(id);
    if (widgets::button(id, {r.x + 60, r.y + 150 + i * 84.0f, r.width - 120, 68}, items[i].label, bo)) chosen = i;
  }
  Ui& u = ui();
  if (chosen < 0 && u.interactive() && u.in().pressed(Action::Back)) {
    u.in().consume(Action::Back);
    chosen = 0;
  }
  switch (chosen) {
    case 0: paused_ = false; break;
    case 1: app.openDialog(matchday::makeTacticsDialog(session_->match(), tacticsTeam())); break;
    case 2: app.openDialog(std::make_unique<CommandsDialog>()); break;
    case 3: app.openDialog(std::make_unique<ViewOptionsDialog>()); break;
    case 4: {
      auto setup = setup_;
      app.confirm("Reiniciar partida", "A partida começará de novo, do apito inicial.", "Reiniciar",
                  [&app, setup] { app.replace(makeMatchScreen(setup)); });
      break;
    }
    case 5: leaveMatch(app); break;
    default: break;
  }
}

void MatchScreen::frame(App& app) {
  if (stage_ == Stage::Loading) {
    drawLoading(app);
    return;
  }
  if (stage_ == Stage::Failed) {
    Rectangle c = drawDialogFrame(1000, 460, "Partida indisponível", Icon::Warning, theme::warning);
    drawWrapped(failure_, {c.x, c.y, c.width, 160}, ts(Face::Body, 26, theme::textSoft));
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    if (widgets::button(wid("mf.back"), {c.x + c.width - 260, c.y + c.height - 64, 260, 64}, "Voltar", bo)) app.pop();
    return;
  }
  const match::Match& m = session_->match();
  const Settings& prefs = app.settings();
  if (stage_ == Stage::Intro) {
    hud_.drawIntro(intro_);
    hud_.drawSkipHint("Enter / Espaço / clique: pular apresentação");
  } else if (stage_ == Stage::Ceremony) {
    hud_.drawCeremony(ceremony_);
    hud_.drawSkipHint("Espaço / clique: próximo momento   ·   Enter / Esc: pular a cerimônia");
  } else if (stage_ == Stage::Play) {
    const CineView& cv = cine_.view();
    // a replay hides the whole match HUD, the scoreboard too (it goes and
    // comes back while the transition covers the screen); a scene keeps the
    // scoreboard and its cards
    matchday::HudMode hudMode = matchday::HudMode::Live;
    if (cv.replay) hudMode = matchday::HudMode::Replay;
    else if (cine_.active() && (cv.camera || cv.wipe > 0.0f)) hudMode = matchday::HudMode::Scene;
    if (cine_.active()) hud_.drawCinematicBars(cv);
    hud_.draw(m, session_->human(), prefs.bindings, cam_.camera(), prefs.hud, penaltyCam_, hudMode);
    const controls::Binding& skipKey = prefs.bindings.get(controls::Cmd::SkipScene, 0);
    if (cine_.active()) {
      // the scene's bars, tag and transition, and its skip key (and the key
      // of what the player does in it: the shot key celebrates his goal)
      const controls::Binding& doKey = prefs.bindings.get(controls::Cmd::Shoot, 0);
      hud_.drawCinematic(cv, paused_ || skipKey.empty() ? std::string() : controls::bindingLabel(skipKey),
                         paused_ || doKey.empty() ? std::string() : controls::bindingLabel(doKey));
    } else {
      // a set piece being prepared (the ball fetched, put down, the walk back)
      // can be skipped: the taker is then at his mark
      const match::PrepStage st = m.restart.stage;
      bool preparing = m.phase() == Phase::Restart && match::preparingStage(st);
      if (preparing && !paused_ && !skipKey.empty())
        hud_.drawSkipHint(("[" + controls::bindingLabel(skipKey) + "] pular a preparação").c_str());
    }
    if (paused_ && !app.hasDialog()) drawPause(app);
    else if (paused_) draw::rect(canvas::visibleArea(), Color{2, 4, 12, 150});
    if (!tourTactics_.empty()) {
      if (auto* d = dynamic_cast<matchday::TacticsDialog*>(app.topDialog())) {
        if (tourTactics_ == "hold") d->holdDrag(tourSlot_, tourDragAt_);
        else d->dropHeld();
      }
      tourTactics_.clear();
    }
  } else {
    bool full = stage_ == Stage::FullTime;
    Rectangle panel = hud_.drawSummary(m, full);
    widgets::ButtonOpts primary;
    primary.style = widgets::Style::Primary;
    widgets::ButtonOpts secondary;
    float by = panel.y + panel.height + 24, bw = 340;
    if (!full) {
      WidgetId go = wid("sum.second");
      ui().setDefaultFocus(go);
      primary.icon = Icon::Play;
      float wGo = panel.width - (250.0f + 220.0f + 270.0f + 16.0f * 3);
      if (widgets::button(go, {panel.x + panel.width - wGo, by, wGo, 68}, "Iniciar 2º tempo", primary)) {
        session_->match().continueAfterBreak();
        hud_.clearMessages();
        stage_ = Stage::Play;
        snapCamera_ = true;
      }
      // four buttons share the width under the summary
      const float gap = 16.0f, wQuit = 250.0f, wCmd = 220.0f, wTac = 270.0f;
      secondary.icon = Icon::Formation;
      if (widgets::button(wid("sum.tactics"), {panel.x + wQuit + wCmd + gap * 2, by, wTac, 68}, "Táticas", secondary))
        app.openDialog(matchday::makeTacticsDialog(session_->match(), tacticsTeam()));
      secondary.icon = Icon::Keyboard;
      if (widgets::button(wid("sum.cmd"), {panel.x + wQuit + gap, by, wCmd, 68}, "Comandos", secondary))
        app.openDialog(std::make_unique<CommandsDialog>());
      secondary.icon = Icon::Power;
      if (widgets::button(wid("sum.quit"), {panel.x, by, wQuit, 68}, "Sair da partida", secondary)) leaveMatch(app);
    } else if (setup_->context.active()) {
      // a career's match: its result is already recorded
      WidgetId go = wid("sum.continue");
      ui().setDefaultFocus(go);
      primary.icon = Icon::ChevronRight;
      if (widgets::button(go, {panel.x + panel.width - bw, by, bw, 68}, "Continuar", primary)) {
        app.popUntil(setup_->context.hubScreen);
        return;
      }
    } else {
      WidgetId again = wid("sum.again");
      ui().setDefaultFocus(again);
      primary.icon = Icon::Refresh;
      if (widgets::button(again, {panel.x + panel.width - bw, by, bw, 68}, "Jogar novamente", primary)) {
        app.replace(makeMatchScreen(setup_));
        return;
      }
      secondary.icon = Icon::ArrowLeft;
      if (widgets::button(wid("sum.pre"), {panel.x + panel.width - bw * 2 - 20, by, bw, 68}, "Voltar ao pré-jogo", secondary)) {
        app.pop();
        return;
      }
      secondary.icon = Icon::Home;
      if (widgets::button(wid("sum.menu"), {panel.x, by, bw, 68}, "Menu principal", secondary)) {
        app.resetTo(makeMainMenuScreen());
        return;
      }
    }
  }
  if (diagnostics_) drawDiagnostics(app);
}

void MatchScreen::deliverEvents(const std::vector<match::MatchEvent>& events, bool crowd) {
  match::Match& m = session_->match();
  for (const match::MatchEvent& e : events) {
    hud_.onEvent(e, m);
    audio_.onEvent(e);
    scene_.onEvent(e);
    if (crowd) session_->crowd().onEvent(e, m);
  }
  cine_.onEvents(events, m);
}

bool MatchScreen::command(std::string_view c) {
  if (!session_) return false;
  match::Match& m = session_->match();
  // what the rules emit for a command (a goal, a foul, a whistle) reaches
  // the screen, the sound and the stands as it would in play
  const size_t eventsBefore = m.events.size();
  if (!commandImpl(c)) return false;
  if (m.events.size() > eventsBefore)
    deliverEvents(std::vector<match::MatchEvent>(m.events.begin() + static_cast<std::ptrdiff_t>(eventsBefore), m.events.end()), true);
  return true;
}

bool MatchScreen::commandImpl(std::string_view c) {
  match::Match& m = session_->match();
  if (c == "ceremony-next") {
    if (stage_ == Stage::Ceremony) ceremony_.next();
  } else if (c.substr(0, 12) == "ceremony-to:") {
    // (the tour) straight to a step of the title ceremony
    if (stage_ == Stage::Ceremony)
      for (int k = 0; k < kCeremonySteps; ++k)
        if (c.substr(12) == ceremonyStepKey(static_cast<CeremonyStep>(k))) ceremony_.jumpTo(static_cast<CeremonyStep>(k));
  } else if (c == "skip-intro") {
    if (stage_ == Stage::Intro) {
      intro_.skip();
      startPlay();
    }
  } else if (c == "penalty") {
    int team = std::max(0, m.config().humanTeam);
    float x = static_cast<float>(m.attackDir(team)) * (52.5f - 11.0f);
    match::MatchAccess::startRestart(m, RestartKind::Penalty, team, Vector2{x, 0.0f});
  } else if (c == "corner" || c == "corner-far") {
    // the player's corner on the main camera's side, or the opponents' on the far side
    bool far = c == "corner-far";
    int team = std::max(0, m.config().humanTeam);
    if (far) team = 1 - team;
    float x = static_cast<float>(m.attackDir(team)) * (52.5f - 0.35f);
    match::MatchAccess::startRestart(m, RestartKind::Corner, team, Vector2{x, far ? -(34.0f - 0.35f) : 34.0f - 0.35f});
  } else if (c == "free-kick" || c == "goal-kick") {
    // The opponents restart with the player's man right next to the ball (the
    // cases reported in Etapa 2.5): the restriction zones walk him away
    // before the kick.
    bool fk = c == "free-kick";
    int team = m.config().humanTeam >= 0 ? 1 - m.config().humanTeam : 1;
    float dir = static_cast<float>(m.attackDir(team));
    Vector2 spot = fk ? Vector2{dir * (52.5f - 22.0f), 6.0f} : Vector2{-dir * (52.5f - 5.0f), 5.5f};
    match::MatchAccess::startRestart(m, fk ? RestartKind::FreeKick : RestartKind::GoalKick, team, spot);
    int me = m.controlled();
    if (me >= 0 && m.teamOf(me) != team) {
      m.players[me].body.pos = Vector2{spot.x - dir * 0.9f, spot.y + 0.7f};
      m.players[me].body.vel = Vector2{0.0f, 0.0f};
    }
  } else if (c == "free-kick-mine") {
    // the player's direct free kick 22 m out, the preparation skipped: the
    // taker at his mark, the aim view (camera, trajectory, panel)
    int team = std::max(0, m.config().humanTeam);
    float dir = static_cast<float>(m.attackDir(team));
    match::MatchAccess::startRestart(m, RestartKind::FreeKick, team, Vector2{dir * (52.5f - 22.0f), -5.0f});
    m.skipRestartPrep();
  } else if (c == "aim-goal") {
    // the cursor on the far top corner of the goal being attacked, as seen
    // by the camera now (the free kick and the penalty aim with it)
    int team = std::max(0, m.config().humanTeam);
    float side = m.ballGround().y < 0.0f ? 1.0f : -1.0f;
    Vector3 corner{m.oppGoal(team).x, 1.95f, side * 2.5f};
    Vector2 s = GetWorldToScreen(corner, cam_.camera());
    SetMousePosition(static_cast<int>(s.x), static_cast<int>(s.y));
  } else if (c == "free-kick-spin" || c == "free-kick-shoot") {
    // the free kick being aimed: struck low on the side of the ball the
    // inside of his foot wraps round (it bends across him and rises over the
    // wall), as the keys would move the point of contact; then struck (the
    // run-up first)
    controls::HumanController& hc = session_->human();
    if (hc.freeKickAiming()) {
      int tk = m.restart.taker;
      bool rightFoot = tk < 0 || m.players[static_cast<size_t>(tk)].info.rightFooted();
      if (c == "free-kick-spin") hc.setFreeKickContact(Vector2{rightFoot ? 0.55f : -0.55f, -0.3f});
      if (c == "free-kick-shoot") hc.orderKick(controls::Cmd::Shoot, 0.72f);
    }
  } else if (c == "penalty-stutter" || c == "penalty-shoot") {
    // the player's penalty: the stutter chosen (as its key would), then the
    // shot released with the circle at its smallest (the run-up first)
    controls::HumanController& hc = session_->human();
    if (hc.penaltyTaking()) {
      if (c == "penalty-stutter") hc.setPenaltyStyle(m, match::PenaltyStyle::Stutter);
      if (c == "penalty-shoot" && hc.penaltyRingLive()) {
        hc.setPenaltyRingTime(hc.penaltyRingPeriodNow() * 0.5f);
        hc.orderKick(controls::Cmd::Shoot, 0.75f);
      }
    }
  } else if (c == "goal") {
    // the striker of the player's team (CPU x CPU: the home side) scores
    int team = std::max(0, m.config().humanTeam);
    if (m.phase() == Phase::Play || m.phase() == Phase::Kickoff || m.phase() == Phase::Restart)
      match::MatchAccess::scoreGoal(m, m.first(team) + match::kPlayersPerTeam - 1);
  } else if (c == "goal-strike") {
    // a goal from a real strike (so its replay has one to show): the striker
    // of the player's team shoots into the far corner from 15 m out (once:
    // not again while his shot is on its way, as it can be asked every frame)
    int team = std::max(0, m.config().humanTeam);
    match::MatchAccess::strikeToScore(m, m.first(team) + match::kPlayersPerTeam - 1);
  } else if (c == "goal-strike-cpu") {
    // the same by the other side: the computer's celebration (its scorer;
    // in the extended scene, the player's beaten keeper and defenders)
    int team = m.config().humanTeam >= 0 ? 1 - m.config().humanTeam : 1;
    match::MatchAccess::strikeToScore(m, m.first(team) + match::kPlayersPerTeam - 1);
  } else if (c == "celebrate") {
    // the key of the celebration (the player's goal, his scorer run where he wanted)
    session_->human().celebrate();
  } else if (c == "pause") {
    paused_ = true;
  } else if (c == "tactics" || c == "tactics-zones" || c == "tactics-drop" || c == "tactics-drag" || c == "tactics-sub" ||
             c == "sub-stoppage") {
    // the tactics of the player's team with a central midfielder chosen; he
    // is dragged to the middle of the back line (the zones shown, the
    // formation it would make) and dropped there (his position identified);
    // his place taken forward from the formation's and a role picked; a
    // substitute asked for him; then a stoppage (a throw-in by his
    // touchline) for the change
    int team = tacticsTeam();
    if (c == "tactics" || tourSlot_ < 1) {
      tourSlot_ = 6;
      for (int k = match::kPlayersPerTeam - 1; k >= 1; --k)
        if (m.slotPos(team, k) == Pos::CM && m.playerInSlot(team, k) >= 0) tourSlot_ = k;
    }
    const int slot = tourSlot_;
    int who = m.playerInSlot(team, slot);
    if (c == "tactics") {
      paused_ = true;
      openTactics_ = slot;
    } else if (c == "tactics-zones") {
      tourTactics_ = "hold";
      tourDragAt_ = Vector2{0.50f, 0.21f};
    } else if (c == "tactics-drop") {
      tourTactics_ = "drop";
    } else if (c == "tactics-drag") {
      const match::TeamState& ts = m.teams[static_cast<size_t>(team)];
      Vector2 at = ts.formation ? Vector2{ts.formation->slots[static_cast<size_t>(slot)].x, ts.formation->slots[static_cast<size_t>(slot)].y}
                                : m.slotSpot(team, slot);
      m.moveSlot(team, slot, Vector2{at.x, at.y + 0.14f});
      m.setSlotRole(team, slot, match::PlayerRole::CentralMidfielder);
    } else if (c == "tactics-sub" && who >= 0) {
      const match::TeamState& ts = m.teams[static_cast<size_t>(team)];
      int best = -1, bestRating = -1;
      for (size_t b = 0; b < ts.bench.size(); ++b) {
        if (ts.benchUsed[b] || ts.bench[b].isGoalkeeper()) continue;
        int r = ratingInSlot(ts.bench[b], m.slotPos(team, slot));
        if (r > bestRating) bestRating = r, best = static_cast<int>(b);
      }
      if (best >= 0) m.requestSubstitution(team, who, best);
    } else if (c == "sub-stoppage" && who >= 0) {
      if (m.phase() == Phase::GoalPause) {
        // after a goal the kick-off is the stoppage: the celebration (and its
        // replay) cut short
        cine_.stop(m);
        m.skipCeremony();
      } else if (m.phase() == Phase::Play) {
        Vector2 at = m.players[static_cast<size_t>(who)].body.pos;
        float side = at.y >= 0.0f ? 1.0f : -1.0f;
        Vector2 spot{std::clamp(at.x, -48.0f, 48.0f), side * 34.0f};
        match::MatchAccess::startRestart(m, RestartKind::ThrowIn, 1 - team, spot);
      }
    }
  } else if (c == "foul-card" || c == "foul-red" || c == "foul-clash") {
    // A foul outside the boxes in a duel the match has come to: a yellow card
    // or a red for the player's team (the opponents' free kick: the computer
    // takes it once the scenes are over), or a red for the opponents with the
    // confrontation before it. Called again and again while the ball is in
    // play: the foul comes with the first two opponents side by side at the
    // ball; after some seconds without them, the man nearest the middle
    // brings down an opponent put just in front of him. (The red card's: well
    // inside the pitch, by the line there is no shot of him walking off.)
    const int team = std::max(0, m.config().humanTeam), by = c == "foul-clash" ? 1 - team : team;
    const float now = m.simTime();
    if (m.phase() != Phase::Play) {
      tourFoulSince_ = -1.0f;
    } else {
      if (tourFoulSince_ < 0.0f || now < tourFoulSince_) tourFoulSince_ = now;
      auto fits = [&](int i, bool offender) {
        const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
        return p.active && !p.keeper && (!offender || p.yellows == 0) && std::fabs(p.body.pos.x) < 33.0f &&
               (c != "foul-red" || std::fabs(p.body.pos.y) < 22.0f);
      };
      auto upright = [&](int i) { return m.players[static_cast<size_t>(i)].body.act == match::Act::None; };
      auto at = [&](int i) { return m.players[static_cast<size_t>(i)].body.pos; };
      int off = -1, vic = -1;
      for (int i = m.first(by); i < m.first(by) + match::kPlayersPerTeam && off < 0; ++i)
        for (int j = m.first(1 - by); j < m.first(1 - by) + match::kPlayersPerTeam; ++j)
          if (fits(i, true) && fits(j, false) && upright(i) && upright(j) && match::dist(at(j), m.ballGround()) < 1.6f &&
              match::dist(at(i), at(j)) < 1.3f) {
            off = i, vic = j;
            break;
          }
      if (off < 0 && now - tourFoulSince_ > 10.0f) {
        float best = 1e9f;
        for (int i = m.first(by); i < m.first(by) + match::kPlayersPerTeam; ++i) {
          const float d = std::fabs(at(i).y) + 0.3f * std::fabs(at(i).x);
          if (fits(i, true) && d < best) best = d, off = i;
        }
        best = 1e9f;
        for (int j = m.first(1 - by); j < m.first(1 - by) + match::kPlayersPerTeam && off >= 0; ++j)
          if (fits(j, false) && match::dist(at(j), at(off)) < best) best = match::dist(at(j), at(off)), vic = j;
        if (off >= 0 && vic >= 0) {
          match::Body& vb = m.players[static_cast<size_t>(vic)].body;
          const match::Body& ob = m.players[static_cast<size_t>(off)].body;
          const Vector2 ahead = match::fromAngle(ob.facing);
          vb.pos = match::clampToRect(Vector2{ob.pos.x + ahead.x * 0.9f, ob.pos.y + ahead.y * 0.9f}, 50.0f, 32.0f);
          vb.vel = Vector2{0.0f, 0.0f};
        }
      }
      if (off >= 0 && vic >= 0) {
        match::MatchAccess::foul(m, off, vic, c == "foul-card" ? 0.9f : c == "foul-red" ? 1.3f : 1.45f, true, c == "foul-clash" ? 1 : -1);
        tourFoulSince_ = -1.0f;
      }
    }
  } else if (c == "foul-fk") {
    // the player's forward brought down 21 m out in front of the goal he
    // attacks by the defender nearest him, two of whose teammates stand
    // between them and the goal (not the last man: no card): a free kick to
    // shoot from, presented with the scenes on
    const int team = std::max(0, m.config().humanTeam);
    if (m.phase() == Phase::Play) {
      const float end = static_cast<float>(m.attackDir(team));
      const Vector2 at{end * (52.5f - 21.0f), 3.0f};
      auto nearest = [&](int t) {
        int best = -1;
        float bd = 1e9f;
        for (int k = 0; k < match::kPlayersPerTeam; ++k) {
          int i = m.first(t) + k;
          const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
          if (!p.active || p.keeper) continue;
          float d = match::dist(p.body.pos, at);
          if (d < bd) bd = d, best = i;
        }
        return best;
      };
      const int vic = nearest(team), off = nearest(1 - team);
      if (vic >= 0 && off >= 0) {
        match::Body& vb = m.players[static_cast<size_t>(vic)].body;
        vb.pos = at;
        vb.vel = Vector2{0.0f, 0.0f};
        vb.facing = match::angleOf(Vector2{end, 0.0f});
        match::Body& ob = m.players[static_cast<size_t>(off)].body;
        ob.pos = Vector2{at.x + end * 0.8f, at.y + 0.5f};
        ob.vel = Vector2{0.0f, 0.0f};
        for (int k = 0, placed = 0; k < match::kPlayersPerTeam && placed < 2; ++k) {
          int i = m.first(1 - team) + k;
          match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
          if (!p.active || p.keeper || i == off) continue;
          p.body.pos = Vector2{end * (52.5f - 10.5f), placed == 0 ? -6.0f : 6.0f};
          p.body.vel = Vector2{0.0f, 0.0f};
          ++placed;
        }
        match::MatchAccess::foul(m, off, vic, 0.5f);
      }
    }
  } else if (c == "knock-down") {
    // Physical contact (official Etapa 3, items 8.3, 8.4 and 12): the
    // player's forward running with the ball through the middle, the
    // nearest defender's legs through his from behind at full speed. He goes
    // down by the physics of the fall, lies on the grass and gets up from
    // where it left him; the referee gives the foul (no card), so the game
    // waits for him at the spot, where the main camera looks. Once in a
    // while: the tour asks again every frame until he is down.
    const int team = std::max(0, m.config().humanTeam);
    const float now = m.simTime();
    if (m.phase() == Phase::Play && (tourDownAt_ < 0.0f || now - tourDownAt_ > 8.0f || now < tourDownAt_)) {
      const float end = static_cast<float>(m.attackDir(team));
      const Vector2 at{-end * 6.0f, -8.0f};
      auto nearest = [&](int t) {
        int best = -1;
        float bd = 1e9f;
        for (int k = 0; k < match::kPlayersPerTeam; ++k) {
          int i = m.first(t) + k;
          const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
          if (!p.active || p.keeper) continue;
          float d = match::dist(p.body.pos, at);
          if (d < bd) bd = d, best = i;
        }
        return best;
      };
      const int vic = nearest(team), off = nearest(1 - team);
      if (vic >= 0 && off >= 0) {
        match::Body& vb = m.players[static_cast<size_t>(vic)].body;
        vb.pos = at;
        vb.vel = Vector2{end * 6.0f, 0.0f};
        vb.facing = match::angleOf(Vector2{end, 0.0f});
        vb.act = match::Act::None;
        // (the ball at his feet, knocked on ahead of him as his legs go)
        m.ball = match::BallState{};
        m.ball.pos = Vector3{at.x + end * 0.45f, match::kBallRadius, at.y};
        m.offsideArmed = false;
        match::MatchAccess::giveBall(m, vic, false);
        match::Body& ob = m.players[static_cast<size_t>(off)].body;
        ob.pos = Vector2{at.x - end * 0.7f, at.y};
        ob.vel = Vector2{end * 7.0f, 0.0f};
        ob.facing = vb.facing;
        ob.act = match::Act::None;
        // the defender's legs through his from behind: down he goes (the
        // contact, then the whistle: the foul keeps the contact it was given)
        match::MatchAccess::knock(m, vic, off, 0.10f, 0.9f);
        match::MatchAccess::foul(m, off, vic, 0.5f);
        if (match::fall::knockedDown(vb)) tourDown_ = vic, tourDownAt_ = now;
      }
    }
  } else if (c == "foul-penalty") {
    // A penalty given as in play (official Etapa 3, items 6.2 and 6.5): the
    // player's forward runs at the box with the ball, the nearest defender
    // chases him and, once he is in the box and the defender has caught him,
    // brings him down with a tackle from behind. Two of the defender's
    // teammates stay between them and the goal (no clear chance denied: no
    // card); the referee follows the play. Called again and again while the
    // ball is in play: the first call sets the run up, the next ones give
    // the foul once it can be (the run lasts long enough for the replay of
    // the foul to show only the run, and is set up again if it went wrong).
    const int team = std::max(0, m.config().humanTeam);
    if (m.phase() != Phase::Play) {
      tourRun_ = TourRun{};
    } else {
      const float end = static_cast<float>(m.attackDir(team));
      const float now = m.simTime();
      TourRun& run = tourRun_;
      const bool stale = run.since < 0.0f || now - run.since > 6.0f || now < run.since;
      if (stale) {
        const Vector2 from{end * (52.5f - 27.0f), 4.0f};
        auto nearest = [&](int t, bool forward) {
          int best = -1;
          float bd = 1e9f;
          for (int k = 0; k < match::kPlayersPerTeam; ++k) {
            int i = m.first(t) + k;
            const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
            if (!p.active || p.keeper) continue;
            float d = match::dist(p.body.pos, from) - (forward && p.role == rsf::Pos::ST ? 30.0f : 0.0f);
            if (d < bd) bd = d, best = i;
          }
          return best;
        };
        const int vic = nearest(team, true), off = nearest(1 - team, false);
        if (vic >= 0 && off >= 0) {
          const Vector2 toGoal{end, 0.0f};
          match::MatchPlayer& vp = m.players[static_cast<size_t>(vic)];
          vp.body.pos = from;
          vp.body.vel = Vector2{toGoal.x * 6.0f, 0.0f};
          vp.body.facing = match::angleOf(toGoal);
          vp.body.act = match::Act::None;
          match::MatchPlayer& op = m.players[static_cast<size_t>(off)];
          op.body.pos = Vector2{from.x - end * 3.6f, from.y - 1.2f};
          op.body.vel = Vector2{toGoal.x * 6.5f, 0.0f};
          op.body.facing = match::angleOf(toGoal);
          op.body.act = match::Act::None;
          for (int k = 0, placed = 0; k < match::kPlayersPerTeam && placed < 2; ++k) {
            int i = m.first(1 - team) + k;
            match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
            if (!p.active || p.keeper || i == off) continue;
            p.body.pos = Vector2{end * (52.5f - 6.5f), placed == 0 ? -4.5f : 5.5f};
            p.body.vel = Vector2{0.0f, 0.0f};
            ++placed;
          }
          // the referee up with the play, to the side of the run (close
          // enough to give it and for the defenders to go to him)
          m.officials[0].body.pos = Vector2{end * (52.5f - 25.0f), -9.0f};
          m.officials[0].body.vel = Vector2{end * 5.0f, 0.0f};
          // the ball at his feet, his: the player runs him at the goal
          m.ball = match::BallState{};
          m.ball.pos = Vector3{from.x + end * 0.45f, match::kBallRadius, from.y};
          m.offsideArmed = false;
          match::MatchAccess::giveBall(m, vic, true);
          m.switchTo(vic);
          session_->human().holdMove(toGoal, true, 4.5f);
          run = TourRun{vic, off, now};
        }
      } else {
        const match::MatchPlayer& vp = m.players[static_cast<size_t>(run.victim)];
        const match::MatchPlayer& op = m.players[static_cast<size_t>(run.offender)];
        const bool inBox = match::inPenaltyArea(vp.body.pos, static_cast<int>(end)) &&
                           std::fabs(vp.body.pos.x) < 52.5f - 1.5f;
        const bool caught = match::dist(op.body.pos, vp.body.pos) < 1.5f;
        if (inBox && now - run.since > 2.2f && (caught || now - run.since > 3.2f)) {
          // (the two who stayed back may have come out to meet him: one of
          // them goal side of him again, or it is the last man's foul and a
          // card, shown instead of the protest)
          int behind = 0, back = -1;
          for (int k = 0; k < match::kPlayersPerTeam; ++k) {
            const int i = m.first(1 - team) + k;
            const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
            if (!p.active || p.keeper || i == run.offender) continue;
            if (p.body.pos.x * end > vp.body.pos.x * end) ++behind;
            if (back < 0 || p.body.pos.x * end > m.players[static_cast<size_t>(back)].body.pos.x * end) back = i;
          }
          if (behind == 0 && back >= 0)
            m.players[static_cast<size_t>(back)].body.pos = Vector2{end * (52.5f - 3.0f), vp.body.pos.y > 0.0f ? -7.0f : 7.0f};
          match::MatchAccess::tackleFoul(m, run.offender, run.victim, 0.3f);
          run = TourRun{};
        }
      }
    }
  } else if (c == "miss-decisive") {
    // the player's striker misses the chance of the match from the edge of
    // the box: wide, a goal kick (the decisive miss and its reaction)
    const int team = std::max(0, m.config().humanTeam);
    const int shooter = m.first(team) + match::kPlayersPerTeam - 1;
    const float end = static_cast<float>(m.attackDir(team));
    if ((m.phase() == Phase::Play || m.phase() == Phase::Restart) && m.players[static_cast<size_t>(shooter)].active) {
      match::Body& b = m.players[static_cast<size_t>(shooter)].body;
      b.pos = Vector2{end * (52.5f - 13.0f), 5.0f};
      b.vel = Vector2{0.0f, 0.0f};
      b.facing = match::angleOf(Vector2{end, 0.0f});
      match::MatchAccess::startRestart(m, RestartKind::GoalKick, 1 - team, Vector2{end * (52.5f - 5.0f), 5.5f});
      match::MatchAccess::missCeremony(m, shooter, true);
    }
  } else if (c == "kick-off") {
    // the player's kick-off (or another restart of his) taken with a short
    // pass, as its key would, once it can be
    if ((m.phase() == Phase::Kickoff || m.phase() == Phase::Restart) && m.restart.ready && m.restart.taker >= 0 &&
        m.restart.taker == m.controlled())
      session_->human().orderKick(controls::Cmd::Pass, 0.35f);
  } else if (c == "cine-present-next") {
    cine_.presentNext();
  } else if (c == "cine-off" || c == "cine-essential" || c == "cine-full") {
    // the cinematic scenes as Configurações > Partida would set them (this match only)
    CinematicPrefs p = cine_.prefs();
    p.scenes = cinematicLevelFromKey(std::string(c.substr(5)));
    cine_.setPrefs(p);
  } else if (c == "ext-off" || c == "ext-important" || c == "ext-always") {
    // the extended scenes as Configurações > Partida would set them (this match only)
    CinematicPrefs p = cine_.prefs();
    p.extended = matchday::extendedLevelFromKey(std::string(c.substr(4)));
    cine_.setPrefs(p);
  } else if (c == "cine-skip") {
    // the skip key
    if (cine_.active()) cine_.skip(m);
    else m.skipRestartPrep();
  } else if (c == "cine-stop") {
    cine_.stop(m);
  } else if (c == "view-options") {
    paused_ = true;
    openViewOptions_ = true;
  } else if (c == "resume") {
    paused_ = false;
  } else if (c == "half-time") {
    paused_ = false;
    if (m.half() == 1 && m.phase() != Phase::HalfTime) match::MatchAccess::endHalf(m);
  } else if (c == "full-time") {
    paused_ = false;
    if (m.half() == 1) {
      if (m.phase() != Phase::HalfTime) match::MatchAccess::endHalf(m);
      m.continueAfterBreak();
    }
    stage_ = Stage::Play;
    if (m.phase() != Phase::FullTime) match::MatchAccess::endHalf(m);
  } else {
    return false;
  }
  return true;
}

}  // namespace

bool matchScreenCommand(Screen* s, std::string_view command) {
  auto* ms = dynamic_cast<MatchScreen*>(s);
  return ms && ms->command(command);
}

bool matchScreenQuery(Screen* s, std::string_view what) {
  auto* ms = dynamic_cast<MatchScreen*>(s);
  return ms && ms->query(what);
}

std::unique_ptr<Screen> makeMatchScreen(std::shared_ptr<MatchSetup> setup) { return std::make_unique<MatchScreen>(std::move(setup)); }

}  // namespace rsf
