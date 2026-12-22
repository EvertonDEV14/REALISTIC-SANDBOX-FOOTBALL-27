#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "matchday/MatchScreen.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "ui/GameViews.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

const char* kWeathers[] = {"clear", "cloudy", "rain"};
const char* kTimes[] = {"day", "afternoon", "evening", "night"};

int indexIn(const char* const* arr, int n, const std::string& v) {
  for (int i = 0; i < n; ++i)
    if (v == arr[i]) return i;
  return 0;
}

// Venue, duration, difficulty, weather and time of day.
class MatchSettingsDialog : public Dialog {
 public:
  explicit MatchSettingsDialog(std::shared_ptr<MatchSetup> m) : m_(std::move(m)) {}

  bool frame(App& app) override {
    Ui& u = ui();
    Rectangle c = drawDialogFrame(1000, 720, "Configurações da partida", Icon::Gear, theme::lime);
    const Database& db = app.db();
    // Venue options: home ground, visitor ground, then every stadium by name.
    std::vector<std::string> venues;
    auto addVenue = [&](const std::string& id) {
      if (!id.empty() && db.stadium(id) && std::find(venues.begin(), venues.end(), id) == venues.end()) venues.push_back(id);
    };
    if (const Club* h = db.club(m_->home.clubId)) addVenue(h->stadiumId);
    if (const Club* a = db.club(m_->away.clubId)) addVenue(a->stadiumId);
    for (const Stadium* s : db.stadiums()) addVenue(s->id);
    float y = c.y;
    auto row = [&] {
      Rectangle r{c.x, y, c.width, 66};
      y += 78;
      return r;
    };
    WidgetId first = wid("ms.venue");
    if (first_) {
      u.setFocus(first);
      first_ = false;
    }
    const Stadium* st = db.stadium(m_->stadiumId);
    if (int d = widgets::selector(first, row(), "Estádio", st ? st->name : std::string("A definir"), !venues.empty())) {
      int i = 0;
      for (size_t k = 0; k < venues.size(); ++k)
        if (venues[k] == m_->stadiumId) i = static_cast<int>(k);
      i = (i + d + static_cast<int>(venues.size())) % static_cast<int>(venues.size());
      m_->stadiumId = venues[static_cast<size_t>(i)];
    }
    Settings& prefs = app.settings();
    if (int d = widgets::selector(wid("ms.half"), row(), "Duração de cada tempo", str::fmt("%d minutos", m_->halfLengthMinutes))) {
      m_->halfLengthMinutes = std::clamp(m_->halfLengthMinutes + d, 3, 10);
      prefs.halfLengthMinutes = m_->halfLengthMinutes;
    }
    if (int d = widgets::selector(wid("ms.diff"), row(), "Dificuldade", difficultyLabel(m_->difficulty))) {
      m_->difficulty = (m_->difficulty + d + 5) % 5;
      prefs.difficulty = m_->difficulty;
    }
    if (int d = widgets::selector(wid("ms.weather"), row(), "Clima", weatherLabel(m_->weather))) {
      m_->weather = kWeathers[(indexIn(kWeathers, 3, m_->weather) + d + 3) % 3];
      prefs.weather = m_->weather;
    }
    if (int d = widgets::selector(wid("ms.time"), row(), "Horário", timeOfDayLabel(m_->timeOfDay))) {
      m_->timeOfDay = kTimes[(indexIn(kTimes, 4, m_->timeOfDay) + d + 4) % 4];
      prefs.timeOfDay = m_->timeOfDay;
    }
    // Side controlled with keyboard and mouse (or none: CPU x CPU).
    const char* sides[] = {"Mandante", "Visitante", "Nenhum (CPU x CPU)"};
    int side = m_->humanSide == 1 ? 1 : m_->humanSide < 0 ? 2 : 0;
    if (int d = widgets::selector(wid("ms.side"), row(), "Você controla", sides[side])) {
      side = (side + d + 3) % 3;
      m_->humanSide = side == 2 ? -1 : side;
    }
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bool done = widgets::button(wid("ms.done"), {c.x + c.width - 280, c.y + c.height - 64, 280, 64}, "Concluir", bo);
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      u.cue(Cue::Back);
      done = true;
    }
    if (done) app.saveSettings();
    return !done;
  }

 private:
  std::shared_ptr<MatchSetup> m_;
  bool first_ = true;
};

class PreMatchScreen : public Screen {
 public:
  explicit PreMatchScreen(std::shared_ptr<MatchSetup> m) : m_(std::move(m)) {}
  const char* name() const override { return "qm-prematch"; }

  void onLeave(App& app) override { app.audio().previewClose(); }

  void frame(App& app) override {
    Ui& u = ui();
    const Database& db = app.db();
    const Club* home = db.club(m_->home.clubId);
    const Club* away = db.club(m_->away.clubId);
    if (!home || !away) {
      app.pop();
      return;
    }
    const Kit& hk = kitOrHome(*home, m_->home.kitId);
    const Kit& ak = kitOrHome(*away, m_->away.kitId);
    TeamRatings hr = teamRatings(squadOf(db, m_->home), m_->home.lineup);
    TeamRatings ar = teamRatings(squadOf(db, m_->away), m_->away.lineup);
    // photo of the venue (imported in the stadium editor) behind everything
    if (const Stadium* venue = db.stadium(m_->stadiumId); venue && !venue->image.empty()) {
      if (const Texture2D* photo = textures().get(venue->image, 2048)) {
        Rectangle full{0, 0, static_cast<float>(canvas::kWidth), static_cast<float>(canvas::kHeight)};
        draw::textureFit(*photo, full, Color{255, 255, 255, 120}, true);
        draw::gradientV(full, Color{5, 8, 23, 150}, Color{5, 8, 23, 230});
      }
    }

    // Top strip
    Rectangle tab{760, 40, 400, 54};
    draw::rect(tab, Color{30, 36, 52, 230});
    drawTextBox("PRÉ-JOGO", tab, ts(Face::Heading, 32, theme::limeText), HAlign::Center);
    draw::rect({tab.x + 20, tab.y + tab.height - 4, tab.width - 40, 4}, theme::tabRed);
    std::string info = str::fmt("%s  |  %s  |  %s", difficultyLabel(m_->difficulty), timeOfDayLabel(m_->timeOfDay), weatherLabel(m_->weather));
    drawTextBox(info, {0, 104, canvas::kWidth, 30}, ts(Face::Heading, 24, theme::textSoft), HAlign::Center);
    const Stadium* st = db.stadium(m_->stadiumId);
    std::string venue = st ? st->name : std::string("Estádio a definir");
    std::string comp = competitionLabel(db, *m_);
    if (!m_->context.stageLabel.empty()) comp += "  \xE2\x80\xA2  " + m_->context.stageLabel;
    std::string dur = str::fmt("2 \xC3\x97 %d minutos", m_->halfLengthMinutes);
    TextStyle meta = ts(Face::Heading, 28, theme::text);
    float w1 = textWidth(venue, meta), w2 = textWidth(comp, meta), w3 = textWidth(dur, meta);
    float total = w1 + w2 + w3 + 3 * 46 + 2 * 60;
    float x = (canvas::kWidth - total) / 2;
    auto metaItem = [&](Icon icon, const std::string& text, float w) {
      drawIcon(icon, {x, 148, 34, 34}, theme::textSoft);
      drawTextBox(text, {x + 46, 144, w + 4, 42}, meta, HAlign::Left);
      x += 46 + w + 60;
    };
    metaItem(Icon::Stadium, venue, w1);
    metaItem(Icon::Trophy, comp, w2);
    metaItem(Icon::Clock, dur, w3);

    // Kits on the sides, with the goalkeeper's kit under each one
    drawKitFull(hk, {70, 220, 300, 600});
    drawKitFull(ak, {1550, 220, 300, 600});
    for (int side = 0; side < 2; ++side) {
      const Club& c = side == 0 ? *home : *away;
      const Kit& gk = keeperKitOr(c, side == 0 ? m_->home.keeperKitId : m_->away.keeperKitId);
      float gx = side == 0 ? 70 : 1550;
      drawShirt(gk, {gx + 40, 826, 64, 64});
      drawTextBox("GOLEIRO", {gx + 116, 828, 200, 24}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
      drawTextBox(gk.name.empty() ? std::string("Goleiro") : gk.name, {gx + 116, 852, 220, 34}, ts(Face::Heading, 26, theme::text),
                  HAlign::Left, VAlign::Middle, 16);
    }

    // Clubs
    drawClub(app, *home, hr, {430, 220, 360, 400}, theme::limeText, "MANDANTE", 0);
    drawClub(app, *away, ar, {1130, 220, 360, 400}, theme::lightBlue, "VISITANTE", 1);
    drawTextBox("VS", {810, 300, 300, 140}, ts(Face::Display, 130, Color{255, 255, 255, 120}), HAlign::Center);
    // Comparison bars
    const char* caps[4] = {"ATAQUE", "MEIO-CAMPO", "DEFESA", "GERAL"};
    int hv[4] = {hr.att, hr.mid, hr.def, hr.ovr}, av[4] = {ar.att, ar.mid, ar.def, ar.ovr};
    for (int i = 0; i < 4; ++i) {
      float y = 596 + i * 54;
      drawTextBox(caps[i], {760, y, 400, 24}, ts(Face::Heading, 21, theme::textSoft), HAlign::Center);
      drawTextBox(std::to_string(hv[i]), {560, y + 14, 64, 36}, ts(Face::Display, 34, theme::limeText), HAlign::Right);
      drawTextBox(std::to_string(av[i]), {1296, y + 14, 64, 36}, ts(Face::Display, 34, theme::lightBlue), HAlign::Left);
      float tot = static_cast<float>(std::max(1, hv[i] + av[i]));
      Rectangle bar{640, y + 28, 640, 10};
      draw::rounded(bar, 5, Color{255, 255, 255, 30});
      float split = bar.width * hv[i] / tot;
      draw::rounded({bar.x, bar.y, split - 2, bar.height}, 5, theme::lime);
      draw::rounded({bar.x + split + 2, bar.y, bar.width - split - 2, bar.height}, 5, theme::lightBlue);
    }
    drawTextBox("TUDO PRONTO PARA O APITO INICIAL", {0, 828, canvas::kWidth, 40}, ts(Face::Heading, 32, theme::text), HAlign::Center);
    const char* control = m_->humanSide == 0 ? "Você controla o mandante" : m_->humanSide == 1 ? "Você controla o visitante"
                                                                                           : "CPU x CPU (apenas assistir)";
    drawTextBox(str::fmt("%s  |  teclado e mouse", control), {0, 866, canvas::kWidth, 30}, ts(Face::BodyMedium, 23, theme::textSoft),
                HAlign::Center);

    // Bottom tiles
    struct T {
      const char* title;
      Icon icon;
      bool enabled;
    };
    const T tiles[] = {{"Iniciar partida", Icon::Ball, true},
                       {"Escalações", Icon::Formation, true},
                       {"Uniformes", Icon::Shirt, true},
                       {"Configurações da partida", Icon::Gear, true},
                       {"Trocar clubes", Icon::Swap, true}};
    // a career's match: the clubs and the kits come from the calendar
    const bool career = m_->context.active();
    const int order[5] = {0, 1, 3, 2, 4};
    const int count = career ? 3 : 5;
    float tw = (1920 - 2 * 64 - (count - 1) * 12) / static_cast<float>(count);
    int chosen = -1;
    for (int k = 0; k < count; ++k) {
      const int i = career ? order[k] : k;
      WidgetId id = wid("pm.tile", i);
      if (i == 0) u.setDefaultFocus(id);
      Rectangle r{64 + k * (tw + 12), 914, tw, 92};
      if (widgets::menuTile(id, r, career && i == 1 ? "Escalação" : tiles[i].title, tiles[i].icon, tiles[i].enabled)) chosen = i;
    }
    switch (chosen) {
      case 0: app.push(makeMatchScreen(m_)); break;
      case 1: app.popUntil("qm-lineup"); break;
      case 2: app.popUntil("qm-kits"); break;
      case 3: app.openDialog(std::make_unique<MatchSettingsDialog>(m_)); break;
      case 4: app.popUntil("qm-teams"); break;
      default: break;
    }
    widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::Back, "Voltar"}});
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  void drawClub(App& app, const Club& club, const TeamRatings& r, Rectangle box, Color accent, const char* label, int side) {
    Ui& u = ui();
    drawTextBox(label, {box.x, box.y, box.width, 30}, ts(Face::Heading, 26, accent), HAlign::Center);
    float cs = 190;
    drawClubCrest(club, {box.x + (box.width - cs) / 2, box.y + 40, cs, cs});
    drawTextBox(utf8::upper(club.name), {box.x - 20, box.y + 244, box.width + 40, 44}, ts(Face::Display, 40, theme::text), HAlign::Center,
                VAlign::Middle, 24);
    float sw = 5 * 26 + 16;
    widgets::stars({box.x + (box.width - sw) / 2, box.y + 296, sw, 26}, r.stars, Color{246, 196, 60, 255}, Color{255, 255, 255, 40});
    // Anthem preview when the club has one associated.
    if (!club.audio.anthem.empty()) {
      auto path = app.paths().resolveSavesRelative(club.audio.anthem);
      bool playing = app.audio().previewIsFile(path) && app.audio().previewPlaying();
      widgets::ButtonOpts bo;
      bo.icon = playing ? Icon::Pause : Icon::Music;
      bo.textSize = 22;
      if (widgets::flatButton(wid("pm.anthem", side), {box.x + (box.width - 220) / 2, box.y + 338, 220, 48}, playing ? "Pausar hino" : "Ouvir hino",
                              bo)) {
        std::string err;
        if (app.audio().previewIsFile(path)) app.audio().previewToggle();
        else if (app.audio().previewOpen(path, &err)) app.audio().previewPlay();
        else app.toast("Não foi possível tocar o hino: " + err, ToastKind::Error);
      }
    }
    (void)u;
  }

  std::shared_ptr<MatchSetup> m_;
};

}  // namespace

std::unique_ptr<Screen> makePreMatchScreen(std::shared_ptr<MatchSetup> setup) { return std::make_unique<PreMatchScreen>(std::move(setup)); }

}  // namespace rsf
