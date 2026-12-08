#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/Dialogs.hpp"
#include "imports/MediaLibrary.hpp"
#include "raylib.h"
#include "ui/Ui.hpp"

namespace rsf {

class App;

// Shared pieces of the club, kit and stadium editors.

// Label of a stored library file ("Arquivo não encontrado" when it is gone).
std::string mediaFileLabel(App& app, const std::string& file, const char* none);

// Field for a media library file: label above, a button showing the chosen
// file (opens the picker, which can also import) and a clear button.
// `r` is the whole field (label 26 px + button). Returns true when the file
// changed.
bool mediaField(App& app, const char* key, Rectangle r, const char* label, std::string& file, std::vector<MediaKind> kinds,
                const char* none, bool enabled = true, const char* disabledReason = "");

// "Ouvir" / "Pausar" button for an audio file of the library (relative to
// saves/), with the playback position under it.
void listenButton(App& app, const char* key, Rectangle r, const std::string& file);

struct PickerItem {
  std::string id;
  std::string label;
  std::string detail;  // second line (optional)
};

// Searchable list in a dialog (countries, stadiums...). onPick gets the id.
std::unique_ptr<Dialog> makeListPicker(std::string title, Icon icon, std::vector<PickerItem> items, std::string currentId,
                                       std::function<void(const std::string&)> onPick);

// Row with a label on the left and a value selector of fixed options
// (keys and labels). Returns true when the value changed.
bool optionSelector(WidgetId id, Rectangle r, const char* label, std::string& value, const std::vector<std::string>& keys,
                    const std::vector<std::string>& labels, bool enabled = true);

}  // namespace rsf
