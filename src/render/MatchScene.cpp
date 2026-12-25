#include "render/MatchScene.hpp"

#include <algorithm>
#include <cmath>

#include "core/Paths.hpp"
#include "render/ModelFile.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

Image ringImage(int size) {
  Image img = GenImageColor(size, size, BLANK);
  Color* px = static_cast<Color*>(img.data);
  float c = size * 0.5f;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      float d = std::sqrt((x + 0.5f - c) * (x + 0.5f - c) + (y + 0.5f - c) * (y + 0.5f - c)) / c;
      float a = std::clamp((d - 0.68f) * 18.0f, 0.0f, 1.0f) * std::clamp((0.96f - d) * 18.0f, 0.0f, 1.0f);
      float inner = std::clamp((0.68f - d) * 4.0f, 0.0f, 1.0f) * 0.18f * (d < 0.68f ? 1.0f : 0.0f);
      a = std::max(a, inner);
      px[y * size + x] = Color{255, 255, 255, static_cast<unsigned char>(a * 255)};
    }
  return img;
}

// Arrow pointing to +u: shaft then head.
Image arrowImage(int w, int h) {
  Image img = GenImageColor(w, h, BLANK);
  Color* px = static_cast<Color*>(img.data);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      float u = (x + 0.5f) / w, v = std::fabs((y + 0.5f) / h - 0.5f) * 2.0f;  // 0 centre .. 1 edge
      float a = 0.0f;
      if (u < 0.72f) a = v < 0.34f ? std::clamp((0.34f - v) * 12.0f, 0.0f, 1.0f) * std::clamp(u * 6.0f, 0.0f, 1.0f) : 0.0f;
      else {
        float lim = (1.0f - u) / 0.28f;  // 1 at the base of the head, 0 at the tip
        a = v < lim ? std::clamp((lim - v) * 10.0f, 0.0f, 1.0f) : 0.0f;
      }
      px[y * w + x] = Color{255, 255, 255, static_cast<unsigned char>(a * 255)};
    }
  return img;
}

// A filled dot with a soft rim.
Image dotImage(int size) {
  Image img = GenImageColor(size, size, BLANK);
  Color* px = static_cast<Color*>(img.data);
  float c = size * 0.5f;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      float d = std::sqrt((x + 0.5f - c) * (x + 0.5f - c) + (y + 0.5f - c) * (y + 0.5f - c)) / c;
      float a = std::clamp((1.0f - d) * 5.0f, 0.0f, 1.0f);
      px[y * size + x] = Color{255, 255, 255, static_cast<unsigned char>(a * 255)};
    }
  return img;
}

// A square facing the camera (right / up: the camera's axes), centred on c.
void billboard(const Texture2D& tex, Vector3 c, float half, Vector3 right, Vector3 up, Color col) {
  Vector3 r{right.x * half, right.y * half, right.z * half}, u{up.x * half, up.y * half, up.z * half};
  rlSetTexture(tex.id);
  rlBegin(RL_QUADS);
  rlColor4ub(col.r, col.g, col.b, col.a);
  rlTexCoord2f(0.0f, 0.0f);
  rlVertex3f(c.x - r.x + u.x, c.y - r.y + u.y, c.z - r.z + u.z);
  rlTexCoord2f(0.0f, 1.0f);
  rlVertex3f(c.x - r.x - u.x, c.y - r.y - u.y, c.z - r.z - u.z);
  rlTexCoord2f(1.0f, 1.0f);
  rlVertex3f(c.x + r.x - u.x, c.y + r.y - u.y, c.z + r.z - u.z);
  rlTexCoord2f(1.0f, 0.0f);
  rlVertex3f(c.x + r.x + u.x, c.y + r.y + u.y, c.z + r.z + u.z);
  rlEnd();
  rlSetTexture(0);
}

void groundQuad(const Texture2D& tex, Vector2 c, float halfLen, float halfWid, float angle, Color col, float y) {
  float ca = std::cos(angle), sa = std::sin(angle);
  auto P = [&](float u, float v) { return Vector3{c.x + u * ca - v * sa, y, c.y + u * sa + v * ca}; };
  Vector3 a = P(-halfLen, -halfWid), b = P(-halfLen, halfWid), d = P(halfLen, halfWid), e = P(halfLen, -halfWid);
  rlSetTexture(tex.id);
  rlBegin(RL_QUADS);
  rlColor4ub(col.r, col.g, col.b, col.a);
  rlNormal3f(0.0f, 1.0f, 0.0f);
  rlTexCoord2f(0.0f, 0.0f);
  rlVertex3f(a.x, a.y, a.z);
  rlTexCoord2f(0.0f, 1.0f);
  rlVertex3f(b.x, b.y, b.z);
  rlTexCoord2f(1.0f, 1.0f);
  rlVertex3f(d.x, d.y, d.z);
  rlTexCoord2f(1.0f, 0.0f);
  rlVertex3f(e.x, e.y, e.z);
  rlEnd();
  rlSetTexture(0);
}

int ballSegments(Quality q) { return q <= Quality::Low ? 12 : q == Quality::Medium ? 18 : 24; }

}  // namespace

bool MatchScene::init(const SceneSetup& setup, std::string* warning) {
  shutdown();
  setup_ = setup;
  profile_ = profileFor(setup.quality);
  std::string notes;
  auto note = [&](const std::string& w) {
    if (w.empty()) return;
    if (!notes.empty()) notes += "\n";
    notes += w;
  };
  std::string w;
  if (!lib_.init(&w)) {
    if (warning) *warning = w.empty() ? "Não foi possível preparar os shaders da partida." : w;
    return false;
  }
  note(w);
  if (!font_.load(setup.fontFile, 64)) note("Fonte das placas não encontrada; textos de placas e faixas omitidos.");
  if (!model_.init(setup.fontFile)) {
    if (warning) *warning = "Não foi possível carregar o modelo 3D dos jogadores (assets/models).";
    lib_.shutdown();
    return false;
  }
  bootFit_.fill(-1);
  for (int i = 0; i < kScenePlayers; ++i) {
    // imported boots are skipped at the minimum level (built-in boots instead)
    if (setup.quality > Quality::Minimal) {
      w.clear();
      bootFit_[static_cast<size_t>(i)] = boots_.acquire(setup.players[static_cast<size_t>(i)].boots, &w);
      if (!w.empty() && notes.find(w) == std::string::npos) note(w);
    }
    buildFigure(i, setup.players[static_cast<size_t>(i)]);
  }
  for (int k = 0; k < kSceneOfficials; ++k) buildFigure(kScenePlayers + k, setup.officials[static_cast<size_t>(k)]);
  // a final: the extras of its title ceremony
  extrasBuilt_ = setup.ceremony.on;
  if (extrasBuilt_)
    for (int k = 0; k < kSceneExtras; ++k) buildFigure(kSceneFigures + k, setup.extras[static_cast<size_t>(k)]);

  w.clear();
  pitch_.init(setup.pitch, profile_.grassTexture, profile_.anisotropic, setup.grassTexture, &w);
  note(w);
  nets_[0].init(-1, profile_.netSpacing, profile_.clothSim, setup.netColor, setup.netTension);
  nets_[1].init(1, profile_.netSpacing, profile_.clothSim, setup.netColor, setup.netTension);
  w.clear();
  ball_.init(setup.ball, ballSegments(setup.quality), &w);
  note(w);
  w.clear();
  stadium_.init(setup.stadium, setup.boards, profile_.stadiumDetail, font_, &w);
  note(w);
  if (setup.ceremony.on) {
    // (the words of its stage are tall: painted with larger letters)
    SceneFont large;
    if (!large.load(setup.fontFile, 160)) note("Fonte do palco da cerimônia não encontrada; palco sem textos.");
    ceremony_.init(setup.ceremony, large, stadium_, setup.quality, gfx::hash32(static_cast<uint32_t>(setup.crowd.seed) + 0xCE7Eu));
    large.unload();
  } else {
    ceremony_.shutdown();
  }
  CrowdSetup cs = setup.crowd;
  cs.density *= profile_.crowdDensity;
  cs.detailed = cs.detailed && profile_.crowdDetailed;
  cs.nearPx = profile_.crowdNearPx;
  cs.middlePx = profile_.crowdMiddlePx;
  cs.flags = cs.flags && profile_.flags;
  w.clear();
  crowd_.init(stadium_, cs, font_, lib_, &w);
  note(w);
  atmo_.init(setup.weather, profile_.clouds, setup.weather.rain ? profile_.rainDrops : 0);
  if (profile_.shadowLights > 0) shadows_.init(profile_.shadowMapSize);

  Image ri = ringImage(128);
  ringTex_ = gfx::textureFromImage(ri, true, false, false);
  UnloadImage(ri);
  Image ai = arrowImage(256, 64);
  arrowTex_ = gfx::textureFromImage(ai, true, false, false);
  UnloadImage(ai);
  Image bi = blobImage(64);
  blobTex_ = gfx::textureFromImage(bi, true, false, false);
  UnloadImage(bi);
  Image di = dotImage(64);
  dotTex_ = gfx::textureFromImage(di, true, false, false);
  UnloadImage(di);

  lastVisible_.fill(true);
  stats_ = SceneStats{};
  stats_.spectators = crowd_.spectators();
  stats_.flags = crowd_.flagCount();
  stats_.instancedCrowd = crowd_.instanced();
  stats_.degradedShaders = lib_.degraded();
  dof_.init(profile_.dof);  // (off at the lower levels, or where depth textures are missing)
  ready_ = true;
  if (warning) *warning = notes;
  return true;
}

void MatchScene::shutdown() {
  if (!ready_ && !lib_.ready()) return;
  for (auto& s : styles_) releaseFigureStyle(s);
  for (auto& kt : kitTextures_)
    if (kt.second.id) UnloadTexture(kt.second);
  kitTextures_.clear();
  boots_.shutdown();
  bootFit_.fill(-1);
  ceremony_.shutdown();
  extrasBuilt_ = false;
  model_.shutdown();
  pitch_.shutdown();
  for (auto& n : nets_) n.shutdown();
  ball_.shutdown();
  crowd_.shutdown();
  stadium_.shutdown();
  atmo_.shutdown();
  shadows_.shutdown();
  font_.unload();
  for (Texture2D* t : {&ringTex_, &arrowTex_, &blobTex_, &dotTex_}) {
    if (t->id) UnloadTexture(*t);
    *t = Texture2D{};
  }
  if (sceneRt_.id) UnloadRenderTexture(sceneRt_);
  sceneRt_ = RenderTexture2D{};
  dof_.shutdown();
  lib_.shutdown();
  anim_ = {};
  ready_ = false;
}

void MatchScene::buildFigure(int slot, const SceneFigure& f) {
  auto idx = static_cast<size_t>(slot);
  releaseFigureStyle(styles_[idx]);
  styles_[idx] = makeFigureStyle(f.kit, f.look, f.number, f.heightCm, f.role, f.seedKey, f.facts);
  dressFigure(styles_[idx], f.look, profile_.headTexture, setup_.savesRoot);
  if (f.rightFooted) styles_[idx].rightFooted = *f.rightFooted;  // the foot the match kicks with
  if (bootFit_[idx] >= 0) styles_[idx].slots[kSlotBoots].w = 0.0f;  // hidden: the imported boots are drawn
  // imported kit texture wrapped around the shirt (shared by the team)
  if (!f.kit.texture.empty()) {
    std::string file = pathToUtf8(pathFromUtf8(setup_.savesRoot) / pathFromUtf8(f.kit.texture));
    auto it = std::find_if(kitTextures_.begin(), kitTextures_.end(), [&](const auto& kt) { return kt.first == file; });
    if (it == kitTextures_.end()) {
      int maxSide = setup_.quality <= Quality::Low ? 512 : setup_.quality >= Quality::High ? 2048 : 1024;
      kitTextures_.emplace_back(file, loadTextureFile(pathFromUtf8(file), maxSide, true, true));
      it = kitTextures_.end() - 1;
    }
    styles_[idx].kitTexture = it->second;
  }
  anim_[idx] = AnimState{};
  if (!left_.empty()) left_[idx] = AnimState{};
  if (idx < kSceneFigures)
    for (Kept& k : kept_) k.anim[idx] = AnimState{};
}

void MatchScene::setPlayerFigure(int i, const SceneFigure& f) {
  if (i < 0 || i >= kScenePlayers || !ready_) return;
  setup_.players[static_cast<size_t>(i)] = f;
  bootFit_[static_cast<size_t>(i)] = setup_.quality > Quality::Minimal ? boots_.acquire(f.boots, nullptr) : -1;
  buildFigure(i, f);
}

void MatchScene::onEvent(const match::MatchEvent& e) {
  if (!ready_) return;
  if (e.type == match::EventType::Net || e.type == match::EventType::OuterNet) {
    int end = e.extra != 0 ? e.extra : (e.pos.x >= 0.0f ? 1 : -1);
    nets_[end > 0 ? 1 : 0].wake();
  }
}

void peopleNear(const SceneFrame& f, int i, AnimState& s) {
  s.nearCount = 0;
  const auto k = static_cast<size_t>(i);
  const match::Body& me = f.players[k];
  if (!f.active[k] || me.act != match::Act::Fall) return;
  auto consider = [&](const match::Body& o) {
    bool down = o.act == match::Act::Fall || o.act == match::Act::Slide || o.act == match::Act::GkDive || o.act == match::Act::GetUp;
    if (down || s.nearCount >= ragdoll::kMaxObstacles) return;
    float d = std::hypot(o.pos.x - me.pos.x, o.pos.y - me.pos.y);
    if (d > 1e-3f && d < 3.0f) s.near[static_cast<size_t>(s.nearCount++)] = {o.pos, o.vel};
  };
  for (int j = 0; j < kScenePlayers; ++j)
    if (j != i && f.active[static_cast<size_t>(j)]) consider(f.players[static_cast<size_t>(j)]);
  if (f.officialsVisible)
    for (int j = 0; j < kSceneOfficials; ++j) consider(f.officials[static_cast<size_t>(j)]);
}

void MatchScene::keep(const SceneFrame& f) {
  if (!f.mayReturn || f.moment < 0.0f) return;
  if (!kept_.empty()) {
    const float last = kept_[(keepAt_ + kKeep - 1) % kKeep].moment;
    if (f.moment >= last && f.moment < last + kKeepEvery) return;
    if (f.moment < last) kept_.clear(), keepAt_ = 0;  // (another match)
  }
  if (kept_.size() < kKeep) kept_.emplace_back();
  Kept& k = kept_[keepAt_];
  k.moment = f.moment;
  k.anim.assign(anim_.begin(), anim_.begin() + kSceneFigures);
  keepAt_ = (keepAt_ + 1) % kKeep;
}

void MatchScene::showMoment(int cut, float dt, const Earlier& earlier) {
  if (!ready_ || cut == cut_) return;
  if (cut_ == 0) left_.assign(anim_.begin(), anim_.end());
  cut_ = cut;
  if (cut == 0) {
    std::copy(left_.begin(), left_.end(), anim_.begin());
    left_.clear();
    return;
  }
  anim_.fill(AnimState{});
  drawn_.fill(false);
  SceneFrame f;
  if (!earlier || !earlier(0.0f, f)) return;
  // as they were moving in the match a moment before it, from there on
  const float to = f.moment - dt;
  const Kept* from = nullptr;
  for (const Kept& k : kept_)
    if (k.moment <= to && k.moment > to - 2.5f * kKeepEvery && (from == nullptr || k.moment > from->moment)) from = &k;
  std::array<bool, kSceneCast> who{};
  if (from != nullptr) {
    std::copy(from->anim.begin(), from->anim.end(), anim_.begin());
    who.fill(true);
    const float gap = to - from->moment;
    const int steps = static_cast<int>(std::ceil(gap / match::kDt - 0.01f));
    const float now = f.moment;
    for (int k = 1; k <= steps; ++k) {
      const float step = gap / static_cast<float>(steps);
      if (earlier(now - from->moment - step * static_cast<float>(k), f)) poseFigures(f, step, who);
    }
    return;
  }
  // Not known (the first seconds of a match): each of them is followed for a
  // step or two of his run before it, and through whatever he is in the
  // middle of from before it began (somebody getting up: from the fall).
  constexpr float kSteps = 0.6f, kBefore = 0.2f, kDown = 2.6f, kEvery = 1.0f / 30.0f;
  std::array<float, kSceneCast> lead{};
  float most = 0.0f;
  for (int i = 0; i < kSceneCast; ++i) {
    const match::Body& b = bodyOf(f, i);
    float& s = lead[static_cast<size_t>(i)];
    s = kSteps;
    if (b.act == match::Act::GetUp) s = kDown;
    else if (b.act != match::Act::None) s = std::max(s, std::min(b.actTime + kBefore, kDown));
    if (b.hitAge < 1.0f) s = std::max(s, b.hitAge + kBefore);  // (still shaken by a contact)
    most = std::max(most, s);
  }
  bool any = false;
  for (int k = static_cast<int>(most / kEvery); k >= 0; --k) {
    const float before = dt + kEvery * static_cast<float>(k);
    if (!earlier(before, f)) continue;
    for (size_t i = 0; i < who.size(); ++i) who[i] = before <= lead[i] + dt;
    poseFigures(f, any ? kEvery : 0.0f, who);
    any = true;
  }
}

void MatchScene::update(const SceneFrame& f, const CrowdMood& mood, float dt) {
  if (!ready_) return;
  time_ = f.time;
  lastDt_ = dt;
  // a presentation: nobody stands ready for a shot, and everybody looks where
  // it has them look
  for (int i = 0; i < kSceneCast; ++i) {
    auto k = static_cast<size_t>(i);
    styles_[k].readyStance = !f.ceremony.parade;
    if (placed_[k] != f.ceremony.placed[k]) {
      placed_[k] = f.ceremony.placed[k];
      anim_[k] = AnimState{};
    }
  }
  std::array<bool, kSceneCast> all{};
  all.fill(true);
  poseFigures(f, dt, all);
  if (cut_ == 0) keep(f);
  ceremony_.prepare(f.ceremony);
  float wind = atmo_.weather().wind;
  for (auto& n : nets_) n.update(dt, f.ball, time_, wind);
  stadium_.update(dt, time_, wind);
  crowd_.update(dt, time_, wind, mood, lastVisible_);
  atmo_.updateRain(dt, lastCamPos_, time_);
}

void MatchScene::poseFigures(const SceneFrame& f, float dt, const std::array<bool, kSceneCast>& who) {
  for (int i = 0; i < kScenePlayers; ++i) peopleNear(f, i, anim_[static_cast<size_t>(i)]);
  for (int i = 0; i < kSceneCast; ++i) {
    auto k = static_cast<size_t>(i);
    anim_[k].gazeAt = f.ceremony.gaze[k].at;
    anim_[k].gazeWeight = f.ceremony.gaze[k].weight;
    // whoever he has in his arms, as that one was posed last
    const int m = bodyOf(f, i).mate;
    const auto j = static_cast<size_t>(std::clamp(m, 0, kSceneCast - 1));
    anim_[k].mate = {};
    if (m >= 0 && m < kSceneCast && m != i) anim_[k].mate = {&bodyOf(f, m), &styles_[j], drawn_[j] ? &poses_[j] : nullptr};
  }
  for (int i = 0; i < kScenePlayers; ++i) {
    auto k = static_cast<size_t>(i);
    drawn_[k] = f.active[k] && who[k];
    if (drawn_[k]) PlayerModel::computePose(f.players[k], styles_[k], time_, dt, anim_[k], poses_[k]);
  }
  for (int j = 0; j < kSceneOfficials; ++j) {
    auto k = static_cast<size_t>(kScenePlayers + j);
    drawn_[k] = f.officialsVisible && who[k];
    if (drawn_[k]) PlayerModel::computePose(f.officials[static_cast<size_t>(j)], styles_[k], time_, dt, anim_[k], poses_[k]);
  }
  for (int j = 0; j < kSceneExtras; ++j) {
    auto k = static_cast<size_t>(kSceneFigures + j);
    drawn_[k] = extrasBuilt_ && f.extrasActive[static_cast<size_t>(j)] && who[k];
    if (drawn_[k]) PlayerModel::computePose(f.extras[static_cast<size_t>(j)], styles_[k], time_, dt, anim_[k], poses_[k]);
  }
}

const match::Body& MatchScene::bodyOf(const SceneFrame& f, int i) {
  if (i < kScenePlayers) return f.players[static_cast<size_t>(i)];
  if (i < kSceneFigures) return f.officials[static_cast<size_t>(i - kScenePlayers)];
  return f.extras[static_cast<size_t>(std::min(i - kSceneFigures, kSceneExtras - 1))];
}

match::BallState MatchScene::drawnBall(const SceneFrame& f) const {
  match::BallState b = f.ball;
  for (int i = 0; i < kScenePlayers; ++i) {
    auto k = static_cast<size_t>(i);
    if (drawn_[k] && f.players[k].holdingBall && poses_[k].holdsBall) {
      b.pos = poses_[k].ball;
      break;
    }
  }
  return b;
}

void MatchScene::renderShadows(const SceneFrame& f, const Environment& env) {
  if (!shadows_.enabled()) return;
  ++frameCounter_;
  if (frameCounter_ % std::max(1, profile_.shadowEvery) != 0) return;
  std::vector<ShadowLight> lights;
  if (atmo_.floodlightsOn()) lights = stadium_.floodlightShadows(profile_.shadowLights);
  if (lights.empty()) {
    float strength = 0.48f * (1.0f - 0.55f * atmo_.weather().clouds) * (atmo_.weather().rain ? 0.55f : 1.0f);
    lights.push_back({env.sunDir, true, strength});
  } else if (atmo_.weather().rain) {
    for (auto& l : lights) l.weight *= 0.75f;
  }
  shadows_.setLights(lights);
  stats_.shadowLights = shadows_.lightCount();
  stats_.shadowTriangles = 0;
  shadows_.render([&](const Matrix& flat) {
    for (int i = 0; i < kSceneCast; ++i) {
      auto k = static_cast<size_t>(i);
      if (!drawn_[k]) continue;
      model_.drawShadow(lib_, styles_[k], poses_[k], flat);
      stats_.shadowTriangles += model_.triangles(styles_[k], poses_[k], kLodLight);
    }
    if (f.ballVisible) ball_.drawShadow(lib_, drawnBall(f), flat);
    ceremony_.drawShadows(lib_, f.ceremony, poses_.data(), drawn_.data(), kSceneCast, flat);
    for (const auto& n : nets_) n.drawShadow(lib_, flat);
    stadium_.drawShadowCasters(lib_, flat);
  });
}

void MatchScene::drawFreeKickAim(const SceneFrame& f, const Camera3D& cam) const {
  int n = std::min(f.aimPathCount, static_cast<int>(f.aimPath.size()));
  if (n < 2) return;
  const Vector3 from = f.aimPath[0];
  // only the first part of the flight is shown: the line it starts on and
  // how it goes over or round the wall, not where it ends up
  float toGoal = std::fabs(f.aimGoal.x - from.x);
  float shown = std::max(6.0f, 0.55f * toGoal);
  Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0.0f, 1.0f, 0.0f}));
  Vector3 up = Vector3CrossProduct(right, fwd);
  // the direction on the grass: from the ball to the wall
  for (int k = 1; k < n; ++k) {
    Vector3 a = f.aimPath[k - 1], b = f.aimPath[k];
    float along = std::fabs(b.x - from.x);
    if (along > std::min(shown, 9.5f)) break;
    Vector2 mid{0.5f * (a.x + b.x), 0.5f * (a.z + b.z)};
    float dx = b.x - a.x, dz = b.z - a.z;
    float seg = std::sqrt(dx * dx + dz * dz);
    if (seg < 1e-3f) continue;
    float fade = 1.0f - std::clamp((along - 6.0f) / 3.5f, 0.0f, 1.0f);
    groundQuad(dotTex_, mid, seg * 0.5f + 0.04f, 0.045f, std::atan2(dz, dx), Color{150, 235, 255, static_cast<unsigned char>(190 * fade)},
               0.036f);
  }
  // The flight: one continuous line, a strip turned to the camera (soft
  // across its width: the middle row of the round dot), smoothed between
  // the points of the path, coming out of the ball and fading out towards
  // the end of what is shown.
  std::vector<Vector3> line = flightLine(f.aimPath.data(), n, shown);
  if (line.size() < 2) return;
  (void)right;
  (void)up;
  rlSetTexture(dotTex_.id);
  rlBegin(RL_QUADS);
  Vector3 prevL{}, prevR{};
  float prevA = 0.0f;
  for (size_t k = 0; k < line.size(); ++k) {
    Vector3 p = line[k];
    Vector3 t = Vector3Subtract(line[std::min(k + 1, line.size() - 1)], line[k > 0 ? k - 1 : 0]);
    Vector3 view = Vector3Subtract(p, cam.position);
    Vector3 side = Vector3CrossProduct(t, view);
    float sl = Vector3Length(side);
    side = sl > 1e-5f ? Vector3Scale(side, 1.0f / sl) : right;
    // a little wider further from the camera: it stays a line all the way
    float half = 0.03f + 0.0025f * Vector3Length(view);
    Vector3 L = Vector3Add(p, Vector3Scale(side, half)), R = Vector3Subtract(p, Vector3Scale(side, half));
    float along = std::fabs(p.x - from.x), fromBall = Vector3Distance(p, from);
    float alpha = (1.0f - std::clamp((along - 0.6f * shown) / (0.4f * shown), 0.0f, 1.0f)) * std::clamp(fromBall / 0.35f, 0.0f, 1.0f);
    if (k > 0) {
      unsigned char a0 = static_cast<unsigned char>(235.0f * prevA), a1 = static_cast<unsigned char>(235.0f * alpha);
      rlColor4ub(170, 240, 255, a0);
      rlTexCoord2f(0.5f, 0.0f);
      rlVertex3f(prevL.x, prevL.y, prevL.z);
      rlTexCoord2f(0.5f, 1.0f);
      rlVertex3f(prevR.x, prevR.y, prevR.z);
      rlColor4ub(170, 240, 255, a1);
      rlTexCoord2f(0.5f, 1.0f);
      rlVertex3f(R.x, R.y, R.z);
      rlTexCoord2f(0.5f, 0.0f);
      rlVertex3f(L.x, L.y, L.z);
    }
    prevL = L, prevR = R, prevA = alpha;
  }
  rlEnd();
  rlSetTexture(0);
}

// The flight of a free kick as the aim line shows it: the path (n points
// along the flight) smoothed through its points (Catmull-Rom, four pieces
// between two), up to `shown` metres along the pitch from the ball.
std::vector<Vector3> MatchScene::flightLine(const Vector3* path, int n, float shown) {
  std::vector<Vector3> out;
  if (n < 2) return out;
  const Vector3 from = path[0];
  auto P = [&](int k) { return path[std::clamp(k, 0, n - 1)]; };
  auto along = [&](Vector3 p) { return std::fabs(p.x - from.x); };
  out.push_back(from);
  for (int k = 0; k + 1 < n; ++k) {
    Vector3 p0 = P(k - 1), p1 = P(k), p2 = P(k + 1), p3 = P(k + 2);
    for (int j = 1; j <= 4; ++j) {
      float t = static_cast<float>(j) / 4.0f, t2 = t * t, t3 = t2 * t;
      auto cr = [&](float a, float b, float c, float d) {
        return 0.5f * (2.0f * b + (-a + c) * t + (2.0f * a - 5.0f * b + 4.0f * c - d) * t2 + (-a + 3.0f * b - 3.0f * c + d) * t3);
      };
      Vector3 q{cr(p0.x, p1.x, p2.x, p3.x), cr(p0.y, p1.y, p2.y, p3.y), cr(p0.z, p1.z, p2.z, p3.z)};
      if (along(q) > shown) {
        // cut exactly where what is shown ends
        Vector3 last = out.back();
        float la = along(last), lq = along(q);
        float u = lq - la > 1e-5f ? std::clamp((shown - la) / (lq - la), 0.0f, 1.0f) : 0.0f;
        out.push_back(Vector3Lerp(last, q, u));
        return out;
      }
      out.push_back(q);
    }
  }
  return out;
}

void MatchScene::drawGoalReticle(const Camera3D& cam, Vector3 p, Color col) const {
  Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0.0f, 1.0f, 0.0f}));
  Vector3 up = Vector3CrossProduct(right, fwd);
  float pulse = 0.30f + 0.03f * std::sin(time_ * 6.0f);
  billboard(ringTex_, p, pulse, right, up, col);
  billboard(dotTex_, p, 0.05f, right, up, col);
}

void MatchScene::drawDecals(const SceneFrame& f, const Camera3D& cam) const {
  rlDisableBackfaceCulling();
  rlDisableDepthMask();
  // soft contact shadows when the projected shadows are off
  if (!shadows_.enabled()) {
    for (int i = 0; i < kSceneCast; ++i) {
      if (!drawn_[static_cast<size_t>(i)]) continue;
      const match::Body& b = bodyOf(f, i);
      groundQuad(blobTex_, b.pos, 0.55f, 0.42f, b.facing, Color{0, 0, 0, 120}, 0.018f + b.floorY);
    }
  }
  float t = time_;
  if (f.passTarget >= 0 && f.passTarget < kScenePlayers && drawn_[static_cast<size_t>(f.passTarget)]) {
    const match::Body& b = f.players[static_cast<size_t>(f.passTarget)];
    float pulse = 0.55f + 0.1f * std::sin(t * 9.0f);
    groundQuad(ringTex_, b.pos, pulse, pulse, 0.0f, Color{255, 214, 64, 220}, 0.03f);
  }
  if (f.controlled >= 0 && f.controlled < kScenePlayers && drawn_[static_cast<size_t>(f.controlled)]) {
    const match::Body& b = f.players[static_cast<size_t>(f.controlled)];
    groundQuad(ringTex_, b.pos, 0.68f, 0.68f, 0.0f, Color{70, 225, 255, 235}, 0.032f);
    if (f.showAim) {
      Vector2 d{f.aimPoint.x - b.pos.x, f.aimPoint.y - b.pos.y};
      float len = std::sqrt(d.x * d.x + d.y * d.y);
      if (len > 0.3f) {
        float ang = std::atan2(d.y, d.x);
        float arrowLen = 1.6f + 5.5f * std::clamp(f.power, 0.0f, 1.0f);
        Vector2 c{b.pos.x + std::cos(ang) * (0.9f + arrowLen * 0.5f), b.pos.y + std::sin(ang) * (0.9f + arrowLen * 0.5f)};
        float p = std::clamp(f.power, 0.0f, 1.0f);
        Color col{255, static_cast<unsigned char>(240 - 150 * p), static_cast<unsigned char>(120 - 100 * p), 210};
        groundQuad(arrowTex_, c, arrowLen * 0.5f, 0.42f, ang, col, 0.034f);
      }
    }
  }
  if (f.freeKickAim) {
    drawFreeKickAim(f, cam);
    drawGoalReticle(cam, f.aimGoal, Color{255, 220, 70, 235});  // the point aimed at, on the goal
  }
  if (f.penaltyRing) {
    // the circle round the ball: a soft halo under a sharper ring
    Vector2 bp{f.ball.pos.x, f.ball.pos.z};
    float r = f.penaltyRingRadius;
    Color halo = f.penaltyRingColor;
    halo.a = static_cast<unsigned char>(halo.a / 3);
    groundQuad(ringTex_, bp, r * 1.06f, r * 1.06f, 0.0f, halo, 0.028f);
    groundQuad(ringTex_, bp, r, r, 0.0f, f.penaltyRingColor, 0.03f);
  }
  if (f.penaltyAim) drawGoalReticle(cam, f.penaltyAimPoint, Color{255, 236, 120, 235});
  rlDrawRenderBatchActive();
  rlEnableDepthMask();
  rlEnableBackfaceCulling();
}

void MatchScene::drawScene(const Camera3D& cam, const SceneFrame& f, const CrowdMood& mood,
                           const std::array<bool, kSectionCount>& visible) {
  Environment env = atmo_.environment(cam.position, time_);
  lib_.applyEnvironment(env);
  PitchLook look = setup_.pitch;
  atmo_.grassColors(look.grassA, look.grassB);
  pitch_.setLook(look);

  gfx::begin3D(cam, kSceneNear, kSceneFar);
  atmo_.drawSky(lib_, cam, time_);
  pitch_.draw(lib_, shadows_.enabled() ? &shadows_ : nullptr, f.wear);
  stadium_.drawOpaque(lib_, visible, atmo_.floodlightsOn(), f.tunnelGateOpen);
  CrowdView cv;
  cv.cam = cam;
  cv.width = viewW_;
  cv.height = viewH_;
  cv.ball = f.ball.pos;
  crowd_.draw(lib_, mood, visible, cv);
  const float stageLamps = atmo_.floodlightsOn() ? 1.0f : 0.3f;
  ceremony_.drawOpaque(lib_, f.ceremony, poses_.data(), drawn_.data(), kSceneCast, shadows_.enabled() ? &shadows_ : nullptr, stageLamps);
  for (int i = 0; i < kSceneCast; ++i) {
    auto k = static_cast<size_t>(i);
    if (drawn_[k]) model_.draw(lib_, styles_[k], poses_[k], {0, 0, 0, 0}, lod_[k]);
  }
  if (!boots_.empty())
    for (int i = 0; i < kScenePlayers; ++i)
      if (drawn_[static_cast<size_t>(i)]) boots_.draw(lib_, bootFit_[static_cast<size_t>(i)], poses_[static_cast<size_t>(i)]);
  if (f.ballVisible) {
    match::BallState shown = drawnBall(f);
    ball_.drawBlob(lib_, shown);
    ball_.draw(lib_, shown);
  }
  for (const auto& n : nets_) n.drawFrame(lib_);
  drawDecals(f, cam);
  for (const auto& n : nets_) n.drawNet(lib_);
  stadium_.drawTransparent(lib_);
  ceremony_.drawEffects(cam, f.ceremony, time_, stageLamps);
  stats_.ceremonyParticles = ceremony_.particlesDrawn();
  atmo_.drawRain(cam);
  if (atmo_.floodlightsOn() && profile_.glow) atmo_.drawGlows(cam, stadium_.lamps(), 7.0f);
  gfx::end3D();

  size_t tris = stadium_.triangles() + crowd_.trianglesDrawn() + nets_[0].triangles() + nets_[1].triangles() + 2 * 12 * 8 * 2 +
                ceremony_.triangles(f.ceremony);
  stats_.figures.fill(0);
  for (int i = 0; i < kSceneCast; ++i) {
    auto k = static_cast<size_t>(i);
    if (!drawn_[k]) continue;
    tris += model_.triangles(styles_[k], poses_[k], lod_[k]);
    ++stats_.figures[static_cast<size_t>(lod_[k])];
    if (i < kScenePlayers) tris += boots_.triangles(bootFit_[k]);
  }
  stats_.triangles = tris;
  stats_.spectatorsByLevel = crowd_.drawnByLevel();
}

void MatchScene::chooseLods(const Camera3D& cam, int viewportHeight) {
  for (int i = 0; i < kSceneCast; ++i) {
    auto k = static_cast<size_t>(i);
    if (!drawn_[k]) continue;
    const Pose& p = poses_[k];
    Vector3 centre{p.model.m12, p.head.y * 0.5f, p.model.m14};  // pelvis height, roughly
    float px = projectedHeightPx(cam, 1.8f * styles_[k].heightScale, Vector3Distance(cam.position, centre), viewportHeight);
    lod_[k] = nextFigureLod(lod_[k], px, profile_.figureFullAbovePx, profile_.figureLightBelowPx);
  }
}

void MatchScene::render(const Camera3D& cam, const SceneFrame& frame, const CrowdMood& mood,
                        const std::array<bool, kSectionCount>& visible, float renderScale, const DofParams* dof) {
  if (!ready_) return;
  lastVisible_ = visible;
  lastCamPos_ = cam.position;
  Environment env = atmo_.environment(cam.position, time_);
  renderShadows(frame, env);
  int sw = GetRenderWidth(), sh = GetRenderHeight();
  float scale = std::clamp(renderScale, 0.5f, 1.0f);
  stats_.dofDrawn = false;
  if (dof && dof->on && dof->strength > 0.01f && dof_.available()) {
    // a cinematic shot: drawn with its depth, then copied through the blur
    int w = scale < 0.99f ? std::max(320, static_cast<int>(sw * scale)) : sw;
    int h = scale < 0.99f ? std::max(180, static_cast<int>(sh * scale)) : sh;
    if (dof_.begin(w, h)) {
      chooseLods(cam, h);
      viewW_ = w;
      viewH_ = h;
      ClearBackground(BLACK);
      drawScene(cam, frame, mood, visible);
      dof_.end();
      dof_.present(*dof, kSceneNear, kSceneFar,
                   Rectangle{0.0f, 0.0f, static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())});
      stats_.renderWidth = w;
      stats_.renderHeight = h;
      stats_.spectators = crowd_.spectators();
      stats_.dofDrawn = true;
      return;
    }
  }
  if (scale < 0.99f) {
    int w = std::max(320, static_cast<int>(sw * scale)), h = std::max(180, static_cast<int>(sh * scale));
    if (sceneRt_.id == 0 || sceneRt_.texture.width != w || sceneRt_.texture.height != h) {
      if (sceneRt_.id) UnloadRenderTexture(sceneRt_);
      sceneRt_ = LoadRenderTexture(w, h);
      SetTextureFilter(sceneRt_.texture, TEXTURE_FILTER_BILINEAR);
    }
    chooseLods(cam, h);
    viewW_ = w;
    viewH_ = h;
    BeginTextureMode(sceneRt_);
    ClearBackground(BLACK);
    drawScene(cam, frame, mood, visible);
    EndTextureMode();
    DrawTexturePro(sceneRt_.texture, {0.0f, 0.0f, static_cast<float>(w), -static_cast<float>(h)},
                   {0.0f, 0.0f, static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())}, {0.0f, 0.0f}, 0.0f,
                   WHITE);
    stats_.renderWidth = w;
    stats_.renderHeight = h;
  } else {
    if (sceneRt_.id) UnloadRenderTexture(sceneRt_);
    sceneRt_ = RenderTexture2D{};
    chooseLods(cam, sh);
    viewW_ = sw;
    viewH_ = sh;
    drawScene(cam, frame, mood, visible);
    stats_.renderWidth = sw;
    stats_.renderHeight = sh;
  }
  stats_.spectators = crowd_.spectators();
}

void MatchScene::renderInto(RenderTexture2D& target, const Camera3D& cam, const SceneFrame& frame, const CrowdMood& mood,
                            const std::array<bool, kSectionCount>& visible) {
  if (!ready_ || target.id == 0) return;
  lastVisible_ = visible;
  lastCamPos_ = cam.position;
  Environment env = atmo_.environment(cam.position, time_);
  renderShadows(frame, env);
  chooseLods(cam, target.texture.height);
  viewW_ = target.texture.width;
  viewH_ = target.texture.height;
  BeginTextureMode(target);
  ClearBackground(BLACK);
  drawScene(cam, frame, mood, visible);
  EndTextureMode();
  stats_.renderWidth = target.texture.width;
  stats_.renderHeight = target.texture.height;
  stats_.spectators = crowd_.spectators();
}

}  // namespace rsf::render
