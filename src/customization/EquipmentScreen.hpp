#pragma once
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Balls and boots: create designs (colors, printed pattern, imported texture
// or 3D model), preview them in 3D, choose the match ball and the default
// boots. Saved in saves/equipment.json and used by every match.
// tab: 0 balls, 1 boots; selectId opens that design.
std::unique_ptr<Screen> makeEquipmentScreen(int tab = 0, const std::string& selectId = {});

}  // namespace rsf
