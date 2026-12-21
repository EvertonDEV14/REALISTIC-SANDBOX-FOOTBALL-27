#include "customization/MediaDialogs.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "imports/FileDialog.hpp"
#include "imports/ImportJob.hpp"
#include "imports/MediaValidator.hpp"
#include "imports/ModelValidator.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

std::string groupedNumber(long long v) {
  std::string digits = std::to_string(v < 0 ? -v : v), out;
  int n = 0;
  for (auto it = digits.rbegin(); it != digits.rend(); ++it) {
    if (n && n % 3 == 0) out.push_back('.');
    out.push_back(*it);
    ++n;
  }
  if (v < 0) out.push_back('-');
  std::reverse(out.begin(), out.end());
  return out;
}

FileDialog::Filter filterFor(MediaKind k) {
  switch (mediaGroup(k)) {
    case MediaGroup::Image:
      return {"Imagens (" + supportedImageFormatsLabel() + ")", {"png", "jpg", "jpeg", "bmp", "tga", "gif", "qoi", "psd"}};
    case MediaGroup::Audio: return {"Áudio (WAV, OGG, MP3, FLAC)", {"wav", "ogg", "mp3", "flac"}};
    case MediaGroup::Model: return {"Modelos 3D (GLB, GLTF, OBJ)", {"glb", "gltf", "obj"}};
  }
  return {};
}

std::string trimQuotes(std::string s) {
  s = str::trim(s);
  if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) s = s.substr(1, s.size() - 2);
  if (str::startsWith(s, "file://")) s = s.substr(7);
  return s;
}

// ---------------------------------------------------------------------------
// Import dialog
// ---------------------------------------------------------------------------
class MediaImportDialog : public Dialog {
 public:
  MediaImportDialog(std::vector<MediaKind> kinds, std::function<void(const MediaItem&)> onImported, std::string initialFile)
      : kinds_(std::move(kinds)), onImported_(std::move(onImported)), initialFile_(std::move(initialFile)) {
    if (kinds_.empty()) kinds_.push_back(MediaKind::Crest);
  }

  bool frame(App& app) override {
    Ui& u = ui();
    if (!initialFile_.empty()) {
      start(app, pathFromUtf8(initialFile_));
      initialFile_.clear();
    }
    MediaKind kind = kinds_[static_cast<size_t>(kindIndex_)];
    Rectangle c = drawDialogFrame(1180, 720, "Importar " + utf8::lower(mediaKindLabel(kind)), Icon::Upload, theme::lime);
    float y = c.y;
    bool busy = job_.running() || picker_.busy();

    // ---- finished work ----
    std::optional<std::filesystem::path> picked;
    std::string pickErr;
    if (picker_.poll(picked, &pickErr)) {
      if (picked) start(app, *picked);
      else if (!pickErr.empty()) error_ = pickErr;
    }
    for (const std::string& f : app.input().takeDroppedFiles()) {
      if (!job_.running()) start(app, pathFromUtf8(f));
      break;
    }
    std::optional<MediaItem> item;
    std::string jobErr;
    if (job_.poll(app.media(), item, jobErr)) {
      if (item) {
        app.toast("Importado: " + item->label, ToastKind::Success);
        if (onImported_) onImported_(*item);
        return false;
      }
      error_ = jobErr;
    }

    // ---- kind ----
    if (kinds_.size() > 1) {
      int d = widgets::selector(wid("imp.kind"), {c.x, y, c.width, 62}, "Tipo de arquivo", mediaKindLabel(kind), !busy);
      if (d != 0) {
        kindIndex_ = (kindIndex_ + d + static_cast<int>(kinds_.size())) % static_cast<int>(kinds_.size());
        kind = kinds_[static_cast<size_t>(kindIndex_)];
        error_.clear();
      }
      y += 76;
    }
    float gh = drawWrapped(mediaKindGuidance(kind), {c.x, y, c.width, 110}, ts(Face::Body, 22, theme::textSoft), 1.3f);
    y += std::max(gh, 30.0f) + 16;

    // ---- drop zone / native picker ----
    Rectangle dz{c.x, y, c.width, 178};
    bool hot = CheckCollisionPointRec(u.in().mouse(), dz);
    draw::rounded(dz, 12, hot ? Color{255, 255, 255, 16} : Color{255, 255, 255, 8});
    draw::roundedOutline(dz, 12, 2.0f, Color{225, 242, 92, 90});
    drawIcon(Icon::Upload, {dz.x + 34, dz.y + 38, 64, 64}, theme::limeText);
    drawTextBox("Arraste o arquivo para a janela do jogo", {dz.x + 124, dz.y + 26, dz.width - 150, 40},
                ts(Face::Heading, 28, theme::text), HAlign::Left);
    drawTextBox("Formatos: " + supportedFormatsLabel(kind), {dz.x + 124, dz.y + 66, dz.width - 150, 32},
                ts(Face::Body, 21, theme::textMuted), HAlign::Left);
    if (FileDialog::supported()) {
      widgets::ButtonOpts o;
      o.icon = Icon::Folder;
      o.enabled = !busy;
      if (widgets::button(wid("imp.browse"), {dz.x + 124, dz.y + 106, 380, 56}, "Procurar no computador", o)) {
        error_.clear();
        if (!picker_.open("Importar " + utf8::lower(mediaKindLabel(kind)), filterFor(kind), app.nativeWindow()))
          error_ = "Não foi possível abrir o seletor de arquivos do sistema.";
      }
      if (first_) u.setFocus(wid("imp.browse"));
    } else {
      drawWrapped("O seletor de arquivos do sistema não está disponível aqui: arraste o arquivo ou digite o caminho abaixo.",
                  {dz.x + 124, dz.y + 104, dz.width - 150, 60}, ts(Face::Body, 20, theme::warning), 1.25f);
    }
    y += dz.height + 22;

    // ---- typed path ----
    drawTextBox("OU DIGITE O CAMINHO COMPLETO DO ARQUIVO", {c.x, y, c.width, 28}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    y += 34;
    widgets::textField(wid("imp.path"), {c.x, y, c.width - 250, 62}, path_, "Ex.: C:\\Users\\Nome\\Downloads\\arquivo", 400, !busy);
    widgets::ButtonOpts go;
    go.style = widgets::Style::Primary;
    go.enabled = !busy && !trimQuotes(path_).empty();
    go.disabledReason = busy ? "Aguarde a importação atual." : "Digite o caminho de um arquivo.";
    if (widgets::button(wid("imp.go"), {c.x + c.width - 236, y, 236, 62}, "Importar", go)) start(app, pathFromUtf8(trimQuotes(path_)));
    y += 80;

    // ---- status ----
    if (job_.running()) {
      widgets::loadingSpinner({c.x + 22, y + 22}, 16, theme::lime);
      drawTextBox("Validando e copiando \xE2\x80\x9C" + job_.sourceName() + "\xE2\x80\x9D...", {c.x + 52, y, c.width - 52, 44},
                  ts(Face::BodySemi, 22, theme::text), HAlign::Left, VAlign::Middle, 16);
    } else if (picker_.busy()) {
      drawTextBox("Seletor de arquivos aberto: escolha o arquivo na janela do sistema.", {c.x, y, c.width, 44},
                  ts(Face::BodySemi, 22, theme::lightBlue), HAlign::Left);
    } else if (!error_.empty()) {
      drawIcon(Icon::Warning, {c.x, y + 8, 28, 28}, theme::danger);
      drawWrapped(error_, {c.x + 40, y + 6, c.width - 40, 70}, ts(Face::BodySemi, 21, theme::danger), 1.25f);
    }
    first_ = false;

    // ---- close ----
    widgets::ButtonOpts cancel;
    cancel.enabled = !picker_.busy();
    cancel.disabledReason = "Feche o seletor de arquivos do sistema primeiro.";
    bool close = widgets::button(wid("imp.cancel"), {c.x + c.width - 260, c.y + c.height - 64, 260, 64}, "Fechar", cancel);
    if (!widgets::isEditingText() && u.interactive() && u.in().pressed(Action::Back) && !picker_.busy()) {
      u.in().consume(Action::Back);
      close = true;
    }
    return !close;
  }

 private:
  void start(App& app, const std::filesystem::path& file) {
    error_.clear();
    std::string ext = str::lowerAscii(pathToUtf8(file.extension()));
    MediaKind kind = kinds_[static_cast<size_t>(kindIndex_)];
    if (!isSupportedExtension(kind, ext)) {
      // switch to another allowed kind that takes this format
      for (size_t i = 0; i < kinds_.size(); ++i)
        if (mediaGroup(kinds_[i]) != mediaGroup(kind) && isSupportedExtension(kinds_[i], ext)) {
          kindIndex_ = static_cast<int>(i);
          kind = kinds_[i];
          break;
        }
    }
    if (!isSupportedExtension(kind, ext)) {
      error_ = str::fmt("Formato não aceito para %s. Use %s.", utf8::lower(mediaKindLabel(kind)).c_str(), supportedFormatsLabel(kind).c_str());
      return;
    }
    if (!job_.start(app.paths(), file, kind)) error_ = "Já existe uma importação em andamento.";
  }

  std::vector<MediaKind> kinds_;
  std::function<void(const MediaItem&)> onImported_;
  std::string initialFile_;
  int kindIndex_ = 0;
  FileDialog picker_;
  ImportJob job_;
  std::string path_;
  std::string error_;
  bool first_ = true;
};

// ---------------------------------------------------------------------------
// Picker
// ---------------------------------------------------------------------------
struct PickerShared {
  std::string importedId;
};

class MediaPickerDialog : public Dialog {
 public:
  MediaPickerDialog(std::string title, std::vector<MediaKind> kinds, std::string currentFile, bool allowNone,
                    std::function<void(const MediaItem*)> onPick)
      : title_(std::move(title)), kinds_(std::move(kinds)), current_(std::move(currentFile)), allowNone_(allowNone),
        onPick_(std::move(onPick)), shared_(std::make_shared<PickerShared>()) {}

  bool frame(App& app) override {
    Ui& u = ui();
    std::vector<const MediaItem*> items;
    for (const MediaItem* m : app.media().items())
      if (std::find(kinds_.begin(), kinds_.end(), m->kind) != kinds_.end()) items.push_back(m);
    std::reverse(items.begin(), items.end());  // newest first
    if (!shared_->importedId.empty()) {
      const MediaItem* m = app.media().find(shared_->importedId);
      shared_->importedId.clear();
      if (m) return finish(app, m);
    }
    if (first_) {
      for (size_t i = 0; i < items.size(); ++i)
        if (items[i]->file == current_) list_.selected = static_cast<int>(i);
    }

    Rectangle c = drawDialogFrame(1440, 860, title_, Icon::Folder, theme::lime);
    Rectangle listR{c.x, c.y, 800, c.height - 90};
    WidgetId listId = wid("pick.list");
    if (first_) u.setFocus(listId);
    u.setDefaultFocus(listId);
    if (items.empty()) {
      widgets::panel(listR);
      drawIcon(Icon::Folder, {listR.x + listR.width / 2 - 40, listR.y + 200, 80, 80}, theme::textMuted);
      drawWrapped("Nenhum arquivo deste tipo na biblioteca ainda. Use \xE2\x80\x9CImportar novo\xE2\x80\x9D para trazer um do seu computador.",
                  {listR.x + 80, listR.y + 310, listR.width - 160, 120}, ts(Face::Body, 24, theme::textSoft), 1.35f, HAlign::Center);
    } else {
      list_.selected = std::clamp(list_.selected, 0, static_cast<int>(items.size()) - 1);
      auto res = widgets::list(listId, listR, static_cast<int>(items.size()), 92, list_, [&](int i, Rectangle row, bool sel, bool foc) {
        const MediaItem* m = items[static_cast<size_t>(i)];
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                      sel && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
        if (sel) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
        drawMediaThumb(m, {row.x + 16, row.y + 10, 72, 72});
        drawTextBox(m->label, {row.x + 106, row.y + 12, row.width - 230, 36}, ts(Face::BodySemi, 24, theme::text), HAlign::Left,
                    VAlign::Middle, 16);
        drawTextBox(std::string(mediaKindLabel(m->kind)) + "  \xC2\xB7  " + utf8::upper(m->format) + "  \xC2\xB7  " + mediaItemDetails(*m),
                    {row.x + 106, row.y + 48, row.width - 230, 30}, ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle,
                    14);
        if (m->file == current_) widgets::badge({row.x + row.width - 116, row.y + 30, 100, 32}, "ATUAL", theme::lime, theme::textOnLime);
      });
      if (res.activated >= 0) return finish(app, items[static_cast<size_t>(res.activated)]);
    }
    const MediaItem* sel = items.empty() ? nullptr : items[static_cast<size_t>(std::clamp(list_.selected, 0, static_cast<int>(items.size()) - 1))];

    // ---- preview ----
    Rectangle side{c.x + 830, c.y, c.width - 830, c.height - 90};
    widgets::panel(side);
    if (sel) {
      Rectangle pv{side.x + 24, side.y + 24, side.width - 48, 340};
      draw::rounded(pv, 8, Color{0, 0, 0, 70});
      if (mediaGroup(sel->kind) == MediaGroup::Image) {
        if (const Texture2D* t = textures().get(sel->file, 1024)) draw::textureFit(*t, draw::shrink(pv, 8));
      } else {
        drawIcon(mediaKindIcon(sel->kind), draw::center(pv, 120, 120), theme::textMuted);
      }
      float y = pv.y + pv.height + 18;
      drawTextBox(sel->label, {side.x + 24, y, side.width - 48, 40}, ts(Face::Heading, 30, theme::text), HAlign::Left, VAlign::Middle, 20);
      y += 44;
      drawTextBox(mediaItemDetails(*sel), {side.x + 24, y, side.width - 48, 30}, ts(Face::Body, 21, theme::textSoft), HAlign::Left);
      y += 32;
      drawTextBox("Arquivo original: " + sel->originalName, {side.x + 24, y, side.width - 48, 30}, ts(Face::Body, 19, theme::textMuted),
                  HAlign::Left, VAlign::Middle, 14);
      y += 44;
      if (mediaGroup(sel->kind) == MediaGroup::Audio) {
        std::filesystem::path abs = app.media().absolutePath(*sel);
        bool playing = app.audio().previewIsFile(abs) && app.audio().previewPlaying();
        widgets::ButtonOpts o;
        o.icon = playing ? Icon::Pause : Icon::Play;
        o.enabled = app.audio().ready();
        o.disabledReason = "Sem dispositivo de som.";
        if (widgets::button(wid("pick.play"), {side.x + 24, y, 240, 58}, playing ? "Pausar" : "Ouvir", o)) {
          std::string err;
          if (!app.audio().previewIsFile(abs)) {
            if (app.audio().previewOpen(abs, &err)) app.audio().previewPlay();
            else app.toast("Não foi possível tocar: " + err, ToastKind::Error);
          } else {
            app.audio().previewToggle();
          }
        }
        if (app.audio().previewIsFile(abs) && app.audio().previewLength() > 0)
          widgets::progressBar({side.x + 284, y + 24, side.width - 308, 10}, app.audio().previewPosition() / app.audio().previewLength(),
                               theme::lime, Color{255, 255, 255, 30});
      }
    }

    // ---- buttons ----
    float by = c.y + c.height - 64;
    widgets::ButtonOpts imp;
    imp.icon = Icon::Upload;
    if (widgets::button(wid("pick.import"), {c.x, by, 300, 64}, "Importar novo", imp)) {
      auto shared = shared_;
      app.openDialog(makeMediaImportDialog(kinds_, [shared](const MediaItem& m) { shared->importedId = m.id; }));
    }
    if (allowNone_) {
      widgets::ButtonOpts none;
      none.icon = Icon::Close;
      if (widgets::button(wid("pick.none"), {c.x + 320, by, 240, 64}, "Nenhum", none)) return finish(app, nullptr);
    }
    bool close = widgets::button(wid("pick.cancel"), {c.x + c.width - 560, by, 260, 64}, "Cancelar");
    widgets::ButtonOpts ok;
    ok.style = widgets::Style::Primary;
    ok.icon = Icon::Check;
    ok.enabled = sel != nullptr;
    ok.disabledReason = "Escolha um arquivo da lista ou importe um novo.";
    if (widgets::button(wid("pick.ok"), {c.x + c.width - 280, by, 280, 64}, "Usar este", ok) && sel) return finish(app, sel);
    if (!widgets::isEditingText() && u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      close = true;
    }
    first_ = false;
    if (close) app.audio().previewClose();
    return !close;
  }

 private:
  bool finish(App& app, const MediaItem* m) {
    app.audio().previewClose();
    if (onPick_) onPick_(m);
    return false;
  }

  std::string title_;
  std::vector<MediaKind> kinds_;
  std::string current_;
  bool allowNone_;
  std::function<void(const MediaItem*)> onPick_;
  std::shared_ptr<PickerShared> shared_;
  widgets::ListState list_;
  bool first_ = true;
};

}  // namespace

std::string formatBytes(long long bytes) {
  if (bytes < 1024) return str::fmt("%lld B", bytes);
  double kb = bytes / 1024.0;
  if (kb < 1024.0) return str::replaceAll(str::fmt("%.0f KB", kb), ".", ",");
  return str::replaceAll(str::fmt("%.1f MB", kb / 1024.0), ".", ",");
}

std::string formatDuration(double seconds, double total) {
  if (total < 0) total = seconds;
  seconds = std::max(0.0, seconds);
  if (total < 10.0) return str::replaceAll(str::fmt("%.1f s", seconds), ".", ",");  // short effects: 0,4 s
  int s = static_cast<int>(seconds);
  return str::fmt("%d:%02d", s / 60, s % 60);
}

std::string mediaItemDetails(const MediaItem& m) {
  switch (mediaGroup(m.kind)) {
    case MediaGroup::Image: return str::fmt("%d \xC3\x97 %d px  \xC2\xB7  ", m.width, m.height) + formatBytes(m.sizeBytes);
    case MediaGroup::Audio: return formatDuration(m.durationSeconds) + "  \xC2\xB7  " + formatBytes(m.sizeBytes);
    case MediaGroup::Model:
      return str::fmt("%d %s  \xC2\xB7  ", m.meshes, m.meshes == 1 ? "malha" : "malhas") + groupedNumber(m.vertices) + " vértices  \xC2\xB7  " +
             formatBytes(m.sizeBytes);
  }
  return {};
}

std::string mediaKindGuidance(MediaKind k) {
  switch (k) {
    case MediaKind::Crest: return "Escudo de clube. PNG com fundo transparente fica melhor; quadrado, a partir de 256 px.";
    case MediaKind::Miniface: return "Rosto pequeno do jogador para listas e escalações (imagem quadrada).";
    case MediaKind::PlayerPhoto:
      return "Foto do rosto do jogador. No editor de jogador você ajusta escala, posição, proporção e opacidade sobre o rosto 3D.";
    case MediaKind::KitImage: return "Imagem da camisa mostrada nos menus. Para vestir os jogadores 3D use \xE2\x80\x9CTextura 3D\xE2\x80\x9D.";
    case MediaKind::Background: return "Plano de fundo dos menus (16:9; 1920 \xC3\x97 1080 recomendado).";
    case MediaKind::StadiumPhoto: return "Foto do estádio usada nos menus.";
    case MediaKind::LeagueLogo: return "Logo de liga.";
    case MediaKind::Music: return "Música (WAV, OGG Vorbis, MP3 ou FLAC; até 200 MB). Use apenas arquivos que você tem direito de usar.";
    case MediaKind::Anthem: return "Hino tocado na entrada dos times. Use apenas gravações que você tem direito de usar.";
    case MediaKind::Chant: return "Canto da torcida, tocado em repetição durante a partida.";
    case MediaKind::Crowd: return "Som de ambiente da torcida, tocado em repetição.";
    case MediaKind::Effect: return "Efeito curto: apito, gol ou sons da interface. Nas partidas, até 12 segundos são usados.";
    case MediaKind::Texture:
      return "Imagem que veste o modelo 3D. Camisa: proporção 2:1, o centro da imagem fica no peito, as bordas nas costas e o topo "
             "na gola. Bola: projeção equirretangular 2:1.";
    case MediaKind::StadiumModel:
      return "Estádio 3D em GLB, GLTF ou OBJ (até 3 milhões de vértices). O campo de jogo fica no centro (105 \xC3\x97 68 m). Materiais, "
             "texturas e arquivos .bin precisam estar na mesma pasta do modelo.";
    case MediaKind::BallModel:
      return "Bola 3D em GLB, GLTF ou OBJ (até 200 mil vértices); o tamanho é ajustado automaticamente ao da bola oficial.";
    case MediaKind::BootModel:
      return "UMA chuteira (pé direito) em GLB, GLTF ou OBJ, até 40 mil vértices. O jogo espelha para o outro pé e ajusta ao tamanho "
             "do pé; giro e escala são ajustáveis no editor.";
    case MediaKind::AdBoard:
      return "Anúncio das placas de LED em volta do campo. Qualquer proporção: a imagem nunca é esticada (cabe inteira com faixas "
             "na cor de fundo, ou preenche a placa cortando as bordas). Ideal 8:1, por exemplo 1024 \xC3\x97 128 px.";
    case MediaKind::BannerImage:
      return "Imagem estampada numa faixa da torcida (escudo, desenho, rosto). Encaixada sem distorção na faixa, com a cor de fundo "
             "dela em volta. Ideal 8:1, por exemplo 1024 \xC3\x97 128 px.";
  }
  return {};
}

Icon mediaKindIcon(MediaKind k) {
  switch (mediaGroup(k)) {
    case MediaGroup::Audio: return k == MediaKind::Effect ? Icon::Volume : Icon::Music;
    case MediaGroup::Model:
      return k == MediaKind::StadiumModel ? Icon::Stadium : k == MediaKind::BallModel ? Icon::Ball : Icon::Bolt;
    default: return Icon::Image;
  }
}

void drawMediaThumb(const MediaItem* m, Rectangle r) {
  draw::rounded(r, 6, Color{0, 0, 0, 80});
  if (!m) {
    drawIcon(Icon::Close, draw::shrink(r, r.width * 0.3f), theme::textDisabled);
    return;
  }
  if (mediaGroup(m->kind) == MediaGroup::Image) {
    if (const Texture2D* t = textures().get(m->file, 256)) {
      draw::textureFit(*t, draw::shrink(r, 4));
      return;
    }
  }
  drawIcon(mediaKindIcon(m->kind), draw::shrink(r, r.width * 0.22f), theme::lightBlue);
}

std::unique_ptr<Dialog> makeMediaImportDialog(std::vector<MediaKind> kinds, std::function<void(const MediaItem&)> onImported,
                                              std::string initialFile) {
  return std::make_unique<MediaImportDialog>(std::move(kinds), std::move(onImported), std::move(initialFile));
}

std::unique_ptr<Dialog> makeMediaPicker(std::string title, std::vector<MediaKind> kinds, std::string currentFile, bool allowNone,
                                        std::function<void(const MediaItem*)> onPick) {
  return std::make_unique<MediaPickerDialog>(std::move(title), std::move(kinds), std::move(currentFile), allowNone, std::move(onPick));
}

void pickMedia(App& app, std::string title, std::vector<MediaKind> kinds, std::string currentFile, bool allowNone,
               std::function<void(const MediaItem*)> onPick) {
  app.openDialog(makeMediaPicker(std::move(title), std::move(kinds), std::move(currentFile), allowNone, std::move(onPick)));
}

}  // namespace rsf
