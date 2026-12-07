#pragma once
#include <memory>

#include "app/Screen.hpp"

namespace rsf {

std::unique_ptr<Screen> makeCustomizeMenuScreen();

}  // namespace rsf
