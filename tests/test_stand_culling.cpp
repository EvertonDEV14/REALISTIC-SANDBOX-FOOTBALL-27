// Stands drawn for each camera (Bug 4.2: parts of the stadium were missing in
// distant shots, above all the presentation's aerial views, where the camera
// is outside the stadium, high above a stand, and the stand under it was
// taken for the one the main camera looks through).
//
//  - the boxes the culling uses hold all the geometry of their section;
//  - a composed shot (the presentation) draws every stand that is in its
//    image, whatever the distance and height;
//  - the cameras of play still see the pitch through the stand they are
//    over, and stands wholly out of the image are still left out.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "core/Paths.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchIntro.hpp"
#include "teams/Formation.hpp"
#include "render/MatchCamera.hpp"
#include "render/SceneText.hpp"
#include "render/StadiumModel.hpp"
#include "raymath.h"

using namespace rsf;
using namespace rsf::render;

namespace {

match::Match playMatch() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("stand-culling-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  if (h && a) {
    cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
    cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  }
  cfg.humanTeam = -1;
  return match::Match(cfg);
}

StadiumSpec specOf(int size, int roof, bool closed, float distance) {
  StadiumSpec s;
  s.size = size;
  s.roof = roof;
  s.closedCorners = closed;
  s.distance = distance;
  s.masts = roof < 2;
  s.track = distance >= 14.0f;
  return s;
}

std::vector<StadiumSpec> someStadiums() {
  return {specOf(0, 0, false, 7.5f), specOf(1, 1, false, 10.0f), specOf(1, 1, true, 15.0f), specOf(2, 2, true, 9.0f),
          specOf(2, 0, false, 12.0f)};
}

bool inImage(const Camera3D& cam, float aspect, Vector3 p) {
  Vector3 s = screenPoint(cam, p, aspect);
  return s.z > 0.3f && s.x >= 0.0f && s.x <= 1.0f && s.y >= 0.0f && s.y <= 1.0f;
}

// Seats of each section that the camera has in its image.
std::array<int, kSectionCount> seatsInImage(const StadiumModel& st, const Camera3D& cam, float aspect) {
  std::array<int, kSectionCount> n{};
  for (const Seat& s : st.seats())
    if (inImage(cam, aspect, Vector3Add(s.pos, {0.0f, 0.9f, 0.0f}))) ++n[std::min<size_t>(s.section, kSectionCount - 1)];
  return n;
}

bool contains(const BoundingBox& outer, const BoundingBox& inner, float eps) {
  return inner.min.x >= outer.min.x - eps && inner.min.y >= outer.min.y - eps && inner.min.z >= outer.min.z - eps &&
         inner.max.x <= outer.max.x + eps && inner.max.y <= outer.max.y + eps && inner.max.z <= outer.max.z + eps;
}

}  // namespace

TEST_CASE("estádio: o volume de cada setor contém toda a geometria que ele desenha") {
  if (!rsftest::glWindow()) return;
  SceneFont font;  // (no text on the boards: not needed here)
  int checked = 0;
  for (const StadiumSpec& spec : someStadiums()) {
    StadiumModel st;
    REQUIRE(st.init(spec, BoardContent{}, 2, font, nullptr));
    StandVolumes v = standVolumes(spec);
    for (int s = 0; s < kSectionCount; ++s) {
      BoundingBox mesh = st.sectionMeshBounds(s);
      bool drawn = mesh.min.x <= mesh.max.x;
      CHECK(drawn == v.present[static_cast<size_t>(s)]);
      if (!drawn) continue;
      ++checked;
      CHECK(contains(v.box[static_cast<size_t>(s)], mesh, 1e-3f));
      // and not much more than it: the culling stays tight
      Vector3 slack = Vector3Subtract(Vector3Subtract(v.box[static_cast<size_t>(s)].max, v.box[static_cast<size_t>(s)].min),
                                      Vector3Subtract(mesh.max, mesh.min));
      CHECK(slack.x < 2.5f);
      CHECK(slack.y < 2.5f);
      CHECK(slack.z < 2.5f);
    }
    st.shutdown();
  }
  std::printf("    %d setores conferidos em %zu estádios\n", checked, someStadiums().size());
  CHECK(checked >= 24);
}

TEST_CASE("câmera: na apresentação, toda arquibancada que aparece na imagem é desenhada (planos aéreos distantes)") {
  if (!rsftest::glWindow()) return;
  SceneFont font;
  const float aspect = 16.0f / 9.0f;
  int frames = 0, aerial = 0, seenSections = 0, missing = 0;
  for (const StadiumSpec& spec : someStadiums()) {
    StadiumModel st;
    REQUIRE(st.init(spec, BoardContent{}, 1, font, nullptr));
    for (uint32_t seed : {1u, 2u, 7u, 12u}) {
      matchday::MatchIntro intro;
      intro.start(30.0f, st.tunnelMouth(), st.standFront(), seed);
      MatchCamera cam;
      for (int k = 0; k < 60 * 40 && !intro.done(); ++k) {
        intro.update(1.0f / 60.0f);
        intro.driveCamera(cam, 1.0f / 60.0f);
        if (k % 20 != 0) continue;
        ++frames;
        CHECK(!cam.seesThroughStands());  // a composed shot
        if (intro.stage() == matchday::IntroStage::Stadium) ++aerial;
        auto vis = cam.visibleSections(aspect, st.standVolumes());
        auto seen = seatsInImage(st, cam.camera(), aspect);
        for (int s = 0; s < kSectionCount; ++s) {
          if (seen[static_cast<size_t>(s)] == 0) continue;
          ++seenSections;
          if (!vis[static_cast<size_t>(s)]) {
            ++missing;
            Vector3 p = cam.camera().position;
            std::printf("    FALTOU setor %d (%d assentos na imagem) com a câmera em (%.0f, %.0f, %.0f)\n", s,
                        seen[static_cast<size_t>(s)], p.x, p.y, p.z);
          }
        }
      }
    }
    st.shutdown();
  }
  std::printf("    %d quadros (%d aéreos), %d setores na imagem, %d não desenhados\n", frames, aerial, seenSections, missing);
  CHECK(aerial > 20);
  CHECK(missing == 0);
}

TEST_CASE("câmera: as câmeras de jogo veem o campo através da arquibancada onde estão, e o que sai da imagem não é desenhado") {
  if (!rsftest::glWindow()) return;
  SceneFont font;
  const float aspect = 16.0f / 9.0f;
  StadiumSpec spec = specOf(2, 2, true, 9.0f);
  StadiumModel st;
  REQUIRE(st.init(spec, BoardContent{}, 1, font, nullptr));
  const StandVolumes& vol = st.standVolumes();
  match::Match m = playMatch();
  int views = 0, culled = 0, drawn = 0, missing = 0;
  for (int style = 0; style < kCameraStyleCount; ++style) {
    MatchCamera cam;
    CameraPrefs prefs;
    prefs.style = style;
    cam.setPrefs(prefs);
    for (float bx : {-45.0f, -20.0f, 0.0f, 25.0f, 48.0f})
      for (float bz : {-30.0f, 0.0f, 30.0f}) {
        Vector3 ball{bx, 0.11f, bz};
        for (int f = 0; f < 300; ++f) cam.follow(m, ball, {0, 0, 0}, {bx, bz}, false, 1.0f / 60.0f);
        CHECK(cam.seesThroughStands());
        const Camera3D& c = cam.camera();
        auto vis = cam.visibleSections(aspect, vol);
        auto seen = seatsInImage(st, c, aspect);
        ++views;
        // the main camera is over the near stand: hidden, with its corners
        CHECK(!vis[kNear]);
        CHECK(!vis[kCornerNR]);
        CHECK(!vis[kCornerNL]);
        // the far stand is drawn whenever some of it is in the image (it can be
        // above it with the low camera looking at the near touchline)
        if (seen[kFar] > 0) CHECK(vis[kFar]);
        // (and when it is not drawn, its top is above the image)
        if (!vis[kFar]) CHECK(screenPoint(c, {c.target.x, vol.box[kFar].max.y, vol.box[kFar].max.z}, aspect).y < 0.0f);
        for (int s = 0; s < kSectionCount; ++s) {
          bool xr = s == kNear || s == kCornerNR || s == kCornerNL;
          if (vis[static_cast<size_t>(s)]) ++drawn;
          else if (!xr) ++culled;
          if (!xr && seen[static_cast<size_t>(s)] > 0 && !vis[static_cast<size_t>(s)]) ++missing;
        }
      }
  }
  // the penalty camera: behind the spot looking at the goal, the stand
  // behind it is out of the image and not drawn
  MatchCamera pen;
  pen.penalty({41.5f, 0.0f}, 1, 1.0f / 60.0f);
  pen.snap();
  auto pv = pen.visibleSections(aspect, vol);
  CHECK(pv[kRight]);   // the stand behind the goal
  CHECK(!pv[kLeft]);   // the stand behind the camera
  std::printf("    %d vistas: %d setores desenhados, %d fora da imagem não desenhados, %d faltando\n", views, drawn, culled,
              missing);
  CHECK(missing == 0);
  CHECK(culled > 0);
  st.shutdown();
}
