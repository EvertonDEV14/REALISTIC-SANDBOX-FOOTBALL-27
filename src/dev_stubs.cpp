// TEMPORARY: placeholder screens shown while the customization editor and the
// media library are being finished. They only explain the situation and go
// back; they are replaced by the real screens.
#include "app/App.hpp"
#include "customization/CustomizeMenuScreen.hpp"
#include "customization/MediaManagerScreen.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "ui/Widgets.hpp"
namespace rsf {
namespace {
class InDevelopmentScreen : public Screen {
 public:
  InDevelopmentScreen(std::string title, std::string body) : title_(std::move(title)), body_(std::move(body)) {}
  const char* name() const override { return "in-development"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }
  void frame(App& app) override {
    widgets::header(title_, "Em desenvolvimento");
    Rectangle r{360, 380, 1200, 250};
    widgets::panel(r);
    drawIcon(Icon::Gear, {r.x + 48, r.y + 56, 96, 96}, theme::limeText);
    drawTextBox("CHEGA NA PRÓXIMA ATUALIZAÇÃO", {r.x + 180, r.y + 60, r.width - 230, 48}, ts(Face::Display, 44, theme::text),
                HAlign::Left, VAlign::Middle, 28);
    drawWrapped(body_, {r.x + 180, r.y + 124, r.width - 230, r.height - 150}, ts(Face::Body, 26, theme::textSoft), 1.4f);
    widgets::hintBar({{Action::Back, "Voltar"}});
    if (ui().interactive() && ui().in().pressed(Action::Back)) {
      ui().in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  std::string title_, body_;
};
}  // namespace
std::unique_ptr<Screen> makeCustomizeMenuScreen() {
  return std::make_unique<InDevelopmentScreen>(
      "Personalização",
      "O editor de clubes e elencos (nomes, cores, escudos, uniformes, estádio, hinos e jogadores) e a biblioteca de "
      "imagens e áudios estão sendo finalizados nesta etapa. Nada foi alterado no seu jogo.");
}
std::unique_ptr<Screen> makeMediaManagerScreen(MediaManagerTab) {
  return std::make_unique<InDevelopmentScreen>(
      "Biblioteca de mídia",
      "A importação de imagens (PNG, JPG) e áudios (WAV, OGG, MP3) com prévia e associação a clubes, jogadores e menus "
      "está sendo finalizada nesta etapa. Nada foi alterado no seu jogo.");
}
}  // namespace rsf
