#include "customization/EditorWidgets.hpp"

#include <algorithm>

#include "app/App.hpp"
#include "core/Utf8.hpp"
#include "customization/MediaDialogs.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

std::string mediaFileLabel(App& app, const std::string& file, const char* none) {
  if (file.empty()) return none;
  const MediaItem* m = app.media().findByFile(file);
  return m ? m->label : std::string("Arquivo não encontrado");
}

bool mediaField(App& app, const char* key, Rectangle r, const char* label, std::string& file, std::vector<MediaKind> kinds,
                const char* none, bool enabled, const char* disabledReason) {
  std::string before = file;
  drawTextBox(utf8::upper(label), {r.x, r.y, r.width, 26}, ts(Face::Label, 19, enabled ? theme::textSoft : theme::textDisabled),
              HAlign::Left);
  widgets::ButtonOpts o;
  o.icon = Icon::Folder;
  o.align = HAlign::Left;
  o.textSize = 22;
  o.enabled = enabled;
  o.disabledReason = disabledReason;
  std::string* target = &file;
  float bh = r.height - 28;
  if (widgets::button(wid(std::string(key) + ".pick"), {r.x, r.y + 28, r.width - 76, bh}, mediaFileLabel(app, file, none), o))
    pickMedia(app, std::string("Escolher: ") + label, kinds, file, true, [target](const MediaItem* m) { *target = m ? m->file : std::string(); });
  widgets::ButtonOpts clr;
  clr.icon = Icon::Close;
  clr.enabled = enabled && !file.empty();
  clr.disabledReason = enabled ? "Nenhum arquivo escolhido." : disabledReason;
  if (widgets::button(wid(std::string(key) + ".clear"), {r.x + r.width - 64, r.y + 28, 64, bh}, "", clr)) file.clear();
  return file != before;
}

void listenButton(App& app, const char* key, Rectangle r, const std::string& file) {
  std::filesystem::path abs = file.empty() ? std::filesystem::path() : app.paths().resolveSavesRelative(file);
  bool mine = !file.empty() && app.audio().previewIsFile(abs);
  bool playing = mine && app.audio().previewPlaying();
  widgets::ButtonOpts o;
  o.icon = playing ? Icon::Pause : Icon::Play;
  o.enabled = !file.empty() && app.audio().ready() && app.media().findByFile(file) != nullptr;
  o.disabledReason = file.empty() ? "Nenhum áudio escolhido." : !app.audio().ready() ? "Sem dispositivo de som." : "Arquivo não encontrado.";
  o.textSize = 22;
  if (widgets::button(wid(std::string(key) + ".listen"), {r.x, r.y, r.width, r.height - 12}, playing ? "Pausar" : "Ouvir", o)) {
    std::string err;
    if (!mine) {
      if (app.audio().previewOpen(abs, &err)) app.audio().previewPlay();
      else app.toast("Não foi possível tocar: " + err, ToastKind::Error);
    } else {
      app.audio().previewToggle();
    }
  }
  if (mine && app.audio().previewLength() > 0)
    widgets::progressBar({r.x + 6, r.y + r.height - 8, r.width - 12, 6}, app.audio().previewPosition() / app.audio().previewLength(),
                         theme::lime, Color{255, 255, 255, 30});
}

namespace {

class ListPickerDialog : public Dialog {
 public:
  ListPickerDialog(std::string title, Icon icon, std::vector<PickerItem> items, std::string currentId,
                   std::function<void(const std::string&)> onPick)
      : title_(std::move(title)), icon_(icon), items_(std::move(items)), current_(std::move(currentId)), onPick_(std::move(onPick)) {}

  bool frame(App&) override {
    Ui& u = ui();
    // filtered view
    std::vector<size_t> shown;
    for (size_t i = 0; i < items_.size(); ++i)
      if (query_.empty() || utf8::containsFolded(items_[i].label + " " + items_[i].detail, query_)) shown.push_back(i);
    if (first_) {
      for (size_t k = 0; k < shown.size(); ++k)
        if (items_[shown[k]].id == current_) list_.selected = static_cast<int>(k);
    }
    Rectangle c = drawDialogFrame(1100, 880, title_, icon_, theme::lime);
    std::string before = query_;
    widgets::textField(wid("lp.search"), {c.x, c.y, c.width, 62}, query_, "Buscar...", 40);
    if (query_ != before) list_ = widgets::ListState{};
    Rectangle listR{c.x, c.y + 78, c.width, c.height - 78 - 90};
    WidgetId listId = wid("lp.list");
    if (first_) u.setFocus(listId);
    u.setDefaultFocus(listId);
    int picked = -1;
    if (shown.empty()) {
      widgets::panel(listR);
      drawTextBox("Nada encontrado.", listR, ts(Face::Body, 24, theme::textMuted), HAlign::Center);
    } else {
      list_.selected = std::clamp(list_.selected, 0, static_cast<int>(shown.size()) - 1);
      auto res = widgets::list(listId, listR, static_cast<int>(shown.size()), 72, list_, [&](int i, Rectangle row, bool sel, bool foc) {
        const PickerItem& it = items_[shown[static_cast<size_t>(i)]];
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                      sel && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
        if (sel) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
        bool two = !it.detail.empty();
        drawTextBox(it.label, {row.x + 20, row.y + (two ? 6 : 0), row.width - 180, two ? 36 : row.height},
                    ts(Face::BodySemi, 24, theme::text), HAlign::Left, VAlign::Middle, 16);
        if (two)
          drawTextBox(it.detail, {row.x + 20, row.y + 40, row.width - 180, 26}, ts(Face::Body, 19, theme::textMuted), HAlign::Left,
                      VAlign::Middle, 14);
        if (it.id == current_) widgets::badge({row.x + row.width - 136, row.y + 20, 120, 32}, "ATUAL", theme::lime, theme::textOnLime);
      });
      if (res.activated >= 0) picked = static_cast<int>(shown[static_cast<size_t>(res.activated)]);
    }
    float by = c.y + c.height - 64;
    bool close = widgets::button(wid("lp.cancel"), {c.x + c.width - 580, by, 280, 64}, "Cancelar");
    widgets::ButtonOpts ok;
    ok.style = widgets::Style::Primary;
    ok.icon = Icon::Check;
    ok.enabled = !shown.empty();
    ok.disabledReason = "Nada para escolher.";
    if (widgets::button(wid("lp.ok"), {c.x + c.width - 280, by, 280, 64}, "Escolher", ok) && !shown.empty())
      picked = static_cast<int>(shown[static_cast<size_t>(list_.selected)]);
    if (!widgets::isEditingText() && u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      close = true;
    }
    first_ = false;
    if (picked >= 0) {
      if (onPick_) onPick_(items_[static_cast<size_t>(picked)].id);
      return false;
    }
    return !close;
  }

 private:
  std::string title_;
  Icon icon_;
  std::vector<PickerItem> items_;
  std::string current_;
  std::function<void(const std::string&)> onPick_;
  std::string query_;
  widgets::ListState list_;
  bool first_ = true;
};

}  // namespace

std::unique_ptr<Dialog> makeListPicker(std::string title, Icon icon, std::vector<PickerItem> items, std::string currentId,
                                       std::function<void(const std::string&)> onPick) {
  return std::make_unique<ListPickerDialog>(std::move(title), icon, std::move(items), std::move(currentId), std::move(onPick));
}

bool optionSelector(WidgetId id, Rectangle r, const char* label, std::string& value, const std::vector<std::string>& keys,
                    const std::vector<std::string>& labels, bool enabled) {
  if (keys.empty()) return false;
  auto it = std::find(keys.begin(), keys.end(), value);
  int idx = it == keys.end() ? 0 : static_cast<int>(it - keys.begin());
  const std::string& shown = static_cast<size_t>(idx) < labels.size() ? labels[static_cast<size_t>(idx)] : keys[static_cast<size_t>(idx)];
  int d = widgets::selector(id, r, label, shown, enabled);
  if (!d) return false;
  int n = static_cast<int>(keys.size());
  idx = ((idx + d) % n + n) % n;
  value = keys[static_cast<size_t>(idx)];
  return true;
}

}  // namespace rsf
