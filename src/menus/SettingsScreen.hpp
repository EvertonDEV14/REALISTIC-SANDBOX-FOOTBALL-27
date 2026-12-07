#pragma once
#include <memory>

#include "app/Screen.hpp"

namespace rsf {

// tab: 0 vídeo, 1 áudio, 2 controles, 3 partida, 4 sobre
std::unique_ptr<Screen> makeSettingsScreen(int tab = 0);

}  // namespace rsf
