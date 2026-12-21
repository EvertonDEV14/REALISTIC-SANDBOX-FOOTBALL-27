#include "customization/MediaManagerScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/MediaDialogs.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "render/PreviewStage.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

const std::vector<MediaKind>& groupKinds(int tab) {
  static const std::vector<MediaKind> images{MediaKind::Crest,      MediaKind::Miniface,     MediaKind::PlayerPhoto,
                                             MediaKind::KitImage,   MediaKind::Texture,      MediaKind::Background,
                                             MediaKind::StadiumPhoto, MediaKind::LeagueLogo, MediaKind::AdBoard,
                                             MediaKind::BannerImage};
  static const std::vector<MediaKind> audio{MediaKind::Music, MediaKind::Anthem, MediaKind::Chant, MediaKind::Crowd, MediaKind::Effect};
  static const std::vector<MediaKind> models{MediaKind::StadiumModel, MediaKind::BallModel, MediaKind::BootModel};
  return tab == 0 ? images : tab == 1 ? audio : models;
}

struct SlotInfo {
  const char* slot;
  const char* label;
  const char* help;
  std::vector<MediaKind> kinds;
};

const std::vector<SlotInfo>& systemSlots() {
  static const std::vector<SlotInfo> s{
      {slots::kMenuMusic, "Música do menu", "Toca em repetição nos menus.", {MediaKind::Music, MediaKind::Anthem, MediaKind::Chant}},
      {slots::kMenuBackground, "Fundo do menu", "Substitui o fundo animado dos menus.", {MediaKind::Background, MediaKind::StadiumPhoto}},
      {slots::kCrowdAmbience, "Ambiente da torcida", "Partidas em estádios sem som próprio.", {MediaKind::Crowd, MediaKind::Chant}},
      {slots::kSfxWhistle, "Apito do árbitro", "Um toque; dois no intervalo e três no fim.", {MediaKind::Effect}},
      {slots::kSfxGoal, "Efeito de gol", "Toca a cada gol, junto com a torcida.", {MediaKind::Effect, MediaKind::Crowd, MediaKind::Music}},
      {slots::kSfxNavigate, "Navegar", "Som ao mover a seleção nos menus.", {MediaKind::Effect}},
      {slots::kSfxConfirm, "Confirmar", "Som ao confirmar uma opção.", {MediaKind::Effect}},
      {slots::kSfxBack, "Voltar", "Som ao voltar ou cancelar.", {MediaKind::Effect}},
      {slots::kSfxError, "Erro", "Som de ação indisponível.", {MediaKind::Effect}},
  };
  return s;
}

class MediaManagerScreen : public Screen {
 public:
  MediaManagerScreen(MediaManagerTab tab, std::string selectId) : tab_(static_cast<int>(tab)), selectAfterImport_(std::move(selectId)) {}
  const char* name() const override { return "media-manager"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onLeave(App& app) override {
    app.audio().previewClose();
    stage_.shutdown();
  }

  void drawWorld(App& app) override {
    // 3D preview of the selected model (rendered before the 2D canvas)
    if (tab_ != 2 || selectedId_.empty()) return;
    const MediaItem* m = app.media().find(selectedId_);
    if (!m || !isModelKind(m->kind)) return;
    std::string abs = pathToUtf8(app.media().absolutePath(*m));
    if (stage_.modelPath() != abs) {
      if (!modelWaitFrame_) {
        modelWaitFrame_ = true;  // one frame with "loading" on screen before the (blocking) load
        return;
      }
      modelWaitFrame_ = false;
      std::string err;
      modelError_.clear();
      if (!stage_.setModel(abs, &err)) modelError_ = err.empty() ? "Não foi possível carregar o modelo." : err;
    }
    if (!stage_.hasModel()) return;
    bool stadium = m->kind == MediaKind::StadiumModel;
    float yaw = std::fmod(app.time() * 24.0f, 360.0f);
    if (stage_.begin(1360, 760, {0, stadium ? 0.12f : 0.4f, 0}, stadium ? 2.4f : 2.5f, yaw, stadium ? 38.0f : 16.0f,
                     Color{46, 56, 84, 255}, Color{14, 18, 32, 255})) {
      stage_.drawFloor(0.75f, Color{255, 255, 255, 18});
      stage_.drawModel(0.0f, stadium ? 1.6f : 0.85f);
      stage_.end();
    }
  }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Biblioteca de mídia", "Imagens, áudios e modelos 3D usados por clubes, jogadores, estádios e equipamentos",
                    str::fmt("%d arquivos", static_cast<int>(app.media().size())));
    static const std::vector<std::string> kTabs{"Imagens", "Áudio", "Modelos 3D", "Sons e fundo do sistema"};
    if (widgets::tabs(wid("mm.tabs"), {theme::margin, 160, 1400, 64}, kTabs, tab_)) {
      filter_ = 0;
      list_ = {};
      app.audio().previewClose();
    }
    if (tab_ == 3) systemTab(app);
    else groupTab(app);

    std::vector<widgets::Hint> hints{{Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"}};
    if (tab_ != 3) hints.push_back({Action::Option, "Importar"});
    hints.push_back({Action::Back, "Voltar"});
    widgets::hintBar(hints);
    if (u.interactive() && !widgets::isEditingText()) {
      if (tab_ != 3 && u.in().pressed(Action::Option)) {
        u.in().consume(Action::Option);
        openImport(app, {});
      }
      if (u.in().pressed(Action::Back)) {
        u.in().consume(Action::Back);
        app.pop();
      }
    }
  }

 private:
  // ---------------------------------------------------------------------------
  // Images / audio / models
  // ---------------------------------------------------------------------------
  std::vector<MediaKind> importKinds() const {
    std::vector<MediaKind> kinds = groupKinds(tab_);
    if (filter_ > 0) std::rotate(kinds.begin(), kinds.begin() + (filter_ - 1), kinds.begin() + filter_);
    return kinds;
  }

  void openImport(App& app, const std::string& file) {
    app.openDialog(makeMediaImportDialog(
        importKinds(), [this](const MediaItem& m) { selectAfterImport_ = m.id; }, file));
  }

  void groupTab(App& app) {
    Ui& u = ui();
    const std::vector<MediaKind>& kinds = groupKinds(tab_);
    // files dropped on the screen go straight to the import dialog
    if (u.interactive())
      for (const std::string& f : app.input().takeDroppedFiles()) {
        openImport(app, f);
        break;
      }
    std::vector<const MediaItem*> items;
    for (const MediaItem* m : app.media().items()) {
      bool inGroup = std::find(kinds.begin(), kinds.end(), m->kind) != kinds.end();
      if (inGroup && (filter_ == 0 || m->kind == kinds[static_cast<size_t>(filter_ - 1)])) items.push_back(m);
    }
    std::reverse(items.begin(), items.end());
    if (!selectAfterImport_.empty()) {
      for (size_t i = 0; i < items.size(); ++i)
        if (items[i]->id == selectAfterImport_) list_.selected = static_cast<int>(i);
      selectAfterImport_.clear();
    }

    // ---- filter and import ----
    std::string filterLabel = filter_ == 0 ? std::string("Todos") : mediaKindLabel(kinds[static_cast<size_t>(filter_ - 1)]);
    int d = widgets::selector(wid("mm.filter"), {theme::margin, 244, 640, 62}, "Mostrar", filterLabel);
    if (d != 0) {
      int n = static_cast<int>(kinds.size()) + 1;
      filter_ = (filter_ + d + n) % n;
      list_ = {};
    }
    widgets::ButtonOpts imp;
    imp.style = widgets::Style::Primary;
    imp.icon = Icon::Upload;
    if (widgets::button(wid("mm.import"), {theme::margin + 660, 244, 360, 62}, "Importar arquivo", imp)) openImport(app, {});

    // ---- list ----
    Rectangle listR{theme::margin, 324, 1020, 676};
    WidgetId listId = wid("mm.list");
    u.setDefaultFocus(listId);
    if (items.empty()) {
      widgets::panel(listR);
      drawIcon(tab_ == 1 ? Icon::Music : tab_ == 2 ? Icon::Stadium : Icon::Image, {listR.x + 470, listR.y + 190, 80, 80}, theme::textMuted);
      drawWrapped("Nenhum arquivo aqui ainda. Use \xE2\x80\x9CImportar arquivo\xE2\x80\x9D ou arraste um arquivo para a janela do jogo.",
                  {listR.x + 120, listR.y + 300, listR.width - 240, 100}, ts(Face::Body, 24, theme::textSoft), 1.35f, HAlign::Center);
      selectedId_.clear();
      return;
    }
    list_.selected = std::clamp(list_.selected, 0, static_cast<int>(items.size()) - 1);
    widgets::list(listId, listR, static_cast<int>(items.size()), 92, list_, [&](int i, Rectangle row, bool sel, bool foc) {
      const MediaItem* m = items[static_cast<size_t>(i)];
      draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                    sel && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
      if (sel) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
      drawMediaThumb(m, {row.x + 16, row.y + 10, 72, 72});
      drawTextBox(m->label, {row.x + 106, row.y + 12, row.width - 130, 36}, ts(Face::BodySemi, 24, theme::text), HAlign::Left,
                  VAlign::Middle, 16);
      drawTextBox(std::string(mediaKindLabel(m->kind)) + "  \xC2\xB7  " + utf8::upper(m->format) + "  \xC2\xB7  " + mediaItemDetails(*m),
                  {row.x + 106, row.y + 48, row.width - 130, 30}, ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
    });
    const MediaItem* sel = items[static_cast<size_t>(list_.selected)];
    if (sel->id != selectedId_) {
      selectedId_ = sel->id;
      name_ = sel->label;
      usage_ = mediaUsage(app, sel->file);
      modelError_.clear();
      modelWaitFrame_ = false;
    }
    details(app, *sel);
  }

  void details(App& app, const MediaItem& m) {
    Rectangle side{1116, 244, 740, 756};
    widgets::panel(side);
    float x = side.x + 24, w = side.width - 48, y = side.y + 24;
    Rectangle pv{x, y, w, 380};
    draw::rounded(pv, 8, Color{0, 0, 0, 80});
    MediaGroup g = mediaGroup(m.kind);
    std::filesystem::path abs = app.media().absolutePath(m);
    if (g == MediaGroup::Image) {
      if (const Texture2D* t = textures().get(m.file, 1024)) draw::textureFit(*t, draw::shrink(pv, 10));
    } else if (g == MediaGroup::Model) {
      if (stage_.hasModel() && stage_.modelPath() == pathToUtf8(abs)) {
        render::drawStageTexture(stage_.texture(), pv);
      } else if (!modelError_.empty()) {
        drawIcon(Icon::Warning, {pv.x + pv.width / 2 - 32, pv.y + 110, 64, 64}, theme::danger);
        drawWrapped(modelError_, {pv.x + 40, pv.y + 190, pv.width - 80, 120}, ts(Face::Body, 21, theme::danger), 1.3f, HAlign::Center);
      } else {
        widgets::loadingSpinner({pv.x + pv.width / 2, pv.y + pv.height / 2 - 10}, 26, theme::lime);
        drawTextBox("Carregando prévia 3D...", {pv.x, pv.y + pv.height / 2 + 30, pv.width, 30}, ts(Face::Body, 21, theme::textSoft),
                    HAlign::Center);
      }
    } else {
      // audio player
      bool mine = app.audio().previewIsFile(abs);
      bool playing = mine && app.audio().previewPlaying();
      drawIcon(mediaKindIcon(m.kind), {pv.x + pv.width / 2 - 60, pv.y + 70, 120, 120}, playing ? theme::lime : theme::textMuted);
      widgets::ButtonOpts o;
      o.icon = playing ? Icon::Pause : Icon::Play;
      o.style = widgets::Style::Primary;
      o.enabled = app.audio().ready();
      o.disabledReason = "Nenhum dispositivo de som disponível.";
      if (widgets::button(wid("mm.play"), {pv.x + pv.width / 2 - 120, pv.y + 220, 240, 62}, playing ? "Pausar" : "Ouvir", o)) {
        std::string err;
        if (!mine) {
          if (app.audio().previewOpen(abs, &err)) app.audio().previewPlay();
          else app.toast("Não foi possível tocar: " + err, ToastKind::Error);
        } else {
          app.audio().previewToggle();
        }
      }
      float len = mine ? app.audio().previewLength() : static_cast<float>(m.durationSeconds);
      float pos = mine ? app.audio().previewPosition() : 0.0f;
      Rectangle bar{pv.x + 40, pv.y + 316, pv.width - 80, 12};
      widgets::progressBar(bar, len > 0 ? pos / len : 0.0f, theme::lime, Color{255, 255, 255, 30});
      Ui& u = ui();
      if (mine && len > 0 && u.interactive() && u.in().mousePressed() &&
          CheckCollisionPointRec(u.in().mouse(), {bar.x, bar.y - 12, bar.width, bar.height + 24}))
        app.audio().previewSeek((u.in().mouse().x - bar.x) / bar.width * len);
      drawTextBox(formatDuration(pos, len) + " / " + formatDuration(len), {pv.x, pv.y + 336, pv.width, 30}, ts(Face::Body, 20, theme::textSoft),
                  HAlign::Center);
    }
    y += pv.height + 16;

    // ---- name and facts ----
    drawTextBox("NOME", {x, y, 120, 58}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    if (widgets::textField(wid("mm.name"), {x + 100, y, w - 100, 58}, name_, "Nome do arquivo", 60)) {
      std::string err;
      std::string label = str::trim(name_);
      if (label.empty()) name_ = m.label;
      else if (!app.media().rename(m.id, label, &err)) app.toast("Não foi possível renomear: " + err, ToastKind::Error);
      else app.toast("Nome atualizado.", ToastKind::Success);
    }
    y += 70;
    std::string facts = std::string(mediaKindLabel(m.kind)) + "  \xC2\xB7  " + utf8::upper(m.format) + "  \xC2\xB7  " + mediaItemDetails(m);
    drawTextBox(facts, {x, y, w, 30}, ts(Face::BodyMedium, 21, theme::textSoft), HAlign::Left, VAlign::Middle, 15);
    y += 32;
    if (g == MediaGroup::Model) {
      drawTextBox(str::fmt("Dimensões no arquivo: %.2f \xC3\x97 %.2f \xC3\x97 %.2f", m.sizeX, m.sizeY, m.sizeZ), {x, y, w, 30},
                  ts(Face::Body, 20, theme::textMuted), HAlign::Left);
      y += 30;
    }
    drawTextBox("Original: " + m.originalName + "  \xC2\xB7  importado em " + m.importedAt.substr(0, 10), {x, y, w, 30},
                ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
    y += 40;

    // ---- where it is used ----
    widgets::sectionTitle({x, y, w, 34}, "Em uso");
    y += 40;
    if (usage_.empty()) {
      drawTextBox("Ainda não é usado por nenhum clube, jogador, estádio, equipamento ou som do sistema.", {x, y, w, 30},
                  ts(Face::Body, 20, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
    } else {
      for (size_t i = 0; i < usage_.size() && i < 3; ++i)
        drawTextBox(usage_[i], {x, y + 28.0f * static_cast<float>(i), w, 28}, ts(Face::Body, 20, theme::textSoft), HAlign::Left,
                    VAlign::Middle, 14);
      if (usage_.size() > 3)
        drawTextBox(str::fmt("e mais %d", static_cast<int>(usage_.size()) - 3), {x, y + 84, w, 28}, ts(Face::Body, 19, theme::textMuted),
                    HAlign::Left);
    }

    // ---- delete ----
    widgets::ButtonOpts del;
    del.style = widgets::Style::Danger;
    del.icon = Icon::Trash;
    if (widgets::button(wid("mm.delete"), {x, side.y + side.height - 88, w, 64}, "Excluir da biblioteca", del)) confirmDelete(app, m);
  }

  void confirmDelete(App& app, const MediaItem& m) {
    std::string body = "\xE2\x80\x9C" + m.label + "\xE2\x80\x9D será apagado da pasta de mídia do jogo (o arquivo original no seu computador não é tocado).";
    if (!usage_.empty()) body += " Onde ele é usado, o jogo volta ao visual ou som padrão.";
    std::string id = m.id, file = m.file;
    app.confirm("Excluir arquivo", body, "Excluir", [this, &app, id, file] {
      std::string err;
      if (app.audio().previewIsFile(app.paths().resolveSavesRelative(file))) app.audio().previewClose();
      if (stage_.modelPath() == pathToUtf8(app.paths().resolveSavesRelative(file))) stage_.clearModel();
      if (!app.media().remove(id, &err)) {
        app.toast("Não foi possível excluir: " + err, ToastKind::Error);
        return;
      }
      textures().invalidate(file);
      // equipment designs that used the file go back to their pattern / built-in model
      EquipmentLibrary& eq = app.equipment();
      for (BallDesign b : eq.balls())
        if (b.texture == file || b.model == file) {
          if (b.texture == file) b.texture.clear();
          if (b.model == file) b.model.clear();
          eq.putBall(b, nullptr);
        }
      for (BootDesign b : eq.boots())
        if (b.model == file) {
          b.model.clear();
          eq.putBoots(b, nullptr);
        }
      app.refreshMediaSlots();
      selectedId_.clear();
      app.toast("Arquivo excluído.", ToastKind::Success);
    }, true);
  }

  // ---------------------------------------------------------------------------
  // System slots
  // ---------------------------------------------------------------------------
  void systemTab(App& app) {
    Ui& u = ui();
    const auto& rows = systemSlots();
    Rectangle area{theme::margin, 244, 1792, 756};
    widgets::panel(area);
    float rowH = 82;
    for (size_t i = 0; i < rows.size(); ++i) {
      const SlotInfo& s = rows[i];
      Rectangle row{area.x + 20, area.y + 12 + rowH * static_cast<float>(i), area.width - 40, rowH - 6};
      if (i % 2) draw::rounded(row, 8, theme::rowAlt);
      drawTextBox(s.label, {row.x + 20, row.y + 6, 420, 38}, ts(Face::BodySemi, 25, theme::text), HAlign::Left);
      drawTextBox(s.help, {row.x + 20, row.y + 42, 520, 28}, ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
      std::string file = app.media().slot(s.slot);
      const MediaItem* item = file.empty() ? nullptr : app.media().findByFile(file);
      drawMediaThumb(item, {row.x + 580, row.y + 8, 60, 60});
      std::string value = item ? item->label : file.empty() ? std::string("Padrão do jogo") : std::string("Arquivo não encontrado");
      drawTextBox(value, {row.x + 656, row.y, 520, row.height}, ts(Face::BodySemi, 23, item ? theme::lime : theme::textSoft),
                  HAlign::Left, VAlign::Middle, 16);
      float bx = row.x + row.width - 610;
      widgets::ButtonOpts pick;
      pick.icon = Icon::Folder;
      if (widgets::button(wid("mm.slot.pick", static_cast<int>(i)), {bx, row.y + 9, 220, 58}, "Escolher", pick)) {
        std::string slot = s.slot, label = s.label;
        pickMedia(app, std::string("Escolher: ") + s.label, s.kinds, file, false, [&app, slot, label](const MediaItem* m) {
          if (!m) return;
          std::string err;
          if (!app.media().assignSlot(slot, m->file, &err)) app.toast("Não foi possível salvar: " + err, ToastKind::Error);
          else {
            app.refreshMediaSlots();
            app.toast(label + ": " + m->label, ToastKind::Success);
          }
        });
      }
      bool audio = s.kinds.front() != MediaKind::Background;
      widgets::ButtonOpts play;
      std::filesystem::path abs = item ? app.media().absolutePath(*item) : std::filesystem::path();
      bool playing = item && app.audio().previewIsFile(abs) && app.audio().previewPlaying();
      play.icon = playing ? Icon::Pause : Icon::Play;
      play.enabled = audio && item && app.audio().ready();
      play.disabledReason = !audio ? "É uma imagem." : !item ? "Usa o som padrão do jogo." : "Nenhum dispositivo de som disponível.";
      if (widgets::button(wid("mm.slot.play", static_cast<int>(i)), {bx + 230, row.y + 9, 170, 58}, playing ? "Pausar" : "Ouvir", play)) {
        std::string err;
        if (!app.audio().previewIsFile(abs)) {
          if (app.audio().previewOpen(abs, &err)) app.audio().previewPlay();
          else app.toast("Não foi possível tocar: " + err, ToastKind::Error);
        } else {
          app.audio().previewToggle();
        }
      }
      widgets::ButtonOpts clear;
      clear.icon = Icon::Refresh;
      clear.enabled = !file.empty();
      clear.disabledReason = "Já usa o padrão do jogo.";
      if (widgets::button(wid("mm.slot.clear", static_cast<int>(i)), {bx + 410, row.y + 9, 200, 58}, "Padrão", clear)) {
        std::string err;
        if (!app.media().clearSlot(s.slot, &err)) app.toast("Não foi possível salvar: " + err, ToastKind::Error);
        else app.refreshMediaSlots();
      }
      if (i == 0) u.setDefaultFocus(wid("mm.slot.pick", 0));
    }
  }

  int tab_ = 0;
  int filter_ = 0;
  widgets::ListState list_;
  std::string selectedId_;
  std::string selectAfterImport_;
  std::string name_;
  std::vector<std::string> usage_;
  render::PreviewStage stage_;
  std::string modelError_;
  bool modelWaitFrame_ = false;
};

}  // namespace

std::vector<std::string> mediaUsage(App& app, const std::string& file, size_t limit) {
  std::vector<std::string> out;
  if (file.empty()) return out;
  auto add = [&](std::string s) {
    if (out.size() < limit) out.push_back(std::move(s));
  };
  for (const SlotInfo& s : systemSlots())
    if (app.media().slot(s.slot) == file) add(std::string("Sistema: ") + s.label);
  for (const BallDesign& b : app.equipment().balls())
    if (b.texture == file || b.model == file) add("Bola: " + b.name);
  for (const BootDesign& b : app.equipment().boots())
    if (b.model == file) add("Chuteira: " + b.name);
  const Database& db = app.db();
  for (const Stadium* st : db.stadiums()) {
    if (out.size() >= limit) break;
    if (st->image == file || st->layout.model == file || st->layout.ambience == file) add("Estádio: " + st->name);
  }
  for (const Club* c : db.allClubs()) {
    if (out.size() >= limit) break;
    bool used = c->crestImage == file || c->audio.anthem == file || c->audio.chant == file || c->audio.goal == file;
    for (const Kit& k : c->kits) used = used || k.image == file || k.texture == file;
    if (used) add("Clube: " + c->name);
    for (const Player& p : db.squad(c->id))
      if (p.miniface == file || (p.look.custom && p.look.face.file == file)) add("Jogador: " + p.name + " (" + c->name + ")");
  }
  return out;
}

std::unique_ptr<Screen> makeMediaManagerScreen(MediaManagerTab tab, const std::string& selectId) {
  return std::make_unique<MediaManagerScreen>(tab, selectId);
}

}  // namespace rsf
