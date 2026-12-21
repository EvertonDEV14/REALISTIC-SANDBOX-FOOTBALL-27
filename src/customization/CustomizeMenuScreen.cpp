#include "customization/CustomizeMenuScreen.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "customization/AdBoardsScreen.hpp"
#include "customization/ClubEditorScreen.hpp"
#include "customization/EquipmentScreen.hpp"
#include "customization/MediaDialogs.hpp"
#include "customization/MediaManagerScreen.hpp"
#include "customization/PlayerEditorScreen.hpp"
#include "customization/StadiumEditorScreen.hpp"
#include "equipment/Equipment.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "imports/MediaLibrary.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

// One section of the customization hub. Only sections whose editor exists
// are listed: every tile opens a working screen.
struct Section {
  const char* key;
  std::string title;
  std::string subtitle;
  Icon icon;
  std::function<std::unique_ptr<Screen>()> open;
};

std::string plural(size_t n, const char* one, const char* many) { return str::fmt("%zu %s", n, n == 1 ? one : many); }

class CustomizeMenuScreen : public Screen {
 public:
  const char* name() const override { return "customize-menu"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override { refresh(app); }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Personalização", "Clubes, jogadores, estádios, equipamentos, sons e arquivos importados", "Salvo automaticamente em saves/");

    // ---- Section tiles (3 per row; 4 when there are more than 6) ----
    const size_t cols = sections_.size() > 6 ? 4 : 3;
    constexpr float kX = 64, kY = 236, kGap = 24, kH = 250;
    const float kW = (1920 - 2 * kX - static_cast<float>(cols - 1) * kGap) / static_cast<float>(cols);
    for (size_t i = 0; i < sections_.size(); ++i) {
      const Section& s = sections_[i];
      Rectangle r{kX + static_cast<float>(i % cols) * (kW + kGap), kY + static_cast<float>(i / cols) * (kH + kGap), kW, kH};
      WidgetId id = wid(s.key);
      if (i == 0) u.setDefaultFocus(id);
      if (widgets::tile(id, r, s.title, s.subtitle, s.icon)) app.push(s.open());
    }

    // ---- Summary of what is saved ----
    size_t rows = (sections_.size() + cols - 1) / cols;
    float top = kY + static_cast<float>(rows) * (kH + kGap);
    Rectangle panel{kX, top, 1920 - 2 * kX, std::max(200.0f, 976 - top)};
    widgets::panel(panel);
    widgets::sectionTitle({panel.x + 24, panel.y + 18, panel.width - 48, 44}, "O que está salvo",
                          "Usado automaticamente nas partidas");
    float colW = (panel.width - 48) / static_cast<float>(stats_.size());
    for (size_t i = 0; i < stats_.size(); ++i) {
      Rectangle c{panel.x + 24 + static_cast<float>(i) * colW, panel.y + 80, colW - 16, 96};
      drawTextBox(stats_[i].first, {c.x, c.y, c.width, 52}, ts(Face::Display, 46, theme::text), HAlign::Left);
      drawTextBox(stats_[i].second, {c.x, c.y + 56, c.width, 30}, ts(Face::Body, 22, theme::textMuted), HAlign::Left);
    }
    if (panel.height > 220) {
      drawWrapped(
          "Arquivos importados são copiados para a pasta saves/media/ e não dependem mais do local original. A bola e as "
          "chuteiras escolhidas, o apito, o efeito de gol e o ambiente da torcida entram na próxima partida.",
          {panel.x + 24, panel.y + 196, panel.width - 48, panel.height - 210}, ts(Face::Body, 24, theme::textSoft), 1.35f);
    }

    widgets::hintBar({{Action::Confirm, "Abrir"}, {Action::Back, "Voltar"}});
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  void refresh(App& app) {
    const EquipmentLibrary& eq = app.equipment();
    const MediaLibrary& media = app.media();
    size_t images = 0, audio = 0, models = 0;
    long long bytes = 0;
    for (const MediaItem* m : media.items()) {
      switch (mediaGroup(m->kind)) {
        case MediaGroup::Image: ++images; break;
        case MediaGroup::Audio: ++audio; break;
        case MediaGroup::Model: ++models; break;
      }
      bytes += m->sizeBytes;
    }
    const char* systemSlots[] = {slots::kMenuMusic, slots::kMenuBackground, slots::kCrowdAmbience,
                                 slots::kSfxWhistle, slots::kSfxGoal,       slots::kSfxNavigate,
                                 slots::kSfxConfirm, slots::kSfxBack,       slots::kSfxError};
    size_t assigned = 0;
    for (const char* s : systemSlots)
      if (!media.slot(s).empty()) ++assigned;

    size_t stadiumsCreated = 0, stadiumsEdited = 0;
    for (const Stadium* st : app.db().stadiums()) {
      if (st->custom) ++stadiumsCreated;
      else if (app.db().isStadiumModified(st->id)) ++stadiumsEdited;
    }

    size_t clubsEdited = 0;
    for (const Club* c : app.db().allClubs())
      if (!c->custom && app.db().isModified(c->id)) ++clubsEdited;

    sections_.clear();
    sections_.push_back({"cz.clubs", "Clubes e uniformes",
                         str::fmt("%zu clubes (%zu criados, %zu editados). ", app.db().allClubs().size(), app.db().customClubs().size(),
                                  clubsEdited) +
                             "Nome, escudo, cores, uniformes, estádio, torcida, faixas e sons.",
                         Icon::Shield, [] { return makeClubBrowserScreen(); }});
    size_t players = 0, playersCreated = 0, looks = 0;
    for (const Club* c : app.db().allClubs())
      for (const Player& p : app.db().squad(c->id)) {
        ++players;
        if (p.custom) ++playersCreated;
        if (p.look.custom) ++looks;
      }
    sections_.push_back({"cz.players", "Jogadores",
                         str::fmt("%zu jogadores (%zu criados, %zu com aparência própria). ", players, playersCreated, looks) +
                             "Dados, atributos, rosto, cabelo pintado, chuteiras e miniface.",
                         Icon::User, [] { return makePlayerBrowserScreen(); }});
    sections_.push_back({"cz.stadiums", "Estádios",
                         str::fmt("%zu estádios (%zu criados, %zu editados). ", app.db().stadiums().size(), stadiumsCreated, stadiumsEdited) +
                             "Estrutura, gramado, cadeiras, foto, modelo 3D e som, com prévia 3D.",
                         Icon::Stadium, [] { return makeStadiumListScreen(); }});
    sections_.push_back({"cz.equipment", "Bolas e chuteiras",
                         plural(eq.balls().size(), "bola criada", "bolas criadas") + "  •  " +
                             plural(eq.boots().size(), "chuteira", "chuteiras") +
                             ". Cores, padrões, texturas e modelos 3D com prévia.",
                         Icon::Ball, [] { return makeEquipmentScreen(); }});
    sections_.push_back({"cz.sounds", "Sons e músicas",
                         str::fmt("%zu de %zu substituídos. ", assigned, std::size(systemSlots)) +
                             "Música e fundo do menu, apito, efeito de gol, torcida e sons da interface.",
                         Icon::Music, [] { return makeMediaManagerScreen(MediaManagerTab::System); }});
    const AdCatalog& ads = app.db().ads();
    sections_.push_back({"cz.ads", "Placas de publicidade",
                         plural(ads.lists().size(), "lista salva", "listas salvas") +
                             ". Anúncios com imagem ou texto nas placas de LED, por competição, clube e estádio.",
                         Icon::Grid, [] { return makeAdBoardsScreen(); }});
    sections_.push_back({"cz.media", "Biblioteca de mídia",
                         plural(media.size(), "arquivo importado", "arquivos importados") + " (" + formatBytes(bytes) +
                             "). Imagens, áudios e modelos 3D: importar, ouvir, visualizar, renomear e excluir.",
                         Icon::Folder, [] { return makeMediaManagerScreen(MediaManagerTab::Images); }});

    stats_.clear();
    stats_.push_back({std::to_string(images), "imagens e texturas"});
    stats_.push_back({std::to_string(audio), "áudios"});
    stats_.push_back({std::to_string(models), "modelos 3D"});
    stats_.push_back({std::to_string(eq.balls().size() + eq.boots().size()), "bolas e chuteiras"});
    stats_.push_back({str::fmt("%zu/%zu", assigned, std::size(systemSlots)), "sons do sistema trocados"});
  }

  std::vector<Section> sections_;
  std::vector<std::pair<std::string, std::string>> stats_;
};

}  // namespace

std::unique_ptr<Screen> makeCustomizeMenuScreen() { return std::make_unique<CustomizeMenuScreen>(); }

}  // namespace rsf
