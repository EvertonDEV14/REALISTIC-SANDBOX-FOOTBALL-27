#pragma once
#include <string>

#include "players/Appearance.hpp"
#include "raylib.h"
#include "render/BallModel.hpp"
#include "render/BootModels.hpp"
#include "render/ModelFile.hpp"
#include "render/PlayerModel.hpp"
#include "render/Shaders.hpp"
#include "render/TrophyModel.hpp"
#include "teams/Kit.hpp"

namespace rsf::render {

// Small 3D studio of the editors (balls, boots, imported models, players):
// renders an orbiting view into a texture that the UI then draws. Render
// passes must happen outside the 2D canvas (Screen::drawWorld). Everything
// shown is the same code the match uses (shaders, ball, boots, players).
class PreviewStage {
 public:
  PreviewStage() = default;
  PreviewStage(const PreviewStage&) = delete;
  PreviewStage& operator=(const PreviewStage&) = delete;
  ~PreviewStage() { shutdown(); }

  void shutdown();
  bool ready() const { return ready_; }
  const std::string& failure() const { return failure_; }

  // Opens a pass into a w x h texture with a vertical gradient background.
  // The camera orbits `target` (yaw 0 looks from +Z towards -Z).
  bool begin(int w, int h, Vector3 target, float distance, float yawDeg, float pitchDeg, Color top, Color bottom,
             float fovy = 30.0f);
  void end();
  const Texture2D& texture() const { return rt_.texture; }
  bool hasImage() const { return rt_.id != 0 && drawn_; }

  void drawFloor(float radius, Color c) const;

  // Ball at the origin resting on the floor.
  void setBall(const BallLook& look, std::string* warning);
  void drawBall(float spinDeg) const;

  // Imported model scaled to fit `fitSize` metres, centred on the floor.
  bool setModel(const std::string& absPath, std::string* err);
  void clearModel();
  bool hasModel() const { return modelOk_; }
  const std::string& modelPath() const { return modelPath_; }
  const ModelStats& modelInfo() const { return modelInfo_; }
  void drawModel(float yawDeg, float fitSize) const;

  // The camera of begin(): orbiting `target` (yaw 0 looks from +Z towards -Z).
  static Camera3D orbitCamera(Vector3 target, float distance, float yawDeg, float pitchDeg, float fovy);
  // The style of a figure as the stage shows it (setFigure without the
  // textures): the match's look, standing relaxed.
  static FigureStyle figureStyle(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role,
                                 const std::string& seedKey, const PersonFacts& facts = {});
  // The pose drawFigure() draws: standing at the origin, turned `yawDeg`
  // from facing the camera.
  static void poseFigure(const FigureStyle& st, float yawDeg, float time, float dt, AnimState& anim, Pose& pose);
  // Where the head of a figure is as drawFigure() has it: the heights of the
  // chin and of the crown, the hair not counted (m over the floor).
  struct HeadSpan {
    float chin = 1.548f, crown = 1.785f;
    float size() const { return crown - chin; }
  };
  static HeadSpan headOf(const FigureStyle& st);

  // A trophy model (0..2) in a competition's colours, standing on the floor.
  void setTrophy(int model, Color primary, Color secondary);
  bool hasTrophy() const { return trophy_.ready(); }
  float trophyHeight() const { return trophy_.height(); }
  float trophyRadius() const { return trophy_.radius(); }
  // `envSpin` turns the studio's lights (the reflections move as it turns).
  void drawTrophy(float yawDeg, float envSpin = 0.0f) const;

  // TTF used for the shirt numbers (set before the first figure).
  void setFontFile(std::string ttf) { fontFile_ = std::move(ttf); }
  // Side of the picture of a face (for the next figures).
  void setHeadTexture(int side) { headTexture_ = side; }
  // Player in a relaxed pose (optional imported boots).
  void setFigure(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role, const std::string& seedKey,
                 const std::string& savesRoot, const BootSpec& boots, std::string* warning, const PersonFacts& facts = {});
  bool hasFigure() const { return figureOk_; }
  float figureHeight() const { return 1.8f * style_.heightScale; }  // metres
  HeadSpan head() const { return headOf(style_); }
  void drawFigure(float yawDeg, float time, float dt);
  // The figure of setFigure() in a pose worked out elsewhere (a frame of an
  // animation or of a fall: PlayerModel::computePose with figureStyle()).
  void drawPose(const Pose& pose);

 private:
  bool init();

  bool ready_ = false;
  bool tried_ = false;
  std::string failure_;
  ShaderLib lib_;
  RenderTexture2D rt_{};
  bool drawn_ = false;
  bool inPass_ = false;
  BallModel ball_;
  bool ballOk_ = false;
  Model model_{};
  bool modelOk_ = false;
  std::string modelPath_;
  ModelStats modelInfo_;
  PlayerModel player_;
  bool playerInit_ = false;
  std::string fontFile_;
  int headTexture_ = 512;
  FigureStyle style_{};
  Texture2D kitTex_{};
  std::string kitTexPath_;
  BootModels boots_;
  int bootFit_ = -1;
  TrophyModel trophy_;
  AnimState anim_{};
  Pose pose_{};
  bool figureOk_ = false;
};

// Draws a stage texture into a UI rectangle (render textures are stored
// upside down), keeping its aspect ratio.
void drawStageTexture(const Texture2D& t, Rectangle dst, Color tint = WHITE);

}  // namespace rsf::render
