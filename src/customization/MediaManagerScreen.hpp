#pragma once
#include <memory>
#include <string>
#include <vector>

#include "app/Screen.hpp"

namespace rsf {

class App;

enum class MediaManagerTab { Images, Audio, Models, System };

// Library of imported files: import, preview (images, audio player, 3D
// models on a turntable), rename, remove, and the system slots (menu music
// and background, match whistle, goal effect, crowd ambience, interface
// sounds).
// selectId shows that file first.
std::unique_ptr<Screen> makeMediaManagerScreen(MediaManagerTab tab = MediaManagerTab::Images, const std::string& selectId = {});

// Where an imported file is used (clubs, stadiums, players, equipment,
// system slots), as short readable lines; at most `limit` entries.
std::vector<std::string> mediaUsage(App& app, const std::string& relativeFile, size_t limit = 6);

}  // namespace rsf
