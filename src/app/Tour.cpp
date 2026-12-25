#include "app/Tour.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "career/CareerMenuScreen.hpp"
#include "career/Season.hpp"
#include "core/Log.hpp"
#include "customization/AdBoardsScreen.hpp"
#include "customization/ClubEditorScreen.hpp"
#include "customization/CustomizeMenuScreen.hpp"
#include "customization/EquipmentScreen.hpp"
#include "customization/MediaManagerScreen.hpp"
#include "customization/PlayerEditorScreen.hpp"
#include "customization/StadiumEditorScreen.hpp"
#include "equipment/Equipment.hpp"
#include "imports/MediaValidator.hpp"
#include "imports/ModelValidator.hpp"
#include "imports/SampleFiles.hpp"
#include "menus/MainMenuScreen.hpp"
#include "matchday/MatchScreen.hpp"
#include "menus/ControlsScreen.hpp"
#include "menus/SettingsScreen.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "scenario/Scenario.hpp"
#include "scenario/ScenarioScreens.hpp"
#include "tournament/Tournament.hpp"
#include "tournament/TournamentScreens.hpp"
#include "ui/Ui.hpp"

namespace rsf {

namespace {

std::shared_ptr<MatchSetup> sampleMatch(App& app, const char* home, const char* away) {
  auto m = std::make_shared<MatchSetup>();
  m->collection = "bra-serie-a";
  m->home.collection = m->away.collection = "bra-serie-a";
  m->home.clubId = home;
  m->away.clubId = away;
  prepareMatchDefaults(app.db(), *m, app.settings());
  return m;
}

// Creates and saves a tournament used by the tournament hub's screenshots:
// the game's international cup (groups + knockout), the strongest club of
// the cup controlled by the player.
std::string sampleTournament(App& app) {
  TournamentSave t;
  for (const tournament::Preset& p : tournament::presets(app.db()))
    if (p.key == "copa-internacional") {
      t.preset = p.key;
      t.comp = p.comp;
    }
  if (t.comp.clubs.empty()) {
    log::error("Tour: torneio de exemplo: a copa internacional não tem clubes");
    return {};
  }
  t.humanClubs = {t.comp.clubs.front()};
  std::string err;
  if (!tournament::create(app.db(), t, &err) || !app.tournaments().save(t, &err)) {
    log::error("Tour: torneio de exemplo: %s", err.c_str());
    return {};
  }
  return t.id;
}

// The final of the game's national cup of England, the rounds before it
// simulated (the tour's title ceremony): the match the player watches, the
// title it decides worked out at the final whistle as the tournament's hub
// does it. Nothing is saved.
std::shared_ptr<MatchSetup> sampleFinal(App& app) {
  TournamentSave t;
  for (const tournament::Preset& p : tournament::presets(app.db()))
    if (p.key == "copa-nacional:ENG") {
      t.preset = p.key;
      t.comp = p.comp;
    }
  std::string err;
  if (t.comp.clubs.empty() || !tournament::create(app.db(), t, &err)) {
    log::error("Tour: final de exemplo: %s", err.empty() ? "a copa nacional não tem clubes" : err.c_str());
    return nullptr;
  }
  int finalId = -1;
  for (int guard = 0; guard < 50 && !t.comp.finished && finalId < 0; ++guard) {
    const std::vector<int> round = tournament::roundFixtures(t);
    if (round.empty()) break;
    const comp::Fixture* f = t.comp.fixture(round.front());
    if (round.size() == 1 && f && comp::decidesFinal(t.comp, *f)) finalId = f->id;
    else tournament::simulateRound(app.db(), t, true);
  }
  if (finalId < 0) {
    log::error("Tour: final de exemplo: a copa não chegou à final");
    return nullptr;
  }
  auto m = tournament::matchSetup(app.db(), t, finalId, app.settings(), true, &err);
  if (!m) {
    log::error("Tour: final de exemplo: %s", err.c_str());
    return nullptr;
  }
  auto copy = std::make_shared<const TournamentSave>(t);
  const Database* db = &app.db();
  m->context.titleOf = [copy, db, finalId](const MatchOutcome& o) { return tournament::titleDecidedBy(*db, *copy, finalId, o); };
  return m;
}

// Creates and saves a career used by the hub screenshots.
std::string sampleCareer(App& app) {
  NewCareerOptions opt;
  opt.managerName = "Treinador RSF";
  opt.clubId = "eng-arsenal";
  CareerSave c;
  std::string err;
  if (!createCareer(app.db(), opt, c, &err) || !app.careers().save(c, &err)) {
    log::error("Tour: carreira de exemplo: %s", err.c_str());
    return {};
  }
  return c.id;
}

// Creates and saves the scenario of the scenario creator's screenshots: the
// game's universe with the Brazilian league split in two divisions (the
// best 12 above, the other 8 in "Série Prata", two going up and down).
std::string sampleScenario(App& app) {
  const Database& db = app.db();
  Scenario s = scenario::fromGame(db, "Brasil com Série Prata");
  s.description = "O universo do jogo com o Brasileirão em duas divisões, com acesso e rebaixamento.";
  const std::string top = s.leagueOf("bra-flamengo");
  if (top.empty()) {
    log::error("Tour: cenário de exemplo: o Flamengo não está em nenhuma liga");
    return {};
  }
  ScenarioLeague prata = scenario::newLeague(db, s, "Série Prata", "BRA");
  prata.primary = {150, 156, 170};
  prata.secondary = {24, 30, 52};
  const std::string prataId = prata.id;
  s.leagues.push_back(std::move(prata));
  const std::vector<std::string> ranked = tournament::bySeed(db, s.league(top)->clubs);
  for (size_t i = 12; i < ranked.size(); ++i) scenario::addClub(s, prataId, ranked[i]);
  s.league(top)->below = prataId;
  s.league(top)->relegated = 2;
  for (ScenarioCup& c : s.cups)
    if (c.origin == std::string(career::kNationalCupId) + ":BRA") c.sources.push_back({prataId, 0});
  scenario::computeTiers(s);
  std::string err;
  if (!app.scenarios().save(s, &err)) {
    log::error("Tour: cenário de exemplo: %s", err.c_str());
    return {};
  }
  for (const std::string& p : scenario::problems(db, s)) log::error("Tour: cenário de exemplo: %s", p.c_str());
  return s.id;
}

// A career in the sample scenario, with the strongest club of its second
// division.
std::string sampleScenarioCareer(App& app, const std::string& scenarioId) {
  Scenario s;
  std::string err;
  if (!app.scenarios().load(scenarioId, s, &err)) {
    log::error("Tour: carreira no cenário: %s", err.c_str());
    return {};
  }
  const ScenarioLeague* second = nullptr;
  for (const ScenarioLeague& l : s.leagues)
    if (l.tier == 2) second = &l;
  if (!second || second->clubs.empty()) {
    log::error("Tour: carreira no cenário: sem segunda divisão");
    return {};
  }
  NewCareerOptions opt;
  opt.managerName = "Treinador RSF";
  opt.clubId = tournament::bySeed(app.db(), second->clubs).front();
  opt.scenario = s;
  CareerSave c;
  if (!createCareer(app.db(), opt, c, &err) || !app.careers().save(c, &err)) {
    log::error("Tour: carreira no cenário: %s", err.c_str());
    return {};
  }
  return c.id;
}

// The sample career moves on: `matches` of the club's matches simulated (the
// other matches of each day too); -1: to the end of the season; `next`:
// then the next season starts.
void playCareer(App& app, const std::string& id, int matches, bool next = false) {
  CareerSave c;
  std::string err;
  if (!app.careers().load(id, c, &err)) {
    log::error("Tour: carreira de exemplo: %s", err.c_str());
    return;
  }
  career::completeLoad(app.db(), c);
  for (int played = 0; matches < 0 || played < matches;) {
    const career::AdvanceReport r = career::advance(app.db(), c);
    if (r.stop != career::StopReason::MatchDay) break;
    if (!career::simulateMyMatch(app.db(), c)) break;
    ++played;
  }
  if (next && career::seasonOver(c) && !career::startNextSeason(app.db(), c, &err)) log::error("Tour: nova temporada: %s", err.c_str());
  if (!app.careers().save(c, &err)) log::error("Tour: carreira de exemplo: %s", err.c_str());
}

// Files generated by code (imports/SampleFiles) imported through the real
// pipeline, so the customization screens show actual content. Every item is
// labelled "(exemplo)"; the match ball, default boots and whistle chosen for
// the match screenshots are restored when the tour ends.
struct TourSamples {
  std::string texture, whistle, ballModel, bootModel;   // media ids
  std::string classicBall, textureBall, modelBall, boots;  // equipment ids
  std::string adStrip, adEmblem;                         // board ad pictures (files, from TGA and BMP)
};

// Returns a copy: pointers into the library do not survive the next import.
std::optional<MediaItem> importSample(App& app, const std::filesystem::path& file, MediaKind kind, const std::string& label) {
  for (const MediaItem* m : app.media().items(kind))
    if (m->label == label) return *m;
  MediaValidation v = validateMediaFile(file, kind);
  std::string err = v.error;
  if (v.ok && isModelKind(kind) && !probeModelGpu(file, kind, v.probe, &err)) v.ok = false;
  std::optional<MediaItem> item;
  if (v.ok) item = app.media().addFile(file, kind, v.probe, &err);
  if (!item) {
    log::error("Tour: amostra \"%s\": %s", label.c_str(), err.c_str());
    return std::nullopt;
  }
  app.media().rename(item->id, label, &err);
  item->label = label;
  return item;
}

std::string sampleBall(App& app, const std::string& name, const std::function<void(BallDesign&)>& fill) {
  for (const BallDesign& b : app.equipment().balls())
    if (b.name == name) return b.id;
  BallDesign b;
  b.name = name;
  fill(b);
  std::string err;
  std::string id = app.equipment().putBall(b, &err);
  if (id.empty()) log::error("Tour: bola de exemplo: %s", err.c_str());
  return id;
}

TourSamples prepareSamples(App& app) {
  namespace fs = std::filesystem;
  TourSamples out;
  std::error_code ec;
  fs::path dir = fs::temp_directory_path(ec) / "rsf27-tour-samples";
  fs::create_directories(dir, ec);
  std::string err;
  bool files = samples::writeStripesPng(dir / "textura-listras.png", &err) && samples::writeWhistleWav(dir / "apito.wav", &err) &&
               samples::writeBallObj(dir, "bola", &err) && samples::writeBootObj(dir, "chuteira", &err) &&
               samples::writeAdStripTga(dir / "anuncio-faixa.tga", &err) && samples::writeAdEmblemBmp(dir / "anuncio-emblema.bmp", &err);
  if (!files) log::error("Tour: arquivos de exemplo: %s", err.c_str());
  auto id = [](const std::optional<MediaItem>& m) { return m ? m->id : std::string(); };
  auto file = [](const std::optional<MediaItem>& m) { return m ? m->file : std::string(); };
  auto tex = importSample(app, dir / "textura-listras.png", MediaKind::Texture, "Textura listrada (exemplo)");
  auto whistle = importSample(app, dir / "apito.wav", MediaKind::Effect, "Apito sintetizado (exemplo)");
  auto boot = importSample(app, dir / "chuteira.obj", MediaKind::BootModel, "Chuteira laranja (exemplo)");
  auto ball = importSample(app, dir / "bola.obj", MediaKind::BallModel, "Bola de gomos (exemplo)");
  auto adStrip = importSample(app, dir / "anuncio-faixa.tga", MediaKind::AdBoard, "Faixa de anúncio (exemplo)");
  auto adEmblem = importSample(app, dir / "anuncio-emblema.bmp", MediaKind::AdBoard, "Emblema de anúncio (exemplo)");
  // the same emblem as a supporters' banner picture (club editor, crowd tab)
  importSample(app, dir / "anuncio-emblema.bmp", MediaKind::BannerImage, "Emblema da torcida (exemplo)");
  out.adStrip = file(adStrip);
  out.adEmblem = file(adEmblem);
  out.texture = id(tex);
  out.whistle = id(whistle);
  out.bootModel = id(boot);
  out.ballModel = id(ball);
  std::string texFile = file(tex), ballFile = file(ball), bootFile = file(boot);
  out.classicBall = sampleBall(app, "Clássica azul (exemplo)", [](BallDesign& b) {
    b.pattern = BallPattern::Classic;
    b.primary = Rgb{246, 246, 242};
    b.secondary = Rgb{22, 44, 120};
    b.accent = Rgb{240, 180, 40};
  });
  out.textureBall = sampleBall(app, "Listrada com textura (exemplo)", [&](BallDesign& b) { b.texture = texFile; });
  out.modelBall = sampleBall(app, "Bola 3D importada (exemplo)", [&](BallDesign& b) { b.model = ballFile; });
  for (const BootDesign& b : app.equipment().boots())
    if (b.name == "Chuteira 3D laranja (exemplo)") out.boots = b.id;
  if (out.boots.empty() && !bootFile.empty()) {
    BootDesign b;
    b.name = "Chuteira 3D laranja (exemplo)";
    b.model = bootFile;
    b.color = Rgb{242, 108, 20};
    out.boots = app.equipment().putBoots(b, &err);
  }
  fs::remove_all(dir, ec);  // the library keeps its own copies
  return out;
}

// Board ads of the match screenshots (Flamengo x Palmeiras at the Maracanã):
// a list for their league (the strip picture and the competition's name),
// one for the stadium (the emblem as a logo beside a text) and one for the
// home club (a text in its colours, then the strip filling the board).
AdCatalog sampleAds(App& app, const TourSamples& s, AdCatalog ads) {
  const Club* fla = app.db().club("bra-flamengo");
  auto text = [](const char* t, AdColors colors = AdColors::Custom) {
    AdSpec a;
    a.text = t;
    a.colors = colors;
    return a;
  };
  auto picture = [](const std::string& file, AdFit fit, const char* t = "") {
    AdSpec a;
    a.image = file;
    a.fit = fit;
    a.text = t;
    a.background = Rgb{14, 28, 74};
    return a;
  };
  if (fla && !fla->leagueId.empty()) {
    AdList league;
    league.scope = AdScope::Competition;
    league.id = fla->leagueId;
    league.ads = {picture(s.adStrip, AdFit::Contain), text("{competicao}")};
    ads.put(league);
  }
  AdList stadium;
  stadium.scope = AdScope::Stadium;
  stadium.id = "bra-maracana";
  AdSpec emblem = picture(s.adEmblem, AdFit::Contain, "SUA MARCA AQUI");
  emblem.background = Rgb{245, 245, 245};
  emblem.color = Rgb{20, 24, 34};
  stadium.ads = {emblem};
  ads.put(stadium);
  AdList club;
  club.scope = AdScope::Club;
  club.id = "bra-flamengo";
  club.ads = {text("SÓCIO {casa}", AdColors::Home), picture(s.adStrip, AdFit::Cover)};
  ads.put(club);
  return ads;
}

void tourCommand(App& app, std::string_view name, int value) {
  if (!app.top() || !app.top()->tourCommand(name, value))
    log::error("Tour: comando \"%.*s\" ignorado pela tela atual", static_cast<int>(name.size()), name.data());
}

// The shots of a sequence of scenes in the order they are shown (queries of
// the match screen, "cine:<shot>@<seconds>"). The picture of the `k`-th is
// taken once it has been on screen for its time, or as soon as a later one
// is: a shot this match had no reason to show (a card instead of a protest)
// does not use up the wait of all the steps after it.
bool inTurn(App& a, const std::vector<std::string>& seq, size_t k) {
  for (size_t j = k; j < seq.size(); ++j)
    if (matchScreenQuery(a.top(), j == k ? seq[j] : seq[j].substr(0, seq[j].find('@')))) return true;
  return false;
}
const std::vector<std::string> kCardShots = {"cine:card-shown@0.3", "cine:card-reaction@1.0", "cine:card-walk@0.5", "cine-logo",
                                             "cine-replay-seg1@0.8"};
const std::vector<std::string> kClashShots = {"cine:clash-arrives@0.8", "cine:clash-pair@1.6", "cine:clash-grip@0.9", "cine:clash-parted@1.2",
                                              "cine:card-shown@0.4"};
const std::vector<std::string> kFreeKickShots = {"cine:foul-down@1.1", "cine:prep-taker@0.8", "cine:prep-placing@1.0",
                                                 "cine:prep-wall@1.2", "cine:prep-goalview@1.0"};
const std::vector<std::string> kPenaltyShots = {
    "cine:protest-award@0.8", "cine:protest-group@1.0", "cine:protest-reaction@0.8", "cine:protest-walk@0.9",
    "cine-replay-seg1@1.2",   "cine:prep-taker@0.7",    "cine:prep-pickup@0.8",      "cine:prep-placing@0.8",
    "cine:prep-adjust@0.7",   "cine:prep-stepback@0.6", "cine:prep-keeper@0.8",      "cine:prep-tension@1.2",
    "penalty-ring"};
const std::vector<std::string> kCornerShots = {"cine:prep-taker@0.9",    "cine:prep-pickup@0.7", "cine:prep-placing@0.9",
                                               "cine:prep-stepback@0.7", "cine:prep-signal@0.7", "cine:prep-box@1.0"};
const std::vector<std::string> kGoalShots = {"cine:goal-run@0.9", "cine:goal-mates@1.2", "cine:goal-crowd@1.6", "cine-logo",
                                             "cine-replay-seg1@3.2"};

class ScreenshotTour : public AppDriver {
 public:
  explicit ScreenshotTour(std::filesystem::path dir) : dir_(std::move(dir)) {
    steps_ = {
        {"02-menu-principal", [](App& a) { a.resetTo(makeMainMenuScreen()); }, 1.6f},
        {"03-config-video", [](App& a) { a.resetTo(makeSettingsScreen(0)); }, 0.8f},
        {"03b-config-graficos", [](App& a) { a.resetTo(makeSettingsScreen(1)); }, 0.8f},
        {"04-config-audio", [](App& a) { a.resetTo(makeSettingsScreen(2)); }, 0.8f},
        {"05-config-controles", [](App& a) { a.resetTo(makeSettingsScreen(3)); }, 0.8f},
        {"06-config-partida", [](App& a) { a.resetTo(makeSettingsScreen(4)); }, 0.8f},
        // the extended scenes (official Etapa 3, item 6.5): the option and what it does
        {"06-config-partida-cenas-estendidas", [](App&) { ui().setFocus(wid("set.extended")); }, 0.5f,
         [](App&) { return ui().isFocused(wid("set.extended")); }},
        {"06b-config-camera-hud", [](App& a) { a.resetTo(makeSettingsScreen(5)); }, 0.8f},
        {"07-config-sobre", [](App& a) { a.resetTo(makeSettingsScreen(6)); }, 0.8f},
        {"08-pr-liga", [](App& a) { a.resetTo(makeQuickMatchLeagueScreen()); }, 0.8f},
        {"09-pr-clubes", [](App& a) { a.resetTo(makeTeamSelectScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        {"10-pr-uniformes", [](App& a) { a.resetTo(makeKitSelectScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        {"11-pr-escalacao", [](App& a) { a.resetTo(makeLineupScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        // (item 3.2) a midfielder dragged to the middle of the back line:
        // the zones, "4-3-3 » 5-2-3"; dropped: "Posição identificada: ZAG"
        {"11b-pr-escalacao-arrastando", [](App& a) { tourCommand(a, "drag-to-back-line", 5); }, 0.5f},
        {"11c-pr-escalacao-posicao-identificada", [](App& a) { tourCommand(a, "drop", 0); }, 0.6f},
        {"12-pr-prejogo", [](App& a) { a.resetTo(makePreMatchScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        {"13-carreira-menu", [this](App& a) { careerId_ = sampleCareer(a); a.resetTo(makeCareerMenuScreen()); }, 0.8f},
        {"14-carreira-nova-liga", [](App& a) { a.resetTo(makeNewCareerScreen(0)); }, 0.8f},
        {"15-carreira-nova-clube", [](App& a) { a.resetTo(makeNewCareerScreen(1, "eng-arsenal")); }, 0.8f},
        {"16-carreira-nova-config", [](App& a) { a.resetTo(makeNewCareerScreen(2, "eng-arsenal")); }, 0.8f},
        {"17-hub-central", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central)); }, 0.8f},
        {"18-hub-elenco", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Squad)); }, 0.8f},
        {"19-hub-temporada", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Season)); }, 0.8f},
        {"20-hub-escritorio", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Office)); }, 0.8f},
        // (official Etapa 3, items 2.2 to 2.6) the sponsors' offers, the training plan
        {"20b-hub-patrocinios", [](App& a) { tourCommand(a, "office-view", 1); }, 0.8f},
        {"21-hub-treinos", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Development)); }, 0.8f},
        // the season (official Etapa 3, item 2.1): AVANÇAR to the match day,
        // the match simulated and its report, the competitions' tables, the
        // match played in 3D (lineup, pre-match), the season's end, the history
        {"21a-hub-dia-de-jogo",
         [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central, CareerHubAction::Advance)); }, 1.0f},
        {"21a2-hub-coletiva-pre-jogo", [](App& a) { tourCommand(a, "press", 0); }, 0.8f},
        {"21b-hub-resultado",
         [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central, CareerHubAction::SimulateToday)); }, 1.0f},
        {"21c-hub-central-apos-jogo", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central)); }, 0.8f},
        {"21d-hub-temporada-liga",
         [this](App& a) {
           playCareer(a, careerId_, 14);
           a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Season, CareerHubAction::None, 0));
         },
         1.0f},
        {"21e-hub-temporada-internacional",
         [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Season, CareerHubAction::None, 1)); }, 0.8f},
        {"21f-hub-temporada-copa-nacional",
         [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Season, CareerHubAction::None, 2)); }, 0.8f},
        {"21g-carreira-escalacao",
         [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central, CareerHubAction::PlayToday)); }, 1.2f},
        {"21h-carreira-prejogo",
         [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central, CareerHubAction::PreMatchToday)); }, 1.2f},
        {"21i-hub-fim-de-temporada",
         [this](App& a) {
           playCareer(a, careerId_, -1);
           a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central, CareerHubAction::Advance));
         },
         1.0f},
        {"21j-hub-historico",
         [this](App& a) {
           playCareer(a, careerId_, 0, true);
           a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Season, CareerHubAction::None, 99));
         },
         1.0f},
        {"21k-hub-nova-temporada", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central)); }, 0.8f},
        // the market of the new season's window, the news, the sponsors, the training after a season
        {"21l-hub-mercado", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Market)); }, 0.8f},
        {"21m-hub-mercado-proposta", [](App& a) { tourCommand(a, "offer", 0); }, 0.8f},
        {"21n-hub-mercado-negociacoes", [](App& a) { tourCommand(a, "market-view", 2); }, 0.8f},
        {"21o-hub-mercado-contratos", [](App& a) { tourCommand(a, "market-view", 3); }, 0.8f},
        {"21p-hub-mercado-movimentacoes",
         [](App& a) {
           tourCommand(a, "market-view", 4);
           tourCommand(a, "moves-all", 1);
         },
         0.8f},
        {"21q-hub-noticias", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::News)); }, 0.8f},
        {"21r-hub-escritorio-nova-temporada", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Office)); }, 0.8f},
        {"21s-hub-patrocinios-nova-temporada", [](App& a) { tourCommand(a, "office-view", 1); }, 0.8f},
        {"21t-hub-treinos-nova-temporada", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Development)); }, 0.8f},
        // the tournament mode (official Etapa 3, item 3): the menu, the
        // creator's tabs (a model of the game applied, its 3D trophy), a
        // groups + knockout tournament played round by round to the champion
        {"21u-torneio-menu", [this](App& a) { tournamentId_ = sampleTournament(a); a.resetTo(makeTournamentMenuScreen()); }, 0.8f},
        {"21v-torneio-criador-modelos", [](App& a) { a.resetTo(makeTournamentCreatorScreen({}, 0)); }, 0.8f},
        {"21w-torneio-criador-identidade", [](App& a) { tourCommand(a, "preset", -1); tourCommand(a, "tab", 1); }, 1.5f},
        {"21x-torneio-criador-regras", [](App& a) { tourCommand(a, "tab", 2); }, 0.8f},
        {"21y-torneio-criador-participantes", [](App& a) { tourCommand(a, "source", 1); tourCommand(a, "tab", 3); }, 0.8f},
        {"21z-torneio-criador-final", [](App& a) { tourCommand(a, "tab", 4); }, 0.8f},
        {"21za-torneio-rodada", [this](App& a) { a.resetTo(makeTournamentHubScreen(tournamentId_)); }, 0.8f},
        {"21za2-torneio-escalacao", [](App& a) { tourCommand(a, "play", 0); }, 1.0f},
        {"21zb-torneio-rodada-simulada",
         [this](App& a) { a.resetTo(makeTournamentHubScreen(tournamentId_, 0, TournamentHubAction::SimulateRound)); }, 0.8f},
        {"21zc-torneio-resultado", [](App& a) { tourCommand(a, "result", 0); }, 0.8f},
        {"21zd-torneio-grupos", [](App& a) { tourCommand(a, "close-dialogs", 0); tourCommand(a, "simulate-days", 3); tourCommand(a, "tab", 1); }, 0.8f},
        {"21ze-torneio-jogos", [](App& a) { tourCommand(a, "tab", 3); }, 0.8f},
        {"21zf-torneio-artilharia", [](App& a) { tourCommand(a, "tab", 4); }, 0.8f},
        {"21zg-torneio-mata-mata", [](App& a) { tourCommand(a, "simulate-days", 4); tourCommand(a, "tab", 2); }, 0.8f},
        {"21zg2-torneio-rodada-mata-mata", [](App& a) { tourCommand(a, "tab", 0); }, 0.8f},
        {"21zh-torneio-campeao", [](App& a) { tourCommand(a, "simulate-all", 0); }, 3.0f},
        {"21zi-torneio-encerrado", [this](App& a) { a.resetTo(makeTournamentHubScreen(tournamentId_)); }, 0.8f},
        // the scenario creator (Etapa 3, item 4) and a career in a scenario (item 2.7)
        {"21zj-cenarios-menu", [this](App& a) { scenarioId_ = sampleScenario(a); a.resetTo(makeScenarioMenuScreen()); }, 0.8f},
        {"21zk-cenario-geral", [this](App& a) { a.resetTo(makeScenarioEditorScreen(ScenarioStart::Open, scenarioId_, 0)); }, 0.8f},
        {"21zl-cenario-ligas", [](App& a) { tourCommand(a, "league", 0); tourCommand(a, "tab", 1); }, 0.8f},
        {"21zm-cenario-ligas-divisoes", [](App& a) { tourCommand(a, "leaguesub", 1); }, 0.8f},
        {"21zn-cenario-segunda-divisao", [](App& a) { tourCommand(a, "league", 3); tourCommand(a, "leaguesub", 1); }, 0.8f},
        {"21zo-cenario-clubes", [](App& a) { tourCommand(a, "league", 3); tourCommand(a, "source", 1); tourCommand(a, "tab", 2); }, 0.8f},
        {"21zp-cenario-competicoes", [](App& a) { tourCommand(a, "cup", 0); tourCommand(a, "tab", 3); }, 0.8f},
        {"21zq-cenario-competicao-regras", [](App& a) { tourCommand(a, "cupsub", 1); }, 0.8f},
        {"21zr-cenario-participantes", [](App& a) { tourCommand(a, "league", 3); tourCommand(a, "cupsub", 2); }, 0.8f},
        {"21zs-cenario-novo-do-jogo", [](App& a) { a.resetTo(makeScenarioEditorScreen(ScenarioStart::Game)); tourCommand(a, "tab", 1); }, 0.8f},
        {"21zt-cenario-em-branco", [](App& a) { a.resetTo(makeScenarioEditorScreen(ScenarioStart::Blank)); tourCommand(a, "tab", 1); }, 0.8f},
        {"21zu-carreira-nova-cenario", [this](App& a) { a.resetTo(makeNewCareerScreen(0, {}, scenarioId_)); }, 0.8f},
        {"21zv-carreira-cenario-hub",
         [this](App& a) { scenarioCareerId_ = sampleScenarioCareer(a, scenarioId_); a.resetTo(makeCareerHubScreen(scenarioCareerId_, CareerHubTab::Season)); },
         1.0f},
        {"21zw-carreira-cenario-acesso",
         [this](App& a) {
           playCareer(a, scenarioCareerId_, -1, true);
           a.resetTo(makeCareerHubScreen(scenarioCareerId_, CareerHubTab::Central));
         },
         1.0f},
        {"22-personalizacao",
         [this](App& a) {
           samples_ = prepareSamples(a);
           // the match screenshots use the sample ball, boots and whistle
           if (!equipmentSaved_) {
             ballBefore_ = a.equipment().matchBall();
             bootsBefore_ = a.equipment().defaultBoots();
             whistleBefore_ = a.media().slot(slots::kSfxWhistle);
             equipmentSaved_ = true;
           }
           std::string err;
           // the board ads of the editors' previews and of the match; the
           // player's own ads.json comes back exactly as it was at the end
           if (!adsSaved_) {
             adsBefore_ = a.db().ads();
             adsFile_ = a.db().adsFile();
             for (int k = 0; k < 2; ++k) {
               std::filesystem::path f = k == 0 ? adsFile_ : std::filesystem::path(adsFile_.string() + ".bak");
               std::vector<unsigned char>& bytes = adsBytes_[static_cast<size_t>(k)];
               bytes.clear();
               hadAdsFile_[static_cast<size_t>(k)] = std::filesystem::exists(f) && readFileBytes(f, bytes);
             }
             adsSaved_ = true;
           }
           if (!a.db().saveAds(sampleAds(a, samples_, adsBefore_), &err)) log::error("Tour: placas de exemplo: %s", err.c_str());
           a.equipment().setMatchBall(samples_.classicBall, &err);
           a.equipment().setDefaultBoots(samples_.boots, &err);
           if (const MediaItem* w = a.media().find(samples_.whistle)) a.media().assignSlot(slots::kSfxWhistle, w->file, &err);
           a.resetTo(makeCustomizeMenuScreen());
         },
         0.8f},
        {"22a-midia-imagens", [this](App& a) { a.resetTo(makeMediaManagerScreen(MediaManagerTab::Images, samples_.texture)); }, 0.8f},
        {"22b-midia-audio", [this](App& a) { a.resetTo(makeMediaManagerScreen(MediaManagerTab::Audio, samples_.whistle)); }, 0.8f},
        {"22c-midia-modelos", [this](App& a) { a.resetTo(makeMediaManagerScreen(MediaManagerTab::Models, samples_.bootModel)); }, 1.5f},
        {"22d-midia-sistema", [](App& a) { a.resetTo(makeMediaManagerScreen(MediaManagerTab::System)); }, 0.8f},
        {"22e-equip-bola", [this](App& a) { a.resetTo(makeEquipmentScreen(0, samples_.classicBall)); }, 1.0f},
        {"22f-equip-bola-textura", [this](App& a) { a.resetTo(makeEquipmentScreen(0, samples_.textureBall)); }, 1.0f},
        {"22g-equip-bola-3d", [this](App& a) { a.resetTo(makeEquipmentScreen(0, samples_.modelBall)); }, 1.0f},
        {"22h-equip-chuteira", [this](App& a) { a.resetTo(makeEquipmentScreen(1, samples_.boots)); }, 1.5f},
        {"22i-estadios", [](App& a) { a.resetTo(makeStadiumListScreen()); }, 0.8f},
        {"22j-estadio-editor", [](App& a) { a.resetTo(makeStadiumEditorScreen("bra-maracana")); }, 2.5f},
        {"22k-estadio-tv", [](App& a) { tourCommand(a, "view", 1); }, 1.5f},
        {"22l-estadio-torcida", [](App& a) { tourCommand(a, "view", 2); }, 1.5f},
        {"22m-estadio-estrutura", [](App& a) { tourCommand(a, "tab", 1); tourCommand(a, "night", 1); }, 2.5f},
        {"22n-clubes", [](App& a) { a.resetTo(makeClubBrowserScreen()); }, 0.8f},
        {"22o-clube-identidade", [](App& a) { a.resetTo(makeClubEditorScreen("bra-flamengo")); }, 0.8f},
        {"22p-clube-uniformes", [](App& a) { tourCommand(a, "tab", 1); tourCommand(a, "kit", 1); }, 1.5f},
        {"22q-clube-estadio", [](App& a) { tourCommand(a, "tab", 2); }, 2.5f},
        {"22r-clube-torcida",
         [](App& a) {
           tourCommand(a, "tab", 3);
           tourCommand(a, "add-banner", 0);
           tourCommand(a, "add-banner", 0);
           tourCommand(a, "banner-image", 0);  // picture and text: the emblem beside the club name
         },
         3.0f},
        {"22s-clube-sons", [](App& a) { tourCommand(a, "tab", 4); }, 0.8f},
        {"22t-clube-novo", [](App& a) { a.resetTo(makeClubEditorScreen({})); }, 0.8f},
        // Player editor: data, attributes, face (drawn / AI), painted hair, body.
        {"22u-jogador-dados", [](App& a) { a.resetTo(makePlayerEditorScreen("bra-flamengo", "pedro-1997")); }, 2.0f},
        {"22v-jogador-atributos", [](App& a) { tourCommand(a, "tab", 1); }, 0.8f},
        {"22w-jogador-rosto", [](App& a) { tourCommand(a, "tab", 2); }, 1.5f},
        {"22x-jogador-ia", [](App& a) { tourCommand(a, "face-mode", 2); }, 0.8f},
        {"22y-jogador-cabelo",
         [](App& a) {
           tourCommand(a, "face-mode", 0);
           tourCommand(a, "tab", 3);
           tourCommand(a, "paint-demo", 0);
           tourCommand(a, "yaw", 35);
           tourCommand(a, "pitch", 30);
         },
         1.5f},
        {"22z-jogador-corpo",
         [](App& a) {
           tourCommand(a, "tab", 4);
           tourCommand(a, "view", 1);
           tourCommand(a, "yaw", 0);
           tourCommand(a, "pitch", 4);
         },
         2.0f},
        {"22za-clube-elenco", [](App& a) { a.resetTo(makeClubEditorScreen("bra-flamengo", ClubEditorTab::Squad)); }, 1.5f},
        {"22zb-jogadores", [](App& a) { a.resetTo(makePlayerBrowserScreen()); }, 1.5f},
        {"22zc-jogador-novo", [](App& a) { a.resetTo(makePlayerEditorScreen("bra-palmeiras", {})); }, 1.5f},
        // the example player is saved through the editor and shows up in the squad
        {"22zd-jogador-salvo",
         [](App& a) {
           tourCommand(a, "demo-player", 0);
           tourCommand(a, "save", 0);
         },
         1.0f},
        {"22ze-elenco-com-novo", [](App& a) { a.resetTo(makeClubEditorScreen("bra-palmeiras", ClubEditorTab::Squad)); }, 1.5f},
        // board ads (Etapa 3, item 8): the league's list with the strip
        // picture (imported from a TGA), the stadium's with the emblem (from
        // a BMP) beside a text, the 8 slots of an example match; the default
        // list empty (the game's own list fills the free slots)
        {"22zf-placas-competicao",
         [](App& a) {
           const Club* fla = a.db().club("bra-flamengo");
           a.resetTo(makeAdBoardsScreen(1, fla ? fla->leagueId : std::string()));
         },
         1.2f},
        {"22zg-placas-estadio", [](App& a) { a.resetTo(makeAdBoardsScreen(3, "bra-maracana")); }, 1.2f},
        {"22zh-placas-clube", [](App& a) { a.resetTo(makeAdBoardsScreen(2, "bra-flamengo")); }, 1.2f},
        {"22zi-placas-clube-imagem", [](App& a) { tourCommand(a, "slot", 1); }, 0.8f},
        {"22zj-placas-padrao", [](App& a) { a.resetTo(makeAdBoardsScreen(0)); }, 1.0f},
        // Match: presentation (normal length), play, penalty, pause, half time, full time.
        {"23-partida-estadio",
         [this](App& a) {
           // the tour changes the presentation length; the user's value comes back at the end
           if (!introSaved_) introBefore_ = a.settings().introLength, introSaved_ = true;
           a.settings().introLength = "normal";
           a.resetTo(makeMatchScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras")));
         },
         2.0f},
        {"24-partida-entrada", [](App&) {}, 3.5f},
        {"25-partida-entrada-2", [](App&) {}, 4.5f},
        {"26-partida-escalacao", [](App&) {}, 2.5f},
        {"27-partida-escalacao-2", [](App&) {}, 3.2f},
        {"28-partida-inicio", [](App& a) { matchScreenCommand(a.top(), "skip-intro"); }, 3.0f},
        // the player's kick-off taken (the match under way for the scenes below)
        {"29-partida-jogo", [](App&) {}, 6.0f,
         [](App& a) {
           matchScreenCommand(a.top(), "kick-off");
           return matchScreenQuery(a.top(), "phase-play");
         }},
        // cinematic scenes (Etapa 3, item 2): a foul by the player's team in
        // midfield and the yellow card: the card held up over the player's
        // shoulder, his reaction close up, him walking back; the foul again
        // (the transition with the competition's logo, the reverse angle in
        // slow motion); back to the game
        {"29i-cena-cartao-amarelo",
         [](App& a) { matchScreenCommand(a.top(), "cine-full"); }, 0.3f,
         [](App& a) {
           if (matchScreenQuery(a.top(), "phase-play")) matchScreenCommand(a.top(), "foul-card");
           return inTurn(a, kCardShots, 0);
         }},
        {"29i2-cena-cartao-reacao", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCardShots, 1); }},
        {"29i3-cena-cartao-afastando", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCardShots, 2); }},
        {"29i4-cena-replay-falta-transicao", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCardShots, 3); }},
        {"29i5-cena-replay-falta", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCardShots, 4); }},
        {"29i6-cena-cartao-fim", [](App&) {}, 0.3f,
         [](App& a) { return matchScreenQuery(a.top(), "cine-idle") && matchScreenQuery(a.top(), "phase-play"); }},
        // a red card (more dramatic): the card, then the long lens from ahead
        // of him walking off and the wide shot from behind; skipped (after
        // the 2.5 s it cannot be): the foul again; skipped again: the game
        {"29j-cena-expulsao", [](App&) {}, 0.3f,
         [](App& a) {
           if (matchScreenQuery(a.top(), "phase-play")) matchScreenCommand(a.top(), "foul-red");
           return matchScreenQuery(a.top(), "cine:card-shown@0.3");
         }},
        {"29j2-cena-expulsao-saindo", [](App&) {}, 0.0f, [](App& a) { return matchScreenQuery(a.top(), "cine:card-sentoff@1.5"); }},
        {"29j3-cena-expulsao-saindo-2", [](App&) {}, 0.0f, [](App& a) { return matchScreenQuery(a.top(), "cine:card-sentoff@4.2"); }},
        {"29j4-cena-expulsao-pulada-replay", [](App& a) { matchScreenCommand(a.top(), "cine-skip"); }, 0.0f,
         [](App& a) { return matchScreenQuery(a.top(), "cine-replay-seg1@0.5"); }},
        {"29j5-cena-replay-pulado",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-skip");
         },
         1.0f},
        // the rare confrontation before a straight red, for the opponents: a
        // teammate of the one brought down comes for the offender, the shove,
        // the shirts grabbed, the referee between them, the card
        {"29j6-cena-confronto-chegada", [](App&) {}, 0.3f,
         [](App& a) {
           matchScreenCommand(a.top(), "kick-off");
           if (matchScreenQuery(a.top(), "phase-play") && matchScreenQuery(a.top(), "cine-idle")) matchScreenCommand(a.top(), "foul-clash");
           return inTurn(a, kClashShots, 0);
         }},
        {"29j7-cena-confronto-frente-a-frente", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kClashShots, 1); }},
        {"29j8-cena-confronto-agarrados", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kClashShots, 2); }},
        {"29j9-cena-confronto-separados", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kClashShots, 3); }},
        {"29j9b-cena-confronto-cartao", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kClashShots, 4); }},
        // opponents' restarts with the player's man next to the ball (while the
        // teams are still in their halves): he is walked out of the 9.15 m
        // circle / the penalty area, and the wall forms, before the kick
        {"29a-partida-falta-adversario",
         [](App& a) {
           // (the set pieces of Etapa 2.5 as they were: no scenes)
           matchScreenCommand(a.top(), "cine-skip");
           matchScreenCommand(a.top(), "cine-stop");
           matchScreenCommand(a.top(), "cine-off");
           matchScreenCommand(a.top(), "free-kick");
         },
         7.5f},
        {"29b-partida-tiro-de-meta-adversario", [](App& a) { matchScreenCommand(a.top(), "goal-kick"); }, 2.5f},
        // the player's direct free kick (Etapa 3): the camera behind the ball,
        // the wall forming, the panel; then the cursor on the far top corner
        // and the trajectory the shot would take
        {"29c-partida-falta-cobrador", [](App& a) { matchScreenCommand(a.top(), "free-kick-mine"); }, 2.6f},
        {"29d-partida-falta-mira", [](App& a) { matchScreenCommand(a.top(), "aim-goal"); }, 0.6f},
        {"29e-partida-falta-efeito", [](App& a) { matchScreenCommand(a.top(), "free-kick-spin"); }, 0.5f},
        {"29f-partida-falta-corrida", [](App& a) { matchScreenCommand(a.top(), "free-kick-shoot"); }, 0.5f},
        {"29g-partida-falta-bola", [](App&) {}, 0.9f},
        {"29h-partida-falta-desfecho", [](App&) {}, 1.0f},
        // a free kick to shoot from, presented: the player brought down and
        // the referee, the taker going to the ball, the ball put down on the
        // spot, the wall and the keeper from behind it; then the free-kick
        // camera (the aim view) cuts in
        // (its extended scene, official Etapa 3 item 6.5: the wall seen from
        // the goal before the free-kick camera)
        {"29k-cena-falta-derrubado",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-stop");
           matchScreenCommand(a.top(), "cine-full");
           matchScreenCommand(a.top(), "ext-always");
         },
         0.0f,
         [](App& a) {
           // with the ball back in play (a restart of the player's taken), the foul
           matchScreenCommand(a.top(), "kick-off");
           if (matchScreenQuery(a.top(), "phase-play")) matchScreenCommand(a.top(), "foul-fk");
           return inTurn(a, kFreeKickShots, 0);
         }},
        // (each shot of the preparation stays at least 1 s, the ball put down 1.4 s)
        {"29k2-cena-falta-cobrador", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kFreeKickShots, 1); }},
        {"29k3-cena-falta-bola", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kFreeKickShots, 2); }},
        {"29k4-cena-falta-barreira", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kFreeKickShots, 3); }},
        {"29k4b-cena-falta-barreira-do-gol", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kFreeKickShots, 4); }},
        {"29k5-cena-falta-mira", [](App&) {}, 1.0f, [](App& a) { return matchScreenQuery(a.top(), "cine-idle"); }},
        // the player's penalty (Etapa 3, item 3.3): the walk to the mark of
        // the taker's own style, the circle pulsing round the ball and the
        // slim bar at the bottom; the cursor on the far top corner and the
        // stutter chosen; the shot released in the green, the run-up with the
        // stop, and how it ends
        // its presentation first, always (item 10.3), given for a foul in the
        // box: the defenders contesting it with the referee (official Etapa
        // 3, item 6.2: the award, the group round him, one of them close, the
        // referee walking away); then the taker going to the ball, picking it
        // up, putting it on the spot, squaring up, back to his mark, the
        // keeper on his line and the two of them waiting (item 6.4)
        // (a penalty is always one of the important moments, item 6.5: the
        // foul again after the protest, then the preparation)
        {"30-partida-penalti-cena-reclamacao",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-stop");
           matchScreenCommand(a.top(), "cine-full");
           matchScreenCommand(a.top(), "ext-important");
         },
         0.0f,
         [](App& a) {
           // with the ball back in play (the player's free kick taken), the foul
           matchScreenCommand(a.top(), "kick-off");
           if (matchScreenQuery(a.top(), "phase-play")) matchScreenCommand(a.top(), "foul-penalty");
           // (a defender may bring him down on his own before that, and be
           // booked: that foul has a card to show and no protest. Its scene is
           // cut short, and the run at the box is set up again)
           for (const char* card : {"cine:card-shown", "cine:card-reaction", "cine:card-walk", "cine:card-sentoff", "cine-replay-seg1"})
             if (matchScreenQuery(a.top(), card)) {
               matchScreenCommand(a.top(), "cine-stop");
               return false;
             }
           return matchScreenQuery(a.top(), kPenaltyShots[0]);
         },
         60.0f},
        {"30-partida-penalti-cena-reclamacao-grupo", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 1); }},
        {"30-partida-penalti-cena-reclamacao-close", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 2); }},
        {"30-partida-penalti-cena-reclamacao-arbitro", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 3); }},
        {"30-partida-penalti-cena-replay", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 4); }},
        // (a taker already by the ball has no walk to it: straight to picking it up)
        {"30-partida-penalti-cena-cobrador", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 5); }},
        {"30-partida-penalti-cena-bola-nas-maos", [](App&) {}, 0.0f,
         [](App& a) {
           return (matchScreenQuery(a.top(), "cine:prep-pickup@0.8") && matchScreenQuery(a.top(), "ball-in-hands")) || inTurn(a, kPenaltyShots, 7);
         }},
        {"30-partida-penalti-cena-bola", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 7); }},
        {"30-partida-penalti-cena-ajuste", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 8); }},
        {"30-partida-penalti-cena-recuo", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 9); }},
        {"30-partida-penalti-cena-goleiro", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 10); }},
        {"30-partida-penalti-cena-tensao", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kPenaltyShots, 11); }},
        {"30-partida-penalti", [](App&) {}, 0.5f, [](App& a) { return matchScreenQuery(a.top(), "penalty-ring"); }},
        {"30a-partida-penalti-mira",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-off");
           matchScreenCommand(a.top(), "aim-goal");
           matchScreenCommand(a.top(), "penalty-stutter");
         },
         0.6f},
        {"30a2-partida-penalti-paradinha", [](App& a) { matchScreenCommand(a.top(), "penalty-shoot"); }, 0.85f},
        {"30a3-partida-penalti-desfecho", [](App&) {}, 1.4f},
        // physical contact (official Etapa 3, items 8.3, 8.4 and 12): the
        // player's forward brought down from behind running with the ball
        // (the foul given, no card: the main camera on the spot); he falls
        // by the physics of the fall, lies on the grass and gets up from
        // where the fall left him
        {"30a4-partida-contato-queda", [](App& a) { matchScreenCommand(a.top(), "cine-off"); }, 0.0f,
         [](App& a) {
           // with the ball back in play (the restart after the penalty taken), the contact
           matchScreenCommand(a.top(), "kick-off");
           if (matchScreenQuery(a.top(), "phase-play") && matchScreenQuery(a.top(), "camera-main")) matchScreenCommand(a.top(), "knock-down");
           return matchScreenQuery(a.top(), "down-fall@0.3");
         }},
        {"30a5-partida-contato-no-chao", [](App&) {}, 0.0f, [](App& a) { return matchScreenQuery(a.top(), "down-fall@1.5"); }},
        {"30a6-partida-contato-levantando", [](App&) {}, 0.0f, [](App& a) { return matchScreenQuery(a.top(), "down-getup@0.35"); }},
        {"30a7-partida-contato-de-pe", [](App&) {}, 0.0f, [](App& a) { return matchScreenQuery(a.top(), "down-getup@0.7"); }},
        // a corner presented (item 10.2; official Etapa 3, item 6.3): the
        // hand-held camera on the taker already by the flag, the ball picked
        // up there and put down in the arc, his steps back, the arm raised
        // to the box; then the corner camera
        // (its extended scene, item 6.5: then the box waiting for it)
        {"30b-partida-escanteio-cena",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-stop");
           matchScreenCommand(a.top(), "cine-full");
           matchScreenCommand(a.top(), "ext-always");
           matchScreenCommand(a.top(), "cine-present-next");
           matchScreenCommand(a.top(), "corner");
         },
         0.5f, [](App& a) { return inTurn(a, kCornerShots, 0); }},
        {"30b-partida-escanteio-cena-bola-nas-maos", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCornerShots, 1); }},
        {"30b-partida-escanteio-cena-bola", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCornerShots, 2); }},
        {"30b-partida-escanteio-cena-recuo", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCornerShots, 3); }},
        {"30b-partida-escanteio-cena-braco", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCornerShots, 4); }},
        {"30b-partida-escanteio-cena-area", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kCornerShots, 5); }},
        {"30b-partida-escanteio", [](App&) {}, 3.0f, [](App& a) { return matchScreenQuery(a.top(), "cine-idle"); }},
        // corner cameras (Etapa 2.5, item 10): the taker, the ball and the box
        // on screen on either side of the pitch
        {"30b2-partida-escanteio-lado-oposto",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-off");
           matchScreenCommand(a.top(), "ext-important");
           matchScreenCommand(a.top(), "corner-far");
         },
         4.0f},
        // the goal (items 3, 7 and 11; official Etapa 3, item 6.1 and bug 1 of
        // item 9): the card under the scoreboard (GOL! and the club, then the
        // scorer) over the camera after the scorer, the player's to run where
        // he wants (the key to celebrate shown); the key: his celebration
        // there; his teammates round him; the fans; the transition with the
        // competition's logo; the goal again; back to the kick-off
        {"30c-partida-gol",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-stop");
           matchScreenCommand(a.top(), "cine-full");
         },
         0.0f,
         [](App& a) {
           // with the ball back in play (a restart of the player's taken), a
           // real strike into the far corner: its replay has a shot to show
           matchScreenCommand(a.top(), "kick-off");
           if (matchScreenQuery(a.top(), "phase-play")) matchScreenCommand(a.top(), "goal-strike");
           return inTurn(a, kGoalShots, 0);
         }},
        {"30d-partida-gol-painel", [](App&) {}, 2.4f},
        {"30d1-partida-gol-comemoracao", [](App& a) { matchScreenCommand(a.top(), "celebrate"); }, 1.3f},
        {"30d2-cena-gol-companheiros", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kGoalShots, 1); }},
        {"30d3-cena-gol-torcida", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kGoalShots, 2); }},
        {"30d4-cena-gol-transicao", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kGoalShots, 3); }},
        // (the close-up plays the strike from 0.9 s before it at 0.35x: 2.6 s
        // in, the tour's striker has just been put at his spot; at 3.2 s,
        // a fifth of a second after the strike, the shot is going in past
        // the keeper's dive)
        {"30d5-cena-replay-gol", [](App&) {}, 0.0f, [](App& a) { return inTurn(a, kGoalShots, 4); }},
        {"30d6-cena-replay-gol-fim", [](App&) {}, 0.4f,
         [](App& a) { return matchScreenQuery(a.top(), "cine-idle") && matchScreenQuery(a.top(), "phase-play"); }},
        // the other side scores, in its extended scene (item 6.5): the
        // scorer, then the player's beaten keeper and defenders, the scorer
        // again; the fans a little longer; skipped to the replay and back
        {"30d7-cena-gol-sofrido",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-full");
           matchScreenCommand(a.top(), "ext-always");
         },
         0.0f,
         [](App& a) {
           if (matchScreenQuery(a.top(), "phase-play")) matchScreenCommand(a.top(), "goal-strike-cpu");
           return matchScreenQuery(a.top(), "cine:goal-conceded@1.0");
         }},
        {"30d8-cena-gol-sofrido-torcida", [](App&) {}, 0.0f, [](App& a) { return matchScreenQuery(a.top(), "cine:goal-crowd@3.6"); }},
        {"30d9-cena-gol-sofrido-pulado",
         [](App& a) {
           matchScreenCommand(a.top(), "cine-skip");
           matchScreenCommand(a.top(), "ext-important");
         },
         0.0f,
         [](App& a) {
           if (matchScreenQuery(a.top(), "cine:replay-broadcast@0.5")) matchScreenCommand(a.top(), "cine-skip");
           return matchScreenQuery(a.top(), "cine-idle") && matchScreenQuery(a.top(), "phase-play");
         }},
        // the chance of the match missed (item 13.1): low and close, the
        // black bars and the darkened edges; skipped, the goal kick
        {"30e-cena-chance-decisiva", [](App&) {}, 0.0f,
         [](App& a) {
           matchScreenCommand(a.top(), "kick-off");
           if (matchScreenQuery(a.top(), "phase-play") && matchScreenQuery(a.top(), "cine-idle"))
             matchScreenCommand(a.top(), "miss-decisive");
           return matchScreenQuery(a.top(), "cine:miss-decisive@1.8");
         }},
        {"30e2-cena-chance-decisiva-pulada", [](App& a) { matchScreenCommand(a.top(), "cine-skip"); }, 0.6f},
        {"31-partida-pausa",
         [](App& a) {
           // (the tactics and the substitution as they were: no scenes)
           matchScreenCommand(a.top(), "cine-stop");
           matchScreenCommand(a.top(), "cine-off");
           matchScreenCommand(a.top(), "pause");
         },
         0.4f},
        {"31b-partida-camera-hud", [](App& a) { matchScreenCommand(a.top(), "view-options"); }, 0.5f},
        // tactics in the pause (Etapa 3): the board with a central midfielder
        // chosen (roles, bench); his place dragged forward with a role picked;
        // a substitute asked for him; the stoppage where he walks off by the
        // nearest line, and the substitute coming on at the halfway line
        {"31c-partida-tatica",
         [](App& a) {
           a.closeDialogs();
           matchScreenCommand(a.top(), "tactics");
         },
         0.6f},
        // (item 3.2) the midfielder dragged to the middle of the back line:
        // the zones of the pitch, the one under him lit, "4-3-3 » 5-2-3";
        // dropped there: "Posição identificada: ZAG"
        {"31c2-partida-tatica-arrastando", [](App& a) { matchScreenCommand(a.top(), "tactics-zones"); }, 0.4f},
        {"31c3-partida-tatica-posicao-identificada", [](App& a) { matchScreenCommand(a.top(), "tactics-drop"); }, 0.4f},
        {"31d-partida-tatica-ajustada", [](App& a) { matchScreenCommand(a.top(), "tactics-drag"); }, 0.4f},
        {"31e-partida-substituicao-pedida", [](App& a) { matchScreenCommand(a.top(), "tactics-sub"); }, 0.4f},
        {"31f-partida-substituicao-saida",
         [](App& a) {
           a.closeDialogs();
           matchScreenCommand(a.top(), "resume");
           matchScreenCommand(a.top(), "sub-stoppage");
         },
         3.0f},
        // the substitute comes on at the halfway line and his card opens
        // under the scoreboard: green arrow up, who comes on; red arrow
        // down, who goes off
        {"31g-partida-substituicao-entrada", [](App&) {}, 0.3f, [](App& a) { return matchScreenQuery(a.top(), "sub-card"); }},
        {"31h-partida-substituicao-cartao", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "sub-card-open"); }},
        {"32-partida-intervalo",
         [](App& a) {
           a.closeDialogs();
           matchScreenCommand(a.top(), "half-time");
         },
         3.5f},
        {"33-partida-fim", [](App& a) { matchScreenCommand(a.top(), "full-time"); }, 4.0f},
        // CPU x CPU without presentation: the match plays by itself.
        {"34-cpu-jogo-1",
         [this](App& a) {
           if (!introSaved_) introBefore_ = a.settings().introLength, introSaved_ = true;
           a.settings().introLength = "off";
           auto m = sampleMatch(a, "bra-flamengo", "bra-palmeiras");
           m->humanSide = -1;
           a.resetTo(makeMatchScreen(m));
         },
         9.0f},
        {"35-cpu-jogo-2", [](App&) {}, 10.0f},
        {"36-cpu-jogo-3", [](App&) {}, 12.0f},
        {"37-controles", [](App& a) { a.resetTo(makeControlsScreen()); }, 0.8f},
        // The title decided in a final (official Etapa 3, item 5): a cup
        // final watched (the walk-out of a final), a goal, the final whistle
        // and the ceremony moment by moment, then the champion's screen.
        {"38-final-estadio",
         [this](App& a) {
           if (!introSaved_) introBefore_ = a.settings().introLength, introSaved_ = true;
           a.settings().introLength = "normal";
           if (auto m = sampleFinal(a)) a.resetTo(makeMatchScreen(m));
         },
         2.0f},
        {"38-final-entrada", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "intro-walk@5.4"); }},
        {"38-final-taca", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "intro-trophy@3.4"); }},
        {"38-final-filas", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "intro-row@2.6"); }},
        {"38-final-times", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "intro-lineup@3.2"); }},
        {"38a-cerimonia-apito",
         [](App& a) {
           // the scenes of the goal off (straight to the whistle)
           matchScreenCommand(a.top(), "skip-intro");
           matchScreenCommand(a.top(), "cine-off");
           matchScreenCommand(a.top(), "goal");
           matchScreenCommand(a.top(), "full-time");
         },
         0.5f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:whistle@1.3"); }},
        {"38b-cerimonia-alegria", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:joy@2.8"); }},
        {"38c-cerimonia-tristeza", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:sorrow@2.4"); }},
        {"38d-cerimonia-torcida", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:fans@2.8"); }},
        {"38e-cerimonia-preparacao", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:preparation@4.6"); }},
        {"38f-cerimonia-medalhas", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony-medal:2"); }},
        {"38g-cerimonia-medalha-capitao", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony-captain-medal"); }},
        {"38h-cerimonia-pedestal", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:trophy@1.6"); }},
        {"38h-cerimonia-beijo", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony-trophy-held@1.7"); }},
        {"38h-cerimonia-mostra-a-taca", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony-trophy-held@3.7"); }},
        {"38i-cerimonia-suspense", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:suspense@1.7"); }},
        {"38j-cerimonia-levantamento", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:lift@0.7"); }},
        {"38k-cerimonia-capitao", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:lift@3.6"); }},
        {"38k-cerimonia-confete", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:lift@6.4"); }},
        {"38l-cerimonia-aerea-fogos", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:aerial@3.2"); }},
        {"38m-cerimonia-volta-torcida", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:lap@5.6"); }},
        {"38n-cerimonia-foto", [](App&) {}, 0.2f, [](App& a) { return matchScreenQuery(a.top(), "ceremony:photo@3.0"); }},
        {"38o-campeao", [](App&) {}, 0.2f, [](App& a) { return a.top() && std::string(a.top()->name()) == "champion"; }},
        {"38p-campeao-tela", [](App&) {}, 3.5f},
    };
    // RSF_TOUR_FROM=23 starts the tour at the first step whose name is >= "23" (quicker checks).
    if (const char* from = std::getenv("RSF_TOUR_FROM")) {
      std::string f = from;
      steps_.erase(std::remove_if(steps_.begin(), steps_.end(), [&](const Step& st) { return st.name < f; }), steps_.end());
    }
    // RSF_TOUR_TO=08 stops before the first step whose name is >= "08".
    if (const char* to = std::getenv("RSF_TOUR_TO")) {
      std::string t = to;
      steps_.erase(std::remove_if(steps_.begin(), steps_.end(), [&](const Step& st) { return st.name >= t; }), steps_.end());
    }
  }

  bool afterDraw(App& app) override {
    float dt = ui().dt();
    elapsed_ += dt;
    if (!loadingShot_ && elapsed_ > 0.35f) {
      capture(app, "01-carregando");
      loadingShot_ = true;
    }
    if (!app.db().ready()) return true;
    if (index_ >= steps_.size()) {
      if (introSaved_) restoreSettings(app);
      if (equipmentSaved_) restoreEquipment(app);
      if (adsSaved_) restoreAds(app);
      return false;
    }
    Step& s = steps_[index_];
    if (!started_) {
      // Wait for the startup hand-over to the main menu before driving.
      if (!app.top() || std::string(app.top()->name()) == "loading" || app.navigating()) return true;
      s.setup(app);
      started_ = true;
      wait_ = 0;
      return true;
    }
    if (app.navigating()) return true;
    wait_ += dt;
    if (wait_ >= s.wait && (!s.until || s.until(app) || wait_ >= s.wait + s.limit)) {
      capture(app, s.name);
      ++index_;
      started_ = false;
    }
    return true;
  }

 private:
  static constexpr float kUntilLimit = 25.0f;
  struct Step {
    std::string name;
    std::function<void(App&)> setup;
    float wait;
    // optional: after `wait`, the shot is taken once this holds (at most
    // `limit` seconds later, so the tour never hangs)
    std::function<bool(App&)> until = nullptr;
    float limit = kUntilLimit;
  };
  void restoreSettings(App& app) {
    app.settings().introLength = introBefore_;
    introSaved_ = false;
  }
  void restoreEquipment(App& app) {
    std::string err;
    app.equipment().setMatchBall(ballBefore_, &err);
    app.equipment().setDefaultBoots(bootsBefore_, &err);
    if (whistleBefore_.empty()) app.media().clearSlot(slots::kSfxWhistle, &err);
    else app.media().assignSlot(slots::kSfxWhistle, whistleBefore_, &err);
    equipmentSaved_ = false;
  }
  void restoreAds(App& app) {
    std::string err;
    app.db().saveAds(adsBefore_, &err);
    for (int k = 0; k < 2; ++k) {
      std::filesystem::path f = k == 0 ? adsFile_ : std::filesystem::path(adsFile_.string() + ".bak");
      std::error_code ec;
      const std::vector<unsigned char>& bytes = adsBytes_[static_cast<size_t>(k)];
      if (hadAdsFile_[static_cast<size_t>(k)]) writeFileBytes(f, bytes.data(), bytes.size(), &err);
      else std::filesystem::remove(f, ec);
    }
    adsSaved_ = false;
  }
  void capture(App& app, const std::string& name) {
    std::string err;
    auto file = dir_ / (name + ".png");
    if (!app.captureScreen(file, &err)) log::error("Tour: %s", err.c_str());
    else log::info("Tour: %s", name.c_str());
  }

  std::filesystem::path dir_;
  std::string careerId_;
  std::string tournamentId_;
  std::string scenarioId_, scenarioCareerId_;
  std::string introBefore_;
  bool introSaved_ = false;
  TourSamples samples_;
  std::string ballBefore_, bootsBefore_, whistleBefore_;
  bool equipmentSaved_ = false;
  AdCatalog adsBefore_;
  std::filesystem::path adsFile_;
  std::array<std::vector<unsigned char>, 2> adsBytes_;
  std::array<bool, 2> hadAdsFile_{false, false};
  bool adsSaved_ = false;
  std::vector<Step> steps_;
  size_t index_ = 0;
  bool started_ = false, loadingShot_ = false;
  float wait_ = 0, elapsed_ = 0;
};

}  // namespace

std::unique_ptr<AppDriver> makeScreenshotTour(const std::filesystem::path& folder) { return std::make_unique<ScreenshotTour>(folder); }

}  // namespace rsf
