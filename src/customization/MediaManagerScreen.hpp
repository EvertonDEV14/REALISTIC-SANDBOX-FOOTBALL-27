#pragma once
#include <memory>

#include "app/Screen.hpp"

namespace rsf {

enum class MediaManagerTab { Images, Audio };

// Library of imported files: import, preview, rename, remove and assign the
// global slots (menu music, menu background, interface sounds...).
std::unique_ptr<Screen> makeMediaManagerScreen(MediaManagerTab tab = MediaManagerTab::Images);

}  // namespace rsf
