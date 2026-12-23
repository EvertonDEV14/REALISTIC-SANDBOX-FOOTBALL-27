// Minifaces: every portrait is framed alike. A goalkeeper's is the same head
// and shoulders, the face turned to the camera, as an outfield player's of
// the same height; and the head fills the cell alike whatever the height.
// (Bug: keepers came out with the camera looking down on a lowered head.)
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "render/Minifaces.hpp"
#include "render/PlayerModel.hpp"
#include "render/PreviewStage.hpp"
#include "raymath.h"

using namespace rsf;
using namespace rsf::render;

namespace {

struct Shot {
  Vector2 head{};       // centre of the head in the cell (pixels)
  float headPx = 0.0f;  // from the centre of the head to the crown (pixels)
  float facePitch = 0;  // + the face turned down (rad)
  float neckY = 0;      // height of the head (m)
};

constexpr int kSize = MinifaceCache::kCell * 2;  // the portrait is rendered at twice the cell

Shot portrait(FigureRole role, int heightCm) {
  Kit kit;
  Appearance look;
  FigureStyle st = PreviewStage::figureStyle(kit, look, 0, heightCm, role, "retrato");
  rsftest::shape(st, look);
  PortraitView v = portraitView(PreviewStage::headOf(st));
  AnimState anim{};
  Pose pose{};
  PreviewStage::poseFigure(st, v.figureYawDeg, v.poseTime, 0.0f, anim, pose);
  Camera3D cam = PreviewStage::orbitCamera(v.target, v.distance, v.yawDeg, v.pitchDeg, v.fovy);
  auto world = [&](Vector3 bind) { return Vector3Transform(Vector3Transform(bind, pose.mesh[kHead]), pose.model); };
  Shot s;
  const Vector3 chin = st.mesh->mold.chin, top = st.mesh->mold.crown;
  Vector3 centre = world({0.0f, 0.5f * (chin.y + top.y), 0.0f}), crown = world(top), nose = world({0.0f, 0.5f * (chin.y + top.y), 1.0f});
  s.head = GetWorldToScreenEx(centre, cam, kSize, kSize);
  s.headPx = Vector2Distance(s.head, GetWorldToScreenEx(crown, cam, kSize, kSize));
  Vector3 f = Vector3Normalize(Vector3Subtract(nose, centre));
  s.facePitch = std::asin(std::clamp(-f.y, -1.0f, 1.0f));
  s.neckY = centre.y;
  return s;
}

}  // namespace

TEST_CASE("minifaces: goleiro enquadrado como os jogadores de linha (rosto de frente, mesma altura e tamanho)") {
  Shot ref = portrait(FigureRole::Outfield, 180);
  for (int cm : {172, 180, 188, 196}) {
    Shot o = portrait(FigureRole::Outfield, cm), k = portrait(FigureRole::Keeper, cm);
    std::printf("    %d cm: linha cabeça (%.1f, %.1f) %.1f px, rosto %.3f rad | goleiro cabeça (%.1f, %.1f) %.1f px, rosto %.3f rad\n",
                cm, o.head.x, o.head.y, o.headPx, o.facePitch, k.head.x, k.head.y, k.headPx, k.facePitch);
    // the keeper stands like the others: the same head in the same place
    CHECK(Vector2Distance(o.head, k.head) < 2.0f);
    CHECK(std::fabs(o.headPx - k.headPx) < 1.0f);
    CHECK(std::fabs(o.facePitch - k.facePitch) < 0.02f);
    // the face looks at the camera, not at the grass
    CHECK(std::fabs(k.facePitch) < 0.12f);
    // any height: the head in the same place of the cell, the same size
    CHECK(Vector2Distance(o.head, ref.head) < 0.03f * kSize);
    CHECK(std::fabs(o.headPx - ref.headPx) < 0.04f * ref.headPx);
    CHECK(o.head.y - 1.45f * o.headPx > 0.0f);  // (with room for the hair)
  }
}
