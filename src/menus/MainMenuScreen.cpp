#include "menus/MainMenuScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "career/CareerMenuScreen.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "customization/CustomizeMenuScreen.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Logo.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "menus/SettingsScreen.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "scenario/ScenarioScreens.hpp"
#include "tournament/TournamentScreens.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

struct Entry {
  const char* title;
  const char* description;
  const char* detail;
  Icon icon;
};

const Entry kEntries[] = {
    {"Partida Rápida",
     "Monte um confronto entre clubes reais ou criados por você: escolha a liga, os dois clubes, os uniformes e as escalações.",
     "Jogue com teclado e mouse ou assista a uma partida CPU x CPU.", Icon::Ball},
    {"Modo Carreira",
     "Assuma o comando de um clube do Brasileirão 2026, da Premier League 2026/27 ou da LaLiga 2026/27, ou de um universo criado por você, e acompanhe elenco, calendário e finanças.",
     "Crie uma nova carreira ou continue de onde parou.", Icon::Briefcase},
    {"Modo Torneio",
     "Jogue as ligas e as copas do jogo com os seus formatos ou crie o seu torneio: nome, troféu, formato, regras e participantes.",
     "Pontos corridos, mata-mata ou grupos + mata-mata, com clubes reais e criados por você.", Icon::Trophy},
    {"Cenários",
     "Crie universos alternativos para a carreira: ligas com os clubes que você quiser, divisões com acesso e rebaixamento e competições com os seus formatos.",
     "Os cenários não alteram as ligas e as competições originais do jogo.", Icon::Grid},
    {"Personalização",
     "Edite clubes e jogadores, crie novos times e importe escudos, fotos, uniformes, músicas, hinos e sons.",
     "Tudo fica salvo na pasta saves/ e aparece automaticamente no jogo.", Icon::Palette},
    {"Configurações", "Ajuste vídeo, áudio, controles e as preferências de partida.", "Mudanças são salvas automaticamente.",
     Icon::Gear},
    {"Sair", "Fechar o jogo.", "Suas configurações, edições, carreiras, torneios e cenários permanecem salvos.", Icon::Power},
};
constexpr int kEntryCount = 7;

class MainMenuScreen : public Screen {
 public:
  const char* name() const override { return "main-menu"; }

  void onEnter(App& app) override {
    latest_ = app.careers().latest();
    featured_.clear();
    for (const Club* c : app.db().allClubs())
      if (!c->leagueId.empty()) featured_.push_back(c->id);
    if (featured_.empty())
      for (const Club* c : app.db().allClubs()) featured_.push_back(c->id);
    if (!featured_.empty()) featuredIndex_ = static_cast<size_t>(GetTime() * 13.0) % featured_.size();
  }

  void frame(App& app) override {
    Ui& u = ui();
    float t = u.time();
    drawGameLogo({64, 46}, 92);
    drawTextBox(str::fmt("v%s  \xE2\x80\xA2  %s", kGameVersion, kStageLabel), {1100, 60, 756, 30},
                ts(Face::Label, 22, theme::textMuted), HAlign::Right);
    drawTextBox(app.db().universe().seasonLabel.empty() ? "Temporada 2026/27" : app.db().universe().seasonLabel,
                {1100, 92, 756, 34}, ts(Face::Heading, 28, theme::textSoft), HAlign::Right);

    // Bottom tiles
    const float tilesY = 836, tileH = 118, gap = 12;
    float x0 = 110, total = 1816 - 110;
    float tw = (total - gap * (kEntryCount - 1)) / kEntryCount;
    int activated = -1;
    for (int i = 0; i < kEntryCount; ++i) {
      WidgetId id = wid("main.tile", i);
      if (i == 0) u.setDefaultFocus(id);
      if (u.isFocused(id)) focused_ = i;
      if (widgets::menuTile(id, {x0 + i * (tw + gap), tilesY, tw, tileH}, kEntries[i].title, kEntries[i].icon)) activated = i;
    }

    drawFeature(app, kEntries[focused_], t);
    drawFeaturedKit(app, t);
    drawUniverseCard(app);

    widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::Back, "Sair do jogo"}});

    if (activated >= 0) open(app, activated);
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      askQuit(app);
    }
  }

 private:
  void open(App& app, int i) {
    switch (i) {
      case 0: app.push(makeQuickMatchLeagueScreen()); break;
      case 1: app.push(makeCareerMenuScreen()); break;
      case 2: app.push(makeTournamentMenuScreen()); break;
      case 3: app.push(makeScenarioMenuScreen()); break;
      case 4: app.push(makeCustomizeMenuScreen()); break;
      case 5: app.push(makeSettingsScreen()); break;
      case 6: askQuit(app); break;
      default: break;
    }
  }

  void askQuit(App& app) {
    app.confirm("Sair do jogo", "Deseja fechar o REALISTIC SANDBOX FOOTBALL 27?", "Sair", [&app] { app.requestQuit(); });
  }

  void drawFeature(App&, const Entry& e, float t) {
    Rectangle r{110, 236, 1000, 560};
    draw::shadow(r, 6, 18, Color{0, 0, 0, 150});
    draw::gradientV(r, Color{44, 46, 56, 236}, Color{26, 28, 36, 236});
    draw::outline(r, 1.0f, Color{255, 255, 255, 18});
    // Big faded icon as texture-like decoration
    canvas::pushClip(r);
    float drift = std::sin(t * 0.4f) * 6.0f;
    drawIcon(e.icon, {r.x + 420 + drift, r.y + 60, 560, 560}, Color{255, 255, 255, 10});
    canvas::popClip();
    drawTextBox(utf8::upper(e.title), {r.x + 44, r.y + 34, 640, 110}, ts(Face::Display, 104, theme::lime), HAlign::Left,
                VAlign::Middle, 60);
    drawWrapped(e.description, {r.x + 46, r.y + 162, 560, 240}, ts(Face::BodyMedium, 30, theme::text), 1.35f);
    drawWrapped(e.detail, {r.x + 46, r.y + r.height - 96, 560, 70}, ts(Face::Body, 25, theme::textSoft), 1.3f);
    // Divider + icon medallion
    draw::rect({r.x + 640, r.y + 120, 2, 190}, Color{255, 255, 255, 60});
    Vector2 c{r.x + 812, r.y + 216};
    draw::circle(c, 76, Color{236, 238, 244, 255});
    drawIcon(e.icon, {c.x - 46, c.y - 46, 92, 92}, Color{30, 34, 46, 255});
  }

  void drawFeaturedKit(App& app, float t) {
    if (featured_.empty()) return;
    const float period = 7.0f;
    if (t - lastSwap_ > period) {
      lastSwap_ = t;
      featuredIndex_ = (featuredIndex_ + 1) % featured_.size();
    }
    float k = (t - lastSwap_) / period;
    float a = std::clamp(std::min(k / 0.08f, (1.0f - k) / 0.08f), 0.0f, 1.0f);
    const Club* club = app.db().club(featured_[featuredIndex_]);
    if (!club) return;
    Rectangle box{1138, 196, 250, 560};
    // Spotlight
    for (int i = 6; i >= 1; --i)
      draw::circle({box.x + box.width / 2, box.y + 260}, 60.0f * i, Color{76, 141, 255, 8});
    // The kit slides in from below and leaves the same way (clipped to its stage).
    float ease = 1.0f - (1.0f - a) * (1.0f - a);
    float offset = (1.0f - ease) * 120.0f;
    Rectangle stage{box.x - 20, box.y - 20, box.width + 40, box.height - 10};
    canvas::pushClip(stage);
    drawKitFull(club->homeKit(), {box.x, box.y + offset, box.width, box.height - 40});
    canvas::popClip();
    draw::gradientV({stage.x, stage.y + stage.height - 60, stage.width, 60}, Color{8, 14, 40, 0}, Color{8, 14, 40, 120});
    if (a > 0.5f) drawClubCrest(*club, {box.x + box.width / 2 - 28, box.y + box.height - 30, 56, 56});
    drawTextBox(utf8::upper(club->name), {box.x - 40, box.y + box.height + 34, box.width + 80, 34},
                ts(Face::Heading, 28, theme::withAlpha(theme::text, a)), HAlign::Center, VAlign::Middle, 18);
  }

  void drawUniverseCard(App& app) {
    Rectangle r{1410, 236, 406, 580};
    draw::shadow(r, 6, 18, Color{0, 0, 0, 160});
    draw::gradientH(r, Color{88, 46, 230, 245}, Color{214, 52, 196, 245});
    for (int i = 0; i < 4; ++i) {
      float x = r.x + 60 + i * 110;
      draw::glowLine({x, r.y + r.height}, {x + 160, r.y}, 1.0f, Color{255, 255, 255, 26}, 0.3f);
    }
    drawTextBox("UNIVERSO", {r.x + 26, r.y + 22, r.width - 52, 52}, ts(Face::Display, 52, theme::lime), HAlign::Left);
    drawTextBox("RSF27 2026/27", {r.x + 26, r.y + 72, r.width - 52, 52}, ts(Face::Display, 52, theme::lime), HAlign::Left);
    float y = r.y + 146;
    for (const League& l : app.db().leagues()) {
      Rectangle row{r.x + 22, y, r.width - 44, 66};
      draw::rounded(row, 6, Color{14, 10, 40, 110});
      drawLeagueBadge(l.shortName, theme::fromRgb(l.primary), theme::fromRgb(l.secondary), l.logoImage,
                      {row.x + 10, row.y + 9, 48, 48});
      drawTextBox(l.shortName.empty() ? l.name : l.shortName, {row.x + 70, row.y + 6, row.width - 80, 30},
                  ts(Face::Heading, 26, theme::text), HAlign::Left);
      drawTextBox(str::fmt("Temporada %s  \xE2\x80\xA2  %zu clubes", l.season.c_str(), l.clubs.size()),
                  {row.x + 70, row.y + 34, row.width - 80, 26}, ts(Face::Body, 20, Color{236, 226, 255, 255}), HAlign::Left);
      y += 76;
    }
    y += 6;
    size_t clubs = 0;
    for (const League& l : app.db().leagues()) clubs += l.clubs.size();
    drawTextBox(str::fmt("%zu clubes  \xE2\x80\xA2  %s jogadores", clubs, str::thousands(static_cast<long long>(app.db().playerCount())).c_str()),
                {r.x + 26, y, r.width - 52, 34}, ts(Face::Heading, 28, theme::text), HAlign::Left);
    y += 40;
    size_t custom = app.db().customClubs().size();
    drawTextBox(custom == 0 ? std::string("Nenhum clube criado ainda") : str::fmt("%zu clube(s) criado(s) por você", custom),
                {r.x + 26, y, r.width - 52, 28}, ts(Face::Body, 22, Color{240, 232, 255, 255}), HAlign::Left);
    y += 46;
    draw::rect({r.x + 26, y, r.width - 52, 1}, Color{255, 255, 255, 60});
    y += 14;
    drawTextBox("ÚLTIMA CARREIRA", {r.x + 26, y, r.width - 52, 26}, ts(Face::Heading, 22, theme::lime), HAlign::Left);
    y += 30;
    if (latest_) {
      const Club* c = app.db().club(latest_->clubId);
      drawTextBox(latest_->name, {r.x + 26, y, r.width - 52, 30}, ts(Face::BodySemi, 24, theme::text), HAlign::Left);
      drawTextBox(str::fmt("%s  \xE2\x80\xA2  %s", c ? c->name.c_str() : latest_->clubId.c_str(), latest_->currentDate.br().c_str()),
                  {r.x + 26, y + 30, r.width - 52, 28}, ts(Face::Body, 21, Color{240, 232, 255, 255}), HAlign::Left);
    } else {
      drawTextBox("Nenhuma carreira salva", {r.x + 26, y, r.width - 52, 30}, ts(Face::Body, 22, Color{240, 232, 255, 255}),
                  HAlign::Left);
    }
  }

  int focused_ = 0;
  std::optional<CareerSummary> latest_;
  std::vector<std::string> featured_;
  size_t featuredIndex_ = 0;
  float lastSwap_ = 0.0f;
};

}  // namespace

std::unique_ptr<Screen> makeMainMenuScreen() { return std::make_unique<MainMenuScreen>(); }

}  // namespace rsf
