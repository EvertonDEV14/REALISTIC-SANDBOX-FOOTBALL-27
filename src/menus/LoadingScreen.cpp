#include "menus/LoadingScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Log.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Fonts.hpp"
#include "graphics/Logo.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "menus/MainMenuScreen.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {
const char* kTips[] = {
    "Use Q e E (LB e RB no controle) para trocar de aba ou de liga.",
    "Na Personalização você importa escudos, uniformes, fotos, músicas e hinos: imagens PNG, JPG, BMP, TGA, GIF, QOI, PSD e sons WAV, OGG, MP3, FLAC.",
    "Em Personalização, Placas de publicidade: anúncios com texto ou imagem por competição, clube e estádio.",
    "Todas as avaliações do RSF27 são estimativas próprias calculadas a partir de atributos.",
    "Arraste um arquivo de imagem ou áudio para a janela para importá-lo nas telas de mídia.",
    "F11 alterna entre janela e tela cheia. F12 salva uma captura de tela.",
    "Clubes criados na Personalização podem ser usados na Partida Rápida.",
};
constexpr int kTipCount = static_cast<int>(sizeof(kTips) / sizeof(kTips[0]));
}  // namespace

LoadingScreen::LoadingScreen(std::string title, StepFn step, DoneFn done, bool bigLogo)
    : title_(std::move(title)), step_(std::move(step)), done_(std::move(done)), bigLogo_(bigLogo) {
  tip_ = static_cast<int>(GetTime() * 7.0) % kTipCount;
}

void LoadingScreen::frame(App& app) {
  float dt = ui().dt();
  elapsed_ += dt;
  if (!finished_ && step_) finished_ = step_(app, progress_, stage_);
  if (finished_) progress_ = 1.0f;
  shown_ += (progress_ - shown_) * std::min(1.0f, dt * 10.0f);
  if (finished_ && !handedOver_ && elapsed_ > 0.5f && shown_ > 0.97f) {
    handedOver_ = true;
    if (done_) done_(app);
  }

  float cx = canvas::kWidth * 0.5f;
  if (bigLogo_) {
    float h = 150;
    drawGameLogo({cx - gameLogoWidth(h) * 0.5f, 330}, h);
  } else {
    drawTextBox(utf8::upper(title_), {0, 380, canvas::kWidth, 90}, ts(Face::Display, 84, theme::text), HAlign::Center);
  }
  Rectangle bar{cx - 420, 600, 840, 8};
  widgets::progressBar(bar, shown_, theme::lime, Color{255, 255, 255, 30});
  draw::glowLine({bar.x, bar.y + 4}, {bar.x + bar.width * shown_, bar.y + 4}, 2.0f, theme::withAlpha(theme::lime, 0.5f), 0.6f);
  std::string label = stage_.empty() ? std::string("Carregando") : stage_;
  drawTextBox(utf8::upper(label), {bar.x, bar.y + 22, bar.width - 80, 32}, ts(Face::Heading, 24, theme::textSoft), HAlign::Left);
  drawTextBox(str::fmt("%d%%", static_cast<int>(std::round(shown_ * 100))), {bar.x + bar.width - 80, bar.y + 22, 80, 32},
              ts(Face::Heading, 24, theme::limeText), HAlign::Right);
  widgets::loadingSpinner({cx, 720}, 22, theme::glowBright);

  drawTextBox("DICA", {0, 880, canvas::kWidth, 30}, ts(Face::Heading, 22, theme::limeText), HAlign::Center);
  drawTextBox(kTips[tip_], {200, 912, canvas::kWidth - 400, 36}, ts(Face::BodyMedium, 26, theme::textSoft), HAlign::Center,
              VAlign::Middle, 18);
  drawTextBox(str::fmt("v%s  \xE2\x80\xA2  %s", kGameVersion, kStageLabel), {0, 1020, canvas::kWidth - 64, 30},
              ts(Face::Label, 20, theme::textMuted), HAlign::Right);
}

std::unique_ptr<Screen> makeStartupLoadingScreen() {
  struct State {
    int phase = 0;
    int warmFrames = 0;
  };
  auto st = std::make_shared<State>();
  auto step = [st](App& app, float& progress, std::string& stage) -> bool {
    switch (st->phase) {
      case 0: {
        stage = "Lendo universo de dados";
        std::string err;
        if (!app.db().begin(app.paths(), &err)) {
          log::error("Falha ao abrir os dados: %s", err.c_str());
          st->phase = 9;
          app.openDialog(std::make_unique<MessageDialog>(
              "Dados do jogo não encontrados",
              "Não foi possível abrir os dados do jogo (" + err +
                  "). Verifique se as pastas data/, assets/ e config/ estão ao lado do executável.",
              std::vector<DialogChoice>{{"Sair", widgets::Style::Primary, [&app] { app.requestQuit(); }, true}}, Icon::Warning,
              theme::danger));
          return false;
        }
        st->phase = 1;
        return false;
      }
      case 1: {
        bool done = app.db().step(0.012);
        progress = app.db().progress() * 0.9f;
        stage = app.db().stageLabel();
        if (done) st->phase = 2;
        return false;
      }
      case 2: {
        stage = "Preparando interface";
        size_t before = Fonts::atlasCount();
        Fonts::prewarm(2);
        progress = 0.9f + 0.1f * std::min(1.0f, st->warmFrames / 8.0f);
        ++st->warmFrames;
        if (Fonts::atlasCount() == before || st->warmFrames > 12) return true;
        return false;
      }
      default: return false;
    }
  };
  auto done = [](App& app) {
    for (const auto& w : app.db().warnings()) log::warn("Dados: %s", w.c_str());
    log::info("Dados carregados: %zu ligas, %zu clubes, %zu jogadores", app.db().leagues().size(), app.db().allClubs().size(),
              app.db().playerCount());
    app.refreshMediaSlots();
    if (!app.db().warnings().empty())
      app.toast(str::fmt("%zu aviso(s) ao carregar os dados (detalhes em saves/logs/rsf27.log)", app.db().warnings().size()),
                ToastKind::Warning);
    app.resetTo(makeMainMenuScreen());
  };
  return std::make_unique<LoadingScreen>("Carregando", step, done, true);
}

}  // namespace rsf
