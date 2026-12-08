#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/Dialogs.hpp"
#include "imports/MediaLibrary.hpp"

namespace rsf {

class App;

// What each kind of media is for and its limits (shown before importing).
std::string mediaKindGuidance(MediaKind k);
// "1920 × 1080 px", "3:42", "12 malhas · 18.400 vértices"
std::string mediaItemDetails(const MediaItem& m);
std::string formatBytes(long long bytes);
// "0,4 s" for clips shorter than 10 s (total), "3:05" otherwise.
std::string formatDuration(double seconds, double total = -1);
Icon mediaKindIcon(MediaKind k);
// Small preview of an item: the image itself, or an icon for audio and models.
void drawMediaThumb(const MediaItem* m, Rectangle r);

// Imports one file into the media library: native file dialog, a file
// dropped on the window, or a typed path. Validation and the copy run in the
// background (3D models are then loaded once to check them). The first kind
// is preselected; the player may switch between `kinds`.
// `initialFile` (UTF-8 path, optional) starts importing right away (a file
// dropped on a screen).
std::unique_ptr<Dialog> makeMediaImportDialog(std::vector<MediaKind> kinds, std::function<void(const MediaItem&)> onImported,
                                              std::string initialFile = {});

// Chooses an item of the library among `kinds` (or imports a new one).
// `currentFile` (relative to saves/) is preselected. With `allowNone` a
// "Nenhum" button calls onPick(nullptr).
std::unique_ptr<Dialog> makeMediaPicker(std::string title, std::vector<MediaKind> kinds, std::string currentFile, bool allowNone,
                                        std::function<void(const MediaItem*)> onPick);

// Opens the picker on top of the current dialogs.
void pickMedia(App& app, std::string title, std::vector<MediaKind> kinds, std::string currentFile, bool allowNone,
               std::function<void(const MediaItem*)> onPick);

}  // namespace rsf
