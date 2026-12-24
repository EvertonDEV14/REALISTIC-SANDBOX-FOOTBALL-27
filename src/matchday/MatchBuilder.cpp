#include "matchday/MatchBuilder.hpp"

#include <algorithm>
#include <chrono>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "render/Atmosphere.hpp"

namespace rsf::matchday {

render::SceneFigure figureFor(const Player& p, const Kit& kit, bool keeper) {
  render::SceneFigure f;
  f.kit = kit;
  f.look = p.appearance();
  f.number = p.number;
  f.heightCm = p.heightCm > 0 ? p.heightCm : (keeper ? 188 : 180);
  f.role = keeper ? render::FigureRole::Keeper : render::FigureRole::Outfield;
  f.seedKey = p.id;
  f.rightFooted = p.rightFooted();
  f.facts = render::factsOf(p);
  return f;
}

namespace {

std::string pathOrEmpty(const AppPaths& paths, const std::string& stored) {
  if (stored.empty()) return {};
  fs::path p = paths.resolveSavesRelative(stored);
  std::error_code ec;
  if (!fs::exists(p, ec)) return {};
  return pathToUtf8(p);
}

int starOf(const match::TeamSheet& t) {
  int best = 0, bestOvr = -1;
  for (size_t i = 0; i < t.starters.size(); ++i) {
    int o = t.starters[i].overall();
    if (o > bestOvr) {
      bestOvr = o;
      best = static_cast<int>(i);
    }
  }
  return best;
}

// The hair and the beard of a grown man at his work (a referee, an authority,
// one of a club's staff): cut short, none of the players' showy styles.
void soberLook(Appearance& look) {
  switch (look.hair) {
    case HairStyle::Mohawk: look.hair = HairStyle::Buzz; break;
    case HairStyle::Long:
    case HairStyle::Ponytail:
    case HairStyle::Bun: look.hair = HairStyle::Short; break;
    case HairStyle::Afro: look.hair = HairStyle::Curly; break;
    default: break;
  }
  if (look.beard == BeardStyle::Full || look.beard == BeardStyle::Goatee) look.beard = BeardStyle::Stubble;
}

// A figure of a title ceremony: an authority of the competition in a dark
// suit (its tie in the competition's colour) or one of a club's staff in the
// club's training top and dark trousers.
render::SceneFigure ceremonyFigure(const std::string& seedKey, bool authority, Rgb main, Rgb accent, Rgb trousers, int heightCm,
                                   bool grey) {
  render::SceneFigure f;
  f.seedKey = seedKey;
  f.look = generatedAppearance(seedKey);
  f.look.build = std::clamp(f.look.build + 0.05f, 0.95f, 1.14f);
  if (grey) f.look.hairColor = Rgb{148, 146, 142};
  soberLook(f.look);
  f.look.bootColor = authority ? Rgb{18, 18, 22} : Rgb{30, 32, 38};
  f.look.bootModel.clear();
  f.heightCm = heightCm;
  f.role = authority ? render::FigureRole::Dignitary : render::FigureRole::Staff;
  Kit& k = f.kit;
  k.pattern = KitPattern::Plain;
  k.primary = main;
  k.secondary = accent;
  k.tertiary = accent;
  k.shorts = trousers;
  k.socks = trousers;
  k.sleevesAuto = false;
  k.sleeves = main;
  k.numberAuto = false;
  k.numberColor = accent;
  return f;
}

// A darker shade of a club's colour for its training tops (the lighter of
// its two colours when both are dark).
Rgb trainingColor(const Club& c) {
  auto lum = [](Rgb x) { return 0.299f * x.r + 0.587f * x.g + 0.114f * x.b; };
  Rgb a = c.primary;
  if (lum(a) > 200.0f) a = lum(c.secondary) < 200.0f ? c.secondary : Rgb{40, 44, 56};
  return Rgb{static_cast<uint8_t>(a.r * 0.82f), static_cast<uint8_t>(a.g * 0.82f), static_cast<uint8_t>(a.b * 0.82f)};
}

}  // namespace

StageWords stageWords(const MatchContext& ctx) {
  StageWords w;
  w.title = ctx.competitionName;
  if (ctx.finalShow.on) {
    // "Final" of "Final — jogo de volta"
    const std::string& l = ctx.stageLabel;
    w.stage = l.substr(0, l.find(" \xE2\x80\x94 "));
    if (w.stage.empty()) w.stage = "Final";
  } else {
    // a league won on one of its matchdays: the season its name ends with
    // ("... 2026/27", "... 2026") goes to the plate
    const size_t at = w.title.find_last_of(' ');
    if (at != std::string::npos && at > 0) {
      const std::string last = w.title.substr(at + 1);
      const bool season = last.size() >= 4 && std::all_of(last.begin(), last.begin() + 4, [](char c) { return c >= '0' && c <= '9'; }) &&
                          std::all_of(last.begin() + 4, last.end(), [](char c) { return c == '/' || c == '-' || (c >= '0' && c <= '9'); });
      if (season) w.stage = last, w.title.resize(at);
    }
  }
  if (w.title.empty()) w.title = w.stage.empty() ? std::string("Final") : w.stage;
  return w;
}

void fillCeremony(render::SceneSetup& sc, const MatchContext& ctx, const Club& home, const Club& away, uint64_t seed) {
  const FinalShow& fs = ctx.finalShow;
  render::CeremonySetup& cs = sc.ceremony;
  cs = render::CeremonySetup{};
  if (!fs.on && !fs.titleAtStake) return;
  cs.on = true;
  cs.trophy = std::clamp(fs.trophy, 0, 2);
  cs.primary = Color{fs.primary.r, fs.primary.g, fs.primary.b, 255};
  cs.secondary = Color{fs.secondary.r, fs.secondary.g, fs.secondary.b, 255};
  const StageWords words = stageWords(ctx);
  cs.title = words.title;
  cs.stage = words.stage;
  // the authorities who hand out the medals and the trophy
  const std::string tag = std::to_string(seed % 9973);
  const Rgb suits[2] = {Rgb{28, 32, 44}, Rgb{46, 46, 52}};
  for (int k = 0; k < 2; ++k)
    sc.extras[static_cast<size_t>(render::kExtraAuthority + k)] =
        ceremonyFigure("ceremony-authority-" + tag + "-" + std::to_string(k), true, suits[k], k == 0 ? fs.primary : fs.secondary,
                       suits[k], 176 + static_cast<int>((seed >> (4 * k)) % 9), k == 0);
  // the coach and his assistant of each club
  const Club* clubs[2] = {&home, &away};
  for (int side = 0; side < 2; ++side) {
    const Club& c = *clubs[side];
    const Rgb top = trainingColor(c);
    Rgb accent = c.secondary;
    if (colorDistance(accent, top) < 60.0f) accent = top.isLight() ? Rgb{24, 26, 32} : Rgb{238, 238, 240};
    for (int k = 0; k < 2; ++k)
      sc.extras[static_cast<size_t>(render::kExtraStaff + 2 * side + k)] =
          ceremonyFigure("ceremony-staff-" + c.id + "-" + std::to_string(k), false, top, accent, Rgb{26, 28, 34},
                         174 + static_cast<int>((seed >> (8 + 4 * k + side)) % 12), k == 0 && (seed & 1u));
  }
}

render::CrowdSide crowdSideFor(const Club& c, const Kit& kit, const AppPaths* paths) {
  render::CrowdSide s;
  s.name = c.name;
  const CrowdLook& look = c.matchday.crowd;
  if (look.customColors) {
    s.colorA = look.colorA;
    s.colorB = look.colorB;
  } else {
    s.colorA = c.primary;
    s.colorB = c.secondary;
    if (colorDistance(s.colorA, s.colorB) < 40.0f) s.colorB = kit.secondary;
  }
  s.clubShare = std::clamp(look.clubShare, 0.0f, 1.0f);
  s.flags = std::clamp(look.flags, 0.0f, 0.2f);
  s.flagPattern = std::clamp(c.matchday.flagPattern, 0, kFlagPatternCount - 1);
  for (const BannerSpec& b : c.matchday.banners) {
    std::string image = paths ? pathOrEmpty(*paths, b.image) : std::string();
    if (str::trim(b.text).empty() && image.empty()) continue;
    s.banners.push_back({b.text, b.background, b.color, image});
  }
  return s;
}

render::BoardContent boardsFor(const AdCatalog* ads, const AdMatch& match, const AppPaths& paths) {
  static const AdCatalog kNoAds;
  render::BoardContent bc;
  bc.homeA = match.homeA;
  bc.homeB = match.homeB;
  bc.awayA = match.awayA;
  bc.awayB = match.awayB;
  for (const ResolvedAd& r : resolveAds(ads ? *ads : kNoAds, match)) {
    render::BoardAd a;
    a.text = r.ad.text;
    a.image = pathOrEmpty(paths, r.ad.image);
    a.background = r.ad.background;
    a.color = r.ad.color;
    a.cover = r.ad.fit == AdFit::Cover;
    bc.ads.push_back(std::move(a));
  }
  return bc;
}

namespace {
AdMatch adMatchFor(const Stadium* st, const Club& home, const Club& away, const std::string& competition,
                   const std::string& competitionId) {
  AdMatch m;
  m.competitionId = competitionId.empty() ? std::string(kFriendlyCompetitionId) : competitionId;
  m.homeClubId = home.id;
  m.stadiumId = st ? st->id : std::string();
  m.homeName = home.name;
  m.awayName = away.name;
  m.stadiumName = st ? st->name : std::string("Estádio");
  m.competitionName = competition;
  m.homeA = home.primary;
  m.homeB = home.secondary;
  m.awayA = away.primary;
  m.awayB = away.secondary;
  return m;
}
}  // namespace

void fillVenue(render::SceneSetup& sc, const Stadium* st, const Club& home, const Kit& homeKit, const Club& away,
               const Kit& awayKit, const std::string& competition, const AppPaths& paths, const AdCatalog* ads,
               const std::string& competitionId) {
  StadiumLayout layout = st ? st->layout : StadiumLayout{};
  int capacity = st ? st->capacity : 30000;
  sc.stadium = render::resolveStadium(layout, capacity, home.primary, home.secondary, pathOrEmpty(paths, layout.model));
  sc.pitch.pattern = render::pitchPatternFromKey(layout.pitchPattern);
  sc.boards = boardsFor(ads, adMatchFor(st, home, away, competition, competitionId), paths);
  render::CrowdSetup& cr = sc.crowd;
  cr.home = crowdSideFor(home, homeKit, &paths);
  cr.away = crowdSideFor(away, awayKit, &paths);
  bool friendly = competition == "Amistoso";
  cr.fill = friendly ? 0.74f : 0.9f;
  cr.awayFill = friendly ? 0.55f : 0.8f;
  sc.homeColor = homeKit.primary;
  sc.awayColor = awayKit.primary;
  sc.fontFile = pathToUtf8(paths.assets() / "fonts" / "BarlowCondensed-ExtraBold.ttf");
  sc.grassTexture = pathToUtf8(paths.assets() / "textures" / "grass_detail.jpg");
  sc.savesRoot = pathToUtf8(paths.saves);
}

render::SceneSetup venuePreviewScene(const Stadium* st, const Club& home, bool night, render::Quality quality,
                                     const AppPaths& paths, const AdCatalog* ads) {
  render::SceneSetup sc;
  Club visitors;
  visitors.id = "rsf-preview-visitors";
  visitors.name = "Visitantes";
  visitors.primary = Rgb{214, 218, 226};
  visitors.secondary = Rgb{64, 70, 84};
  Kit visitorsKit;
  visitorsKit.primary = visitors.primary;
  visitorsKit.secondary = visitors.secondary;
  // the club's league (its home matches there), without the names of a
  // visitor or a competition the preview does not have
  std::string competitionId = home.leagueId.empty() ? std::string(kFriendlyCompetitionId) : home.leagueId;
  fillVenue(sc, st, home, home.homeKit(), visitors, visitorsKit, "Amistoso", paths, ads, competitionId);
  AdMatch boards = adMatchFor(st, home, visitors, "", competitionId);
  boards.awayName.clear();
  sc.boards = boardsFor(ads, boards, paths);
  sc.crowd.fill = 0.88f;
  sc.crowd.awayFill = 0.5f;
  uint32_t seed = 2166136261u;  // stable crowd between rebuilds (FNV-1a of the club id)
  for (unsigned char ch : home.id) seed = (seed ^ ch) * 16777619u;
  sc.crowd.seed = seed | 1u;
  sc.weather.time = night ? render::TimeOfDay::Night : render::TimeOfDay::Afternoon;
  sc.weather.rain = false;
  sc.weather.clouds = 0.22f;
  sc.weather.wind = 0.35f;
  sc.quality = std::min(quality, render::Quality::High);
  return sc;
}

bool autoCapApplies(const Settings& s, const render::GpuInfo& gpu) {
  return !s.autoQualityCap.empty() && (s.autoQualityGpu.empty() || s.autoQualityGpu == gpu.renderer);
}

render::Quality resolveQuality(const Settings& s, const render::GpuInfo& g, std::string* note) {
  using render::Quality;
  if (s.quality != "auto") {
    Quality q = render::qualityFromKey(s.quality, Quality::Medium);
    if (note) *note = std::string("Qualidade escolhida nas configurações: ") + render::qualityLabel(q);
    return q;
  }
  render::Recommendation r = render::recommendQuality(g);
  Quality q = r.quality;
  if (q == Quality::Ultra && !r.ultraAllowed) q = Quality::High;
  std::string why = r.reason;
  if (autoCapApplies(s, g)) {
    Quality cap = render::qualityFromKey(s.autoQualityCap, q);
    if (cap < q) {
      q = cap;
      why += str::fmt("; limitada pelo desempenho medido (%.0f FPS)", s.autoQualityFps);
    }
  }
  if (note) *note = std::string("Automática: ") + render::qualityLabel(q) + " (" + why + ")";
  return q;
}

render::Quality resolveQuality(const Settings& s, std::string* note) { return resolveQuality(s, render::detectGpu(), note); }

MatchBundle buildMatch(const Database& db, const MatchSetup& setup, const Settings& prefs, const AppPaths& paths) {
  MatchBundle b;
  const Club* clubs[2] = {db.club(setup.home.clubId), db.club(setup.away.clubId)};
  // goalkeeper kits: the ones picked before the match, the others chosen so
  // that no keeper is confused with the outfield players or the other keeper
  MatchSetup kits = setup;
  refreshKeeperKits(db, kits);
  const TeamSelection* sel[2] = {&kits.home, &kits.away};
  match::MatchConfig& cfg = b.config;
  for (int t = 0; t < 2; ++t) {
    const Club& c = *clubs[t];
    cfg.teams[static_cast<size_t>(t)] =
        match::makeTeamSheet(db, c, sel[t]->kitId, sel[t]->lineup, sel[t]->keeperKitId, &sel[t]->squad, &sel[t]->condition);
    const match::TeamSheet& sh = cfg.teams[static_cast<size_t>(t)];
    b.clubIds[static_cast<size_t>(t)] = c.id;
    b.names[static_cast<size_t>(t)] = c.name;
    b.shortNames[static_cast<size_t>(t)] = utf8::upper(sh.shortName);
    b.colors[static_cast<size_t>(t)] = sh.kit.primary;
    b.textColors[static_cast<size_t>(t)] = sh.kit.primary.isLight() ? Rgb{18, 20, 28} : Rgb{250, 250, 250};
    b.starPlayer[static_cast<size_t>(t)] = starOf(sh);
  }
  cfg.halfMinutes = static_cast<float>(std::clamp(setup.halfLengthMinutes, 3, 20));
  cfg.difficulty = std::clamp(setup.difficulty, 0, 4);
  cfg.humanTeam = std::clamp(setup.humanSide, -1, 1);
  cfg.offside = prefs.offside;
  cfg.wetPitch = setup.weather == "rain";
  cfg.netTension = prefs.netTension == "firm" ? match::NetTension::Firm : match::NetTension::Loose;
  cfg.seed = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u;
  b.competition = competitionLabel(db, setup);
  b.stage = setup.context.stageLabel;
  b.competitionId = competitionId(db, setup);

  // ---- scene ----
  render::SceneSetup& sc = b.scene;
  for (int t = 0; t < 2; ++t) {
    const match::TeamSheet& sh = cfg.teams[static_cast<size_t>(t)];
    for (size_t k = 0; k < sh.starters.size() && k < 11; ++k)
      sc.players[static_cast<size_t>(t * 11) + k] = figureFor(sh.starters[k], k == 0 ? sh.keeperKit : sh.kit, k == 0);
  }
  Kit refKit = render::officialsKit(cfg.teams[0].kit, cfg.teams[1].kit, &cfg.teams[0].keeperKit, &cfg.teams[1].keeperKit);
  for (int k = 0; k < render::kSceneOfficials; ++k) {
    render::SceneFigure& f = sc.officials[static_cast<size_t>(k)];
    f.kit = refKit;
    f.seedKey = "official-" + std::to_string(cfg.seed % 997) + "-" + std::to_string(k);
    f.look = generatedAppearance(f.seedKey);
    soberLook(f.look);
    f.look.bootColor = Rgb{20, 20, 24};
    f.heightCm = 174 + static_cast<int>((cfg.seed + static_cast<uint64_t>(k) * 5u) % 12);
    f.role = k == 0 ? render::FigureRole::Referee : render::FigureRole::Assistant;
  }
  const Stadium* st = db.stadium(setup.stadiumId);
  StadiumLayout layout = st ? st->layout : StadiumLayout{};
  b.stadiumName = st ? st->name : std::string("Estádio");
  b.stadiumCity = st ? st->city : std::string();
  fillVenue(sc, st, *clubs[0], cfg.teams[0].kit, *clubs[1], cfg.teams[1].kit, b.competition, paths, &db.ads(),
            competitionId(db, setup));
  // a final (item 5.1): a full house, more flags; a match that may decide a
  // title: the podium, the trophy and the extras of the ceremony
  if (setup.context.finalShow.on) {
    sc.crowd.fill = std::max(sc.crowd.fill, 0.985f);
    sc.crowd.awayFill = std::max(sc.crowd.awayFill, 0.96f);
    for (render::CrowdSide* side : {&sc.crowd.home, &sc.crowd.away}) side->flags = std::min(0.2f, side->flags * 1.8f + 0.03f);
    sc.crowd.maxFlags = std::max(sc.crowd.maxFlags, 520);
  }
  fillCeremony(sc, setup.context, *clubs[0], *clubs[1], cfg.seed);
  // weather and light
  render::WeatherSetup& w = sc.weather;
  if (setup.timeOfDay == "day") w.time = render::TimeOfDay::Day;
  else if (setup.timeOfDay == "afternoon") w.time = render::TimeOfDay::Afternoon;
  else if (setup.timeOfDay == "evening") w.time = render::TimeOfDay::Sunset;
  else w.time = render::TimeOfDay::Night;
  w.rain = setup.weather == "rain";
  w.clouds = setup.weather == "rain" ? 0.9f : setup.weather == "cloudy" ? 0.72f : 0.18f;
  w.wind = w.rain ? 0.55f : 0.3f;
  sc.crowd.seed = static_cast<uint32_t>(cfg.seed & 0xffffffffu);
  render::GpuInfo gpu = render::detectGpu();
  b.quality = resolveQuality(prefs, gpu, &b.qualityNote);
  b.autoQuality = prefs.quality == "auto";
  b.gpuRenderer = gpu.renderer;
  sc.quality = b.quality;
  sc.netTension = cfg.netTension;
  b.renderScale = prefs.renderScale;
  // sounds of the clubs and the stadium
  b.sounds.homeChant = pathOrEmpty(paths, clubs[0]->audio.chant);
  b.sounds.awayChant = pathOrEmpty(paths, clubs[1]->audio.chant);
  b.sounds.homeGoal = pathOrEmpty(paths, clubs[0]->audio.goal);
  b.sounds.awayGoal = pathOrEmpty(paths, clubs[1]->audio.goal);
  b.sounds.homeAnthem = pathOrEmpty(paths, clubs[0]->audio.anthem);
  b.sounds.stadiumAmbience = pathOrEmpty(paths, layout.ambience);
  return b;
}

std::vector<std::string> applyEquipment(MatchBundle& b, const EquipmentLibrary& eq, const AppPaths& paths) {
  std::vector<std::string> notes;
  render::SceneSetup& sc = b.scene;
  if (const BallDesign* ball = eq.ball(eq.matchBall())) {
    sc.ball.pattern = ball->pattern;
    sc.ball.primary = ball->primary;
    sc.ball.secondary = ball->secondary;
    sc.ball.accent = ball->accent;
    sc.ball.texture = pathOrEmpty(paths, ball->texture);
    sc.ball.model = pathOrEmpty(paths, ball->model);
    if ((!ball->texture.empty() && sc.ball.texture.empty()) || (!ball->model.empty() && sc.ball.model.empty()))
      notes.push_back("Arquivo da bola \"" + ball->name + "\" não encontrado; usando o desenho da bola.");
  }
  bool missingBoots = false;
  for (render::SceneFigure& f : sc.players) {
    bool missing = false;
    f.boots = bootsFor(f.look, eq, paths, &missing);
    missingBoots = missingBoots || missing;
  }
  if (missingBoots) notes.push_back("Modelo de chuteira não encontrado; usando a chuteira padrão.");
  return notes;
}

render::BootSpec bootsFor(Appearance& look, const EquipmentLibrary& eq, const AppPaths& paths, bool* missing) {
  render::BootSpec spec;
  if (missing) *missing = false;
  const BootDesign* d = look.bootModel.empty() ? nullptr : eq.boot(look.bootModel);
  if (!d) d = eq.boot(eq.defaultBoots());
  if (!d) {
    spec.color = look.bootColor;
    return spec;
  }
  look.bootColor = d->color;
  spec.color = d->color;
  if (d->model.empty()) return spec;
  spec.model = pathOrEmpty(paths, d->model);
  if (spec.model.empty()) {
    if (missing) *missing = true;
    return spec;
  }
  spec.yaw = d->yaw;
  spec.zUp = d->zUp;
  spec.leftFoot = d->leftFoot;
  spec.scale = d->scale;
  spec.lift = d->lift;
  spec.tint = d->tint;
  return spec;
}

void applySystemSounds(MatchBundle& b, const MediaLibrary& media) {
  const AppPaths& paths = media.paths();
  b.sounds.whistle = pathOrEmpty(paths, media.slot(slots::kSfxWhistle));
  b.sounds.goalEffect = pathOrEmpty(paths, media.slot(slots::kSfxGoal));
  if (b.sounds.stadiumAmbience.empty()) b.sounds.stadiumAmbience = pathOrEmpty(paths, media.slot(slots::kCrowdAmbience));
}

}  // namespace rsf::matchday
